#pragma once
#include "afxwin.h"
#include "HistoryCombo.h"
import tgit;			// g_Git, CRegDWORD, TGitH, CTGitPath
import TGitMessageBox;	// CMessageBox

// The two handlers that open another dialog (the log, browse-refs) are defined in
// ChooseVersion.cpp, not here: this header reaches AppUtils.Workflow's GMF through the
// dialogs that mix it in, and both of those dialogs sit above Workflow (BrowseRefsDlg
// imports it; CLogDlg holds a CGitLogList, whose context menu calls into it).

static UINT WM_GUIUPDATES = RegisterWindowMessage(L"TORTOISEGIT_CHOOSEVERSION_GUIUPDATES");



class CChooseVersion {
public:
	std::wstring m_initialRefName{};

private:
	CWnd* m_pWin{};
	CWinThread* m_pLoadingThread{};


	static UINT LoadingThreadEntry(LPVOID pVoid) {
		return static_cast<CChooseVersion*>(pVoid)->LoadingThread();
	};
	std::atomic<bool> m_bExitLoadingThread;



	struct GUI_UPDATE_DATA {
		std::vector<std::wstring> branches;
		int current_branch_idx = -1;
		std::vector<std::wstring> tags;
	};



	std::atomic<std::shared_ptr<GUI_UPDATE_DATA>> m_refData;

protected:
	CHistoryCombo m_ChooseVersioinBranch;
	CHistoryCombo m_ChooseVersioinTags;
	CHistoryCombo m_ChooseVersioinVersion;
	CButton m_RadioBranch;
	CButton m_RadioTag;
	std::wstring m_pendingRefName;
	bool m_bNotFullName = true;
	bool m_bSkipCurrentBranch = false;

	//Notification when version changed. Can be implemented in derived classes.
	virtual void OnVersionChanged() {}

	afx_msg void OnBnClickedChooseRadio() {
		this->m_ChooseVersioinTags.EnableWindow(FALSE);
		this->m_ChooseVersioinBranch.EnableWindow(FALSE);
		this->m_ChooseVersioinVersion.EnableWindow(FALSE);
		m_pWin->GetDlgItem(IDC_BUTTON_BROWSE_REF)->EnableWindow(FALSE);
		m_pWin->GetDlgItem(IDC_BUTTON_SHOW)->EnableWindow(FALSE);
		m_bIsBranch = false;
		const int radio = m_pWin->GetCheckedRadioButton(IDC_RADIO_HEAD, IDC_RADIO_VERSION);
		switch (radio) {
		case IDC_RADIO_HEAD:
			break;
		case IDC_RADIO_BRANCH:
			this->m_ChooseVersioinBranch.EnableWindow(TRUE);
			m_pWin->GetDlgItem(IDC_BUTTON_BROWSE_REF)->EnableWindow(TRUE);
			m_bIsBranch = true;
			break;
		case IDC_RADIO_TAGS:
			this->m_ChooseVersioinTags.EnableWindow(TRUE);
			break;
		case IDC_RADIO_VERSION:
			this->m_ChooseVersioinVersion.EnableWindow(TRUE);
			m_pWin->GetDlgItem(IDC_BUTTON_SHOW)->EnableWindow(TRUE);
			break;

		default:
			break;
		}
		// enable version browse button if Version is selected
		m_pWin->GetDlgItem(IDC_BUTTON_SHOW)->EnableWindow(radio == IDC_RADIO_VERSION);
		OnVersionChanged();
	}


	void OnBnClickedChooseVersion();	// opens the log dialog: ChooseVersion.cpp


	void UpdateRevsionName() {
		const int radio = m_pWin->GetCheckedRadioButton(IDC_RADIO_HEAD, IDC_RADIO_VERSION);
		switch (radio) {
		case IDC_RADIO_HEAD:
			this->m_VersionName = L"HEAD";
			break;
		case IDC_RADIO_BRANCH:
			this->m_VersionName = m_ChooseVersioinBranch.GetString();
			if (!m_VersionName.IsEmpty() && !g_Git.IsBranchTagNameUnique(this->m_VersionName.GetString()))
				this->m_VersionName = L"refs/heads/" + this->m_VersionName;
			break;
		case IDC_RADIO_TAGS:
			this->m_VersionName = m_ChooseVersioinTags.GetString();
			if (!m_VersionName.IsEmpty() && !g_Git.IsBranchTagNameUnique(this->m_VersionName.GetString()))
				this->m_VersionName = L"refs/tags/" + m_ChooseVersioinTags.GetString();
			break;
		case IDC_RADIO_VERSION:
			this->m_VersionName = m_ChooseVersioinVersion.GetString();
			break;

		default:
			break;
		}
	}


