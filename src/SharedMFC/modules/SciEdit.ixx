module;
#include "stdafx.h"

// Needed for lexilla
// ReSharper disable once CppUnusedIncludeDirective
#include <scintilla/ILexer.h>
#include <lexilla/SciLexer.h>
#include <lexilla/Lexilla.h>
#include <scintilla/scintilla.h>
#include <spellcheck.h>

#include <tgitlib/ScintillaRegistration.h>
#include "Utils/LruCache.h"
#include "../../TortoiseUDiff/UDiffColors.h"


// NOLINTBEGIN(*-use-nodiscard)
// ReSharper disable CppExpressionWithoutSideEffects,CppHidingFunction,CppDefaultCaseNotHandledInSwitchStatement
export module SciEdit;
import ThemeAPI;
import tgit;
import DarkModeHelper;
import ProjectProperties;
import PersonalDictionary;
import grist;

export import Scintilla;

_COM_SMARTPTR_TYPEDEF(ISpellCheckerFactory, __uuidof(ISpellCheckerFactory));
_COM_SMARTPTR_TYPEDEF(ISpellChecker, __uuidof(ISpellChecker));
_COM_SMARTPTR_TYPEDEF(IEnumSpellingError, __uuidof(IEnumSpellingError));
_COM_SMARTPTR_TYPEDEF(ISpellingError, __uuidof(ISpellingError));


export enum AUTOCOMPLETE_MODE: byte {
	AUTOCOMPLETE_SPELLING = 0,
	AUTOCOMPLETE_FILENAME = 1,
	AUTOCOMPLETE_PROGRAMCODE = 2,
	AUTOCOMPLETE_SNIPPET = 3,
};

//forward declaration
export class CSciEdit;

/**
 * \ingroup Utils
 * This class acts as an interface so that CSciEdit can call these methods
 * on other objects which implement this interface.
 * Classes implementing this interface must call RegisterContextMenuHandler()
 * in CSciEdit to register themselves.
 */
export class CSciEditContextMenuInterface
{
protected:
	~CSciEditContextMenuInterface() = default;

public:
	/**
	 * When the handler is called with this method, it can add entries
	 * to the \a mPopup context menu itself. The \a nCmd param is the command
	 * ID number the handler must use for its commands. For every added command,
	 * the handler is responsible to increment the \a nCmd param by one.
	 */
	virtual void		InsertMenuItems(CMenu& mPopup, int& nCmd);

	/**
	 * The handler is called when the user clicks on any context menu entry
	 * which isn't handled by CSciEdit itself. That means the handler might
	 * be called for entries it hasn't added itself!
	 * \remark the handler should return \a true if it handled the call, otherwise
	 * it should return \a false
	 */
	virtual bool		HandleMenuItemClick(int cmd, CSciEdit * pSciEdit);

	virtual void		HandleSnippet(int type, const CString &text, CSciEdit *pSciEdit);
};

/**
 * \ingroup Utils
 * Encapsulates the Scintilla edit control. Usable as a replacement for the
 * MFC CEdit control, but not a drop-in replacement!
 * Also provides additional features like spell checking, auto completion, ...
 */
export class CSciEdit : public CWnd
{
public:

	DECLARE_DYNAMIC(CSciEdit)

	CSciEdit();
	~CSciEdit() override;

	void				SetAStyle(int style, COLORREF fore, COLORREF back = ::GetSysColor(COLOR_WINDOW), int size = -1, const char* face = nullptr) const;
	/**
	 * Set style and Scintilla configuration for read-only patch views
	 */
	void SetUDiffStyle();

	/**
	 * Initialize the scintilla control. Must be called prior to any other
	 * method!
	 */
	void		Init(const ProjectProperties& props);
	/** Initialize the scintilla control.
	 * lLanguage for initialiring spell checker: 0 = auto-detect language, -1 disable, or language code
	 */
	void		Init(LONG lLanguage = 0);
	void		SetIcon(const std::map<int, UINT> &icons) const;
	/**
	 * Execute a scintilla command, e.g. Scintilla::Message::GetLine.
	 */
	LRESULT		Call(Scintilla::Message message, WPARAM wParam = 0, LPARAM lParam = 0) const;
	LRESULT		Call(UINT message, WPARAM wParam = 0, LPARAM lParam = 0) const
	{return Call(static_cast<Scintilla::Message>(message), wParam, lParam);}
	/**
	 * The specified text is written to the scintilla control.
	 */
	void		SetText(const CString& sText);
	/**
	 * The specified text is inserted at the cursor position. If a text is
	 * selected, that text is replaced.
	 * \param sText test to insert
	 * \param bNewLine if set to true, a newline is appended.
	 */
	void		InsertText(const CString& sText, bool bNewLine = false);
	/**
	 * Retrieves the text in the scintilla control.
	 */
	CString		GetText() const;
	/**
	 * Sets the font for the control.
	 */
	void		SetFont(CString sFontName, int iFontSizeInPoints) const;
	/**
	 * Adds a list of words for use in auto completion.
	 */
	void		SetAutoCompletionList(std::map<CString, int>&& list, wchar_t separator = ';', wchar_t typeSeparator = '?');
	/**
	 * Returns the word located under the cursor.
	 */
	CString		GetWordUnderCursor(bool bSelectWord = false, bool allchars = false) const;

	void		RegisterContextMenuHandler(CSciEditContextMenuInterface * object) {m_arContextHandlers.Add(object);}
	void		ClearContextMenuHandlers() { m_arContextHandlers.RemoveAll(); }

	CStringA	StringForControl(const CString& text) const;
	CString		StringFromControl(const CStringA& text) const;
	int			LoadFromFile(const CString& filename, UINT errorMsgId);
	void		RestyleBugIDs() const;
	BOOL		EnableWindow(BOOL bEnable = TRUE);
	void		SetReadOnly(bool bReadOnly);
	void		ClearUndoBuffer() const;
	bool		m_bNoAutomaticStyling = false;

private:
	LRESULT		m_DirectFunction = 0;
	LRESULT		m_DirectPointer = 0;
	std::map<CString, int> m_autolist;
	wchar_t		m_separator = '\0';
	wchar_t		m_typeSeparator = '\x01';
	CStringA	m_sCommand;
	CStringA	m_sBugID;
	CString		m_sUrl;
	CArray<CSciEditContextMenuInterface *, CSciEditContextMenuInterface *> m_arContextHandlers;
	CPersonalDictionary m_personalDict;
	bool		m_bUDiffmode = false;
	bool		m_bDoStyle = false;
	int			m_nAutoCompleteMinChars = 3;
	LruCache<std::wstring, BOOL> m_SpellingCache{2000};
	bool		m_blockModifiedHandler = false;
	bool		m_bReadOnly = false;
	int			m_themeCallbackId = 0;

protected:
	BOOL OnChildNotify(UINT message, WPARAM wParam, LPARAM lParam, LRESULT* pLResult) override;
	BOOL PreTranslateMessage(MSG* pMsg) override;
	ULONG GetGestureStatus(CPoint ptTouch) override;
	void		CheckSpelling(Sci_Position startpos, Sci_Position endpos);
	void		SuggestSpellingAlternatives() const;
	void		DoAutoCompletion(Sci_Position nMinPrefixLength);
	ISpellCheckerFactoryPtr m_spellCheckerFactory;
	ISpellCheckerPtr m_SpellChecker;
	BOOL		MarkEnteredBugID(Sci_Position startstylepos, Sci_Position endstylepos) const;
	bool		StyleEnteredText(Sci_Position startstylepos, Sci_Position endstylepos) const;
	void		StyleURLs(Sci_Position startstylepos, Sci_Position endstylepos) const;
	bool		WrapLines(Sci_Position startpos, Sci_Position endpos) const;
	void		SetColors(bool recolorize) const;
	BOOL		IsMisspelled(const CString& sWord);
	BOOL		CheckWordSpelling(const CString& sWord) const;
	int			GetStyleAt(const Sci_Position pos) const { return static_cast<int>(Call(Scintilla::Message::GetStyleAt, pos)) & 0x1f; } // NOLINT(*-signed-bitwise)

	static void SetWindowStylesForAutocompletionPopup();
	static BOOL CALLBACK AdjustThemeProc(HWND hwnd, LPARAM lParam);

	virtual afx_msg void OnKeyDown(UINT nChar, UINT nRepCnt, UINT nFlags);
	afx_msg void OnContextMenu(CWnd* /*pWnd*/, CPoint /*point*/);
	afx_msg void OnSysColorChange();
	DECLARE_MESSAGE_MAP()
};


void CSciEditContextMenuInterface::InsertMenuItems(CMenu&, int&) {}
bool CSciEditContextMenuInterface::HandleMenuItemClick(int, CSciEdit*) { return false; }
void CSciEditContextMenuInterface::HandleSnippet(int, const CString&, CSciEdit*) {}






#define STYLE_ISSUEBOLD			11
#define STYLE_ISSUEBOLDITALIC	12
#define STYLE_BOLD				14
#define STYLE_ITALIC			15
#define STYLE_UNDERLINED		16
#define STYLE_URL				17
#define INDIC_MISSPELLED		18

#define STYLE_MASK 0x1f

#define SCI_ADDWORD			2000

IMPLEMENT_DYNAMIC(CSciEdit, CWnd)


CSciEdit::CSciEdit() {
	// Scintilla is linked statically, so nothing registers its window class for
	// us the way SciLexer_tgit.dll's DllMain used to. This constructor runs while
	// the owning dialog is being constructed, i.e. before its template creates
	// the CONTROL "Scintilla" - which is the same moment the LoadLibrary here
	// used to happen, so the ordering is unchanged.
	EnsureScintillaRegistered(AfxGetInstanceHandle());
}


CSciEdit::~CSciEdit() {
	CTheme::Instance().RemoveRegisteredCallback(m_themeCallbackId);
	std::ignore = m_personalDict.Save();
}


