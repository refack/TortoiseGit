module;
#include <WinUser.h>
module Dialogs.CommitIsOnRefsDlg;

import tgit;
import RefLogDlg;

std::optional<str::CStringW> CCommitIsOnRefsDlg::OpenRefLogDlg() {
    CRefLogDlg dlg;
    if (dlg.DoModal() == IDOK) {
        return dlg.m_SelectedHash.ToString().c_str();
    } else {
        return std::nullopt;
    }
}