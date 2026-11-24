module;
#include "stdafx.h"
export module SettingsPropPage;

import tgit;
import StandAloneDlg;	// CommonDialogFunctions (re-exported; a textual include collides, C2953)
import TGitMessageBox;
import ThemeAPI;
import Tooltip;

/**
 * \ingroup TortoiseProc
 * Base class for all the settings property pages
 */
export class ISettingsPropPage : public CPropertyPage, protected CommonDialogFunctions<CPropertyPage> {
public:
    DECLARE_DYNAMIC(ISettingsPropPage)

    // simple construction
    ISettingsPropPage();
    explicit ISettingsPropPage(UINT nIDTemplate, UINT nIDCaption = 0, DWORD dwSize = sizeof(PROPSHEETPAGE));
    explicit ISettingsPropPage(LPCWSTR lpszTemplateName, UINT nIDCaption = 0, DWORD dwSize = sizeof(PROPSHEETPAGE));

    // extended construction
    ISettingsPropPage(UINT nIDTemplate, UINT nIDCaption,
                      UINT nIDHeaderTitle, UINT nIDHeaderSubTitle = 0, DWORD dwSize = sizeof(PROPSHEETPAGE));
    ISettingsPropPage(LPCWSTR lpszTemplateName, UINT nIDCaption,
                      UINT nIDHeaderTitle, UINT nIDHeaderSubTitle = 0, DWORD dwSize = sizeof(PROPSHEETPAGE));

    ~ISettingsPropPage() override;



    enum SettingsRestart {
        Restart_None = 0,
        Restart_System = 1,
        Restart_Cache = 2
    };



    /**
     * Returns the icon ID
     */
    virtual UINT GetIconID() = 0;

    /**
     * Returns the restart code
     */
    virtual SettingsRestart GetRestart() const { return m_restart; }

protected:
    BOOL OnInitDialog() override {
        CPropertyPage::OnInitDialog();
        m_tooltips.Create(this);
        CTheme::Instance().SetThemeForDialog(GetSafeHwnd(), CTheme::Instance().IsDarkTheme());
        return FALSE;
    }


    BOOL PreTranslateMessage(MSG* pMsg) override {
        m_tooltips.RelayEvent(pMsg, this);
        return CPropertyPage::PreTranslateMessage(pMsg);
    }


    SettingsRestart m_restart = Restart_None;
    CToolTips m_tooltips;

    /**
     * Utility method:
     * Store the current value of a BOOL, DWORD or CString into the
     * respective CRegDWORD etc. and check for success.
     */

    template <class T, class Reg>
    void Store(const T& value, Reg& registryKey) {
        registryKey = value;
        if (registryKey.GetLastError() != ERROR_SUCCESS)
            CMessageBox::Show(m_hWnd, registryKey.getErrorString(), L"TortoiseGit", MB_ICONERROR);
    }
};



IMPLEMENT_DYNAMIC(ISettingsPropPage, CPropertyPage)


ISettingsPropPage::ISettingsPropPage() : CPropertyPage()
                                         , CommonDialogFunctions(this) {}


ISettingsPropPage::ISettingsPropPage(LPCWSTR lpszTemplateName, UINT nIDCaption, UINT nIDHeaderTitle, UINT nIDHeaderSubTitle /* = 0 */,
                                     DWORD dwSize /* = sizeof */)
    : CPropertyPage(lpszTemplateName, nIDCaption, nIDHeaderTitle, nIDHeaderSubTitle, dwSize)
      , CommonDialogFunctions(this) {}


ISettingsPropPage::ISettingsPropPage(UINT nIDTemplate, UINT nIDCaption, UINT nIDHeaderTitle, UINT nIDHeaderSubTitle /* = 0 */, DWORD dwSize /* = sizeof */)
    : CPropertyPage(nIDTemplate, nIDCaption, nIDHeaderTitle, nIDHeaderSubTitle, dwSize)
      , CommonDialogFunctions(this) {}


ISettingsPropPage::ISettingsPropPage(LPCWSTR lpszTemplateName, UINT nIDCaption /* = 0 */, DWORD dwSize /* = sizeof */)
    : CPropertyPage(lpszTemplateName, nIDCaption, dwSize)
      , CommonDialogFunctions(this) {}


ISettingsPropPage::ISettingsPropPage(UINT nIDTemplate, UINT nIDCaption /* = 0 */, DWORD dwSize /* = sizeof */)
    : CPropertyPage(nIDTemplate, nIDCaption, dwSize)
      , CommonDialogFunctions(this) {}


ISettingsPropPage::~ISettingsPropPage() {}
