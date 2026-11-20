module;
#include "stdafx.h"

// No dialogs here: cherry-pick, rebase-onto, combine-commits and show-branches are handed
// up through ILogListActions (LogListActions::Default). RebaseDlg.h used to be included here,
// while RebaseDlg contains a CGitLogList - a cycle this module could never compile.
// ContextMenuAction, which runs the AppUtils.Workflow commands, is defined in this module's
// implementation unit GitLogListAction.cpp: Workflow sits above this interface.


export module GitLogList;
import tgit;
import GitLogListBase;
import LogDataVector;
export import GitRevLoglist;	// GitRevLoglist: part of ILogListActions
import SysProgressDlg;
import TGitMessageBox;

/**
 * What the log list asks its owner for when a context-menu command opens a dialog
 * above the controls: the rebase dialog (cherry-pick, rebase onto a commit), the
 * commit dialog (combine commits) and the which-refs-contain-this-commit dialog. The
 * list keeps the menu, the selection, the git work around the dialogs and the
 * async-diff thread; it hands up only the call that opens the window - so this module
 * includes no dialog. That also removed a cycle: RebaseDlg contains a CGitLogList,
 * and this module's GMF included RebaseDlg.h.
 *
 * An owner passes one with CGitLogList::SetActions(); LogListActions::Default (module
 * LogListActions, above the dialogs) is the stock implementation. Without one these
 * items are not offered (CGitLogList::OffersCommand).
 */
export class ILogListActions {
public:
	virtual ~ILogListActions() = default;

	/// Cherry-picks revs onto upstream, in the rebase dialog. \return whether it completed (IDOK).
	virtual bool CherryPick(const CString& upstream, std::span<const GitRevLoglist> revs) = 0;
	/// Rebases the current branch onto upstream, in the rebase dialog. \return whether it completed (IDOK).
	virtual bool RebaseOnto(const CString& upstream) = 0;
	/// Shows the refs that contain rev, in a modeless dialog owned by parent.
	virtual void ShowRefsContaining(CWnd* parent, const CString& rev) = 0;
	/// The commit dialog for combine-commits: an amend of the whole project with message
	/// prefilled and the author time set, no post actions. \return whether committed (IDOK).
	virtual bool CommitCombined(const CString& message, const CTime& time, bool amendDiffToLastCommit) = 0;
};


export class CGitLogList : public CGitLogListBase {
	DECLARE_DYNAMIC(CGitLogList)

public:
	void ShiftSelectedRebaseAction();
	void SetSelectedRebaseAction(int action);
	void SetUnselectedRebaseAction(int action);

	/// Appends revs as entries marked for cherry-pick, their data seeded into this list's
	/// cache: how ILogListActions::CherryPick fills the rebase dialog's list.
	void AppendCherryPicks(const std::span<const GitRevLoglist> revs) {
		for (const auto& rev : revs) {
			m_logEntries.push_back(rev.m_CommitHash);
			m_LogCache.m_HashMap[rev.m_CommitHash] = rev;
			m_logEntries.GetGitRevAt(m_logEntries.size() - 1).GetRebaseAction() |= LOGACTIONS_REBASE_PICK;
		}
	}

	/// The owner's handler for the commands that open a dialog (see ILogListActions).
	/// Not owned: it must outlive the control.
	void SetActions(ILogListActions* actions) { m_pActions = actions; }

protected:
	int CherryPickFrom(const CString& from, const CString& to);
	int RevertSelectedCommits(int parent);
	void ContextMenuAction(int cmd, int FirstSelect, int LastSelect, CMenu* menu, const MAP_HASH_NAME& hashMap) override;
	bool OffersCommand(int cmd) const override;

	ILogListActions* m_pActions = nullptr;
};


IMPLEMENT_DYNAMIC(CGitLogList, CHintCtrl<CListCtrl>)


/// The commands handed up through ILogListActions are offered only with one.
bool CGitLogList::OffersCommand(const int cmd) const {
	switch (cmd) {
	case ID_CHERRY_PICK:
	case ID_REBASE_TO_VERSION:
	case ID_COMBINE_COMMIT:
	case ID_SHOWBRANCHES:
		return m_pActions != nullptr;
	default:
		return true;
	}
}