static std::unique_ptr<UINT[]> Icon2Image(const HICON hIcon) {
	if (hIcon == nullptr)
		return nullptr;

	ICONINFO iconInfo;
	if (!GetIconInfo(hIcon, &iconInfo))
		return nullptr;
	SCOPE_EXIT {
		DeleteObject(iconInfo.hbmColor);
		DeleteObject(iconInfo.hbmMask);
	};

	BITMAP bm;
	if (!GetObject(iconInfo.hbmColor, sizeof(BITMAP), &bm))
		return nullptr;

	const int width = bm.bmWidth;
	const int height = bm.bmHeight;
	const int bytesPerScanLine = (width * 3 + 3) & 0xFFFFFFFC;
	const int size = bytesPerScanLine * height;
	BITMAPINFO infoheader;
	infoheader.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	infoheader.bmiHeader.biWidth = width;
	infoheader.bmiHeader.biHeight = height;
	infoheader.bmiHeader.biPlanes = 1;
	infoheader.bmiHeader.biBitCount = 24;
	infoheader.bmiHeader.biCompression = BI_RGB;
	infoheader.bmiHeader.biSizeImage = size;

	const auto ptrb = std::make_unique<BYTE[]>(size * 2 + height * width * 4);
	const LPBYTE pixelsIconRGB = ptrb.get();
	const LPBYTE alphaPixels = pixelsIconRGB + size;
	const HDC hDC = CreateCompatibleDC(nullptr);
	SCOPE_EXIT { DeleteDC(hDC); };
	const auto hBmpOld = static_cast<HBITMAP>(SelectObject(hDC, iconInfo.hbmColor));
	if (!GetDIBits(hDC, iconInfo.hbmColor, 0, height, pixelsIconRGB, &infoheader, DIB_RGB_COLORS))
		return nullptr;

	SelectObject(hDC, hBmpOld);
	if (!GetDIBits(hDC, iconInfo.hbmMask, 0, height, alphaPixels, &infoheader, DIB_RGB_COLORS))
		return nullptr;

	auto imagePixels = std::make_unique<UINT[]>(height * width);
	const int lsSrc = width * 3;
	const int vsDest = height - 1;
	for (int y = 0; y < height; y++) {
		const int linePosSrc = (vsDest - y) * lsSrc;
		const int linePosDest = y * width;
		for (int x = 0; x < width; x++) {
			const int currentDestPos = linePosDest + x;
			const int currentSrcPos = linePosSrc + x * 3;
			imagePixels[currentDestPos] = ((static_cast<UINT>(
				(
					((pixelsIconRGB[currentSrcPos + 2] /*Red*/)
						| (pixelsIconRGB[currentSrcPos + 1] << 8 /*Green*/))
					| pixelsIconRGB[currentSrcPos] << 16 /*Blue*/
				)
				| ((alphaPixels[currentSrcPos] ? 0 : 0xff) << 24))) & 0xffffffff);
		}
	}
	return imagePixels;
}


void CSciEdit::SetColors(const bool recolorize) const {
	if (CTheme::Instance().IsDarkTheme()) {
		SetClassLongPtr(GetSafeHwnd(), GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(GetStockObject(BLACK_BRUSH)));
		Call(SCI_STYLESETFORE, STYLE_DEFAULT, !IsWindowEnabled() ? ::CTheme::darkDisabledTextColor : CTheme::darkTextColor);
		Call(SCI_STYLESETBACK, STYLE_DEFAULT, !IsWindowEnabled() ? ::GetSysColor(COLOR_BTNFACE) : CTheme::darkBkColor);
		Call(SCI_SETCARETFORE, CTheme::darkTextColor);

		Call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_LIST, RGB(187, 187, 187));
		Call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_LIST_BACK, RGB(15, 15, 15));
		Call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_LIST_SELECTED, RGB(187, 187, 187));
		Call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_LIST_SELECTED_BACK, RGB(80, 80, 80));
	} else {
		SetClassLongPtr(GetSafeHwnd(), GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(GetSysColorBrush(COLOR_3DFACE)));
		Call(SCI_STYLESETFORE, STYLE_DEFAULT, ::GetSysColor(!IsWindowEnabled() ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
		Call(SCI_STYLESETBACK, STYLE_DEFAULT, ::GetSysColor(!IsWindowEnabled() ? COLOR_BTNFACE : COLOR_WINDOW));
		Call(SCI_SETCARETFORE, ::GetSysColor(COLOR_WINDOWTEXT));

		Call(SCI_RESETELEMENTCOLOUR, SC_ELEMENT_LIST);
		Call(SCI_RESETELEMENTCOLOUR, SC_ELEMENT_LIST_BACK);
		Call(SCI_RESETELEMENTCOLOUR, SC_ELEMENT_LIST_SELECTED);
		Call(SCI_RESETELEMENTCOLOUR, SC_ELEMENT_LIST_SELECTED_BACK);
	}
	Call(SCI_SETSELFORE, TRUE, CTheme::Instance().GetThemeColor(::GetSysColor(COLOR_HIGHLIGHTTEXT)));
	Call(SCI_SETSELBACK, TRUE, CTheme::Instance().GetThemeColor(::GetSysColor(COLOR_HIGHLIGHT)));

	if (!m_bNoAutomaticStyling) {
		Call(SCI_STYLECLEARALL);

		const LPARAM color = ::GetSysColor(COLOR_HOTLIGHT);
		// set the styles for the bug ID strings
		Call(SCI_STYLESETBOLD, STYLE_ISSUEBOLD, TRUE);
		Call(SCI_STYLESETFORE, STYLE_ISSUEBOLD, color);
		Call(SCI_STYLESETBOLD, STYLE_ISSUEBOLDITALIC, TRUE);
		Call(SCI_STYLESETITALIC, STYLE_ISSUEBOLDITALIC, TRUE);
		Call(SCI_STYLESETFORE, STYLE_ISSUEBOLDITALIC, color);
		Call(SCI_STYLESETHOTSPOT, STYLE_ISSUEBOLDITALIC, TRUE);

		// set the formatted text styles
		Call(SCI_STYLESETBOLD, STYLE_BOLD, TRUE);
		Call(SCI_STYLESETITALIC, STYLE_ITALIC, TRUE);
		Call(SCI_STYLESETUNDERLINE, STYLE_UNDERLINED, TRUE);

		// set the style for URLs
		Call(SCI_STYLESETFORE, STYLE_URL, color);
		Call(SCI_STYLESETHOTSPOT, STYLE_URL, TRUE);

		Call(SCI_SETHOTSPOTACTIVEUNDERLINE, TRUE);
	}

	if (recolorize)
		Call(SCI_COLOURISE, 0, -1);
}


void CSciEdit::Init(const LONG lLanguage) {
	//Setup the direct access data
	m_DirectFunction = SendMessage(static_cast<UINT>(Scintilla::Message::GetDirectFunction), 0, 0);
	m_DirectPointer = SendMessage(static_cast<UINT>(Scintilla::Message::GetDirectPointer), 0, 0);
	Call(SCI_SETMARGINWIDTHN, 1, 0);
	Call(SCI_SETUSETABS, 0); //pressing TAB inserts spaces
	Call(SCI_SETWRAPVISUALFLAGS, SC_WRAPVISUALFLAG_END);
	Call(SCI_AUTOCSETIGNORECASE, 1);
	Call(SCI_SETILEXER, 0, reinterpret_cast<sptr_t>(nullptr));
	Call(SCI_SETCODEPAGE, SC_CP_UTF8);
	Call(SCI_AUTOCSETFILLUPS,
	     0,
	     reinterpret_cast<LPARAM>(CUnicodeUtils::StdGetUTF8(
		     static_cast<const std::wstring&>(CRegStdString(L"Software\\TortoiseGit\\ScintillaACFillups", L"\t"))).c_str()));
	Call(SCI_AUTOCSETMAXWIDTH, 0);
	//Set the default windows colors for edit controls
	SetColors(false);
	Call(SCI_SETMODEVENTMASK, SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT | SC_PERFORMED_UNDO | SC_PERFORMED_REDO);
	Call(SCI_INDICSETSTYLE, INDIC_MISSPELLED, INDIC_SQUIGGLE);
	Call(SCI_INDICSETFORE, INDIC_MISSPELLED, RGB(255, 0, 0));
	CStringA sWordChars;
	CStringA sWhiteSpace;
	for (int i = 0; i < 255; ++i) {
		if (i == '\r' || i == '\n')
			// ReSharper disable once CppRedundantControlFlowJump
			continue;
		else if (i < 0x20 || i == ' ')
			sWhiteSpace += static_cast<char>(i);
		else if (isalnum(i) || i == '\'' || i == '_' || i == '-')
			sWordChars += static_cast<char>(i);
	}
	Call(SCI_SETWORDCHARS, 0, reinterpret_cast<LPARAM>(static_cast<LPCSTR>(sWordChars)));
	Call(SCI_SETWHITESPACECHARS, 0, reinterpret_cast<LPARAM>(static_cast<LPCSTR>(sWhiteSpace)));
	m_bDoStyle = static_cast<DWORD>(CRegStdDWORD(L"Software\\TortoiseGit\\StyleCommitMessages", TRUE)) == TRUE;
	m_nAutoCompleteMinChars = static_cast<int>(CRegStdDWORD(L"Software\\TortoiseGit\\AutoCompleteMinChars", 3));
	// Spell checking is Windows' own ISpellChecker. TortoiseGit no longer carries a
	// checker or dictionaries of its own: Windows knows which languages the user has
	// installed, and for a language it has no checker for there is nothing useful we
	// could have shipped instead.
	if (lLanguage >= 0 && static_cast<DWORD>(CRegStdDWORD(L"Software\\TortoiseGit\\Spellchecker", TRUE)) == TRUE) {
		// if a specific language is requested, then use that
		long langId = lLanguage > 0 ? lLanguage : GetUserDefaultLCID();

		BOOL supported = FALSE;
		HRESULT hr = CoCreateInstance(__uuidof(SpellCheckerFactory), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_spellCheckerFactory));
		if (SUCCEEDED(hr)) {
			wchar_t localename[LOCALE_NAME_MAX_LENGTH] = {};
			do {
				LCIDToLocaleName(langId, localename, _countof(localename), 0);
				supported = FALSE;
				hr = m_spellCheckerFactory->IsSupported(localename, &supported);
				if (supported) {
					hr = m_spellCheckerFactory->CreateSpellChecker(localename, &m_SpellChecker);
					if (SUCCEEDED(hr)) {
						m_personalDict.Init(langId);
						break;
					}
				}
				// Walk down the sublanguages first (en-CA -> en), then try US English
				// once as a last resort: commit messages are conventionally English
				// whatever the user's Windows locale is, and that is also what the
				// installer used to guarantee by always adding the en_US dictionary.
				DWORD lid = SUBLANGID(langId);
				--lid;
				if (lid > 0)
					langId = MAKELANGID(PRIMARYLANGID(langId), lid);
				else if (langId == 1033)
					langId = 0;
				else
					langId = 1033;
			}
			while (langId && (!supported || FAILED(hr)));
		}
	}

	Call(SCI_SETEDGEMODE, EDGE_NONE);
	Call(SCI_SETWRAPMODE, SC_WRAP_WORD);
	Call(SCI_ASSIGNCMDKEY, SCK_END, SCI_LINEENDWRAP);
	Call(SCI_ASSIGNCMDKEY, SCK_END + (SCMOD_SHIFT << 16), SCI_LINEENDWRAPEXTEND);
	Call(SCI_ASSIGNCMDKEY, SCK_HOME, SCI_HOMEWRAP);
	Call(SCI_ASSIGNCMDKEY, SCK_HOME + (SCMOD_SHIFT << 16), SCI_HOMEWRAPEXTEND);
	if (CRegStdDWORD(L"Software\\TortoiseGit\\ScintillaDirect2D", FALSE) != FALSE) {
		// set font quality for the popup window, since that window does not use D2D
		Call(SCI_SETFONTQUALITY, SC_EFF_QUALITY_LCD_OPTIMIZED);
		// now enable D2D
		Call(SCI_SETTECHNOLOGY, SC_TECHNOLOGY_DIRECTWRITERETAIN);
		Call(SCI_SETBUFFEREDDRAW, 0);
	}
	m_themeCallbackId = CTheme::Instance().RegisterThemeChangeCallback([this] { OnSysColorChange(); });
}


