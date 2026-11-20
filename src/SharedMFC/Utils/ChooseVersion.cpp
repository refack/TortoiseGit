// CChooseVersion's two handlers that open another dialog. They are out of line so the
// header stays below AppUtils.Workflow (see ChooseVersion.h); the bodies are unchanged.

#include "stdafx.h"
#include "ChooseVersion.h"
import BrowseRefsDlg;	// CBrowseRefsDlg::PickRef, gPickRef_All
// CLogDlg: no importable declaration yet - its class body lives in LogDlg.cpp since
// 5f2c436c1. Until it has one (a LogDlg module or LogDlg.h), this unit stays red.

void CChooseVersion::OnBnClickedChooseVersion() {
	// use the git log to allow selection of a version
	CLogDlg dlg;
	if (dlg.IsThreadRunning()) {
		CMessageBox::Show(m_pWin->GetSafeHwnd(), IDS_PROC_LOG_ONLYONCE, IDS_APPNAME, MB_ICONEXCLAMATION);
		return;
	}
	CString revision;
	m_ChooseVersioinVersion.GetWindowText(revision);
	dlg.SetParams(CTGitPath(), CTGitPath(), revision, revision, 0);
	// tell the dialog to use mode for selecting revisions
	dlg.SetSelect(true);
	dlg.ShowWorkingTreeChanges(false);
	// only one revision must be selected however
	dlg.SingleSelection(true);
	if (dlg.DoModal() == IDOK && !dlg.GetSelectedHash().empty()) {
		m_ChooseVersioinVersion.SetWindowText((dlg.GetSelectedHash().at(0).ToString()).c_str());
		OnVersionChanged();
	}
	m_pWin->BringWindowToTop(); /* cf. issue #3493 */
}

void CChooseVersion::OnBnClickedButtonBrowseRef() {
	UpdateRevsionName();
	CString resultRef = CBrowseRefsDlg::PickRef(false, m_VersionName, gPickRef_All);
	if (resultRef.IsEmpty()) {
		m_pendingRefName = m_VersionName;
		m_bNotFullName = true;
		InitChooseVersion(true, true);
		return;
	}
	m_pendingRefName = resultRef;
	m_bNotFullName = false;
	InitChooseVersion(true, true);
}