	void SetDefaultChoose(int id) {
		m_pWin->CheckRadioButton(IDC_RADIO_HEAD,IDC_RADIO_VERSION, id);
		OnBnClickedChooseRadio();
	}


	void OnBnClickedButtonBrowseRef();	// opens the browse-refs dialog: ChooseVersion.cpp


	void SelectRef(std::wstring refName, bool bRefNameIsPossiblyNotFullName = true) {
		if (bRefNameIsPossiblyNotFullName) {
			//Make sure refName is a full ref name first
			const auto fullRefName = g_Git.GetFullRefName(refName);
			if (!fullRefName.empty())
				refName = fullRefName;
		}

		constexpr auto refs_sv = L"refs/"sv;
		if (refName.starts_with(refs_sv))
			refName = refName.substr(refs_sv.size());

		if (constexpr auto head_sv = L"heads/"sv; refName.starts_with(head_sv)) {
			refName = refName.substr(head_sv.size());
			SetDefaultChoose(IDC_RADIO_BRANCH);
			m_ChooseVersioinBranch.SetCurSel(m_ChooseVersioinBranch.FindStringExact(-1, refName.c_str()));
		} else if (refName.starts_with(L"remotes/")) {
			SetDefaultChoose(IDC_RADIO_BRANCH);
			m_ChooseVersioinBranch.SetCurSel(m_ChooseVersioinBranch.FindStringExact(-1, refName.c_str()));
		} else if (refName.starts_with(L"tags/")) {
			refName = refName.substr(refs_sv.size());
			if (constexpr auto suffix = L"^{}"sv; refName.ends_with(suffix)) refName = refName.substr(0, refName.size() - suffix.size());
			SetDefaultChoose(IDC_RADIO_TAGS);
			m_ChooseVersioinTags.SetCurSel(m_ChooseVersioinTags.FindStringExact(-1, refName.c_str()));
		} else {
			SetDefaultChoose(IDC_RADIO_VERSION);
			m_ChooseVersioinVersion.AddString(refName.c_str());
		}
		OnVersionChanged();
	}


	UINT LoadingThread() {
		auto refData = std::make_shared<GUI_UPDATE_DATA>();
		auto& data = *refData;
		g_Git.GetBranchList(data.branches,
		                    &data.current_branch_idx,
		                    CRegDWORD(L"Software\\TortoiseGit\\BranchesIncludeFetchHead", TRUE) ?
		                    TGitH::BRANCH_ALL_F :
		                    TGitH::BRANCH_ALL,
		                    m_bSkipCurrentBranch);

		if (m_bExitLoadingThread)
			return 0;

		g_Git.GetTagList(data.tags);

		m_refData = refData;

		m_pWin->PostMessage(WM_GUIUPDATES);

		return 0;
	}


	void UpdateGUI() {
		if (auto data = m_refData.exchange(nullptr); data) {
			m_ChooseVersioinBranch.SetList(data->branches);
			m_ChooseVersioinBranch.SetCurSel(data->current_branch_idx);
			m_ChooseVersioinTags.SetList(data->tags);
			m_ChooseVersioinTags.SetCurSel(0);
			if (auto pCurrentBranch = m_pWin->GetDlgItem(IDC_CURRENTBRANCH); pCurrentBranch)
				pCurrentBranch->SetWindowText(g_Git.GetCurrentBranch());
		}

		m_RadioBranch.EnableWindow(TRUE);
		m_RadioTag.EnableWindow(TRUE);

		if (m_pendingRefName.empty())
			OnVersionChanged();
		else
			SelectRef(m_pendingRefName, m_bNotFullName);

		if (m_bIsFirstTimeToSetFocus) {
			if (m_pWin->GetDlgItem(IDC_COMBOBOXEX_BRANCH)->IsWindowEnabled())
				m_pWin->GetDlgItem(IDC_COMBOBOXEX_BRANCH)->SetFocus();
			else if (m_pWin->GetDlgItem(IDC_COMBOBOXEX_TAGS)->IsWindowEnabled())
				m_pWin->GetDlgItem(IDC_COMBOBOXEX_TAGS)->SetFocus();
			else if (m_pWin->GetDlgItem(IDC_COMBOBOXEX_VERSION)->IsWindowEnabled())
				m_pWin->GetDlgItem(IDC_COMBOBOXEX_VERSION)->SetFocus();
		}
		m_bIsFirstTimeToSetFocus = false;
		m_pWin->GetDlgItem(IDOK)->EnableWindow(TRUE);
	}


