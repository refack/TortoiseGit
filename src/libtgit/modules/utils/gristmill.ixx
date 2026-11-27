module;
#include <richedit.h>
#include <Windows.h>
#include <shlwapi.h>
#include <atlstr.h>


// NOLINTBEGIN(*-avoid-c-arrays,*-signed-bitwise)
export module grist;
import std;
import gsl;
import til;
export import str_utils;

using namespace std::literals;
using namespace tgit;
using namespace concepts;


export namespace grist {
using ATL::size;
using ATL::ssize;
using ATL::begin;
using ATL::end;
using ATL::find;

using char_range_vector = std::vector<CHARRANGE>;

template <typename CharT>
concept character =
	std::same_as<std::remove_cv_t<CharT>, char> ||
	std::same_as<std::remove_cv_t<CharT>, wchar_t> ||
	std::same_as<std::remove_cv_t<CharT>, char8_t> ||
	std::same_as<std::remove_cv_t<CharT>, char16_t> ||
	std::same_as<std::remove_cv_t<CharT>, char32_t>;


template <typename CharT>
concept string_char = std::integral<CharT> && !std::same_as<std::remove_cv_t<CharT>, bool> &&
	requires { typename std::char_traits<std::remove_cv_t<CharT>>::char_type; };


template <character CharT>
constexpr bool is_ascii(CharT c) noexcept {
	return static_cast<std::make_unsigned_t<CharT>>(c) < 0x80U;
}


template <std::ranges::input_range RangeT>
	requires character<std::ranges::range_value_t<RangeT>>
constexpr bool is_ascii_str(RangeT&& str) noexcept {
	return std::ranges::all_of(str, [](auto c) { return is_ascii(c); });
}


static_assert(std::is_same_v<std::ranges::range_value_t<std::wstring>, wchar_t>);
static_assert(std::is_same_v<std::ranges::range_value_t<ATL::CStringA>, char>);
static_assert(requires(str::CStringW& text) { std::ranges::begin(text); });
static_assert(requires(str::CStringW& text) { std::ranges::end(text); });



constexpr void AdvanceUTF8(const wil::zstring_view str, ptrdiff_t& pos) noexcept {
	if ((str[pos] & 0xE0) == 0xC0) {
		// utf8 2-byte sequence
		pos += 2;
	} else if ((str[pos] & 0xF0) == 0xE0) {
		// utf8 3-byte sequence
		pos += 3;
	} else if ((str[pos] & 0xF8) == 0xF0) {
		// utf8 4-byte sequence
		pos += 4;
	} else {
		pos++;
	}
}
static_assert([] { ptrdiff_t p = 0; AdvanceUTF8("\xC3\xA9x", p); return p; }() == 2);



bool is_style_match(const wil::zstring_view line, const size_t pos, const size_t upos, const std::wstring_view wide) noexcept {
	return line[pos + 1] != 0
		&& upos + 1 < wide.size() && IsCharAlphaNumericW(wide[upos + 1])
		&& (upos == 0 || !IsCharAlphaNumericW(wide[upos - 1]));
}



bool is_alphanum_char(const wchar_t ch) noexcept { return std::iswalnum(ch) != 0; }
bool is_alphanum_char(const char ch)    noexcept { return std::isalnum(ch) != 0; }

bool is_alpha_achar(const wchar_t ch) noexcept { return is_ascii(ch) && std::iswalpha(ch) != 0; }
bool is_alpha_achar(const char ch)    noexcept { return is_ascii(ch) && std::isalpha(ch) != 0; }



bool is_URL_char(const character auto ch) {
	static_assert('_' == L'_', "This method expects that char and wchar_t literals are comparable for ASCII characters");
	return is_alphanum_char(ch) ||
	ch == '_' || ch == '/' || ch == ';' || ch == '?' || ch == '&' || ch == '=' ||
	ch == '%' || ch == ':' || ch == '.' || ch == '#' || ch == '-' || ch == '+' ||
	ch == '|' || ch == '>' || ch == '<' || ch == '!' || ch == '@' || ch == '~';
}


bool is_URL(const TStrOfWide auto& sText) { return ::PathIsURLW(str::to_atl(sText)); }
bool is_URL(const TStrOfChar auto& sText) { return ::PathIsURLA(str::to_atl(sText)); }


constexpr auto ASCII_URL_PREFIXES = std::array{ "http://"sv, "https://"sv, "git://"sv, "ftp://"sv, "file://"sv, "mailto:"sv };
constexpr auto ASCII_URL_PREFIXES_MAX_LENGTH = std::ranges::max(ASCII_URL_PREFIXES, {}, &std::string_view::size).size();

template <IsTCompString TStr, typename CharT = std::ranges::range_value_t<TStr>>
constexpr bool has_url_prefix(const TStr& text_dyn) {
	return std::ranges::any_of(ASCII_URL_PREFIXES, [&](std::string_view prefix) {
		return std::ranges::starts_with(text_dyn, prefix, {}, {}, [](char c) { return CharT(c); });
	});
}

template <IsTCompString TStr, typename CharT = std::ranges::range_value_t<TStr>>
bool IsUrlOrEmail(const TStr& text_raw) {
	const auto text_sv = str::as_view(text_raw);

	if (!is_URL(text_sv)) {
		const auto atpos = text_sv.find(CharT{'@'});
		if (atpos <= 0)
			return false;
		if (text_sv.find(CharT{'.'}, atpos) <= atpos + 1) // a dot must follow after the @, but not directly after it
			return false;
		if (text_sv.find(CharT{':'}, atpos) < 0) // do not detect git@example.com:something as an email address
			return true;
		return false;
	}
	const bool ret = has_url_prefix(text_raw);
	return ret;
}


template <IsTCompString TStr>
constexpr bool has_winpath_prefix(const TStr& text_raw) {
	const auto text = std::span(text_raw);
	return text.size() >= 2 && grist::is_alpha_achar(text[0]) && text[1] == ':';
}
static_assert(requires(str::CStringW& text) { has_winpath_prefix(text); });
static_assert(requires(str::CStringA& text) { has_winpath_prefix(text); });


template <IsTCompString TStr>
constexpr bool has_pathuri_prefix(const TStr& text) {
	return has_winpath_prefix(text) || has_url_prefix(text);
}

static_assert(requires(str::CStringW& text) { has_url_prefix(text); });
static_assert(requires(str::CStringW& text) { has_pathuri_prefix(text); });


constexpr bool is_strippable(character auto chr) noexcept {
	switch (chr) {
	case '.':
	case '-':
	case '?':
	case ';':
	case ':':
	case '>':
	case '<':
	case '!':
		return true;
	default:
		return false;
	}
}


template <
	IsTCompString StrT,
	std::invocable<const StrT&, ptrdiff_t&> AdvanceCharacterFunc,
	std::invocable<const ptrdiff_t, const ptrdiff_t> FoundRangeCallback
>
void FindURLMatches(const StrT& msg, AdvanceCharacterFunc advanceCharacter, FoundRangeCallback callback) {
	const auto msg_sv = str::as_view(msg);
	const auto len = std::ssize(msg_sv);
	ptrdiff_t starturl = -1;
	for (auto i = 0LL; i <= len; advanceCharacter(msg, i)) {
		if ((i < len) && is_URL_char(msg_sv.at(i))) {
			if (starturl < 0)
				starturl = i;
			continue;
		}

		if (starturl < 0)
			continue;

		bool strip = true;
		if (msg_sv.at(starturl) == '<' && i < len) // try to detect and do not strip URLs put within <>
		{
			while (starturl <= i && msg_sv.at(starturl) == '<') // strip leading '<'
				++starturl;
			strip = false;
			i = starturl;
			while (i < len && msg_sv.at(i) != '\r' && msg_sv.at(i) != '\n' && msg_sv.at(i) != '>') // find first '>' or new line after resetting i to start position
				advanceCharacter(msg, i);
		}

		auto end = i;
		while (strip && end - 1 > starturl && is_strippable(msg_sv.at(end - 1)))
			--end;

		if (!IsUrlOrEmail(msg_sv.substr(starturl, end - starturl))) {
			starturl = -1;
			continue;
		}

		callback(starturl, end);

		starturl = -1;
	}
}


/**
* implements URL searching with the same logic as CSciEdit::StyleURLs
*/
char_range_vector FindURLMatches(const IsTCompString auto& msg) {
	char_range_vector result;

	FindURLMatches(
		msg,
		[](const auto&, auto& i) { ++i; },
		[&result](const auto start, const auto end) { result.push_back({ .cpMin = win32_cast(start), .cpMax = win32_cast(end) }); }
	);

	return result;
}


}
export using grist::char_range_vector;
// NOLINTEND(*-avoid-c-arrays,*-signed-bitwise)