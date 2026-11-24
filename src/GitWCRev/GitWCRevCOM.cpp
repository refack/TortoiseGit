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


#include <objbase.h>
#include "GitWCRevCOM_h.h" // MIDL output, in this target's binary dir
#include "GitWCRevCOM_i.c"

#include <atlbase.h>
#include <intsafe.h>
#include <ctime>		// _localtime64_s
#include "git2.h"		// git_libgit2_init

import Register;
import WCStatus;
import GitWCRev;

/**
 * \ingroup GitWCRevCOM
 * Implements the IGitWCRev interface of the COM object that GitWCRevCOM publishes.
 */
class GitWCRevCOM : public IGitWCRev
{

	// Construction
public:
	GitWCRevCOM();
	~GitWCRevCOM();

	// IUnknown implementation
	HRESULT __stdcall QueryInterface(const IID& iid, void** ppv) override;
	ULONG __stdcall AddRef() override;
	ULONG __stdcall Release() override;

	// IDispatch implementation
	HRESULT __stdcall GetTypeInfoCount(UINT* pctinfo) override;
	HRESULT __stdcall GetTypeInfo(UINT itinfo, LCID lcid, ITypeInfo** pptinfo) override;
	HRESULT __stdcall GetIDsOfNames(REFIID riid, LPOLESTR* rgszNames, UINT cNames, LCID lcid, DISPID* rgdispid) override;
	HRESULT __stdcall Invoke(DISPID dispidMember, REFIID riid, LCID lcid, WORD wFlags, DISPPARAMS* pdispparams, VARIANT* pvarResult, EXCEPINFO* pexcepinfo, UINT* puArgErr) override;

	// IGitWCRev implementation
	HRESULT __stdcall GetWCInfo(/*[in]*/ BSTR wcPath, /*[in]*/VARIANT_BOOL ignore_submodules) override;

	HRESULT __stdcall get_Revision(/*[out, retval]*/VARIANT* rev) override;

	HRESULT __stdcall get_Branch(/*[out, retval]*/VARIANT* branch) override;

	HRESULT __stdcall get_Date(/*[out, retval]*/VARIANT* date) override;

	HRESULT __stdcall get_Author(/*[out, retval]*/VARIANT* author) override;

	HRESULT __stdcall get_HasModifications(/*[out, retval]*/VARIANT_BOOL* modifications) override;

	HRESULT __stdcall get_HasUnversioned(/*[out, retval]*/VARIANT_BOOL* unversioned) override;

	HRESULT __stdcall get_IsWcTagged(/*[out, retval]*/VARIANT_BOOL* tagged) override;

	HRESULT __stdcall get_IsGitItem(/*[out, retval]*/VARIANT_BOOL* versioned) override;

	HRESULT __stdcall get_IsUnborn(/*[out, retval]*/VARIANT_BOOL* unborn) override;

	HRESULT __stdcall get_HasSubmodule(/*[out, retval]*/VARIANT_BOOL* has_submodule) override;

	HRESULT __stdcall get_HasSubmoduleModifications(/*[out, retval]*/VARIANT_BOOL* modifications) override;

	HRESULT __stdcall get_HasSubmoduleUnversioned(/*[out, retval]*/VARIANT_BOOL* unversioned) override;

	HRESULT __stdcall get_IsSubmoduleUp2Date(/*[out, retval]*/VARIANT_BOOL* up2date) override;

	HRESULT __stdcall get_CommitCount(/*[out, retval]*/VARIANT* rev) override;

private:
	BOOL CopyDateToString(WCHAR* destbuf, int buflen, __time64_t time);

	HRESULT LoadTypeInfo(ITypeInfo ** pptinfo, const CLSID& libid, const CLSID& iid, LCID lcid);
	static HRESULT BoolToVariantBool(BOOL value, VARIANT_BOOL* result);
	static HRESULT LongToVariant(LONG value, VARIANT* result);
	static HRESULT Utf8StringToVariant(const char* string, VARIANT* result );
	HRESULT __stdcall GetWCInfoInternal(/*[in]*/ BSTR wcPath, /*[in]*/VARIANT_BOOL ignore_submodules);

