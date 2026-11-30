/*
 * SVG Preview - SVG thumbnails for Windows Explorer.
 * Copyright (C) 2026 Gabriel Sartori.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version. See LICENSE.md for the full text.
 */
// "Copy as PNG" in Explorer's context menu. The verb runs
//   rundll32.exe "<SvgPreview.dll>",CopyAsPng <size> "<file>"
// which renders the file with its longest side at <size> pixels and puts it
// on the clipboard as PNG (with transparency) and as a DIB on white.
#include "Common.h"
#include "ThumbnailProvider.h"

#include <wincodec.h>

#include <cwctype>
#include <string>

namespace {

const LONG kMaxCopySize = 4096;

// Encodes straight BGRA pixels as a PNG in a movable global memory block.
HGLOBAL EncodePng(const unsigned char* bits, LONG width, LONG height)
{
    IWICImagingFactory* factory = NULL;
    IWICBitmap* bitmap = NULL;
    IStream* stream = NULL;
    IWICBitmapEncoder* encoder = NULL;
    IWICBitmapFrameEncode* frame = NULL;
    HGLOBAL result = NULL;

    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr))
        hr = factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppBGRA,
                                             width * 4, (UINT)(width * height * 4),
                                             const_cast<BYTE*>(bits), &bitmap);
    if (SUCCEEDED(hr))
        hr = CreateStreamOnHGlobal(NULL, FALSE, &stream);
    if (SUCCEEDED(hr))
        hr = factory->CreateEncoder(GUID_ContainerFormatPng, NULL, &encoder);
    if (SUCCEEDED(hr))
        hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr))
        hr = encoder->CreateNewFrame(&frame, NULL);
    if (SUCCEEDED(hr))
        hr = frame->Initialize(NULL);
    if (SUCCEEDED(hr))
        hr = frame->WriteSource(bitmap, NULL);
    if (SUCCEEDED(hr))
        hr = frame->Commit();
    if (SUCCEEDED(hr))
        hr = encoder->Commit();
    if (SUCCEEDED(hr))
        hr = GetHGlobalFromStream(stream, &result);

    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    if (bitmap) bitmap->Release();
    if (factory) factory->Release();
    if (FAILED(hr) && result)
    {
        GlobalFree(result);
        result = NULL;
    }
    return result;
}

// A packed bottom-up 32bpp DIB of the image over white, for programs that do
// not read the PNG format (Paint, older Office).
HGLOBAL MakeDibOnWhite(const unsigned char* bits, LONG width, LONG height)
{
    const size_t pixelBytes = (size_t)width * (size_t)height * 4;
    HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + pixelBytes);
    if (block == NULL)
        return NULL;

    BITMAPINFOHEADER* header = static_cast<BITMAPINFOHEADER*>(GlobalLock(block));
    ZeroMemory(header, sizeof(*header));
    header->biSize = sizeof(BITMAPINFOHEADER);
    header->biWidth = width;
    header->biHeight = height;
    header->biPlanes = 1;
    header->biBitCount = 32;
    header->biCompression = BI_RGB;
    header->biSizeImage = (DWORD)pixelBytes;

    unsigned char* out = reinterpret_cast<unsigned char*>(header + 1);
    for (LONG y = 0; y < height; y++)
    {
        const unsigned char* src = bits + (size_t)y * width * 4;
        unsigned char* dst = out + (size_t)(height - 1 - y) * width * 4;
        for (LONG x = 0; x < width; x++, src += 4, dst += 4)
        {
            const unsigned a = src[3];
            for (int c = 0; c < 3; c++)
                dst[c] = (unsigned char)((src[c] * a + 255 * (255 - a) + 127) / 255);
            dst[3] = 0;
        }
    }
    GlobalUnlock(block);
    return block;
}

bool PutOnClipboard(HGLOBAL png, HGLOBAL dib)
{
    // SetClipboardData fails for a clipboard opened without an owner window.
    HWND owner = CreateWindowExW(0, L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE,
                                 NULL, DllInstance(), NULL);
    if (owner == NULL)
        return false;

    // Another program may hold the clipboard for a moment.
    bool opened = false;
    for (int attempt = 0; attempt < 10 && !(opened = OpenClipboard(owner) != FALSE); attempt++)
        Sleep(50);

    bool ok = false;
    if (opened)
    {
        EmptyClipboard();
        ok = SetClipboardData(RegisterClipboardFormatW(L"PNG"), png) != NULL;
        if (ok)
            png = NULL; // owned by the clipboard now
        if (SetClipboardData(CF_DIB, dib) != NULL)
            dib = NULL;
        else
            ok = false;
        CloseClipboard();
    }
    if (png) GlobalFree(png);
    if (dib) GlobalFree(dib);
    DestroyWindow(owner);
    return ok;
}

void ShowError(HWND hwnd, LPCWSTR message)
{
    MessageBoxW(hwnd, message, L"SVG Preview", MB_OK | MB_ICONWARNING);
}

} // namespace

// rundll32 entry point: CopyAsPng <size> <path>. The path may be quoted.
extern "C" void CALLBACK CopyAsPngW(HWND hwnd, HINSTANCE hinst, LPWSTR cmdLine, int nCmdShow)
{
    UNREFERENCED_PARAMETER(hinst);
    UNREFERENCED_PARAMETER(nCmdShow);

    wchar_t* rest = NULL;
    const long size = wcstol(cmdLine ? cmdLine : L"", &rest, 10);
    std::wstring path(rest ? rest : L"");
    while (!path.empty() && iswspace(path.front()))
        path.erase(0, 1);
    while (!path.empty() && iswspace(path.back()))
        path.pop_back();
    if (path.size() >= 2 && path.front() == L'"' && path.back() == L'"')
        path = path.substr(1, path.size() - 2);
    if (size < 1 || size > kMaxCopySize || path.empty())
    {
        ShowError(hwnd, L"Usage: CopyAsPng <size 1-4096> <file>");
        return;
    }

    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)))
        return;

    IStream* stream = NULL;
    SvgTree tree;
    HRESULT hr = SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_WRITE,
                                        FILE_ATTRIBUTE_NORMAL, FALSE, NULL, &stream);
    if (SUCCEEDED(hr))
    {
        hr = ParseSvgStream(stream, &tree);
        stream->Release();
    }

    HBITMAP bitmap = SUCCEEDED(hr) ? RenderSvgThumbnail(tree, size) : NULL;
    DIBSECTION dib;
    if (bitmap == NULL || GetObject(bitmap, sizeof(dib), &dib) == 0)
    {
        ShowError(hwnd, L"This SVG could not be rendered (it may be invalid, or too complex to finish within the time limit).");
    }
    else
    {
        const unsigned char* bits = static_cast<const unsigned char*>(dib.dsBm.bmBits);
        const LONG width = dib.dsBm.bmWidth, height = dib.dsBm.bmHeight;
        HGLOBAL png = EncodePng(bits, width, height);
        HGLOBAL onWhite = MakeDibOnWhite(bits, width, height);
        if (png == NULL || onWhite == NULL)
        {
            if (png) GlobalFree(png);
            if (onWhite) GlobalFree(onWhite);
            ShowError(hwnd, L"Not enough memory to copy the image.");
        }
        else if (!PutOnClipboard(png, onWhite))
        {
            ShowError(hwnd, L"The clipboard is in use by another program. Try again.");
        }
    }
    if (bitmap)
        DeleteObject(bitmap);
    CoUninitialize();
}
