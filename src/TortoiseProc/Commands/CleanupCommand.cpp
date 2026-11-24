// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2009, 2011-2021, 2023, 2026 - TortoiseGit
// Copyright (C) 2007-2008 - TortoiseSVN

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
#include "stdafx.h"
#include "std.h"

import ProgressDlg;
import SysProgressDlg;
import TGitMessageBox;
import TortoiseProc;	// TortoiseProc::GetExplorerHWND

#include "CleanupCommand.h"
#include "ProtoModules/CleanTypeDlg.h"



namespace {


struct SubmodulePayload {
	std::vector<std::wstring>& list; // NOLINT(*-avoid-const-or-ref-data-members)
	CString basePath;
	std::vector<std::wstring> prefixList{};


	explicit SubmodulePayload(
		std::vector<std::wstring>& alist,
		const CString& abasePath = L"",
		const std::vector<std::wstring>& aprefixList = std::vector<std::wstring>()
	) :
		list(alist)
		, basePath(abasePath)
		, prefixList(aprefixList) {}
};


}



static bool GetSubmodulePathList(SubmodulePayload& payload);


static int SubmoduleCallback(git_submodule* sm, const char* /*name*/, void* payload) {
	const auto* spayload = static_cast<SubmodulePayload*>(payload);
	const auto path = tgit::str::GitUTF8ToCStringW(git_submodule_path(sm));
	CString fullPath(spayload->basePath);
	fullPath += L'\\';
	fullPath += path;
	if (!PathIsDirectory(fullPath))
		return 0;
	if (spayload->prefixList.empty()) {
		CTGitPath subPath(spayload->basePath.GetString());
		subPath.AppendPathString(path.GetString());
		spayload->list.push_back(subPath.GetGitPathString().c_str());
		SubmodulePayload tpayload(spayload->list, subPath.GetGitPathString().c_str());
		GetSubmodulePathList(tpayload);
	} else {
		for (size_t i = 0; i < spayload->prefixList.size(); ++i) {
			CString prefix = (spayload->prefixList.at(i) + L'/').c_str();
			if (StringUtils::StartsWith(path, prefix)) {
				CTGitPath subPath(spayload->basePath.GetString());
				subPath.AppendPathString(path.GetString());
				spayload->list.push_back(subPath.GetGitPathString().c_str());
				SubmodulePayload tpayload(spayload->list, subPath.GetGitPathString().c_str());
				GetSubmodulePathList(tpayload);
			}
		}
	}
	return 0;
}


static bool GetSubmodulePathList(SubmodulePayload& payload) {
	const wil::unique_git_repository repo = TGitH::OpenGitRepository(tgit::str::StringView{ payload.basePath });
	if (!repo) {
		// Silence the warning message, submodule may not be initialized yet.
		return false;
	}

	if (git_submodule_foreach(repo.get(), SubmoduleCallback, &payload)) {
		MessageBox(TortoiseProc::GetExplorerHWND(),
		           TGitH::GetLibGit2LastErr(L"Could not get submodule list."),
		           L"TortoiseGit",
		           MB_ICONERROR);
		return false;
	}

	return true;
}


static bool GetFilesToCleanUp(CTGitPathList& delList,
                              const til::ArgvData& baseCmd,
                              const CGit* pGit,
                              const CString& path,
                              const boolean quotepath,
                              CSysProgressDlg& sysProgressDlg) {
	auto cmd = baseCmd;
	if (!path.IsEmpty())
		cmd.push_range({ L"--"s, std::wstring{ path } });

	tgit::wstr::CString cmdouterr;
	if (GitCall::RunReceiver(
		cmd,
		[&](std::string_view line) {
			if (!line.starts_with("Would remove "))
				return;

			line.remove_prefix(strlen("Would remove "));
			if (line.empty())
				return;

			const auto pathString = (quotepath && line[0] == '"') ?
				CTGitPath{ TGitH::UnescapeGitQuotePathA(line.substr(1)) } :
				CTGitPath{ CUnicodeUtils::StdGetUnicode<::CStringW>(line, CP_UTF8) };
			delList.AddPath(CTGitPath(pGit->CombinePath(pathString)));
		},
		&cmdouterr
	)) {
		if (cmdouterr.IsEmpty())
			cmdouterr.Format(IDS_GITEXEERROR_NOMESSAGE, cmd.SerializeArgv(false).c_str());
		MessageBox(TortoiseProc::GetExplorerHWND(), cmdouterr, L"TortoiseGit", MB_ICONERROR);
		return false;
	}

	if (sysProgressDlg.HasUserCancelled()) {
		CMessageBox::Show(TortoiseProc::GetExplorerHWND(), IDS_USERCANCELLED, IDS_APPNAME, MB_OK);
		return false;
	}

	return true;
}


