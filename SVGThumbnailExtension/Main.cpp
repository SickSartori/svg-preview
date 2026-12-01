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

#include <string>

HINSTANCE g_hinstDll = NULL;
LONG g_cRef = 0;

// Shell extension slot of preview handlers under <ext>\shellex.
#define szPreviewHandlerShellEx L"{8895b1c6-b41f-4c1c-a562-0d564250836f}"
// prevhost.exe, the surrogate that hosts preview handlers of Explorer's own bitness.
#define szAppID_PreviewHost L"{6d2b5079-2f0b-48dd-ab7f-97cec514d30b}"
#define szPreviewHandlersKey L"Software\\Microsoft\\Windows\\CurrentVersion\\PreviewHandlers"
#define szPropertyHandlersKey L"Software\\Microsoft\\Windows\\CurrentVersion\\PropertySystem\\PropertyHandlers\\"

// Which properties Explorer shows for SVG files: details pane, tooltip and
// the Details tab of the Properties dialog.
#define szPreviewDetails L"prop:System.Image.Dimensions;System.Size;System.DateModified;System.DateCreated"
#define szInfoTip L"prop:System.ItemTypeText;System.Image.Dimensions;System.Size;System.DateModified"
#define szFullDetails L"prop:System.PropGroup.Image;System.Image.Dimensions;System.Image.HorizontalSize;" \
    L"System.Image.VerticalSize;System.PropGroup.FileSystem;System.ItemNameDisplay;System.ItemTypeText;" \
    L"System.ItemFolderPathDisplay;System.Size;System.DateCreated;System.DateModified;System.FileAttributes"

// Context menu verb of "Copy as PNG", under SystemFileAssociations\<ext>\shell.
#define szCopyAsPngVerb L"SvgPreview.CopyAsPng"

namespace {

// Deletes a key, or a value when valueName is set, only while it still holds
// ours: another program may have taken it over since we registered.
void DeleteIfOurs(HKEY root, LPCWSTR key, LPCWSTR valueName, LPCWSTR ours)
{
    WCHAR value[1024] = {0};
    DWORD cb = sizeof(value);
    if (SHGetValue(root, key, valueName, NULL, value, &cb) == ERROR_SUCCESS &&
        lstrcmpiW(value, ours) == 0)
    {
        if (valueName)
            SHDeleteValue(root, key, valueName);
        else
            SHDeleteKey(root, key);
    }
}

} // namespace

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
        {HKEY_LOCAL_MACHINE, szPreviewHandlersKey, szCLSID_SvgPreviewHandler, REG_SZ, (DWORD_PTR)L"SVG Preview"},
        // Property handler (width and height), and where Explorer shows them.
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPropertyHandler, NULL, REG_SZ, (DWORD_PTR)L"SVG Preview Property Handler"},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPropertyHandler L"\\InprocServer32", NULL, REG_SZ, (DWORD_PTR)szModule},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPropertyHandler L"\\InprocServer32", L"ThreadingModel", REG_SZ, (DWORD_PTR)L"Apartment"},
        {HKEY_LOCAL_MACHINE, szPropertyHandlersKey L".svg", NULL, REG_SZ, (DWORD_PTR)szCLSID_SvgPropertyHandler},
        {HKEY_LOCAL_MACHINE, szPropertyHandlersKey L".svgz", NULL, REG_SZ, (DWORD_PTR)szCLSID_SvgPropertyHandler},
        {HKEY_CLASSES_ROOT, L"SystemFileAssociations\\.svg", L"PreviewDetails", REG_SZ, (DWORD_PTR)szPreviewDetails},
        {HKEY_CLASSES_ROOT, L"SystemFileAssociations\\.svg", L"InfoTip", REG_SZ, (DWORD_PTR)szInfoTip},
        {HKEY_CLASSES_ROOT, L"SystemFileAssociations\\.svg", L"FullDetails", REG_SZ, (DWORD_PTR)szFullDetails},
        {HKEY_CLASSES_ROOT, L"SystemFileAssociations\\.svgz", L"PreviewDetails", REG_SZ, (DWORD_PTR)szPreviewDetails},
        {HKEY_CLASSES_ROOT, L"SystemFileAssociations\\.svgz", L"InfoTip", REG_SZ, (DWORD_PTR)szInfoTip},
        {HKEY_CLASSES_ROOT, L"SystemFileAssociations\\.svgz", L"FullDetails", REG_SZ, (DWORD_PTR)szFullDetails}
    };


    auto result = CreateRegistryKeys(keys, ARRAYSIZE(keys));

    // "Copy as PNG" submenu: rundll32 calls CopyAsPngW in this DLL. Subkey
    // names sort in menu order. Shown under "Show more options" on Windows 11.
    WCHAR rundll32[MAX_PATH];
    GetSystemDirectoryW(rundll32, ARRAYSIZE(rundll32));
    PathAppendW(rundll32, L"rundll32.exe");
    const struct { LPCWSTR key; LPCWSTR label; LPCWSTR size; } sizes[] = {
        {L"a256", L"256 px", L"256"}, {L"b512", L"512 px", L"512"},
        {L"c1024", L"1024 px", L"1024"}, {L"d2048", L"2048 px", L"2048"},
    };
    for (LPCWSTR ext : {L".svg", L".svgz"})
    {
        const std::wstring verb = std::wstring(L"SystemFileAssociations\\") + ext + L"\\shell\\" szCopyAsPngVerb;
        REGKEY_SUBKEY_AND_VALUE verbKeys[] = {
            {HKEY_CLASSES_ROOT, verb.c_str(), L"MUIVerb", REG_SZ, (DWORD_PTR)L"Copy as PNG"},
            {HKEY_CLASSES_ROOT, verb.c_str(), L"SubCommands", REG_SZ, (DWORD_PTR)L""},
            {HKEY_CLASSES_ROOT, verb.c_str(), L"MultiSelectModel", REG_SZ, (DWORD_PTR)L"Single"},
        };
        HRESULT hr = CreateRegistryKeys(verbKeys, ARRAYSIZE(verbKeys));
        for (const auto& size : sizes)
        {
            const std::wstring item = verb + L"\\shell\\" + size.key;
            const std::wstring command = item + L"\\command";
            const std::wstring line = std::wstring(L"\"") + rundll32 + L"\" \"" + szModule +
                                      L"\",CopyAsPng " + size.size + L" \"%1\"";
            REGKEY_SUBKEY_AND_VALUE itemKeys[] = {
                {HKEY_CLASSES_ROOT, item.c_str(), L"MUIVerb", REG_SZ, (DWORD_PTR)size.label},
                {HKEY_CLASSES_ROOT, command.c_str(), NULL, REG_SZ, (DWORD_PTR)line.c_str()},
            };
            if (SUCCEEDED(hr))
                hr = CreateRegistryKeys(itemKeys, ARRAYSIZE(itemKeys));
        }
        if (FAILED(hr))
            result = hr;
    }

    debugLog << "Leaving: DLLRegisterServer";

    return result;
}

