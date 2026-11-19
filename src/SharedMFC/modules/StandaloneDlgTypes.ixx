module;
#include "stdafx.h"
#include <ResizableDialog.h>
#include "Utils/CommonDialogFunctions.h"
#include "ProtoModules/EditWordBreak.h"


export module StandaloneDlgTypes;
import tgit;
import Tooltip;
import AppHelp;
import TaskbarUUID;



export template <typename BaseType> class CGestureEnabledControlTmpl : public BaseType
{
public:
	virtual ~CGestureEnabledControlTmpl() = default;

protected:
	ULONG GetGestureStatus(CPoint /*ptTouch*/) override { return 0; }
};

/**
 * \ingroup TortoiseProc
 *
 * A template which can be used as the base-class of dialogs which form the main dialog
 * of a 'dialog-style application'
 * Just provides the boiler-plate code for dealing with application icons
 *
 * \remark Replace all references to CDialog or CResizableDialog in your dialog class with
 * either CResizableStandAloneDialog, CStandAloneDialog or CStateStandAloneDialog, as appropriate
 */
export template <typename BaseType>
class CStandAloneDialogTmpl : public BaseType, protected CommonDialogFunctions<BaseType> {
protected:
	CStandAloneDialogTmpl(UINT nIDTemplate, CWnd* pParentWnd = nullptr) // NOLINT(*-explicit-constructor)
		: BaseType(nIDTemplate, pParentWnd)
		, CommonDialogFunctions<BaseType>(this)
		, m_hIcon(AfxGetApp()->LoadIcon(1) // IDR_MAINFRAME; use the magic value here, because we cannot include resource.h here
	) {	}


	~CStandAloneDialogTmpl() {
		CTheme::Instance().RemoveRegisteredCallback(m_themeCallbackId);
	}


	BOOL OnInitDialog() override {
		m_themeCallbackId = CTheme::Instance().RegisterThemeChangeCallback([this] { SetTheme(CTheme::Instance().IsDarkTheme()); });

		BaseType::OnInitDialog();

		// Set the icon for this dialog.  The framework does this automatically
		//  when the application's main window is not a dialog
		BaseType::SetIcon(m_hIcon, TRUE); // Set big icon
		BaseType::SetIcon(m_hIcon, FALSE); // Set small icon

		BaseType::EnableToolTips();
		m_tooltips.Create(this);
		SetTheme(CTheme::Instance().IsDarkTheme());

		const auto CustomBreak = static_cast<DWORD>(CRegDWORD(L"Software\\TortoiseGit\\UseCustomWordBreak", 2));
		if (CustomBreak)
			SetUrlWordBreakProcToChildWindows(BaseType::GetSafeHwnd(), CustomBreak == 2);

		m_dpi = CDPIAware::Instance().GetDPI(BaseType::GetSafeHwnd());

		return FALSE;
	}


	BOOL PreTranslateMessage(MSG* pMsg) override {
		m_tooltips.RelayEvent(pMsg, this);
		if (pMsg->message == WM_KEYDOWN) {
			const int nVirtKey = static_cast<int>(pMsg->wParam);

			if (nVirtKey == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
				auto buffer = std::array<wchar_t, 129>{};
				::GetClassName(pMsg->hwnd, buffer.data(), buffer.size() - 1);
				if (_wcsnicmp(buffer.data(), L"EDIT", buffer.size() - 1) == 0) {
					::PostMessage(pMsg->hwnd,EM_SETSEL, 0, -1);
					return TRUE;
				}
			}
			if (nVirtKey == 'D' && (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_MENU) & 0x8000))
				CTheme::Instance().SetDarkTheme(!CTheme::Instance().IsDarkTheme());
		}
		return BaseType::PreTranslateMessage(pMsg);
	}


	afx_msg void OnPaint() {
		if (BaseType::IsIconic()) {
			CPaintDC dc(this); // device context for painting

			BaseType::SendMessage(WM_ICONERASEBKGND, reinterpret_cast<WPARAM>(dc.GetSafeHdc()), 0);

			// Center icon in client rectangle
			const int cxIcon = GetSystemMetrics(SM_CXICON);
			const int cyIcon = GetSystemMetrics(SM_CYICON);
			CRect rect;
			BaseType::GetClientRect(&rect);
			const int x = (rect.Width() - cxIcon + 1) / 2;
			const int y = (rect.Height() - cyIcon + 1) / 2;

			// Draw the icon
			dc.DrawIcon(x, y, m_hIcon);
		} else {
			BaseType::OnPaint();
		}
	}


	/**
	 * Wrapper around the CWnd::EnableWindow() method, but
	 * makes sure that a control that has the focus is not disabled
	 * before the focus is passed on to the next control.
	 */
	bool DialogEnableWindow(UINT nID, const bool bEnable) {
		CWnd* pwndDlgItem = BaseType::GetDlgItem(nID);
		if (!pwndDlgItem)
			return false;
		if (bEnable)
			return pwndDlgItem->EnableWindow(bEnable);
		if (BaseType::GetFocus() == pwndDlgItem) {
			BaseType::SendMessage(WM_NEXTDLGCTL, 0, FALSE);
		}
		return pwndDlgItem->EnableWindow(bEnable);
	}


	/**
	 * Refreshes the cursor by forcing a WM_SETCURSOR message.
	 */
	void RefreshCursor() {
		POINT pt;
		GetCursorPos(&pt);
		SetCursorPos(pt.x, pt.y);
	}


	CToolTips m_tooltips;
	int m_themeCallbackId = 0;
	int m_dpi = 0;
	DECLARE_MESSAGE_MAP()

