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



const UINT TaskBarButtonCreated = RegisterWindowMessage(L"TaskbarButtonCreated");

BEGIN_TEMPLATE_MESSAGE_MAP(CStandAloneDialogTmpl, BaseType, BaseType)
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_REGISTERED_MESSAGE(TaskBarButtonCreated, OnTaskbarButtonCreated)
	ON_WM_SYSCOLORCHANGE()
	ON_MESSAGE(WM_DPICHANGED, OnDPIChanged)
END_MESSAGE_MAP()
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

IMPLEMENT_DYNAMIC(CResizableStandAloneDialog, CDialog)


CResizableStandAloneDialog::CResizableStandAloneDialog(UINT nIDTemplate, CWnd* pParentWnd /*= nullptr*/) :
	CStandAloneDialogTmpl(nIDTemplate, pParentWnd) {}


BOOL CResizableStandAloneDialog::OnInitDialog() {
	__super::OnInitDialog();

	RECT rect;
	GetWindowRect(&rect);
	m_height = rect.bottom - rect.top;
	m_width = rect.right - rect.left;

	return FALSE;
}


BEGIN_MESSAGE_MAP(CResizableStandAloneDialog, CStandAloneDialogTmpl)
	ON_WM_SIZING()
	ON_WM_MOVING()
	ON_WM_NCMBUTTONUP()
	ON_WM_NCRBUTTONUP()
	ON_WM_NCHITTEST()
	ON_BN_CLICKED(IDHELP, OnHelp)
END_MESSAGE_MAP()


void CResizableStandAloneDialog::OnSizing(UINT fwSide, LPRECT pRect) {
	m_bVertical = m_bVertical && (fwSide == WMSZ_LEFT || fwSide == WMSZ_RIGHT);
	m_bHorizontal = m_bHorizontal && (fwSide == WMSZ_TOP || fwSide == WMSZ_BOTTOM);
	if (m_nResizeBlock & DIALOG_BLOCKVERTICAL) {
		// don't allow the dialog to be changed in height
		switch (fwSide) {
		case WMSZ_BOTTOM:
		case WMSZ_BOTTOMLEFT:
		case WMSZ_BOTTOMRIGHT:
			pRect->bottom = pRect->top + m_height;
			break;
		case WMSZ_TOP:
		case WMSZ_TOPLEFT:
		case WMSZ_TOPRIGHT:
			pRect->top = pRect->bottom - m_height;
			break;
		}
	}
	if (m_nResizeBlock & DIALOG_BLOCKHORIZONTAL) {
		// don't allow the dialog to be changed in width
		switch (fwSide) {
		case WMSZ_RIGHT:
		case WMSZ_TOPRIGHT:
		case WMSZ_BOTTOMRIGHT:
			pRect->right = pRect->left + m_width;
			break;
		case WMSZ_LEFT:
		case WMSZ_TOPLEFT:
		case WMSZ_BOTTOMLEFT:
			pRect->left = pRect->right - m_width;
			break;
		}
	}
	CStandAloneDialogTmpl::OnSizing(fwSide, pRect);
}


void CResizableStandAloneDialog::OnMoving(UINT fwSide, LPRECT pRect) {
	m_bVertical = m_bHorizontal = false;
	CStandAloneDialogTmpl::OnMoving(fwSide, pRect);
}


void CResizableStandAloneDialog::OnNcMButtonUp(UINT nHitTest, CPoint point) {
	WINDOWPLACEMENT windowPlacement;
	if ((nHitTest == HTMAXBUTTON) && GetWindowPlacement(&windowPlacement) && windowPlacement.showCmd == SW_SHOWNORMAL) {
		CRect rcWorkArea, rcWindowRect;
		GetWindowRect(&rcWindowRect);
		if (m_bVertical) {
			rcWindowRect.top = m_rcOrgWindowRect.top;
			rcWindowRect.bottom = m_rcOrgWindowRect.bottom;
		} else if (SystemParametersInfo(SPI_GETWORKAREA, 0U, &rcWorkArea, 0U)) {
			m_rcOrgWindowRect.top = rcWindowRect.top;
			m_rcOrgWindowRect.bottom = rcWindowRect.bottom;
			rcWindowRect.top = rcWorkArea.top;
			rcWindowRect.bottom = rcWorkArea.bottom;
		}
		m_bVertical = !m_bVertical;
		MoveWindow(&rcWindowRect);
	}
	CStandAloneDialogTmpl::OnNcMButtonUp(nHitTest, point);
}


void CResizableStandAloneDialog::OnNcRButtonUp(UINT nHitTest, CPoint point) {
	WINDOWPLACEMENT windowPlacement;
	if ((nHitTest == HTMAXBUTTON) && GetWindowPlacement(&windowPlacement) && windowPlacement.showCmd == SW_SHOWNORMAL) {
		CRect rcWorkArea, rcWindowRect;
		GetWindowRect(&rcWindowRect);
		if (m_bHorizontal) {
			rcWindowRect.left = m_rcOrgWindowRect.left;
			rcWindowRect.right = m_rcOrgWindowRect.right;
		} else if (SystemParametersInfo(SPI_GETWORKAREA, 0U, &rcWorkArea, 0U)) {
			m_rcOrgWindowRect.left = rcWindowRect.left;
			m_rcOrgWindowRect.right = rcWindowRect.right;
			rcWindowRect.left = rcWorkArea.left;
			rcWindowRect.right = rcWorkArea.right;
		}
		m_bHorizontal = !m_bHorizontal;
		MoveWindow(&rcWindowRect);
		// WORKAROUND
		// for some reasons, when the window is resized horizontally, its menu size is not get adjusted.
		// so, we force it to happen.
		SetMenu(GetMenu());
	}
	CStandAloneDialogTmpl::OnNcRButtonUp(nHitTest, point);
}


LRESULT CResizableStandAloneDialog::OnNcHitTest(CPoint point) {
	if (m_nResizeBlock == 0)
		return __super::OnNcHitTest(point);

	// when resizing is blocked in a direction, don't return
	// a hit code that would allow that resizing.
	// Using the OnNcHitTest handler tells Windows to
	// not show a resizing mouse pointer if it's not possible
	auto ht = __super::OnNcHitTest(point);
	if (m_nResizeBlock & DIALOG_BLOCKVERTICAL) {
		switch (ht) {
		case HTBOTTOMLEFT:
			ht = HTLEFT;
			break;
		case HTBOTTOMRIGHT:
			ht = HTRIGHT;
			break;
		case HTTOPLEFT:
			ht = HTLEFT;
			break;
		case HTTOPRIGHT:
			ht = HTRIGHT;
			break;
		case HTTOP:
			ht = HTBORDER;
			break;
		case HTBOTTOM:
			ht = HTBORDER;
			break;
		}
	}
	if (m_nResizeBlock & DIALOG_BLOCKHORIZONTAL) {
		switch (ht) {
		case HTBOTTOMLEFT:
			ht = HTBOTTOM;
			break;
		case HTBOTTOMRIGHT:
			ht = HTBOTTOM;
			break;
		case HTTOPLEFT:
			ht = HTTOP;
			break;
		case HTTOPRIGHT:
			ht = HTTOP;
			break;
		case HTLEFT:
			ht = HTBORDER;
			break;
		case HTRIGHT:
			ht = HTBORDER;
			break;
		}
	}

	return ht;
}


BEGIN_MESSAGE_MAP(CStateDialog, CDialog)
	ON_BN_CLICKED(IDHELP, OnHelp)
END_MESSAGE_MAP()


}
export using namespace StandAloneDlg;
// NOLINTEND(*-branch-clone)
