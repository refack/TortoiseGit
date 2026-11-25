module;
#include "stdafx.h"
#include "Utils/HistoryCombo.h"


export module HistoryDlg;
import tgit;
import TortoiseProc;
import StandAloneDlg;

/**
 * \ingroup TortoiseProc
 * Dialog showing the log message history.
 */
export class CHistoryDlg : public StandAloneDlg::CResizableStandAloneDialog {
public:

	DECLARE_DYNAMIC(CHistoryDlg)

	// ReSharper disable once CppNonExplicitConvertingConstructor
	CHistoryDlg(CWnd* pParent = nullptr); // standard constructor
	~CHistoryDlg() override;

	/// Returns the text of the selected entry.
	CString GetSelectedText() const { return m_SelectedText; }
	/// Sets the history object to use
	void SetHistory(wil::CRegHistory& history) { m_history = &history; }



	// Dialog Data
	enum { IDD = IDD_HISTORYDLG };



	CString m_Version;
	CString m_Title;

protected:
	void DoDataExchange(CDataExchange* pDX) override; // DDX/DDV support
	BOOL OnInitDialog() override;
	afx_msg void OnBnClickedOk();
	afx_msg void OnLbnDblclkHistorylist();
	BOOL PreTranslateMessage(MSG* pMsg) override;

	DECLARE_MESSAGE_MAP()

private:
	CListBox m_List;
	CString m_SelectedText;
	wil::CRegHistory* m_history = nullptr;
	CHistoryCombo m_VersionCombo;
};



IMPLEMENT_DYNAMIC(CHistoryDlg, CResizableStandAloneDialog)


CHistoryDlg::CHistoryDlg(CWnd* pParent /*=nullptr*/) :
	CResizableStandAloneDialog(CHistoryDlg::IDD, pParent) {}


CHistoryDlg::~CHistoryDlg() {}


void CHistoryDlg::DoDataExchange(CDataExchange* pDX) {
	CResizableStandAloneDialog::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_HISTORYLIST, m_List);
}


BEGIN_MESSAGE_MAP(CHistoryDlg, CResizableStandAloneDialog)
	ON_BN_CLICKED(IDOK, &CHistoryDlg::OnBnClickedOk)
	ON_LBN_DBLCLK(IDC_HISTORYLIST, &CHistoryDlg::OnLbnDblclkHistorylist)
	ON_WM_KEYDOWN()
END_MESSAGE_MAP()


void CHistoryDlg::OnBnClickedOk() {
	const int selCount = m_List.GetSelCount();
	if (selCount > 0) {
		const auto selectedIndexes = std::make_unique<int[]>(selCount);
		m_List.GetSelItems(selCount, selectedIndexes.get());
		for (int i = 0; i < selCount; ++i) {
			if (i > 0)
				m_SelectedText += L"\n\n";
			m_SelectedText += m_history->GetEntry(selectedIndexes.get()[i]).c_str();
		}
	} else
		m_SelectedText.Empty();
	OnOK();
}


BOOL CHistoryDlg::OnInitDialog() {
	CResizableStandAloneDialog::OnInitDialog();

	// calculate and set listbox width
	CDC* pDC = m_List.GetDC();
	int horizExtent = 1;
	for (size_t i = 0; i < m_history->GetCount(); ++i) {
		CString sEntry{ m_history->GetEntry(i).c_str() };
		sEntry.Remove('\r');
		sEntry.Replace('\n', ' ');
		m_List.AddString(sEntry);
		const CSize itemExtent = pDC->GetTextExtent(sEntry);
		horizExtent = std::max(horizExtent, static_cast<int>(itemExtent.cx) + 5);
	}
	m_List.SetHorizontalExtent(horizExtent);
	ReleaseDC(pDC);

	AddAnchor(IDC_HISTORYLIST, TOP_LEFT, BOTTOM_RIGHT);
	AddAnchor(IDOK, BOTTOM_RIGHT);
	AddAnchor(IDCANCEL, BOTTOM_RIGHT);
	EnableSaveRestore(L"HistoryDlg");
	SetTheme(CTheme::Instance().IsDarkTheme());
	m_List.SetFocus();
	return FALSE;
}


void CHistoryDlg::OnLbnDblclkHistorylist() {
	const int pos = m_List.GetCurSel();
	if (pos != LB_ERR) {
		m_SelectedText = m_history->GetEntry(pos).c_str();
		OnOK();
	} else
		m_SelectedText.Empty();
}


BOOL CHistoryDlg::PreTranslateMessage(MSG* pMsg) {
	if ((pMsg->message == WM_KEYDOWN) && (pMsg->wParam == VK_DELETE)) {
		const int pos = m_List.GetCurSel();
		if (pos != LB_ERR) {
			m_List.DeleteString(pos);
			m_List.SetCurSel(std::min(pos, m_List.GetCount() - 1));
			m_history->RemoveEntry(pos);
			std::ignore = m_history->Save();
			return TRUE;
		}
	}

	return CResizableStandAloneDialog::PreTranslateMessage(pMsg);
}
