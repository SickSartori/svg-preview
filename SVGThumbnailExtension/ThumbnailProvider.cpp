/*
 * SVG Preview - SVG thumbnails for Windows Explorer.
 * Copyright (C) 2026 Gabriel Sartori.
 * Copyright (C) 2012-2020 Tibold Kandrai and the SVG Explorer Extension contributors.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version. See LICENSE.md for the full text.
 */
#include "Common.h"
#include "ThumbnailProvider.h"
#include "Logging.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <mutex>
#include <vector>

// Added to resvg's C API by deployment/Build.ps1: stops resvg from reading
// files an SVG names in <image href>, so a thumbnail never opens a UNC path.
extern "C" void resvg_options_disable_external_files(resvg_options* opt);

namespace {

// Work handed to a worker thread. Both the caller and the worker hold a
// reference; whichever finishes last frees it.
struct TimedWork
{
    LONG refs = 2;
    HANDLE done = NULL;
    std::function<void()> work;

    void Release()
    {
        if (InterlockedDecrement(&refs) == 0)
        {
            CloseHandle(done);
            delete this;
        }
    }
};

// Workers running in this process, abandoned ones included. Past the cap new
// work is refused, so a folder of pathological SVGs cannot pile up threads
// that each keep a core and their memory busy.
LONG g_runningWorkers = 0;
const LONG kMaxRunningWorkers = 8;

DWORD WINAPI TimedWorkThread(void* param)
{
    TimedWork* job = static_cast<TimedWork*>(param);
    job->work();
    SetEvent(job->done);
    job->Release();
    InterlockedDecrement(&g_runningWorkers);
    // The thread holds its own reference on the DLL, so the host can unload
    // it while an abandoned render is still running.
    FreeLibraryAndExitThread(DllInstance(), 0);
}

// Runs work on a worker thread and waits up to timeoutMs for it. On timeout
// the worker keeps running to completion, so work must only touch state it
// owns (shared pointers). A big stack: deeply nested SVGs recurse deeply.
bool RunWithTimeout(std::function<void()> work, DWORD timeoutMs)
{
    if (InterlockedIncrement(&g_runningWorkers) > kMaxRunningWorkers)
    {
        InterlockedDecrement(&g_runningWorkers);
        debugLog << "Too many SVG workers still running, refusing new work";
        return false;
    }

    TimedWork* job = new TimedWork;
    job->work = std::move(work);
    job->done = CreateEventW(NULL, TRUE, FALSE, NULL);

    HMODULE self = NULL;
    if (job->done == NULL ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(&TimedWorkThread), &self))
    {
        job->refs = 1;
        job->Release();
        InterlockedDecrement(&g_runningWorkers);
        return false;
    }

    HANDLE thread = CreateThread(NULL, 16 * 1024 * 1024, TimedWorkThread, job,
                                 STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (thread == NULL)
    {
        FreeLibrary(self);
        job->refs = 1;
        job->Release();
        InterlockedDecrement(&g_runningWorkers);
        return false;
    }
    CloseHandle(thread);

    const bool finished = WaitForSingleObject(job->done, timeoutMs) == WAIT_OBJECT_0;
    if (!finished)
    {
        debugLog << "SVG work timed out after " << timeoutMs << " ms";
    }
    job->Release();
    return finished;
}

// Shared, lazily created resvg options. Loading the system font database is
// expensive, so it is done once per process and reused by every instance.
// resvg_parse_tree_from_data only borrows the options (const), so sharing a
// single instance across apartment threads is safe.
const resvg_options* sharedOptions()
{
    static resvg_options* options = nullptr;
    static std::once_flag once;
    std::call_once(once, []() {
        options = resvg_options_create();
        resvg_options_disable_external_files(options);
        resvg_options_load_system_fonts(options);
    });
    return options;
}

} // namespace

HRESULT ParseSvgStream(IStream* pstm, SvgTree* tree)
{
    STATSTG stat;
    tree->reset();

    // STATFLAG_NONAME: the name is not needed and would have to be freed.
    if(pstm->Stat(&stat, STATFLAG_NONAME) != S_OK){
        return E_FAIL;
    }

    // Reject empty streams and refuse absurdly large files instead of
    // attempting an allocation of that size.
    const ULONGLONG maxSvgSize = 256ull * 1024 * 1024;
    if(stat.cbSize.QuadPart == 0 || stat.cbSize.QuadPart > maxSvgSize){
        return E_FAIL;
    }

    auto bytes = std::make_shared<std::vector<char>>(static_cast<size_t>(stat.cbSize.QuadPart));

    // IStream::Read may return less than requested; keep reading until the
    // whole stream is consumed.
    ULONG total = 0;
    while(total < bytes->size()){
        ULONG read = 0;
        HRESULT hr = pstm->Read(bytes->data() + total,
                                static_cast<ULONG>(bytes->size()) - total,
                                &read);
        if(FAILED(hr) || read == 0){
            break;
        }
        total += read;
        if(hr == S_FALSE){
            break;
        }
    }
    if(total != bytes->size()){
        return E_FAIL;
    }

    // resvg handles both plain SVG and gzip compressed SVGZ data. The result
    // is shared with the worker: if the caller gave up, the worker frees it.
    struct Result { SvgTree tree; int32_t err = RESVG_OK; };
    auto result = std::make_shared<Result>();
    const bool finished = RunWithTimeout([bytes, result]() {
        resvg_render_tree* parsed = NULL;
        result->err = resvg_parse_tree_from_data(bytes->data(), bytes->size(),
                                                 sharedOptions(), &parsed);
        if(result->err == RESVG_OK && parsed){
            result->tree = SvgTree(parsed, resvg_tree_destroy);
        }
    }, kParseTimeoutMs);
    if(!finished){
        return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }
    if(result->err != RESVG_OK || !result->tree){
        debugLog << "Failed to parse SVG data, resvg error " << result->err;
        return E_FAIL;
    }

    *tree = result->tree;
    return S_OK;
}