int CGitLogList::RevertSelectedCommits(const int parent) {
	CSysProgressDlg progress;
	int ret = -1;

	if (CMessageBox::Show(GetParentHWND(), IDS_REVERTCOMMITS, IDS_APPNAME, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDNO)
		return -1;

#if 0
	if (!g_Git.CheckCleanWorkTree())
		CMessageBox::Show(nullptr, IDS_PROC_NOCLEAN, IDS_APPNAME, MB_OK);
#endif

	if (this->GetSelectedCount() > 1) {
		progress.SetTitle(CString(MAKEINTRESOURCE(IDS_PROGS_TITLE_REVERTCOMMIT)));
		progress.SetTime(true);
		std::ignore = progress.ShowModeless(this);
	}

	[[maybe_unused]] CBlockCacheForPath cacheBlock(GitCall::m_CurrentDirStorage.c_str());

	POSITION pos = GetFirstSelectedItemPosition();
	int i = 0;
	CString mergeMsg;
	CString dotGitPath;
	GitAdminDir::GetWorktreeAdminDirPath(CString(GitCall::m_CurrentDirStorage.c_str()), dotGitPath);
	while (pos) {
		const int index = GetNextSelectedItem(pos);
		const GitRev* r1 = m_arShownList.SafeGetAt(index);

		if (progress.IsVisible()) {
			progress.FormatNonPathLine(1, IDS_PROC_REVERTCOMMIT, (r1->m_CommitHash.ToString()).c_str());
			progress.FormatNonPathLine(2, L"%s", r1->GetSubject());
			progress.SetProgress(i, this->GetSelectedCount());
		}
		++i;

		if (r1->m_CommitHash.IsEmpty())
			continue;

		if (g_Git.GitRevert(parent, r1->m_CommitHash)) {
			CString str;
			str.LoadString(IDS_SVNACTION_FAILEDREVERT);
			str = g_Git.GetGitLastErr(str, TGitH::GIT_CMD_REVERT);
			if (GetSelectedCount() == 1)
				CMessageBox::Show(GetParentHWND(), str, L"TortoiseGit", MB_OK | MB_ICONERROR);
			else if (CMessageBox::Show(GetParentHWND(), str, IDS_APPNAME, 2, IDI_ERROR, IDS_SKIPBUTTON, IDS_ABORTBUTTON) == 2)
				return ret;
		} else {
			if (!mergeMsg.IsEmpty())
				mergeMsg += L"\r\n";
			tgit::wstr::LoadTextFile(dotGitPath + L"MERGE_MSG", mergeMsg);
			ret = 0;
		}

		if (progress.HasUserCancelled())
			break;
	}
	if (!mergeMsg.IsEmpty())
		til::WriteStringToTextFile(dotGitPath + L"MERGE_MSG", mergeMsg);
	return ret;
}


int CGitLogList::CherryPickFrom(const CString& from, const CString& to) {
	CLogDataVector logs(&m_LogCache);
	CString range;
	range.Format(L"%s..%s", from, to);
	if (logs.ParserFromLog(nullptr, 0, 0, &range))
		return -1;

	if (logs.empty())
		return 0;

	CSysProgressDlg progress;
	progress.SetTitle(CString(MAKEINTRESOURCE(IDS_PROGS_TITLE_CHERRYPICK)));
	progress.SetTime(true);
	std::ignore = progress.ShowModeless(this);

	[[maybe_unused]] CBlockCacheForPath cacheBlock(GitCall::m_CurrentDirStorage.c_str());

	for (int i = static_cast<int>(logs.size()) - 1; i >= 0; --i) {
		if (progress.IsVisible()) {
			progress.FormatNonPathLine(1, IDS_PROC_PICK, (logs.GetGitRevAt(i).m_CommitHash.ToString()).c_str());
			progress.FormatNonPathLine(2, L"%s", logs.GetGitRevAt(i).GetSubject());
			progress.SetProgress64(logs.size() - i, logs.size());
		}
		if (progress.HasUserCancelled())
			throw std::exception(CUnicodeUtils::GetUTF8<CStringA>(CString(MAKEINTRESOURCE(IDS_USERCANCELLED))));
		CString out;
		if (GitCall::Run({ L"git.exe", L"cherry-pick", std::wstring(logs.GetGitRevAt(i).m_CommitHash.ToString()) }, &out, CP_UTF8))
			// stderr merged into out, as upstream's Run(cmd, &out, code)
			throw std::exception(CUnicodeUtils::GetUTF8<CStringA>(CString(MAKEINTRESOURCE(IDS_PROC_CHERRYPICKFAILED)) + L":\r\n\r\n" + out));
	}

	return 0;
}


// CGitLogList::ContextMenuAction: GitLogListAction.cpp (implementation unit).


void CGitLogList::SetSelectedRebaseAction(const int action) {
	POSITION pos = GetFirstSelectedItemPosition();
	if (!pos)
		return;
	while (pos) {
		const auto index = GetNextSelectedItem(pos);
		if (m_arShownList.SafeGetAt(index)->GetRebaseAction() & (LOGACTIONS_REBASE_CURRENT | LOGACTIONS_REBASE_DONE) || (index == GetItemCount() - 1 && action
			== LOGACTIONS_REBASE_SQUASH))
			continue;
		if (!m_bIsCherryPick && m_arShownList.SafeGetAt(index)->ParentsCount() > 1 && action == LOGACTIONS_REBASE_SQUASH)
			continue;
		m_arShownList.SafeGetAt(index)->GetRebaseAction() = action;
		CRect rect;
		this->GetItemRect(index, &rect,LVIR_BOUNDS);
		this->InvalidateRect(rect);

	}
	GetParent()->PostMessage(CGitLogListBase::m_RebaseActionMessage);
}


void CGitLogList::SetUnselectedRebaseAction(const int action) {
	POSITION pos = GetFirstSelectedItemPosition();
	int index = pos ? GetNextSelectedItem(pos) : -1;
	for (int i = 0; i < GetItemCount(); i++) {
		if (i == index) {
			index = pos ? GetNextSelectedItem(pos) : -1;
			continue;
		}

		if (m_arShownList.SafeGetAt(i)->GetRebaseAction() & (LOGACTIONS_REBASE_CURRENT | LOGACTIONS_REBASE_DONE) || (i == GetItemCount() - 1 && action ==
			LOGACTIONS_REBASE_SQUASH) || (!m_bIsCherryPick && action == LOGACTIONS_REBASE_SQUASH && m_arShownList.SafeGetAt(i)->ParentsCount() != 1))
			continue;
		m_arShownList.SafeGetAt(i)->GetRebaseAction() = action;
		CRect rect;
		this->GetItemRect(i, &rect, LVIR_BOUNDS);
		this->InvalidateRect(rect);
	}

	GetParent()->PostMessage(CGitLogListBase::m_RebaseActionMessage);
}


void CGitLogList::ShiftSelectedRebaseAction() {
	POSITION pos = GetFirstSelectedItemPosition();
	while (pos) {
		const auto index = GetNextSelectedItem(pos);
		int* action = &(m_arShownList.SafeGetAt(index))->GetRebaseAction();
		switch (*action) {
		case LOGACTIONS_REBASE_PICK:
			*action = LOGACTIONS_REBASE_SKIP;
			break;
		case LOGACTIONS_REBASE_SKIP:
			*action = LOGACTIONS_REBASE_EDIT;
			break;
		case LOGACTIONS_REBASE_EDIT:
			*action = LOGACTIONS_REBASE_SQUASH;
			if (index == GetItemCount() - 1 && (m_bIsCherryPick || m_arShownList.SafeGetAt(index)->m_ParentHash.size() == 1))
				*action = LOGACTIONS_REBASE_PICK;
			break;
		case LOGACTIONS_REBASE_SQUASH:
			*action = LOGACTIONS_REBASE_PICK;
			break;
		}
		CRect rect;
		this->GetItemRect(index, &rect, LVIR_BOUNDS);
		this->InvalidateRect(rect);
	}
}