void CSciEdit::Init(const ProjectProperties& props) {
	Init(props.lProjectLanguage);
	m_sCommand = CUnicodeUtils::GetUTF8<CStringA>(props.GetCheckRe());
	m_sBugID = CUnicodeUtils::GetUTF8<CStringA>(props.GetBugIDRe());
	m_sUrl = props.sUrl;

	Call(SCI_SETMOUSEDWELLTIME, 333);

	if (props.nLogWidthMarker) {
		Call(SCI_SETWRAPMODE, SC_WRAP_NONE);
		Call(SCI_SETEDGEMODE, EDGE_LINE);
		Call(SCI_SETEDGECOLUMN, props.nLogWidthMarker);
		Call(SCI_SETSCROLLWIDTHTRACKING, TRUE);
		Call(SCI_SETSCROLLWIDTH, 1);
	} else {
		Call(SCI_SETEDGEMODE, EDGE_NONE);
		Call(SCI_SETWRAPMODE, SC_WRAP_WORD);
	}
}


void CSciEdit::SetIcon(const std::map<int, UINT>& icons) const {
	const int iconWidth = GetSystemMetrics(SM_CXSMICON);
	const int iconHeight = GetSystemMetrics(SM_CYSMICON);
	Call(SCI_RGBAIMAGESETWIDTH, iconWidth);
	Call(SCI_RGBAIMAGESETHEIGHT, iconHeight);
	for (const auto [fst, snd] : icons) {
		CAutoIcon hIcon = wil::LoadIconEx(AfxGetInstanceHandle(), MAKEINTRESOURCE(snd), iconWidth, iconHeight);
		auto bytes = Icon2Image(hIcon);
		Call(SCI_REGISTERRGBAIMAGE, fst, reinterpret_cast<LPARAM>(bytes.get()));
	}
}


LRESULT CSciEdit::Call(const Scintilla::Message message, const WPARAM wParam, const LPARAM lParam) const {
	ASSERT(::IsWindow(m_hWnd)); //Window must be valid
	ASSERT(m_DirectFunction); //Direct function must be valid
	return reinterpret_cast<SciFnDirect>(m_DirectFunction)(m_DirectPointer, static_cast<unsigned int>(message), wParam, lParam);
}


CString CSciEdit::StringFromControl(const CStringA& text) const {
	CString sText;
	const int codepage = static_cast<int>(Call(Scintilla::Message::GetCodePage));
	const int reslen = MultiByteToWideChar(codepage, 0, text, text.GetLength(), nullptr, 0);
	MultiByteToWideChar(codepage, 0, text, text.GetLength(), sText.GetBuffer(reslen + 1), reslen + 1);
	sText.ReleaseBuffer(reslen);
	return sText;
}


CStringA CSciEdit::StringForControl(const CString& text) const {
	CStringA sTextA;
	const int codepage = static_cast<int>(SendMessage(static_cast<UINT>(Scintilla::Message::GetCodePage)));
	const int reslen = WideCharToMultiByte(codepage, 0, text, text.GetLength(), nullptr, 0, nullptr, nullptr);
	WideCharToMultiByte(codepage, 0, text, text.GetLength(), sTextA.GetBuffer(reslen), reslen, nullptr, nullptr);
	sTextA.ReleaseBuffer(reslen);
	ATLTRACE("string length %d\n", sTextA.GetLength());
	return sTextA;
}


void CSciEdit::SetText(const CString& sText) {
	const auto readonly = m_bReadOnly;
	SCOPE_EXIT { SetReadOnly(readonly); };
	SetReadOnly(false);

	const CStringA sTextA = StringForControl(sText);
	Call(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(static_cast<LPCSTR>(sTextA)));

	if (Call(Scintilla::Message::GetScrollWidthTracking) != 0)
		Call(SCI_SETSCROLLWIDTH, 1);

	// Scintilla seems to have problems with strings that
	// aren't terminated by a newline char. Once that char
	// is there, it can be removed without problems.
	// So we add here a newline, then remove it again.
	Call(SCI_DOCUMENTEND);
	Call(SCI_NEWLINE);
	Call(SCI_DELETEBACK);
}


void CSciEdit::InsertText(const CString& sText, const bool bNewLine) {
	const auto readonly = m_bReadOnly;
	SCOPE_EXIT { SetReadOnly(readonly); };
	SetReadOnly(false);

	const CStringA sTextA = StringForControl(sText);
	Call(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(static_cast<LPCSTR>(sTextA)));
	if (bNewLine)
		Call(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>("\n"));
}


CString CSciEdit::GetText() const {
	const auto len = static_cast<int>(Call(Scintilla::Message::GetText, 0, 0));
	CStringA sTextA;
	Call(Scintilla::Message::GetText, len + 1, reinterpret_cast<LPARAM>(static_cast<LPCSTR>(CStrBufA(sTextA, len, 0))));
	return StringFromControl(sTextA);
}


CString CSciEdit::GetWordUnderCursor(const bool bSelectWord, const bool allchars) const {
	Sci_TextRange textrange;
	const auto pos = Call(Scintilla::Message::GetCurrentPos);
	textrange.chrg.cpMin = static_cast<int>(Call(SCI_WORDSTARTPOSITION, pos, TRUE));
	if ((pos == textrange.chrg.cpMin) || (textrange.chrg.cpMin < 0))
		return CString();
	textrange.chrg.cpMax = static_cast<int>(Call(SCI_WORDENDPOSITION, textrange.chrg.cpMin, TRUE));

	CStringA textbuffer;
	textrange.lpstrText = textbuffer.GetBuffer(textrange.chrg.cpMax - textrange.chrg.cpMin);
	Call(Scintilla::Message::GetTextRange, 0, reinterpret_cast<LPARAM>(&textrange));
	textbuffer.ReleaseBufferSetLength(textrange.chrg.cpMax - textrange.chrg.cpMin);
	CString sRet = StringFromControl(textbuffer);
	if (m_bDoStyle && !allchars) {
		for (const auto styleindicator : { '*', '_', '^' }) {
			if (sRet.IsEmpty())
				break;
			if (sRet[sRet.GetLength() - 1] == styleindicator) {
				--textrange.chrg.cpMax;
				sRet.Truncate(sRet.GetLength() - 1);
			}
			if (sRet.IsEmpty())
				break;
			if (sRet[0] == styleindicator) {
				++textrange.chrg.cpMin;
				sRet = sRet.Right(sRet.GetLength() - 1);
			}
		}
	}
	if (bSelectWord)
		Call(SCI_SETSEL, textrange.chrg.cpMin, textrange.chrg.cpMax);
	return sRet;
}


void CSciEdit::SetFont(CString sFontName, const int iFontSizeInPoints) const {
	static const LPARAM color = GetSysColor(COLOR_HOTLIGHT);

	Call(SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<LPARAM>(CUnicodeUtils::GetUTF8<CStringA>(sFontName).GetBuffer()));
	Call(SCI_STYLESETSIZE, STYLE_DEFAULT, iFontSizeInPoints);
	Call(SCI_STYLECLEARALL);

	// set the styles for the bug ID strings
	Call(SCI_STYLESETBOLD, STYLE_ISSUEBOLD, TRUE);
	Call(SCI_STYLESETFORE, STYLE_ISSUEBOLD, color);
	Call(SCI_STYLESETBOLD, STYLE_ISSUEBOLDITALIC, TRUE);
	Call(SCI_STYLESETITALIC, STYLE_ISSUEBOLDITALIC, TRUE);
	Call(SCI_STYLESETFORE, STYLE_ISSUEBOLDITALIC, color);
	Call(SCI_STYLESETHOTSPOT, STYLE_ISSUEBOLDITALIC, TRUE);

	// set the formatted text styles
	Call(SCI_STYLESETBOLD, STYLE_BOLD, TRUE);
	Call(SCI_STYLESETITALIC, STYLE_ITALIC, TRUE);
	Call(SCI_STYLESETUNDERLINE, STYLE_UNDERLINED, TRUE);

	// set the style for URLs
	Call(SCI_STYLESETFORE, STYLE_URL, color);
	Call(SCI_STYLESETHOTSPOT, STYLE_URL, TRUE);

	Call(SCI_SETHOTSPOTACTIVEUNDERLINE, TRUE);
}


void CSciEdit::SetAutoCompletionList(std::map<CString, int>&& list, const wchar_t separator, const wchar_t typeSeparator) {
	//copy the auto completion list.

	//SK: instead of creating a copy of that list, we could accept a pointer
	//to the list and use that instead. But then the caller would have to make
	//sure that the list persists over the lifetime of the control!
	m_autolist.clear();
	m_autolist = std::move(list);
	m_separator = separator;
	m_typeSeparator = typeSeparator;
}