bool FitSvg(const resvg_render_tree* tree, LONG maxWidth, LONG maxHeight,
            double* scale, LONG* width, LONG* height)
{
    resvg_size docSize = resvg_get_image_size(tree);
    if(maxWidth < 1 || maxHeight < 1 ||
       !(docSize.width > 0.0f) || !(docSize.height > 0.0f)){
        return false;
    }

    *scale = (std::min)(maxWidth / (double)docSize.width,
                        maxHeight / (double)docSize.height);
    *width  = (std::max)(1l, std::lround(docSize.width * *scale));
    *height = (std::max)(1l, std::lround(docSize.height * *scale));
    return true;
}

HBITMAP RenderSvgDib(const SvgTree& tree, resvg_transform transform,
                     LONG width, LONG height, unsigned char** bits)
{
    // resvg renders into a buffer the worker owns, so a render that runs past
    // the limit never writes into a bitmap that has been freed.
    const size_t byteCount = (size_t)width * (size_t)height * 4;
    auto pixels = std::make_shared<std::vector<char>>();
    try {
        pixels->resize(byteCount);
    }
    catch(const std::bad_alloc&){
        return NULL;
    }
    const bool finished = RunWithTimeout([tree, transform, width, height, pixels]() {
        resvg_render(tree.get(), transform, (uint32_t)width, (uint32_t)height,
                     pixels->data());
    }, kRenderTimeoutMs);
    if(!finished){
        return NULL;
    }

    // Top-down 32bpp DIB, filled with resvg's premultiplied RGBA8888.
    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* dibBits = NULL;
    HBITMAP bitmap = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &dibBits, NULL, 0);
    if(bitmap == NULL || dibBits == NULL){
        if(bitmap){
            DeleteObject(bitmap);
        }
        return NULL;
    }

    std::memcpy(dibBits, pixels->data(), byteCount);
    *bits = static_cast<unsigned char*>(dibBits);
    return bitmap;
}

HBITMAP RenderSvgThumbnail(const SvgTree& tree, LONG size)
{
    double scale;
    LONG width, height;
    if(!tree || !FitSvg(tree.get(), size, size, &scale, &width, &height)){
        return NULL;
    }

    resvg_transform transform = resvg_transform_identity();
    transform.a = (float)scale;
    transform.d = (float)scale;
    unsigned char* px = NULL;
    HBITMAP bitmap = RenderSvgDib(tree, transform, width, height, &px);
    if(bitmap == NULL){
        return NULL;
    }

    // Swap R and B and undo the premultiplication, giving the straight BGRA
    // the Qt-based SVG See passed (QtWin::HBitmapAlpha). Left premultiplied,
    // light shapes got a dark fringe in Explorer (issue #1).
    const size_t byteCount = (size_t)width * (size_t)height * 4;
    for(size_t i = 0; i < byteCount; i += 4){
        const unsigned a = px[i + 3];
        const unsigned r = px[i], g = px[i + 1], b = px[i + 2];
        if(a == 0 || a == 255){
            px[i] = (unsigned char)b;
            px[i + 2] = (unsigned char)r;
            continue;
        }
        px[i]     = (unsigned char)(std::min)(255u, (b * 255 + a / 2) / a);
        px[i + 1] = (unsigned char)(std::min)(255u, (g * 255 + a / 2) / a);
        px[i + 2] = (unsigned char)(std::min)(255u, (r * 255 + a / 2) / a);
    }
    return bitmap;
}


namespace {

// Background behind thumbnails, so white or very light icons stay visible:
// DWORD ThumbnailBackground in HKCU\Software\SvgPreview, else in HKLM (set by
// the installer). 0 transparent (default), 1 checkerboard, 2 light, 3 dark.
DWORD ThumbnailBackground()
{
    for(HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}){
        DWORD value = 0, size = sizeof(value);
        if(SHGetValueW(root, L"Software\\SvgPreview", L"ThumbnailBackground",
                       NULL, &value, &size) == ERROR_SUCCESS){
            return value <= 3 ? value : 0;
        }
    }
    return 0;
}

} // namespace

