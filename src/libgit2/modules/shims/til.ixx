module;
#include <winrt/base.h>

// this is to detach <safeint.h>
#define WI_STL_FAIL_FAST_IF(condition) do { if (condition) { __fastfail(FAST_FAIL_INVALID_ARG); } } while (false) // NOLINT(*-macro-usage)
#include <wil/stl.h>
#include <wil/win32_helpers.h>
export module til;


import std;
import gsl;


export namespace wil {
	using ::wil::nonnull_zstring_view;
	using ::wil::nonnull_zwstring_view;
	using ::wil::basic_zstring_view;
	using ::wil::zstring_view;
	using ::wil::zwstring_view;
}


/// This is a representation of an API horizon.
/// We should validate all of our invariants here.
///
/// Kept, deliberately, past the wil trim: MAKESTRING (TortoiseShell) reads its
/// strings through LoadStringEx, and moving it to ::LoadStringW changes what it
/// returns for an over-long, NUL-bearing or ill-formed string and which language
/// it picks. That is a behaviour decision with its own commit, not a trim.
export namespace til {


using ::winrt::clock;
using sloc_t = std::source_location;
namespace fs = std::filesystem;


namespace literals {
	using std::literals::operator ""s;
	using std::literals::operator ""sv;
	using wil::literals::operator ""_zv;
}
using namespace literals;


// Win32
using RWND = std::remove_pointer_t<HWND>;
using RKEY = std::remove_pointer_t<HKEY>;
using RHANDLE = std::remove_pointer_t<HANDLE>;
using RINSTANCE = std::remove_pointer_t<HINSTANCE>;
using RWSTR = std::remove_pointer_t<LPWSTR>;

constexpr auto UIDToResID(const std::uint_fast32_t uID) { return MAKEINTRESOURCE((uID >> 4U) + 1); }
constexpr auto FirstNibble(const std::uint_fast32_t uID) { return uID & ((1U << 4U) - 1); }

template <typename ErrT>
using expect_nothing = std::expected<void, ErrT>;
using expect_no_hres = std::expected<void, winrt::hresult>;

template <class E>
struct ThrowIfError {
	explicit ThrowIfError(const std::expected<void, E>& r) {
		r.value();
	}
};


[[noreturn]] inline void THROW_LIVE_ERROR(const std::string_view what, const sloc_t loc)
{
	const DWORD err = ::GetLastError();
	throw std::system_error(win32_cast(err), std::system_category(), std::format("[{}:{}] {}", loc.file_name(), loc.line(), what));
}

inline void THROW_LIVE_ERROR_IF(const bool cond, const std::string_view what, const sloc_t loc = {})
{
	if (cond) THROW_LIVE_ERROR(what, loc);
}


static_assert(std::is_convertible_v<const std::string&, std::string_view>);
static_assert(std::is_convertible_v<const std::string&, const char*> == false);
static_assert(std::is_convertible_v<std::string_view, const std::string&> == false);


/// Every high surrogate is followed by a low one, and every low one follows a high one.
[[nodiscard]] constexpr bool IsWellFormedUtf16(const std::wstring_view s) noexcept {
	for (size_t i = 0; i < s.size(); ++i) {
		if (IS_LOW_SURROGATE(s.at(i)))
			return false; // low without a high
		if (IS_HIGH_SURROGATE(s.at(i)) && !(++i < s.size() && IS_LOW_SURROGATE(s.at(i)))) // NOLINT(*-inc-dec-in-conditions)
			return false; // high without a low
	}
	return true;
}


static_assert(IsWellFormedUtf16(L"a\xD83D\xDE00z")); // valid pair
// ReSharper disable CppStaticAssertFailure
static_assert(!IsWellFormedUtf16(L"a\xD83D")); // trailing high
static_assert(!IsWellFormedUtf16(L"\xDE00z")); // lone low
// ReSharper restore CppStaticAssertFailure

enum class CopyError : std::uint8_t { embedded_null, lone_surrogate, buffer_too_small };



/// Copies `source` into `dest` whole, NUL-terminated, as well-formed UTF-16, or not at all.
/// On failure `dest` holds "" (when it has room), never a partial or stale string.
[[nodiscard]] std::expected<void, CopyError>
CopyTerminated(const std::span<wchar_t> dest, const std::wstring_view source) noexcept {
	const auto fail = [&](CopyError e) {
		if (!dest.empty())
			dest.front() = L'\0';
		return std::unexpected(e);
	};

	if (source.contains(L'\0'))
		return fail(CopyError::embedded_null); // length == terminator
	if (!IsWellFormedUtf16(source))
		return fail(CopyError::lone_surrogate); // text, not WCHAR soup
	if (source.size() >= dest.size())
		return fail(CopyError::buffer_too_small); // room for the NUL

	*std::ranges::copy(source, dest.begin()).out = L'\0';
	return {};
}


std::wstring_view get_string_resource(const UINT uID, const std::optional<HINSTANCE> oInstance = {}, const WORD wLanguage = LANG_USER_DEFAULT) {
	auto pCurrentStr = [&] -> std::wstring_view {
		// A string table is stored in blocks of 16: block (uID / 16) + 1, slot uID % 16.
		const auto* const blockResId = MAKEINTRESOURCE((uID >> 4U) + 1);
		auto* const hInstance = oInstance.value_or(nullptr);
		HRSRC hResInfo = FindResourceEx(hInstance, RT_STRING, blockResId, wLanguage);
		if (!hResInfo) {
			//try the default language before giving up!
			hResInfo = FindResource(hInstance, blockResId, RT_STRING);
			if (!hResInfo)
				return {};
		}

		const HGLOBAL hResData = LoadResource(hInstance, hResInfo);
		if (!hResData)
			return {};
		const auto bytes = ::SizeofResource(hInstance, hResInfo);
		if (!bytes)
			return {};
		const auto* const resVoidp = LockResource(hResData);
		if (!resVoidp)
			return {};
		return {static_cast<const wchar_t*>(resVoidp), bytes / sizeof(wchar_t)};
	}();


	// 5. Index into the block to find the precise string slot (4 first bits, norm 0 to 15)
	const auto stringIndexWithinBlock = uID & ((1U << 4U) - 1);

	// Iterate through the variable-length strings ahead of our target slot
	for (auto i = 0U; i < stringIndexWithinBlock; ++i) {
		// Each entry starts with a WORD length prefix, followed by the characters
		const auto len = pCurrentStr.front();
		pCurrentStr.remove_prefix(sizeof(len) + len);
	}

	// Extract the target length and data pointer
	const WORD targetLen = pCurrentStr.front();
	if (!targetLen)
		return {}; // Slot is empty (explicitly null string in the table)
	pCurrentStr = pCurrentStr.substr(1, targetLen);

	// Return a zero-copy view directly into the PE module space
	return pCurrentStr;
}


size_t LoadStringEx(const HINSTANCE& hInstance, const UINT uID, const std::span<wchar_t> lpBuffer, const WORD wLanguage) {
	if (lpBuffer.empty())
		return 0;
	*lpBuffer.begin() = L'\0';

	auto&& resView = get_string_resource(uID, hInstance, wLanguage);
	auto&& r = CopyTerminated(lpBuffer, resView);
	if (!r)
		return 0;

	return resView.size();
}




void reset_proc_locale() {std::setlocale(LC_ALL, "");}


template <auto InitFn, auto FreeFn>
class scoped_lib {
	bool m_active;
public:
	scoped_lib() : m_active(InitFn() >= 0) {}
	~scoped_lib() { if (m_active) FreeFn(); }
	scoped_lib(scoped_lib&& o) noexcept : m_active(std::exchange(o.m_active, false)) {}
	scoped_lib& operator=(scoped_lib&&) = delete;
	scoped_lib(const scoped_lib&) = delete;
};


}
export using namespace til::literals;