	void InitChooseVersion(bool setFocusToBranchComboBox = false, bool bReInit = false) {
		m_ChooseVersioinBranch.SetMaxHistoryItems(0x7FFFFFFF);
		m_ChooseVersioinTags.SetMaxHistoryItems(0x7FFFFFFF);

		m_bIsBranch = false;
		m_RadioBranch.EnableWindow(FALSE);
		m_RadioTag.EnableWindow(FALSE);

		m_bIsFirstTimeToSetFocus = setFocusToBranchComboBox;
		if (!bReInit) {
			m_pendingRefName = m_initialRefName;
			m_bNotFullName = true;
		}

		m_pWin->GetDlgItem(IDOK)->EnableWindow(FALSE);

		m_bExitLoadingThread = false;
		if ((m_pLoadingThread = AfxBeginThread(LoadingThreadEntry, this, 0, CREATE_SUSPENDED)) == nullptr) {
			CMessageBox::Show(nullptr, IDS_ERR_THREADSTARTFAILED, IDS_APPNAME, MB_OK | MB_ICONERROR);
			return;
		}

		m_pLoadingThread->m_bAutoDelete = FALSE;
		m_pLoadingThread->ResumeThread();
	}


	void WaitForFinishLoading() {
		if (m_pLoadingThread) {
			m_bExitLoadingThread = true;
			while (::WaitForSingleObject(m_pLoadingThread->m_hThread, 1000) == WAIT_TIMEOUT)
				TracePrintf(_T(__FUNCTION__) L": Waiting for ref loading thread to exit...\n");
		}
		delete m_pLoadingThread;
		m_pLoadingThread = nullptr;
	}

public:
	CString m_VersionName;
	bool m_bIsBranch = false;
	bool m_bIsFirstTimeToSetFocus = false;


	CChooseVersion(CWnd* win) :
		m_pWin(win) {};


	virtual ~CChooseVersion() {
		WaitForFinishLoading();
	};
};



#define CHOOSE_VERSION_DDX \
	DDX_Control(pDX, IDC_COMBOBOXEX_BRANCH,		m_ChooseVersioinBranch); \
	DDX_Control(pDX, IDC_COMBOBOXEX_TAGS,		m_ChooseVersioinTags); \
	DDX_Control(pDX, IDC_COMBOBOXEX_VERSION,	m_ChooseVersioinVersion); \
	DDX_Control(pDX, IDC_RADIO_BRANCH, m_RadioBranch);\
	DDX_Control(pDX, IDC_RADIO_TAGS, m_RadioTag);

#define CHOOSE_VERSION_EVENT\
	ON_REGISTERED_MESSAGE(WM_GUIUPDATES,	&ThisClass::OnUpdateGUIHost)\
	ON_BN_CLICKED(IDC_RADIO_HEAD,			&ThisClass::OnBnClickedChooseRadioHost)\
	ON_BN_CLICKED(IDC_RADIO_BRANCH,			&ThisClass::OnBnClickedChooseRadioHost)\
	ON_BN_CLICKED(IDC_RADIO_TAGS,			&ThisClass::OnBnClickedChooseRadioHost)\
	ON_BN_CLICKED(IDC_BUTTON_SHOW, 			&ThisClass::OnBnClickedShow)\
	ON_BN_CLICKED(IDC_RADIO_VERSION,		&ThisClass::OnBnClickedChooseRadioHost)\
	ON_BN_CLICKED(IDC_BUTTON_BROWSE_REF,	&ThisClass::OnBnClickedButtonBrowseRefHost)

#define CHOOSE_VERSION_ADDANCHOR								\
	{															\
		AddAnchor(IDC_COMBOBOXEX_BRANCH, TOP_LEFT, TOP_RIGHT);	\
		AddAnchor(IDC_COMBOBOXEX_TAGS, TOP_LEFT, TOP_RIGHT);	\
		AddAnchor(IDC_COMBOBOXEX_VERSION, TOP_LEFT, TOP_RIGHT);	\
		AddAnchor(IDC_GROUP_BASEON, TOP_LEFT, TOP_RIGHT);		\
		AddAnchor(IDC_BUTTON_SHOW,TOP_RIGHT);					\
		AddAnchor(IDC_BUTTON_BROWSE_REF,TOP_RIGHT);				\
		if (auto pCurrentBranch = GetDlgItem(IDC_CURRENTBRANCH); pCurrentBranch) \
			AddAnchor(IDC_CURRENTBRANCH, TOP_LEFT, TOP_RIGHT); \
	}

#define CHOOSE_EVENT_RADIO() \
	LRESULT OnUpdateGUIHost(WPARAM, LPARAM) { UpdateGUI(); return 0; } \
	afx_msg void OnBnClickedChooseRadioHost(){OnBnClickedChooseRadio();}\
	afx_msg void OnBnClickedShow(){OnBnClickedChooseVersion();}\
	afx_msg void OnBnClickedButtonBrowseRefHost(){OnBnClickedButtonBrowseRef();}