STDAPI DllUnregisterServer()
{
    debugLog << "Enter: DLLUnregisterServer";

    REGKEY_SUBKEY keys[] = {
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SampleThumbnailProvider},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPreviewHandler},
        {HKEY_CLASSES_ROOT, L"CLSID\\" szCLSID_SvgPropertyHandler}
    };
    auto result = DeleteRegistryKeys(keys, ARRAYSIZE(keys));

    // Remove the associations unless another handler has taken them over since.
    for (LPCWSTR key : {L".SVG\\shellex\\" szPreviewHandlerShellEx, L".SVGZ\\shellex\\" szPreviewHandlerShellEx})
    {
        DeleteIfOurs(HKEY_CLASSES_ROOT, key, NULL, szCLSID_SvgPreviewHandler);
    }
    SHDeleteValue(HKEY_LOCAL_MACHINE, szPreviewHandlersKey, szCLSID_SvgPreviewHandler);
    for (LPCWSTR key : {szPropertyHandlersKey L".svg", szPropertyHandlersKey L".svgz"})
    {
        DeleteIfOurs(HKEY_LOCAL_MACHINE, key, NULL, szCLSID_SvgPropertyHandler);
    }
    for (LPCWSTR key : {L"SystemFileAssociations\\.svg", L"SystemFileAssociations\\.svgz"})
    {
        DeleteIfOurs(HKEY_CLASSES_ROOT, key, L"PreviewDetails", szPreviewDetails);
        DeleteIfOurs(HKEY_CLASSES_ROOT, key, L"InfoTip", szInfoTip);
        DeleteIfOurs(HKEY_CLASSES_ROOT, key, L"FullDetails", szFullDetails);
    }
    SHDeleteKey(HKEY_CLASSES_ROOT, L"SystemFileAssociations\\.svg\\shell\\" szCopyAsPngVerb);
    SHDeleteKey(HKEY_CLASSES_ROOT, L"SystemFileAssociations\\.svgz\\shell\\" szCopyAsPngVerb);

    debugLog << "Leaving: DLLUnregisterServer";
    return result;
}
