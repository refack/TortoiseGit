module;
#include "stdafx.h"
#include "Utils/HistoryCombo.h"
export module RefLogDlg;



import tgit;
import wil.MFC;
import AppUtils.Window;
import TGitMessageBox;
import GitRev;
import GitRevLoglistCore;
import LogListActions;	// the stock ILogListActions for the reflog list
import StandAloneDlg;
import RefLogList;


export class CRefLogDlg : public CResizableStandAloneDialog {
public:
    DECLARE_DYNAMIC(CRefLogDlg)

    explicit CRefLogDlg(CWnd* pParent = nullptr) : CResizableStandAloneDialog(CRefLogDlg::IDD, pParent) {}
    ~CRefLogDlg() override = default;



    // Dialog Data
    enum { IDD = IDD_REFLOG };

protected:
    void DoDataExchange(CDataExchange* pDX) override; // DDX/DDV support
    BOOL OnInitDialog() override;
    afx_msg void OnCbnSelchangeRef();
    afx_msg LRESULT OnRefLogChanged(WPARAM wParam, LPARAM lParam);
    afx_msg void OnLvnItemchangedRefLoglist(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg LRESULT OnFindDialogMessage(WPARAM wParam, LPARAM lParam);
    afx_msg void OnBnClickedOk();
    afx_msg void OnBnClickedClearStash();
    BOOL PreTranslateMessage(MSG* pMsg) override;
    DECLARE_MESSAGE_MAP()

    void Refresh();

    CHistoryCombo m_ChooseRef;

    CRefLogList m_RefList;

    void OnFind();
    CFindReplaceDialog* m_pFindDialog = nullptr;
    static UINT m_FindDialogMessage;
    size_t m_nSearchLine = 0;

public:
    CString m_CurrentBranch;
    CGitHash m_SelectedHash;
};



// CRefLogDlg dialog

IMPLEMENT_DYNAMIC(CRefLogDlg, CResizableStandAloneDialog)

UINT CRefLogDlg::m_FindDialogMessage = ::RegisterWindowMessage(FINDMSGSTRING);


void CRefLogDlg::DoDataExchange(CDataExchange* pDX) {
    CDialog::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_COMBOBOXEX_REF, m_ChooseRef);
    DDX_Control(pDX, IDC_REFLOG_LIST, m_RefList);
}


BEGIN_MESSAGE_MAP(CRefLogDlg, CResizableStandAloneDialog)
    ON_BN_CLICKED(IDOK, &CRefLogDlg::OnBnClickedOk)
    ON_BN_CLICKED(IDC_REFLOG_BUTTONCLEARSTASH, &CRefLogDlg::OnBnClickedClearStash)
    ON_CBN_SELCHANGE(IDC_COMBOBOXEX_REF, &CRefLogDlg::OnCbnSelchangeRef)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_REFLOG_LIST, &CRefLogDlg::OnLvnItemchangedRefLoglist)
    ON_MESSAGE(MSG_REFLOG_CHANGED, &CRefLogDlg::OnRefLogChanged)
    ON_REGISTERED_MESSAGE(m_FindDialogMessage, &CRefLogDlg::OnFindDialogMessage)
    ON_BN_CLICKED(IDC_SEARCH, &CRefLogDlg::OnFind)
END_MESSAGE_MAP()


LRESULT CRefLogDlg::OnRefLogChanged(WPARAM /*wParam*/, LPARAM /*lParam*/) {
    OnCbnSelchangeRef();
    return 0;
}


