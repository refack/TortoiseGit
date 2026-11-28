// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2013-2021, 2023-2025 - TortoiseGit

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

import Tooltip;
import git_h;
import str_utils;
import TempFiles;

class CSettings;

class CGitSettings
{
public:
	CGitSettings() = default;

protected:
	CComboBox m_cSaveTo;
	enum
	{
		CFG_SRC_EFFECTIVE = 0,
		CFG_SRC_LOCAL = 1,
		CFG_SRC_PROJECT = 2,
		CFG_SRC_GLOBAL = 3,
		CFG_SRC_SYSTEM = 4,
	};
	int		m_iConfigSource = CFG_SRC_EFFECTIVE;
	bool	m_bGlobal = false;
	bool	m_bIsBareRepo = false;
	bool	m_bHonorProjectConfig = false;

	void InitGitSettings(ISettingsPropPage *page, bool honorProjectConfig, CToolTips * tooltips)
	{
		m_bHonorProjectConfig = honorProjectConfig;

		if (tooltips)
		{
			tooltips->AddTool(IDC_RADIO_SETTINGS_LOCAL, IDS_CONFIG_LOCAL_TT);
			if (page->GetDlgItem(IDC_RADIO_SETTINGS_PROJECT) != nullptr)
				tooltips->AddTool(IDC_RADIO_SETTINGS_PROJECT, IDS_CONFIG_PROJECT_TT);
			tooltips->AddTool(IDC_RADIO_SETTINGS_GLOBAL, IDS_CONFIG_GLOBAL_TT);
		}

		m_bIsBareRepo = GitAdminDir::IsBareRepo(GitCall::m_CurrentDirStorage);
		if (const fs::path projTopDir = GitAdminDir::HasAdminDir(GitCall::m_CurrentDirStorage); !projTopDir.empty() || m_bIsBareRepo)
		{
			CString title;
			page->GetWindowText(title);
			page->SetWindowText(title + L" - " + projTopDir.c_str());
			page->GetDlgItem(IDC_RADIO_SETTINGS_LOCAL)->EnableWindow(TRUE);

			m_cSaveTo.AddString(CString(MAKEINTRESOURCE(IDS_CONFIG_LOCAL)));

			if (page->GetDlgItem(IDC_RADIO_SETTINGS_PROJECT) != nullptr)
			{
				page->GetDlgItem(IDC_RADIO_SETTINGS_PROJECT)->EnableWindow(honorProjectConfig);
				if (honorProjectConfig && !m_bIsBareRepo)
					m_cSaveTo.AddString(CString(MAKEINTRESOURCE(IDS_CONFIG_PROJECT)));
			}
		}
		else
		{
			m_bGlobal = true;
			page->GetDlgItem(IDC_RADIO_SETTINGS_LOCAL)->EnableWindow(FALSE);
			if (page->GetDlgItem(IDC_RADIO_SETTINGS_PROJECT) != nullptr)
				page->GetDlgItem(IDC_RADIO_SETTINGS_PROJECT)->EnableWindow(FALSE);
		}
		m_cSaveTo.AddString(CString(MAKEINTRESOURCE(IDS_CONFIG_GLOBAL)));
		m_cSaveTo.SetCurSel(0);

		page->CheckRadioButton(IDC_RADIO_SETTINGS_EFFECTIVE, IDC_RADIO_SETTINGS_SYSTEM, IDC_RADIO_SETTINGS_EFFECTIVE + m_iConfigSource);

		CMessageBox::ShowCheck(GetDialogHwnd(), IDS_HIERARCHICALCONFIG, IDS_APPNAME, MB_ICONINFORMATION | MB_OK, L"HintHierarchicalConfig", IDS_MSGBOX_DONOTSHOWAGAIN);

		LoadData();
	}

	bool Save(git_config * config, const CString &key, const CString &value, const bool deleteKey = false)
	{
		CStringA keyA = CUnicodeUtils::GetUTF8<CStringA>(key);
		int err = 0;
		if (deleteKey)
		{
			git_config_entry* entry = nullptr;
			if (git_config_get_entry(&entry, config, keyA) == GIT_ENOTFOUND)
				return true;
			git_config_entry_free(entry);
			err = git_config_delete_entry(config, keyA);
		}
		else
		{
			CStringA valueA = CUnicodeUtils::GetUTF8<CStringA>(value);
			err = git_config_set_string(config, keyA, valueA);
		}
		if (err)
		{
			CString msg;
			msg.FormatMessage(IDS_PROC_SAVECONFIGFAILED, static_cast<LPCWSTR>(key), static_cast<LPCWSTR>(value));
			CMessageBox::Show(GetDialogHwnd(), TGitH::GetLibGit2LastErr(msg), L"TortoiseGit", MB_OK | MB_ICONERROR);
			return false;
		}
		return true;
	}

