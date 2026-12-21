// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "MdlThumbnailProvider.h"

#include "core/mdl/StudioModel.h"
#include "core/mdl/StudioThumbnail.h"
#include "utils/FileIO.h"

#include <shlobj.h> // SHChangeNotify
#include <shlwapi.h>
#include <algorithm>
#include <string>
#include <vector>

#pragma comment(lib, "shlwapi.lib")

// CLSID: {7B1E5C42-9D3A-4F68-A7C5-2E90D4B61F83}
const CLSID CLSID_MdlThumbnailProvider = { 0x7b1e5c42, 0x9d3a, 0x4f68, { 0xa7, 0xc5, 0x2e, 0x90, 0xd4, 0xb6, 0x1f, 0x83 } };

static HINSTANCE g_hInst = NULL;
static long g_cDllRefs = 0;

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    switch (ul_reason_for_call)
    {
    case DLL_PROCESS_ATTACH:
        g_hInst = hModule;
        DisableThreadLibraryCalls(hModule);
        break;
    case DLL_PROCESS_DETACH:
        break;
    }
    return TRUE;
}

CMdlThumbnailProvider::CMdlThumbnailProvider() : m_cRef(1)
{
    InterlockedIncrement(&g_cDllRefs);
}

CMdlThumbnailProvider::~CMdlThumbnailProvider()
{
    InterlockedDecrement(&g_cDllRefs);
}

// IUnknown
IFACEMETHODIMP CMdlThumbnailProvider::QueryInterface(REFIID riid, void** ppv)
{
    static const QITAB qit[] = {
        QITABENT(CMdlThumbnailProvider, IInitializeWithFile),
        QITABENT(CMdlThumbnailProvider, IThumbnailProvider),
        { 0 }
    };
    return QISearch(this, qit, riid, ppv);
}

IFACEMETHODIMP_(ULONG) CMdlThumbnailProvider::AddRef()
{
    return InterlockedIncrement(&m_cRef);
}

IFACEMETHODIMP_(ULONG) CMdlThumbnailProvider::Release()
{
    ULONG cRef = InterlockedDecrement(&m_cRef);
    if (cRef == 0)
    {
        delete this;
    }
    return cRef;
}

// IInitializeWithFile
IFACEMETHODIMP CMdlThumbnailProvider::Initialize(LPCWSTR pszFilePath, DWORD grfMode)
{
    if (pszFilePath == NULL)
        return E_INVALIDARG;

    m_path = pszFilePath;
    return S_OK;
}

// IThumbnailProvider
IFACEMETHODIMP CMdlThumbnailProvider::GetThumbnail(UINT cx, HBITMAP* phbmp, WTS_ALPHATYPE* pdwAlpha)
{
    if (phbmp == NULL || pdwAlpha == NULL)
        return E_INVALIDARG;

    *phbmp = NULL;
    *pdwAlpha = WTSAT_UNKNOWN;

    const int size = static_cast<int>(std::clamp(cx, 16u, 1024u));
    std::vector<uint32_t> pixels;
    try
    {
        StudioModel model;
        if (!m_path.empty() && model.Load(FileIO::fromPath(std::filesystem::path(m_path))))
            pixels = RenderStudioThumbnail(model, size);
    }
    catch (...)
    {
        // a broken file must not take Explorer down
    }
    if (pixels.empty())
        return E_FAIL;

    BITMAPINFO bmi = { 0 };
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* pBits = nullptr;
    HBITMAP hbmp = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &pBits, NULL, 0);
    if (!hbmp)
    {
        return E_FAIL;
    }

    // Copy decoded pixels into DIB section
    memcpy(pBits, pixels.data(), pixels.size() * sizeof(uint32_t));

    *phbmp = hbmp;
    *pdwAlpha = WTSAT_ARGB; // Use alpha channel transparency

    return S_OK;
}



CMdlThumbnailProviderFactory::CMdlThumbnailProviderFactory() : m_cRef(1)
{
    InterlockedIncrement(&g_cDllRefs);
}

CMdlThumbnailProviderFactory::~CMdlThumbnailProviderFactory()
{
    InterlockedDecrement(&g_cDllRefs);
}

// IUnknown
IFACEMETHODIMP CMdlThumbnailProviderFactory::QueryInterface(REFIID riid, void** ppv)
{
    static const QITAB qit[] = {
        QITABENT(CMdlThumbnailProviderFactory, IClassFactory),
        { 0 }
    };
    return QISearch(this, qit, riid, ppv);
}

IFACEMETHODIMP_(ULONG) CMdlThumbnailProviderFactory::AddRef()
{
    return InterlockedIncrement(&m_cRef);
}

IFACEMETHODIMP_(ULONG) CMdlThumbnailProviderFactory::Release()
{
    ULONG cRef = InterlockedDecrement(&m_cRef);
    if (cRef == 0)
    {
        delete this;
    }
    return cRef;
}