BOOL CRefLogDlg::OnInitDialog() {
    CResizableStandAloneDialog::OnInitDialog();
    wil::MFC::MarkWindowAsUnpinnable(m_hWnd);

    AddAnchor(IDOK, BOTTOM_RIGHT);
    AddAnchor(IDCANCEL, BOTTOM_RIGHT);
    AddAnchor(IDC_REFLOG_BUTTONCLEARSTASH, BOTTOM_LEFT);
    AddAnchor(IDC_SEARCH, BOTTOM_LEFT);
    AddAnchor(IDC_REFLOG_LIST, TOP_LEFT, BOTTOM_RIGHT);
    AddAnchor(IDHELP, BOTTOM_RIGHT);
    AddAnchor(IDC_COMBOBOXEX_REF, TOP_LEFT, TOP_RIGHT);

    AddOthersToAnchor();
    this->EnableSaveRestore(L"RefLogDlg");
    SetTheme(CTheme::Instance().IsDarkTheme());

    wil::MFC::SetWindowTitle(*this, GitCall::m_CurrentDirStorage.c_str());

    m_ChooseRef.SetMaxHistoryItems(0x7FFFFFFF);

    m_RefList.m_hasWC = !GitAdminDir::IsBareRepo(GitCall::m_CurrentDirStorage);

    this->m_RefList.InsertRefLogColumn();
    m_RefList.SetActions(&LogListActions::Default); // CRefLogList is a CGitLogList: cherry-pick/rebase/combine/show-branches

    Refresh();

    return TRUE;
}


// CRefLogDlg message handlers

void CRefLogDlg::OnBnClickedOk() {
    if (m_RefList.GetSelectedCount() == 1) {
        // get the selected row
        POSITION pos = m_RefList.GetFirstSelectedItemPosition();
        size_t selIndex = m_RefList.GetNextSelectedItem(pos);
        if (selIndex < m_RefList.m_arShownList.size()) {
            // all ok, pick up the revision
            GitRev* pLogEntry = m_RefList.m_arShownList.SafeGetAt(selIndex);
            // extract the hash
            m_SelectedHash = pLogEntry->m_CommitHash;
        }
    }

    OnOK();
}


void CRefLogDlg::OnBnClickedClearStash() {
    size_t count = m_RefList.m_arShownList.size();
    CString msg;
    msg.Format(IDS_PROC_DELETEALLSTASH, count);
    if (CMessageBox::Show(GetSafeHwnd(), msg, IDS_APPNAME, 2, IDI_QUESTION, IDS_DELETEBUTTON, IDS_ABORTBUTTON) == 1) {
        CString cmdOut;
        if (GitCall::Run({L"git.exe", L"stash", L"clear"}, &cmdOut)) {
            MessageBox(cmdOut, L"TortoiseGit", MB_ICONERROR);
            return;
        }

        OnCbnSelchangeRef();
    }
}


void CRefLogDlg::OnCbnSelchangeRef() {
    m_CurrentBranch = m_ChooseRef.GetString(); // remember selected branch
    m_RefList.m_CurrentBranch = m_CurrentBranch;
    m_RefList.m_RevCache.clear();
    m_RefList.ClearText();
    m_RefList.SetRedraw(false);

    if (CString err; GitLogList::GitRevLoglist::GetRefLog(m_CurrentBranch, m_RefList.m_RevCache, err))
        MessageBox(L"Error while loading reflog.\n" + err, L"TortoiseGit", MB_ICONERROR);

    m_RefList.SetItemCountEx(static_cast<int>(m_RefList.m_RevCache.size()));

    this->m_RefList.m_arShownList.clear();

    for (unsigned int i = 0; i < m_RefList.m_RevCache.size(); ++i) {
        auto* rev = &m_RefList.m_RevCache[i];
        this->m_RefList.m_arShownList.SafeAdd(rev);
    }

    m_RefList.SetRedraw(true);

    m_RefList.Invalidate();

    // reset search start positions
    m_RefList.m_nSearchIndex = 0;
    m_nSearchLine = 0;

    if (m_CurrentBranch == L"refs/stash") {
        GetDlgItem(IDC_REFLOG_BUTTONCLEARSTASH)->ShowWindow(SW_SHOW);
        const BOOL enabled = !m_RefList.m_arShownList.empty();
        GetDlgItem(IDC_REFLOG_BUTTONCLEARSTASH)->EnableWindow(enabled);
        if (!enabled)
            GetDlgItem(IDOK)->SetFocus();
    } else {
        GetDlgItem(IDC_REFLOG_BUTTONCLEARSTASH)->ShowWindow(SW_HIDE);
        GetDlgItem(IDC_REFLOG_BUTTONCLEARSTASH)->EnableWindow(FALSE);
    }
}