// Helper for CSciEdit::IsMisspelled()
// Returns TRUE if sWord has spelling errors.
BOOL CSciEdit::CheckWordSpelling(const CString& sWord) const {
	if (m_SpellChecker) {
		IEnumSpellingErrorPtr enumSpellingError = nullptr;
		if (SUCCEEDED(m_SpellChecker->Check(sWord, &enumSpellingError))) {
			ISpellingErrorPtr spellingError = nullptr;
			if (enumSpellingError->Next(&spellingError) == S_OK) {
				CORRECTIVE_ACTION action = CORRECTIVE_ACTION_NONE;
				std::ignore = spellingError->get_CorrectiveAction(&action);
				if (action != CORRECTIVE_ACTION_NONE)
					return TRUE;
			}
		}
	}

	return FALSE;
}


BOOL CSciEdit::IsMisspelled(const CString& sWord) {
	// words starting with a digit are treated as correctly spelled
	if (_istdigit(sWord.GetAt(0)))
		return FALSE;
	// words in the personal dictionary are correct too
	if (m_personalDict.FindWord(tgit::str::StringView(sWord)))
		return FALSE;

	// Check spell checking cache first.
	const BOOL* cacheResult = m_SpellingCache.try_get(std::wstring(sWord, sWord.GetLength()));
	if (cacheResult)
		return *cacheResult;

	// now we actually check the spelling...
	BOOL misspelled = CheckWordSpelling(sWord);
	if (misspelled) {
		// the word is marked as misspelled, we now check whether the word
		// is maybe a composite identifier
		// a composite identifier consists of multiple words, with each word
		// separated by a change in lower to uppercase letters
		misspelled = FALSE;
		if (sWord.GetLength() > 1) {
			int wordstart = 0;
			int wordend = 1;
			while (wordend < sWord.GetLength()) {
				while ((wordend < sWord.GetLength()) && (!_istupper(sWord[wordend])))
					wordend++;
				if ((wordstart == 0) && (wordend == sWord.GetLength())) {
					// words in the auto list are also assumed correctly spelled
					if (m_autolist.contains(sWord))
						misspelled = FALSE;
					else
						misspelled = TRUE;
					break;
				}
				CString token(sWord.Mid(wordstart, wordend - wordstart));
				if (token.GetLength() > 2 && CheckWordSpelling(token)) {
					misspelled = TRUE;
					break;
				}
				wordstart = wordend;
				wordend++;
			}
		}
	}

	// Update cache.
	m_SpellingCache.insert_or_assign(std::wstring(sWord, sWord.GetLength()), misspelled);
	return misspelled;
}


void CSciEdit::CheckSpelling(const Sci_Position startpos, const Sci_Position endpos) {
	if (m_bReadOnly)
		return;

	if (!m_SpellChecker)
		return;

	Sci_TextRange textrange;
	textrange.chrg.cpMin = static_cast<Sci_PositionCR>(startpos);
	textrange.chrg.cpMax = textrange.chrg.cpMin;
	auto lastpos = endpos;
	const auto docLength = Call(Scintilla::Message::GetLength);
	if (lastpos < 0)
		lastpos = docLength;
	Call(SCI_SETINDICATORCURRENT, INDIC_MISSPELLED);
	while (textrange.chrg.cpMax < lastpos) {
		textrange.chrg.cpMin = static_cast<int>(Call(SCI_WORDSTARTPOSITION, textrange.chrg.cpMax + 1, TRUE));
		if (textrange.chrg.cpMin < textrange.chrg.cpMax)
			break;
		textrange.chrg.cpMax = static_cast<int>(Call(SCI_WORDENDPOSITION, textrange.chrg.cpMin, TRUE));
		if (textrange.chrg.cpMin == textrange.chrg.cpMax) {
			textrange.chrg.cpMax++;
			// since Scintilla squiggles to the end of the text even if told to stop one char before it,
			// we have to clear here the squiggly lines to the end.
			if (textrange.chrg.cpMin)
				Call(SCI_INDICATORCLEARRANGE, textrange.chrg.cpMin - 1, textrange.chrg.cpMax - textrange.chrg.cpMin + 1);
			continue;
		}
		ATLASSERT(textrange.chrg.cpMax >= textrange.chrg.cpMin);
		auto textbuffer = std::make_unique<char[]>(textrange.chrg.cpMax - textrange.chrg.cpMin + 2);
		textrange.lpstrText = textbuffer.get();
		if (textrange.chrg.cpMax > docLength)
			textrange.chrg.cpMax = static_cast<Sci_PositionCR>(docLength);
		Call(Scintilla::Message::GetTextRange, 0, reinterpret_cast<LPARAM>(&textrange));
		if (textrange.chrg.cpMax < docLength && Call(Scintilla::Message::GetCharAt, textrange.chrg.cpMax) == '.') {
			// Try to ignore file names from the auto list.
			// Do do this, for each word ending with '.' we extract next word and check
			// whether the combined string is present in auto list.
			Sci_TextRange twoWords;
			twoWords.chrg.cpMin = textrange.chrg.cpMin;
			twoWords.chrg.cpMax = static_cast<int>(Call(SCI_WORDENDPOSITION, textrange.chrg.cpMax + 1, TRUE));
			CStringA twoWordsBuffer;
			twoWords.lpstrText = twoWordsBuffer.GetBuffer(twoWords.chrg.cpMax - twoWords.chrg.cpMin);
			Call(Scintilla::Message::GetTextRange, 0, reinterpret_cast<LPARAM>(&twoWords));
			twoWordsBuffer.ReleaseBufferSetLength(twoWords.chrg.cpMax - twoWords.chrg.cpMin);
			CString sWord = StringFromControl(twoWords.lpstrText);
			if (m_autolist.contains(sWord)) {
				//mark word as correct (remove the squiggle line)
				Call(SCI_INDICATORCLEARRANGE, twoWords.chrg.cpMin, twoWords.chrg.cpMax - twoWords.chrg.cpMin);
				textrange.chrg.cpMax = twoWords.chrg.cpMax;
				continue;
			}
		}
		if (textrange.lpstrText[0]) {
			CString sWord = StringFromControl(textrange.lpstrText);
			if ((GetStyleAt(textrange.chrg.cpMin) != STYLE_URL) && IsMisspelled(sWord)) {
				//mark word as misspelled
				Call(SCI_INDICATORFILLRANGE, textrange.chrg.cpMin, textrange.chrg.cpMax - textrange.chrg.cpMin);
			} else {
				//mark word as correct (remove the squiggle line)
				Call(SCI_INDICATORCLEARRANGE, textrange.chrg.cpMin, textrange.chrg.cpMax - textrange.chrg.cpMin);
				Call(SCI_INDICATORCLEARRANGE, textrange.chrg.cpMin, textrange.chrg.cpMax - textrange.chrg.cpMin + 1);
			}
		}
	}
}


void CSciEdit::SuggestSpellingAlternatives() const {
	if (!m_SpellChecker)
		return;
	const CString word = GetWordUnderCursor(true);
	Call(SCI_SETCURRENTPOS, Call(SCI_WORDSTARTPOSITION, Call(Scintilla::Message::GetCurrentPos), TRUE));
	if (word.IsEmpty())
		return;

	CString suggestions;
	if (m_SpellChecker) {
		IEnumStringPtr enumSpellingSuggestions = nullptr;
		if (SUCCEEDED(m_SpellChecker->Suggest(word, &enumSpellingSuggestions))) {
			LPOLESTR string = nullptr;
			while (enumSpellingSuggestions->Next(1, &string, nullptr) == S_OK) {
				suggestions.AppendFormat(L"%s%c%d%c", CString(string), m_typeSeparator, AUTOCOMPLETE_SPELLING, m_separator);
				CoTaskMemFree(string);
			}
		}
	}

	suggestions.TrimRight(m_separator);
	if (suggestions.IsEmpty())
		return;
	Call(SCI_AUTOCSETSEPARATOR, CStringA(m_separator).GetAt(0));
	Call(SCI_AUTOCSETTYPESEPARATOR, m_typeSeparator);
	Call(SCI_AUTOCSETDROPRESTOFWORD, 1);
	Call(SCI_AUTOCSHOW, 0, reinterpret_cast<LPARAM>(static_cast<LPCSTR>(StringForControl(suggestions))));
	SetWindowStylesForAutocompletionPopup();
}


void CSciEdit::DoAutoCompletion(const Sci_Position nMinPrefixLength) {
	if (m_autolist.empty())
		return;
	auto pos = static_cast<int>(Call(Scintilla::Message::GetCurrentPos));
	if (pos != static_cast<int>(Call(SCI_WORDENDPOSITION, pos, TRUE)))
		return; // don't auto complete if we're not at the end of a word
	CString word = GetWordUnderCursor();
	if (word.GetLength() < nMinPrefixLength) {
		word = GetWordUnderCursor(false, true);
		if (word.GetLength() < nMinPrefixLength)
			return; // don't auto complete yet, word is too short
	}
	CString sAutoCompleteList;

	for (int i = 0; i < 2; ++i) {
		std::vector<CString> words;

		pos = word.Find('-');

		CString wordLower = word;
		wordLower.MakeLower();
		CString wordHigher = word;
		wordHigher.MakeUpper();

		words.push_back(word);
		words.push_back(wordLower);
		words.push_back(wordHigher);

		if (pos >= 0) {
			CString s = wordLower.Left(pos);
			if (s.GetLength() >= nMinPrefixLength)
				words.push_back(s);
			s = wordLower.Mid(pos + 1);
			if (s.GetLength() >= nMinPrefixLength)
				words.push_back(s);
			s = wordHigher.Left(pos);
			if (s.GetLength() >= nMinPrefixLength)
				words.push_back(wordHigher.Left(pos));
			s = wordHigher.Mid(pos + 1);
			if (s.GetLength() >= nMinPrefixLength)
				words.push_back(wordHigher.Mid(pos + 1));
		}

		// note: the m_autolist is case-sensitive because
		// its contents are also used to mark words in it
		// as correctly spelled. If it would be case-insensitive,
		// case spelling mistakes would not show up as misspelled.
		std::map<CString, int> wordset;
		for (const auto& w : words) {
			for (auto lowerit = m_autolist.lower_bound(w);
			     lowerit != m_autolist.end(); ++lowerit) {
				const int compare = w.CompareNoCase(lowerit->first.Left(w.GetLength()));
				if (compare > 0)
					// ReSharper disable once CppRedundantControlFlowJump
					continue;
				else if (compare == 0)
					wordset.emplace(lowerit->first, lowerit->second);
				else
					break;
			}
		}

		for (const auto& [fst, snd] : wordset)
			sAutoCompleteList.AppendFormat(L"%s%c%d%c", fst, m_typeSeparator, snd, m_separator);

		sAutoCompleteList.TrimRight(m_separator);

		if (i == 0) {
			if (sAutoCompleteList.IsEmpty()) {
				// retry with all chars
				word = GetWordUnderCursor(false, true);
			} else
				break;
		}
		if (i == 1) {
			if (sAutoCompleteList.IsEmpty())
				return;
		}
	}

	Call(SCI_AUTOCSETSEPARATOR, CStringA(m_separator).GetAt(0));
	Call(SCI_AUTOCSETTYPESEPARATOR, (m_typeSeparator));
	const auto sForControl = StringForControl(sAutoCompleteList);
	Call(SCI_AUTOCSHOW, StringForControl(word).GetLength(), reinterpret_cast<LPARAM>(static_cast<LPCSTR>(sForControl)));
	SetWindowStylesForAutocompletionPopup();
}