void ApplyThumbnailBackground(HBITMAP bitmap)
{
    const DWORD mode = ThumbnailBackground();
    DIBSECTION dib;
    if(mode == 0 || GetObject(bitmap, sizeof(dib), &dib) == 0 || dib.dsBm.bmBits == NULL){
        return;
    }

    // Straight BGRA over the background, made opaque.
    const LONG width = dib.dsBm.bmWidth, height = dib.dsBm.bmHeight;
    const LONG square = (std::max)(4l, (std::max)(width, height) / 32);
    unsigned char* px = static_cast<unsigned char*>(dib.dsBm.bmBits);
    for(LONG y = 0; y < height; y++){
        for(LONG x = 0; x < width; x++, px += 4){
            unsigned bg;
            if(mode == 1){
                bg = ((x / square + y / square) & 1) ? 0xCC : 0xFF;
            }
            else{
                bg = mode == 2 ? 0xF3 : 0x20;
            }
            const unsigned a = px[3];
            for(int c = 0; c < 3; c++){
                px[c] = (unsigned char)((px[c] * a + bg * (255 - a) + 127) / 255);
            }
            px[3] = 255;
        }
    }
}

CThumbnailProvider::CThumbnailProvider()
{
    DllAddRef();
    m_cRef = 1;
    m_pSite = NULL;
}

CThumbnailProvider::~CThumbnailProvider()
{
    if (m_pSite)
    {
        m_pSite->Release();
        m_pSite = NULL;
    }
    DllRelease();
}

/*
 * ===============
 * IUnkown methods
 * ===============
 */
HRESULT CThumbnailProvider::QueryInterfaceFactory(REFIID riid, void** ppvObject)
{
    *ppvObject = NULL;

    CThumbnailProvider * provider = new CThumbnailProvider();
    if (provider == nullptr)
    {
        return E_OUTOFMEMORY;
    }

    auto result = provider->QueryInterface(riid, ppvObject);

    provider->Release();

    return result;
}

STDMETHODIMP CThumbnailProvider::QueryInterface(REFIID riid,
                                                void** ppvObject)
{
    static const QITAB qit[] =
    {
        QITABENT(CThumbnailProvider, IInitializeWithStream),
        QITABENT(CThumbnailProvider, IThumbnailProvider),
        QITABENT(CThumbnailProvider, IObjectWithSite),
        {0},
    };
    return QISearch(this, qit, riid, ppvObject);
}

STDMETHODIMP_(ULONG) CThumbnailProvider::AddRef()
{
    LONG cRef = InterlockedIncrement(&m_cRef);
    return (ULONG)cRef;
}

STDMETHODIMP_(ULONG) CThumbnailProvider::Release()
{
    LONG cRef = InterlockedDecrement(&m_cRef);
    if (0 == cRef)
        delete this;
    return (ULONG)cRef;
}

/*
 * ===============
 * End IUnkown methods
 * ===============
 */

/*
 * ============================
 * IInitializeWithSteam methods
 * ============================
 */

STDMETHODIMP CThumbnailProvider::Initialize(IStream *pstm,
                                            DWORD grfMode)
{
    UNREFERENCED_PARAMETER(grfMode);

    if(m_tree) {
        return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
    }

    return ParseSvgStream(pstm, &m_tree);
}

/*
 * ============================
 * End IInitializeWithSteam methods
 * ============================
 */

/*
 * ============================
 * IThumbnailProvider methods
 * ============================
 */

STDMETHODIMP CThumbnailProvider::GetThumbnail(UINT cx,
                                              HBITMAP *phbmp,
                                              WTS_ALPHATYPE *pdwAlpha)
{
    *phbmp = NULL;
    *pdwAlpha = WTSAT_ARGB;

    if(!m_tree){
        return S_FALSE;
    }

    // Fit the render into a (cx * cx) square while maintaining the aspect ratio.
    HBITMAP bitmap = RenderSvgThumbnail(m_tree, (LONG)cx);
    if(bitmap == NULL){
        return E_FAIL;
    }

    ApplyThumbnailBackground(bitmap);
    *phbmp = bitmap;
    return S_OK;
}

/*
 * ============================
 * End IThumbnailProvider methods
 * ============================
 */

/*
 * ============================
 * IObjectWithSite methods
 * ============================
 */

STDMETHODIMP CThumbnailProvider::GetSite(REFIID riid,
                                         void** ppvSite)
{
    if (m_pSite)
    {
        return m_pSite->QueryInterface(riid, ppvSite);
    }
    return E_NOINTERFACE;
}

STDMETHODIMP CThumbnailProvider::SetSite(IUnknown* pUnkSite)
{
    if (m_pSite)
    {
        m_pSite->Release();
        m_pSite = NULL;
    }

    m_pSite = pUnkSite;
    if (m_pSite)
    {
        m_pSite->AddRef();
    }
    return S_OK;
}

/*
 * ============================
 * End IObjectWithSite methods
 * ============================
 */