	// Reference count
	long		m_cRef ;
	LPTYPEINFO	m_ptinfo; // pointer to type-library

	TGitWCRev::GitWCRev_t GitStat;
};

/**
 * \ingroup GitWCRevCOM
 * Implements the IClassFactory interface of the GitWCRevCOM COM object.
 * Used as global object only - no true reference counting in this class.
 */
class CFactory : public IClassFactory
{
public:
	// IUnknown
	HRESULT	__stdcall QueryInterface(const IID& iid, void** ppv) override;
	ULONG	__stdcall AddRef() override;
	ULONG	__stdcall Release() override;

	// Interface IClassFactory
	HRESULT __stdcall CreateInstance(IUnknown* pUnknownOuter, const IID& iid, void** ppv) override;
	HRESULT __stdcall LockServer(BOOL bLock) override;

	CFactory() {}
	~CFactory() {}
};


// Count of locks to the server - one for each non-factory live object
// plus one for each call of IClassFactory::LockServer(true) not yet
// followed by IClassFactory::LockServer(false)
static long g_cServerLocks = 0;

static void LockServer(bool doLock)
{
	if (doLock)
	{
		InterlockedIncrement(&g_cServerLocks);
		return;
	}
	long newLockCount = InterlockedDecrement(&g_cServerLocks);
	if (newLockCount == 0)
		::PostMessage(nullptr, WM_QUIT, 0, 0);
}

//
// Constructor
//
GitWCRevCOM::GitWCRevCOM()
	: m_cRef(1)
	, GitStat()
	, m_ptinfo(nullptr)
{
	LockServer(true);
	LoadTypeInfo(&m_ptinfo, LIBID_LibGitWCRev, IID_IGitWCRev, 0);
}

//
// Destructor
//
GitWCRevCOM::~GitWCRevCOM()
{
	LockServer(false);
	if (m_ptinfo)
		m_ptinfo->Release();
}

//
// IUnknown implementation
//
HRESULT __stdcall GitWCRevCOM::QueryInterface(const IID& iid, void** ppv)
{
	if (!ppv)
		return E_POINTER;

	if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, IID_IGitWCRev) || IsEqualIID(iid, IID_IDispatch))
		*ppv = static_cast<IGitWCRev*>(this) ;
	else
	{
		*ppv = nullptr;
		return E_NOINTERFACE ;
	}
	AddRef();
	return S_OK ;
}

ULONG __stdcall GitWCRevCOM::AddRef()
{
	return InterlockedIncrement(&m_cRef) ;
}

ULONG __stdcall GitWCRevCOM::Release()
{
	const LONG refCount = InterlockedDecrement(&m_cRef);
	if (refCount == 0)
		delete this;
	return refCount;
}

HRESULT GitWCRevCOM::GetWCInfoInternal(/*[in]*/ BSTR wcPath, /*[in]*/VARIANT_BOOL ignore_submodules)
{
	GitStat.bNoSubmodules = ignore_submodules;

	// clear all possible previous data
	GitStat.bHasSubmodule = FALSE;
	GitStat.bHasSubmoduleMods = FALSE;
	GitStat.bHasSubmoduleNewCommits = FALSE;
	GitStat.bHasSubmoduleUnversioned = FALSE;
	GitStat.HeadHashReadable[0] = '\0';
	GitStat.HasMods = FALSE;
	GitStat.HasUnversioned = FALSE;
	GitStat.bIsGitItem = FALSE;
	GitStat.bIsTagged = FALSE;
	GitStat.bIsUnborn = FALSE;
	GitStat.HeadTime = 0;
	GitStat.HeadAuthor.clear();
	GitStat.HeadEmail.clear();
	GitStat.ignorepatterns.clear();

	if (!wcPath || wcPath[0] == L'\0')
		return S_FALSE;
	if (!PathFileExists(wcPath))
		return S_FALSE;

	if (GetStatusUnCleanPath(wcPath, GitStat) == 0)
		return S_OK;

	return S_FALSE;
}

//
// IGitWCRev implementation
//
HRESULT __stdcall GitWCRevCOM::GetWCInfo(/*[in]*/ BSTR wcPath, /*[in]*/VARIANT_BOOL include_submodules)
{
	if (!wcPath)
		return E_INVALIDARG;

	return GetWCInfoInternal(wcPath, include_submodules);
}