// NOLINT(*-function-cognitive-complexity)
static bool DoCleanUp(const CTGitPathList& pathList,
                      int cleanType,
                      bool bDir,
                      bool bDirUnmanagedRepos,
                      bool bSubmodules,
                      bool bDryRun,
                      bool bNoRecycleBin) {
	til::ArgvData cmd{ L"git.exe", L"clean" };
	if (bDryRun || !bNoRecycleBin)
		cmd << L"-n";
	if (bDir)
		cmd << L"-d";
	switch (cleanType) {
	case 0:
		cmd << L"-fx";
		break;
	case 1:
		cmd << L"-f";
		break;
	case 2:
		cmd << L"-fX";
		break;
	default:
		std::unreachable();
	}
	if (bDirUnmanagedRepos)
		cmd << L"-f";

	std::vector<std::wstring> submoduleList;
	if (bSubmodules) {
		SubmodulePayload payload(submoduleList);
		payload.basePath = CTGitPath(GitCall::m_CurrentDirStorage).GetGitPathString().c_str();
		if (pathList.GetCount() != 1 || pathList.GetCount() == 1 && !pathList[0].IsEmpty()) {
			for (int i = 0; i < pathList.GetCount(); ++i) {
				if (pathList[i].IsDirectory())
					payload.prefixList.push_back(pathList[i].GetGitPathString().c_str());
				else
					payload.prefixList.push_back(pathList[i].GetContainingDirectory().GetGitPathString().c_str());
			}
		}
		if (!GetSubmodulePathList(payload))
			return false;
		std::ranges::sort(submoduleList);
	}

	if (bDryRun || bNoRecycleBin) {
		CProgressDlg progress;
		for (int i = 0; i < pathList.GetCount(); ++i) {
			CString path;
			if (pathList[i].IsDirectory() && !pathList[i].IsWCRoot())
				path = pathList[i].GetGitPathString().c_str();
			else
				path = pathList[i].GetContainingDirectory().GetGitPathString().c_str();

			if (pathList[i].IsWCRoot() && pathList[i].GetStdPath() != GitCall::m_CurrentDirStorage) {
				if (PathIsRelative(pathList[i].GetWinPathString().c_str()))
					progress.m_GitDirList.push_back(
						std::wstring(g_Git.CombinePath(pathList[i].GetWinPathString().c_str())));
				else
					progress.m_GitDirList.push_back(pathList[i].GetWinPathString().c_str());
			} else {
				progress.m_GitDirList.push_back(std::wstring(GitCall::m_CurrentDirStorage));
			}
			auto clean = cmd;
			if (!path.IsEmpty())
				clean.push_range({ L"--", path.GetString() });
			progress.m_GitCmdList.push_back(std::move(clean));
		}

		for (const auto& dir : submoduleList) {
			progress.m_GitDirList.push_back(CTGitPath(dir.c_str()).GetWinPathString());
			progress.m_GitCmdList.push_back(cmd);
		}

		progress.m_PostCmdCallback = [&](const DWORD status, PostCmdList& postCmdList) {
			if (status)
				postCmdList.emplace_back(IDS_MSGBOX_RETRY,
				                         [&] {
					                         DoCleanUp(pathList,
					                                   cleanType,
					                                   bDir,
					                                   bDirUnmanagedRepos,
					                                   bSubmodules,
					                                   bDryRun,
					                                   bNoRecycleBin);
				                         });

			if (status || !bDryRun)
				return;

			if (bNoRecycleBin) {
				postCmdList.emplace_back(IDS_CLEAN_NO_RECYCLEBIN,
				                         [&] {
					                         DoCleanUp(pathList,
					                                   cleanType,
					                                   bDir,
					                                   bDirUnmanagedRepos,
					                                   bSubmodules,
					                                   FALSE,
					                                   TRUE);
				                         });
				postCmdList.emplace_back(IDS_CLEAN_TO_RECYCLEBIN,
				                         [&] {
					                         DoCleanUp(pathList,
					                                   cleanType,
					                                   bDir,
					                                   bDirUnmanagedRepos,
					                                   bSubmodules,
					                                   FALSE,
					                                   FALSE);
				                         });
			} else {
				postCmdList.emplace_back(IDS_CLEAN_TO_RECYCLEBIN,
				                         [&] {
					                         DoCleanUp(pathList,
					                                   cleanType,
					                                   bDir,
					                                   bDirUnmanagedRepos,
					                                   bSubmodules,
					                                   FALSE,
					                                   FALSE);
				                         });
				postCmdList.emplace_back(IDS_CLEAN_NO_RECYCLEBIN,
				                         [&] {
					                         DoCleanUp(pathList,
					                                   cleanType,
					                                   bDir,
					                                   bDirUnmanagedRepos,
					                                   bSubmodules,
					                                   FALSE,
					                                   TRUE);
				                         });
			}
		};

		INT_PTR result = progress.DoModal();
		return result == IDOK;
	} else {
		CSysProgressDlg sysProgressDlg;
		sysProgressDlg.SetTitle(CString(MAKEINTRESOURCE(IDS_APPNAME)));
		sysProgressDlg.SetLine(1, CString(MAKEINTRESOURCE(IDS_PROC_CLEANUP_INFO1)));
		sysProgressDlg.SetLine(2, CString(MAKEINTRESOURCE(IDS_PROGRESSWAIT)));
		sysProgressDlg.SetShowProgressBar(false);
		std::ignore = sysProgressDlg.ShowModeless(static_cast<HWND>(nullptr), true);

		bool quotepath = g_Git.GetConfigValueBool(L"core.quotepath", true);

		CTGitPathList delList;
		for (int i = 0; i < pathList.GetCount(); ++i) {
			CString path;
			if (pathList[i].IsDirectory() && !pathList[i].IsWCRoot())
				path = pathList[i].GetGitPathString().c_str();
			else
				path = pathList[i].GetContainingDirectory().GetGitPathString().c_str();

			if (pathList[i].IsWCRoot() && pathList[i].GetStdPath() != GitCall::m_CurrentDirStorage) {
				CGit git;
				if (PathIsRelative(pathList[i].GetWinPathString().c_str()))
					git.SetCurrentDirExact(g_Git.CombinePath(pathList[i].GetWinPathString().c_str()));
				else
					git.SetCurrentDirExact(pathList[i].GetWinPathString().c_str());
				if (!GetFilesToCleanUp(delList, cmd, &git, path, quotepath, sysProgressDlg))
					return false;
			} else if (!GetFilesToCleanUp(delList, cmd, &g_Git, path, quotepath, sysProgressDlg)) {
				return false;
			}
		}

		for (const auto& dir : submoduleList) {
			CGit git;
			git.SetCurrentDirExact(dir.c_str());
			if (!GetFilesToCleanUp(delList, cmd, &git, L"", quotepath, sysProgressDlg))
				return false;
		}

		delList.DeleteAllFiles(true, false, true);

		sysProgressDlg.Stop();
	}

	return true;
}


bool CleanupCommand::Execute() {
	bool bRet = false;

	CCleanTypeDlg dlg;
	dlg.m_pathList = pathList;
	if (dlg.DoModal() == IDOK) {
		bRet = DoCleanUp(
			pathList,
			dlg.m_CleanType,
			dlg.m_bDir == BST_CHECKED,
			dlg.m_bDirUnmanagedRepo == BST_CHECKED,
			dlg.m_bSubmodules == BST_CHECKED,
			dlg.m_bDryRun == BST_CHECKED,
			dlg.m_bNoRecycleBin == BST_CHECKED
		);

		CShellUpdater::Instance().Flush();
	}
	return bRet;
}
