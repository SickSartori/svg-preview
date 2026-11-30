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
#include "PropertyHandler.h"
#include "ThumbnailProvider.h"

#include <cmath>
#include <propkey.h>
#include <propvarutil.h>

CPropertyHandler::CPropertyHandler()
{
    DllAddRef();
    m_cRef = 1;
    m_store = NULL;
}

CPropertyHandler::~CPropertyHandler()
{
    if (m_store)
    {
        m_store->Release();
    }
    DllRelease();
}

HRESULT CPropertyHandler::QueryInterfaceFactory(REFIID riid, void** ppvObject)
{
    *ppvObject = NULL;

    CPropertyHandler* handler = new CPropertyHandler();
    if (handler == nullptr)
    {
        return E_OUTOFMEMORY;
    }

    auto result = handler->QueryInterface(riid, ppvObject);

    handler->Release();

    return result;
}

STDMETHODIMP CPropertyHandler::QueryInterface(REFIID riid, void** ppvObject)
{
    static const QITAB qit[] =
    {
        QITABENT(CPropertyHandler, IPropertyStore),
        QITABENT(CPropertyHandler, IPropertyStoreCapabilities),
        QITABENT(CPropertyHandler, IInitializeWithStream),
        {0},
    };
    return QISearch(this, qit, riid, ppvObject);
}

STDMETHODIMP_(ULONG) CPropertyHandler::AddRef()
{
    return (ULONG)InterlockedIncrement(&m_cRef);
}

STDMETHODIMP_(ULONG) CPropertyHandler::Release()
{
    LONG cRef = InterlockedDecrement(&m_cRef);
    if (0 == cRef)
        delete this;
    return (ULONG)cRef;
}

STDMETHODIMP CPropertyHandler::Initialize(IStream* pstm, DWORD grfMode)
{
    UNREFERENCED_PARAMETER(grfMode);

    if (m_store)
    {
        return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
    }

    SvgTree tree;
    HRESULT hr = ParseSvgStream(pstm, &tree);
    if (FAILED(hr))
    {
        return hr;
    }

    // resvg's size is in CSS pixels, after units and viewBox are resolved.
    const resvg_size size = resvg_get_image_size(tree.get());
    const ULONG width = (ULONG)(std::max)(0l, std::lround(size.width));
    const ULONG height = (ULONG)(std::max)(0l, std::lround(size.height));

    IPropertyStore* store = NULL;
    hr = PSCreateMemoryPropertyStore(IID_PPV_ARGS(&store));
    if (FAILED(hr))
    {
        return hr;
    }

    WCHAR dimensions[64];
    StringCchPrintfW(dimensions, ARRAYSIZE(dimensions), L"%lu x %lu", width, height);

    PROPVARIANT value;
    InitPropVariantFromUInt32(width, &value);
    hr = store->SetValue(PKEY_Image_HorizontalSize, value);
    if (SUCCEEDED(hr))
    {
        InitPropVariantFromUInt32(height, &value);
        hr = store->SetValue(PKEY_Image_VerticalSize, value);
    }
    if (SUCCEEDED(hr) && SUCCEEDED(hr = InitPropVariantFromString(dimensions, &value)))
    {
        hr = store->SetValue(PKEY_Image_Dimensions, value);
        PropVariantClear(&value);
    }
    if (FAILED(hr))
    {
        store->Release();
        return hr;
    }

    m_store = store;
    return S_OK;
}

STDMETHODIMP CPropertyHandler::GetCount(DWORD* cProps)
{
    *cProps = 0;
    return m_store ? m_store->GetCount(cProps) : S_OK;
}

STDMETHODIMP CPropertyHandler::GetAt(DWORD iProp, PROPERTYKEY* pkey)
{
    return m_store ? m_store->GetAt(iProp, pkey) : E_INVALIDARG;
}

STDMETHODIMP CPropertyHandler::GetValue(REFPROPERTYKEY key, PROPVARIANT* pv)
{
    if (!m_store)
    {
        PropVariantInit(pv);
        return S_OK;
    }
    return m_store->GetValue(key, pv);
}

STDMETHODIMP CPropertyHandler::SetValue(REFPROPERTYKEY key, REFPROPVARIANT propvar)
{
    UNREFERENCED_PARAMETER(key);
    UNREFERENCED_PARAMETER(propvar);
    return STG_E_ACCESSDENIED;
}

STDMETHODIMP CPropertyHandler::Commit()
{
    return STG_E_ACCESSDENIED;
}

STDMETHODIMP CPropertyHandler::IsPropertyWritable(REFPROPERTYKEY key)
{
    UNREFERENCED_PARAMETER(key);
    return S_FALSE;
}
