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
#define INITGUID
#include "Logging.h"
#include "Registry.h"

HINSTANCE g_hinstDll = NULL;
LONG g_cRef = 0;

// Shell extension slot of preview handlers under <ext>\shellex.
#define szPreviewHandlerShellEx L"{8895b1c6-b41f-4c1c-a562-0d564250836f}"
// prevhost.exe, the surrogate that hosts preview handlers of Explorer's own bitness.
#define szAppID_PreviewHost L"{6d2b5079-2f0b-48dd-ab7f-97cec514d30b}"
#define szPreviewHandlersKey L"Software\\Microsoft\\Windows\\CurrentVersion\\PreviewHandlers"

BOOL APIENTRY DllMain(HINSTANCE hinstDll,
                      DWORD dwReason,
                      LPVOID pvReserved)
{
    UNREFERENCED_PARAMETER(pvReserved);
    switch (dwReason)
    {
    case DLL_PROCESS_ATTACH:
        debugLog << "DLL_PROCESS_ATTACH";
        g_hinstDll = hinstDll;
        // No per-thread initialization is needed.
        DisableThreadLibraryCalls(hinstDll);
        break;
    }
    return TRUE;
}

STDAPI_(HINSTANCE) DllInstance()
{
    return g_hinstDll;
}

STDAPI DllCanUnloadNow()
{
    return g_cRef ? S_FALSE : S_OK;
}

STDAPI_(ULONG) DllAddRef()
{
    LONG cRef = InterlockedIncrement(&g_cRef);
    return cRef;
}

STDAPI_(ULONG) DllRelease()
{
    LONG cRef = InterlockedDecrement(&g_cRef);
    if (0 > cRef)
        cRef = 0;
    return cRef;
}

STDAPI DllRegisterServer()
{
    debugLog << "Enter: DLLRegisterServer";
    WCHAR szModule[MAX_PATH];

    ZeroMemory(szModule, sizeof(szModule));
    GetModuleFileName(g_hinstDll, szModule, ARRAYSIZE(szModule));

    REGKEY_SUBKEY_AND_VALUE keys[] = {
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SampleThumbnailProvider, NULL, REG_SZ, (DWORD_PTR)L"SvgPreview"},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SampleThumbnailProvider L"\\InprocServer32", NULL, REG_SZ, (DWORD_PTR)szModule},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SampleThumbnailProvider L"\\InprocServer32", L"ThreadingModel", REG_SZ, (DWORD_PTR)L"Apartment"},
        {HKEY_CLASSES_ROOT, L".SVG\\shellex\\{E357FCCD-A995-4576-B01F-234630154E96}", NULL, REG_SZ, (DWORD_PTR)szCLSID_SampleThumbnailProvider},
        {HKEY_CLASSES_ROOT, L".SVGZ\\shellex\\{E357FCCD-A995-4576-B01F-234630154E96}", NULL, REG_SZ, (DWORD_PTR)szCLSID_SampleThumbnailProvider},
        // Preview pane handler, hosted out of process by prevhost.exe (the AppID).
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPreviewHandler, NULL, REG_SZ, (DWORD_PTR)L"SVG Preview"},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPreviewHandler, L"DisplayName", REG_SZ, (DWORD_PTR)L"SVG Preview"},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPreviewHandler, L"AppID", REG_SZ, (DWORD_PTR)szAppID_PreviewHost},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPreviewHandler L"\\InprocServer32", NULL, REG_SZ, (DWORD_PTR)szModule},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPreviewHandler L"\\InprocServer32", L"ThreadingModel", REG_SZ, (DWORD_PTR)L"Apartment"},
        {HKEY_CLASSES_ROOT, L".SVG\\shellex\\" szPreviewHandlerShellEx, NULL, REG_SZ, (DWORD_PTR)szCLSID_SvgPreviewHandler},
        {HKEY_CLASSES_ROOT, L".SVGZ\\shellex\\" szPreviewHandlerShellEx, NULL, REG_SZ, (DWORD_PTR)szCLSID_SvgPreviewHandler},
        {HKEY_LOCAL_MACHINE, szPreviewHandlersKey, szCLSID_SvgPreviewHandler, REG_SZ, (DWORD_PTR)L"SVG Preview"}
    };


    auto result = CreateRegistryKeys(keys, ARRAYSIZE(keys));

    debugLog << "Leaving: DLLRegisterServer";

    return result;
}

STDAPI DllUnregisterServer()
{
    debugLog << "Enter: DLLUnregisterServer";

    REGKEY_SUBKEY keys[] = {
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SampleThumbnailProvider},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPreviewHandler}
    };
    auto result = DeleteRegistryKeys(keys, ARRAYSIZE(keys));

    // Remove the preview handler association unless another handler has taken it over since.
    for (LPCWSTR key : {L".SVG\\shellex\\" szPreviewHandlerShellEx, L".SVGZ\\shellex\\" szPreviewHandlerShellEx})
    {
        WCHAR value[64] = {0};
        DWORD cb = sizeof(value);
        if (SHGetValue(HKEY_CLASSES_ROOT, key, NULL, NULL, value, &cb) == ERROR_SUCCESS &&
            lstrcmpiW(value, szCLSID_SvgPreviewHandler) == 0)
        {
            SHDeleteKey(HKEY_CLASSES_ROOT, key);
        }
    }
    SHDeleteValue(HKEY_LOCAL_MACHINE, szPreviewHandlersKey, szCLSID_SvgPreviewHandler);

    debugLog << "Leaving: DLLUnregisterServer";
    return result;
}
