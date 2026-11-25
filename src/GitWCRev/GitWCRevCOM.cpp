// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2017-2019, 2021-2023, 2025 - TortoiseGit
// Copyright (C) 2007-2015 - TortoiseSVN

// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software Foundation,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.

// The out-of-process COM server behind "GitWCRev.object".

#include <Windows.h>
#include <unknwn.h> // before winrt/base.h: switches on its classic COM support
#include <winrt/base.h>
#include "GitWCRevCOM_h.h" // MIDL output, in this target's binary dir
#include "GitWCRevCOM_i.c"

import std;
import wil;
import libgit2;
import str_utils;
import GitWCRev;
import WCStatus;

constexpr auto FriendlyName = L"GitWCRev Server Object";
constexpr auto ProgId = L"GitWCRev.object";
constexpr auto VersionedProgId = L"GitWCRev.object.1";

// IGitWCRev is a dual interface: the object answers for its base as well.
template <>
bool winrt::is_guid_of<IGitWCRev>(guid const& id) noexcept {
    return winrt::is_guid_of<IGitWCRev, IDispatch>(id);
}


namespace {

void AddServerRef() { ::CoAddRefServerProcess(); }


// The last one out turns off the lights (RunServer's message loop).
void ReleaseServerRef() {
    if (::CoReleaseServerProcess() == 0)
        ::PostQuitMessage(0);
}


/// From the server's own resources, registered or not.
winrt::com_ptr<ITypeLib> LoadTypeLibrary(const REGKIND regkind) {
    winrt::com_ptr<ITypeLib> library;
    winrt::check_hresult(::LoadTypeLibEx(wil::GetModulePath().c_str(), regkind, library.put()));
    return library;
}


template <typename Fn>
HRESULT Guarded(Fn&& fn) noexcept try {
    return fn();
} catch (...) {
    return winrt::to_hresult();
}


// One out-parameter convention for all the properties.
HRESULT Put(VARIANT_BOOL* out, const bool value) noexcept {
    if (!out)
        return E_POINTER;
    *out = value ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}


HRESULT Put(VARIANT* out, const LONG value) noexcept {
    if (!out)
        return E_POINTER;
    out->vt = VT_I4;
    out->lVal = value;
    return S_OK;
}


HRESULT Put(VARIANT* out, const std::string& utf8) noexcept {
    if (!out)
        return E_POINTER;
    return Guarded([&] {
        const auto wide = tgit::str::UTF8ToWString(utf8);
        out->vt = VT_BSTR;
        out->bstrVal = ::SysAllocStringLen(wide.data(), static_cast<UINT>(wide.size()));
        return out->bstrVal ? S_OK : E_OUTOFMEMORY;
    });
}



// non_agile: the object lives in the server's one STA.
struct GitWCRevObject : winrt::implements<GitWCRevObject, IGitWCRev, winrt::non_agile, winrt::no_weak_ref> {
#pragma region IGitWCRev
    STDMETHODIMP GetWCInfo(BSTR path, VARIANT_BOOL ignoreSubmodules) override {
        if (!path)
            return E_INVALIDARG;
        return Guarded([&] {
            m_stat = {.bNoSubmodules = ignoreSubmodules != VARIANT_FALSE};
            return *path && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES && GetStatusUnCleanPath(path, m_stat) == 0 ? S_OK : S_FALSE;
        });
    }


    STDMETHODIMP get_Date(VARIANT* out) override {
        return Guarded([&] {
            const auto date = FormatLocalTime(m_stat.HeadTime);
            const auto hr = Put(out, date.value_or(""));
            return hr == S_OK && !date ? S_FALSE : hr;
        });
    }


    STDMETHODIMP get_Revision(VARIANT* out) override { return Put(out, m_stat.HeadHashReadable); }
    STDMETHODIMP get_Branch(VARIANT* out) override { return Put(out, m_stat.CurrentBranch); }
    STDMETHODIMP get_Author(VARIANT* out) override { return Put(out, m_stat.HeadAuthor); }
    STDMETHODIMP get_CommitCount(VARIANT* out) override { return Put(out, static_cast<LONG>(m_stat.NumCommits)); }
    STDMETHODIMP get_HasModifications(VARIANT_BOOL* out) override { return Put(out, m_stat.HasMods); }
    STDMETHODIMP get_HasUnversioned(VARIANT_BOOL* out) override { return Put(out, m_stat.HasUnversioned); }
    STDMETHODIMP get_IsWcTagged(VARIANT_BOOL* out) override { return Put(out, m_stat.bIsTagged); }
    STDMETHODIMP get_IsGitItem(VARIANT_BOOL* out) override { return Put(out, m_stat.bIsGitItem); }
    STDMETHODIMP get_IsUnborn(VARIANT_BOOL* out) override { return Put(out, m_stat.bIsUnborn); }
    STDMETHODIMP get_HasSubmodule(VARIANT_BOOL* out) override { return Put(out, m_stat.bHasSubmodule); }
    STDMETHODIMP get_HasSubmoduleModifications(VARIANT_BOOL* out) override { return Put(out, m_stat.bHasSubmoduleMods); }
    STDMETHODIMP get_HasSubmoduleUnversioned(VARIANT_BOOL* out) override { return Put(out, m_stat.bHasSubmoduleUnversioned); }
    STDMETHODIMP get_IsSubmoduleUp2Date(VARIANT_BOOL* out) override { return Put(out, !m_stat.bHasSubmoduleNewCommits); }
#pragma endregion

#pragma region IDispatch, by way of the type library
    STDMETHODIMP GetTypeInfoCount(UINT* count) override {
        if (!count)
            return E_POINTER;
        *count = 1;
        return S_OK;
    }


