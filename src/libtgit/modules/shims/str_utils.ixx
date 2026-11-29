module;
// The string shim: the ONLY module whose global module fragment sees afx.h or
// atlstr.h, and the only one that tests NO_TGIT_MFC (CLAUDE.md, "Strings"). Every
// other module gets CString from here, as tgit::wstr::CString / tgit::zstr::CString,
// and NO_TGIT_MFC is set per target, so the choice below is frozen for each importer.

#include <windows.h>

// The fork comes first: MFC requires afx.h ahead of anything that includes windows.h.
#ifndef NO_TGIT_MFC
#include <afx.h>
#include <atlstr.h>

#else
#include <atlstr.h>
#endif

// CTime's Format() returns this flavor's CString, so CTime is a shim type too: afx.h
// already includes it under MFC; without _AFX it would pull atlstr.h into whichever
// GMF included it, and that GMF would then speak ATL CString inside the MFC library.
#include <atltime.h>
#include <winrt/base.h>		// ::winrt::to_hstring, in CUnicodeUtils::GetUnicode
// ReSharper disable once CppUnusedIncludeDirective
#include <libtgit/sanity.h>


// NOLINTBEGIN(*-avoid-c-arrays,*-signed-bitwise)
export module str_utils;
import std;
import gsl;
import til;


using sloc_t = std::source_location;
namespace fs = std::filesystem;
namespace ranges = std::ranges;

using namespace til::literals;
using til::THROW_LIVE_ERROR_IF;


export namespace tgit::str {


#ifndef NO_TGIT_MFC
using ::CStringT;
using ::CSimpleStringT;
using ::CTime;
#else
using ATL::CStringT;
using ATL::CSimpleStringT;
using ATL::CTime;
#endif


}



namespace codepage_map {
// Local: the table's row type is a detail of this lookup, not an export.
struct CodeMap {
    int code;
    std::wstring_view page_name;
};



// ReSharper disable CppUseDesignatedInitializers
// clang-format off
// NOLINTBEGIN(modernize-*)
constexpr auto codepage_map = std::array<CodeMap, 156>{{
	{21027, L"21027"sv},			// (deprecated)
	{710,   L"arabic"sv},			// - Transparent Arabic
	{709,   L"arabic"sv},			// (ASMO-449+, BCON V4)
	{708,   L"asmo-708"sv},			// Arabic (ASMO 708)
	{950,   L"big5"sv},				// ANSI/OEM Traditional Chinese (Taiwan; Hong Kong SAR, PRC); Chinese Traditional (Big5)
	{1251,  L"cp-1251"sv},			// IBM EBCDIC Cyrillic Serbian-Bulgarian
	{1251,  L"cp_1251"sv},			// IBM EBCDIC Cyrillic Serbian-Bulgarian
	{21025, L"cp1025"sv},			// IBM EBCDIC Cyrillic Serbian-Bulgarian
	{1251,  L"cp1251"sv},
	{866,   L"cp866"sv},			// OEM Russian; Cyrillic (DOS)
	{875,   L"cp875"sv},			// IBM EBCDIC Greek Modern
	{949,   L"cp949"sv},			// ANSI/OEM Korean (Unified Hangul Code)
	{50221, L"csiso2022jp"sv},		// ISO 2022 Japanese with halfwidth Katakana; Japanese (JIS-Allow 1 byte Kana)
	{720,   L"dos-720"sv},			// Arabic (Transparent ASMO); Arabic (DOS)
	{862,   L"dos-862"sv},			// OEM Hebrew; Hebrew (DOS)
	{50930, L"ebcdic"sv},			// Japanese (Katakana) Extended
	{50939, L"ebcdic"sv},			// Japanese (Latin) Extended and Japanese
	{50933, L"ebcdic"sv},			// Korean Extended and Korean
	{50936, L"ebcdic"sv},			// Simplified Chinese
	{50935, L"ebcdic"sv},			// Simplified Chinese Extended and Simplified Chinese
	{50931, L"ebcdic"sv},			// US-Canada and Japanese
	{50937, L"ebcdic"sv},			// US-Canada and Traditional Chinese
	{51936, L"euc-cn"sv},			// EUC Simplified Chinese; Chinese Simplified (EUC)
	{51932, L"euc-jp"sv},			// EUC Japanese
	{20932, L"euc-jp"sv},			// Japanese (JIS 0208-1990 and 0121-1990)
	{51949, L"euc-kr"sv},			// EUC Korean
	{51950, L"euc"sv},				// Traditional Chinese
	{54936, L"gb18030"sv},			// Windows XP and later: GB18030 Simplified Chinese (4 byte); Chinese Simplified (GB18030)
	{936,   L"gb2312"sv},			// ANSI/OEM Simplified Chinese (PRC, Singapore); Chinese Simplified (GB2312)
	{52936, L"hz-gb-2312"sv},		// HZ-GB2312 Simplified Chinese; Chinese Simplified (HZ)
	{20838, L"ibm-thai"sv},			// IBM EBCDIC Thai
	{858,   L"ibm00858"sv},			// OEM Multilingual Latin 1 + Euro symbol
	{20924, L"ibm00924"sv},			// IBM EBCDIC Latin 1/Open System (1047 + Euro symbol)
	{1047,  L"ibm01047"sv},			// IBM EBCDIC Latin 1/Open System
	{1140,  L"ibm01140"sv},			// IBM EBCDIC US-Canada (037 + Euro symbol); IBM EBCDIC (US-Canada-Euro)
	{1141,  L"ibm01141"sv},			// IBM EBCDIC Germany (20273 + Euro symbol); IBM EBCDIC (Germany-Euro)
	{1142,  L"ibm01142"sv},			// IBM EBCDIC Denmark-Norway (20277 + Euro symbol); IBM EBCDIC (Denmark-Norway-Euro)
	{1143,  L"ibm01143"sv},			// IBM EBCDIC Finland-Sweden (20278 + Euro symbol); IBM EBCDIC (Finland-Sweden-Euro)
	{1144,  L"ibm01144"sv},			// IBM EBCDIC Italy (20280 + Euro symbol); IBM EBCDIC (Italy-Euro)
	{1145,  L"ibm01145"sv},			// IBM EBCDIC Latin America-Spain (20284 + Euro symbol); IBM EBCDIC (Spain-Euro)
	{1146,  L"ibm01146"sv},			// IBM EBCDIC United Kingdom (20285 + Euro symbol); IBM EBCDIC (UK-Euro)
	{1147,  L"ibm01147"sv},			// IBM EBCDIC France (20297 + Euro symbol); IBM EBCDIC (France-Euro)
	{1148,  L"ibm01148"sv},			// IBM EBCDIC International (500 + Euro symbol); IBM EBCDIC (International-Euro)
	{1149,  L"ibm01149"sv},			// IBM EBCDIC Icelandic (20871 + Euro symbol); IBM EBCDIC (Icelandic-Euro)
	{37,    L"ibm037"sv},			// IBM EBCDIC US-Canada
	{1026,  L"ibm1026"sv},			// IBM EBCDIC Turkish (Latin 5)
	{20273, L"ibm273"sv},			// IBM EBCDIC Germany
	{20277, L"ibm277"sv},			// IBM EBCDIC Denmark-Norway
	{20278, L"ibm278"sv},			// IBM EBCDIC Finland-Sweden
	{20280, L"ibm280"sv},			// IBM EBCDIC Italy
	{20284, L"ibm284"sv},			// IBM EBCDIC Latin America-Spain
	{20285, L"ibm285"sv},			// IBM EBCDIC United Kingdom
	{20290, L"ibm290"sv},			// IBM EBCDIC Japanese Katakana Extended
	{20297, L"ibm297"sv},			// IBM EBCDIC France
	{20420, L"ibm420"sv},			// IBM EBCDIC Arabic
	{20423, L"ibm423"sv},			// IBM EBCDIC Greek
	{20424, L"ibm424"sv},			// IBM EBCDIC Hebrew
	{437,   L"ibm437"sv},			// OEM United States
	{500,   L"ibm500"sv},			// IBM EBCDIC International
	{737,   L"ibm737"sv},			// OEM Greek (formerly 437G); Greek (DOS)
	{775,   L"ibm775"sv},			// OEM Baltic; Baltic (DOS)
	{850,   L"ibm850"sv},			// OEM Multilingual Latin 1; Western European (DOS)
	{852,   L"ibm852"sv},			// OEM Latin 2; Central European (DOS)
	{855,   L"ibm855"sv},			// OEM Cyrillic (primarily Russian)
	{857,   L"ibm857"sv},			// OEM Turkish; Turkish (DOS)
	{860,   L"ibm860"sv},			// OEM Portuguese; Portuguese (DOS)
	{861,   L"ibm861"sv},			// OEM Icelandic; Icelandic (DOS)
	{863,   L"ibm863"sv},			// OEM French Canadian; French Canadian (DOS)
	{864,   L"ibm864"sv},			// OEM Arabic; Arabic (864)
	{865,   L"ibm865"sv},			// OEM Nordic; Nordic (DOS)
	{869,   L"ibm869"sv},			// OEM Modern Greek; Greek, Modern (DOS)
	{870,   L"ibm870"sv},			// IBM EBCDIC Multilingual/ROECE (Latin 2); IBM EBCDIC Multilingual Latin 2
	{20871, L"ibm871"sv},			// IBM EBCDIC Icelandic
	{20880, L"ibm880"sv},			// IBM EBCDIC Cyrillic Russian
	{20905, L"ibm905"sv},			// IBM EBCDIC Turkish
	{50222, L"iso-2022-jp"sv},		// ISO 2022 Japanese JIS X 0201-1989; Japanese (JIS-Allow 1 byte Kana - SO/SI)
	{50220, L"iso-2022-jp"sv},		// ISO 2022 Japanese with no halfwidth Katakana; Japanese (JIS)
	{50225, L"iso-2022-kr"sv},		// ISO 2022 Korean
	{28591, L"iso-8859-1"sv},		// ISO 8859-1 Latin 1; Western European (ISO)
	{28603, L"iso-8859-13"sv},		// ISO 8859-13 Estonian
	{28605, L"iso-8859-15"sv},		// ISO 8859-15 Latin 9
	{28592, L"iso-8859-2"sv},		// ISO 8859-2 Central European; Central European (ISO)
	{28593, L"iso-8859-3"sv},		// ISO 8859-3 Latin 3
	{28594, L"iso-8859-4"sv},		// ISO 8859-4 Baltic
	{28595, L"iso-8859-5"sv},		// ISO 8859-5 Cyrillic
	{28596, L"iso-8859-6"sv},		// ISO 8859-6 Arabic
	{28597, L"iso-8859-7"sv},		// ISO 8859-7 Greek
	{38598, L"iso-8859-8-i"sv},		// ISO 8859-8 Hebrew; Hebrew (ISO-Logical)
	{28598, L"iso-8859-8"sv},		// ISO 8859-8 Hebrew; Hebrew (ISO-Visual)
	{28599, L"iso-8859-9"sv},		// ISO 8859-9 Turkish
	{50229, L"iso"sv},				// 2022 Traditional Chinese
	{1361,  L"johab"sv},			// Korean (Johab)
	{20866, L"koi8-r"sv},			// Russian (KOI8-R); Cyrillic (KOI8-R)
	{21866, L"koi8-u"sv},			// Ukrainian (KOI8-U); Cyrillic (KOI8-U)
	{949,   L"ks_c_5601-1987"sv},	// ANSI/OEM Korean (Unified Hangul Code)
	{10000, L"macintosh"sv},		// MAC Roman; Western European (Mac)
	{932,   L"shift_jis"sv},		// ANSI/OEM Japanese; Japanese (Shift-JIS)
	{1201,  L"unicodefffe"sv},		// Unicode UTF-16, big endian byte order; available only to managed applications
	{20127, L"us-ascii"sv},			// US-ASCII (7-bit)
	{1200,  L"utf-16"sv},			// Unicode UTF-16, little endian byte order (BMP of ISO 10646); available only to managed applications
	{12000, L"utf-32"sv},			// Unicode UTF-32, little endian byte order; available only to managed applications
	{12001, L"utf-32be"sv},			// Unicode UTF-32, big endian byte order; available only to managed applications
	{65000, L"utf-7"sv},			// Unicode (UTF-7)
	{65001, L"utf-8"sv},			// Unicode (UTF-8)
	{1250,  L"windows-1250"sv},		// ANSI Central European; Central European (Windows)
	{1251,  L"windows-1251"sv},		// ANSI Cyrillic; Cyrillic (Windows)
	{1252,  L"windows-1252"sv},		// ANSI Latin 1; Western European (Windows)
	{1253,  L"windows-1253"sv},		// ANSI Greek; Greek (Windows)
	{1254,  L"windows-1254"sv},		// ANSI Turkish; Turkish (Windows)
	{1255,  L"windows-1255"sv},		// ANSI Hebrew; Hebrew (Windows)
	{1256,  L"windows-1256"sv},		// ANSI Arabic; Arabic (Windows)
	{1257,  L"windows-1257"sv},		// ANSI Baltic; Baltic (Windows)
	{1258,  L"windows-1258"sv},		// ANSI/OEM Vietnamese; Vietnamese (Windows)
	{874,   L"windows-874"sv},		// ANSI/OEM Thai (same as 28605, ISO 8859-15); Thai (Windows)
	{20000, L"x-chinese_cns"sv},	// CNS Taiwan; Chinese Traditional (CNS)
	{20001, L"x-cp20001"sv},		// TCA Taiwan
	{20003, L"x-cp20003"sv},		// IBM5550 Taiwan
	{20004, L"x-cp20004"sv},		// TeleText Taiwan
	{20005, L"x-cp20005"sv},		// Wang Taiwan
	{20261, L"x-cp20261"sv},		// T.61
	{20269, L"x-cp20269"sv},		// ISO 6937 Non-Spacing Accent
	{20936, L"x-cp20936"sv},		// Simplified Chinese (GB2312); Chinese Simplified (GB2312-80)
	{20949, L"x-cp20949"sv},		// Korean Wansung
	{50227, L"x-cp50227"sv},		// ISO 2022 Simplified Chinese; Chinese Simplified (ISO 2022)
	{20833, L"x-ebcdic-koreanextended"sv},	// IBM EBCDIC Korean Extended
	{29001, L"x-europa"sv},			// Europa 3
	{20106, L"x-ia5-german"sv},		// IA5 German (7-bit)
	{20108, L"x-ia5-norwegian"sv},	// IA5 Norwegian (7-bit)
	{20107, L"x-ia5-swedish"sv},	// IA5 Swedish (7-bit)
	{20105, L"x-ia5"sv},			// IA5 (IRV International Alphabet No. 5, 7-bit); Western European (IA5)
	{57006, L"x-iscii-as"sv},		// ISCII Assamese
	{57003, L"x-iscii-be"sv},		// ISCII Bengali
	{57002, L"x-iscii-de"sv},		// ISCII Devanagari
	{57010, L"x-iscii-gu"sv},		// ISCII Gujarati
	{57008, L"x-iscii-ka"sv},		// ISCII Kannada
	{57009, L"x-iscii-ma"sv},		// ISCII Malayalam
	{57007, L"x-iscii-or"sv},		// ISCII Oriya
	{57011, L"x-iscii-pa"sv},		// ISCII Punjabi
	{57004, L"x-iscii-ta"sv},		// ISCII Tamil
	{57005, L"x-iscii-te"sv},		// ISCII Telugu
	{10004, L"x-mac-arabic"sv},		// Arabic (Mac)
	{10029, L"x-mac-ce"sv},			// MAC Latin 2; Central European (Mac)
	{10008, L"x-mac-chinesesimp"sv},// MAC Simplified Chinese (GB 2312); Chinese Simplified (Mac)
	{10002, L"x-mac-chinesetrad"sv},// MAC Traditional Chinese (Big5); Chinese Traditional (Mac)
	{10082, L"x-mac-croatian"sv},	// Croatian (Mac)
	{10007, L"x-mac-cyrillic"sv},	// Cyrillic (Mac)
	{10006, L"x-mac-greek"sv},		// Greek (Mac)
	{10005, L"x-mac-hebrew"sv},		// Hebrew (Mac)
	{10079, L"x-mac-icelandic"sv},	// Icelandic (Mac)
	{10001, L"x-mac-japanese"sv},	// Japanese (Mac)
	{10003, L"x-mac-korean"sv},		// Korean (Mac)
	{10010, L"x-mac-romanian"sv},	// Romanian (Mac)
	{10021, L"x-mac-thai"sv},		// Thai (Mac)
	{10081, L"x-mac-turkish"sv},	// Turkish (Mac)
	{10017, L"x-mac-ukrainian"sv},	// Ukrainian (Mac)
	{20002, L"x_chinese-eten"sv}, 	// Eten Taiwan; Chinese Traditional (Eten)
},};
// NOLINTEND(modernize-*)
// clang-format on
// ReSharper restore CppUseDesignatedInitializers

// Read-optimized O(log N) compile-time compatible lookup
constexpr std::optional<int> find_codepage(const std::wstring_view key) {
    const auto it = ranges::lower_bound(codepage_map, key, {}, &CodeMap::page_name);

    if (it == codepage_map.end() || it->page_name != key)
        return std::nullopt;

    return it->code;
}
}