	void LoadData()
	{
		const wil::unique_git_repository repo(g_Git.GetGitRepository());
		wil::unique_git_config config;
		git_config_new(config.put());
		if (!m_bGlobal && (m_iConfigSource == CFG_SRC_EFFECTIVE || m_iConfigSource == CFG_SRC_LOCAL))
		{
			if (git_config_add_file_ondisk(config.get(), TGitPath::ToGitPathA(TGitH::GetGitLocalConfig().native()).c_str(), GIT_CONFIG_LEVEL_APP, repo.get(), FALSE)) // this needs to have the highest priority in order to override .tgitconfig settings
				MessageBox(nullptr, TGitH::GetLibGit2LastErr(), L"TortoiseGit", MB_ICONEXCLAMATION);
		}
		if ((m_iConfigSource == CFG_SRC_EFFECTIVE && m_bHonorProjectConfig) || m_iConfigSource == CFG_SRC_PROJECT)
		{
			if (!m_bIsBareRepo)
			{
				if (git_config_add_file_ondisk(config.get(), TGitPath::ToGitPathA(g_Git.CombinePath(L".tgitconfig").native()).c_str(), GIT_CONFIG_LEVEL_LOCAL, nullptr, FALSE)) // this needs to have the second highest priority
					MessageBox(nullptr, TGitH::GetLibGit2LastErr(), L"TortoiseGit", MB_ICONEXCLAMATION);
			}
			else
			{
				CString tmpFile = TempFiles::GetTempFilePath(true).GetWinPathString().c_str();
				CTGitPath path(L".tgitconfig");
				if (g_Git.GetOneFile(L"HEAD", path, tmpFile) == 0)
				{
					if (git_config_add_file_ondisk(config.get(), CGit::GetGitPathStringA(tmpFile), GIT_CONFIG_LEVEL_LOCAL, nullptr, FALSE)) // this needs to have the second highest priority
						MessageBox(nullptr, TGitH::GetLibGit2LastErr(), L"TortoiseGit", MB_ICONEXCLAMATION);
				}
			}
		}
		if (m_iConfigSource == CFG_SRC_EFFECTIVE || m_iConfigSource == CFG_SRC_GLOBAL)
		{
			if (git_config_add_file_ondisk(config.get(), TGitPath::ToGitPathA(TGitH::GetGitGlobalConfig().native()).c_str(), GIT_CONFIG_LEVEL_GLOBAL, repo.get(), FALSE))
				MessageBox(nullptr, TGitH::GetLibGit2LastErr(), L"TortoiseGit", MB_ICONEXCLAMATION);
			else
			{
				if (git_config_add_file_ondisk(config.get(), TGitPath::ToGitPathA(TGitH::GetGitGlobalXDGConfig().native()).c_str(), GIT_CONFIG_LEVEL_XDG, repo.get(), FALSE))
					MessageBox(nullptr, TGitH::GetLibGit2LastErr(), L"TortoiseGit", MB_ICONEXCLAMATION);
			}
		}
		if (m_iConfigSource == CFG_SRC_EFFECTIVE || m_iConfigSource == CFG_SRC_SYSTEM)
		{
			if (git_config_add_file_ondisk(config.get(), TGitPath::ToGitPathA(TGitH::GetGitSystemConfig().native()).c_str(), GIT_CONFIG_LEVEL_SYSTEM, repo.get(), FALSE))
				MessageBox(nullptr, TGitH::GetLibGit2LastErr(), L"TortoiseGit", MB_ICONEXCLAMATION);
		}

		LoadDataImpl(config);

		EnDisableControls();
	}

	bool WarnUserSafeToDifferentDestination(int storeTo) const {
		if ((storeTo == IDS_CONFIG_GLOBAL && m_iConfigSource != CFG_SRC_GLOBAL) || (storeTo == IDS_CONFIG_PROJECT && m_iConfigSource != CFG_SRC_PROJECT) || (storeTo == IDS_CONFIG_LOCAL && m_iConfigSource != CFG_SRC_LOCAL))
		{
			CString dest;
			dest.LoadString(storeTo);
			CString msg;
			msg.Format(IDS_WARNUSERSAFEDIFFERENT, static_cast<LPCWSTR>(dest));
			if (CMessageBox::Show(GetDialogHwnd(), msg, IDS_APPNAME, 2, IDI_QUESTION, IDS_SAVEBUTTON, IDS_ABORTBUTTON) == 2)
				return false;
		}
		return true;
	}