BOOL CSciEdit::OnChildNotify(const UINT message, const WPARAM wParam, const LPARAM lParam, LRESULT* pLResult) {
	if (message != WM_NOTIFY)
		return CWnd::OnChildNotify(message, wParam, lParam, pLResult);

	const auto lpnmhdr = reinterpret_cast<LPNMHDR>(lParam);
	const auto lpSCN = reinterpret_cast<SCNotification*>(lParam);

	if (lpnmhdr->hwndFrom == m_hWnd) {
		switch (lpnmhdr->code) {

		case SCN_CHARADDED: {
			if ((lpSCN->ch < 32) && (lpSCN->ch != 13) && (lpSCN->ch != 10))
				Call(SCI_DELETEBACK);
			else
				DoAutoCompletion(m_nAutoCompleteMinChars);
			return TRUE;
		}

		case SCN_AUTOCSELECTION: {
			const CString text = StringFromControl(lpSCN->text);
			if (m_autolist[text] == AUTOCOMPLETE_SNIPPET) {
				Call(SCI_AUTOCCANCEL);
				for (INT_PTR handlerindex = 0; handlerindex < m_arContextHandlers.GetCount(); ++handlerindex) {
					CSciEditContextMenuInterface* pHandler = m_arContextHandlers.GetAt(handlerindex);
					pHandler->HandleSnippet(m_autolist[text], text, this);
				}
			}
			return TRUE;
		}

		case SCN_STYLENEEDED: {
			const auto startpos = Call(Scintilla::Message::GetEndStyled);
			const auto endpos = reinterpret_cast<SCNotification*>(lpnmhdr)->position;

			const auto startwordpos = static_cast<int>(Call(SCI_WORDSTARTPOSITION, startpos, true));
			const auto endwordpos = static_cast<int>(Call(SCI_WORDENDPOSITION, endpos, true));

			MarkEnteredBugID(startwordpos, endwordpos);
			if (m_bDoStyle)
				StyleEnteredText(startwordpos, endwordpos);

			StyleURLs(startwordpos, endwordpos);
			CheckSpelling(startwordpos, endwordpos);

			// Tell scintilla editor that we styled all requested range.
			Call(SCI_STARTSTYLING, endwordpos);
			Call(SCI_SETSTYLING, 0, 0);
			break;
		}

		case SCN_MODIFIED: {
			if (!m_blockModifiedHandler && (lpSCN->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT))) {
				const auto firstline = static_cast<int>(Call(Scintilla::Message::GetFirstVisibleLine));
				const auto lastline = firstline + static_cast<int>(Call(SCI_LINESONSCREEN));
				auto firstpos = Call(SCI_POSITIONFROMLINE, firstline);
				auto lastpos = Call(Scintilla::Message::GetLineEndPosition, lastline);
				const auto pos1 = lpSCN->position;
				const auto pos2 = pos1 + lpSCN->length;
				// always use the bigger range
				firstpos = std::min(firstpos, pos1);
				lastpos = std::max(lastpos, pos2);

				WrapLines(firstpos, lastpos);
			}
			break;
		}

		case SCN_DWELLSTART:
		case SCN_HOTSPOTRELEASECLICK: {
			Sci_TextRange textrange;
			textrange.chrg.cpMin = static_cast<Sci_PositionCR>(lpSCN->position);
			textrange.chrg.cpMax = static_cast<Sci_PositionCR>(lpSCN->position);
			const auto style = GetStyleAt(lpSCN->position);
			if (style != STYLE_ISSUEBOLDITALIC && style != STYLE_URL)
				break;
			while (GetStyleAt(textrange.chrg.cpMin - 1) == style)
				--textrange.chrg.cpMin;
			while (GetStyleAt(textrange.chrg.cpMax + 1) == style)
				++textrange.chrg.cpMax;
			++textrange.chrg.cpMax;
			CStringA textbuffer;
			textrange.lpstrText = textbuffer.GetBuffer(textrange.chrg.cpMax - textrange.chrg.cpMin);
			Call(Scintilla::Message::GetTextRange, 0, reinterpret_cast<LPARAM>(&textrange));
			textbuffer.ReleaseBufferSetLength(textrange.chrg.cpMax - textrange.chrg.cpMin);
			CString url;
			if (style == STYLE_URL) {
				url = StringFromControl(textbuffer);
				if (url.Find(L'@') > 0 && !PathIsURL(url))
					url = L"mailto:" + url;
			} else {
				url = m_sUrl;
				ProjectProperties::ReplaceBugIDPlaceholder(url, StringFromControl(textbuffer));
			}
			if (!url.IsEmpty()) {
				if (lpnmhdr->code == SCN_HOTSPOTRELEASECLICK)
					ShellExecute(GetParent()->GetSafeHwnd(), L"open", url, nullptr, nullptr, SW_SHOWDEFAULT);
				else {
					const CStringA sTextA = StringForControl(url);
					Call(SCI_CALLTIPSHOW, lpSCN->position + 3, reinterpret_cast<LPARAM>(static_cast<LPCSTR>(sTextA)));
				}
			}
			break;
		}

		case SCN_DWELLEND:
			Call(SCI_CALLTIPCANCEL);
			break;
		}
	}
	return CWnd::OnChildNotify(message, wParam, lParam, pLResult);
}


BEGIN_MESSAGE_MAP(CSciEdit, CWnd)
	ON_WM_KEYDOWN()
	ON_WM_CONTEXTMENU()
	ON_WM_SYSCOLORCHANGE()
END_MESSAGE_MAP()


void CSciEdit::OnSysColorChange() {
	__super::OnSysColorChange();
	CTheme::Instance().OnSysColorChanged();
	SetColors(true);
	if (m_bUDiffmode)
		SetUDiffStyle();
}


void CSciEdit::OnKeyDown(const UINT nChar, const UINT nRepCnt, const UINT nFlags) {
	switch (nChar) {
	case (VK_ESCAPE): {
		if ((Call(SCI_AUTOCACTIVE) == 0) && (Call(SCI_CALLTIPACTIVE) == 0))
			::SendMessage(GetParent()->GetSafeHwnd(), WM_CLOSE, 0, 0);
	}
	break;
	}
	CWnd::OnKeyDown(nChar, nRepCnt, nFlags);
}


BOOL CSciEdit::PreTranslateMessage(MSG* pMsg) {
	if (pMsg->message == WM_KEYDOWN) {
		switch (pMsg->wParam) {
		case VK_SPACE: {
			if ((GetKeyState(VK_CONTROL) & 0x8000) && ((GetKeyState(VK_MENU) & 0x8000) == 0)) {
				DoAutoCompletion(1);
				return TRUE;
			}
		}
		break;
		case VK_TAB:
			// The TAB cannot be handled in OnKeyDown because it is too late by then.
		{
			if ((GetKeyState(VK_CONTROL) & 0x8000) && ((GetKeyState(VK_MENU) & 0x8000) == 0)) {
				//Ctrl-Tab was pressed, this means we should provide the user with
				//a list of possible spell checking alternatives to the word under
				//the cursor
				SuggestSpellingAlternatives();
				return TRUE;
			} else if (!Call(SCI_AUTOCACTIVE)) {
				::PostMessage(GetParent()->GetSafeHwnd(), WM_NEXTDLGCTL, GetKeyState(VK_SHIFT) & 0x8000, 0);
				return TRUE;
			}
		}
		break;
		}
	}
	return CWnd::PreTranslateMessage(pMsg);
}