BOOL CRefLogDlg::PreTranslateMessage(MSG* pMsg) {
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_F5)
        Refresh();
    else if (pMsg->message == WM_KEYDOWN && (pMsg->wParam == VK_F3 || (pMsg->wParam == 'F' && (GetAsyncKeyState(VK_CONTROL) & 0x8000))))
        OnFind();

    return CResizableStandAloneDialog::PreTranslateMessage(pMsg);
}


void CRefLogDlg::OnLvnItemchangedRefLoglist(NMHDR* pNMHDR, LRESULT* pResult) {
    auto pNMLV = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
    *pResult = 0;
    if (pNMLV->iItem < 0)
        return;
    m_RefList.m_nSearchIndex = pNMLV->iItem;
    m_nSearchLine = pNMLV->iItem;
}


void CRefLogDlg::Refresh() {
    std::vector<std::wstring> list;
    list.push_back(L"HEAD");
    if (TGitH::g_Git.GetRefList(list))
        MessageBox(g_Git.GetGitLastErr(L"Could not get all refs."), L"TortoiseGit", MB_ICONERROR);

    m_ChooseRef.SetList(list);

    if (m_CurrentBranch.IsEmpty())
        m_CurrentBranch = L"HEAD";

    bool found = false;
    for (int i = 0; i < static_cast<int>(list.size()); ++i) {
        if (list[i] == tgit::str::StringView(m_CurrentBranch)) {
            m_ChooseRef.SetCurSel(i);
            found = true;
            break;
        }
    }
    if (!found)
        m_ChooseRef.SetCurSel(0); /* Choose HEAD */

    OnCbnSelchangeRef();
}


void CRefLogDlg::OnFind() {
    if (m_pFindDialog) {
        m_pFindDialog->SetFocus();
        return;
    }
    m_pFindDialog = new CFindReplaceDialog();
    m_pFindDialog->Create(TRUE, L"", nullptr, FR_DOWN | FR_HIDEWHOLEWORD | FR_HIDEUPDOWN, this);
    CTheme::Instance().SetThemeForDialog(m_pFindDialog->GetSafeHwnd(), CTheme::Instance().IsDarkTheme());
}


LRESULT CRefLogDlg::OnFindDialogMessage(WPARAM /*wParam*/, LPARAM /*lParam*/) {
    ASSERT(m_pFindDialog);

    if (m_RefList.m_arShownList.empty())
        return 0;

    // If the FR_DIALOGTERM flag is set,
    // invalidate the handle identifying the dialog box.
    if (m_pFindDialog->IsTerminating()) {
        m_pFindDialog = nullptr;
        return 0;
    }

    // If the FR_FINDNEXT flag is set,
    // call the application-defined search routine
    // to search for the requested string.
    if (m_pFindDialog->FindNext()) {
        //read data from dialog
        CString findString = m_pFindDialog->GetFindString();

        bool bFound = false;
        const bool bCaseSensitive = !!(m_pFindDialog->MatchCase());

        if (!bCaseSensitive)
            findString.MakeLower();

        size_t i = m_nSearchLine;
        if (i >= m_RefList.m_arShownList.size()) {
            i = 0;
            m_pFindDialog->FlashWindowEx(FLASHW_ALL, 2, 100);
        }

        do {
            auto* data = m_RefList.m_arShownList.SafeGetAt(i);

            CString str;
            str += data->m_Ref;
            str += L'\n';
            str += data->m_RefAction;
            str += L'\n';
            str += data->m_CommitHash.ToString().c_str();
            str += L'\n';
            str += data->GetSubject();
            str += L'\n';
            str += data->GetBody();
            str += L'\n';

            if (!bCaseSensitive)
                str.MakeLower();

            if (str.Find(findString) >= 0)
                bFound = true;

            ++i;
            if (!bFound && i >= m_RefList.m_arShownList.size())
                i = 0;
        }
        while (i != m_nSearchLine && (!bFound));

        if (bFound) {
            m_RefList.SetHotItem(static_cast<int>(i) - 1);
            m_RefList.EnsureVisible(static_cast<int>(i) - 1, FALSE);
            m_nSearchLine = i;
        } else
            MessageBox(L'"' + findString + L"\" " + CString(MAKEINTRESOURCE(IDS_NOTFOUND)), L"TortoiseGit", MB_ICONINFORMATION);
    }

    return 0;
}