    STDMETHODIMP GetTypeInfo(const UINT index, LCID, ITypeInfo** info) override {
        if (!info)
            return E_POINTER;
        *info = nullptr;
        if (index != 0)
            return DISP_E_BADINDEX;
        m_typeInfo.copy_to(info);
        return S_OK;
    }


    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR* names, const UINT count, LCID, DISPID* ids) override {
        return ::DispGetIDsOfNames(m_typeInfo.get(), names, count, ids);
    }


    STDMETHODIMP Invoke(const DISPID member, REFIID, LCID, const WORD flags, DISPPARAMS* params, VARIANT* result, EXCEPINFO* exception, UINT* argument) override {
        return ::DispInvoke(static_cast<IGitWCRev*>(this), m_typeInfo.get(), member, flags, params, result, exception, argument);
    }
#pragma endregion

private:
    static winrt::com_ptr<ITypeInfo> LoadTypeInfo() {
        winrt::com_ptr<ITypeInfo> info;
        winrt::check_hresult(LoadTypeLibrary(REGKIND_NONE)->GetTypeInfoOfGuid(__uuidof(IGitWCRev), info.put()));
        return info;
    }


    struct ServerRef {
        ServerRef() { AddServerRef(); }
        ~ServerRef() { ReleaseServerRef(); }
        ServerRef(const ServerRef&) = delete;
        ServerRef& operator=(const ServerRef&) = delete;
    } m_serverRef;
    winrt::com_ptr<ITypeInfo> m_typeInfo = LoadTypeInfo();
    GitWCRev_t m_stat;
};



struct ClassFactory : winrt::implements<ClassFactory, IClassFactory, winrt::non_agile, winrt::no_weak_ref> {
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (outer)
            return CLASS_E_NOAGGREGATION;
        return Guarded([&] { return winrt::make_self<GitWCRevObject>()->QueryInterface(iid, out); });
    }


    STDMETHODIMP LockServer(const BOOL lock) override {
        lock ? AddServerRef() : ReleaseServerRef();
        return S_OK;
    }
};


HRESULT RunServer() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    const auto apartment = wil::scope_exit([] { winrt::uninit_apartment(); });
    const tgit::libgit2::libgit2_token libgit2;

    DWORD cookie = 0;
    winrt::check_hresult(::CoRegisterClassObject(__uuidof(GitWCRev), winrt::make<ClassFactory>().get(), CLSCTX_SERVER, REGCLS_MULTIPLEUSE, &cookie));
    const auto registration = wil::scope_exit([&] { ::CoRevokeClassObject(cookie); });

    MSG msg;
    while (::GetMessage(&msg, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&msg);
        ::DispatchMessage(&msg);
    }
    return S_OK;
}


#pragma region Registration, for development: the installer does its own (TortoiseGitSetup/StructureFragment.wxi)
std::wstring ClsidKey() { return std::wstring{L"CLSID\\"} + winrt::to_hstring(__uuidof(GitWCRev)).c_str(); }


HRESULT RegisterServer() {
    const std::wstring clsid{winrt::to_hstring(__uuidof(GitWCRev))};
    const std::wstring libid{winrt::to_hstring(LIBID_LibGitWCRev)};
    const std::array<std::pair<std::wstring, std::wstring>, 10> entries{{
        {ClsidKey(), FriendlyName},
        {ClsidKey() + L"\\LocalServer32", wil::GetModulePath().wstring() + L" /automation"},
        {ClsidKey() + L"\\ProgID", VersionedProgId},
        {ClsidKey() + L"\\VersionIndependentProgID", ProgId},
        {ClsidKey() + L"\\TypeLib", libid},
        {ProgId, FriendlyName},
        {std::wstring{ProgId} + L"\\CLSID", clsid},
        {std::wstring{ProgId} + L"\\CurVer", VersionedProgId},
        {VersionedProgId, FriendlyName},
        {std::wstring{VersionedProgId} + L"\\CLSID", clsid},
    }};
    for (const auto& [key, value] : entries)
        winrt::check_hresult(wil::reg::set_value_string_nothrow(HKEY_CLASSES_ROOT, key.c_str(), nullptr, value.c_str()));

    LoadTypeLibrary(REGKIND_REGISTER); // and with it, the interface
    return S_OK;
}


HRESULT UnregisterServer() {
    for (const std::wstring& key : {ClsidKey(), std::wstring{ProgId}, std::wstring{VersionedProgId}}) {
        if (const auto err = ::RegDeleteTreeW(HKEY_CLASSES_ROOT, key.c_str()); err != ERROR_SUCCESS && err != ERROR_FILE_NOT_FOUND)
            return HRESULT_FROM_WIN32(err);
    }
    return ::UnRegisterTypeLib(LIBID_LibGitWCRev, 1, 0, LOCALE_NEUTRAL, SYS_WIN64);
}
#pragma endregion

}


int APIENTRY wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const std::wstring_view command = __argc >= 2 ? __wargv[1] : L"";
    return Guarded([&]() -> HRESULT {
        if (command == L"/automation")
            return RunServer();
        if (command == L"regserver")
            return RegisterServer();
        if (command == L"unregserver")
            return UnregisterServer();
        return S_OK;
    });
}