void CSciEdit::OnContextMenu(CWnd* /*pWnd*/, CPoint point) {
	const auto anchor = Call(Scintilla::Message::GetAnchor);
	const auto currentpos = Call(Scintilla::Message::GetCurrentPos);
	const auto selstart = static_cast<int>(Call(Scintilla::Message::GetSelectionStart));
	const auto selend = static_cast<int>(Call(Scintilla::Message::GetSelectionEnd));
	const auto pointpos = [&] -> Sci_Position {
		if ((point.x == -1) && (point.y == -1)) {
			CRect rect;
			GetClientRect(&rect);
			ClientToScreen(&rect);
			point = rect.CenterPoint();
			return Call(Scintilla::Message::GetCurrentPos);
		} else {
			// change the cursor position to the point where the user
			// right-clicked.
			CPoint clientpoint = point;
			ScreenToClient(&clientpoint);
			return Call(SCI_POSITIONFROMPOINT, clientpoint.x, clientpoint.y);
		}
	}();
	CString sMenuItemText;
	CMenu popup;
	bool bRestoreCursor = true;
	if (popup.CreatePopupMenu()) {
		const bool bCanUndo = !!Call(SCI_CANUNDO);
		const bool bCanRedo = !!Call(SCI_CANREDO);
		const bool bHasSelection = (selend - selstart > 0);
		const bool bCanPaste = !!Call(SCI_CANPASTE);
		const bool bIsReadOnly = !!Call(Scintilla::Message::GetReadOnly);
		constexpr UINT uEnabledMenu = MF_STRING | MF_ENABLED;
		constexpr UINT uDisabledMenu = MF_STRING | MF_GRAYED;

		// find the word under the cursor
		CString sWord;
		if (pointpos) {
			// setting the cursor clears the selection
			Call(SCI_SETANCHOR, pointpos);
			Call(SCI_SETCURRENTPOS, pointpos);
			sWord = GetWordUnderCursor();
			// restore the selection
			Call(SCI_SETSELECTIONSTART, selstart);
			Call(SCI_SETSELECTIONEND, selend);
		} else
			sWord = GetWordUnderCursor();
		int nCorrections = 1;
		// check if the word under the cursor is spelled wrong
		if (!bIsReadOnly && m_SpellChecker && !sWord.IsEmpty()) {
			{
				IEnumStringPtr enumSpellingSuggestions = nullptr;
				if (SUCCEEDED(m_SpellChecker->Suggest(sWord, &enumSpellingSuggestions))) {
					LPOLESTR string = nullptr;
					while (enumSpellingSuggestions->Next(1, &string, nullptr) == S_OK) {
						popup.InsertMenu(static_cast<UINT>(-1), 0, nCorrections++, string);
						CoTaskMemFree(string);
					}
					popup.AppendMenu(MF_SEPARATOR);
				}
			}
		}

		// also allow the user to add the word to the custom dictionary so
		// it won't show up as misspelled anymore
		if (!bIsReadOnly && (sWord.GetLength() < PDICT_MAX_WORD_LENGTH) && (!m_autolist.contains(sWord) && IsMisspelled(sWord)) &&
			(!_istdigit(sWord.GetAt(0))) && (!m_personalDict.FindWord(tgit::str::StringView(sWord)))) {
			sMenuItemText.Format(IDS_SCIEDIT_ADDWORD, sWord);
			popup.AppendMenu(uEnabledMenu, SCI_ADDWORD, sMenuItemText);
			// another separator
			popup.AppendMenu(MF_SEPARATOR);
		}

		// add the 'default' entries
		sMenuItemText.LoadString(IDS_SCIEDIT_UNDO);
		popup.AppendMenu(bCanUndo ? uEnabledMenu : uDisabledMenu, SCI_UNDO, sMenuItemText);
		sMenuItemText.LoadString(IDS_SCIEDIT_REDO);
		popup.AppendMenu(bCanRedo ? uEnabledMenu : uDisabledMenu, SCI_REDO, sMenuItemText);

		popup.AppendMenu(MF_SEPARATOR);

		sMenuItemText.LoadString(IDS_SCIEDIT_CUT);
		popup.AppendMenu(!bIsReadOnly && bHasSelection ? uEnabledMenu : uDisabledMenu, SCI_CUT, sMenuItemText);
		sMenuItemText.LoadString(IDS_SCIEDIT_COPY);
		popup.AppendMenu(bHasSelection ? uEnabledMenu : uDisabledMenu, SCI_COPY, sMenuItemText);
		sMenuItemText.LoadString(IDS_SCIEDIT_PASTE);
		popup.AppendMenu(bCanPaste ? uEnabledMenu : uDisabledMenu, SCI_PASTE, sMenuItemText);

		popup.AppendMenu(MF_SEPARATOR);

		sMenuItemText.LoadString(IDS_SCIEDIT_SELECTALL);
		popup.AppendMenu(uEnabledMenu, SCI_SELECTALL, sMenuItemText);

		if (!bIsReadOnly && Call(Scintilla::Message::GetEdgeColumn)) {
			popup.AppendMenu(MF_SEPARATOR);

			sMenuItemText.LoadString(IDS_SCIEDIT_SPLITLINES);
			popup.AppendMenu(bHasSelection ? uEnabledMenu : uDisabledMenu, SCI_LINESSPLIT, sMenuItemText);
		}

		if (m_arContextHandlers.GetCount() > 0)
			popup.AppendMenu(MF_SEPARATOR);

		int nCustoms = nCorrections;
		// now add any custom context menus
		for (INT_PTR handlerindex = 0; handlerindex < m_arContextHandlers.GetCount(); ++handlerindex) {
			CSciEditContextMenuInterface* pHandler = m_arContextHandlers.GetAt(handlerindex);
			pHandler->InsertMenuItems(popup, nCustoms);
		}

		const int cmd = popup.TrackPopupMenu(TPM_RETURNCMD | TPM_LEFTALIGN | TPM_NONOTIFY, point.x, point.y, this);
		switch (cmd) {
		case 0:
			break; // no command selected
		case SCI_SELECTALL:
			bRestoreCursor = false;
			[[fallthrough]];
		case SCI_UNDO:
		case SCI_REDO:
		case SCI_CUT:
		case SCI_COPY:
		case SCI_PASTE:
			Call(cmd);
			break;
		case SCI_ADDWORD:
			m_personalDict.AddWord(tgit::str::StringView(sWord));
			CheckSpelling(Call(SCI_POSITIONFROMLINE, static_cast<int>(Call(Scintilla::Message::GetFirstVisibleLine))),
			              Call(SCI_POSITIONFROMLINE,
			                   static_cast<int>(Call(Scintilla::Message::GetFirstVisibleLine)) + static_cast<int>(Call(SCI_LINESONSCREEN))));
			break;
		case SCI_LINESSPLIT: {
			const auto marker = static_cast<int>(Call(Scintilla::Message::GetEdgeColumn) * static_cast<int>(Call(SCI_TEXTWIDTH, 0, reinterpret_cast<LPARAM>(" "))));
			if (marker) {
				m_blockModifiedHandler = true;
				SCOPE_EXIT { m_blockModifiedHandler = false; };
				Call(SCI_TARGETFROMSELECTION);
				Call(SCI_LINESJOIN);
				Call(SCI_LINESSPLIT, marker);
			}
		}
		break;
		default:
			if (cmd < nCorrections) {
				Call(SCI_SETANCHOR, pointpos);
				Call(SCI_SETCURRENTPOS, pointpos);
				GetWordUnderCursor(true);
				CString temp;
				popup.GetMenuString(cmd, temp, 0);
				// setting the cursor clears the selection
				Call(SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(static_cast<LPCSTR>(StringForControl(temp))));
			} else if (cmd < (nCorrections + nCustoms)) {
				for (INT_PTR handlerindex = 0; handlerindex < m_arContextHandlers.GetCount(); ++handlerindex) {
					CSciEditContextMenuInterface* pHandler = m_arContextHandlers.GetAt(handlerindex);
					if (pHandler->HandleMenuItemClick(cmd, this))
						break;
				}
			}
		}
	}
	if (bRestoreCursor) {
		// restore the anchor and cursor position
		Call(SCI_SETCURRENTPOS, currentpos);
		Call(SCI_SETANCHOR, anchor);
	}
}


bool CSciEdit::StyleEnteredText(const Sci_Position startstylepos, const Sci_Position endstylepos) const {
	constexpr auto char2style_map = std::array{ std::pair{'*', STYLE_BOLD}, std::pair{'^', STYLE_ITALIC}, std::pair{'_', STYLE_UNDERLINED} };

	bool has_style = false;
	const auto line_0 = static_cast<int>(Call(SCI_LINEFROMPOSITION, startstylepos));
	const auto line_number_end = static_cast<int>(Call(SCI_LINEFROMPOSITION, endstylepos));
	for (auto line_number = line_0; line_number <= line_number_end; ++line_number) {
		const auto line_start_offset = Call(SCI_POSITIONFROMLINE, line_number);
		const auto line_len = size_t_cast(Call(SCI_LINELENGTH, line_number));

		auto line = std::string(line_len, '\0');
		auto&& ret = Call(Scintilla::Message::GetLine, line_number, reinterpret_cast<LPARAM>(line.data()));
		Expects(ret == line_len);

		for (auto [marker_char, style] : char2style_map) {
			for (ptrdiff_t start_i = 0, end_i = 0; str::FindStyleChars(line, marker_char, start_i, end_i); start_i = end_i) {
				Call(SCI_STARTSTYLING, start_i + line_start_offset, style);
				Call(SCI_SETSTYLING, end_i - start_i, style);
				has_style = true;
			}
		}
	}

	return has_style;
}




bool CSciEdit::WrapLines(const Sci_Position startpos, const Sci_Position endpos) const {
	const auto markerX = Call(Scintilla::Message::GetEdgeColumn) * static_cast<int>(Call(SCI_TEXTWIDTH, 0, reinterpret_cast<LPARAM>(" ")));
	if (markerX) {
		Call(SCI_SETTARGETSTART, startpos);
		Call(SCI_SETTARGETEND, endpos);
		Call(SCI_LINESSPLIT, markerX);
		return true;
	}
	return false;
}