export namespace tgit::concepts {



template <typename T>
using strip_all_t = std::remove_cv_t<std::remove_pointer_t<std::decay_t<T>>>;

/// std::basic_string and std::basic_string_view, by shape.
template <typename TStr>
concept IsStdStringDuck = requires(const TStr& s) {
    typename TStr::value_type;
    typename TStr::const_pointer;
    // What StringViewTraits<IsStdStringDuck> reads. Without these the concept admitted
    // std::array and std::vector, whose traits then failed inside the class body.
    { TStr::npos } -> std::convertible_to<size_t>;
    //	typename TStr::traits_type;
    { s.data() } -> std::convertible_to<typename TStr::const_pointer>;
    { s.size() } -> std::convertible_to<size_t>;
};


// The shape of CStringT<XCHAR, StrTraits> and nothing ATL-specific: this module
template <typename TStr>
concept IsATLCStringDuck = requires(const TStr& s) {
    typename TStr::XCHAR;
    typename TStr::PCXSTR;
    //	typename TStr::StrTraits;
    { s.GetString() } -> std::convertible_to<typename TStr::PCXSTR>;
    { s.GetLength() } -> std::convertible_to<int>;
};



// The shape of CharN[N]
template <typename CharN>
concept IsZStringDuck =
    (
        (std::same_as<strip_all_t<CharN>, char> && std::is_convertible_v<CharN, wil::zstring_view>)
        || (std::same_as<strip_all_t<CharN>, wchar_t> && std::is_convertible_v<CharN, wil::zwstring_view>)
    )
    && std::is_pointer_v<CharN> == false
    && std::is_integral_v<strip_all_t<CharN>>;

static_assert(IsZStringDuck<char[2]>);
static_assert(IsZStringDuck<wchar_t[2]>);
static_assert(IsZStringDuck<decltype("gggg")>);

static_assert(IsZStringDuck<char*> == false);
static_assert(IsZStringDuck<int[2]> == false);
static_assert(IsZStringDuck<decltype(6)> == false);
static_assert(IsZStringDuck<std::string> == false);
static_assert(IsZStringDuck<std::wstring> == false);
static_assert(IsZStringDuck<CStringA> == false);
static_assert(IsZStringDuck<CStringW> == false);


template <typename TStr>
concept IsTCompString = IsStdStringDuck<TStr> || IsATLCStringDuck<TStr> || IsZStringDuck<TStr>;


static_assert(std::same_as<std::decay_t<char[2]>, char*>);
static_assert(IsTCompString<decltype("gggg")>);
static_assert(IsTCompString<decltype(L"gggg")>);
static_assert(IsTCompString<decltype("gggg"s)>);
static_assert(IsTCompString<decltype(L"gggg"s)>);
static_assert(IsTCompString<decltype("gggg"sv)>);
static_assert(IsTCompString<decltype(L"gggg"sv)>);
static_assert(IsTCompString<decltype("gggg"_zv)>);
static_assert(IsTCompString<decltype(L"gggg"_zv)>);
static_assert(IsTCompString<CStringA>);
static_assert(IsTCompString<CStringW>);
static_assert(IsTCompString<char[67]>);
static_assert(IsTCompString<wchar_t[67]>);
static_assert(IsTCompString<wil::zwstring_view>);
static_assert(IsTCompString<wil::zstring_view>);
static_assert(IsTCompString<std::string>);
static_assert(IsTCompString<std::wstring>);
static_assert(IsTCompString<std::wstring_view>);
static_assert(IsTCompString<std::string_view>);



#pragma region StringViewTraits


/// Per-kind access, selected by shape. The primary is left undefined, so a type
/// that is neither kind fails as "incomplete type", and leaving it unconstrained
/// avoids leaning on subsumption.
template <typename TStr>
struct StringViewTraits;

// size_type is the length type the kind's (data, length) constructor takes -
// int for CStringT, size_type for the std ones - and size<TOut>(s) is s's
// length in TOut's size_type, so TOut(data(s), size<TOut>(s)) is exact for
// either output kind. Narrowing, so a std string too long for a CString
// throws rather than wrapping.
template <IsStdStringDuck TStr>
struct StringViewTraits<TStr> {
    using string_type = std::remove_cvref_t<TStr>;
    using char_type = TStr::value_type;
    using const_pointer = const char_type*;
    using size_type = size_t;
    static constexpr auto npos = string_type::npos;

    static constexpr const_pointer data(const TStr& s) noexcept { return s.data(); }
    static constexpr size_t size(const TStr& s) noexcept { return s.size(); }
    static constexpr ptrdiff_t ssize(const TStr& s) noexcept { return gsl::narrow_cast<ptrdiff_t>(s.size()); }
    static constexpr auto out(const auto& s) noexcept { return string_type{ranges::begin(s), ranges::end(s)}; }
};



template <IsATLCStringDuck TStr>
struct StringViewTraits<TStr> {
    using string_type = std::remove_cvref_t<TStr>;
    using char_type = TStr::XCHAR;
    using const_pointer = const char_type*;
    using size_type = std::invoke_result_t<decltype(&string_type::GetLength), string_type>;
    static constexpr auto npos = -1;

    static constexpr const_pointer data(const TStr& s) noexcept { return s.GetString(); }
    static constexpr size_t size(const TStr& s) noexcept { return size_t_cast(s.GetLength()); }
    static constexpr ptrdiff_t ssize(const TStr& s) noexcept { return gsl::narrow_cast<ptrdiff_t>(s.GetLength()); }
    static constexpr auto out(const auto& s) noexcept { return string_type{ranges::data(s), win32_cast(ranges::ssize(s))}; }
};



template <IsZStringDuck TStr>
struct StringViewTraits<TStr> {
    using string_type = std::remove_cvref_t<TStr>;
    using char_type = strip_all_t<TStr>;
    using const_pointer = const char_type*;
    using arr_extent = std::extent<TStr>;
    using size_type = decltype(arr_extent::value);
    static constexpr auto npos = -1;

    static constexpr const_pointer data(const TStr& s) noexcept { return s; }
    static constexpr size_t size(const TStr& _) noexcept { return arr_extent::value; }
    static constexpr ptrdiff_t ssize(const TStr& s) noexcept { return gsl::narrow_cast<ptrdiff_t>(size(s)); }
};



#pragma endregion



#pragma region StringTraits
template <typename TStr>
struct StringTraits;

// overwrite(s, cap, fill) is resize_and_overwrite for either kind: fill(buf,
// cap) writes at most cap characters straight into s's own storage and returns
// how many it wrote, which becomes the length. GetBuffer / ReleaseBuffer is
// CStringT's spelling of the same thing - neither zero-fills, neither copies.
// fill must not throw: resize_and_overwrite makes that a precondition, so a
// failure is reported by writing nothing and checked once the call returns.

template <IsStdStringDuck TStr> requires (!ranges::enable_borrowed_range<TStr>)
struct StringTraits<TStr> : StringViewTraits<TStr> {
    using view_traits = StringViewTraits<TStr>;
    using char_type = view_traits::char_type;


    template <IsTCompString TIn>
    static constexpr TStr out(const TIn& in) { return {StringViewTraits<TIn>::data(in), StringViewTraits<TIn>::size(in)}; }


    static constexpr void resize(TStr& s, size_t l) { s.resize(l); }


    template <typename TFill>
    static constexpr void overwrite(TStr& s, const size_t cap, TFill fill) {
        s.resize_and_overwrite(cap, [&fill](auto buf, const size_t n) { return fill(buf, n); });
    }
};



template <IsATLCStringDuck TStr>
struct StringTraits<TStr> : StringViewTraits<TStr> {
    using view_traits = StringViewTraits<TStr>;
    using char_type = view_traits::char_type;


    template <IsTCompString TIn>
    static constexpr auto out(const TIn& in) { return TStr{StringViewTraits<TIn>::data(in), win32_cast(StringViewTraits<TIn>::size(in))}; }


    static constexpr void resize(TStr& s, size_t l) { s.Truncate(gsl::narrow_cast<int>(l)); }


    template <typename TFill>
    static void overwrite(TStr& s, const size_t cap, TFill fill) { s.ReleaseBuffer(gsl::narrow<int>(fill(s.GetBuffer(gsl::narrow<int>(cap)), cap))); }
};



// "Has a view of TChar for free" versus "can be read as TChar at all". A
// shape with no specialization leaves the traits incomplete, which the
// requires-expression reports as unsatisfied rather than as a hard error.
template <typename T, typename TChar>
concept HasViewTraitsOf = requires(const T& s) {
    { StringViewTraits<T>::data(s) } -> std::convertible_to<const TChar*>;
    { StringViewTraits<T>::size(s) } -> std::same_as<size_t>;
} && std::same_as<typename StringViewTraits<T>::char_type, TChar>;


template <typename T, typename TChar>
concept HasStringTraitsOf = requires(const T& s) {
    { StringTraits<T>::data(s) } -> std::convertible_to<const TChar*>;
    { StringTraits<T>::size(s) } -> std::same_as<size_t>;
} && std::same_as<typename StringTraits<T>::char_type, TChar>;


template <typename Base>
struct RawStringTraits;



template <IsTCompString TStr>
struct RawStringTraits<TStr> {
    using sv_traits = StringViewTraits<TStr>;
    using char_type = sv_traits::char_type;
    using const_pointer = sv_traits::const_pointer;