HRESULT __stdcall GitWCRevCOM::get_Revision(/*[out, retval]*/VARIANT* rev)
{
	return Utf8StringToVariant(GitStat.HeadHashReadable, rev);
}

HRESULT __stdcall GitWCRevCOM::get_Branch(/*[out, retval]*/VARIANT* branch)
{
	return Utf8StringToVariant(GitStat.CurrentBranch.c_str(), branch);
}

HRESULT __stdcall GitWCRevCOM::get_Date(/*[out, retval]*/VARIANT* date)
{
	if (!date)
		return E_POINTER;

	date->vt = VT_BSTR;

	WCHAR destbuf[32] = { 0 };
	HRESULT result = CopyDateToString(destbuf, _countof(destbuf), GitStat.HeadTime) ? S_OK : S_FALSE;
	if (S_FALSE == result)
		swprintf_s(destbuf, L"");

	date->bstrVal = SysAllocStringLen(destbuf, static_cast<UINT>(wcslen(destbuf)));
	return result;
}

HRESULT __stdcall GitWCRevCOM::get_Author(/*[out, retval]*/VARIANT* author)
{
	return Utf8StringToVariant(GitStat.HeadAuthor.c_str(), author);
}

HRESULT GitWCRevCOM::Utf8StringToVariant(const char* string, VARIANT* result )
{
	if (!result)
		return E_POINTER;

	result->vt = VT_BSTR;
	const size_t len = strlen(string);
	if (!len)
	{
		result->bstrVal = SysAllocString(L"");
		return S_OK;
	}
	else if (len >= INT_MAX)
		return E_OUTOFMEMORY;

	// dry decode is around 8 times faster then real one, alternatively we can set buffer to max length
	int bufferLength = MultiByteToWideChar(CP_UTF8, 0, string, static_cast<int>(len), nullptr, 0);
	if (!bufferLength)
		return GetLastError();
	auto buf = std::make_unique<WCHAR[]>(bufferLength);
	int convertedChars = MultiByteToWideChar(CP_UTF8, 0, string, static_cast<int>(len), buf.get(), bufferLength);
	if (!convertedChars)
		return GetLastError();
	result->bstrVal = SysAllocStringLen(buf.get(), convertedChars);
	return S_OK;
}

HRESULT __stdcall GitWCRevCOM::get_HasModifications(VARIANT_BOOL* modifications)
{
	return BoolToVariantBool(GitStat.HasMods, modifications);
}

HRESULT __stdcall GitWCRevCOM::get_HasUnversioned(VARIANT_BOOL* modifications)
{
	return BoolToVariantBool(GitStat.HasUnversioned, modifications);
}

HRESULT __stdcall GitWCRevCOM::get_IsWcTagged(VARIANT_BOOL* modifications)
{
	return BoolToVariantBool(GitStat.bIsTagged, modifications);
}

HRESULT __stdcall GitWCRevCOM::get_IsGitItem(/*[out, retval]*/VARIANT_BOOL* item)
{
	return BoolToVariantBool(GitStat.bIsGitItem, item);
}

HRESULT __stdcall GitWCRevCOM::get_IsUnborn(/*[out, retval]*/VARIANT_BOOL* unborn)
{
	return BoolToVariantBool(GitStat.bIsUnborn, unborn);
}

HRESULT __stdcall GitWCRevCOM::get_HasSubmodule(/*[out, retval]*/VARIANT_BOOL* has_submodule)
{
	return BoolToVariantBool(GitStat.bHasSubmodule, has_submodule);
}

HRESULT __stdcall GitWCRevCOM::get_HasSubmoduleModifications(/*[out, retval]*/VARIANT_BOOL* modifications)
{
	return BoolToVariantBool(GitStat.bHasSubmoduleMods, modifications);
}

HRESULT __stdcall GitWCRevCOM::get_HasSubmoduleUnversioned(/*[out, retval]*/VARIANT_BOOL* unversioned)
{
	return BoolToVariantBool(GitStat.bHasSubmoduleUnversioned, unversioned);
}

