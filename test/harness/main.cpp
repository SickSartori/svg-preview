/*
 * SVG Preview - SVG thumbnails for Windows Explorer.
 * Copyright (C) 2026 Gabriel Sartori.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version. See LICENSE.md for the full text.
 */
// Offline test harness for the SvgPreview thumbnail provider.
//
// Loads the shell extension DLL the same way Explorer does -- via
// DllGetClassObject -> IClassFactory -> IInitializeWithStream ->
// IThumbnailProvider -- and saves the produced HBITMAP as a PNG so the
// output can be inspected without registering the extension.
//
// With "preview" it drives the preview pane handler instead -- SetWindow on a
// hidden window, DoPreview, SetRect to (1.5 * size) x size, Unload -- and saves
// the bitmap the handler shows.
//
// With "props" it drives the property handler instead and prints the
// dimensions it reports; nothing is written to <output.png>.
//
// Usage: ThumbnailTestHarness <SvgPreview.dll> <input.svg> <output.png> [size] [preview|props]

#include <windows.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <shobjidl.h>
#include <objbase.h>
#include <gdiplus.h>
#include <propkey.h>
#include <propvarutil.h>

#include <cstdio>
#include <cwchar>

// Must match szCLSID_SampleThumbnailProvider in Common.h
static const CLSID CLSID_SvgPreviewThumbnailProvider =
    {0x927c8f59, 0xc5ea, 0x488c, {0x99, 0x5e, 0xa6, 0x1a, 0xf4, 0x02, 0xdf, 0x7d}};
// Must match szCLSID_SvgPreviewHandler in Common.h
static const CLSID CLSID_SvgPreviewHandler =
    {0xa7e9c557, 0x3f9e, 0x44c3, {0xb4, 0xe0, 0x10, 0xc5, 0x9f, 0xf6, 0xdd, 0xd4}};
// Must match szCLSID_SvgPropertyHandler in Common.h
static const CLSID CLSID_SvgPropertyHandler =
    {0xd6ef3051, 0x21e8, 0x4d5b, {0xbe, 0x45, 0x66, 0xd9, 0x7e, 0x6e, 0x6c, 0x03}};

typedef HRESULT (STDAPICALLTYPE *DllGetClassObjectFunc)(REFCLSID, REFIID, void**);

static int GetPngEncoderClsid(CLSID* clsid)
{
    UINT count = 0;
    UINT size = 0;
    Gdiplus::GetImageEncodersSize(&count, &size);
    if (size == 0)
        return -1;

    Gdiplus::ImageCodecInfo* info = (Gdiplus::ImageCodecInfo*)malloc(size);
    if (info == NULL)
        return -1;

    Gdiplus::GetImageEncoders(count, size, info);
    for (UINT i = 0; i < count; ++i)
    {
        if (wcscmp(info[i].MimeType, L"image/png") == 0)
        {
            *clsid = info[i].Clsid;
            free(info);
            return (int)i;
        }
    }
    free(info);
    return -1;
}

static int Fail(const wchar_t* step, HRESULT hr)
{
    fwprintf(stderr, L"FAILED %s (hr=0x%08lX)\n", step, (unsigned long)hr);
    return 1;
}

// Saves a top-down 32bpp DIB section as PNG.
static int SavePng(HBITMAP bitmap, Gdiplus::PixelFormat format, const wchar_t* pngPath)
{
    DIBSECTION dib;
    ZeroMemory(&dib, sizeof(dib));
    if (GetObject(bitmap, sizeof(dib), &dib) == 0 || dib.dsBm.bmBits == NULL)
        return Fail(L"GetObject(DIBSECTION)", E_FAIL);

    // The DIB was created top-down (negative biHeight), so rows are in
    // natural order and a positive stride is correct here.
    Gdiplus::Bitmap out(dib.dsBm.bmWidth, dib.dsBm.bmHeight,
                        dib.dsBm.bmWidthBytes, format,
                        (BYTE*)dib.dsBm.bmBits);
    CLSID pngClsid;
    if (GetPngEncoderClsid(&pngClsid) < 0)
        return Fail(L"GetPngEncoderClsid", E_FAIL);

    if (out.Save(pngPath, &pngClsid, NULL) != Gdiplus::Ok)
        return Fail(L"Bitmap::Save", E_FAIL);
    return 0;
}