    static constexpr auto npos = sv_traits::npos;

    static constexpr auto data = sv_traits::data;
};
#pragma endregion


/// The traits key for an owned input as a template deduces it from `const TIn&`:
/// a literal deduces as char[N], and the const has to go in before the decay
/// or it would come out as char* rather than const char*.
template <typename TIn>
using TOwnedKey = std::decay_t<const TIn>;

template <typename TStr>
concept TStrOfChar = IsTCompString<TStr> && std::same_as<typename StringViewTraits<TStr>::char_type, char>;

template <typename TStr>
concept TStrOfWide = IsTCompString<TStr> && std::same_as<typename StringViewTraits<TStr>::char_type, wchar_t>;


static_assert(TStrOfWide<wil::zwstring_view>);



/// Non-owning view of either kind of string - a CString, for calling the
/// std::wstring core from a call site that has not migrated yet, or a std one.
///
/// O(1) for a CString: it knows its length, so this does not walk the string
/// the way std::wstring_view(cstring) would.
template <
    IsTCompString TStr,
    typename cnv_view_t = StringViewTraits<TStr>,
    typename std_view_t = std::basic_string_view<typename cnv_view_t::char_type>>
struct StringView : std_view_t {
    using char_type = cnv_view_t::char_type;
    using const_pointer = cnv_view_t::const_pointer;

    constexpr explicit StringView(const TStr& s) noexcept : std_view_t{cnv_view_t::data(s), cnv_view_t::size(s)} {}

    constexpr std_view_t as_view() noexcept { return *this; }
    constexpr const_pointer begin() noexcept { return this->data(); }
    constexpr const_pointer end() noexcept { return this->data() + this->size(); }
    // ReSharper disable once CppNonExplicitConversionOperator
    constexpr operator wil::basic_zstring_view<char_type>() { return {ranges::data(*this), ranges::size(*this)}; }
};



template <typename TStr, typename DelimT>
concept CovariantCharType = std::same_as<typename StringViewTraits<TStr>::char_type, typename StringViewTraits<DelimT>::char_type>;


template <IsTCompString TStr, typename traits = StringViewTraits<TStr>>
constexpr auto as_view(const TStr& s) noexcept {
    return std::basic_string_view<typename traits::char_type>{traits::data(s), traits::size(s)};
}


template <IsTCompString TStr, typename traits = StringViewTraits<TStr>>
constexpr auto as_zview(const TStr& s) noexcept {
    return wil::basic_zstring_view<typename traits::char_type>{traits::data(s), traits::size(s)};
}



template <IsTCompString TStr>
struct str_view_cast {
    const TStr& thing; // NOLINT(*-avoid-const-or-ref-data-members)

    using traits = StringViewTraits<TStr>;
    using char_type = traits::char_type;
    using out_view_t = std::basic_string_view<char_type>;

    operator out_view_t() noexcept { return {traits::data(thing), traits::size(thing)}; } // NOLINT(*-explicit-constructor)
};



template <IsTCompString TStr, typename traits = StringViewTraits<TStr>>
constexpr auto to_std(const TStr& s) noexcept {
    return std::basic_string<typename traits::char_type>{traits::data(s), traits::size(s)};
}


template <IsTCompString TStr>
constexpr auto to_atl(const TStr& s) noexcept {
    if constexpr (std::is_same_v<typename StringViewTraits<TStr>::char_type, char>) {
        return CStringA{StringViewTraits<TStr>::data(s), win32_cast(StringViewTraits<TStr>::size(s))};
    } else {
        return CStringW{StringViewTraits<TStr>::data(s), win32_cast(StringViewTraits<TStr>::size(s))};
    }
}


/// these are ununsed
// constexpr auto as_atl(const std::string_view& s) noexcept { return CStringA{s.data()}; }
// constexpr auto as_atl(const std::wstring_view& s) noexcept { return CStringW{s.data()}; }

/// Default predicate: dispatches on character type.
struct is_space_t {
    bool operator()(const char c) const noexcept { return std::isspace(static_cast<unsigned char>(c)) != 0; } // negative char is UB
    bool operator()(const wchar_t c) const noexcept { return std::iswspace(c) != 0; }
};



inline constexpr is_space_t is_space{};


static_assert(false == std::same_as<decltype(as_view(std::string_view{})), std::wstring_view>);
static_assert(false == std::same_as<decltype(as_view(CStringW{})), std::string_view>);
static_assert(std::same_as<decltype(as_view(std::string_view{})), std::string_view>);
static_assert(std::same_as<decltype(as_view(CStringW{})), std::wstring_view>);



// NUL is the horizon, and a null pointer is a range that is already past it:
// begin() == end() before anything is read, so a cstr_range over nullptr is
// the empty range rather than a dereference. That makes every conversion that
// takes one total, the way CString(nullptr) always was (CLAUDE.md, failure
// mode 5), without a guard at each entry point.
struct null_sentinel {
    template <std::integral CharT>
    friend constexpr bool operator==(const CharT* p, null_sentinel _) noexcept { return !p || *p == CharT{}; }
};



// The other horizon is the size: a text that carries a length ends there, and
// a NUL inside it is a character like any other. The two sentinels know
// nothing of each other; horizon_sentinel is the typed variant that holds
// whichever one the text came with - if there is a size, it is the size; if
// there is not, it is NUL. Nothing ever compares against both.
template <std::integral CharT>
struct horizon_sentinel {
    std::variant<null_sentinel, const CharT*> edge{}; // default: NUL

    friend constexpr bool operator==(const CharT* p, const horizon_sentinel& h) noexcept {
        return std::visit([p](const auto e) { return p == e; }, h.edge);
    }


    /// Length of [first, horizon): O(1) for a size, a walk to NUL otherwise.
    /// The converters hand this to Win32 instead of -1, so the API never looks
    /// for a horizon of its own (and so never converts or counts a terminator).
    [[nodiscard]] constexpr size_t length_from(const CharT* first) const noexcept {
        return std::visit([first]<typename SentinelT>(const SentinelT e) -> size_t {
            if constexpr (std::same_as<std::remove_cvref_t<SentinelT>, null_sentinel>)
                return first ? std::char_traits<CharT>::length(first) : 0;
            else
                return static_cast<size_t>(e - first);
        }, edge);
    }
};



template <typename CharT>
using cstr_range_t = ranges::subrange<const CharT*, horizon_sentinel<CharT>>;

// A bare pointer has no size: NUL. Everything else - span, string_view,
// std::string, CStringA, zstring_view - has one, and it is the horizon.
struct cstr_range_s : cstr_range_t<char> {
    explicit constexpr cstr_range_s(const char* p) noexcept : cstr_range_t<char>{p, {}} {}
    explicit constexpr cstr_range_s(const std::span<const char> p) noexcept : cstr_range_t<char>{p.data(), {p.data() + p.size()}} {}


    template <TStrOfChar TStr>
    // NOLINTNEXTLINE(*-explicit-constructor)
    constexpr cstr_range_s(const TStr& z) noexcept : cstr_range_s{std::span<const char>{ranges::data(z), ranges::size(z)}} {}


    [[nodiscard]] constexpr size_t length() const noexcept { return this->end().length_from(this->begin()); }
};



struct cwstr_range_s : cstr_range_t<wchar_t> {
    explicit constexpr cwstr_range_s(const wchar_t* p) noexcept : cstr_range_t<wchar_t>{p, {}} {}
    explicit constexpr cwstr_range_s(const std::span<const wchar_t> p) noexcept : cstr_range_t<wchar_t>{p.data(), {p.data() + p.size()}} {}


    template <TStrOfWide TStr>
    // NOLINTNEXTLINE(*-explicit-constructor)
    constexpr cwstr_range_s(const TStr& z) noexcept : cwstr_range_s{std::span<const wchar_t>{ranges::data(z), ranges::size(z)}} {}


    [[nodiscard]] constexpr size_t length() const noexcept { return this->end().length_from(this->begin()); }
};



static_assert(std::is_assignable_v<cwstr_range_s, std::wstring>);
static_assert(std::is_assignable_v<cwstr_range_s, std::wstring_view>);
static_assert(std::is_assignable_v<cwstr_range_s, CStringW>);
static_assert(std::is_assignable_v<cwstr_range_s, wil::zwstring_view>);
static_assert(std::is_assignable_v<cstr_range_s, std::string>);
static_assert(std::is_assignable_v<cstr_range_s, std::string_view>);
static_assert(std::is_assignable_v<cstr_range_s, CStringA>);
static_assert(std::is_assignable_v<cstr_range_s, wil::zstring_view>);

static_assert(std::is_assignable_v<cwstr_range_s, wchar_t*> == false);
static_assert(std::is_assignable_v<cwstr_range_s, char*> == false);
static_assert(std::is_assignable_v<cwstr_range_s, std::string> == false);
static_assert(std::is_assignable_v<cwstr_range_s, CStringA> == false);
static_assert(std::is_assignable_v<cstr_range_s, wchar_t*> == false);
static_assert(std::is_assignable_v<cstr_range_s, char*> == false);
static_assert(std::is_assignable_v<cstr_range_s, std::wstring_view> == false);
static_assert(std::is_assignable_v<cstr_range_s, wil::zwstring_view> == false);

// null_sentinel: a null range is the empty range, decided without a dereference.
static_assert(cstr_range_s{static_cast<const char*>(nullptr)}.empty());
static_assert(cwstr_range_s{static_cast<const wchar_t*>(nullptr)}.empty());
static_assert(cstr_range_s{""}.empty());
static_assert(!cstr_range_s{"a"}.empty());

// horizon_sentinel: a size, when there is one, is the horizon; otherwise NUL.
static_assert(cstr_range_s{"subject\nbody"}.length() == 12); // pointer: NUL
static_assert(cstr_range_s{std::string_view{"subject\nbody", 7}}.length() == 7); // slice: its size
static_assert(cstr_range_s{std::string_view{"a\0b", 3}}.length() == 3); // size wins over an inner NUL
static_assert(cstr_range_s{std::span{static_cast<const char*>(nullptr), 0}}.empty());
static_assert(cstr_range_s{static_cast<const char*>(nullptr)}.length() == 0);
static_assert(cwstr_range_s{std::wstring_view{L"ab\0", 2}}.length() == 2);



}
using namespace tgit::concepts;


export namespace ATL {


const auto* begin(const IsATLCStringDuck auto& s) noexcept { return s.GetString(); }
const auto* end(const IsATLCStringDuck auto& s) noexcept { return s.GetString() + s.GetLength(); }
const auto* data(const IsATLCStringDuck auto& s) noexcept { return s.GetString(); }
auto size(const IsATLCStringDuck auto& s) noexcept { return size_t_cast(s.GetLength()); }
auto ssize(const IsATLCStringDuck auto& s) noexcept { return ssize_t_cast(s.GetLength()); }

template<IsATLCStringDuck TStr, typename char_type = std::ranges::range_value_t<TStr>>
auto push_back(const IsATLCStringDuck auto& s, const char_type c) noexcept { return s.AppendChar(c); }


auto find(const IsATLCStringDuck auto& text, auto ch) noexcept {
    const int pos = text.Find(ch);
    return pos < 0 ? end(text) : begin(text) + pos;
}


static_assert(ranges::range<CStringW>);
static_assert(requires(CStringW& s) { ranges::begin(s); });
static_assert(requires(CStringW& s) { ranges::end(s); });
static_assert(requires(CStringW& s) { ranges::data(s); });
static_assert(requires(CStringW& text, wchar_t n) { ranges::find(text, n); });


}


