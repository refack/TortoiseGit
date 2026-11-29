// AppUtils.Workflow's commit workflow: an implementation unit of module AppUtils.Workflow.
//
// CAppUtils::Commit opens the commit dialog, and CommitDlg imports AppUtils.Workflow (its
// post-commit buttons push, create tags, ...). The interface cannot import CommitDlg
// without a cycle; an implementation unit can, because nothing imports it. Commit stays
// declared (exported) in the interface, so every caller is unchanged.
module AppUtils.Workflow;
import CommitDlg;	// CCommitDlg, Git_PostCommit_Cmd

namespace CAppUtils {

BOOL Commit(
	HWND hWnd,
	const CString& bugid,
	const BOOL bWholeProject,
	CString& sLogMsg,
	const CTGitPathList& pathList,
	bool bSelectFilesForCommit
) {
	bool bFailed = true;

	if (!CheckUserData(hWnd))
		return false;

	while (bFailed)
	{
		bFailed = false;
		CCommitDlg dlg(GetParentCWnd(hWnd));
		dlg.m_sBugID = bugid;

		dlg.m_bWholeProject = bWholeProject;

		dlg.m_sLogMessage = sLogMsg;
		dlg.m_pathList = pathList;
		dlg.m_bSelectFilesForCommit = bSelectFilesForCommit;
		if (dlg.DoModal() == IDOK)
		{
			if (dlg.m_pathList.IsEmpty())
				return false;
			// if the user hasn't changed the list of selected items
			// we don't use that list. Because if we would use the list
			// of pre-checked items, the dialog would show different
			// checked items on the next startup: it would only try
			// to check the parent folder (which might not even show)
			// instead, we simply use an empty list and let the
			// default checking do its job.
			sLogMsg = dlg.m_sLogMessage;
			bSelectFilesForCommit = true;

			// explorer might have been closed
			if (!::IsWindow(hWnd))
				hWnd = nullptr;

			switch (dlg.m_PostCmd)
			{
			case Git_PostCommit_Cmd::Push:
				Push(hWnd);
				break;
			case Git_PostCommit_Cmd::CreateTag:
				CreateBranchTag(hWnd, TRUE);
				break;
			case Git_PostCommit_Cmd::Pull:
				Pull(hWnd, true);
				break;
			default:
				break;
			}

			//			CGitProgressDlg progDlg;
			//			progDlg.SetChangeList(dlg.m_sChangeList, !!dlg.m_bKeepChangeList);
			//			if (parser.HasVal(L"closeonend"))
			//				progDlg.SetAutoClose(parser.GetLongVal(L"closeonend"));
			//			progDlg.SetCommand(CGitProgressDlg::GitProgress_Commit);
			//			progDlg.SetPathList(dlg.m_pathList);
			//			progDlg.SetCommitMessage(dlg.m_sLogMessage);
			//			progDlg.SetDepth(dlg.m_bRecursive ? Git_depth_infinity : svn_depth_empty);
			//			progDlg.SetSelectedList(dlg.m_selectedPathList);
			//			progDlg.SetItemCount(dlg.m_itemsCount);
			//			progDlg.SetBugTraqProvider(dlg.m_BugTraqProvider);
			//			progDlg.DoModal();
			//			CRegDWORD err = CRegDWORD(L"Software\\TortoiseGit\\ErrorOccurred", FALSE);
			//			err = static_cast<DWORD>(progDlg.DidErrorsOccur());
			//			bFailed = progDlg.DidErrorsOccur();
			//			bRet = progDlg.DidErrorsOccur();
			//			CRegDWORD bFailRepeat = CRegDWORD(L"Software\\TortoiseGit\\CommitReopen", FALSE);
			//			if (DWORD(bFailRepeat)==0)
			//				bFailed = false;		// do not repeat if the user chose not to in the settings.
		}
	}
	return true;
}

} // namespace CAppUtils
