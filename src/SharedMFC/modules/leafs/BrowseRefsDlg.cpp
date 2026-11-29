module;
#include "stdafx.h"
module BrowseRefsDlg;



import RefLogDlg;


auto CBrowseRefsDlg::OpenRefLogDlg(CBrowseRefsDlg* that, const CStringW refname) const {
    CRefLogDlg refLogDlg(that);
    refLogDlg.m_CurrentBranch = refname;
    refLogDlg.DoModal();
}
