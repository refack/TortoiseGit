// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2011, 2023 Sven Strickroth, <email@cs-ware.de>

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
//

#pragma once


#include "Resources/resource.h"

#include "Utils/HistoryCombo.h"
import StandAloneDlg;	// CHorizontalResizableStandAloneDialog, the base class

class CBisectStartDlg : public CHorizontalResizableStandAloneDialog
{
	DECLARE_DYNAMIC(CBisectStartDlg)

public:
	CBisectStartDlg(CWnd* pParent = nullptr);   // standard constructor
	virtual ~CBisectStartDlg();

	// Dialog Data
	enum { IDD = IDD_BISECTSTART };

	CString			m_sLastGood;
	CString			m_sFirstBad;

protected:
	BOOL OnInitDialog() override;

	void DoDataExchange(CDataExchange* pDX) override;    // DDX/DDV support

	DECLARE_MESSAGE_MAP()

	afx_msg void OnBnClickedOk();
	afx_msg void OnBnClickedButtonGood();
	afx_msg void OnBnClickedButtonBad();
	// not const: ON_*_CHANGE casts the handler to AFX_PMSG, a non-const member pointer
	afx_msg void OnChangedRevision() {
		this->GetDlgItem(IDOK)->EnableWindow(!(m_cLastGoodRevision.GetString().Trim().IsEmpty() || m_cFirstBadRevision.GetString().Trim().IsEmpty()));
	}

	CHistoryCombo	m_cLastGoodRevision;
	CHistoryCombo	m_cFirstBadRevision;

public:
	CString			m_LastGoodRevision;
	CString			m_FirstBadRevision;
};
