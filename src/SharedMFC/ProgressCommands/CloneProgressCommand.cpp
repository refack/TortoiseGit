// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2013-2015, 2019, 2021, 2023, 2025 - TortoiseGit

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
import ShellEnvironment;
#include "CloneProgressCommand.h"


bool CloneProgressCommand::Run(CGitProgressList* list, CString& sWindowTitle, int& /*m_itemCountTotal*/, int& /*m_itemCount*/)
{
	if (!g_Git.UsingLibGit2(TGitH::GIT_CMD_CLONE))
	{
		// should never run to here
		ASSERT(FALSE);
		return false;
	}
	list->SetWindowTitle(IDS_PROGRS_TITLE_CLONE, m_url.GetGitPathString().c_str(), sWindowTitle);
	list->SetBackgroundImage(IDI_SWITCH_BKG);
	list->ReportCmd(CString(MAKEINTRESOURCE(IDS_PROG_CLONE)));

	if (m_url.IsEmpty() || m_targetPathList.IsEmpty())
		return false;

	git_checkout_options checkout_opts = GIT_CHECKOUT_OPTIONS_INIT_V;
	checkout_opts.checkout_strategy = m_bNoCheckout ? git_checkout_strategy_t::GIT_CHECKOUT_NONE : git_checkout_strategy_t::GIT_CHECKOUT_SAFE;
	checkout_opts.progress_cb = CheckoutCallback;
	checkout_opts.progress_payload = list;

	git_clone_options cloneOpts = GIT_CLONE_OPTIONS_INIT_V;
	git_remote_callbacks& callbacks = cloneOpts.fetch_opts.callbacks;
	callbacks.reserved_update_tips = RemoteUpdatetipsCallback;
	callbacks.sideband_progress = RemoteProgressCallback;
	callbacks.completion = RemoteCompletionCallback;
	callbacks.transfer_progress = FetchCallback;
	callbacks.credentials = TortoiseProc::Git2GetUserPassword;
	callbacks.certificate_check = TortoiseProc::Git2CertificateCheck;
	CGitProgressList::Payload cbpayload = { list };
	callbacks.payload = &cbpayload;

	CSmartAnimation animate(list->m_pAnimate);
	cloneOpts.bare = m_bBare;
	CStringA envTemplateDir = CUnicodeUtils::GetUTF8<CStringA>(Environment::g_Environment.GetEnv(L"GIT_TEMPLATE_DIR"));
	if (!envTemplateDir.IsEmpty())
		cloneOpts.repository_cb_payload = const_cast<char*>(static_cast<LPCSTR>(envTemplateDir));
	cloneOpts.repository_cb = [](git_repository** out, const char* path, int bare, void* payload) -> int
	{
		git_repository_init_options init_options = GIT_REPOSITORY_INIT_OPTIONS_INIT_V;
		init_options.flags = git_repository_init_flag_t::GIT_REPOSITORY_INIT_MKPATH | git_repository_init_flag_t::GIT_REPOSITORY_INIT_EXTERNAL_TEMPLATE;
		init_options.flags |= bare ? git_repository_init_flag_t::GIT_REPOSITORY_INIT_BARE : 0;
		init_options.template_path = static_cast<const char*>(payload);

		return git_repository_init_ext(out, path, &init_options);
	};

	struct remote_cb_payload
	{
		const char* remoteName;
	};

	cloneOpts.remote_cb = [](git_remote** out, git_repository* repo, const char* /*name*/, const char* url, void* payload) -> int
	{
		auto data = static_cast<remote_cb_payload*>(payload);

		wil::unique_git_remote origin;
		if (auto error = git_remote_create(origin.put(), repo, data->remoteName, url); error < 0)
			return error;

		*out = origin.release();
		return 0;
	};
	remote_cb_payload remote_cb_payloadData;
	remote_cb_payloadData.remoteName = m_remote.IsEmpty() ? CStringA("origin") : CUnicodeUtils::GetUTF8<CStringA>(m_remote);
	cloneOpts.remote_cb_payload = &remote_cb_payloadData;

	CStringA checkout_branch = CUnicodeUtils::GetUTF8<CStringA>(m_RefSpec);
	if (!checkout_branch.IsEmpty())
		cloneOpts.checkout_branch = checkout_branch;
	cloneOpts.checkout_opts = checkout_opts;

	CBlockCacheForPath block(m_targetPathList[0].GetWinPathString().c_str());
	wil::unique_git_repository cloned_repo;
	if (git_clone(cloned_repo.put(), CUnicodeUtils::GetUTF8<CStringA>(m_url.GetGitPathString()), CUnicodeUtils::GetUTF8<CStringA>(m_targetPathList[0].GetWinPathString()), &cloneOpts) < 0)
	{
		list->ReportGitError();
		return false;
	}

	// Not setting m_PostCmdCallback here, as clone is only called from CloneCommand.cpp

	return true;
}