	BOOL SafeData()
	{
		wil::unique_git_config config;
		git_config_new(config.put());

		int err;
		if (m_bGlobal || (m_cSaveTo.GetCurSel() == 1 && (!m_bHonorProjectConfig || m_bIsBareRepo)) || m_cSaveTo.GetCurSel() == 2) {
			if (!WarnUserSafeToDifferentDestination(IDS_CONFIG_GLOBAL))
				return FALSE;
			err = git_config_add_file_ondisk(config.get(), TGitPath::ToGitPathA(TGitH::GetGitGlobalXDGConfig().native()).c_str(), GIT_CONFIG_LEVEL_XDG, nullptr, FALSE);
			// write to ~/.gitconfig unless only the XDG file exists, as git does
			std::error_code ec;
			if (!err && (fs::exists(TGitH::GetGitGlobalConfig(), ec) || !fs::exists(TGitH::GetGitGlobalXDGConfig(), ec)))
				err = git_config_add_file_ondisk(config.get(), TGitPath::ToGitPathA(TGitH::GetGitGlobalConfig().native()).c_str(), GIT_CONFIG_LEVEL_GLOBAL, nullptr, FALSE);
		} else if (m_cSaveTo.GetCurSel() == 1 && !m_bIsBareRepo && m_bHonorProjectConfig) {
			if (!WarnUserSafeToDifferentDestination(IDS_CONFIG_PROJECT))
				return FALSE;
			err = git_config_add_file_ondisk(config.get(), TGitPath::ToGitPathA(g_Git.CombinePath(L".tgitconfig").native()).c_str(), GIT_CONFIG_LEVEL_APP, nullptr, FALSE);
		} else {
			if (!WarnUserSafeToDifferentDestination(IDS_CONFIG_LOCAL))
				return FALSE;
			err = git_config_add_file_ondisk(config.get(), TGitPath::ToGitPathA(TGitH::GetGitLocalConfig().native()).c_str(), GIT_CONFIG_LEVEL_LOCAL, nullptr, FALSE);
		}
		if (err) {
			MessageBox(nullptr, TGitH::GetLibGit2LastErr(), L"TortoiseGit", MB_ICONEXCLAMATION);
			return FALSE;
		}

		return SafeDataImpl(config);
	}

	virtual void LoadDataImpl(wil::unique_git_config& config) = 0;
	virtual BOOL SafeDataImpl(wil::unique_git_config& config) = 0;
	virtual void EnDisableControls() = 0;
	virtual HWND GetDialogHwnd() const = 0;

	static void AddTrueFalseToComboBox(CComboBox &combobox)
	{
		combobox.AddString(L"");
		combobox.AddString(L"true");
		combobox.AddString(L"false");
	}

	static void GetBoolConfigValueComboBox(wil::unique_git_config& config, const CString &key, CComboBox &combobox)
	{
		BOOL out = 0;
		if (TGitH::GetConfigBOOL(config.get(), tgit::str::StringView(key), out) == GIT_ENOTFOUND)
			combobox.SetCurSel(0);
		else if (out)
			combobox.SetCurSel(1);
		else
			combobox.SetCurSel(2);
	}
};

#define GITSETTINGS_DDX \
	DDX_Control(pDX, IDC_COMBO_SETTINGS_SAFETO, m_cSaveTo);

#define GITSETTINGS_RADIO_EVENT \
	ON_CBN_SELCHANGE(IDC_COMBO_SETTINGS_SAFETO, &ThisClass::OnChange) \
	ON_BN_CLICKED(IDC_RADIO_SETTINGS_EFFECTIVE, &ThisClass::OnBnClickedChangedConfigSource) \
	ON_BN_CLICKED(IDC_RADIO_SETTINGS_LOCAL, &ThisClass::OnBnClickedChangedConfigSource) \
	ON_BN_CLICKED(IDC_RADIO_SETTINGS_PROJECT, &ThisClass::OnBnClickedChangedConfigSource) \
	ON_BN_CLICKED(IDC_RADIO_SETTINGS_GLOBAL, &ThisClass::OnBnClickedChangedConfigSource) \
	ON_BN_CLICKED(IDC_RADIO_SETTINGS_SYSTEM, &ThisClass::OnBnClickedChangedConfigSource)

#define GITSETTINGS_ADJUSTCONTROLSIZE \
	AdjustControlSize(IDC_RADIO_SETTINGS_EFFECTIVE); \
	AdjustControlSize(IDC_RADIO_SETTINGS_LOCAL); \
	AdjustControlSize(IDC_RADIO_SETTINGS_PROJECT); \
	AdjustControlSize(IDC_RADIO_SETTINGS_GLOBAL); \
	AdjustControlSize(IDC_RADIO_SETTINGS_SYSTEM);

#define GITSETTINGS_RADIO_EVENT_HANDLE \
	afx_msg void OnBnClickedChangedConfigSource() \
	{ \
		m_iConfigSource = GetCheckedRadioButton(IDC_RADIO_SETTINGS_EFFECTIVE, IDC_RADIO_SETTINGS_SYSTEM) - IDC_RADIO_SETTINGS_EFFECTIVE; \
		if (m_iConfigSource == CFG_SRC_LOCAL) \
			m_cSaveTo.SelectString(0, CString(MAKEINTRESOURCE(IDS_CONFIG_LOCAL))); \
		else if (m_iConfigSource == CFG_SRC_PROJECT) \
			m_cSaveTo.SelectString(0, CString(MAKEINTRESOURCE(IDS_CONFIG_PROJECT))); \
		else if (m_iConfigSource == CFG_SRC_GLOBAL) \
			m_cSaveTo.SelectString(0, CString(MAKEINTRESOURCE(IDS_CONFIG_GLOBAL))); \
		LoadData(); \
	}