static int RunPreview(IInitializeWithStream* init, UINT size, const wchar_t* pngPath)
{
    IPreviewHandler* handler = NULL;
    HRESULT hr = init->QueryInterface(IID_PPV_ARGS(&handler));
    if (FAILED(hr))
        return Fail(L"QueryInterface(IPreviewHandler)", hr);

    // Hidden stand-in for the preview pane window.
    HWND parent = CreateWindowExW(0, L"STATIC", NULL, WS_POPUP, 0, 0, 2 * size, 2 * size,
                                  NULL, NULL, NULL, NULL);
    if (parent == NULL)
        return Fail(L"CreateWindowEx", HRESULT_FROM_WIN32(GetLastError()));

    RECT rc = {0, 0, (LONG)size, (LONG)size};
    hr = handler->SetWindow(parent, &rc);
    if (hr != S_OK)
        return Fail(L"IPreviewHandler::SetWindow", hr);
    hr = handler->DoPreview();
    if (hr != S_OK)
        return Fail(L"IPreviewHandler::DoPreview", hr);
    rc.right = (LONG)(size * 3 / 2);
    hr = handler->SetRect(&rc);
    if (hr != S_OK)
        return Fail(L"IPreviewHandler::SetRect", hr);

    IOleWindow* window = NULL;
    HWND hwnd = NULL;
    hr = handler->QueryInterface(IID_PPV_ARGS(&window));
    if (FAILED(hr))
        return Fail(L"QueryInterface(IOleWindow)", hr);
    hr = window->GetWindow(&hwnd);
    window->Release();
    if (hr != S_OK || hwnd != parent)
        return Fail(L"IOleWindow::GetWindow", FAILED(hr) ? hr : E_FAIL);

    // The handler shows its render in a child STATIC control.
    HWND child = GetWindow(parent, GW_CHILD);
    HBITMAP shown = child ? (HBITMAP)SendMessageW(child, STM_GETIMAGE, IMAGE_BITMAP, 0) : NULL;
    BITMAP bm;
    if (shown == NULL || GetObject(shown, sizeof(bm), &bm) == 0 ||
        bm.bmWidth != rc.right || bm.bmHeight != rc.bottom)
        return Fail(L"preview bitmap after SetRect", E_FAIL);

    wprintf(L"Preview: %ldx%ld\n", bm.bmWidth, bm.bmHeight);
    // The handler's output is opaque with alpha left at 0, so ignore alpha.
    int result = SavePng(shown, PixelFormat32bppRGB, pngPath);

    hr = handler->Unload();
    if (hr != S_OK)
        return Fail(L"IPreviewHandler::Unload", hr);
    if (GetWindow(parent, GW_CHILD) != NULL)
        return Fail(L"window left after Unload", E_FAIL);
    handler->Release();
    DestroyWindow(parent);
    return result;
}

