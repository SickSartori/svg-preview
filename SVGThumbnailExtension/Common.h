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
#ifndef SVGTHUMBNAILEXTENSION_GLOBAL_H
#define SVGTHUMBNAILEXTENSION_GLOBAL_H

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <strsafe.h>

STDAPI_(ULONG) DllAddRef();
STDAPI_(ULONG) DllRelease();
STDAPI_(HINSTANCE) DllInstance();

// SVG Preview thumbnail provider.
// This CLSID is distinct from the upstream SVG See one on purpose, so both
// products can be installed without clobbering each other's registration.
// {927C8F59-C5EA-488C-995E-A61AF402DF7D}
#define szCLSID_SampleThumbnailProvider L"{927C8F59-C5EA-488C-995E-A61AF402DF7D}"
DEFINE_GUID(CLSID_SampleThumbnailProvider,
            0x927c8f59, 0xc5ea, 0x488c, 0x99, 0x5e, 0xa6, 0x1a, 0xf4, 0x02, 0xdf, 0x7d);

// SVG Preview preview pane handler.
// {A7E9C557-3F9E-44C3-B4E0-10C59FF6DDD4}
#define szCLSID_SvgPreviewHandler L"{A7E9C557-3F9E-44C3-B4E0-10C59FF6DDD4}"
DEFINE_GUID(CLSID_SvgPreviewHandler,
            0xa7e9c557, 0x3f9e, 0x44c3, 0xb4, 0xe0, 0x10, 0xc5, 0x9f, 0xf6, 0xdd, 0xd4);

// SVG Preview property handler (width and height).
// {D6EF3051-21E8-4D5B-BE45-66D97E6E6C03}
#define szCLSID_SvgPropertyHandler L"{D6EF3051-21E8-4D5B-BE45-66D97E6E6C03}"
DEFINE_GUID(CLSID_SvgPropertyHandler,
            0xd6ef3051, 0x21e8, 0x4d5b, 0xbe, 0x45, 0x66, 0xd9, 0x7e, 0x6e, 0x6c, 0x03);

#endif // SVGTHUMBNAILEXTENSION_GLOBAL_H