private:
	HCURSOR OnQueryDragIcon() {
		return m_hIcon;
	}

protected:
	afx_msg void OnSysColorChange() {
		BaseType::OnSysColorChange();
		CTheme::Instance().OnSysColorChanged();
		SetTheme(CTheme::Instance().IsDarkTheme());
	}


	LRESULT OnDPIChanged(WPARAM /*wParam*/, LPARAM lParam) {
		CDPIAware::Instance().Invalidate();

		const auto newDPI = CDPIAware::Instance().GetDPI(BaseType::GetSafeHwnd());
		if (m_dpi == 0) {
			m_dpi = newDPI;
			return 0;
		}

		auto* const rect = reinterpret_cast<RECT*>(lParam);
		RECT oldRect{};
		GetWindowRect(BaseType::GetSafeHwnd(), &oldRect);

		const double zoom = (static_cast<double>(newDPI) / (static_cast<double>(m_dpi) / 100.0)) / 100.0;
		rect->right = static_cast<LONG>(rect->left + ((oldRect.right - oldRect.left) * zoom));
		rect->bottom = static_cast<LONG>(rect->top + ((oldRect.bottom - oldRect.top) * zoom));

		const CDPIAware::DPIAdjustData data{ BaseType::GetSafeHwnd(), zoom };
		if constexpr (std::is_same_v<BaseType, CResizableDialog>) {
			auto anchors = BaseType::GetAllAnchors();
			BaseType::RemoveAllAnchors();

			auto minTrackSize = BaseType::GetMinTrackSize();
			minTrackSize.cx = gsl::narrow<long>(minTrackSize.cx * zoom);
			minTrackSize.cy = gsl::narrow<long>(minTrackSize.cy * zoom);
			BaseType::SetMinTrackSize(minTrackSize);

			BaseType::m_noNcCalcSizeAdjustments = true;
			BaseType::SetWindowPos(nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
			BaseType::m_noNcCalcSizeAdjustments = false;
			::EnumChildWindows(BaseType::GetSafeHwnd(), CDPIAware::DPIAdjustChildren, reinterpret_cast<LPARAM>(&data));

			BaseType::AddAllAnchors(anchors);
		} else {
			BaseType::SetWindowPos(nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
			::EnumChildWindows(BaseType::GetSafeHwnd(), CDPIAware::DPIAdjustChildren, reinterpret_cast<LPARAM>(&data));
		}

		m_dpi = newDPI;

		::RedrawWindow(BaseType::GetSafeHwnd(), nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_INTERNALPAINT | RDW_ALLCHILDREN | RDW_UPDATENOW);
		return 1; // let MFC handle this message as well
	}


	virtual void SetTheme(bool bDark) {
		if (bDark) {
			DarkModeHelper::Instance().AllowDarkModeForApp(TRUE);
			DarkModeHelper::Instance().AllowDarkModeForWindow(BaseType::GetSafeHwnd(), TRUE);
			DarkModeHelper::Instance().AllowDarkModeForWindow(m_tooltips.GetSafeHwnd(), TRUE);
			std::ignore = SetWindowTheme(m_tooltips.GetSafeHwnd(), L"Explorer", nullptr);
			SetClassLongPtr(BaseType::GetSafeHwnd(), GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(GetStockObject(BLACK_BRUSH)));
			BOOL darkFlag = TRUE;
			DarkModeHelper::WINDOWCOMPOSITIONATTRIBDATA data = { .Attrib = DarkModeHelper::WINDOWCOMPOSITIONATTRIB::WCA_USEDARKMODECOLORS, .pvData = &darkFlag, .cbData = sizeof(darkFlag) };
			DarkModeHelper::Instance().SetWindowCompositionAttribute(BaseType::GetSafeHwnd(), &data);
			DarkModeHelper::Instance().FlushMenuThemes();
			DarkModeHelper::Instance().RefreshImmersiveColorPolicyState();
			BOOL dark = TRUE;
			DwmSetWindowAttribute(BaseType::GetSafeHwnd(), 19, &dark, sizeof(dark));
		} else {
			DarkModeHelper::Instance().AllowDarkModeForWindow(BaseType::GetSafeHwnd(), FALSE);
			DarkModeHelper::Instance().AllowDarkModeForWindow(m_tooltips.GetSafeHwnd(), FALSE);
			std::ignore = SetWindowTheme(m_tooltips.GetSafeHwnd(), L"Explorer", nullptr);
			BOOL darkFlag = FALSE;
			DarkModeHelper::WINDOWCOMPOSITIONATTRIBDATA data = { .Attrib = DarkModeHelper::WINDOWCOMPOSITIONATTRIB::WCA_USEDARKMODECOLORS, .pvData = &darkFlag, .cbData = sizeof(darkFlag) };
			DarkModeHelper::Instance().SetWindowCompositionAttribute(BaseType::GetSafeHwnd(), &data);
			DarkModeHelper::Instance().FlushMenuThemes();
			DarkModeHelper::Instance().RefreshImmersiveColorPolicyState();
			DarkModeHelper::Instance().AllowDarkModeForApp(FALSE);
			SetClassLongPtr(BaseType::GetSafeHwnd(), GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(GetSysColorBrush(COLOR_3DFACE)));
		}
		CTheme::SetThemeForDialog(BaseType::GetSafeHwnd(), bDark);
		::RedrawWindow(BaseType::GetSafeHwnd(), nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE | RDW_ERASE | RDW_INTERNALPAINT | RDW_ALLCHILDREN | RDW_UPDATENOW);
	}


	void HtmlHelp(DWORD_PTR dwData, UINT nCmd = 0x000F) override {
		UNREFERENCED_PARAMETER(nCmd);
		if (!AppHelp::StartHtmlHelp(dwData))
			AfxMessageBox(AFX_IDP_FAILED_TO_LAUNCH_HELP);
	}


	afx_msg LRESULT OnTaskbarButtonCreated(WPARAM /*wParam*/, LPARAM /*lParam*/) {
		SetUUIDOverlayIcon(BaseType::m_hWnd, TaskbarUUID::g_sGroupingUUID, TaskbarUUID::g_sGroupingIcon, TaskbarUUID::g_bGroupingRemoveIcon);
		return 0;
	}


	HICON m_hIcon;
};


/// Here, beside the message map that routes it, because this module cannot import
/// StandAloneDlg (that one imports this). Exported rather than a plain const: the map
/// is a template body that importers instantiate, so the name needs external linkage.
/// StandAloneDlg re-exports it, so StandAloneDlg::TaskBarButtonCreated still resolves.
export const UINT TaskBarButtonCreated = RegisterWindowMessage(L"TaskbarButtonCreated");

BEGIN_TEMPLATE_MESSAGE_MAP(CStandAloneDialogTmpl, BaseType, BaseType)
	ON_WM_PAINT()
	ON_WM_QUERYDRAGICON()
	ON_REGISTERED_MESSAGE(TaskBarButtonCreated, OnTaskbarButtonCreated)
	ON_WM_SYSCOLORCHANGE()
	ON_MESSAGE(WM_DPICHANGED, OnDPIChanged)
END_MESSAGE_MAP()
