module;
#include "stdafx.h"
#include <ResizableDialog.h>


export module ResizableStandAloneDialog;
import StandaloneDlgTypes;
import SysInfo;

export constexpr auto DIALOG_BLOCKHORIZONTAL = 1;
export constexpr auto DIALOG_BLOCKVERTICAL = 2;


export class CResizableStandAloneDialog : public CStandAloneDialogTmpl<CResizableDialog> {
public:
	CResizableStandAloneDialog(UINT nIDTemplate, CWnd* pParentWnd = nullptr);

private:
	DECLARE_DYNAMIC(CResizableStandAloneDialog)

protected:
	BOOL OnInitDialog() override;
	afx_msg void OnSizing(UINT fwSide, LPRECT pRect);
	afx_msg void OnMoving(UINT fwSide, LPRECT pRect);
	afx_msg void OnNcMButtonUp(UINT nHitTest, CPoint point);
	afx_msg void OnNcRButtonUp(UINT nHitTest, CPoint point);
	afx_msg LRESULT OnNcHitTest(CPoint point);

	DECLARE_MESSAGE_MAP()

	int m_nResizeBlock = 0;
	long m_width = 0;
	long m_height = 0;


	void BlockResize(int block) {
		m_nResizeBlock = block;
	}


	void EnableSaveRestore(LPCWSTR pszSection, bool bRectOnly = FALSE) {
		// call the base method with the bHorzResize and bVertResize parameters
		// figured out from the resize block flags.
		const std::wstring monitorSetupSection = std::wstring(pszSection) + L'_' + SysInfo::GetMonitorSetupHash();
		__super::EnableSaveRestore(monitorSetupSection.c_str(),
								   bRectOnly,
								   (m_nResizeBlock & DIALOG_BLOCKHORIZONTAL) == 0,
								   (m_nResizeBlock & DIALOG_BLOCKVERTICAL) == 0);
	}

private:
	bool m_bVertical = false;
	bool m_bHorizontal = false;
	CRect m_rcOrgWindowRect;
};



// The out-of-line members live in the module the class is attached to: defined from
// StandAloneDlg, inside its namespace, they were C2888.
// ReSharper disable CppDefaultCaseNotHandledInSwitchStatement
// NOLINTBEGIN(*-branch-clone)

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

// NOLINTEND(*-branch-clone)