BOOL CSciEdit::MarkEnteredBugID(Sci_Position startstylepos, Sci_Position endstylepos) const {
	if (m_sCommand.IsEmpty())
		return FALSE;
	// get the text between the start and end position we have to style
	const auto line_number = static_cast<int>(Call(SCI_LINEFROMPOSITION, startstylepos));
	auto start_pos = Call(SCI_POSITIONFROMLINE, line_number);
	auto end_pos = endstylepos;

	if (start_pos == end_pos)
		return FALSE;
	if (start_pos > end_pos) {
		auto switchtemp = start_pos;
		start_pos = end_pos;
		end_pos = switchtemp;
	}

	CStringA msg;
	const auto len = win32_cast(end_pos - start_pos);
	Sci_TextRange textrange;
	textrange.lpstrText = msg.GetBuffer(len);
	textrange.chrg.cpMin = static_cast<Sci_PositionCR>(start_pos);
	textrange.chrg.cpMax = static_cast<Sci_PositionCR>(end_pos);
	Call(Scintilla::Message::GetTextRange, 0, reinterpret_cast<LPARAM>(&textrange));
	msg.ReleaseBufferSetLength(len);

	Call(SCI_STARTSTYLING, start_pos, STYLE_MASK);

	try {
		if (!m_sBugID.IsEmpty()) {
			// match with two regex strings (without grouping!)
			const std::regex regCheck(m_sCommand);
			const std::regex regBugID(m_sBugID);
			const std::sregex_iterator end;
			std::string s{ msg };
			LONG pos = 0;
			// note:
			// if start_pos is 0, we're styling from the beginning and let the ^ char match the beginning of the line
			// that way, the ^ matches the very beginning of the log message and not the beginning of further lines.
			// problem is: this only works *while* entering log messages. If a log message is pasted in whole or
			// multiple lines are pasted, start_pos can be 0 and styling goes over multiple lines. In that case, those
			// additional line starts also match ^
			for (std::sregex_iterator it(s.cbegin(),
			                             s.cend(),
			                             regCheck,
			                             start_pos != 0 ? std::regex_constants::match_not_bol : std::regex_constants::match_default); it != end; ++it) {
				// clear the styles up to the match position
				Call(SCI_SETSTYLING, it->position(0) - pos, STYLE_DEFAULT);

				// (*it)[0] is the matched string
				std::string matchedString = (*it)[0];
				LONG matchedpos = 0;
				for (std::sregex_iterator it2(matchedString.cbegin(), matchedString.cend(), regBugID); it2 != end; ++it2) {
					ATLTRACE("matched id : %s\n", std::string((*it2)[0]).c_str());

					// bold style up to the id match
					ATLTRACE("position = %ld\n", it2->position(0));
					if (it2->position(0))
						Call(SCI_SETSTYLING, it2->position(0) - matchedpos, STYLE_ISSUEBOLD);
					// bold and recursive style for the bug ID itself
					if ((*it2)[0].str().size())
						Call(SCI_SETSTYLING, (*it2)[0].str().size(), STYLE_ISSUEBOLDITALIC);
					matchedpos = static_cast<LONG>(it2->position(0) + (*it2)[0].str().size());
				}
				if (matchedpos && matchedpos < static_cast<LONG>(matchedString.size())) {
					Call(SCI_SETSTYLING, matchedString.size() - matchedpos, STYLE_ISSUEBOLD);
				}
				pos = static_cast<LONG>(it->position(0) + matchedString.size());
			}
			// bold style for the rest of the string which isn't matched
			if (s.size() - pos)
				Call(SCI_SETSTYLING, s.size() - pos, STYLE_DEFAULT);
		} else {
			const std::regex regCheck(m_sCommand);
			const std::sregex_iterator end;
			std::string s{ msg };
			LONG pos = 0;
			for (std::sregex_iterator it(s.cbegin(), s.cend(), regCheck); it != end; ++it) {
				// clear the styles up to the match position
				if (it->position(0) - pos >= 0)
					Call(SCI_SETSTYLING, it->position(0) - pos, STYLE_DEFAULT);
				pos = static_cast<LONG>(it->position(0));

				const std::smatch match = *it;
				// we define group 1 as the whole issue text and
				// group 2 as the bug ID
				if (match.size() >= 2) {
					ATLTRACE("matched id : %s\n", std::string(match[1]).c_str());
					if (match[1].first - s.cbegin() - pos >= 0)
						Call(SCI_SETSTYLING, match[1].first - s.cbegin() - pos, STYLE_ISSUEBOLD);
					Call(SCI_SETSTYLING, std::string(match[1]).size(), STYLE_ISSUEBOLDITALIC);
					pos = static_cast<LONG>(match[1].second - s.cbegin());
				}
			}
		}
	} catch (std::exception&) {}

	return FALSE;
}


void CSciEdit::StyleURLs(Sci_Position startstylepos, Sci_Position endstylepos) const {
	const auto line_number = static_cast<int>(Call(SCI_LINEFROMPOSITION, startstylepos));
	startstylepos = Call(SCI_POSITIONFROMLINE, line_number);

	const auto len = win32_cast(endstylepos - startstylepos);
	CStringA msg;
	Sci_TextRange textrange;
	textrange.lpstrText = msg.GetBuffer(len);
	textrange.chrg.cpMin = static_cast<Sci_PositionCR>(startstylepos);
	textrange.chrg.cpMax = static_cast<Sci_PositionCR>(endstylepos);
	Call(Scintilla::Message::GetTextRange, 0, reinterpret_cast<LPARAM>(&textrange));
	// we're dealing with utf8 encoded text here, which means one glyph is
	// not necessarily one byte/wchar_t
	// that's why we use CStringA to still get a correct char index
	msg.ReleaseBufferSetLength(len);

	grist::FindURLMatches(
		msg,
		grist::AdvanceUTF8,
		[&](const ptrdiff_t start, const ptrdiff_t end) {
			ASSERT(startstylepos + end <= endstylepos);
			Call(SCI_STARTSTYLING, startstylepos + start, STYLE_URL);
			Call(SCI_SETSTYLING, end - start, STYLE_URL);
		}
	);
}


void CSciEdit::SetAStyle(const int style, const COLORREF fore, const COLORREF back, const int size, const char* face) const {
	Call(SCI_STYLESETFORE, style, fore);
	Call(SCI_STYLESETBACK, style, back);
	if (size >= 1)
		Call(SCI_STYLESETSIZE, style, size);
	if (face)
		Call(SCI_STYLESETFONT, style, reinterpret_cast<LPARAM>(face));
}