HRESULT __stdcall GitWCRevCOM::get_IsSubmoduleUp2Date(/*[out, retval]*/VARIANT_BOOL* up2date)
{
	return BoolToVariantBool(GitStat.bHasSubmoduleNewCommits, up2date);
}

HRESULT __stdcall GitWCRevCOM::get_CommitCount(/*[out, retval]*/VARIANT* rev)
{
	return LongToVariant(static_cast<LONG>(GitStat.NumCommits), rev);
}

HRESULT GitWCRevCOM::BoolToVariantBool(BOOL value, VARIANT_BOOL* result)
{
	if (!result)
		return E_POINTER;
	*result = (value == 0) ? VARIANT_FALSE : VARIANT_TRUE;
	return S_OK;
}

HRESULT GitWCRevCOM::LongToVariant(LONG value, VARIANT* result)
{
	if (!result)
		return E_POINTER;

	result->vt = VT_I4;
	result->lVal = value;
	return S_OK;
}

//
// Get a readable string from a __time64_t date
//
BOOL GitWCRevCOM::CopyDateToString(WCHAR* destbuf, int buflen, __time64_t ttime)
{
	const int min_buflen = 32;
	if (!destbuf || (min_buflen > buflen))
		return FALSE;

	struct tm newtime;
	if (_localtime64_s(&newtime, &ttime))
		return FALSE;
	// Format the date/time in international format as yyyy/mm/dd hh:mm:ss
	swprintf_s(destbuf, min_buflen, L"%04d/%02d/%02d %02d:%02d:%02d", newtime.tm_year + 1900, newtime.tm_mon + 1, newtime.tm_mday, newtime.tm_hour, newtime.tm_min, newtime.tm_sec);
	return TRUE;
}

HRESULT GitWCRevCOM::LoadTypeInfo(ITypeInfo** pptinfo, const CLSID& libid, const CLSID& iid, LCID lcid)
{
	if (!pptinfo)
		return E_POINTER;
	*pptinfo = nullptr;

	// Load type library.
	CComPtr<ITypeLib> ptlib;
	HRESULT hr = LoadRegTypeLib(libid, 1, 0, lcid, &ptlib);
	if (FAILED(hr))
		return hr;

	// Get type information for interface of the object.
	LPTYPEINFO ptinfo = nullptr;
	hr = ptlib->GetTypeInfoOfGuid(iid, &ptinfo);
	if (FAILED(hr))
		return hr;

	*pptinfo = ptinfo;
	return S_OK;
}

HRESULT __stdcall GitWCRevCOM::GetTypeInfoCount(UINT* pctinfo)
{
	if (!pctinfo)
		return E_POINTER;

	*pctinfo = 1;
	return S_OK;
}

HRESULT __stdcall GitWCRevCOM::GetTypeInfo(UINT itinfo, LCID /*lcid*/, ITypeInfo** pptinfo)
{
	if (!pptinfo)
		return E_POINTER;

	*pptinfo = nullptr;

	if (itinfo)
		return ResultFromScode(DISP_E_BADINDEX);

	if (!m_ptinfo)
		return E_UNEXPECTED;

	m_ptinfo->AddRef(); // AddRef and return pointer to cached
	// typeinfo for this object.
	*pptinfo = m_ptinfo;

	return S_OK;
}

HRESULT __stdcall GitWCRevCOM::GetIDsOfNames(REFIID /*riid*/, LPOLESTR* rgszNames, UINT cNames, LCID /*lcid*/, DISPID* rgdispid)
{
	return DispGetIDsOfNames(m_ptinfo, rgszNames, cNames, rgdispid);
}

HRESULT __stdcall GitWCRevCOM::Invoke(DISPID dispidMember, REFIID /*riid*/, LCID /*lcid*/, WORD wFlags, DISPPARAMS* pdispparams, VARIANT* pvarResult, EXCEPINFO* pexcepinfo, UINT* puArgErr)
{
	return DispInvoke(this, m_ptinfo, dispidMember, wFlags, pdispparams, pvarResult, pexcepinfo, puArgErr);
}

