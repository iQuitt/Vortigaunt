// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <windows.h>
#include <shobjidl.h>
#include <thumbcache.h>

#include <string>


extern const CLSID CLSID_MdlThumbnailProvider;

// by file only: the shell then hands over the path, which the T.mdl textures beside a model need
class CMdlThumbnailProvider : public IInitializeWithFile, public IThumbnailProvider
{
public:
    CMdlThumbnailProvider();
    virtual ~CMdlThumbnailProvider();

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv);
    IFACEMETHODIMP_(ULONG) AddRef();
    IFACEMETHODIMP_(ULONG) Release();

    // IInitializeWithFile
    IFACEMETHODIMP Initialize(LPCWSTR pszFilePath, DWORD grfMode);

    // IThumbnailProvider
    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP* phbmp, WTS_ALPHATYPE* pdwAlpha);

private:
    long m_cRef;
    std::wstring m_path;
};

class CMdlThumbnailProviderFactory : public IClassFactory
{
public:
    CMdlThumbnailProviderFactory();
    virtual ~CMdlThumbnailProviderFactory();

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv);
    IFACEMETHODIMP_(ULONG) AddRef();
    IFACEMETHODIMP_(ULONG) Release();

    // IClassFactory
    IFACEMETHODIMP CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv);
    IFACEMETHODIMP LockServer(BOOL fLock);

private:
    long m_cRef;
};
