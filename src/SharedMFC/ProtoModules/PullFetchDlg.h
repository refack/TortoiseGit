// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2008-2017, 2023 - TortoiseGit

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

#include "Utils/HistoryCombo.h"
#include "HyperLink.h"
import StandAloneDlg;	// CHorizontalResizableStandAloneDialog, the base class
import Registry;
// CPullFetchDlg dialog

class CPullFetchDlg : public CHorizontalResizableStandAloneDialog
{
public:

	DECLARE_DYNAMIC(CPullFetchDlg)


	explicit CPullFetchDlg(CWnd* pParent = nullptr)
	: CHorizontalResizableStandAloneDialog(CPullFetchDlg::IDD, pParent)
	, m_IsPull(TRUE)
	, m_bRebase(BST_UNCHECKED)
	, m_bRebasePreserveMerges(false)
	, m_bRebaseActivatedInConfigForPull(false)
	, m_bPrune(BST_INDETERMINATE)
	, m_bSquash(BST_UNCHECKED)
	, m_bNoFF(BST_UNCHECKED)
	, m_bFFonly(BST_UNCHECKED)
	, m_bFetchTags(BST_INDETERMINATE)
	, m_bNoCommit(BST_UNCHECKED)
	, m_bDepth(BST_UNCHECKED)
	, m_nDepth(1)
	, m_bAllRemotes(BST_UNCHECKED)
	, m_bNamedRemoteFetchAll(wil::reg::try_get_tgit_bool(L"NamedRemoteFetchAll").value_or(true))
	{}


	virtual ~CPullFetchDlg() override = default;

// Dialog Data
	enum { IDD = IDD_PULLFETCH };

protected:
	void DoDataExchange(CDataExchange* pDX) override;    // DDX/DDV support
	CHistoryCombo	m_Remote;
	CHistoryCombo	m_Other;
	CHistoryCombo	m_RemoteBranch;
	BOOL OnInitDialog() override;
	CRegString	m_RemoteReg{};
	CRegDWORD	m_regRebase{};
	CRegDWORD	m_regFFonly{};

	DECLARE_MESSAGE_MAP()
public:
	BOOL		m_IsPull;
	BOOL		m_bRebase;
	bool		m_bRebasePreserveMerges;
	bool		m_bRebaseActivatedInConfigForPull;
	BOOL		m_bPrune;
	BOOL		m_bSquash;
	BOOL		m_bNoFF;
	BOOL		m_bFFonly;
	BOOL		m_bFetchTags;
	BOOL		m_bNoCommit;
	BOOL		m_bDepth;
	int			m_nDepth;
	BOOL		m_bAllRemotes;
	CString		m_PreSelectRemote;

	CString		m_RemoteURL;
	CString		m_RemoteBranchName;

protected:
	CString		m_configPullRemote;
	CString		m_configPullBranch;

	CHyperLink	m_RemoteManage;

	bool		m_bNamedRemoteFetchAll{};

	afx_msg void OnCbnSelchangeRemote();
	afx_msg void OnBnClickedRd();
	afx_msg void OnBnClickedOk();
	void Refresh();
	afx_msg void OnStnClickedRemoteManage();
	afx_msg void OnBnClickedButtonBrowseRef();
	afx_msg void OnBnClickedCheckDepth();
	afx_msg void OnBnClickedCheckFfonly();
};
