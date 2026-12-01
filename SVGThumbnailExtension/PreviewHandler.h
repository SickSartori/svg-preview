/*
 * SVG Preview - SVG thumbnails for Windows Explorer.
 * Copyright (C) 2026 Gabriel Sartori.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version. See LICENSE.md for the full text.
 */
#pragma once

#include "Common.h"

#include "ThumbnailProvider.h"

// Explorer preview pane handler: shows the SVG fitted to the pane, centred on
// a checkerboard so transparent areas are visible.
class CPreviewHandler : public IPreviewHandler, IOleWindow, IObjectWithSite, IInitializeWithStream
{
private:
    LONG m_cRef;
    IUnknown* m_pSite;
    SvgTree m_tree;
    HWND m_hwndParent;
    RECT m_rc;
    HWND m_hwndPreview;

    ~CPreviewHandler();
    void UpdatePreview();
    void DestroyPreview();

public:
    CPreviewHandler();

    // Helper
    static HRESULT QueryInterfaceFactory(REFIID, void**);

    //  IUnknown methods
    STDMETHOD(QueryInterface)(REFIID, void**);
    STDMETHOD_(ULONG, AddRef)();
    STDMETHOD_(ULONG, Release)();

    //  IInitializeWithStream methods
    STDMETHOD(Initialize)(IStream*, DWORD);

    //  IPreviewHandler methods
    STDMETHOD(SetWindow)(HWND, const RECT*);
    STDMETHOD(SetRect)(const RECT*);
    STDMETHOD(DoPreview)();
    STDMETHOD(Unload)();
    STDMETHOD(SetFocus)();
    STDMETHOD(QueryFocus)(HWND*);
    STDMETHOD(TranslateAccelerator)(MSG*);

    //  IOleWindow methods
    STDMETHOD(GetWindow)(HWND*);
    STDMETHOD(ContextSensitiveHelp)(BOOL);

    //  IObjectWithSite methods
    STDMETHOD(GetSite)(REFIID, void**);
    STDMETHOD(SetSite)(IUnknown*);
};
