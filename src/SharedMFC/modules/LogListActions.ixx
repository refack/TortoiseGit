module;
#include "stdafx.h"

#include "ProtoModules/RebaseDlg.h"


/// The stock ILogListActions: what GitLogList hands up to its owner, done the way the
/// list used to do it itself - the rebase dialog for cherry-pick and rebase-onto, the
/// commit dialog for combine-commits, and the modeless which-refs-contain-this dialog.
/// It sits above the dialogs it opens; the owners of a log list pass it in with
/// SetActions(&LogListActions::Default).
export module LogListActions;
import tgit;
import GitLogList;					// ILogListActions, CGitLogList (its rebase flags), GitRevLoglist
import CommitDlg;					// combine-commits
import Dialogs.CommitIsOnRefsDlg;	// show branches


export class CDefaultLogListActions final : public ILogListActions {
public:
	bool CherryPick(const CString& upstream, const std::span<const GitRevLoglist> revs) override {
		CRebaseDlg dlg;
		dlg.m_IsCherryPick = TRUE;
		dlg.m_Upstream = upstream;
		for (const auto& rev : revs) {
			dlg.m_CommitList.m_logEntries.push_back(rev.m_CommitHash);
			dlg.m_CommitList.m_LogCache.m_HashMap[rev.m_CommitHash] = rev;
			dlg.m_CommitList.m_logEntries.GetGitRevAt(dlg.m_CommitList.m_logEntries.size() - 1).GetRebaseAction() |= CGitLogList::LOGACTIONS_REBASE_PICK;
		}
		return dlg.DoModal() == IDOK;
	}

	bool RebaseOnto(const CString& upstream) override {
		CRebaseDlg dlg;
		dlg.m_Upstream = upstream;
		return dlg.DoModal() == IDOK;
	}

	void ShowRefsContaining(CWnd* parent, const CString& rev) override {
		auto dlg = new CCommitIsOnRefsDlg(parent);
		dlg->m_Rev = rev;
		dlg->Create(parent);
		// pointer won't leak as it is destroyed within PostNcDestroy()
	}

	bool CommitCombined(const CString& message, const CTime& time, const bool amendDiffToLastCommit) override {
		CCommitDlg dlg;
		dlg.m_sLogMessage = message;
		dlg.m_bWholeProject = true;
		dlg.m_bSelectFilesForCommit = true;
		dlg.m_bForceCommitAmend = true;
		dlg.m_bCommitAmend = TRUE;
		dlg.SetTime(time);
		CTGitPathList gpl;
		gpl.AddPath(CTGitPath(GitCall::m_CurrentDirStorage.native()));
		dlg.m_pathList = gpl;
		dlg.m_bAmendDiffToLastCommit = amendDiffToLastCommit ? TRUE : FALSE;
		dlg.m_bNoPostActions = true;
		dlg.m_AmendStr = dlg.m_sLogMessage;
		return dlg.DoModal() == IDOK;
	}
};


export namespace LogListActions {
/// Stateless, so one instance serves every log list in the process.
CDefaultLogListActions Default;
}
