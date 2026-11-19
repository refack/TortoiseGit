module;
#include "stdafx.h"

#include <ResizableDialog.h>
#include <Utils/CommonDialogFunctions.h>
#include "ProtoModules/EditWordBreak.h"

#pragma comment(lib, "Dwmapi.lib")

// ReSharper disable CppParameterMayBeConst
// ReSharper disable CppDefaultCaseNotHandledInSwitchStatement
// ReSharper disable CppNonExplicitConvertingConstructor
// NOLINTBEGIN(*-branch-clone)

export module StandAloneDlg;
import tgit;
import Registry;
import ThemeAPI;
import TaskbarUUID;
import DarkModeHelper;
import SysInfo;		// GetMonitorSetupHash
import Tooltip;
import DPIAware;
import AppHelp;		// StartHtmlHelp
import ResizableStandAloneDialog;
import StandaloneDlgTypes;

// Never `import TortoiseProc;` (nor any AppUtils.*): TortoiseProc's GMF includes dialogs
// that import this module. What the dialogs need from up there lives below instead:
// StartHtmlHelp in AppHelp, the taskbar grouping globals in TaskbarUUID.

using namespace ThemeAPI;
using SysInfo::GetMonitorSetupHash;	// kept here for existing importers; the body lives in SysInfo



export namespace StandAloneDlg {


// ResizableLib anchors (ResizableLayout.h, reached via ResizableDialog.h in the GMF).
// Re-exported so every importer of a resizable dialog base can call AddAnchor(...).
// These name the ::globals, so TUs that also see ResizableLayout.h textually stay unambiguous.
using ::ANCHOR;
using ::TOP_LEFT;
using ::TOP_CENTER;
using ::TOP_RIGHT;
using ::MIDDLE_LEFT;
using ::MIDDLE_CENTER;
using ::MIDDLE_RIGHT;
using ::BOTTOM_LEFT;
using ::BOTTOM_CENTER;
using ::BOTTOM_RIGHT;

// Utils/CommonDialogFunctions.h (GMF above) defines a class template; a second textual
// include in an importer's TU is a C2953 redefinition under MSVC. Re-export it so importers
// (SettingsPropPage.h, FirstStartWizardBasePage.h, ...) can `import StandAloneDlg;` instead.
using ::CommonDialogFunctions;




class CStateDialog : public CDialog, public CResizableWndState {
public:
	CStateDialog() = default;


	explicit CStateDialog(UINT nIDTemplate, CWnd* pParentWnd = nullptr) :
		CDialog(nIDTemplate, pParentWnd) {}


	explicit CStateDialog(LPCWSTR lpszTemplateName, CWnd* pParentWnd = nullptr) :
		CDialog(lpszTemplateName, pParentWnd) {}


	~CStateDialog() override = default;

private:
	// flags
	bool m_bEnableSaveRestore = false;
	bool m_bRectOnly = false;

	// internal status
	CString m_sSection; // section name (identifies a parent window)

protected:
	// overloaded method, but since this dialog class is for non-resizable dialogs,
	// the bHorzResize and bVertResize params are ignored and passed as false
	// to the base method.
	void EnableSaveRestore(LPCWSTR pszSection, bool bRectOnly = FALSE, BOOL bHorzResize = TRUE, BOOL bVertResize = TRUE) {
		UNREFERENCED_PARAMETER(bHorzResize);
		UNREFERENCED_PARAMETER(bVertResize);
		m_sSection = CString(pszSection) + L'_' + GetMonitorSetupHash().c_str();

		m_bEnableSaveRestore = true;
		m_bRectOnly = bRectOnly;

		// restore immediately
		LoadWindowRect(m_sSection, bRectOnly, false, false);
	}


	CWnd* GetResizableWnd() const override {
		// make the layout know its parent window
		return CWnd::FromHandle(m_hWnd);
	}

	afx_msg void OnDestroy() {
		if (m_bEnableSaveRestore)
			SaveWindowRect(m_sSection, m_bRectOnly);
		CDialog::OnDestroy();
	}

	DECLARE_MESSAGE_MAP()
};



class CStandAloneDialog : public CStandAloneDialogTmpl<CDialog> {
public:
	CStandAloneDialog(UINT nIDTemplate, CWnd* pParentWnd = nullptr);

protected:
	DECLARE_MESSAGE_MAP()

private:
	DECLARE_DYNAMIC(CStandAloneDialog)
};



class CStateStandAloneDialog : public CStandAloneDialogTmpl<CStateDialog> {
public:
	CStateStandAloneDialog(UINT nIDTemplate, CWnd* pParentWnd = nullptr);

protected:
	DECLARE_MESSAGE_MAP()

private:
	DECLARE_DYNAMIC(CStateStandAloneDialog)
};



// Defined in StandaloneDlgTypes, beside CStandAloneDialogTmpl's message map that routes it;
// re-exported so StandAloneDlg::TaskBarButtonCreated keeps resolving for importers.
using ::TaskBarButtonCreated;


IMPLEMENT_DYNAMIC(CStandAloneDialog, CStandAloneDialogTmpl)


CStandAloneDialog::CStandAloneDialog(UINT nIDTemplate, CWnd* pParentWnd /*= nullptr*/) :
	CStandAloneDialogTmpl(nIDTemplate, pParentWnd) {}


BEGIN_MESSAGE_MAP(CStandAloneDialog, CStandAloneDialogTmpl)
END_MESSAGE_MAP()

IMPLEMENT_DYNAMIC(CStateStandAloneDialog, CStandAloneDialogTmpl)


CStateStandAloneDialog::CStateStandAloneDialog(UINT nIDTemplate, CWnd* pParentWnd /*= nullptr*/) :
	CStandAloneDialogTmpl(nIDTemplate, pParentWnd) {}


BEGIN_MESSAGE_MAP(CStateStandAloneDialog, CStandAloneDialogTmpl)
	ON_WM_DESTROY()
END_MESSAGE_MAP()


BEGIN_MESSAGE_MAP(CStateDialog, CDialog)
	ON_BN_CLICKED(IDHELP, OnHelp)
END_MESSAGE_MAP()


}
export using namespace StandAloneDlg;
// NOLINTEND(*-branch-clone)