//
// Class factory IUnknown implementation
//
HRESULT __stdcall CFactory::QueryInterface(const IID& iid, void** ppv)
{
	if (!ppv)
		return E_POINTER;

	if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, IID_IClassFactory))
		*ppv = static_cast<IClassFactory*>(this) ;
	else
	{
		*ppv = nullptr;
		return E_NOINTERFACE ;
	}
	AddRef();
	return S_OK ;
}

ULONG __stdcall CFactory::AddRef()
{
	// No true reference counting in global object
	return 1;
}

ULONG __stdcall CFactory::Release()
{
	// No true reference counting in global object
	return 1;
}

//
// IClassFactory implementation
//
HRESULT __stdcall CFactory::CreateInstance(IUnknown* pUnknownOuter, const IID& iid, void** ppv)
{
	if (!ppv)
		return E_POINTER;

	// Cannot aggregate.
	if (pUnknownOuter)
		return CLASS_E_NOAGGREGATION ;

	// Create component.
	ATL::CComPtr<GitWCRevCOM> pA;
	pA.Attach(new (std::nothrow) GitWCRevCOM()); // refcount set to 1 in constructor
	if (!pA)
		return E_OUTOFMEMORY ;

	return pA->QueryInterface(iid, ppv);
}

// LockServer
HRESULT __stdcall CFactory::LockServer(BOOL bLock)
{
	::LockServer(bLock != 0);
	return S_OK ;
}

// Refcount set to 1 in constructor.
CFactory gClassFactory;

static void RunOutprocServer()
{
	// register ourself as a class object against the internal COM table
	DWORD nToken = 0;
	HRESULT hr = ::CoRegisterClassObject(CLSID_GitWCRev, &gClassFactory, CLSCTX_SERVER, REGCLS_MULTIPLEUSE, &nToken);

	// If the class factory is not registered no object will ever be instantiated,
	// hence no object will ever be released, hence WM_QUIT never appears in the
	// message queue and the message loop below will run forever.
	if (FAILED(hr))
		return;

	//
	// (loop ends if WM_QUIT message is received)
	//
	MSG msg;
	while (GetMessage(&msg, 0, 0, 0) > 0)
	{
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}

	// unregister from the known table of class objects
	::CoRevokeClassObject(nToken);
}

//
// Server registration
//
STDAPI DllRegisterServer()
{
	const HMODULE hModule = ::GetModuleHandle(nullptr);

	HRESULT hr = RegisterServer(hModule,
		CLSID_GitWCRev,
		L"GitWCRev Server Object",
		L"GitWCRev.object",
		L"GitWCRev.object.1",
		LIBID_LibGitWCRev) ;
	if (SUCCEEDED(hr))
		RegisterTypeLib(hModule, nullptr);
	return hr;
}

//
// Server unregistration
//
STDAPI DllUnregisterServer()
{
	const HMODULE hModule = ::GetModuleHandle(nullptr);

	HRESULT hr = UnregisterServer(CLSID_GitWCRev,
		L"GitWCRev.object",
		L"GitWCRev.object.1",
		LIBID_LibGitWCRev) ;
	if (SUCCEEDED(hr))
		UnRegisterTypeLib(hModule, nullptr);
	return hr;
}

static void AutomationMain()
{
	// initialize the COM library
	HRESULT hr = ::CoInitialize(nullptr);
	if (FAILED(hr))
		return;

	git_libgit2_init();

	RunOutprocServer();

	git_libgit2_shutdown();

	::CoUninitialize();
}

static void ImplWinMain()
{
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLine(), &argc);
	if (!argv)
		return;

	if ((argc >= 2) && (argc <= 5))
	{
		if (wcscmp(argv[1], L"/automation") == 0)
			AutomationMain();
		else if (wcscmp(argv[1], L"unregserver") == 0)
			DllUnregisterServer();
		else if (wcscmp(argv[1], L"regserver") == 0)
			DllRegisterServer();
	}
	LocalFree(argv);
}

int APIENTRY _tWinMain(HINSTANCE /*hInstance*/,
					   HINSTANCE /*hPrevInstance*/,
					   LPWSTR    /*lpCmdLine*/,
					   int       /*nCmdShow*/)
{
	ImplWinMain();
	return 0;
}