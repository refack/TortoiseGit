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
import str_utils;

using namespace std::literals;
using namespace tgit;
using namespace concepts;


export namespace ATL {


const auto* begin(const IsATLCStringDuck auto& s) noexcept {
	return s.GetString();
}
const auto* end(const IsATLCStringDuck auto& s) noexcept {
	return s.GetString() + s.GetLength();
}

static_assert(std::ranges::range<str::CStringW>);

size_t size(const IsATLCStringDuck auto& s) noexcept {
	return size_t_cast(s.GetLength());
}
ptrdiff_t ssize(const IsATLCStringDuck auto& s) noexcept {
	return s.GetLength();
}
auto find(const str::IsATLCStringDuck auto& text, auto ch) noexcept {
	const int pos = text.Find(ch);
	return pos < 0 ? end(text) : begin(text) + pos;
}

static_assert(requires(str::CStringW& text) { std::ranges::begin(text); }); // literally "does this compile"
static_assert(requires(str::CStringW& text) { std::ranges::end(text); }); // literally "does this compile"

static_assert(requires(str::CStringW& text, wchar_t n) { std::ranges::find(text, n); }); // literally "does this compile"


}


export namespace grist {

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


constexpr bool is_ascii(character auto c) noexcept {
	return static_cast<std::make_unsigned_t<decltype(c)>>(c) < 0x80U;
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
bool is_alphanum_char(const char ch)    noexcept { return std::isalnum(static_cast<unsigned char>(ch)) != 0; }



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

template <std::integral CharT>
constexpr bool has_url_prefix(const std::basic_string_view<CharT> text)
{
	return std::ranges::any_of(ASCII_URL_PREFIXES, [&](std::string_view prefix) {
		return std::ranges::starts_with(text, prefix, {}, {}, [](char c) { return CharT(c); });
	});
}

template <IsTCompString StrT>
bool IsUrlOrEmail(const StrT& sText) {
	using traits = StringViewTraits<StrT>;
	using char_type = traits::char_type;

	const auto text_sv = str::as_view(sText);

	if (!is_URL(text_sv)) {
		const auto atpos = text_sv.find(char_type{'@'});
		if (atpos <= 0)
			return false;
		if (text_sv.find(char_type{'.'}, atpos) <= atpos + 1) // a dot must follow after the @, but not directly after it
			return false;
		if (text_sv.find(char_type{':'}, atpos) < 0) // do not detect git@example.com:something as an email address
			return true;
		return false;
	}
	const bool ret = has_url_prefix(text_sv);
	return ret;
}


constexpr bool is_strippable(std::integral auto chr) noexcept {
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
	const auto len = msg_sv.size();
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
std::vector<CHARRANGE> FindURLMatches(const IsTCompString auto& msg) {
	std::vector<CHARRANGE> result;

	FindURLMatches(
		msg,
		[](const auto&, auto& i) { ++i; },
		[&result](const int start, const int end) {
			const CHARRANGE range = { .cpMin = start, .cpMax = end };
			result.push_back(range);
		}
	);

	return result;
}


}
// NOLINTEND(*-avoid-c-arrays,*-signed-bitwise)