// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2009-2016, 2019, 2023, 2025-2026 - TortoiseGit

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
#include "ResolveProgressCommand.h"
import TGitMessageBox;
import AppUtils.Launch;
import AppUtils.Workflow;
import TortoiseProc.MassiveGitTask;
using MassiveGitTask::CMassiveGitTask;

using Git_WC_Notify_Action = CGitProgressList::WC_File_NotificationData::Git_WC_Notify_Action;

bool ResolveProgressCommand::Run(CGitProgressList* list, CString& sWindowTitle, int& m_itemCountTotal, int& m_itemCount)
{
	list->SetWindowTitle(IDS_PROGRS_TITLE_RESOLVE, CString(g_Git.CombinePath(m_targetPathList.GetCommonRoot().GetUIPathString().c_str()).c_str()), sWindowTitle);
	list->SetBackgroundImage(IDI_RESOLVE_BKG);

	m_PostCmdCallback = [](DWORD status, PostCmdList& postCmdList)
	{
		if (status)
			return;

		postCmdList.emplace_back(IDI_COMMIT, IDS_MENUCOMMIT, []
		{
			CString sCmd;
			sCmd.Format(L"/command:commit /path:\"%s\"", GitCall::m_CurrentDirStorage.c_str());
			TortoiseProc::RunTortoiseGitProc(sCmd);
		});
	};

	CBlockCacheForPath block(GitCall::m_CurrentDirStorage.c_str());

	if (m_resolveWith == ResolveWith::Current)
	{
		CMassiveGitTask addTask{ L"add -f" };
		for (auto& path : m_targetPathList)
		{
			if ((path.m_Action & CTGitPath::LOGACTIONS_UNMERGED) == 0)
			{
				list->AddNotify(new CGitProgressList::WC_File_NotificationData(path, Git_WC_Notify_Action::Skip));
				++m_itemCount;
				continue;
			}

			addTask.AddFile(path);
			CAppUtils::RemoveTempMergeFile(path);
		}

		m_itemCountTotal = addTask.GetListCount();

		addTask.SetProgressList(list);
		addTask.SetProgressCallback([&m_itemCount, &list](const CTGitPath& path, int) {
			list->AddNotify(new CGitProgressList::WC_File_NotificationData(path, Git_WC_Notify_Action::Resolved));
			++m_itemCount;
		});
		if (!addTask.Execute(list->m_bCancelled))
			return false;

		CShellUpdater::Instance().AddPathsForUpdate(m_targetPathList);
		return true;
	}

	wil::unique_git_index gitIndex;
	{
		const wil::unique_git_repository repo = g_Git.GetGitRepository();
		if (!repo || git_repository_index(gitIndex.put(), repo.get()) < 0)
		{
			list->ReportGitError();
			return false;
		}
	}

	int destinationStage = (m_resolveWith == ResolveWith::Theirs ? 3 : 2);
	CMassiveGitTask addTask{ L"add -f" };
	CMassiveGitTask rmTask{ L"rm -f" };
	CString checkoutFromIndexTaskCmd;
	checkoutFromIndexTaskCmd.Format(L"checkout-index -f --stage=%d", destinationStage);
	CMassiveGitTask checkoutFromIndexTask{ checkoutFromIndexTaskCmd };
	for (auto& path : m_targetPathList)
	{
		bool baseIsFile = true, localIsFile = true, remoteIsFile = true;
		CGitHash baseHash, localHash, remoteHash;
		{
			const git_index_entry* ancestor = nullptr;
			const git_index_entry* our = nullptr;
			const git_index_entry* their = nullptr;
			if (int err = git_index_conflict_get(&ancestor, &our, &their, gitIndex.get(), CUnicodeUtils::StdGetUTF8(path.GetGitPathString()).c_str()); err == GIT_ENOTFOUND)
			{
				list->AddNotify(new CGitProgressList::WC_File_NotificationData(path, Git_WC_Notify_Action::Skip));
				++m_itemCount;
				continue;
			}
			else if (err < 0)
			{
				list->ReportGitError();
				return false;
			}

			if (ancestor) // stage == 1
			{
				baseHash = ancestor->id;
				baseIsFile = (ancestor->mode & S_IFDIR) != S_IFDIR;
			}
			if (our) // stage == 2
			{
				localHash = our->id;
				localIsFile = (our->mode & S_IFDIR) != S_IFDIR;
			}
			if (their) // stage == 3
			{
				remoteHash = their->id;
				remoteIsFile = (their->mode & S_IFDIR) != S_IFDIR;
			}
		}

		ASSERT(m_resolveWith != ResolveWith::Current);
		CGitHash destinationHash = (m_resolveWith == ResolveWith::Theirs ? remoteHash : localHash);
		if (destinationHash.IsEmpty())
		{
			if (!PathIsDirectory(path.GetGitPathString().c_str()))
			{
				rmTask.AddFile(path);
				CAppUtils::RemoveTempMergeFile(path);
				continue;
			}

			CString output; // retest with registered submodule!
			const std::vector<std::wstring> gitcmd{ L"git.exe", L"rm", L"-f", L"--", path.GetGitPathString() };
			if (GitCall::Run(gitcmd, &output, CP_UTF8))
			{
				// a .git folder in a submodule which is not in .gitmodules cannot be deleted using "git rm"
				if (!PathIsDirectoryEmpty(path.GetGitPathString().c_str()))
				{
					CString message(output);
					output += L"\n\n";
					output.AppendFormat(IDS_PROC_DELETEBRANCHTAG, path.GetWinPath());
					CString deleteButton;
					deleteButton.LoadString(IDS_DELETEBUTTON);
					CString abortButton;
					abortButton.LoadString(IDS_ABORTBUTTON);
					if (CMessageBox::Show(list->GetSafeHwnd(), output, L"TortoiseGit", 2, IDI_QUESTION, deleteButton, abortButton) == 2)
					{
						list->ReportUserCanceled();
						return false;
					}
					path.Delete(true, true);
					output.Empty();
					if (!GitCall::Run(gitcmd, &output, CP_UTF8))
					{
						list->AddNotify(new CGitProgressList::WC_File_NotificationData(path, Git_WC_Notify_Action::Resolved));
						++m_itemCount;
						CAppUtils::RemoveTempMergeFile(path);
						continue;
					}
				}
				list->ReportError(output);
				return false;
			}
			continue;
		}

		if (bool targetWillBeAFile = (m_resolveWith == ResolveWith::Theirs ? remoteIsFile : localIsFile); !targetWillBeAFile)
		{
			CTGitPath fullPath;
			fullPath.SetFromWin(g_Git.CombinePath(path));
			if (!fullPath.IsWCRoot()) // check if submodule is initialized
			{
				CString output;
				if (!fullPath.IsDirectory())
				{
					if (GitCall::Run({ L"git.exe", L"checkout-index", L"-f", std::format(L"--stage={}", destinationStage), L"--", path.GetGitPathString() }, &output, CP_UTF8))
					{
						list->ReportError(output);
						return false;
					}
				}
				// The path used to be quoted *inside* the --cacheinfo value, which
				// only made sense while the value had to survive being parsed back
				// out of a flat command line. As a single argv element it carries no
				// quotes, or git would look for a file whose name begins with one.
				if (GitCall::Run({ L"git.exe", L"update-index", L"--replace", L"--cacheinfo", std::format(L"0160000,{},{}", destinationHash.ToString(), path.GetGitPathString()) }, &output, CP_UTF8))
				{
					list->ReportError(output);
					return false;
				}
				CAppUtils::RemoveTempMergeFile(path);
				list->AddNotify(new CGitProgressList::WC_File_NotificationData(path, Git_WC_Notify_Action::Resolved));
				++m_itemCount;
				continue;
			}

			CGit subgit;
			subgit.m_IsUseGitDLL = false;
			subgit.SetCurrentDirExact(fullPath.GetWinPathString().c_str());
			CGitHash submoduleHead;
			if (subgit.GetHash(submoduleHead, L"HEAD"))
			{
				list->ReportError(subgit.GetGitLastErr(L"Could not get HEAD hash of submodule, this should not happen!"));
				return false;
			}
			if (submoduleHead != destinationHash)
			{
				const auto origPath = GitCall::m_CurrentDirStorage;
				g_Git.SetCurrentDirExact(fullPath.GetWinPathString().c_str());
				SetCurrentDirectory(GitCall::m_CurrentDirStorage.c_str());
				if (!CAppUtils::GitReset(list->GetSafeHwnd(), CString((destinationHash.ToString()).c_str())))
				{
					g_Git.SetCurrentDirExact(origPath);
					SetCurrentDirectory(GitCall::m_CurrentDirStorage.c_str());
					list->ReportUserCanceled();
					return false;
				}
				g_Git.SetCurrentDirExact(origPath);
				SetCurrentDirectory(GitCall::m_CurrentDirStorage.c_str());
			}
			addTask.AddFile(path);
			CAppUtils::RemoveTempMergeFile(path);
			continue;
		}

		checkoutFromIndexTask.AddFile(path); // theoretically not needed for a deleted/modified conflcit as the file in the worktree already contains the modified version, but the user requested to use the staged version
		addTask.AddFile(path);
		CAppUtils::RemoveTempMergeFile(path);
	}

	rmTask.SetProgressList(list);
	rmTask.SetProgressCallback([&m_itemCount, &list](const CTGitPath& path, int) {
		list->AddNotify(new CGitProgressList::WC_File_NotificationData(path, Git_WC_Notify_Action::Resolved));
		++m_itemCount;
	});
	checkoutFromIndexTask.SetProgressList(list);
	checkoutFromIndexTask.SetProgressCallback([](const CTGitPath&, int) {});
	addTask.SetProgressList(list);
	addTask.SetProgressCallback([&m_itemCount, &list](const CTGitPath& path, int) {
		list->AddNotify(new CGitProgressList::WC_File_NotificationData(path, Git_WC_Notify_Action::Resolved));
		++m_itemCount;
	});

	BOOL cancel = FALSE;
	if (!rmTask.Execute(cancel) || !checkoutFromIndexTask.Execute(cancel) || !addTask.Execute(cancel))
		return false;

	CShellUpdater::Instance().AddPathsForUpdate(m_targetPathList);

	return true;
}

bool ResolveProgressCommand::ShowInfo(CString& info)
{
	info = L"You need commit your change after resolve conflict";
	return true;
}
