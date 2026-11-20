// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2013-2017, 2024-2025 - TortoiseGit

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

import TortoiseProc;
import Git2Prompts;
#include "FetchProgressCommand.h"

bool FetchProgressCommand::Run(CGitProgressList* list, CString& sWindowTitle, int& /*m_itemCountTotal*/, int& /*m_itemCount*/)
{
	if (!g_Git.UsingLibGit2(TGitH::GIT_CMD_FETCH))
	{
		// should never run to here
		ASSERT(0);
		return false;
	}

	list->SetWindowTitle(IDS_PROGRS_TITLE_FETCH, CString(GitCall::m_CurrentDirStorage.c_str()), sWindowTitle);
	list->SetBackgroundImage(IDI_UPDATE_BKG);
	list->ReportCmd(CString(MAKEINTRESOURCE(IDS_PROGRS_TITLE_FETCH)) + L' ' + m_url.GetGitPathString().c_str() + L' ' + m_RefSpec);

	CStringA url = CUnicodeUtils::GetUTF8<CStringA>(m_url.GetGitPathString());

	CSmartAnimation animate(list->m_pAnimate);

	const wil::unique_git_repository repo(g_Git.GetGitRepository());
	if (!repo)
	{
		list->ReportGitError();
		return false;
	}

	wil::unique_git_remote remote;
	// first try with a named remote (e.g. "origin")
	if (git_remote_lookup(remote.put(), repo.get(), url) < 0)
	{
		// retry with repository located at a specific url
		if (git_remote_create_anonymous(remote.put(), repo.get(), url) < 0)
		{
			list->ReportGitError();
			return false;
		}
	}

	git_fetch_options fetchopts = GIT_FETCH_OPTIONS_INIT_V;
	fetchopts.prune = m_Prune;
	fetchopts.update_fetchhead = git_remote_update_flags::GIT_REMOTE_UPDATE_FETCHHEAD | git_remote_update_flags::GIT_REMOTE_UPDATE_REPORT_UNCHANGED;
	fetchopts.download_tags = m_AutoTag;
	git_remote_callbacks& callbacks = fetchopts.callbacks;
	callbacks.reserved_update_tips = RemoteUpdatetipsCallback;
	callbacks.sideband_progress = RemoteProgressCallback;
	callbacks.transfer_progress = FetchCallback;
	callbacks.completion = RemoteCompletionCallback;
	callbacks.credentials = TortoiseProc::Git2GetUserPassword;
	callbacks.certificate_check = TortoiseProc::Git2CertificateCheck;
	CGitProgressList::Payload cbpayload = { list, repo.get() };
	callbacks.payload = &cbpayload;

	if (!m_RefSpec.IsEmpty() && git_remote_add_fetch(repo.get(), git_remote_name(remote.get()), CUnicodeUtils::GetUTF8<CStringA>(m_RefSpec)))
		goto error;

	if (git_remote_fetch(remote.get(), nullptr, &fetchopts, nullptr) < 0)
		goto error;

	// Not setting m_PostCmdCallback here, as clone is only called from AppUtils.cpp

	return true;

error:
	list->ReportGitError();
	return false;
}