// Helpers for carrying src\Git and src\Utils from CString to std::wstring.
//
// Why this exists at all: CString is not one type. In an MFC-Dynamic project it
// is CStringT<wchar_t, StrTraitMFC_DLL<...>>; in an ATL-only project it is
// CStringT<wchar_t, StrTraitATL<...>>. Those mangle differently, so a single
// compiled library cannot expose CString in its headers and serve both
// TortoiseGitProc and TortoiseGit.dll. std::wstring is one type in both, and on
// Windows it is already what LPCWSTR points at, so the boundary stays free.
//
// Three of the CString idioms this code uses do NOT translate by renaming, and
// each one fails silently rather than at compile time. They are the reason this
// header exists rather than a search-and-replace:
//
//   CString::Find returns -1 when absent; std::wstring::find returns npos,
//   which is SIZE_MAX. So `if (s.Find(L"x") >= 0)` becomes always-true when
//   renamed to find(). Every one of those is a live bug that compiles.
//
//   CString::GetLength returns int; size() returns size_t. `s.GetLength() - 1`
//   on an empty string is -1, while `s.size() - 1` is SIZE_MAX, and a signed
//   loop counter compared against size() changes meaning under promotion.
//
//   CString::Mid and ::Left clamp their arguments; substr throws
//   std::out_of_range past the end. Code that relies on the clamp turns a
//   correct result into an exception.
//
// So the functions below deliberately keep CString's contract - int offsets,
// -1 for absent, clamping - so that converting a call site is a rename and
// nothing more. That is the whole argument for choosing std::wstring over
// std::u16string: the migration stays mechanical and the compiler checks it.
// NEW code should prefer std::wstring's own members and npos; these are for
// carrying existing call sites across without re-deciding each one.
export namespace tgit::wstr {

using CTime = ::ATL::CTime; // NOLINT(*-redundant-qualified-alias)

// ---- The shim fork ------------------------------------------------------------
#ifndef NO_TGIT_MFC
using CString = ::CStringW; // CStringT<wchar_t, StrTraitMFC_DLL<wchar_t>>
#else
using CString = ATL::CAtlStringW; // CStringT<wchar_t, StrTraitATL<wchar_t, ChTraitsCRT<wchar_t>>>
#endif

// CString itself is declared at the shim fork, at the top of this module.

/// Whitespace CString::Trim() removes, so a converted call site keeps behaving.
constexpr std::wstring_view kDefaultTrimChars = L" \t\r\n";

constexpr auto SUFFIX_TAG_PLACEHOLDER = L"^{}"sv;


/// CString::Find contract: byte offset, or -1 when absent.
inline int Find(const std::wstring_view s, const std::wstring_view needle, const int from = 0) noexcept {
    if (from < 0 || static_cast<size_t>(from) > s.size())
        return -1;
    const size_t at = s.find(needle, static_cast<size_t>(from));
    return at == std::wstring_view::npos ? -1 : static_cast<int>(at);
}


/// CString::Find contract: byte offset, or -1 when absent.
inline int Find(const std::wstring_view s, const wchar_t needle, const int from = 0) noexcept {
    if (from < 0 || static_cast<size_t>(from) > s.size())
        return -1;
    const size_t at = s.find(needle, static_cast<size_t>(from));
    return at == std::wstring_view::npos ? -1 : static_cast<int>(at);
}


/// CString::ReverseFind contract: byte offset, or -1 when absent.
inline int ReverseFind(const std::wstring_view s, const wchar_t needle) noexcept {
    const size_t at = s.rfind(needle);
    return at == std::wstring_view::npos ? -1 : static_cast<int>(at);
}


/// CString::FindOneOf contract: byte offset, or -1 when absent.
inline int FindOneOf(const std::wstring_view s, const std::wstring_view chars) noexcept {
    const size_t at = s.find_first_of(chars);
    return at == std::wstring_view::npos ? -1 : static_cast<int>(at);
}


inline std::wstring Left(const std::wstring_view s, const size_t count) {
    return std::wstring{s.substr(0, count)};
}


/// CString::Left, including its clamping: substr() would give the full str.
inline std::wstring Left(const std::wstring_view s, const int _count) {
    if (_count < 0)
        return {};
    const auto count = static_cast<size_t>(_count);
    return Left(s, count);
}


/// CString::Right, including its clamping.
inline std::wstring Right(const std::wstring_view s, const long _count) {
    if (_count < 0)
        return {};
    const auto count = static_cast<std::wstring_view::size_type>(_count);
    const size_t take = std::min(count, s.size());
    return std::wstring(s.substr(s.size() - take));
}


/// substr's contract rather than CString's: unsigned, and npos means "to the
/// end". This is the overload for a caller that already holds real sizes; the
/// int ones below are the CString bridge, and they are not the same function.
inline std::wstring Mid(const std::wstring_view s, const std::wstring_view::size_type from, const std::wstring_view::size_type count) {
    if (from > s.size())
        return {};
    return std::wstring{s.substr(from, count)};
}


/// CString::Mid(iFirst), including its clamping. CString spells this as
/// Mid(iFirst, GetLength() - iFirst), so a negative iFirst asks for *more* than
/// the whole string and clamps back to all of it.
inline std::wstring Mid(const std::wstring_view s, const int from) {
    if (from < 0)
        return std::wstring{s};
    return Mid(s, static_cast<std::wstring_view::size_type>(from), std::wstring_view::npos);
}


/// CString::Mid(iFirst, nCount), including its clamping. **A negative nCount is
/// clamped to zero before anything else**, so Mid(n, -1) is the empty string and
/// emphatically not "the rest of it".
///
/// That is why there is no default argument here: one signature cannot say both
/// "no count was given, so take the tail" and "a count of -1 was given, so take
/// nothing". Defaulting it to npos made Mid(n, -1) return the tail; defaulting
/// it to 0 makes Mid(n) return nothing. Two overloads, no default, and each one
/// matches its CString counterpart exactly.
inline std::wstring Mid(const std::wstring_view s, const int from, const int count) {
    if (count <= 0)
        return {};
    return Mid(s, static_cast<std::wstring_view::size_type>(std::max(from, 0)), static_cast<std::wstring_view::size_type>(count));
}


/// CString::Replace contract: every non-overlapping occurrence, left to right;
/// returns how many were replaced, and an empty \a from replaces nothing.
/// (The generic version this replaces overwrote to.size() characters rather
/// than from.size(), and never terminated for an empty \a to.)
inline int Replace(std::wstring& s, const std::wstring_view from, const std::wstring_view to) {
    if (from.empty())
        return 0;
    int count = 0;
    for (size_t pos = 0; (pos = s.find(from, pos)) != std::wstring::npos; pos += to.size(), ++count)
        s.replace(pos, from.size(), to);
    return count;
}


inline int Replace(std::wstring& s, const wchar_t from, const wchar_t to) noexcept {
    int count = 0;
    for (auto& c : s)
        if (c == from) {
            c = to;
            ++count;
        }
    return count;
}


inline void TrimLeft(std::wstring& s, const std::wstring_view chars = kDefaultTrimChars) {
    s.erase(0, (std::min)(s.find_first_not_of(chars), s.size()));
}


inline void TrimRight(std::wstring& s, const std::wstring_view chars = kDefaultTrimChars) {
    const size_t last = s.find_last_not_of(chars);
    s.erase(last == std::wstring::npos ? 0 : last + 1);
}


inline void Trim(std::wstring& s, const std::wstring_view chars = kDefaultTrimChars) {
    TrimRight(s, chars);
    TrimLeft(s, chars);
}


inline void MakeLower(std::wstring& s) {
    ranges::transform(s, s.begin(), [](const wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
}


auto ToLower(const std::wstring_view s) {
    return std::views::transform(s, [](const wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); }) | ranges::to<std::wstring>();
}


inline void MakeUpper(std::wstring& s) {
    ranges::transform(s, s.begin(), [](const wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
}


/// CString::CompareNoCase contract: <0, 0 or >0.
inline int CompareNoCase(const std::wstring_view lhs, const std::wstring_view rhs) noexcept {
    // An index loop over the common prefix, not std::views::zip: instantiated in a TU
    // that also has <ranges> textually (TortoiseProc's stdafx.h), MSVC merges the
    // imported and the textual zip and rejects them as differing in noexcept (C2382).
    const size_t common = (std::min)(lhs.size(), rhs.size());
    for (size_t i = 0; i < common; ++i)
        if (std::towlower(lhs[i]) != std::towlower(rhs[i]))
            return std::towlower(lhs[i]) < std::towlower(rhs[i]) ? -1 : 1;
    if (lhs.size() == rhs.size())
        return 0;
    return lhs.size() < rhs.size() ? -1 : 1;
}


inline std::weak_ordering SpaceshipNoCase(const std::wstring_view lhs, const std::wstring_view rhs) noexcept {
    const size_t common = std::min(lhs.size(), rhs.size());
    for (const size_t i : std::views::iota(common))
        if (const auto c = std::towlower(lhs[i]) <=> std::towlower(rhs[i]); c != 0)
            return c;
    return lhs.size() <=> rhs.size();
}


inline bool StartsWith(const wil::zwstring_view s, const wil::zwstring_view prefix) noexcept {
    return s.starts_with(prefix);
}


inline bool EndsWith(const wil::zwstring_view s, const wil::zwstring_view suffix) noexcept {
    return s.ends_with(suffix);
}


/// CString::Tokenize's contract, which IS strtok-like: leading delimiters are
/// skipped, so a run of them yields one token and never an empty one, and
/// "a//b" is two tokens rather than three. Returns the token and updates pos;
/// pos < 0 means exhausted, and the token returned with it is empty.
///
/// This is the one helper here whose behaviour I guessed wrong: the
/// differential test in WideStringTest.cpp caught it, which is the argument
/// for testing these against CString rather than against an expectation.
inline std::wstring Tokenize(const std::wstring_view s, const std::wstring_view delimiters, int& pos) {
    if (pos < 0 || delimiters.empty() || static_cast<size_t>(pos) >= s.size()) {
        pos = -1;
        return {};
    }
    const size_t start = s.find_first_not_of(delimiters, static_cast<size_t>(pos));
    if (start == std::wstring_view::npos) {
        pos = -1;
        return {};
    }
    size_t end = s.find_first_of(delimiters, start);
    if (end == std::wstring_view::npos)
        end = s.size();
    pos = static_cast<int>(end) + 1;
    return std::wstring(s.substr(start, end - start));
}


/// Copies \a source into the fixed-size buffer \a dest - a Win32 struct's
/// `wchar_t sz[MAX_PATH]`, say - truncating to fit and always NUL-terminating.
/// StringCchCopy's contract, without strsafe: returns false when it truncated.
/// \a source is a view, so it stops at its size, not at an embedded NUL.
inline bool CopyTruncating(const std::span<wchar_t> dest, const std::wstring_view source) noexcept {
    if (dest.empty())
        return source.empty();
    const size_t count = (std::min)(source.size(), dest.size() - 1);
    ranges::copy(source.substr(0, count), dest.data());
    dest[count] = L'\0';
    return count == source.size();
}


/// The GetBuffer/ReleaseBuffer pair, for the Win32 calls that fill a caller's
/// buffer. std::wstring guarantees contiguous storage, so this needs no copy;
/// what it does need is the resize back down, which ReleaseBuffer did.
inline void ReleaseBuffer(std::wstring& s, const int newLength = -1) {
    if (newLength >= 0)
        s.resize(std::min(static_cast<size_t>(newLength), s.size()));
    else
        s.resize(wcsnlen(s.c_str(), s.size()));
}


template <typename TStr>
concept WideSink = requires(TStr& t, std::wstring_view sv) {
    { t.size() } -> std::convertible_to<size_t>;
    t.append(sv);
};



struct AtlSink {
    CStringW* the_sink;
    [[nodiscard]] auto size() const noexcept { return !the_sink ? 0 : size_t_cast(the_sink->GetLength()); }


    void append(const std::wstring_view sv) const {
        if (the_sink)
            the_sink->Append(sv.data(), win32_cast(sv.size()));
    }
};



// end export
}


// The narrow side. CString is declared at the shim fork, at the top of this module.
export namespace tgit::zstr {

// ---- The shim fork ------------------------------------------------------------
#ifndef NO_TGIT_MFC
using CString = ::CStringA; // CStringT<char, StrTraitMFC_DLL<char>>
#else
using CString = ATL::CAtlStringA; // CStringT<char, StrTraitATL<char, ChTraitsCRT<char>>>
#endif

/// The start of the record after the one at \a start, in a buffer of
/// NUL-separated records (git's `-z` output): skips to the next NUL, then past
/// every NUL in the run. npos when no record follows. This was
/// CGitByteArray::findNextString's loop; '\0', not 0, so the find() below takes
/// the char overload and cannot be read as find(const char*).
std::size_t FindNextString(const std::string_view buffer, const std::size_t start = 0) noexcept {
    std::size_t pos = start;
    const std::size_t end = buffer.size();
    do {
        pos = buffer.find('\0', pos);
        if (pos == std::string_view::npos)
            break;
        ++pos;
        if (pos >= end)
            return std::string_view::npos;
    }
    while (buffer[pos] == '\0');

    return pos;
}


std::optional<int> maybe_to_int(const std::string_view s) {
    int value{};
    if (std::from_chars(s.data(), s.data() + s.size(), value).ec == std::errc{})
        return value;
    else
        return std::nullopt;
}


std::optional<int> maybe_to_int(const ranges::subrange<std::string_view::const_iterator> s) {
    return maybe_to_int(std::string_view{s});
}


}


// ---- tgit::str: the kind-generic layer ------------------------------------------
// Traits and concepts over every string shape a call site hands the converters,
// std or CStringT. Neither wide nor narrow, which is why this is not tgit::zstr
// (the narrow side) any more.
export namespace tgit::str {
using ATL::size;
using ATL::ssize;
using ATL::begin;
using ATL::end;
using ATL::data;
using ATL::find;

using namespace concepts;
using CStringA = zstr::CString;
using CStringW = wstr::CString;
using ::CSimpleStringT;


constexpr auto UTF8_CODE = CP_UTF8;


template <typename CharT>
struct code_point_traits;



// UTF-8
template <>
struct code_point_traits<char> {
    static ptrdiff_t advance(const std::string_view text, const ptrdiff_t pos) {
        const auto lead = static_cast<unsigned char>(text[pos]);
        return pos + (lead < 0x80 ? 1 : (lead < 0xE0 ? 2 : (lead < 0xF0 ? 3 : 4))); // NOLINT(*-avoid-nested-conditional-operator)
    }


    static wchar_t cp_at(const std::string_view text, const ptrdiff_t pos) {
        const auto lead = static_cast<unsigned char>(text[pos]);
        if (lead < 0x80)
            return lead;
        const int extra = lead < 0xE0 ? 1 : lead < 0xF0 ? 2 : 3; // NOLINT(*-avoid-nested-conditional-operator)
        wchar_t cp = lead & (0x3F >> extra);
        for (int k = 1; k <= extra && pos + k < std::ssize(text); ++k)
            cp = (cp << 6) | (static_cast<unsigned char>(text[pos + k]) & 0x3F);
        return cp;
    }


    static wchar_t cp_before(const std::string_view text, const ptrdiff_t pos) {
        auto start = pos - 1;
        while (start > 0 && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80)
            --start;
        return cp_at(text, start);
    }
};



// UTF-16, surrogates treated as units (as before)
template <>
struct code_point_traits<wchar_t> {
    static ptrdiff_t advance(std::wstring_view _, const ptrdiff_t pos) { return pos + 1; }
    static wchar_t cp_at(const std::wstring_view text, const ptrdiff_t pos) { return text[pos]; }
    static wchar_t cp_before(const std::wstring_view text, const ptrdiff_t pos) { return text[pos - 1]; }
};



// true if `s` is valid UTF-8, ignoring an incomplete sequence at the very end
inline bool looks_like_utf8(std::span<const char> s) noexcept {
    // back over trailing continuation bytes (10xxxxxx), then the lead byte they belong to
    auto end = s.end();
    for (int n = 0; n < 3 && end != s.begin() && (*(end - 1) & 0xC0) == 0x80; ++n)
        --end;
    if (end != s.begin() && (*(end - 1) & 0xC0) == 0xC0)
        --end;
    const auto len = win32_cast(end - s.begin());
    return len == 0 || ::MultiByteToWideChar(UTF8_CODE, MB_ERR_INVALID_CHARS, s.data(), len, nullptr, 0) != 0;
}



template <typename CharT>
struct generate_random_string_t {
    using Traits = std::char_traits<CharT>;

    constexpr static auto chars =
        "abcdefghijklmnopqrstuvwxyz"
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
        "0123456789"sv;

    static_assert(ranges::all_of(chars, [](const char c) { return static_cast<unsigned char>(c) < 0x80; }));


    auto operator()(const std::size_t length = 12) const {
        thread_local auto gen = std::mt19937_64{std::random_device{}()};
        auto dist = std::uniform_int_distribution<std::size_t>{0, chars.size() - 1};

        auto ret = std::basic_string<CharT>{length, CharT{}};
        ranges::generate_n(ret, length, [&] { return static_cast<CharT>(chars[dist(gen)]); });
        return ret;
    }
};



using has_const_assert_constexpr_msg = std::integral_constant<
    bool,
#if __cpp_static_assert >= 202306L
    true
#else
    false
#endif
>;

#if !defined(__clang__) && __cpp_static_assert >= 202306L
static_assert(!has_const_assert_constexpr_msg::value, "\n\n##### finally P2741: User-generated static_assert messages (C++26) #####");
#endif

// auto toy_fake() -> void{
// 	if constexpr(has_const_assert_constexpr_msg::value) {
// 		#pragma message("finally P2741: User-generated static_assert messages (C++26)")
// 	} else {
// 		#pragma message("still waiting for P2741")
// 	}
// }



// std: std::views::split (+ std::from_chars for numeric containers)
template <IsTCompString TStr, IsTCompString DelimT>
    requires CovariantCharType<TStr, DelimT>
auto stringtok(const TStr& in_nt, const bool trim, const DelimT& delimiters) {
    using str_traits = StringViewTraits<TStr>;
    using tok_traits = StringViewTraits<DelimT>;
    static_assert(std::is_same_v<typename str_traits::char_type, typename tok_traits::char_type>, "\n *** mismatched delimiter type\n");
    using size_type = str_traits::size_type;

    auto str_in = str::as_view(in_nt);
    auto toks_v = str::as_view(delimiters);
    auto container = std::vector<TStr>{};
    for (auto i = size_type{}; i < str_in.size();) {
        if (trim) {
            // eat leading empty tok
            i = str_in.find_first_not_of(toks_v, i);
            if (i == str_traits::npos)
                break; // nothing left but empty toks
        }

        // find the end of the token
        const auto j = str_in.find_first_of(toks_v, i);
        auto substr = str_in.substr(i, j - i);
        container.emplace_back(substr);
        if (j == str_traits::npos)
            break;

        // set up for next loop
        i = j + 1;
    }
    return container;
}


// Must compile, with this result: decltype of a *call* deduces the auto return type,
// so each line compiles the body for exactly these argument types.
static_assert(std::same_as<decltype(stringtok("a,b"s, true, ","s)), std::vector<std::string>>);
static_assert(std::same_as<decltype(stringtok("a,b"sv, true, ","sv)), std::vector<std::string_view>>);
static_assert(std::same_as<decltype(stringtok(L"a;b"s, true, L";"sv)), std::vector<std::wstring>>);
static_assert(std::same_as<decltype(stringtok("a,b"sv, true, ",")), std::vector<std::string_view>>);


// Must not compile: asked of overload resolution, which the constraint answers with a
// clean false. (A requires-expression outside a template is ill-formed when its
// expression is, so the question goes through a concept.) The delimiter types are
// what a literal deduces to: "," is char[2].
template <typename TStr, typename DelimT>
concept CanStringtok = requires(const TStr& in, const DelimT& delimiters) { stringtok(in, true, delimiters); };

// NOLINTBEGIN(*-avoid-c-arrays)
static_assert(!CanStringtok<std::wstring_view, char[2]>); // wide input, narrow delimiters
static_assert(!CanStringtok<std::string_view, wchar_t[2]>); // narrow input, wide delimiters
static_assert(!CanStringtok<int, wchar_t[2]>); // not a string
static_assert(!CanStringtok<std::string_view, std::array<int, 2>>); // shaped like a string, but of int
static_assert(!CanStringtok<std::wstring_view, std::array<int, 2>>);
// NOLINTEND(*-avoid-c-arrays)



/// The '\n'-terminated lines of a growing buffer, each with the offset just past its '\n'; an
/// unterminated tail is not yielded, it stays for the next read. The '\r' of a "\r\n" is dropped:
/// every receiver reads git's CLI metadata (refs, hashes, paths), none of which can hold a '\r'.
/// A receiver of file content would need the '\r' kept.
template <IsStdStringDuck SV, typename char_type = SV::value_type>
std::generator<std::pair<std::basic_string_view<char_type>, std::size_t>> lazy_tokenize_lines(const SV buf, std::size_t next = 0) {
    constexpr char_type LE = '\n';
    std::size_t nl; // NOLINT(*-init-variables)
    while ((nl = buf.find(LE, next)) != buf.npos) {
        const auto start = std::exchange(next, nl + 1);
        const auto back_off = size_t{nl > start && buf.at(nl - 1) == '\r'};
        co_yield {buf.substr(start, nl - start - back_off), next};
    }
}


template <TStrOfWide TStr>
std::filesystem::path to_path(const TStr& sPath) {
    return std::filesystem::path{StringView{sPath}.as_view()};
}


std::filesystem::path to_path(const std::filesystem::path& sPath) {
    return sPath;
}


auto version_tok(const std::string& in_str) {
    std::vector<std::optional<int>> versionParts;
    for (const auto& part : str::stringtok(in_str, false, ".")) {
        versionParts.push_back(tgit::zstr::maybe_to_int(part));
    }
    return versionParts;
}


using generate_random_string = str::generate_random_string_t<char>;
using generate_random_wstring = str::generate_random_string_t<wchar_t>;


template <typename char_type, typename... Args>
std::basic_string<char_type> printf_to_string(const std::basic_string_view<char_type> fmt, Args... args) {
    const int n = [&] {
        if constexpr (std::is_same_v<char_type, char>)
            return _vscprintf(fmt.data(), args...);
        else
            return _vscwprintf(fmt.data(), args...);
    }();
    if (n < 0)
        return {};

    std::basic_string<char_type> out;
    out.resize_and_overwrite(n,
                             [&](char_type* buf, const size_t cap) {
                                 if constexpr (std::is_same_v<char_type, char>)
                                     return vsnprintf(buf, cap + 1, fmt.data(), args...);
                                 else
                                     return _vsnwprintf_s(buf, cap + 1, _TRUNCATE, fmt.data(), args...);
                             });
    return out;
}



template <tgit::str::IsATLCStringDuck TStr>
TStr EscapeAndQuoteParameters(const TStr& input) {
    TStr parameter = input;
    parameter.Replace(L"\"", L"%22");
    parameter.TrimRight(L'\\'); // should never occurr
    return L'"' + parameter + L'"';
}


template <tgit::str::IsStdStringDuck TStr>
TStr EscapeAndQuoteParameters(const TStr& input) {
    constexpr auto URL_ESCAPED_QOUTE = L"%22"sv;
    auto esc_range = std::views::split(input, L'\"') | std::views::join_with(URL_ESCAPED_QOUTE);
    return L'"' + ranges::to<TStr>(esc_range) + L'"';
}


template <tgit::str::TStrOfWide TStr>
TStr EscapeCmdValue(const TStr& input) {
    TStr result;
    result += L'"';

    for (const auto c : tgit::concepts::as_view(input)) {
        if (c == L'"')
            result += L'"';

        result += c;
    }
    result += L'"';

    return result;
}


/////////////////////////////////////////////////////////////////////////////////
// Regex Adapters
/////////////////////////////////////////////////////////////////////////////////


template <typename CharT>
class regex_match {
    std::basic_regex<CharT> re_;

public:
    using view_t = std::basic_string_view<CharT>;
    using iterator = std::regex_iterator<typename view_t::const_iterator, CharT>;


    explicit regex_match(view_t pattern, std::regex_constants::syntax_option_type f = std::regex_constants::ECMAScript) // NOLINT(*-pro-type-member-init)
        :
        re_(pattern.begin(), pattern.end(), f) {}


    auto operator()(view_t text) const {
        return ranges::subrange{iterator{text.begin(), text.end(), re_}, iterator{}};
    }
};



template <typename C>
regex_match(const C*) -> regex_match<C>;
template <typename C>
regex_match(std::basic_string_view<C>) -> regex_match<C>;
template <typename C, typename T, typename A>
regex_match(const std::basic_string<C, T, A>&) -> regex_match<C>;



struct escaperoid {
    const bool isInternal; // NOLINT(*-avoid-const-or-ref-data-members)
    explicit escaperoid(const bool arg) :
        isInternal{arg} {}


    CString operator()(const CString& in) const {
        if (isInternal)
            return tgit::str::EscapeAndQuoteParameters(in);
        else
            return tgit::str::EscapeCmdValue(in);
    }
};


template<int DEF_CP = UTF8_CODE>
struct ConvOpts {
    int code_page = DEF_CP;
    DWORD flags = 0;
    const char* replacment = nullptr;
};



std::string WideCharToMultiByte(const cwstr_range_s wide, const ConvOpts<> opts = {}, const sloc_t loc = sloc_t::current()) {
    if (wide.empty())
        return {};

    // The Macros are number literals (int) but the API calls for UINT :facepalm:
    const auto stupidMicrosoftValue = gsl::narrow<UINT>(opts.code_page);
    // The range knows its horizon (size, or NUL); Win32 is told the length
    // rather than -1, so it never hunts for one itself, never converts a
    // terminator, and the count it returns is exactly the text.
    const int len = win32_cast(wide.length());
    const int needed_bytes = ::WideCharToMultiByte(stupidMicrosoftValue, opts.flags, wide.data(), len, nullptr, 0, opts.replacment, nullptr);
    THROW_LIVE_ERROR_IF(needed_bytes <= 0, "WIN32::WideCharToMultiByte failed", loc);

    std::string out;
    out.resize_and_overwrite(
        needed_bytes,
        [&](auto buf_ptr, auto buf_cap) -> size_t {
            return ::WideCharToMultiByte(opts.code_page, opts.flags, wide.data(), len, buf_ptr, win32_cast(buf_cap), opts.replacment, nullptr);
        }
    );
    THROW_LIVE_ERROR_IF(out.empty(), "WIN32::WideCharToMultiByte failed", loc);

    return out;
}


std::string WStringToUTF8(const cwstr_range_s wide) { return WideCharToMultiByte(wide); }


template <TStrOfWide TOut = std::wstring, int DEF_CP = CP_ACP>
struct MultiByteToWideChar_S {
    TOut operator() (const cstr_range_s narrow, const ConvOpts<DEF_CP> opts = {}, const sloc_t loc = sloc_t::current()) const {
        using traits = StringTraits<TOut>;

        if (narrow.empty())
            return {};

        // See WideCharToMultiByte above: the range's horizon, never -1.
        const int in_len = win32_cast(narrow.length());
        const int needed_bytes = ::MultiByteToWideChar(opts.code_page, opts.flags, narrow.data(), in_len, nullptr, 0);
        THROW_LIVE_ERROR_IF(needed_bytes <= 0, "WIN32::MultiByteToWideChar failed", loc);

        TOut out;
        traits::overwrite(
            out,
            size_t_cast(needed_bytes),
            [&](auto buf_ptr, auto buf_cap) -> size_t {
                return ::MultiByteToWideChar(opts.code_page, opts.flags, narrow.data(), in_len, buf_ptr, win32_cast(buf_cap));
            }
        );
        THROW_LIVE_ERROR_IF(ranges::empty(out), "WIN32::MultiByteToWideChar failed", loc);

        return out;
    }
};
constexpr auto MultiByteToWideChar = MultiByteToWideChar_S{};


auto UTF8ToWString(const cstr_range_s narrow) { return str::MultiByteToWideChar(narrow); }
// The Git* pair is for the const char* libgit2 hands out, several of which are
// documented "or NULL" (git_reference_symbolic_target, git_repository_workdir,
// git_tag_message, ...): null_sentinel reads those as the empty range.
// A pointer has no size, so its horizon is NUL; a slice goes to UTF8ToWString,
// whose cstr_range_s keeps the slice's size as its horizon.
auto GitUTF8ToWString(const char* narrow) { return str::MultiByteToWideChar(cstr_range_s{narrow}); }
auto GitUTF8ToCStringW(const char* narrow) { return to_atl(str::MultiByteToWideChar(cstr_range_s{narrow})); }

// ---- POSIX quoting: NOT exported ------------------------------------------------
// Moved verbatim from str_utils, where they were parked unexported. They are git
// domain - the msys2/cygwin path writes the command line into a temp file for
// bash.exe - and sit here beside SerializeArgv, whose msys2/cygwin branch calls them.

/**
 * Quotes one argv element for a POSIX shell, which is what the msys2/cygwin
 * path needs: CGit writes the whole command line into a temp file and hands
 * it to bash.exe, so there the "command line" is shell *source*.
 */
std::wstring EscapePosixShellArgument(const wil::zwstring_view argument) {
    // Single quotes suppress every expansion bash performs, and the only thing
    // that cannot appear between them is a single quote - so close, escape it
    // outside, and reopen.
    std::wstring result;
    result.reserve(argument.size() + 2);
    result += L'\'';
    for (const wchar_t c : argument) {
        if (c == L'\'')
            result += L"'\\''";
        else
            result += c;
    }
    result += L'\'';

    return result;
}


bool isextra_posix_char(const wchar_t c) {
    return (c == L'_' || c == L'-' || c == L'.' || c == L'/' || c == L'=' || c == L':' || c == L',' || c == L'+');
}


/**
 * True unless \a argument is made entirely of characters no shell touches.
 * Deliberately a whitelist: a blacklist of bash metacharacters is a list you
 * are always one shell feature behind on.
 */
bool NeedsPosixShellQuoting(const wil::zwstring_view str) {
    if (str.empty())
        return true;

    // A character is plain when it is an ASCII letter or digit OR one of the
    // extras. ASCII spelled out, not std::isalnum: that takes an int in the
    // unsigned char range, and a wchar_t above 255 is undefined behaviour.
    const auto is_plain = [](const wchar_t c) {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || isextra_posix_char(c);
    };
    return !ranges::all_of(str, is_plain);
}


template <str::IsTCompString StrT, typename sv_traits = str::StringViewTraits<StrT>, typename char_traits = code_point_traits<typename sv_traits::char_type>>
bool FindStyleChars(StrT str_sv, typename sv_traits::char_type styler, ptrdiff_t& start, ptrdiff_t& end) {
    const auto IR = std::ssize(str_sv);
    auto alnum_before = [&](ptrdiff_t i) { return i > 0 && IsCharAlphaNumericW(char_traits::cp_before(str_sv, i)); };
    auto alnum_after = [&](const ptrdiff_t j) { return j + 1 < IR && IsCharAlphaNumericW(char_traits::cp_at(str_sv, j + 1)); };

    ptrdiff_t i = start;
    for (; i < IR; i = char_traits::advance(str_sv, i)) // opening marker: ^\w *marker* \w
        if (str_sv[i] == styler && !alnum_before(i) && alnum_after(i)) {
            start = i + 1;
            i = char_traits::advance(str_sv, i);
            break;
        }
    if (i >= IR)
        return false;

    for (; i < IR; i = char_traits::advance(str_sv, i)) // closing marker: \w *marker* ^\w|$
        if (str_sv[i] == styler && alnum_before(i) && !alnum_after(i)) {
            end = i;
            return true;
        }
    return false;
}


}


#pragma region intra-module name sharing
// Inside this module only - targeted, not a using-directive, so nothing here
// pulls a whole namespace into another's lookup.
using tgit::str::IsStdStringDuck;
using tgit::str::IsATLCStringDuck;
using tgit::str::IsTCompString;
using tgit::str::StringViewTraits;
using tgit::str::StringTraits;
using tgit::str::HasViewTraitsOf;
using tgit::str::HasStringTraitsOf;
using tgit::str::TOwnedKey;
using tgit::str::TStrOfChar;
using tgit::str::TStrOfWide;
using tgit::str::StringView;
using tgit::concepts::is_space;
#pragma endregion


// The traits classification of every string shape a call site hands the
// converters, checked here because this module sees CStringT as well as the std
// types.
//
// View traits (GetUnicode / GetUTF8, O(1) on our side): everything that
// knows its own length. Raw pointers are deliberately left out - a pointer
// knows no length, so reaching one means walking the string, and that is a
// conversion, not a cast.
static_assert(HasViewTraitsOf<std::string, char>, "std::string");
static_assert(HasViewTraitsOf<std::wstring, wchar_t>, "std::wstring");
static_assert(HasViewTraitsOf<std::string_view, char>, "std::string_view");
static_assert(HasViewTraitsOf<std::wstring_view, wchar_t>, "std::wstring_view");
static_assert(!HasViewTraitsOf<const char*, char>, "const char* has no O(1) length");
static_assert(!HasViewTraitsOf<const wchar_t*, wchar_t>, "const wchar_t* has no O(1) length");
static_assert(HasViewTraitsOf<CStringA, char>, "tgit::zstr::CString");
static_assert(HasViewTraitsOf<CStringW, wchar_t>, "tgit::wstr::CString");

// String traits (Convert2Unicode / GetUTF8): the owners, raw
// pointers included. The views are the ones left out - they own nothing.
static_assert(HasStringTraitsOf<std::string, char>, "std::string");
static_assert(HasStringTraitsOf<std::wstring, wchar_t>, "std::wstring");
static_assert(!HasStringTraitsOf<std::string_view, char>, "std::string_view owns nothing");
static_assert(!HasStringTraitsOf<std::wstring_view, wchar_t>, "std::wstring_view owns nothing");
static_assert(!HasStringTraitsOf<const char*, char>, "const char*");
static_assert(!HasStringTraitsOf<const wchar_t*, wchar_t>, "const wchar_t*");
static_assert(HasStringTraitsOf<CStringA, char>, "tgit::zstr::CString");
static_assert(HasStringTraitsOf<CStringW, wchar_t>, "tgit::wstr::CString");



using namespace tgit;

export namespace CUnicodeUtils {

static_assert(HasViewTraitsOf<tgit::zstr::CString, char>, "tgit::zstr::CString");
static_assert(HasViewTraitsOf<tgit::wstr::CString, wchar_t>, "tgit::wstr::CString");
static_assert(HasStringTraitsOf<tgit::zstr::CString, char>, "tgit::zstr::CString");
static_assert(HasStringTraitsOf<tgit::wstr::CString, wchar_t>, "tgit::wstr::CString");


// Safely convert from size_t to int.
// Throws a std::overflow_error exception if the conversion is impossible.
inline int win32_cast(const size_t sizeValue) {
    // ReSharper disable once CppTooWideScopeInitStatement
    constexpr int kIntMax = std::numeric_limits<int>::max();
    if (sizeValue >= static_cast<size_t>(kIntMax))
        throw std::overflow_error("size_t value is too big to fit into an int.");

    return win32_cast(sizeValue);
}


// The conversion core, one body each way. TOut is whichever string the caller
// wants back - std::string / std::wstring by default, a CStringT on request -
// and the API writes straight into its storage, so a call constructs exactly
// one string. (The CString adapters used to convert into a std::wstring and
// then copy that into the CString: two allocations and two writes per call.
// Copy elision cannot remove that copy, because it never crosses types.)
// Defined here, ahead of the adapters, because a non-dependent call inside a
// template is looked up where the template is *defined*, not where it is
// instantiated.
//
// defaultChar is the byte substituted for anything the target code page cannot
// represent; null means "whatever the system picks", normally '?'. It is
// dropped for CP_UTF8 and CP_UTF7, which reject both lpDefaultChar and
// lpUsedDefaultChar with ERROR_INVALID_PARAMETER - and have nothing to
// substitute for anyway, since they can encode every input. The paired
// lpUsedDefaultChar flag is deliberately not offered: no call site has ever
// read it.
template <TStrOfChar TOut>
TOut GetMulti(const wil::zwstring_view in_string, const int acp = str::UTF8_CODE, const char* const defaultChar = nullptr) {
    auto temp = str::WideCharToMultiByte(cwstr_range_s{in_string}, {.code_page = acp, .replacment = defaultChar});
    return StringTraits<TOut>::out(temp);
}


template <TStrOfChar TOut = CStringA>
TOut GetUTF8(const wil::zwstring_view string) { return GetMulti<TOut>(string, CP_UTF8); }


std::string StdGetMulti(const std::span<const wchar_t> wide, const int acp = CP_UTF8, const char* const defaultChar = nullptr) {
    return str::WideCharToMultiByte(cwstr_range_s{wide}, {.code_page = acp, .replacment = defaultChar});
}


int StdGetCPCode(const std::wstring_view codename_arg) {
    // the table is lower-case; transform into an empty string's begin() wrote past its end
    std::wstring codename{codename_arg};
    ranges::transform(codename, codename.begin(), ::towlower);
    auto&& opt_cp = codepage_map::find_codepage(codename);
    return opt_cp.value_or(CP_UTF8);
}


// Thin adapters over the above, kept while call sites move across. They
// used to carry their own copy of the WideCharToMultiByte /
// MultiByteToWideChar dance, which meant a fix to one encoding edge case
// had two places to land and no way to notice the second. Delete each of
// these once nothing calls it; nothing here needs porting first.
//
// The result type is a template parameter the caller spells -
// GetUnicode<CString>(msg), GetUTF8<CStringA>(path) - because the call
// sites need a real CStringT back (they pass it to a const char* parameter,
// call .GetBuffer() on it, or operator+ it onto a wide literal) and this
// module does not know which CStringT the caller's flavor is. The explicit
// <CString> is also the tell that a call site has not migrated yet, the
// same job tgit::wstr::StringView does on the way in.
//
// Inputs are taken as std views by the cores above; a CString reaches those
// through the IsATLCStringDuck overloads below, which cost an O(1) View rather
// than the O(n) wcslen a std::wstring_view(LPCWSTR) would. A const char* or a
// std::string lands on the std::string_view core directly - as before, a
// nullptr there is undefined, exactly as it was through
// std::string_view(string).
//
// The forwarders are constrained to IsATLCStringDuck on purpose: a CStringT
// cannot reach a std view implicitly (that would be two user-defined
// conversions), so without them it has no overload at all, and a StringView -
// which is a real string - must keep binding to the core rather than
// re-entering a forwarder forever.
std::string StdGetUTF8(const std::span<const wchar_t> wide, const int acp = CP_UTF8, const char* const defaultChar = nullptr) {
    return str::WideCharToMultiByte(cwstr_range_s{wide}, {.code_page = acp, .replacment = defaultChar});
}


template <TStrOfWide TOut>
TOut GetUnicode(const std::span<const char> inStr) {
    const auto fromUtf8 = str::UTF8ToWString(cstr_range_s{inStr});
    return StringTraits<TOut>::out(fromUtf8);
}


/// Decodes \a bytes as UTF-8 text, stopping at the first NUL - what
/// CGitByteArray::Decode did, for a buffer held as a std::string. git's own
/// output is frequently NUL-separated (`-z`), so this yields only the first
/// record of such a buffer; that truncation is the contract, and the name says so.
std::wstring DecodeUtf8UpToNul(const std::string_view bytes) {
    const std::string_view real = bytes.substr(0, bytes.find('\0'));
    return GetUnicode<std::wstring>(real);
}


// Convert2*: the verbs for owned inputs - anything with StringTraits,
// including a NUL-terminated pointer, which has no view of its own. The one
// O(n) step on our side is finding a pointer's length; after that it is the
// fast path, where MultiByteToWideChar / WideCharToMultiByte are the oracle
// and everything around them is O(1). A std string or CString lands here too,
// for a call site that would rather not care which kind it holds.

template <TStrOfWide TOut = std::wstring, int acp_c = CP_ACP>
auto StdGetUnicode(const std::span<const char> narrow, const int arg_cp = acp_c) {
    return tgit::str::MultiByteToWideChar_S<TOut, acp_c>{}(cstr_range_s{narrow}, {.code_page = arg_cp});
};


// The ANSI code page pair, for the half of IContextMenu that is still ANSI by
// interface: GetCommandString's GCS_HELPTEXTA / GCS_VERBA, and InvokeCommand's
// lpVerb. CP_ACP is the contract there, not an oversight, which is the only
// reason these are not plain StdGetUTF8 / StdGetUnicode calls.
//
// The "." is the substitution byte for anything the current ACP cannot
// represent. The old bodies sized their own buffer at len * 3 and len * 2 and
// trusted the guess; StdGetMulti / StdGetUnicode ask the API for the size
// instead, so an ACP that needs more bytes per character truncates here no
// longer, and a failed conversion throws rather than silently returning a
// prefix.
std::string WideToMultibyte(const std::span<const wchar_t> wide) {
    return StdGetMulti(wide, CP_ACP, ".");
}



}


// ---- StringUtils: the UI-text and file helpers ----------------------------------
// Folded in from the StringUtils module. Qualified-only now: the module's
// `export using namespace StringUtils;` is gone, so a call site spells
// StringUtils::X (or tgit::wstr::X for the CString-contract bridges above).

// Functions std:: already does. Each names its std:: spelling; they stay only
// until their call sites move to it.
export namespace StringUtils {

// Every line ending - \r\n, a lone \r, a lone \n - becomes \r\n.
// (It took `const StringTraits<TStr>&`, where TStr cannot be deduced, so no call
// could reach it.)
auto EnsureCRLF(const std::wstring_view text) {
    static const std::wregex lineEnd(L"\r\n|\r|\n");
    const std::wstring out = std::regex_replace(std::wstring(text), lineEnd, L"\r\n");
    return CStringW(out.data(), gsl::narrow<int>(out.size()));
}


// this is templated to catch all CString variants
template <IsATLCStringDuck TStr>
CStringW EnsureCRLF(const TStr& text) {
    return EnsureCRLF(std::wstring_view(StringView{text}));
}


/**
 * Find and return the number n of starting characters equal between
 * \ref lhs and \ref rhs. (max n: lhs.Left(n) == rhs.Left(n))
 */
// std: ranges::mismatch(lhs, rhs).in1 - lhs.begin()
int GetMatchingLength(const CStringW& lhs, const CStringW& rhs) {
    const int lhsLength = lhs.GetLength();
    const int rhsLength = rhs.GetLength();
    const int maxResult = std::min(lhsLength, rhsLength);

    const LPCWSTR pLhs = lhs;
    const LPCWSTR pRhs = rhs;

    for (int i = 0; i < maxResult; ++i)
        if (pLhs[i] != pRhs[i])
            return i;

    return maxResult;
}


// std: ranges::all_of(text, [](wchar_t c) { return c >= 32 && c < 127; })
bool IsPlainReadableASCII(const CStringW& text) {
    for (int i = 0; i < text.GetLength(); ++i) {
        if (text[i] < 32 || text[i] >= 127)
            return false;
    }
    return true;
}


// std: basic_string_view::starts_with / ends_with
bool StartsWith(const wchar_t* heystack, const CStringW& needle) {
    return wcsncmp(heystack, needle, needle.GetLength()) == 0;
}


bool StartsWith(const char* heystack, const char* needle) {
    return strncmp(heystack, needle, strlen(needle)) == 0;
}


bool EndsWith(const CStringW& heystack, const wchar_t* needle) {
    const auto lenNeedle = wcslen(needle);
    const auto lenHeystack = static_cast<size_t>(heystack.GetLength());
    if (lenNeedle > lenHeystack)
        return false;
    return wcsncmp(static_cast<LPCWSTR>(heystack) + (lenHeystack - lenNeedle), needle, lenNeedle) == 0;
}


bool EndsWith(const CStringW& heystack, const wchar_t needle) {
    const auto lenHeystack = heystack.GetLength();
    if (!lenHeystack)
        return false;
    return *(static_cast<LPCWSTR>(heystack) + (lenHeystack - 1)) == needle;
}


// std::wstring / std::wstring_view variants. Constrained rather than taking a
// plain std::wstring_view haystack: that would make EndsWith(L"literal", ...)
// ambiguous against the CString overloads (one user-defined conversion each).
template <IsStdStringDuck TStr>
    requires std::same_as<typename TStr::value_type, wchar_t>
bool EndsWith(const TStr& heystack, const std::wstring_view needle) noexcept {
    return std::wstring_view(heystack).ends_with(needle);
}


template <IsStdStringDuck TStr>
    requires std::same_as<typename TStr::value_type, wchar_t>
bool EndsWith(const TStr& heystack, const wchar_t needle) noexcept {
    return std::wstring_view(heystack).ends_with(needle);
}


// std: std::replace(buffer, buffer + length, L'|', L'\0')
void PipeToNull(wchar_t* ptr) {
    if (*ptr == '|')
        *ptr = '\0';
}


/**
 * Replace all pipe (|) character in the string with a nullptr character. Used
 * for passing into Win32 functions that require such representation
 */
void PipesToNulls(wchar_t* buffer, const size_t length) {
    wchar_t* ptr = buffer + length;
    while (ptr != buffer) {
        PipeToNull(ptr);
        ptr--;
    }
}


/// Up to the terminating NUL. This was a default argument `length = 0` on the
/// overload above, which made every one-argument call a no-op: that loop starts
/// at buffer + 0 and stops at buffer. TortoiseSVN had the two as overloads.
void PipesToNulls(wchar_t* buffer) {
    std::replace(buffer, buffer + wcslen(buffer), L'|', L'\0');
}


// std: view.substr(view.find_first_not_of(...)) / view.substr(0, view.find_last_not_of(...) + 1)
void TrimLeft(std::string_view& view) {
    while (!view.empty() && std::isspace(static_cast<unsigned char>(view.front())))
        view.remove_prefix(1);
}


template <tgit::str::IsTCompString TStr>
TStr& TrimRight(TStr& obj, const std::optional<std::basic_string_view<typename StringViewTraits<TStr>::char_type>> sbj = std::nullopt) {
    auto v = StringView<TStr>(obj).as_view();
    while (!v.empty()) {
        const auto chr = v.back();
        const bool is_it_still = sbj ? sbj->find(chr) != sbj->npos : is_space(chr);
        if (!is_it_still)
            break;
        v.remove_suffix(1);
    }
    if constexpr (requires { StringTraits<TStr>::resize(obj, v.size()); })
        StringTraits<TStr>::resize(obj, v.size()); // an owning string: shrink it
    else
        obj = obj.substr(0, v.size()); // a view: narrow it, there is nothing to resize
    return obj; // CStringT::TrimRight returns *this; keeps chaining call sites compiling
}


}

// Functionality Splitter

// The extras: what std:: has no spelling for - Win32 UI text, case-insensitive
// compare, git's From: convention, and command-line quoting. (The clipboard
// writers went to wil::SetClipboardText.)
export namespace StringUtils {

/**
 * Removes all '&' chars from a string.
 * isomorph to `s/&(\w)/$1/`
 */
void RemoveAccelerators(CString& text) {
    // Find again from pos on every turn: stepping pos alone walked every character
    // past the first '&' (and from -1 when there was none), deleting them.
    // GetAt(GetLength()) is the terminator, so a trailing '&' is removed too.
    for (int pos = 0; (pos = text.Find(L'&', pos)) >= 0; ++pos) {
        if (text.GetAt(pos + 1) != L' ')
            text.Delete(pos);
    }
}


/**
 * Escapes all '&' chars from a string with another '&'.
 */
CString EscapeAccellerators(CString text) {
    text.Replace(L"&", L"&&");
    return text;
}


/**
 * Returns the accellerator used in the string or \0
 */
wchar_t GetAccellerator(const CString& text) {
    int pos = 0;
    while ((pos = text.Find(L'&', pos)) >= 0 && pos + 1 < text.GetLength()) {
        if (text.GetAt(pos + 1) == '&')
            ++pos;
        else if (text.GetAt(pos + 1) != ' ')
            return towupper(text.GetAt(pos + 1));
        ++pos;
    }
    return L'\0';
}


CString WordWrap(const CString& longstring, int limit, const bool bCompactPaths, const bool bForceWrap, const int tabSize) { // NOLINT(*-function-cognitive-complexity)
    const int nLength = longstring.GetLength();
    CString retString;

    limit = std::max(limit, 0);

    int nLineStart = 0;
    int nLineEnd = 0;
    int tabOffset = 0;
    for (int i = 0; i < nLength; ++i) {
        if (i - nLineStart + tabOffset >= limit) {
            if (nLineEnd == nLineStart) {
                if (bForceWrap) {
                    nLineEnd = i;
                } else {
                    while ((i < nLength) && (longstring[i] != ' ') && (longstring[i] != '\t'))
                        ++i;
                    nLineEnd = i;
                }
            }
            if (bCompactPaths) {
                CString longline = longstring.Mid(nLineStart, nLineEnd - nLineStart).Left(MAX_PATH - 1);
                if (longline.GetLength() < MAX_PATH) {
                    if (((!PathIsFileSpec(longline)) && longline.Find(':') < 3) || (PathIsURL(longline))) {
                        auto buf = std::array<wchar_t, MAX_PATH>{};
                        PathCompactPathEx(buf.data(), longline, limit + 1, 0);
                        longline = buf.data();
                    }
                }
                retString += longline;
            } else {
                retString += longstring.Mid(nLineStart, nLineEnd - nLineStart);
            }
            retString += L'\n';
            tabOffset = 0;
            nLineStart = nLineEnd;
        }
        if (longstring[i] == ' ')
            nLineEnd = i;
        if (longstring[i] == '\t') {
            tabOffset += (tabSize - (i % tabSize));
            nLineEnd = i;
        }
    }
    if (bCompactPaths) {
        CString longline = longstring.Mid(nLineStart).Left(MAX_PATH - 1);
        if (longline.GetLength() < MAX_PATH) {
            if (((!PathIsFileSpec(longline)) && longline.Find(':') < 3) || (PathIsURL(longline))) {
                auto buf = std::array<wchar_t, MAX_PATH>{};
                PathCompactPathEx(buf.data(), longline, limit + 1, 0);
                longline = buf.data();
            }
        }
        retString += longline;
    } else {
        retString += longstring.Mid(nLineStart);
    }

    return retString;
}


std::vector<CString> WordWrap(const CString& longstring, int limit, const int tabSize) {
    const int nLength = longstring.GetLength();
    std::vector<CString> retVec;

    limit = std::max(limit, 0);

    int nLineStart = 0;
    int nLineEnd = 0;
    int tabOffset = 0;
    for (int i = 0; i < nLength; ++i) {
        if (i - nLineStart + tabOffset >= limit) {
            if (nLineEnd == nLineStart)
                nLineEnd = i;

            auto sMid = longstring.Mid(nLineStart, nLineEnd - nLineStart);
            retVec.push_back(sMid);

            tabOffset = 0;
            nLineStart = nLineEnd;
        }
        if (longstring[i] == ' ')
            nLineEnd = i;
        if (longstring[i] == '\t') {
            tabOffset += (tabSize - (i % tabSize));
            nLineEnd = i;
        }
    }

    const auto sMid = longstring.Mid(nLineStart);
    retVec.push_back(sMid);

    return retVec;
}


CString LinesWrap(const CString& longstring, const int limit = 80, const bool bCompactPaths = true) {
    CString retString;
    if ((longstring.GetLength() < limit) || (limit == 0))
        return longstring; // no wrapping needed.
    // now start breaking the string into lines

    int linepos = 0;
    int lineposold = 0;
    CString temp;
    while ((linepos = longstring.Find('\n', linepos)) >= 0) {
        temp = longstring.Mid(lineposold, linepos - lineposold);
        if ((linepos + 1) < longstring.GetLength())
            ++linepos;
        else
            break;
        lineposold = linepos;
        if (!retString.IsEmpty())
            retString += L'\n';
        retString += WordWrap(temp, limit, bCompactPaths, false, 4);
    }
    temp = longstring.Mid(lineposold);
    if (!temp.IsEmpty())
        retString += L'\n';
    retString += WordWrap(temp, limit, bCompactPaths, false, 4);
    retString.Trim();
    return retString;
}


/**
 * Optimizing wrapper around CompareNoCase.
 */
int FastCompareNoCase(const CString& lhs, const CString& rhs) {
    // attempt latin-only comparison

    const INT_PTR count = std::min(lhs.GetLength(), rhs.GetLength() + 1);
    const wchar_t* left = lhs;
    const wchar_t* right = rhs;
    for (const wchar_t* last = left + count + 1; left < last; ++left, ++right) {
        auto leftChar = *left;
        auto rightChar = *right;

        if (signed diff = leftChar - rightChar; diff != 0) {
            // case-sensitive comparison found a difference

            if ((leftChar | rightChar) >= 0x80) {
                // non-latin char -> fall back to CRT code
                // (full comparison required as we might have
                // skipped special chars / UTF plane selectors)

                return _wcsicmp(lhs, rhs);
            }

            // normalize to lower case

            if ((leftChar >= 'A') && (leftChar <= 'Z'))
                leftChar += 'a' - 'A';
            if ((rightChar >= 'A') && (rightChar <= 'Z'))
                rightChar += 'a' - 'A';

            // compare again

            diff = leftChar - rightChar;
            if (diff != 0)
                return diff;
        }
    }

    // must be equal (both ended with a 0)

    return 0;
}


// Case-insensitive prefix/suffix tests: std:: has no locale-free spelling.
bool StartsWithI(const wchar_t* heystack, const CString& needle) {
    return _wcsnicmp(heystack, needle, needle.GetLength()) == 0;
}


bool EndsWithI(const CString& heystack, const wchar_t* needle) {
    const auto lenNeedle = wcslen(needle);
    const auto lenHeystack = static_cast<size_t>(heystack.GetLength());
    if (lenNeedle > lenHeystack)
        return false;
    return _wcsnicmp(static_cast<LPCWSTR>(heystack) + (lenHeystack - lenNeedle), needle, lenNeedle) == 0;
}


// Constrained for the same reason as the EndsWith templates above.
template <IsStdStringDuck TStr>
    requires std::same_as<typename TStr::value_type, wchar_t>
bool EndsWithI(const TStr& heystack, const std::wstring_view needle) noexcept {
    const std::wstring_view h(heystack);
    return h.size() >= needle.size() && _wcsnicmp(h.data() + (h.size() - needle.size()), needle.data(), needle.size()) == 0;
}



struct EmailAddress {
    std::wstring address;
    std::wstring name;
};



/**
 * Splits a From:-style string into address and display name, best effort.
 *
 * Handles what git's mailinfo.c handle_from() does, which this used to be a
 * line-by-line port of:
 *   John Doe <john.doe@xz>                   "John Doe" <john.doe@xz>
 *   john.doe@xz (John Doe)                   <john.doe@xz> "John Doe"
 *   John (zzz) Doe <john.doe@xz> (Comment)   John Doe <johndoe>   (no '@')
 * A leading quoted name is taken verbatim, with \" unescaped. Any other name
 * falls back to the address when it does not look like a name - under 3 or
 * over 60 characters, or containing @, < or > - which is git's get_sane_name().
 * Not an RFC 5322 parser: no groups, no encoded words, no nested comments.
 */
EmailAddress ParseEmailAddress(const std::wstring_view input) {
    static const std::wregex quotedName(LR"re(^\s*"((?:[^"\\]|\\.)*)"([\s\S]*)$)re");
    static const std::wregex escapedQuote(LR"(\\")");
    static const std::wregex atToken(LR"(<?([^\s<]*@[^\s>]*)>?)");
    static const std::wregex bracketed(LR"(^([\s\S]*?)<([^>]*)>)");
    static const std::wregex whitespaceRun(LR"(\s+)");

    const auto trim = [](std::wstring s) {
        tgit::wstr::Trim(s);
        return s;
    };
    const auto saneName = [](std::wstring name, const std::wstring& address) -> std::wstring {
        if (name.size() >= 3 && name.size() <= 60 && name.find_first_of(L"@<>") == std::wstring::npos)
            return name;
        return address;
    };

    EmailAddress result;
    std::wstring rest = trim(std::wstring(input));
    if (rest.empty())
        return result;

    std::wstring quoted; // NOLINT(*-unused-local-non-trivial-variable)
    if (std::wsmatch m; std::regex_match(rest, m, quotedName)) {
        quoted = std::regex_replace(m[1].str(), escapedQuote, L"\"");
        rest = m[2].str();
    }

    if (std::wsmatch m; std::regex_search(rest, m, atToken)) {
        result.address = m[1].str();
        rest = m.prefix().str() + L' ' + m.suffix().str();
    } else if (std::regex_search(rest, m, bracketed)) {
        // "John Doe <johndoe>": an address without an '@'
        result.address = m[2].str();
        rest = m[1].str();
    } else {
        return {.address = {}, .name = quoted};
    }

    if (!quoted.empty()) {
        result.name = std::move(quoted);
        return result;
    }

    // what is left is the name, possibly wrapped in () or "" (cases "john.doe@xz (John Doe)" and "<john.doe@xz> \"John Doe\"")
    rest = trim(std::regex_replace(rest, whitespaceRun, L" "));
    if (rest.size() >= 2 && ((rest.front() == L'(' && rest.back() == L')') || (rest.front() == L'"' && rest.back() == L'"')))
        rest = rest.substr(1, rest.size() - 2);
    result.name = saneName(std::move(rest), result.address);
    return result;
}


/**
 * Expands placeholders to corresponding values provided in the map replacements.
 * This method makes sure that values cannot contain other placeholders that may be replaced later on.
 */
using expand_vars_t = std::map<CString, CString>;
using escaper_t = std::function<CString(CString)>;


CString ExpandPlaceholdersForCmd(const CString& input, const expand_vars_t& values, const escaper_t& escaper) {
    CString result;
    const int len = input.GetLength();
    for (int i = 0; i < len; ++i) {
        if (input[i] != L'%') {
            result += input[i];
            continue;
        }

        const int start = i + 1;
        int j = start;
        while (j < len && std::iswalnum(input[j]))
            ++j;

        if (j == start) {
            result += L'%';
            continue;
        }

        CString key = input.Mid(start, j - start);
        if (auto it = values.find(key); it != values.end()) {
            if (i > 0 && input.GetAt(i - 1) == L'"' && j < len && input.GetAt(j) == L'"') {
                result.Truncate(result.GetLength() - 1);
                ++i;
            }
            result += escaper(it->second);
            i += j - start;
            continue;
        }

        result += L'%';
        result += key;

        i = j - 1;
    }

    return result;
}


/**
 * Quotes one argv element the way CommandLineToArgvW / the MSVC runtime read
 * it back. Always adds the surrounding quotes; see \ref NeedsWindowsCliQuoting
 * for the "only when it matters" test the argv serializer applies first.
 *
 * Flavor-neutral on purpose: this is the building block CGit::SerializeArgv
 * needs, and CGit is on the list of sources the ATL side compiles too.
 */
// algorithm based on https://learn.microsoft.com/en-gb/archive/blogs/twistylittlepassagesallalike/everyone-quotes-command-line-arguments-the-wrong-way
// also cf. https://learn.microsoft.com/en-us/cpp/cpp/main-function-command-line-args
std::wstring EscapeWindowsCliArgument(const std::wstring_view argument) {
    std::wstring result;
    result.reserve(argument.size() + 2);
    result += L'"';

    const size_t length = argument.size();

    for (size_t i = 0;; ++i) {
        size_t numberBackslashes = 0;

        // Count consecutive backslashes
        while (i < length && argument[i] == L'\\') {
            ++i;
            ++numberBackslashes;
        }

        // End of string
        if (i >= length) {
            // Escape all backslashes, but let the terminating double quotation mark we add below be interpreted as a metacharacter.
            result.append(numberBackslashes * 2, L'\\');
            break;
        } else if (argument[i] == L'"') { // Escape all backslashes and the following double quotation mark.
            result.append((numberBackslashes * 2) + 1, L'\\');
        } else { // Backslashes aren't special here.
            result.append(numberBackslashes, L'\\');
        }
        result += argument[i];
    }

    result += L'"';

    return result;
}


/**
 * True when \a argument would not survive the round trip unquoted. An empty
 * element must be quoted (otherwise it vanishes); whitespace and quotes are
 * the only other characters CommandLineToArgvW treats as structure.
 *
 * A lone backslash needs nothing: backslashes are only special immediately
 * before a quote, and there is no quote here to be before.
 */
bool NeedsWindowsCliQuoting(const std::wstring_view argument) {
    // An empty element has to be quoted, or it disappears from the round trip.
    return argument.empty() || argument.find_first_of(L" \t\n\v\"") != std::wstring_view::npos;
}


CString EscapeWindowsCliArguments(const CString& argument) {
    const std::wstring escaped = EscapeWindowsCliArgument(std::wstring_view(argument, argument.GetLength()));
    return {escaped.data(), static_cast<int>(escaped.size())};
}



}


export namespace tgit::wstr {


std::optional<std::wstring> LoadTextFile(const fs::path& filename) {
    if (!fs::exists(filename))
        return std::nullopt;

    auto f = std::ifstream{filename, std::ios::binary, _SH_DENYWR};
    if (!f.is_open()) {
        ::MessageBox(nullptr, wstr::CString(L"Could not open ") + filename.c_str(), L"TortoiseGit", MB_ICONERROR);
        return {};
    }
    // std::string{} for explicit rendering
    auto str = str::MultiByteToWideChar(std::string{std::istreambuf_iterator(f), {}});
    wstr::Replace(str, L"\r\n", L"\n");

    // Exactly one trailing newline. rfind(L'\n') cut at the last newline anywhere,
    // so a file without a trailing one lost its last line.
    str.erase(str.find_last_not_of(L'\n') + 1);
    str += L'\n';

    return str;
}


bool LoadTextFile(const CStringW& filename, CStringW& msg) {
    auto&& ret = LoadTextFile(fs::path{StringView{filename}.as_view()});
    if (!ret)
        return false;
    // Appends: callers assemble one message from several files.
    msg += str::to_atl(*ret);
    return true;
}

}


export namespace std {


// Lets std::format take a CString wherever it already takes a std::wstring.
//
// This is what makes std::format the right fix for a concatenation chain
// rather than a cosmetic rewrite of one. The chains in this codebase mix
// CString, std::wstring, wchar_t and const wchar_t*, and every conversion
// between them is a place to get it wrong - appending .c_str() to two of them
// silently produces "const wchar_t* + const wchar_t*", which is pointer
// arithmetic that compiles. std::format has no such failure mode: each
// argument is formatted independently, so there is no operator+ to resolve and
// no mixed-type expression to reason about.
//
// Explicit specializations for the flavor's CStrings, not the partial one
// constrained on IsATLCStringDuck this used to be. That one was never usable
// outside this module: MSVC did not find it from an importer (std::formattable<
// CString, wchar_t> was false in StringUtils, which imported wstr), and its body
// built one wchar_t from the whole string, so it had never been instantiated
// anywhere either. Keyed on the shim's aliases, so the NO_TGIT_MFC build of this
// module specializes for the MFC types and the ATL build for the ATL ones. Not
// `export`ed: a specialization of a std template is reached through the primary.
template <>
struct formatter<tgit::str::CStringW, wchar_t> : formatter<wstring_view, wchar_t> {
    auto format(const tgit::str::CStringW& value, auto& ctx) const {
        return formatter<wstring_view, wchar_t>::format(as_view(value), ctx);
    }
};



template <>
struct formatter<tgit::str::CStringA, wchar_t> : formatter<wstring_view, wchar_t> {
    auto format(const tgit::str::CStringA& value, auto& ctx) const {
        const auto widen = tgit::str::MultiByteToWideChar(value);
        return formatter<wstring_view, wchar_t>::format(widen, ctx);
    }
};



template <>
struct formatter<tgit::str::CStringW, char> : formatter<string_view> {
    auto format(const tgit::str::CStringW& value, auto& ctx) const {
        const auto narrow = tgit::str::WideCharToMultiByte(value);
        return formatter<string_view>::format(narrow, ctx);
    }
};



template <>
struct formatter<tgit::str::CStringA, char> : formatter<string_view> {
    auto format(const tgit::str::CStringA& value, auto& ctx) const {
        return formatter<string_view>::format(as_view(value), ctx);
    }
};



template <>
struct formatter<sloc_t, wchar_t> {
    bool with_func = false;


    constexpr auto parse(wformat_parse_context& ctx) {
        auto it = ctx.begin();
        // "{:f}" adds the function
        if (it != ctx.end() && *it == L'f') {
            with_func = true;
            ++it;
        }
        if (it != ctx.end() && *it != L'}')
            throw format_error("bad source_location spec");
        return it;
    }


    auto format(const sloc_t& loc, auto& ctx) const {
        if (with_func)
            return format_to(ctx.out(), L"{}({}): {}", CStringW(loc.file_name()), loc.line(), CStringW(loc.function_name()));
        else
            return format_to(ctx.out(), L"{}({})", CStringW(loc.file_name()), loc.line());
    }
};



static_assert(formattable<sloc_t, wchar_t>);
static_assert(same_as<decltype(format(L"{}", sloc_t{})), wstring>);
static_assert(same_as<decltype(format(L"{:f}", sloc_t{})), wstring>);


}
template <>
inline constexpr bool std::ranges::enable_borrowed_range<cstr_range_s> = true;
template <>
inline constexpr bool std::ranges::enable_borrowed_range<cwstr_range_s> = true;

// NOLINTEND(*-avoid-c-arrays,*-signed-bitwise)


export using tgit::str::str_view_cast;