void CSciEdit::SetUDiffStyle() {
	m_bUDiffmode = true;
	m_bDoStyle = false;
	Call(SCI_CLEARDOCUMENTSTYLE);
	Call(SCI_SETTABWIDTH, CRegStdDWORD(L"Software\\TortoiseGit\\UDiffTabSize", 4));

	SetReadOnly(true);

	//Set the default windows colors for edit controls
	SetColors(false);

	//SendEditor(SCI_SETREADONLY, FALSE);
	Call(SCI_CLEARALL);
	Call(SCI_EMPTYUNDOBUFFER);
	Call(SCI_SETSAVEPOINT);
	Call(SCI_CANCEL);
	Call(SCI_SETUNDOCOLLECTION, 0);

	Call(SCI_SETWRAPMODE,SC_WRAP_NONE);

	Call(SCI_GOTOPOS, 0);

	Call(SCI_SETVIEWWS, 1);
	Call(SCI_SETWHITESPACESIZE, 2);
	Call(SCI_SETWHITESPACEFORE, true, ::GetSysColor(COLOR_3DSHADOW));
	Call(SCI_STYLESETVISIBLE, STYLE_CONTROLCHAR, TRUE);

	Call(SCI_CLEARDOCUMENTSTYLE, 0, 0);

	const auto fontName = CUnicodeUtils::StdGetUTF8(static_cast<const std::wstring&>(CRegStdString(L"Software\\TortoiseGit\\UDiffFontName", L"Consolas")));
	const DWORD fontSize = CRegStdDWORD(L"Software\\TortoiseGit\\UDiffFontSize", 10);

	if (CTheme::Instance().IsDarkTheme()) {
		Call(SCI_STYLESETFORE, STYLE_DEFAULT, UDiffTextColorDark);
		Call(SCI_STYLESETBACK, STYLE_DEFAULT, UDiffBackColorDark);
		Call(SCI_SETSELFORE, TRUE, CTheme::Instance().GetThemeColor(::GetSysColor(COLOR_HIGHLIGHTTEXT)));
		Call(SCI_SETSELBACK, TRUE, CTheme::Instance().GetThemeColor(::GetSysColor(COLOR_HIGHLIGHT)));
		Call(SCI_SETCARETFORE, UDiffTextColorDark);
		Call(SCI_SETWHITESPACEFORE, true, RGB(180, 180, 180));
		SetAStyle(STYLE_DEFAULT,
		          UDiffTextColorDark,
		          UDiffBackColorDark,
		          fontSize,
		          fontName.c_str());
		SetAStyle(SCE_DIFF_DEFAULT,
		          UDiffTextColorDark,
		          UDiffBackColorDark,
		          fontSize,
		          fontName.c_str());
		Call(SCI_STYLECLEARALL);
		SetAStyle(SCE_DIFF_COMMAND,
		          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffForeCommandColor", UDIFF_COLORFORECOMMAND_DARK),
		          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffBackCommandColor", UDIFF_COLORBACKCOMMAND_DARK));
		SetAStyle(SCE_DIFF_POSITION,
		          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffForePositionColor", UDIFF_COLORFOREPOSITION_DARK),
		          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffBackPositionColor", UDIFF_COLORBACKPOSITION_DARK));
		SetAStyle(SCE_DIFF_HEADER,
		          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffForeHeaderColor", UDIFF_COLORFOREHEADER_DARK),
		          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffBackHeaderColor", UDIFF_COLORBACKHEADER_DARK));
		SetAStyle(SCE_DIFF_COMMENT,
		          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffForeCommentColor", UDIFF_COLORFORECOMMENT_DARK),
		          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffBackCommentColor", UDIFF_COLORBACKCOMMENT_DARK));
		for (const int style : { SCE_DIFF_ADDED, SCE_DIFF_PATCH_ADD, SCE_DIFF_PATCH_DELETE }) {
			SetAStyle(style,
			          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffForeAddedColor", UDIFF_COLORFOREADDED_DARK),
			          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffBackAddedColor", UDIFF_COLORBACKADDED_DARK));
		}
		for (const int style : { SCE_DIFF_DELETED, SCE_DIFF_REMOVED_PATCH_ADD, SCE_DIFF_REMOVED_PATCH_DELETE }) {
			SetAStyle(style,
			          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffForeRemovedColor", UDIFF_COLORFOREREMOVED_DARK),
			          CRegStdDWORD(L"Software\\TortoiseGit\\DarkUDiffBackRemovedColor", UDIFF_COLORBACKREMOVED_DARK));
		}
	} else {
		Call(SCI_STYLESETFORE, STYLE_DEFAULT, ::GetSysColor(COLOR_WINDOWTEXT));
		Call(SCI_STYLESETBACK, STYLE_DEFAULT, ::GetSysColor(COLOR_WINDOW));
		Call(SCI_SETSELFORE, TRUE, ::GetSysColor(COLOR_HIGHLIGHTTEXT));
		Call(SCI_SETSELBACK, TRUE, ::GetSysColor(COLOR_HIGHLIGHT));
		Call(SCI_SETCARETFORE, ::GetSysColor(COLOR_WINDOWTEXT));
		Call(SCI_SETWHITESPACEFORE, true, ::GetSysColor(COLOR_3DSHADOW));
		SetAStyle(STYLE_DEFAULT,
		          ::GetSysColor(COLOR_WINDOWTEXT),
		          ::GetSysColor(COLOR_WINDOW),
		          fontSize,
		          fontName.c_str());
		SetAStyle(SCE_DIFF_DEFAULT,
		          ::GetSysColor(COLOR_WINDOWTEXT),
		          ::GetSysColor(COLOR_WINDOW),
		          fontSize,
		          fontName.c_str());
		Call(SCI_STYLECLEARALL);
		SetAStyle(SCE_DIFF_COMMAND,
		          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffForeCommandColor", UDIFF_COLORFORECOMMAND),
		          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffBackCommandColor", UDIFF_COLORBACKCOMMAND));
		SetAStyle(SCE_DIFF_POSITION,
		          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffForePositionColor", UDIFF_COLORFOREPOSITION),
		          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffBackPositionColor", UDIFF_COLORBACKPOSITION));
		SetAStyle(SCE_DIFF_HEADER,
		          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffForeHeaderColor", UDIFF_COLORFOREHEADER),
		          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffBackHeaderColor", UDIFF_COLORBACKHEADER));
		SetAStyle(SCE_DIFF_COMMENT,
		          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffForeCommentColor", UDIFF_COLORFORECOMMENT),
		          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffBackCommentColor", UDIFF_COLORBACKCOMMENT));
		for (const int style : { SCE_DIFF_ADDED, SCE_DIFF_PATCH_ADD, SCE_DIFF_PATCH_DELETE }) {
			SetAStyle(style,
			          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffForeAddedColor", UDIFF_COLORFOREADDED),
			          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffBackAddedColor", UDIFF_COLORBACKADDED));
		}
		for (const int style : { SCE_DIFF_DELETED, SCE_DIFF_REMOVED_PATCH_ADD, SCE_DIFF_REMOVED_PATCH_DELETE }) {
			SetAStyle(style,
			          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffForeRemovedColor", UDIFF_COLORFOREREMOVED),
			          CRegStdDWORD(L"Software\\TortoiseGit\\UDiffBackRemovedColor", UDIFF_COLORBACKREMOVED));
		}

		Call(SCI_SETFOLDMARGINCOLOUR, true, RGB(240, 240, 240));
		Call(SCI_SETFOLDMARGINHICOLOUR, true, RGB(255, 255, 255));
		Call(SCI_STYLESETFORE, STYLE_LINENUMBER, RGB(109, 109, 109));
		Call(SCI_STYLESETBACK, STYLE_LINENUMBER, RGB(230, 230, 230));
	}
	Call(SCI_STYLESETFORE, STYLE_BRACELIGHT, RGB(0, 150, 0));
	Call(SCI_STYLESETBOLD, STYLE_BRACELIGHT, 1);
	Call(SCI_STYLESETFORE, STYLE_BRACEBAD, RGB(255, 0, 0));
	Call(SCI_STYLESETBOLD, STYLE_BRACEBAD, 1);
	if (CTheme::Instance().IsDarkTheme() || CTheme::Instance().IsHighContrastModeDark()) {
		Call(SCI_SETFOLDMARGINCOLOUR, true, UDiffTextColorDark);
		Call(SCI_SETFOLDMARGINHICOLOUR, true, CTheme::darkBkColor);
		Call(SCI_STYLESETFORE, STYLE_LINENUMBER, RGB(140, 140, 140));
		Call(SCI_STYLESETBACK, STYLE_LINENUMBER, UDiffBackColorDark);
	}

	const auto curlexer = Call(Scintilla::Message::GetLexer);
	if (CTheme::Instance().IsHighContrastMode() && curlexer != SCLEX_NULL) {
		Call(SCI_CLEARDOCUMENTSTYLE, 0, 0);
		Call(SCI_SETILEXER, reinterpret_cast<sptr_t>(nullptr));
		Call(SCI_COLOURISE, 0, -1);
	} else if (!CTheme::Instance().IsHighContrastMode() && curlexer != SCLEX_DIFF) {
		Call(SCI_CLEARDOCUMENTSTYLE, 0, 0);
		Call(SCI_STYLESETBOLD, SCE_DIFF_COMMENT, TRUE);
		Call(SCI_SETILEXER, 0, reinterpret_cast<sptr_t>(CreateLexer("diff")));
		Call(SCI_STYLESETBOLD, SCE_DIFF_COMMENT, TRUE);
		Call(SCI_SETKEYWORDS, 0, reinterpret_cast<LPARAM>("revision"));
		Call(SCI_COLOURISE, 0, -1);
	}
}


int CSciEdit::LoadFromFile(const CString& filename, const UINT errorMsgId) {
	const CAutoFile hfile = CreateFile(filename, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (!hfile) {
		MessageBox((wil::CFormatMessageWrapper()).c_str(), L"TortoiseGit", MB_ICONEXCLAMATION);
		return -1;
	}

	if (LARGE_INTEGER fileSize; !::GetFileSizeEx(hfile, &fileSize)) {
		MessageBox((wil::CFormatMessageWrapper()).c_str(), L"TortoiseGit", MB_ICONEXCLAMATION);
		return false;
	} else if (fileSize.QuadPart >= 250 * 1024 * 1024) // styling gets really slow and Scintilla requires special initialization for large files
	{
		CString error;
		error.LoadString(errorMsgId);
		MessageBox(error, L"TortoiseGit", MB_ICONEXCLAMATION);
		return false;
	}

	auto data = std::array<char, 4096>{};
	DWORD size = 0;
	if (!ReadFile(hfile, data.data(), std::ssize(data), &size, nullptr)) {
		MessageBox((wil::CFormatMessageWrapper()).c_str(), L"TortoiseGit", MB_ICONEXCLAMATION);
		return -1;
	}
	const bool bUTF8 = str::looks_like_utf8({data.data(), size});

	const auto readonly = m_bReadOnly;
	SCOPE_EXIT { SetReadOnly(readonly); };
	SetReadOnly(false);

	const int wasUndoCollection = static_cast<int>(Call(Scintilla::Message::GetUndoCollection));
	SCOPE_EXIT { Call(SCI_SETUNDOCOLLECTION, wasUndoCollection); };
	Call(SCI_SETUNDOCOLLECTION, 0);
	ClearUndoBuffer();
	Call(SCI_CLEARALL);
	Call(SCI_CANCEL);

	while (size > 0) {
		Call(SCI_ADDTEXT, size, reinterpret_cast<LPARAM>(data.data()));
		if (const auto sciStatus = static_cast<int>(Call(Scintilla::Message::GetStatus)); sciStatus > SC_STATUS_OK && sciStatus < SC_STATUS_WARN_START) {
			if (sciStatus == SC_STATUS_BADALLOC)
				MessageBox((wil::CFormatMessageWrapper(static_cast<DWORD>(E_OUTOFMEMORY))).c_str(), L"TortoiseGit", MB_ICONEXCLAMATION);
			else
				MessageBox((wil::CFormatMessageWrapper(static_cast<DWORD>(E_FAIL))).c_str(), L"TortoiseGit", MB_ICONEXCLAMATION);

			Call(SCI_CLEARALL);
			Call(SCI_CANCEL);
			return -1;
		}
		if (!ReadFile(hfile, data.data(), std::ssize(data), &size, nullptr)) {
			Call(SCI_CLEARALL);
			Call(SCI_CANCEL);
			MessageBox((wil::CFormatMessageWrapper()).c_str(), L"TortoiseGit", MB_ICONEXCLAMATION);
			return -1;
		}
	}
	Call(SCI_SETCODEPAGE, bUTF8 ? SC_CP_UTF8 : GetACP());
	return 0;
}


void CSciEdit::RestyleBugIDs() const {
	const auto endstylepos = static_cast<int>(Call(Scintilla::Message::GetLength));
	// clear all styles
	Call(SCI_STARTSTYLING, 0, STYLE_MASK);
	Call(SCI_SETSTYLING, endstylepos, STYLE_DEFAULT);
	// style the bug IDs
	MarkEnteredBugID(0, endstylepos);
}


ULONG CSciEdit::GetGestureStatus(CPoint /*ptTouch*/) {
	return 0;
}


BOOL CSciEdit::EnableWindow(const BOOL bEnable /*= TRUE*/) {
	const auto ret = __super::EnableWindow(bEnable);
	SetColors(true);
	return ret;
}


void CSciEdit::SetReadOnly(const bool bReadOnly) {
	m_bReadOnly = bReadOnly;
	Call(SCI_SETREADONLY, m_bReadOnly);
}


void CSciEdit::ClearUndoBuffer() const {
	Call(SCI_EMPTYUNDOBUFFER);
	Call(SCI_SETSAVEPOINT);
}


void CSciEdit::SetWindowStylesForAutocompletionPopup() {
	if (CTheme::Instance().IsDarkTheme()) {
		EnumThreadWindows(GetCurrentThreadId(), AdjustThemeProc, 0);
	}
}


BOOL CSciEdit::AdjustThemeProc(const HWND hwnd, LPARAM /*lParam*/) {
	wchar_t szWndClassName[MAX_PATH] = {};
	GetClassName(hwnd, szWndClassName, _countof(szWndClassName));
	if ((wcscmp(szWndClassName, L"ListBoxX") == 0) ||
		(wcscmp(szWndClassName, WC_LISTBOX) == 0)) {
		// in dark mode, the resizing border is visible at the top
		// of the popup, and it's white and ugly.
		// this removes the border, but that also means that the
		// popup is not resizable anymore - which I think is not
		// really necessary anyway.
		auto dwCurStyle = static_cast<DWORD>(GetWindowLongPtr(hwnd, GWL_STYLE));
		dwCurStyle &= ~WS_THICKFRAME;
		dwCurStyle |= WS_BORDER;
		SetWindowLongPtr(hwnd, GWL_STYLE, dwCurStyle);

		DarkModeHelper::Instance().AllowDarkModeForWindow(hwnd, TRUE);
		std::ignore = SetWindowTheme(hwnd, L"Explorer", nullptr);
		EnumChildWindows(hwnd, AdjustThemeProc, 0);
	}

	return TRUE;
}
export using namespace Scintilla;

// NOLINTEND(*-use-nodiscard)