static int RunProps(IInitializeWithStream* init)
{
    IPropertyStore* store = NULL;
    HRESULT hr = init->QueryInterface(IID_PPV_ARGS(&store));
    if (FAILED(hr))
        return Fail(L"QueryInterface(IPropertyStore)", hr);

    PROPVARIANT width, height, dimensions;
    hr = store->GetValue(PKEY_Image_HorizontalSize, &width);
    if (SUCCEEDED(hr))
        hr = store->GetValue(PKEY_Image_VerticalSize, &height);
    if (SUCCEEDED(hr))
        hr = store->GetValue(PKEY_Image_Dimensions, &dimensions);
    if (FAILED(hr) || width.vt != VT_UI4 || height.vt != VT_UI4 || dimensions.vt != VT_LPWSTR)
        return Fail(L"IPropertyStore::GetValue", FAILED(hr) ? hr : E_FAIL);

    // The three must agree, and the store must refuse writes.
    wchar_t expected[64];
    swprintf_s(expected, L"%lu x %lu", width.ulVal, height.ulVal);
    if (wcscmp(expected, dimensions.pwszVal) != 0)
        return Fail(L"Dimensions disagree with HorizontalSize/VerticalSize", E_FAIL);
    if (store->SetValue(PKEY_Image_HorizontalSize, width) != STG_E_ACCESSDENIED)
        return Fail(L"IPropertyStore::SetValue accepted a write", E_FAIL);

    wprintf(L"Dimensions: %s\n", dimensions.pwszVal);
    PropVariantClear(&dimensions);
    store->Release();
    return 0;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc < 4)
    {
        fwprintf(stderr, L"Usage: %s <SvgPreview.dll> <input.svg> <output.png> [size]\n", argv[0]);
        return 2;
    }

    const wchar_t* dllPath = argv[1];
    const wchar_t* svgPath = argv[2];
    const wchar_t* pngPath = argv[3];
    UINT size = (argc > 4) ? (UINT)_wtoi(argv[4]) : 256;
    const bool preview = (argc > 5) && wcscmp(argv[5], L"preview") == 0;
    const bool props = (argc > 5) && wcscmp(argv[5], L"props") == 0;

    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
        return Fail(L"CoInitializeEx", hr);

    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken = 0;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

    HMODULE dll = LoadLibraryW(dllPath);
    if (dll == NULL)
    {
        fwprintf(stderr, L"FAILED LoadLibrary(%s), error %lu\n", dllPath, GetLastError());
        return 1;
    }

    DllGetClassObjectFunc getClassObject =
        (DllGetClassObjectFunc)GetProcAddress(dll, "DllGetClassObject");
    if (getClassObject == NULL)
    {
        fwprintf(stderr, L"FAILED GetProcAddress(DllGetClassObject)\n");
        return 1;
    }

    IClassFactory* factory = NULL;
    hr = getClassObject(preview ? CLSID_SvgPreviewHandler :
                        props ? CLSID_SvgPropertyHandler : CLSID_SvgPreviewThumbnailProvider,
                        IID_PPV_ARGS(&factory));
    if (FAILED(hr))
        return Fail(L"DllGetClassObject", hr);

    IInitializeWithStream* init = NULL;
    hr = factory->CreateInstance(NULL, IID_PPV_ARGS(&init));
    factory->Release();
    if (FAILED(hr))
        return Fail(L"CreateInstance(IInitializeWithStream)", hr);

    IStream* stream = NULL;
    hr = SHCreateStreamOnFileEx(svgPath, STGM_READ | STGM_SHARE_DENY_WRITE,
                                FILE_ATTRIBUTE_NORMAL, FALSE, NULL, &stream);
    if (FAILED(hr))
        return Fail(L"SHCreateStreamOnFileEx", hr);

    hr = init->Initialize(stream, STGM_READ);
    stream->Release();
    if (FAILED(hr))
        return Fail(L"IInitializeWithStream::Initialize", hr);

    if (props)
    {
        int result = RunProps(init);
        init->Release();
        return result;
    }

    if (preview)
    {
        int result = RunPreview(init, size, pngPath);
        init->Release();
        if (result == 0)
            wprintf(L"OK: %s\n", pngPath);
        return result;
    }

    IThumbnailProvider* provider = NULL;
    hr = init->QueryInterface(IID_PPV_ARGS(&provider));
    init->Release();
    if (FAILED(hr))
        return Fail(L"QueryInterface(IThumbnailProvider)", hr);

    HBITMAP bitmap = NULL;
    WTS_ALPHATYPE alphaType;
    hr = provider->GetThumbnail(size, &bitmap, &alphaType);
    provider->Release();
    if (hr != S_OK || bitmap == NULL)
        return Fail(L"IThumbnailProvider::GetThumbnail", hr);

    BITMAP bm;
    GetObject(bitmap, sizeof(bm), &bm);
    wprintf(L"Thumbnail: %ldx%ld, alpha type %d\n",
            bm.bmWidth, bm.bmHeight, (int)alphaType);

    if (SavePng(bitmap, PixelFormat32bppARGB, pngPath) != 0)
        return 1;

    DeleteObject(bitmap);
    Gdiplus::GdiplusShutdown(gdiplusToken);
    CoUninitialize();

    wprintf(L"OK: %s\n", pngPath);
    return 0;
}
