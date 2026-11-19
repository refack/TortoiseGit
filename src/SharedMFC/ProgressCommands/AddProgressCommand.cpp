// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2011-2016, 2018-2020, 2023, 2025 - TortoiseGit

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

#include "stdafx.h"
import tgit;				// was the exe's std.h: tgit, and the names it made global
using namespace tgit;
import CShellUpdater;		// AddPathsForUpdate

import TortoiseProc;
#include "AddProgressCommand.h"
import TortoiseProc.MassiveGitTask;
import AppUtils.Launch;

using Git_WC_Notify_Action = CGitProgressList::WC_File_NotificationData::Git_WC_Notify_Action;

bool AddProgressCommand::Run(CGitProgressList* list, CString& sWindowTitle, int& m_itemCountTotal, int& m_itemCount)
{
	ATLASSERT(!(m_bExecutable && m_bSymlink));
	list->SetWindowTitle(IDS_PROGRS_TITLE_ADD, CString(g_Git.CombinePath(m_targetPathList.GetCommonRoot().GetUIPathString().c_str()).c_str()), sWindowTitle);
	list->SetBackgroundImage(IDI_ADD_BKG);
	if (m_bExecutable)
		list->ReportCmd(CString(MAKEINTRESOURCE(IDS_STATUSLIST_CONTEXT_ADD_EXE)));
	else if (m_bSymlink)
		list->ReportCmd(CString(MAKEINTRESOURCE(IDS_STATUSLIST_CONTEXT_ADD_LINK)));
	else
		list->ReportCmd(CString(MAKEINTRESOURCE(IDS_PROGRS_CMD_ADD)));

	m_itemCountTotal = m_targetPathList.GetCount();

	const wil::unique_git_repository repo(g_Git.GetGitRepository());
	if (!repo)
	{
		list->ReportGitError();
		return false;
	}

	wil::unique_git_index index;
	if (git_repository_index(index.put(), repo.get()))
	{
		list->ReportGitError();
		return false;
	}
	if (git_index_read(index.get(), true))
	{
		list->ReportGitError();
		return false;
	}

	for (m_itemCount = 0; m_itemCount < m_itemCountTotal; ++m_itemCount)
	{
		CStringA filePathA = CUnicodeUtils::GetUTF8<CStringA>(m_targetPathList[m_itemCount].GetGitPathString()).TrimRight(L'/');
		if (git_index_add_bypath(index.get(), filePathA))
		{
			list->ReportGitError();
			return false;
		}

		if (!m_targetPathList[m_itemCount].IsDirectory() && (m_bExecutable || m_bSymlink))
		{
			auto entry = const_cast<git_index_entry*>(git_index_get_bypath(index.get(), filePathA, 0));
			if (m_bExecutable)
				entry->mode = GIT_FILEMODE_BLOB_EXECUTABLE;
			else if (m_bSymlink)
				entry->mode = GIT_FILEMODE_LINK;
			if (git_index_add(index.get(), entry))
			{
				list->ReportGitError();
				return false;
			}
		}

		list->AddNotify(new CGitProgressList::WC_File_NotificationData(m_targetPathList[m_itemCount], Git_WC_Notify_Action::Add));

		if (list->IsCancelled() == TRUE)
		{
			list->ReportUserCanceled();
			return false;
		}
	}

	if (git_index_write(index.get()))
	{
		list->ReportGitError();
		return false;
	}

	CShellUpdater::Instance().AddPathsForUpdate(m_targetPathList);

	m_PostCmdCallback = [this](DWORD status, PostCmdList& postCmdList)
	{
		if (status)
			return;

		if (m_bShowCommitButtonAfterAdd)
			postCmdList.emplace_back(IDI_COMMIT, IDS_MENUCOMMIT, []
			{
				CString sCmd;
				sCmd.Format(L"/command:commit /path:\"%s\"", GitCall::m_CurrentDirStorage.c_str());
				TortoiseProc::RunTortoiseGitProc(sCmd);
			});
		if (!(m_bExecutable || m_bSymlink))
		{
			postCmdList.emplace_back(IDI_ADD, IDS_STATUSLIST_CONTEXT_ADD_EXE, [this] {
				std::ignore = SetFileMode(GIT_FILEMODE_BLOB_EXECUTABLE);
			});
			postCmdList.emplace_back(IDI_ADD, IDS_STATUSLIST_CONTEXT_ADD_LINK, [this] {
				std::ignore = SetFileMode(GIT_FILEMODE_LINK);
			});
		}
	};

	return true;
}

bool AddProgressCommand::SetFileMode(uint32_t mode) const {
	const wil::unique_git_repository repo(g_Git.GetGitRepository());
	if (!repo)
	{
		MessageBox(nullptr, TGitH::GetLibGit2LastErr(L"Could not open repository."), L"TortoiseGit", MB_ICONERROR);
		return false;
	}

	wil::unique_git_index index;
	if (git_repository_index(index.put(), repo.get()))
	{
		MessageBox(nullptr, TGitH::GetLibGit2LastErr(L"Could not get index."), L"TortoiseGit", MB_ICONERROR);
		return false;
	}
	if (git_index_read(index.get(), true))
	{
		MessageBox(nullptr, TGitH::GetLibGit2LastErr(L"Could not read index."), L"TortoiseGit", MB_ICONERROR);
		return false;
	}

	for (int i = 0; i < m_targetPathList.GetCount(); ++i)
	{
		if (m_targetPathList[i].IsDirectory())
			continue;
		CStringA filePathA = CUnicodeUtils::GetUTF8<CStringA>(m_targetPathList[i].GetGitPathString()).TrimRight(L'/');
		auto entry = const_cast<git_index_entry*>(git_index_get_bypath(index.get(), filePathA, 0));
		if (!entry)
		{
			MessageBox(nullptr, TGitH::GetLibGit2LastErr(L"Could not update file mode."), L"TortoiseGit", MB_ICONERROR);
			return false;
		}
		entry->mode = mode;
		if (git_index_add(index.get(), entry))
		{
			MessageBox(nullptr, TGitH::GetLibGit2LastErr(L"Could not update index."), L"TortoiseGit", MB_ICONERROR);
			return false;
		}
	}

	if (git_index_write(index.get()))
	{
		MessageBox(nullptr, TGitH::GetLibGit2LastErr(L"Could not write index."), L"TortoiseGit", MB_ICONERROR);
		return false;
	}

	return true;
}
