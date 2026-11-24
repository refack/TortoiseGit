module;
#include "stdafx.h"
export module FileDropEdit;


import tgit;
import DragDrop;
using namespace tgit;


// NOLINTBEGIN(*-pro-type-union-access,*-avoid-c-arrays)
/**
 * \ingroup Utils
 * helper class to turn a control into a file drop target
 */
export class CFileDropTarget : public CIDropTarget {
public:
    // NOLINTNEXTLINE(*-explicit-constructor)
    CFileDropTarget(const HWND& hTargetWnd) : CIDropTarget(hTargetWnd) {}


    //NOLINTNEXTLINE(*-convert-member-functions-to-static, *-function-cognitive-complexity)
    bool OnDrop(FORMATETC* pFmtEtc, STGMEDIUM& medium, DWORD* /*pdwEffect*/, POINTL /*pt*/) override {
        if (pFmtEtc->cfFormat == CF_TEXT && medium.tymed == TYMED_ISTREAM && medium.pstm) {
            constexpr int BUF_SIZE = 10000;
            auto buff = std::array<char, BUF_SIZE + 1>{};
            ULONG cbRead = 0;
            HRESULT hr = medium.pstm->Read(buff.data(), BUF_SIZE, &cbRead);
            if (SUCCEEDED(hr) && (cbRead > 0) && (cbRead < BUF_SIZE)) {
                buff[cbRead] = '\0';
                const LRESULT nLen = ::SendMessage(m_hTargetWnd, WM_GETTEXTLENGTH, 0, 0);
                ::SendMessage(m_hTargetWnd, EM_SETSEL, nLen, -1);
                const auto str = str::UTF8ToWString(std::string_view{buff.data(), size_t_cast(cbRead)});
                ::SendMessage(m_hTargetWnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(str.c_str()));
            } else {
                while ((hr == S_OK) && (cbRead > 0)) {
                    buff[cbRead] = '\0';
                    const LRESULT nLen = ::SendMessage(m_hTargetWnd, WM_GETTEXTLENGTH, 0, 0);
                    ::SendMessage(m_hTargetWnd, EM_SETSEL, nLen, -1);
                    const auto str = str::UTF8ToWString(std::string_view{buff.data(), size_t_cast(cbRead)});
                    ::SendMessage(m_hTargetWnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(str.c_str()));
                    cbRead = 0;
                    hr = medium.pstm->Read(buff.data(), BUF_SIZE, &cbRead);
                }
            }
        }

        if (pFmtEtc->cfFormat == CF_UNICODETEXT && medium.tymed == TYMED_ISTREAM && medium.pstm) {
            constexpr int BUF_SIZE = 10000;
            auto buff = std::make_unique<WCHAR[]>(BUF_SIZE + 1);
            ULONG cbRead = 0;
            HRESULT hr = medium.pstm->Read(buff.get(), BUF_SIZE, &cbRead);
            if (SUCCEEDED(hr) && (cbRead > 0) && (cbRead < BUF_SIZE)) {
                buff[cbRead] = '\0';
                const LRESULT nLen = ::SendMessage(m_hTargetWnd, WM_GETTEXTLENGTH, 0, 0);
                ::SendMessage(m_hTargetWnd, EM_SETSEL, nLen, -1);
                ::SendMessage(m_hTargetWnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(buff.get()));
            } else {
                while ((hr == S_OK) && (cbRead > 0)) {
                    buff[cbRead] = '\0';
                    const LRESULT nLen = ::SendMessage(m_hTargetWnd, WM_GETTEXTLENGTH, 0, 0);
                    ::SendMessage(m_hTargetWnd, EM_SETSEL, nLen, -1);
                    ::SendMessage(m_hTargetWnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(buff.get()));
                    cbRead = 0;
                    hr = medium.pstm->Read(buff.get(), BUF_SIZE, &cbRead);
                }
            }
        }

        if (pFmtEtc->cfFormat == CF_TEXT && medium.tymed == TYMED_HGLOBAL) {
            const auto* const pStr = static_cast<char*>(GlobalLock(medium.hGlobal));
            if (pStr) {
                const LRESULT nLen = ::SendMessage(m_hTargetWnd, WM_GETTEXTLENGTH, 0, 0);
                ::SendMessage(m_hTargetWnd, EM_SETSEL, nLen, -1);
                const std::wstring str = str::UTF8ToWString(str::cstr_range_s{pStr});
                ::SendMessage(m_hTargetWnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(str.c_str()));
            }
            GlobalUnlock(medium.hGlobal);
        }
        if (pFmtEtc->cfFormat == CF_UNICODETEXT && medium.tymed == TYMED_HGLOBAL) {
            const auto* const pStr = static_cast<WCHAR*>(GlobalLock(medium.hGlobal));
            if (pStr) {
                const LRESULT nLen = ::SendMessage(m_hTargetWnd, WM_GETTEXTLENGTH, 0, 0);
                ::SendMessage(m_hTargetWnd, EM_SETSEL, nLen, -1);
                ::SendMessage(m_hTargetWnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(pStr));
            }
            GlobalUnlock(medium.hGlobal);
        }
        if (pFmtEtc->cfFormat == CF_HDROP && medium.tymed == TYMED_HGLOBAL) {
            auto* const hDrop = static_cast<HDROP>(GlobalLock(medium.hGlobal));
            if (hDrop) {
                auto szFileName = std::array<wchar_t, MAX_PATH>{};

                const UINT cFiles = DragQueryFile(hDrop, 0xFFFFFFFF, nullptr, 0);
                for (UINT i = 0; i < cFiles; ++i) {
                    if (DragQueryFile(hDrop, i, std::ranges::data(szFileName), std::ranges::ssize(szFileName)))
                        ::SendMessage(m_hTargetWnd, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(szFileName.data()));
                }
                //DragFinish(hDrop); // base class calls ReleaseStgMedium
            }
            GlobalUnlock(medium.hGlobal);
        }
        return true; //let base free the medium
    }
};



/**
 * \ingroup Utils
 * Enhancement for a CEdit control which allows the edit control to have files
 * dropped onto it and fill in the path of that dropped file.
 */
export class CFileDropEdit : public CEdit {
public:
    DECLARE_DYNAMIC(CFileDropEdit)

    CFileDropEdit() = default;
    ~CFileDropEdit() override = default;

protected:
    DECLARE_MESSAGE_MAP()

    std::unique_ptr<CFileDropTarget> m_pDropTarget{};


    void PreSubclassWindow() override {
        m_pDropTarget = std::make_unique<CFileDropTarget>(m_hWnd);
        std::ignore = RegisterDragDrop(m_hWnd, m_pDropTarget.get());
        // create the supported formats:
        FORMATETC ftetc = {};
        ftetc.cfFormat = CF_TEXT;
        ftetc.dwAspect = DVASPECT_CONTENT;
        ftetc.lindex = -1;
        ftetc.tymed = TYMED_HGLOBAL;
        m_pDropTarget->AddSuportedFormat(ftetc);
        ftetc.cfFormat = CF_HDROP;
        m_pDropTarget->AddSuportedFormat(ftetc);

        CEdit::PreSubclassWindow();
    }
};



IMPLEMENT_DYNAMIC(CFileDropEdit, CEdit)


BEGIN_MESSAGE_MAP(CFileDropEdit, CEdit)
END_MESSAGE_MAP()

// NOLINTEND(*-pro-type-union-access,*-avoid-c-arrays)
