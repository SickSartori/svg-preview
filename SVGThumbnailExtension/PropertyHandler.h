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

#include <propsys.h>

// Read-only property handler: the document's width and height in pixels, as
// System.Image.HorizontalSize, VerticalSize and Dimensions, for Explorer's
// Details view, details pane, tooltips and Properties dialog.
class CPropertyHandler : public IPropertyStore, IPropertyStoreCapabilities, IInitializeWithStream
{
private:
    LONG m_cRef;
    IPropertyStore* m_store;

    ~CPropertyHandler();

public:
    CPropertyHandler();

    // Helper
    static HRESULT QueryInterfaceFactory(REFIID, void**);

    //  IUnknown methods
    STDMETHOD(QueryInterface)(REFIID, void**);
    STDMETHOD_(ULONG, AddRef)();
    STDMETHOD_(ULONG, Release)();

    //  IInitializeWithStream methods
    STDMETHOD(Initialize)(IStream*, DWORD);

    //  IPropertyStore methods
    STDMETHOD(GetCount)(DWORD*);
    STDMETHOD(GetAt)(DWORD, PROPERTYKEY*);
    STDMETHOD(GetValue)(REFPROPERTYKEY, PROPVARIANT*);
    STDMETHOD(SetValue)(REFPROPERTYKEY, REFPROPVARIANT);
    STDMETHOD(Commit)();

    //  IPropertyStoreCapabilities methods
    STDMETHOD(IsPropertyWritable)(REFPROPERTYKEY);
};
