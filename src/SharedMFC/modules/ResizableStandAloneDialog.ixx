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



