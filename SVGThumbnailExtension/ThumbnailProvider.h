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
#pragma once

#include "Common.h"

#include <resvg.h>

#include <memory>

// Rendering shared by the thumbnail provider, the preview handler, the
// property handler and "Copy as PNG".

// Shared, so a parse or render that ran past its time limit can keep using
// the tree on its worker thread after the caller has given up.
typedef std::shared_ptr<resvg_render_tree> SvgTree;

// Time limits for one parse and one render, in milliseconds.
const DWORD kParseTimeoutMs = 5000;
const DWORD kRenderTimeoutMs = 5000;

// Reads the whole stream (SVG or SVGZ) and parses it into *tree.
HRESULT ParseSvgStream(IStream* pstm, SvgTree* tree);

// Scale and pixel size that fit the document into maxWidth x maxHeight,
// keeping its aspect ratio. False if the document or the box is empty.
bool FitSvg(const resvg_render_tree* tree, LONG maxWidth, LONG maxHeight,
            double* scale, LONG* width, LONG* height);

// Renders into a new top-down 32bpp DIB of width x height, as resvg leaves it:
// premultiplied RGBA. *bits points at the pixels. NULL on failure or timeout.
HBITMAP RenderSvgDib(const SvgTree& tree, resvg_transform transform,
                     LONG width, LONG height, unsigned char** bits);

// Renders the whole document fitted into size x size as straight
// (not premultiplied) BGRA. NULL on failure or timeout.
HBITMAP RenderSvgThumbnail(const SvgTree& tree, LONG size);

// Composites a RenderSvgThumbnail bitmap over the background the user chose
// for thumbnails (registry value ThumbnailBackground), if any.
void ApplyThumbnailBackground(HBITMAP bitmap);

class CThumbnailProvider : public IThumbnailProvider, IObjectWithSite, IInitializeWithStream
{
private:
    LONG m_cRef;
    IUnknown* m_pSite;
    SvgTree m_tree;

    ~CThumbnailProvider();

public:
    CThumbnailProvider();

    // Helper
    static HRESULT QueryInterfaceFactory(REFIID, void**);

    //  IUnknown methods
    STDMETHOD(QueryInterface)(REFIID, void**);
    STDMETHOD_(ULONG, AddRef)();
    STDMETHOD_(ULONG, Release)();

    //  IInitializeWithSteam methods
    STDMETHOD(Initialize)(IStream*, DWORD);

    //  IThumbnailProvider methods
    STDMETHOD(GetThumbnail)(UINT, HBITMAP*, WTS_ALPHATYPE*);

    //  IObjectWithSite methods
    STDMETHOD(GetSite)(REFIID, void**);
    STDMETHOD(SetSite)(IUnknown*);
};