// IClassFactory
IFACEMETHODIMP CMdlThumbnailProviderFactory::CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv)
{
    if (pUnkOuter != NULL)
        return CLASS_E_NOAGGREGATION;

    CMdlThumbnailProvider* pProv = new (std::nothrow) CMdlThumbnailProvider();
    if (!pProv)
        return E_OUTOFMEMORY;

    HRESULT hr = pProv->QueryInterface(riid, ppv);
    pProv->Release();
    return hr;
}

IFACEMETHODIMP CMdlThumbnailProviderFactory::LockServer(BOOL fLock)
{
    if (fLock)
    {
        InterlockedIncrement(&g_cDllRefs);
    }
    else
    {
        InterlockedDecrement(&g_cDllRefs);
    }
    return S_OK;
}


STDAPI DllCanUnloadNow()
{
    return (g_cDllRefs == 0) ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv)
{
    if (ppv == NULL)
        return E_INVALIDARG;

    *ppv = NULL;

    if (IsEqualCLSID(rclsid, CLSID_MdlThumbnailProvider))
    {
        CMdlThumbnailProviderFactory* pFactory = new (std::nothrow) CMdlThumbnailProviderFactory();
        if (!pFactory)
            return E_OUTOFMEMORY;

        HRESULT hr = pFactory->QueryInterface(riid, ppv);
        pFactory->Release();
        return hr;
    }

    return CLASS_E_CLASSNOTAVAILABLE;
}

static HRESULT CreateRegistryKey(HKEY hKeyParent, LPCWSTR pszSubKey, LPCWSTR pszValueName, LPCWSTR pszValue)
{
    HKEY hKey = NULL;
    LSTATUS status = RegCreateKeyExW(hKeyParent, pszSubKey, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
    if (status != ERROR_SUCCESS)
    {
        return HRESULT_FROM_WIN32(status);
    }
    if (pszValue != NULL)
    {
        status = RegSetValueExW(hKey, pszValueName, 0, REG_SZ, (BYTE*)pszValue, (DWORD)(wcslen(pszValue) + 1) * sizeof(wchar_t));
    }
    RegCloseKey(hKey);
    return HRESULT_FROM_WIN32(status);
}

static HRESULT CreateRegistryDwordValue(HKEY hKeyParent, LPCWSTR pszSubKey, LPCWSTR pszValueName, DWORD dwValue)
{
    HKEY hKey = NULL;
    LSTATUS status = RegCreateKeyExW(hKeyParent, pszSubKey, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
    if (status != ERROR_SUCCESS)
    {
        return HRESULT_FROM_WIN32(status);
    }
    status = RegSetValueExW(hKey, pszValueName, 0, REG_DWORD, (BYTE*)&dwValue, sizeof(dwValue));
    RegCloseKey(hKey);
    return HRESULT_FROM_WIN32(status);
}

STDAPI DllRegisterServer()
{
    wchar_t szModule[MAX_PATH];
    if (GetModuleFileNameW(g_hInst, szModule, ARRAYSIZE(szModule)) == 0)
    {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    // Register CLSID under HKCU to avoid requiring Administrator privileges
    HRESULT hr = CreateRegistryKey(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{7B1E5C42-9D3A-4F68-A7C5-2E90D4B61F83}", NULL, L"Vortigaunt MDL Thumbnail Provider");
    if (SUCCEEDED(hr))
    {
        hr = CreateRegistryKey(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{7B1E5C42-9D3A-4F68-A7C5-2E90D4B61F83}\\InprocServer32", NULL, szModule);
    }
    if (SUCCEEDED(hr))
    {
        hr = CreateRegistryKey(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{7B1E5C42-9D3A-4F68-A7C5-2E90D4B61F83}\\InprocServer32", L"ThreadingModel", L"Apartment");
    }
    if (SUCCEEDED(hr))
    {
        // Disable process isolation to run in-process or avoid stream-only sandbox blockages
        hr = CreateRegistryDwordValue(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{7B1E5C42-9D3A-4F68-A7C5-2E90D4B61F83}", L"DisableProcessIsolation", 1);
    }

    // Register file association under HKCU
    if (SUCCEEDED(hr))
    {
        hr = CreateRegistryKey(HKEY_CURRENT_USER, L"Software\\Classes\\.mdl\\ShellEx\\{e357fccd-a995-4576-b01f-234630154e96}", NULL, L"{7B1E5C42-9D3A-4F68-A7C5-2E90D4B61F83}");
    }

    // Notify shell that association has changed
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);

    return hr;
}

STDAPI DllUnregisterServer()
{
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\.mdl\\ShellEx\\{e357fccd-a995-4576-b01f-234630154e96}");

    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{7B1E5C42-9D3A-4F68-A7C5-2E90D4B61F83}\\InprocServer32");
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{7B1E5C42-9D3A-4F68-A7C5-2E90D4B61F83}");

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);

    return S_OK;
}
