// FileDiffDlg's revision buttons: an implementation unit of module FileDiffDlg.
//
// ClickRevButton opens a picker - the refs browser, the log, or the reflog. BrowseRefsDlg
// constructs a CFileDiffDlg (compare two refs), so the interface cannot import it; an
// implementation unit can, because nothing imports it.
module;
#include "stdafx.h"
#include "ACEdir/ACEdit.h"			// CACEdit
#include "ProtoModules/RefLogDlg.h"	// CRefLogDlg

module FileDiffDlg;
import BrowseRefsDlg;	// CBrowseRefsDlg::PickRef
import LogDlg;			// CLogDlg, the revision picker


void CFileDiffDlg::ClickRevButton(CMenuButton *button, GitRev *rev, CACEdit *edit)
{
	INT_PTR entry=button->GetCurrentEntry();
	if(entry == 0) /* Browse Refence*/
	{
		{
			CString str = CBrowseRefsDlg::PickRef();
			if(str.IsEmpty())
				return;

			if(FillRevFromString(rev,str))
				return;

			edit->SetWindowText(str);
		}
	}

	if(entry == 1) /*Log*/
	{
		CLogDlg dlg;
		if (dlg.IsThreadRunning())
		{
			CMessageBox::Show(GetSafeHwnd(), IDS_PROC_LOG_ONLYONCE, IDS_APPNAME, MB_ICONEXCLAMATION);
			return;
		}
		CString revision;
		edit->GetWindowText(revision);
		dlg.SetParams(CTGitPath(), CTGitPath(), revision, revision, 0);
		dlg.SetSelect(true);
		if(dlg.DoModal() == IDOK)
		{
			BringWindowToTop(); /* cf. issue #3493 */
			if (dlg.GetSelectedHash().empty())
				return;

			if (FillRevFromString(rev, CString((dlg.GetSelectedHash().at(0).ToString()).c_str())))
				return;

			edit->SetWindowText((dlg.GetSelectedHash().at(0).ToString()).c_str());
		}
		else
		{
			BringWindowToTop(); /* cf. issue #3493 */
			return;
		}
	}

	if(entry == 2) /*RefLog*/
	{
		CRefLogDlg dlg;
		if(dlg.DoModal() == IDOK)
		{
			if (FillRevFromString(rev, CString((dlg.m_SelectedHash.ToString()).c_str())))
				return;

			edit->SetWindowText((dlg.m_SelectedHash.ToString()).c_str());
		}
		else
			return;
	}

	SetURLLabels();

	if (InterlockedExchange(&m_bThreadRunning, TRUE))
		return;
	if (!AfxBeginThread(DiffThreadEntry, this))
	{
		InterlockedExchange(&m_bThreadRunning, FALSE);
		CMessageBox::Show(GetSafeHwnd(), IDS_ERR_THREADSTARTFAILED, IDS_APPNAME, MB_OK | MB_ICONERROR);
	}
	KillTimer(IDT_INPUT);
}

