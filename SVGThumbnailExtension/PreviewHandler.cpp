/*
 * SVG Preview - SVG thumbnails for Windows Explorer.
 * Copyright (C) 2026 Gabriel Sartori.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version. See LICENSE.md for the full text.
 */
#include "Common.h"
#include "PreviewHandler.h"
#include "ThumbnailProvider.h"

namespace {

const LONG kMargin = 8;      // free space around the image, in pixels
const LONG kCheckerSize = 8; // checkerboard square, in pixels

// Renders the SVG fitted and centred into an opaque width x height bitmap:
// window colour around the image, a light checkerboard behind it.
HBITMAP RenderPreview(const resvg_render_tree* tree, LONG width, LONG height)
{
    double scale;
    LONG imageWidth, imageHeight;
    if(!FitSvg(tree, width - 2 * kMargin, height - 2 * kMargin,
               &scale, &imageWidth, &imageHeight)){
        return NULL;
    }
    const LONG x0 = (width - imageWidth) / 2;
    const LONG y0 = (height - imageHeight) / 2;

    resvg_transform transform = resvg_transform_identity();
    transform.a = (float)scale;
    transform.d = (float)scale;
    transform.e = (float)x0;
    transform.f = (float)y0;
    unsigned char* px = NULL;
    HBITMAP bitmap = RenderSvgDib(tree, transform, width, height, &px);
    if(bitmap == NULL){
        return NULL;
    }

    // Composite the premultiplied RGBA over the background: src + bg * (1 - a).
    // Alpha is left at 0, so the STATIC control uses this bitmap as is
    // instead of taking a copy (it copies bitmaps with non-zero alpha).
    const COLORREF window = GetSysColor(COLOR_WINDOW);
    for(LONG y = 0; y < height; y++){
        for(LONG x = 0; x < width; x++){
            unsigned char* p = px + ((size_t)y * width + x) * 4;
            const bool inside = x >= x0 && x < x0 + imageWidth &&
                                y >= y0 && y < y0 + imageHeight;
            unsigned r, g, b;
            if(inside){
                const unsigned c = (((x - x0) / kCheckerSize + (y - y0) / kCheckerSize) & 1) ? 0xE6 : 0xFF;
                const unsigned inv = 255 - p[3];
                r = p[0] + (c * inv + 127) / 255;
                g = p[1] + (c * inv + 127) / 255;
                b = p[2] + (c * inv + 127) / 255;
            }
            else{
                // Drawing outside the viewBox is clipped, as in thumbnails.
                r = GetRValue(window);
                g = GetGValue(window);
                b = GetBValue(window);
            }
            p[0] = (unsigned char)b;
            p[1] = (unsigned char)g;
            p[2] = (unsigned char)r;
            p[3] = 0;
        }
    }
    return bitmap;
}

} // namespace

CPreviewHandler::CPreviewHandler()
{
    DllAddRef();
    m_cRef = 1;
    m_pSite = NULL;
    m_tree = NULL;
    m_hwndParent = NULL;
    SetRectEmpty(&m_rc);
    m_hwndPreview = NULL;
}

CPreviewHandler::~CPreviewHandler()
{
    Unload();
    if (m_pSite)
    {
        m_pSite->Release();
        m_pSite = NULL;
    }
    DllRelease();
}

HRESULT CPreviewHandler::QueryInterfaceFactory(REFIID riid, void** ppvObject)
{
    *ppvObject = NULL;

    CPreviewHandler* handler = new CPreviewHandler();
    if (handler == nullptr)
    {
        return E_OUTOFMEMORY;
    }

    auto result = handler->QueryInterface(riid, ppvObject);

    handler->Release();

    return result;
}

STDMETHODIMP CPreviewHandler::QueryInterface(REFIID riid, void** ppvObject)
{
    static const QITAB qit[] =
    {
        QITABENT(CPreviewHandler, IInitializeWithStream),
        QITABENT(CPreviewHandler, IPreviewHandler),
        QITABENT(CPreviewHandler, IOleWindow),
        QITABENT(CPreviewHandler, IObjectWithSite),
        {0},
    };
    return QISearch(this, qit, riid, ppvObject);
}

STDMETHODIMP_(ULONG) CPreviewHandler::AddRef()
{
    return (ULONG)InterlockedIncrement(&m_cRef);
}

STDMETHODIMP_(ULONG) CPreviewHandler::Release()
{
    LONG cRef = InterlockedDecrement(&m_cRef);
    if (0 == cRef)
        delete this;
    return (ULONG)cRef;
}

STDMETHODIMP CPreviewHandler::Initialize(IStream* pstm, DWORD grfMode)
{
    UNREFERENCED_PARAMETER(grfMode);

    if (m_tree)
    {
        return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
    }
    return ParseSvgStream(pstm, &m_tree);
}

