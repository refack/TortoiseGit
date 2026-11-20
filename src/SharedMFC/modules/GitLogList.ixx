module;
#include "stdafx.h"

// No dialogs here: cherry-pick, rebase-onto, combine-commits and show-branches are handed
// up through ILogListActions (LogListActions::Default). RebaseDlg.h used to be included here,
// while RebaseDlg contains a CGitLogList - a cycle this module could never compile.
#include "ProtoModules/GitDiff.h"


export module GitLogList;
import tgit;
import GitLogListBase;
import LogDataVector;
export import GitRevLoglist;	// GitRevLoglist: part of ILogListActions
import SysProgressDlg;
import TGitMessageBox;
import TortoiseProc;		// RunTortoiseGitProc
import AppUtils.Launch;		// StartExtDiff, StartShowUnifiedDiff, StartUnifiedDiffViewer, DiffFlags
import IconMenu;			// CIconMenu: the branch/tag submenu items carry their ref name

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


static bool GetFirstEntryStartingWith(const std::vector<std::wstring>& heystack, const CString& needle, CString& result) {
	const auto needle_sv = str::as_view(needle);
	const auto it = std::ranges::find_if(
		heystack,
        [needle_sv](const std::wstring& entry) { return entry.starts_with(needle_sv); }
    );
	if (it == heystack.cend())
		return false;
	result = it->c_str();
	return true;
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


void CGitLogList::ContextMenuAction(int cmd, int FirstSelect, int LastSelect, CMenu* popmenu, const MAP_HASH_NAME& hashMap) {
	POSITION pos = GetFirstSelectedItemPosition();
	const int indexNext = GetNextSelectedItem(pos);
	if (indexNext < 0)
		return;

	GitRevLoglist* pSelLogEntry = m_arShownList.SafeGetAt(indexNext);

	bool bShiftPressed = !!(GetAsyncKeyState(VK_SHIFT) & 0x8000);

	AfxGetApp()->DoWaitCursor(1);
	switch (cmd & 0xFFFF) {
	case ID_COMMIT: {
		CTGitPathList pathlist;
		pathlist.AddPath(this->m_Path);
		bool bSelectFilesForCommit = wil::reg::try_get_tgit_bool(L"SelectFilesForCommit").value_or(true);
		CString str;
		CAppUtils::Commit(GetParentHWND(),
		                  CString(),
		                  false,
		                  str,
		                  pathlist,
		                  bSelectFilesForCommit);
		//this->Refresh();
		this->GetParent()->PostMessage(WM_COMMAND,ID_LOGDLG_REFRESH, 0);
	}
	break;
	case ID_MERGE_ABORT: {
		if (CAppUtils::MergeAbort(GetParentHWND()))
			this->GetParent()->PostMessage(WM_COMMAND,ID_LOGDLG_REFRESH, 0);
	}
	break;
	case ID_GNUDIFF1: // compare with WC, unified
	{
		GitRev* r1 = m_arShownList.SafeGetAt(FirstSelect);
		if (!r1->m_CommitHash.IsEmpty()) {
			CString hash2;
			bool bMerge = false;
			bool bCombine = false;
			cmd >>= 16;
			if ((cmd & 0xFFFF) == 0xFFFF)
				bMerge = true;
			else if ((cmd & 0xFFFF) == 0xFFFE)
				bCombine = true;
			else if ((cmd & 0xFFFF) == 0xFFFD) {
				CString tempfile = GitCall::GetTempFile();
				if (tempfile.IsEmpty()) {
					MessageBox(L"Could not create temp file.", L"TortoiseGit", MB_OK | MB_ICONERROR);
					break;
				}
				CString gitcmd = (L"git.exe diff-tree --cc " + r1->m_CommitHash.ToString()).c_str();
				CString lastErr;
				if (GitCall::RunLogFile(gitcmd, tempfile, &lastErr)) {
					MessageBox(lastErr, L"TortoiseGit", MB_ICONERROR);
					break;
				}

				try {
					CStdioFile file(tempfile, CFile::typeText | CFile::modeRead | CFile::shareDenyWrite);
					CString strLine;
					bool isHash = file.ReadString(strLine) && tgit::str::StringView(strLine) == r1->m_CommitHash.ToString();
					bool more = isHash && file.ReadString(strLine) && !strLine.IsEmpty();
					if (!more) {
						CMessageBox::Show(GetParentHWND(), IDS_NOCHANGEAFTERMERGE, IDS_APPNAME, MB_OK);
						break;
					}
				} catch (CFileException* e) {
					e->Delete();
				}

				CAppUtils::StartUnifiedDiffViewer(tempfile, CString((r1->m_CommitHash.ToString()).c_str()));
				break;
			} else {
				if (cmd == 0)
					cmd = 1;
				if (static_cast<size_t>(cmd) > r1->m_ParentHash.size()) {
					CString str;
					str.Format(IDS_PROC_NOPARENT, cmd);
					MessageBox(str, L"TortoiseGit", MB_OK | MB_ICONERROR);
					return;
				} else {
					if (cmd > 0)
						hash2 = (r1->m_ParentHash[cmd - 1].ToString()).c_str();
				}
			}
			if (m_Path.IsDirectory() || !(m_ShowMask & TGitH::LOG_INFO_FOLLOW))
				CAppUtils::StartShowUnifiedDiff(nullptr,
				                                m_Path,
				                                hash2,
				                                m_Path,
				                                CString((r1->m_CommitHash.ToString()).c_str()),
				                                bShiftPressed,
				                                false,
				                                false,
				                                bMerge,
				                                bCombine);
			else {
				CString path = m_Path.GetGitPathString().c_str();
				// start with 1 (0 = working copy changes)
				for (int i = m_bShowWC ? 1 : 0; i < FirstSelect; ++i) {
					GitRevLoglist* first = m_arShownList.SafeGetAt(i);
					auto filesWrapper = first->GetFiles(nullptr);
					auto& list = filesWrapper.m_files;
					const CTGitPath* file = list.LookForGitPath(path.GetString());
					if (file && !file->GetGitOldPathString().empty())
						path = file->GetGitOldPathString().c_str();
				}
				CAppUtils::StartShowUnifiedDiff(nullptr,
				                                CTGitPath(path.GetString()),
				                                hash2,
				                                CTGitPath(path.GetString()),
				                                CString((r1->m_CommitHash.ToString()).c_str()),
				                                bShiftPressed,
				                                false,
				                                false,
				                                bMerge,
				                                bCombine);
			}
		} else
			CAppUtils::StartShowUnifiedDiff(nullptr, m_Path, L"HEAD", m_Path, GitRev::GetWorkingCopyRef(), bShiftPressed);
	}
	break;

	case ID_GNUDIFF2: // compare two revisions, unified
	{
		GitRev* r1 = m_arShownList.SafeGetAt(FirstSelect);
		GitRev* r2 = m_arShownList.SafeGetAt(LastSelect);
		if (m_Path.IsDirectory() || !(m_ShowMask & TGitH::LOG_INFO_FOLLOW))
			CAppUtils::StartShowUnifiedDiff(nullptr,
			                                m_Path,
			                                CString((r2->m_CommitHash.ToString()).c_str()),
			                                m_Path,
			                                CString((r1->m_CommitHash.ToString()).c_str()),
			                                bShiftPressed);
		else {
			CString path = m_Path.GetGitPathString().c_str();
			// start with 1 (0 = working copy changes)
			for (int i = m_bShowWC ? 1 : 0; i < FirstSelect; ++i) {
				GitRevLoglist* first = m_arShownList.SafeGetAt(i);
				auto filesWrapper = first->GetFiles(nullptr);
				auto& list = filesWrapper.m_files;
				const CTGitPath* file = list.LookForGitPath(path.GetString());
				if (file && !file->GetGitOldPathString().empty())
					path = file->GetGitOldPathString().c_str();
			}
			CAppUtils::StartShowUnifiedDiff(nullptr,
			                                CTGitPath(path.GetString()),
			                                CString((r2->m_CommitHash.ToString()).c_str()),
			                                CTGitPath(path.GetString()),
			                                CString((r1->m_CommitHash.ToString()).c_str()),
			                                bShiftPressed);
		}
	}
	break;

	case ID_COMPARETWO: // compare two revisions
	{
		GitRev* r1 = m_arShownList.SafeGetAt(FirstSelect);
		GitRev* r2 = m_arShownList.SafeGetAt(LastSelect);
		if (m_Path.IsDirectory() || !(m_ShowMask & TGitH::LOG_INFO_FOLLOW))
			CGitDiff::DiffCommit(GetParentHWND(), m_Path, r1, r2, bShiftPressed);
		else {
			CString path1 = m_Path.GetGitPathString().c_str();
			// start with 1 (0 = working copy changes)
			for (int i = m_bShowWC ? 1 : 0; i < FirstSelect; ++i) {
				GitRevLoglist* first = m_arShownList.SafeGetAt(i);
				auto filesWrapper = first->GetFiles(nullptr);
				auto& list = filesWrapper.m_files;
				const CTGitPath* file = list.LookForGitPath(path1.GetString());
				if (file && !file->GetGitOldPathString().empty())
					path1 = file->GetGitOldPathString().c_str();
			}
			CString path2 = path1;
			for (int i = FirstSelect; i < LastSelect; ++i) {
				GitRevLoglist* first = m_arShownList.SafeGetAt(i);
				auto filesWrapper = first->GetFiles(nullptr);
				auto& list = filesWrapper.m_files;
				const CTGitPath* file = list.LookForGitPath(path2.GetString());
				if (file && !file->GetGitOldPathString().empty())
					path2 = file->GetGitOldPathString().c_str();
			}
			CGitDiff::DiffCommit(GetParentHWND(), CTGitPath(path1.GetString()), CTGitPath(path2.GetString()), r1, r2, bShiftPressed);
		}

	}
	break;

	case ID_COMPARE: // compare revision with WC
	{
		GitRevLoglist* r1 = &m_wcRev;
		GitRevLoglist* r2 = pSelLogEntry;

		if (m_Path.IsDirectory() || !(m_ShowMask & TGitH::LOG_INFO_FOLLOW))
			CGitDiff::DiffCommit(GetParentHWND(), m_Path, r1, r2, bShiftPressed);
		else {
			CString path1 = m_Path.GetGitPathString().c_str();
			// start with 1 (0 = working copy changes)
			for (int i = m_bShowWC ? 1 : 0; i < FirstSelect; ++i) {
				GitRevLoglist* first = m_arShownList.SafeGetAt(i);
				auto filesWrapper = first->GetFiles(nullptr);
				auto& list = filesWrapper.m_files;
				const CTGitPath* file = list.LookForGitPath(path1.GetString());
				if (file && !file->GetGitOldPathString().empty())
					path1 = file->GetGitOldPathString().c_str();
			}
			CGitDiff::DiffCommit(GetParentHWND(), m_Path, CTGitPath(path1.GetString()), r1, r2, bShiftPressed);
		}

		//user clicked on the menu item "compare with working copy"
		//if (PromptShown())
		//{
		//	GitDiff diff(this, m_hWnd, true);
		//	diff.SetAlternativeTool(!!(GetAsyncKeyState(VK_SHIFT) & 0x8000));
		//	diff.SetHEADPeg(m_LogRevision);
		//	diff.ShowCompare(m_path, GitRev::REV_WC, m_path, revSelected);
		//}
		//else
		//	CAppUtils::StartShowCompare(m_hWnd, m_path, GitRev::REV_WC, m_path, revSelected, GitRev(), m_LogRevision, !!(GetAsyncKeyState(VK_SHIFT) & 0x8000));
	}
	break;

	case ID_COMPAREWITHPREVIOUS: {
		if (pSelLogEntry->m_ParentHash.empty()) {
			if (pSelLogEntry->GetParentFromHash(pSelLogEntry->m_CommitHash))
				MessageBox(pSelLogEntry->GetLastErr(), L"TortoiseGit", MB_ICONERROR);
		}

		if (!pSelLogEntry->m_ParentHash.empty())
		//if(m_logEntries.m_HashMap[pSelLogEntry->m_ParentHash[0]]>=0)
		{
			cmd >>= 16;
			cmd &= 0xFFFF;

			if (cmd == 0)
				cmd = 1;

			if (m_Path.IsDirectory() || !(m_ShowMask & TGitH::LOG_INFO_FOLLOW))
				CGitDiff::DiffCommit(GetParentHWND(),
				                     m_Path,
				                     CString(pSelLogEntry->m_CommitHash.ToString().c_str()),
				                     CString(pSelLogEntry->m_ParentHash[cmd - 1].ToString().c_str()),
				                     bShiftPressed);
			else {
				CString path1 = m_Path.GetGitPathString().c_str();
				// start with 1 (0 = working copy changes)
				for (int i = m_bShowWC ? 1 : 0; i < indexNext; ++i) {
					GitRevLoglist* first = m_arShownList.SafeGetAt(i);
					auto filesWrapper = first->GetFiles(nullptr);
					auto& list = filesWrapper.m_files;
					const CTGitPath* file = list.LookForGitPath(path1.GetString());
					if (file && !file->GetGitOldPathString().empty())
						path1 = file->GetGitOldPathString().c_str();
				}
				CString path2 = path1;
				GitRevLoglist* first = m_arShownList.SafeGetAt(indexNext);
				auto filesWrapper = first->GetFiles(nullptr);
				auto& list = filesWrapper.m_files;
				const CTGitPath* file = list.LookForGitPath(path2.GetString());
				if (file && !file->GetGitOldPathString().empty())
					path2 = file->GetGitOldPathString().c_str();

				CGitDiff::DiffCommit(GetParentHWND(),
				                     CTGitPath(path1.GetString()),
				                     CTGitPath(path2.GetString()),
				                     CString(pSelLogEntry->m_CommitHash.ToString().c_str()),
				                     CString(pSelLogEntry->m_ParentHash[cmd - 1].ToString().c_str()),
				                     bShiftPressed);
			}
		} else {
			CMessageBox::Show(GetParentHWND(), IDS_PROC_NOPREVIOUSVERSION, IDS_APPNAME, MB_OK);
		}
		//if (PromptShown())
		//{
		//	GitDiff diff(this, m_hWnd, true);
		//	diff.SetAlternativeTool(!!(GetAsyncKeyState(VK_SHIFT) & 0x8000));
		//	diff.SetHEADPeg(m_LogRevision);
		//	diff.ShowCompare(CTGitPath(pathURL), revPrevious, CTGitPath(pathURL), revSelected);
		//}
		//else
		//	CAppUtils::StartShowCompare(m_hWnd, CTGitPath(pathURL), revPrevious, CTGitPath(pathURL), revSelected, GitRev(), m_LogRevision, !!(GetAsyncKeyState(VK_SHIFT) & 0x8000));
	}
	break;
	case ID_COMPARETWOCOMMITCHANGES: {
		auto pFirstEntry = m_arShownList.SafeGetAt(FirstSelect);
		auto pLastEntry = m_arShownList.SafeGetAt(LastSelect);
		CString patch1 = GitCall::GetTempFile();
		CString patch2 = GitCall::GetTempFile();
		if (patch1.IsEmpty() || patch2.IsEmpty()) {
			MessageBox(L"Could not create temp file.", L"TortoiseGit", MB_OK | MB_ICONERROR);
			break;
		}
		if (CString err; GitCall::RunLogFile({ L"git.exe", L"format-patch", L"--stdout", std::format(L"{0}~1..{0}", pFirstEntry->m_CommitHash.ToString()) },
		                                     patch1,
		                                     &err)) {
			MessageBox(std::format(L"Could not generate patch for commit {}.\n{}", pFirstEntry->m_CommitHash.ToString(), err).c_str(),
			           L"TortoiseGit",
			           MB_ICONERROR);
			break;
		}
		if (CString err; GitCall::RunLogFile({ L"git.exe", L"format-patch", L"--stdout", std::format(L"{0}~1..{0}", pLastEntry->m_CommitHash.ToString()) },
		                                     patch2,
		                                     &err)) {
			MessageBox(std::format(L"Could not generate patch for commit {}.\n{}", pLastEntry->m_CommitHash.ToString(), err).c_str(),
			           L"TortoiseGit",
			           MB_ICONERROR);
			break;
		}
		CAppUtils::StartExtDiff(patch1,
		                        patch2,
		                        CString((pFirstEntry->m_CommitHash.ToString()).c_str()),
		                        CString((pLastEntry->m_CommitHash.ToString()).c_str()),
		                        CString((pFirstEntry->m_CommitHash.ToString() + L".patch").c_str()),
		                        CString((pLastEntry->m_CommitHash.ToString() + L".patch").c_str()),
		                        pFirstEntry->m_CommitHash,
		                        pLastEntry->m_CommitHash,
		                        CAppUtils::DiffFlags());
	}
	break;
	case ID_LOG_VIEWRANGE:
	case ID_LOG_VIEWRANGE_REVERSE:
	case ID_LOG_VIEWRANGE_REACHABLEFROMONLYONE: {
		GitRev* pLastEntry = m_arShownList.SafeGetAt(LastSelect);

		std::wstring_view sep = L"..";
		if ((cmd & 0xFFFF) == ID_LOG_VIEWRANGE_REACHABLEFROMONLYONE)
			sep = L"...";

		const auto escapedPath = str::EscapeCmdValue(g_Git.CombinePath(m_Path.GetWinPathString()).native());
		CString cmdline;
		if ((cmd & 0xFFFF) == ID_LOG_VIEWRANGE_REVERSE)
			cmdline = std::format(L"/command:log /path:{} /range:{}{}{}",
			                      escapedPath,
			                      pSelLogEntry->m_CommitHash.ToString(),
			                      sep,
			                      pLastEntry->m_CommitHash.ToString()).c_str();
		else
			cmdline = std::format(L"/command:log /path:{} /range:{}{}{}",
			                      escapedPath,
			                      pLastEntry->m_CommitHash.ToString(),
			                      sep,
			                      pSelLogEntry->m_CommitHash.ToString()).c_str();
		TortoiseProc::RunTortoiseGitProc(cmdline);
	}
	break;
	case ID_COPYCLIPBOARDFULL:
	case ID_COPYCLIPBOARDFULLNOPATHS:
	case ID_COPYCLIPBOARDHASH:
	case ID_COPYCLIPBOARDAUTHORSFULL:
	case ID_COPYCLIPBOARDAUTHORSNAME:
	case ID_COPYCLIPBOARDAUTHORSEMAIL:
	case ID_COPYCLIPBOARDSUBJECTS:
	case ID_COPYCLIPBOARDMESSAGES: {
		CopySelectionToClipBoard(cmd & 0xFFFF);
	}
	break;
	case ID_COPYCLIPBOARDBRANCHTAG: {
		if (!popmenu)
			break;
		auto selectedBranch = reinterpret_cast<const std::wstring*>(reinterpret_cast<CIconMenu*>(popmenu)->GetMenuItemData(cmd));
		CString sClipboard;
		if (selectedBranch) {
			if (selectedBranch->starts_with(L"refs/tags/")) {
				if (selectedBranch->ends_with(L"^{}"))
					sClipboard = tgit::wstr::Mid(*selectedBranch,
					                             static_cast<int>(wcslen(L"refs/tags/")),
					                             win32_cast(selectedBranch->size()) - static_cast<int>(wcslen(L"refs/tags/")) - static_cast<int>(
						                             wcslen(L"^{}"))).c_str();
				else
					sClipboard = tgit::wstr::Mid(*selectedBranch, static_cast<int>(wcslen(L"refs/tags/"))).c_str();
			} else
				sClipboard = TGitH::StripRefName(selectedBranch->c_str());
		} else if (auto refList = hashMap.find(pSelLogEntry->m_CommitHash); refList != hashMap.cend()) {
			for (const auto& ref : refList->second) {
				if (ref.starts_with(L"refs/tags/") && ref.ends_with(L"^{}"))
					sClipboard += tgit::wstr::Left(ref, win32_cast(ref.size()) - static_cast<int>(wcslen(L"^{}"))).c_str();
				else
					sClipboard += ref.c_str();
				sClipboard += L"\r\n";
			}
		}
		wil::SetClipboardText(sClipboard, GetSafeHwnd());
	}
	break;
	case ID_EXPORT: {
		CString str = (pSelLogEntry->m_CommitHash.ToString()).c_str();
		// try to get the tag
		if (auto refList = hashMap.find(pSelLogEntry->m_CommitHash); refList != hashMap.cend())
			GetFirstEntryStartingWith(refList->second, L"refs/tags/", str);
		CAppUtils::Export(GetParentHWND(), std::wstring(str), &m_Path);
	}
	break;
	case ID_CREATE_BRANCH:
	case ID_CREATE_TAG: {
		auto branch = popmenu ? reinterpret_cast<const std::wstring*>(static_cast<CIconMenu*>(popmenu)->GetMenuItemData(cmd & 0xFFFF)) : nullptr;
		CString str = (pSelLogEntry->m_CommitHash.ToString()).c_str();
		if (branch)
			str = branch->c_str();
		else if (auto refList = hashMap.find(pSelLogEntry->m_CommitHash); refList != hashMap.cend()) // try to guess remote branch in order to enable tracking
			GetFirstEntryStartingWith(refList->second, L"refs/remotes/", str);

		CAppUtils::CreateBranchTag(GetParentHWND(), (cmd & 0xFFFF) == ID_CREATE_TAG, &str);
		ReloadHashMap();
		if (m_pFindDialog)
			m_pFindDialog->RefreshList();
		Invalidate();
		::PostMessage(this->GetParent()->m_hWnd, MSG_REFLOG_CHANGED, 0, 0);
	}
	break;
	case ID_SWITCHTOREV: {
		CString str = (pSelLogEntry->m_CommitHash.ToString()).c_str();
		auto branch = popmenu ? reinterpret_cast<const std::wstring*>(static_cast<CIconMenu*>(popmenu)->GetMenuItemData(cmd & 0xFFFF)) : nullptr;
		if (branch)
			str = branch->c_str();
		else if (auto refList = hashMap.find(pSelLogEntry->m_CommitHash); refList != hashMap.cend())
			// try to guess remote branch in order to recommend good branch name and tracking
			GetFirstEntryStartingWith(refList->second, L"refs/remotes/", str);

		CAppUtils::Switch(GetParentHWND(), str);
	}
		ReloadHashMap();
		Invalidate();
		::PostMessage(this->GetParent()->m_hWnd, MSG_REFLOG_CHANGED, 0, 0);
		break;
	case ID_SWITCHBRANCH:
		if (popmenu) {
			auto branch = popmenu ? reinterpret_cast<const std::wstring*>(static_cast<CIconMenu*>(popmenu)->GetMenuItemData(cmd)) : nullptr;
			if (branch) {
				CString name = branch->c_str();
				TGitH::GetShortName(branch->c_str(), name, L"refs/heads/");
				CAppUtils::PerformSwitch(GetParentHWND(), name);
			}
			ReloadHashMap();
			Invalidate();
			::PostMessage(this->GetParent()->m_hWnd, MSG_REFLOG_CHANGED, 0, 0);
		}
		break;
	case ID_RESET: {
		if (CAppUtils::GitReset(GetParentHWND(), CString((pSelLogEntry->m_CommitHash.ToString()).c_str()))) {
			ResetWcRev(true);
			ReloadHashMap();
			Invalidate();
		}
	}
	break;
	case ID_REBASE_PICK:
		SetSelectedRebaseAction(LOGACTIONS_REBASE_PICK);
		break;
	case ID_REBASE_EDIT:
		SetSelectedRebaseAction(LOGACTIONS_REBASE_EDIT);
		break;
	case ID_REBASE_SQUASH:
		SetSelectedRebaseAction(LOGACTIONS_REBASE_SQUASH);
		break;
	case ID_REBASE_SKIP:
		SetSelectedRebaseAction(LOGACTIONS_REBASE_SKIP);
		break;
	case ID_COMBINE_COMMIT: {
		CString head;
		CGitHash headhash;
		CGitHash hashFirst, hashLast;

		int headindex = GetHeadIndex();
		if (headindex >= 0) //incase show all branch, head is not the first commits.
		{
			head.Format(L"HEAD~%d", FirstSelect - headindex);
			if (g_Git.GetHash(hashFirst, head)) {
				MessageBox(g_Git.GetGitLastErr(L"Could not get hash of first selected revision."), L"TortoiseGit", MB_ICONERROR);
				break;
			}

			head.Format(L"HEAD~%d", LastSelect - headindex);
			if (g_Git.GetHash(hashLast, head)) {
				MessageBox(g_Git.GetGitLastErr(L"Could not get hash of last selected revision."), L"TortoiseGit", MB_ICONERROR);
				break;
			}
		}

		GitRev* pFirstEntry = m_arShownList.SafeGetAt(FirstSelect);
		GitRev* pLastEntry = m_arShownList.SafeGetAt(LastSelect);
		if (pFirstEntry->m_CommitHash != hashFirst || pLastEntry->m_CommitHash != hashLast) {
			CMessageBox::Show(GetParentHWND(), IDS_PROC_CANNOTCOMBINE, IDS_APPNAME, MB_OK | MB_ICONEXCLAMATION);
			break;
		}

		GitRev lastRevision;
		if (lastRevision.GetParentFromHash(hashLast)) {
			MessageBox(lastRevision.GetLastErr(), L"TortoiseGit", MB_ICONERROR);
			break;
		}

		if (g_Git.GetHash(headhash, L"HEAD")) {
			MessageBox(g_Git.GetGitLastErr(L"Could not get HEAD hash."), L"TortoiseGit", MB_ICONERROR);
			break;
		}

		if (!g_Git.CheckCleanWorkTree()) {
			CMessageBox::Show(GetParentHWND(), IDS_PROC_NOCLEAN, IDS_APPNAME, MB_OK | MB_ICONEXCLAMATION);
			break;
		}
		CString out;

		//Use throw to abort this process (reset back to original HEAD)
		try {
			if (GitCall::Run({ L"git.exe", L"reset", L"--hard", std::wstring(pFirstEntry->m_CommitHash.ToString()), L"--" }, &out, CP_UTF8))
			// stderr merged into out, as upstream's Run(cmd, &out, code)
			{
				MessageBox(out, L"TortoiseGit", MB_OK | MB_ICONERROR);
				throw std::exception(CUnicodeUtils::GetUTF8<CStringA>(CString(MAKEINTRESOURCE(IDS_PROC_COMBINE_ERRORSTEP1)) + L"\r\n\r\n" + out));
			}
			if (GitCall::Run({ L"git.exe", L"reset", L"--soft", std::wstring(hashLast.ToString()), L"--" }, &out, CP_UTF8))
			// stderr merged into out, as upstream's Run(cmd, &out, code)
			{
				MessageBox(out, L"TortoiseGit", MB_OK | MB_ICONERROR);
				throw std::exception(CUnicodeUtils::GetUTF8<CStringA>(CString(MAKEINTRESOURCE(IDS_PROC_COMBINE_ERRORSTEP2)) + L"\r\n\r\n" + out));
			}

			Expects(m_pActions);	// offered only with one (ILogListActions)
			CString message;
			for (int i = FirstSelect; i <= LastSelect; ++i) {
				GitRev* pRev = m_arShownList.SafeGetAt(i);
				message += pRev->GetSubject() + L'\n' + pRev->GetBody();
				message += L'\n';
			}
			CTime time;
			const int squashDate = CRegDWORD(L"Software\\TortoiseGit\\SquashDate", 0);
			if (squashDate == 1)
				time = m_arShownList.SafeGetAt(FirstSelect)->GetAuthorDate();
			else if (squashDate == 2)
				time = CTime::GetCurrentTime();
			else
				time = m_arShownList.SafeGetAt(LastSelect)->GetAuthorDate();
			bool amendDiffToLastCommit = false;
			if (lastRevision.ParentsCount() != 1) {
				MessageBox(L"The following commit dialog can only show changes of oldest commit if it has exactly one parent. This is not the case right now.",
				           L"TortoiseGit",
				           MB_OK | MB_ICONINFORMATION);
				amendDiffToLastCommit = true;
			}

			if (m_pActions->CommitCombined(message, time, amendDiffToLastCommit)) {
				if (pFirstEntry->m_CommitHash != headhash) {
					if (CherryPickFrom(CString((pFirstEntry->m_CommitHash.ToString()).c_str()), CString((headhash.ToString()).c_str()))) {
						CString msg;
						msg.Format(L"Error while cherry pick commits on top of combined commits. Aborting.\r\n\r\n");
						throw std::exception(CUnicodeUtils::GetUTF8<CStringA>(msg));
					}
				}
			} else
				throw std::exception(CUnicodeUtils::GetUTF8<CStringA>(CString(MAKEINTRESOURCE(IDS_USERCANCELLED))));
		} catch (std::exception& e) {
			CMessageBox::Show(GetParentHWND(), CUnicodeUtils::GetUnicode<CString>(e.what()), L"TortoiseGit", MB_OK | MB_ICONERROR);
			out.Empty();
			if (GitCall::Run({ L"git.exe", L"reset", L"--hard", std::wstring(headhash.ToString()), L"--" }, &out, CP_UTF8))
				// stderr merged into out, as upstream's Run(cmd, &out, code)
				MessageBox(CString(MAKEINTRESOURCE(IDS_PROC_COMBINE_ERRORRESETHEAD)) + L"\r\n\r\n" + out, L"TortoiseGit", MB_OK | MB_ICONERROR);
		}
		Refresh();
	}
	break;

	case ID_CHERRY_PICK: {
		if (s_bThreadRunning) {
			CMessageBox::Show(GetParentHWND(), IDS_PROC_LOG_ONLYONCE, IDS_APPNAME, MB_ICONEXCLAMATION);
			break;
		}
		Expects(m_pActions);	// offered only with one (ILogListActions)
		// copied before the async diff thread stops, as the rebase dialog's list used to be filled
		std::vector<GitRevLoglist> revs;
		POSITION pos2 = GetFirstSelectedItemPosition();
		while (pos2)
			revs.push_back(*m_arShownList.SafeGetAt(GetNextSelectedItem(pos2)));

		SafeTerminateAsyncDiffThread();
		if (m_pActions->CherryPick(this->m_CurrentBranch, revs)) {
			Refresh();
		} else
			StartAsyncDiffThread();
	}
	break;
	case ID_REBASE_TO_VERSION: {
		if (s_bThreadRunning) {
			CMessageBox::Show(GetParentHWND(), IDS_PROC_LOG_ONLYONCE, IDS_APPNAME, MB_ICONEXCLAMATION);
			break;
		}
		Expects(m_pActions);	// offered only with one (ILogListActions)
		CString upstream = (pSelLogEntry->m_CommitHash.ToString()).c_str();
		// try to guess a branch, optimally a local branch
		if (auto refList = hashMap.find(pSelLogEntry->m_CommitHash); refList != hashMap.cend()) {
			if (!refList->second.empty())
				upstream = refList->second.front().c_str();
			for (const auto& ref : refList->second) {
				if (TGitH::GetShortName(ref.c_str(), upstream, L"refs/heads/"))
					break;
			}
		}

		SafeTerminateAsyncDiffThread();
		if (m_pActions->RebaseOnto(upstream)) {
			Refresh();
		} else
			StartAsyncDiffThread();
	}

	break;

	case ID_STASH_SAVE:
		if (CAppUtils::StashSave(GetParentHWND()))
			Refresh();
		break;

	case ID_STASH_POP:
		if (CAppUtils::StashPop(GetParentHWND()))
			Refresh();
		break;

	case ID_STASH_LIST:
		TortoiseProc::RunTortoiseGitProc(L"/command:reflog /ref:refs/stash");
		break;

	case ID_REFLOG_STASH_APPLY:
		CAppUtils::StashApply(GetParentHWND(), pSelLogEntry->m_Ref);
		break;

	case ID_REFLOG_DEL: {
		// security measure, make sure the view is still up2date before deleting any refs, see issue #3782
		std::vector<GitRevLoglist> cache;
		if (CString err; GitRevLoglist::GetRefLog(m_CurrentBranch, cache, err)) {
			MessageBox(L"Error while loading reflog.\n" + err, L"TortoiseGit", MB_ICONERROR);
			break;
		}
		if (cache.size() != m_arShownList.size() || !cache.empty() && (cache.at(0).GetCommitterDate() != m_arShownList.SafeGetAt(0)->GetCommitterDate() || cache
			.at(0).m_CommitHash != m_arShownList.SafeGetAt(0)->m_CommitHash || cache.at(cache.size() - 1).m_CommitHash != m_arShownList.
			SafeGetAt(m_arShownList.size() - 1)->m_CommitHash)) {
			MessageBox(L"The current view seems to be out of date. Please refresh, e.g. by pressing F5 and recheck the selection.",
			           L"TortoiseGit",
			           MB_ICONERROR);
			break;
		}

		CString str;
		if (GetSelectedCount() > 1)
			str.Format(IDS_PROC_DELETENREFS, GetSelectedCount());
		else
			str.Format(IDS_PROC_DELETEREF, pSelLogEntry->m_Ref);

		if (CMessageBox::Show(GetParentHWND(), str, IDS_APPNAME, 1, IDI_QUESTION, IDS_DELETEBUTTON, IDS_ABORTBUTTON) == 2)
			return;

		std::vector<CString> refsToDelete;
		POSITION pos2 = GetFirstSelectedItemPosition();
		while (pos2) {
			CString ref = m_arShownList.SafeGetAt(GetNextSelectedItem(pos2))->m_Ref;
			if (StringUtils::StartsWith(ref, L"refs/"))
				ref = ref.Mid(static_cast<int>(wcslen(L"refs/")));
			const int refpos = ref.ReverseFind(L'{');
			if (refpos > 0 && ref.Mid(refpos - 1, 2) != L"@{")
				ref = ref.Left(refpos) + L'@' + ref.Mid(refpos);
			refsToDelete.push_back(ref);
		}

		for (auto revIt = refsToDelete.crbegin(); revIt != refsToDelete.crend(); ++revIt) {
			CString ref = *revIt;
			CString out;
			std::vector<std::wstring> argv{ L"git.exe" };
			if (StringUtils::StartsWith(ref, L"stash"))
				argv.insert(argv.cend(), { L"stash", L"drop" });
			else
				argv.insert(argv.cend(), { L"reflog", L"delete" });
			argv.insert(argv.cend(), { L"--", std::wstring(ref) });

			if (GitCall::Run(argv, &out, CP_UTF8)) // stderr merged into out, as upstream's Run(cmd, &out, code)
				MessageBox(out, L"TortoiseGit", MB_OK | MB_ICONERROR);

			::PostMessage(this->GetParent()->m_hWnd, MSG_REFLOG_CHANGED, 0, 0);
		}
	}
	break;
	case ID_LOG: {
		CString sCmd = L"/command:log";
		sCmd += std::format(L" /path:\"{}\" ", GitCall::m_CurrentDirStorage.native()).c_str();
		GitRev* r1 = m_arShownList.SafeGetAt(FirstSelect);
		sCmd += std::format(L" /endrev:{}", r1->m_CommitHash.ToString()).c_str();
		sCmd += std::format(L" /rev:{}", r1->m_CommitHash.ToString()).c_str();
		TortoiseProc::RunTortoiseGitProc(sCmd);
	}
	break;
	case ID_CREATE_PATCH: {
		const int select = this->GetSelectedCount();
		CString sCmd = L"/command:formatpatch";
		sCmd += std::format(L" /path:\"{}\" ", GitCall::m_CurrentDirStorage.native()).c_str();

		GitRev* r1 = m_arShownList.SafeGetAt(FirstSelect);
		GitRev* r2 = nullptr;
		if (select == 1) {
			sCmd += std::format(L" /startrev:{}", r1->m_CommitHash.ToString()).c_str();
		} else {
			r2 = m_arShownList.SafeGetAt(LastSelect);
			if (this->m_IsOldFirst) {
				sCmd += std::format(L" /startrev:{}~1", r1->m_CommitHash.ToString()).c_str();
				sCmd += std::format(L" /endrev:{}", r2->m_CommitHash.ToString()).c_str();

			} else {
				sCmd += std::format(L" /startrev:{}~1", r2->m_CommitHash.ToString()).c_str();
				sCmd += std::format(L" /endrev:{}", r1->m_CommitHash.ToString()).c_str();
			}

		}

		TortoiseProc::RunTortoiseGitProc(sCmd);
	}
	break;
	case ID_BISECTSTART: {
		GitRev* first = m_arShownList.SafeGetAt(FirstSelect);
		GitRev* last = m_arShownList.SafeGetAt(LastSelect);
		ASSERT(first && last);

		CString firstBad = (first->m_CommitHash.ToString()).c_str();
		if (auto refList = hashMap.find(first->m_CommitHash); refList != hashMap.cend() && !refList->second.empty())
			firstBad = refList->second.at(0).c_str();
		CString lastGood = (last->m_CommitHash.ToString()).c_str();
		if (auto refList = hashMap.find(last->m_CommitHash); refList != hashMap.cend() && !refList->second.empty())
			lastGood = refList->second.at(0).c_str();

		if (CAppUtils::BisectStart(GetParentHWND(), lastGood, firstBad))
			Refresh();
	}
	break;
	case ID_BISECTGOOD: {
		GitRev* first = m_arShownList.SafeGetAt(FirstSelect);
		if (CAppUtils::BisectOperation(GetParentHWND(), L"good", !first->m_CommitHash.IsEmpty() ? CString(first->m_CommitHash.ToString().c_str()) : CString()))
			Refresh();
	}
	break;
	case ID_BISECTBAD: {
		GitRev* first = m_arShownList.SafeGetAt(FirstSelect);
		if (CAppUtils::BisectOperation(GetParentHWND(), L"bad", !first->m_CommitHash.IsEmpty() ? CString(first->m_CommitHash.ToString().c_str()) : CString()))
			Refresh();
	}
	break;
	case ID_BISECTSKIP: {
		CString refs;
		POSITION pos2 = GetFirstSelectedItemPosition();
		while (pos2) {
			const int indexNext2 = GetNextSelectedItem(pos2);
			auto rev = m_arShownList.SafeGetAt(indexNext2);
			if (!rev->m_CommitHash.IsEmpty())
				refs.AppendFormat(L" %s", (rev->m_CommitHash.ToString()).c_str());
		}
		if (CAppUtils::BisectOperation(GetParentHWND(), L"skip", refs))
			Refresh();
	}
	break;
	case ID_BISECTRESET: {
		if (CAppUtils::BisectOperation(GetParentHWND(), L"reset"))
			Refresh();
	}
	break;
	case ID_REPOBROWSE: {
		CString sCmd;
		sCmd.Format(L"/command:repobrowser /path:\"%s\" /rev:%s", GitCall::m_CurrentDirStorage.c_str(), (pSelLogEntry->m_CommitHash.ToString()).c_str());
		TortoiseProc::RunTortoiseGitProc(sCmd);
	}
	break;
	case ID_PUSH: {
		CString workingDir = GitCall::m_CurrentDirStorage.c_str();
		workingDir.Replace(L':', L'_');
		bool pushAllBranches = CRegDWORD(L"Software\\TortoiseGit\\TortoiseProc\\Push\\" + workingDir + L"\\AllBranches", FALSE) == TRUE;

		CString guessAssociatedBranch = (pSelLogEntry->m_CommitHash.ToString()).c_str();
		auto branch = popmenu ? reinterpret_cast<const std::wstring*>(static_cast<CIconMenu*>(popmenu)->GetMenuItemData(cmd)) : nullptr;
		if (branch && !branch->starts_with(L"refs/remotes/")) {
			guessAssociatedBranch = branch->c_str();
			pushAllBranches = false;
		} else if (auto refList = hashMap.find(pSelLogEntry->m_CommitHash); refList != hashMap.cend()) {
			if (!GetFirstEntryStartingWith(refList->second, L"refs/heads/", guessAssociatedBranch))
				GetFirstEntryStartingWith(refList->second, L"refs/tags/", guessAssociatedBranch);
		}

		if (StringUtils::EndsWith(guessAssociatedBranch, L"^{}"))
			guessAssociatedBranch.Truncate(guessAssociatedBranch.GetLength() - static_cast<int>(wcslen(L"^{}")));

		if (CAppUtils::Push(GetParentHWND(), guessAssociatedBranch, pushAllBranches))
			Refresh();
	}
	break;
	case ID_PULL: {
		if (CAppUtils::Pull(GetParentHWND()))
			Refresh();
	}
	break;
	case ID_FETCH: {
		if (CAppUtils::Fetch(GetParentHWND()))
			Refresh();
	}
	break;
	case ID_CLEANUP: {
		CString sCmd;
		sCmd.Format(L"/command:cleanup /path:\"%s\"", GitCall::m_CurrentDirStorage.c_str());
		TortoiseProc::RunTortoiseGitProc(sCmd);
	}
	break;
	case ID_SUBMODULE_UPDATE: {
		CString sCmd;
		sCmd.Format(L"/command:subupdate /bkpath:\"%s\"", GitCall::m_CurrentDirStorage.c_str());
		TortoiseProc::RunTortoiseGitProc(sCmd);
	}
	break;
	case ID_SHOWBRANCHES: {
		Expects(m_pActions);	// offered only with one (ILogListActions)
		m_pActions->ShowRefsContaining(this, CString((pSelLogEntry->m_CommitHash.ToString()).c_str()));
	}
	break;
	case ID_DELETE: {
		auto branch = popmenu ? reinterpret_cast<const std::wstring*>(static_cast<CIconMenu*>(popmenu)->GetMenuItemData(cmd)) : nullptr;
		if (!branch) {
			CMessageBox::Show(GetParentHWND(), IDS_ERROR_NOREF, IDS_APPNAME, MB_OK | MB_ICONERROR);
			return;
		}
		if (branch == reinterpret_cast<const std::wstring*>(MAKEINTRESOURCE(IDS_ALL))) {
			auto refList = hashMap.find(pSelLogEntry->m_CommitHash);
			if (refList == hashMap.cend())
				return;
			CString currentBranch = L"refs/heads/" + m_CurrentBranch;
			bool nothingDeleted = true;
			for (const auto& ref : refList->second) {
				if (ref == tgit::str::StringView(currentBranch))
					continue;
				if (!CAppUtils::DeleteRef(this, ref.c_str()))
					break;
				nothingDeleted = false;
			}
			if (nothingDeleted)
				return;
		} else if (!CAppUtils::DeleteRef(this, branch->c_str()))
			return;
		this->ReloadHashMap();
		if (m_pFindDialog)
			m_pFindDialog->RefreshList();
		CRect rect;
		this->GetItemRect(FirstSelect, &rect,LVIR_BOUNDS);
		this->InvalidateRect(rect);
	}
	break;

	case ID_TOGGLE_ROLLUP: {
		auto newRollUpStates = std::make_shared<RollUpStateMap>(*m_RollUpStates.load());
		RollUpState newNodeState = pSelLogEntry->m_RolledUp ? RollUpState::Expand : RollUpState::Collapse;
		if (auto it = newRollUpStates->find(pSelLogEntry->m_CommitHash); it != newRollUpStates->end()) {
			if (pSelLogEntry->m_RolledUpIsForced)
				newRollUpStates->erase(it);
			else
				it->second = newNodeState;
		} else
			newRollUpStates->emplace(pSelLogEntry->m_CommitHash, newNodeState);
		m_RollUpStates.store(newRollUpStates);
		this->Refresh();
	}
	break;

	case ID_FINDENTRY: {
		m_nSearchIndex = GetSelectionMark();
		if (m_nSearchIndex < 0)
			m_nSearchIndex = 0;
		if (m_pFindDialog) {
			m_pFindDialog->SetFocus();
			break;
		} else {
			m_pFindDialog = new FindDlg::CFindDlg();
			m_pFindDialog->Create(this);
		}
	}
	break;
	case ID_MERGEREV: {
		CString str = (pSelLogEntry->m_CommitHash.ToString()).c_str();
		auto branch = popmenu ? reinterpret_cast<const std::wstring*>(static_cast<CIconMenu*>(popmenu)->GetMenuItemData(cmd & 0xFFFF)) : nullptr;
		if (branch)
			str = branch->c_str();
		else if (auto refList = hashMap.find(pSelLogEntry->m_CommitHash); refList != hashMap.cend() && !refList->second.empty())
			str = refList->second.at(0).c_str();
		// we need an URL to complete this command, so error out if we can't get an URL
		if (CAppUtils::Merge(GetParentHWND(), &str)) {
			this->Refresh();
		}
	}
	break;
	case ID_REVERTREV: {
		int parent = 0;
		if (GetSelectedCount() == 1) {
			parent = cmd >> 16;
			if (static_cast<size_t>(parent) > pSelLogEntry->m_ParentHash.size()) {
				CString str;
				str.Format(IDS_PROC_NOPARENT, parent);
				MessageBox(str, L"TortoiseGit", MB_OK | MB_ICONERROR);
				return;
			}
		}

		if (!this->RevertSelectedCommits(parent)) {
			if (CMessageBox::Show(m_hWnd, IDS_REVREVERTED, IDS_APPNAME, 1, IDI_QUESTION, IDS_OKBUTTON, IDS_COMMITBUTTON) == 2) {
				CTGitPathList pathlist;
				pathlist.AddPath(this->m_Path);
				const bool bSelectFilesForCommit = wil::reg::try_get_tgit_bool(L"Software\\TortoiseGit\\SelectFilesForCommit").value_or(true);
				CString str;
				CAppUtils::Commit(GetParentHWND(), CString(), false, str, pathlist, bSelectFilesForCommit);
			}
			this->Refresh();
		}
	}
	break;
	case ID_EDITNOTE: {
		CAppUtils::EditNote(GetParentHWND(), pSelLogEntry, &m_ProjectProperties);
		this->SetItemState(FirstSelect, 0, LVIS_SELECTED);
		this->SetItemState(FirstSelect, LVIS_SELECTED, LVIS_SELECTED);
	}
	break;
	default:
		//CMessageBox::Show(nullptr, L"Have not implemented", L"TortoiseGit", MB_OK);
		break;
#if 0

	case ID_BLAMECOMPARE: {
		//user clicked on the menu item "compare with working copy"
		//now first get the revision which is selected
		if (PromptShown()) {
			GitDiff diff(this, this->m_hWnd, true);
			diff.SetHEADPeg(m_LogRevision);
			diff.ShowCompare(m_path, GitRev::REV_BASE, m_path, revSelected, GitRev(), false, true);
		} else
			CAppUtils::StartShowCompare(m_hWnd, m_path, GitRev::REV_BASE, m_path, revSelected, GitRev(), m_LogRevision, false, false, true);
	}
	break;
	case ID_BLAMEWITHPREVIOUS: {
		//user clicked on the menu item "Compare and Blame with previous revision"
		if (PromptShown()) {
			GitDiff diff(this, this->m_hWnd, true);
			diff.SetHEADPeg(m_LogRevision);
			diff.ShowCompare(CTGitPath(pathURL), revPrevious, CTGitPath(pathURL), revSelected, GitRev(), false, true);
		} else
			CAppUtils::StartShowCompare(m_hWnd, CTGitPath(pathURL), revPrevious, CTGitPath(pathURL), revSelected, GitRev(), m_LogRevision, false, false, true);
	}
	break;

	case ID_OPENWITH:
		bOpenWith = true;
		[[fallthrough]];
	case ID_OPEN: {
		CProgressDlg progDlg;
		progDlg.SetTitle(IDS_APPNAME);
		progDlg.SetAnimation(IDR_DOWNLOAD);
		CString sInfoLine;
		sInfoLine.Format(IDS_PROGRESSGETFILEREVISION, m_path.GetWinPath(), static_cast<LPCWSTR>(revSelected.ToString()));
		progDlg.SetLine(1, sInfoLine, true);
		SetAndClearProgressInfo(&progDlg);
		progDlg.ShowModeless(m_hWnd);
		CTGitPath tempfile = TempFiles::GetTempFilePath(false, m_path, revSelected);
		bool bSuccess = true;
		if (!Cat(m_path, GitRev(GitRev::REV_HEAD), revSelected, tempfile)) {
			bSuccess = false;
			// try again, but with the selected revision as the peg revision
			if (!Cat(m_path, revSelected, revSelected, tempfile)) {
				progDlg.Stop();
				SetAndClearProgressInfo(nullptr);
				CMessageBox::Show(GetSafeHwnd(), GetLastErrorMessage(), L"TortoiseGit", MB_ICONERROR);
				EnableOKButton();
				break;
			}
			bSuccess = true;
		}
		if (bSuccess) {
			progDlg.Stop();
			SetAndClearProgressInfo(nullptr);
			SetFileAttributes(tempfile.GetWinPath(), FILE_ATTRIBUTE_READONLY);
			if (!bOpenWith)
				TortoiseProc::ShellOpen(tempfile.GetWinPath(), GetSafeHwnd());
			else
				CAppUtils::ShowOpenWithDialog(tempfile.GetWinPathString().c_str(), GetSafeHwnd());
		}
	}
	break;
	case ID_BLAME: {
		CBlameDlg dlg;
		dlg.EndRev = revSelected;
		if (dlg.DoModal() == IDOK) {
			CBlame blame;
			CString tempfile;
			CString logfile;
			tempfile = blame.BlameToTempFile(m_path, dlg.StartRev, dlg.EndRev, dlg.EndRev, logfile, L"", dlg.m_bIncludeMerge, TRUE, TRUE);
			if (!tempfile.IsEmpty()) {
				if (dlg.m_bTextView) {
					//open the default text editor for the result file
					CAppUtils::StartTextViewer(tempfile);
				} else {
					CString sParams = L"/path:\"" + m_path.GetGitPathString().c_str() + L"\" ";
					if (!CAppUtils::LaunchTortoiseBlame(tempfile, logfile, PathUtils::GetFileNameFromPath(m_path.GetFileOrDirectoryName().c_str()), sParams)) {
						break;
					}
				}
			} else {
				CMessageBox::Show(GetSafeHwnd(), blame.GetLastErrorMessage(), L"TortoiseGit", MB_ICONERROR);
			}
		}
	}
	break;
	case ID_EXPORT: {
		CString sCmd;
		sCmd.Format(L"%s /command:export /path:\"%s\" /revision:%ld",
		            (til::GetAppDirectory() + L"TortoiseGitProc.exe").c_str(),
		            static_cast<LPCWSTR>(pathURL),
		            static_cast<LONG>(revSelected));
		TortoiseProc::LaunchApplication(sCmd, nullptr, false);
	}
	break;
	case ID_VIEWREV: {
		CString url = m_ProjectProperties.sWebViewerRev;
		url = GetAbsoluteUrlFromRelativeUrl(url);
		url.Replace(L"%REVISION%", revSelected.ToString());
		if (!url.IsEmpty())
			ShellExecute(GetSafeHwnd(), L"open", url, nullptr, nullptr, SW_SHOWDEFAULT);
	}
	break;
	case ID_VIEWPATHREV: {
		CString relurl = pathURL;
		CString sRoot = GetRepositoryRoot(CTGitPath(relurl));
		relurl = relurl.Mid(sRoot.GetLength());
		CString url = m_ProjectProperties.sWebViewerPathRev;
		url = GetAbsoluteUrlFromRelativeUrl(url);
		url.Replace(L"%REVISION%", revSelected.ToString());
		url.Replace(L"%PATH%", relurl);
		if (!url.IsEmpty())
			ShellExecute(GetSafeHwnd(), L"open", url, nullptr, nullptr, SW_SHOWDEFAULT);
	}
	break;
#endif

	} // switch (cmd)

	AfxGetApp()->DoWaitCursor(-1);
}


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