/*
 * IPreviewHandler methods
 */

STDMETHODIMP CPreviewHandler::SetWindow(HWND hwnd, const RECT* prc)
{
    if (hwnd == NULL || prc == NULL)
    {
        return E_INVALIDARG;
    }
    m_hwndParent = hwnd;
    m_rc = *prc;
    if (m_hwndPreview)
    {
        ::SetParent(m_hwndPreview, m_hwndParent);
        UpdatePreview();
    }
    return S_OK;
}

STDMETHODIMP CPreviewHandler::SetRect(const RECT* prc)
{
    if (prc == NULL)
    {
        return E_INVALIDARG;
    }
    m_rc = *prc;
    if (m_hwndPreview)
    {
        UpdatePreview();
    }
    return S_OK;
}

STDMETHODIMP CPreviewHandler::DoPreview()
{
    if (m_hwndPreview || !m_tree || !m_hwndParent)
    {
        return E_FAIL;
    }

    // A system STATIC control showing a bitmap: no window class of our own to
    // register, which would outlive the DLL once the host unloads it.
    m_hwndPreview = CreateWindowExW(0, L"STATIC", NULL,
                                    WS_CHILD | WS_VISIBLE | SS_BITMAP | SS_CENTERIMAGE,
                                    0, 0, 0, 0, m_hwndParent, NULL, DllInstance(), NULL);
    if (m_hwndPreview == NULL)
    {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    UpdatePreview();
    return S_OK;
}

STDMETHODIMP CPreviewHandler::Unload()
{
    DestroyPreview();
    if (m_tree)
    {
        resvg_tree_destroy(m_tree);
        m_tree = NULL;
    }
    return S_OK;
}

STDMETHODIMP CPreviewHandler::SetFocus()
{
    if (m_hwndPreview)
    {
        ::SetFocus(m_hwndPreview);
    }
    return S_OK;
}

STDMETHODIMP CPreviewHandler::QueryFocus(HWND* phwnd)
{
    if (phwnd == NULL)
    {
        return E_INVALIDARG;
    }
    *phwnd = ::GetFocus();
    return *phwnd ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

STDMETHODIMP CPreviewHandler::TranslateAccelerator(MSG* pmsg)
{
    // Nothing of our own to translate: let the frame (Explorer) handle its keys.
    HRESULT hr = S_FALSE;
    IPreviewHandlerFrame* frame = NULL;
    if (m_pSite && SUCCEEDED(m_pSite->QueryInterface(IID_PPV_ARGS(&frame))))
    {
        hr = frame->TranslateAccelerator(pmsg);
        frame->Release();
    }
    return hr;
}

void CPreviewHandler::UpdatePreview()
{
    const LONG width = m_rc.right - m_rc.left;
    const LONG height = m_rc.bottom - m_rc.top;
    SetWindowPos(m_hwndPreview, NULL, m_rc.left, m_rc.top, width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);

    HBITMAP bitmap = (width > 0 && height > 0) ? RenderPreview(m_tree, width, height) : NULL;
    HBITMAP old = (HBITMAP)SendMessageW(m_hwndPreview, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)bitmap);
    if (old)
    {
        DeleteObject(old);
    }
}

void CPreviewHandler::DestroyPreview()
{
    if (m_hwndPreview)
    {
        // The control does not free its bitmap.
        HBITMAP bitmap = (HBITMAP)SendMessageW(m_hwndPreview, STM_SETIMAGE, IMAGE_BITMAP, 0);
        if (bitmap)
        {
            DeleteObject(bitmap);
        }
        DestroyWindow(m_hwndPreview);
        m_hwndPreview = NULL;
    }
}

/*
 * IOleWindow methods
 */

STDMETHODIMP CPreviewHandler::GetWindow(HWND* phwnd)
{
    if (phwnd == NULL)
    {
        return E_INVALIDARG;
    }
    *phwnd = m_hwndParent;
    return S_OK;
}

STDMETHODIMP CPreviewHandler::ContextSensitiveHelp(BOOL fEnterMode)
{
    UNREFERENCED_PARAMETER(fEnterMode);
    return E_NOTIMPL;
}

/*
 * IObjectWithSite methods
 */

STDMETHODIMP CPreviewHandler::GetSite(REFIID riid, void** ppvSite)
{
    if (m_pSite)
    {
        return m_pSite->QueryInterface(riid, ppvSite);
    }
    *ppvSite = NULL;
    return E_NOINTERFACE;
}

STDMETHODIMP CPreviewHandler::SetSite(IUnknown* pUnkSite)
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
