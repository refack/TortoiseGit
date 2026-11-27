module;
#include <stdexcept>

#include <wil/resource.h>
#include <wil/filesystem.h>
#include <wil/registry.h>
#include <wil/com.h>				// com_ptr_nothrow: what CComPtr was, with no ATL header

#include <ShlObj.h>					// SHGetKnownFolderPath, FOLDERID_*, REFKNOWNFOLDERID
#include <Shlwapi.h>				// PathCompactPathEx, for the fs::path formatter's "{:>N}"
#include <Uxtheme.h>

#pragma comment(lib, "Shlwapi.lib")	// PathCompactPathEx
export module wil;



export import std;
export import gsl;
export import str_utils;
export import invarients;			// LatchObjectFormat; invarients imports only std, so this stays acyclic
export import til;


using sloc_t = std::source_location;
using fs_path = std::filesystem::path;
using namespace tgit;
using namespace til::literals;



// NOLINTBEGIN(cert-dcl58-cpp)
export namespace std {

template <>
struct formatter<sloc_t, char> {
    bool with_func = false;


    constexpr auto parse(std::format_parse_context& ctx) {
        auto it = ctx.begin();
        // "{:f}" adds the function
        if (it != ctx.end() && *it == 'f') {
            with_func = true;
            ++it;
        } // "{:f}" adds the function
        if (it != ctx.end() && *it != '}') throw std::format_error("bad source_location spec");
        return it;
    }


    auto format(const sloc_t& loc, auto& ctx) const {
        if (with_func)
            return std::format_to(ctx.out(), "{}({}): {}", loc.file_name(), loc.line(), loc.function_name());
        else
            return std::format_to(ctx.out(), "{}({})", loc.file_name(), loc.line());
    }
};



static_assert(std::formattable<sloc_t, char>);



#ifndef __cpp_lib_format_path
template <>
struct formatter<fs_path, wchar_t> {
    bool generic = false; // "{:g}" prints generic (P2845 spells it the same)
    size_t max_width = 0; // "{:>N}" compacts via PathCompactPathEx to fit N columns; 0 compacts nothing
    size_t width_arg = std::variant_npos; // "{:>{}}" takes N from the next format argument
    // NB: P2845's '>' is right-align padding, the opposite job; revisit the call sites when this block dies.

    constexpr auto parse(std::wformat_parse_context& ctx) {
        auto it = ctx.begin();
        if (it != ctx.end() && *it == L'g') {
            generic = true;
            ++it;
        } // "{:g}" prints generic
        if (it != ctx.end() && *it == L'>') {
            ++it;
            if (it != ctx.end() && *it == L'{') {
                ++it;
                width_arg = ctx.next_arg_id(); // this MSVC predates P2757's check_dynamic_spec_integral; the type check is at runtime below
                if (it == ctx.end() || *it != L'}') throw std::format_error("bad path spec");
                ++it;
            } else {
                if (it == ctx.end() || *it < L'0' || L'9' < *it) throw std::format_error("bad path spec");
                for (; it != ctx.end() && L'0' <= *it && *it <= L'9'; ++it)
                    max_width = (max_width * 10) + static_cast<size_t>(*it - L'0');
            }
        }
        if (it != ctx.end() && *it != L'}') throw std::format_error("bad path spec");
        return it;
    }


    auto format(const fs_path& path, auto& ctx) const {
        auto pathstr = generic ? path.generic_wstring() : path.wstring();
        auto cch_max = max_width;
        if (width_arg != std::variant_npos)
            cch_max = visit_format_arg([]<class T>(const T& n) -> size_t {
                                           if constexpr (std::integral<T> && !std::same_as<T, bool> && !std::same_as<T, wchar_t>)
                                               return n > 0 ? static_cast<size_t>(n) : 0;
                                           else
                                               throw std::format_error("path width is not an integer");
                                       },
                                       ctx.arg(width_arg)
            );
        if (cch_max && cch_max <= pathstr.size()) { // cch_max counts the NUL, so exactly cch_max chars don't fit either
            std::wstring compacted;
            compacted.resize_and_overwrite(cch_max, [&pathstr](const std::wstring::pointer buf_data, const size_t buf_size) {
                return PathCompactPathEx(buf_data, pathstr.c_str(), win32_cast(buf_size), 0) ? std::wstring_view{buf_data}.size() : 0;
            });
            pathstr = std::move(compacted);
        }
        return std::format_to(ctx.out(), L"{}", pathstr);
    }
};



static_assert(std::formattable<fs_path, wchar_t>);
static_assert(std::same_as<decltype(std::format(L"{}", fs_path{".."})), std::wstring>);
static_assert(std::same_as<decltype(std::format(L"{}", fs_path{L".."})), std::wstring>);
static_assert(std::same_as<decltype(std::format(L"{:g>40}", fs_path{L".."})), std::wstring>);
static_assert(std::same_as<decltype(std::format(L"{:>{}}", fs_path{L".."}, 40)), std::wstring>);
static_assert(!std::same_as<decltype(std::format("{}", fs_path{L".."})), std::wstring>);
#endif



using ::std::runtime_error;

}
// NOLINTEND(cert-dcl58-cpp)



// Not exported: the body both text overloads of make_moveable_hglobal share.
namespace wil::tgit_details {
/// A GMEM_MOVEABLE block holding \a text and a terminating NUL that this writes
/// itself. The view need not be NUL-terminated - the previous version copied
/// text.size() + 1 characters, reading one past the end of every view that was
/// not.
template <class CharT>
unique_hglobal make_moveable_text(const std::basic_string_view<CharT> text, const sloc_t loc = sloc_t::current()) {
    const auto bytes = std::as_bytes(std::span(text.data(), text.size()));
    auto block = unique_hglobal{::GlobalAlloc(GMEM_MOVEABLE, bytes.size() + sizeof(CharT))};
    til::THROW_LIVE_ERROR_IF(!block, "WIN32::GlobalAlloc(GMEM_MOVEABLE) failed", loc);

    auto* const target = static_cast<std::byte*>(::GlobalLock(block.get()));
    til::THROW_LIVE_ERROR_IF(!target, "WIN32::GlobalLock failed", loc);

    std::ranges::fill_n(std::ranges::copy(bytes, target).out, sizeof(CharT), std::byte{0});
    ::GlobalUnlock(block.get());
    return block;
}
}



export namespace wil {

namespace fs = std::filesystem;

using ::wil::GetEnvironmentVariableW;
// The R* pointee aliases (RWND, RKEY, RHANDLE, RINSTANCE, RWSTR), file_ticks,
// expect_nothing/expect_no_hres/ThrowIfError, the wil::winrt re-exports and the
// CAuto* handle aliases are gone: they renamed Win32, std or winrt types. Spell
// HWND, HKEY, HANDLE, HINSTANCE, ::winrt::clock and unique_handle/unique_file.

// wil
using wil::ArgvToCommandLine;
// The flags and the operators DEFINE_ENUM_FLAG_OPERATORS put beside them in
// namespace wil travel together: without the operators, `a | b` on two
// re-exported enumerators finds no viable overload in an importer.
using wil::ArgvToCommandLineFlags;
using wil::operator|;
using wil::operator|=;
using wil::operator&;
using wil::operator&=;
using wil::operator^;
using wil::operator^=;
using wil::operator~;
using wil::unique_any;
using wil::unique_hfile;
using wil::unique_cotaskmem_string;
using wil::unique_hlocal_string;
using wil::unique_file;
using wil::unique_hicon;
using wil::unique_handle;
using wil::unique_hmodule;
using wil::unique_struct;
using wil::unique_hdc;
using wil::unique_hbitmap;
using wil::scope_exit;
// COM owners. The nothrow flavor only: CComPtr never threw, and the throwing
// policies reach wil's failure reporting, whose strsafe statics cannot cross an
// import (C2129, see the note below). Spell .get() / .put(); create instances
// with ::CoCreateInstance(..., IID_PPV_ARGS(p.put())).
using wil::com_ptr_nothrow;
// NOT re-exported: wil::TryGetEnvironmentVariableW, wil::reg::try_get_value_dword,
// wil::reg::try_get_value_string. They are inline in wil's headers and their
// failure-reporting path calls strsafe.h's `static` functions, which cannot cross
// a module boundary: an importer without a textual <strsafe.h> fails with C2129
// ("static function 'StringValidateDestW' declared but not defined"). Use the
// wrappers below instead (TryGetEnvironmentVariable, reg::try_get_dword,
// reg::try_get_string), whose bodies are compiled once, here.


// Clipboard - what CClipboardHelper was
using wil::unique_close_clipboard_call;
using wil::open_clipboard;
using wil::unique_hglobal;
using wil::open_file;
using wil::GetFileInfo;
using wil::ResultException;
using wil::make_range;
using wil::GetDC;

// WIN32 Whole Environment Block;
using unique_environment_block = wil::unique_any<wchar_t*, decltype(FreeEnvironmentStringsW), FreeEnvironmentStringsW>;



// Registry. There is no TortoiseGit default here any more: the get_value_* /
// set_value_string wrappers that silently read HKCU\Software\TortoiseGit are gone,
// and every caller names its root and subkey (Registry::TortoiseGitKey owns the
// TortoiseGit one). A missing value is an empty optional; the caller's value_or
// is its default, so no default can be a null pointer (CLAUDE.md failure mode 5).
namespace reg {
/// HKCU\<this> (and HKLM\<this>) is where TortoiseGit keeps its settings.
/// NUL-terminated by construction, so it can go straight to a Win32 API.
constexpr auto TortoiseGitKey = L"Software\\TortoiseGit"_zv;
constexpr auto REG_SW_WINNT_CURVER = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"_zv;


// The stock writers. Each takes the root and subkey explicitly.
using wil::reg::set_value_string_nothrow;
using wil::reg::set_value_dword_nothrow;
using wil::reg::open_unique_key;
using wil::reg::key_iterator;
using wil::reg::value_iterator;
using reg_view_tgit = wil::reg::reg_view_details::reg_view_t<err_returncode_policy>;

static_assert(std::is_convertible_v<PCWSTR, std::wstring_view>);
static_assert(std::is_convertible_v<std::wstring, std::wstring_view>);
static_assert(std::is_convertible_v<std::wstring_view, std::wstring> == false);


til::expect_no_hres set_value_dword_expected(const HKEY& key, const wil::zwstring_view subkey, const wil::zwstring_view value_name,
                                             const uint32_t data) noexcept {
    auto&& ret = ::wil::reg::set_value_nothrow(key, subkey.data(), value_name.data(), data);
    if (ret)
        return std::unexpected{ret};
    return {};
}


til::expect_no_hres set_value_string_expected(const HKEY& key, const wil::zwstring_view subkey, const wil::zwstring_view value_name,
                                              const std::wstring& data) noexcept {
    auto&& ret = ::wil::reg::set_value_nothrow(key, subkey.data(), value_name.data(), data);
    if (ret)
        return std::unexpected{ret};

    return {};
}



/// wil::reg::try_get_value_dword(root, subkey, name), compiled in this module
/// (see the note at the re-exports). Empty when the value is absent; throws
/// wil::ResultException on any other failure, exactly as wil's does.
std::optional<std::uint32_t> try_get_dword(const HKEY& root, const wil::zwstring_view subkey, const wil::zwstring_view name) {
    return try_get_value_dword(root, subkey.data(), name.data());
}


bool get_bool(const HKEY& root, const wil::zwstring_view subkey, const wil::zwstring_view name, const bool def) {
    auto&& temp = try_get_dword(root, subkey.data(), name.data());
    return temp ? *temp : def;
}


/// wil::reg::try_get_value_string(root, subkey, name), compiled in this module.
/// Same contract as try_get_dword.
std::optional<std::wstring> try_get_string(const HKEY& root, const wil::zwstring_view subkey, const wil::zwstring_view name) {
    return try_get_value_string(root, subkey.data(), name.data());
}



#pragma region TGit shortcuts

std::optional<std::wstring> try_get_both_string(const wil::zwstring_view subkey, const wil::zwstring_view name) {
    auto value = try_get_string(HKEY_CURRENT_USER, subkey, name);
    if (!value)
        value = try_get_string(HKEY_LOCAL_MACHINE, subkey, name);
    return value;
}


std::optional<DWORD> try_get_both_dword(const wil::zwstring_view subkey, const wil::zwstring_view name) {
    auto value = wil::reg::try_get_dword(HKEY_CURRENT_USER, subkey, name);
    if (!value)
        value = wil::reg::try_get_dword(HKEY_LOCAL_MACHINE, subkey, name);

    return value;
}


std::optional<std::wstring> try_get_tgit_string(const wil::zwstring_view name) {
    return try_get_both_string(TortoiseGitKey, name);
}


std::optional<DWORD> try_get_both_bool(const wil::zwstring_view subkey, const wil::zwstring_view name) {
    return wil::reg::try_get_both_dword(subkey, name);
}


std::optional<DWORD> try_get_tgit_dword(const wil::zwstring_view name) {
    return wil::reg::try_get_both_dword(TortoiseGitKey, name);
}


std::optional<bool> try_get_tgit_bool(const wil::zwstring_view name) {
    return try_get_tgit_dword(name);
}


til::expect_no_hres set_tgit_string(const HKEY& root, const wil::zwstring_view name, const wil::zwstring_view data) {
    auto ret = wil::reg::set_value_nothrow(root, TortoiseGitKey.data(), name.data(), std::wstring{data});
    if (ret)
        return std::unexpected{ret};
    return {};
}


auto set_tgit_user_string(const wil::zwstring_view name, const wil::zwstring_view data) {
    return set_tgit_string(HKEY_CURRENT_USER, name, data);
}


auto set_tgit_machine_string(const wil::zwstring_view name, const wil::zwstring_view data) {
    return set_tgit_string(HKEY_LOCAL_MACHINE, name, data);
}


til::expect_no_hres set_tgit_dword(const HKEY& root, const wil::zwstring_view name, const DWORD data) {
    HRESULT ret = wil::reg::set_value_nothrow(root, TortoiseGitKey.data(), name.data(), data);
    return til::expect_no_hres(std::unexpect, ret);
}


auto set_tgit_user_dword(const wil::zwstring_view name, const DWORD data) {
    return set_tgit_dword(HKEY_CURRENT_USER, name, data);
}


auto set_tgit_machine_dword(const wil::zwstring_view name, const DWORD data) {
    return set_tgit_dword(HKEY_LOCAL_MACHINE, name, data);
}


til::expect_no_hres delete_tgit_value(const wil::zwstring_view name) {
    {
        const auto regview = reg_view_tgit{HKEY_CURRENT_USER};
        const auto maybe_user = regview.try_get_value<PCWSTR>(TortoiseGitKey.data(), name.data());
        if (maybe_user.has_value()) {
            auto ret = regview.delete_value(TortoiseGitKey.data(), name.data());
            if (ret != 0)
                return std::unexpected{ret};
        }
    }

    {
        const auto regview = reg_view_tgit{HKEY_LOCAL_MACHINE};
        const auto maybe_user = regview.try_get_value<PCWSTR>(TortoiseGitKey.data(), name.data());
        if (maybe_user.has_value()) {
            auto ret = regview.delete_value(TortoiseGitKey.data(), name.data());
            if (ret != 0)
                return std::unexpected{ret};
        }
    }

    return {};
}


// std::vector<std::wstring> getValues(const HKEY& m_base, std::wstring sub) {
// 	auto ret = std::vector<std::wstring>{};
// 	auto k = wil::reg::open_unique_key(m_base, sub.c_str());
// 	for (const auto& val : wil::make_range(wil::reg::value_iterator{k}, wil::reg::value_iterator{}))
// 	{
// 		// val is wil::reg::value_iterator_data<std::wstring>
// 		const std::wstring& name = val.name; // Value name (sized automatically)
// 		const DWORD type = val.type;         // e.g., REG_SZ, REG_DWORD
//
// 		if (type == REG_SZ)
// 		{
// 			auto data = wil::reg::try_get_value_string(hKey, name.c_str());
// 		}
// 	}
// 	{
//
// 	}
// }
//
// bool CRegistryKey::getValues(std::vector<reg_string_t>& values)
// {
// 	values.clear();
//
// 	auto k = wil::reg::open_unique_key(m_base, m_path.c_str());
// 	for (const auto& [value, type] : wil::make_range(wil::reg::value_iterator{k.get()}, {})) {
// 		values.emplace_back(value);
// 	}
//
// 	return !values.empty();
// }
#pragma endregion


}



/// A most-recently-used list of strings (commit messages, log ranges), kept as
/// one REG_MULTI_SZ value under HKEY_CURRENT_USER. It replaces Utils\RegHistory.h,
/// which stored one REG_SZ value per entry (<name>0, <name>1, ...) and wrote them
/// one at a time. Load still reads that layout when the REG_MULTI_SZ value is
/// absent, and Save removes it, so an upgrade keeps the user's history.
///
/// The bodies are compiled here, not in the importer, for the same reason as the
/// reg wrappers above. A registry failure is not an error to the caller: an
/// unreadable history loads empty, and a failed write makes Save return false.
class CRegHistory {
    static constexpr auto DEFAULT_HISTORY_DEPTH = 25;
    std::wstring m_subkey;
    std::wstring m_name;
    std::vector<std::wstring> m_entries;
    size_t m_maxEntries = DEFAULT_HISTORY_DEPTH;


    void Truncate() {
        if (m_entries.size() > m_maxEntries)
            m_entries.resize(m_maxEntries);
    }


    [[nodiscard]] std::wstring LegacyValueName(const size_t n) const {
        return std::format(L"{}{}", m_name, n);
    }

public:
    /// Reads the history stored as value \a name under HKCU\ \a subkey, e.g.
    /// ("Software\\TortoiseGit\\History\\merge", "logmsgs"). With an empty
    /// argument this does nothing, and the history stays unbound (Save fails).
    void Load() {
        m_entries.clear();

        const HRESULT hr = ResultFromException([&] {
            // ReSharper disable once CppLocalVariableMayBeConst
            if (auto entries =
                wil::reg::try_get_value_multistring(HKEY_CURRENT_USER, m_subkey.c_str(), m_name.c_str())) {
                m_entries = std::move(*entries);
                return;
            }
            for (size_t n = 0; n < m_maxEntries; ++n) {
                auto entry = wil::reg::try_get_value_string(
                    HKEY_CURRENT_USER,
                    m_subkey.c_str(),
                    LegacyValueName(n).c_str()
                );
                if (!entry || entry->empty())
                    break;
                m_entries.push_back(std::move(*entry));
            }
        });
        if (FAILED(hr))
            m_entries.clear();
        // wil reads a REG_MULTI_SZ holding no strings back as one empty string.
        std::erase_if(m_entries, [](const std::wstring& entry) { return entry.empty(); });
        Truncate();
    }


    void Load(std::wstring&& subkey, std::wstring&& name) {
        if (subkey.empty() || name.empty())
            return;
        m_subkey = std::move(subkey);
        m_name = std::move(name);
        this->Load();
    }


    /// Writes the history in one call, then removes the legacy per-entry values.
    [[nodiscard]] bool Save() const {
        if (m_subkey.empty())
            return false;
        const HRESULT hr = ResultFromException([&] {
            wil::reg::set_value_multistring(HKEY_CURRENT_USER, m_subkey.c_str(), m_name.c_str(), m_entries);
        });
        if (FAILED(hr))
            return false;
        // The legacy values run contiguously from <name>0. Once they are gone this is one failing call per Save.
        constexpr auto ARBITRARY_ROOF = 100;
        for (size_t n = 0; n < ARBITRARY_ROOF; ++n) {
            auto&& ret = ::RegDeleteKeyValueW(HKEY_CURRENT_USER, m_subkey.c_str(), LegacyValueName(n).c_str());
            if (ret != ERROR_SUCCESS)
                break;
        }
        return true;
    }


    /// Moves \a text to the front of the list, adding it if it is not there yet.
    /// Reloads first, so an entry another dialog saved in the meantime is kept.
    /// Returns true when \a text was new.
    bool AddEntry(const wil::zwstring_view text) {
        if (text.empty())
            return false;
        if (!m_subkey.empty())
            Load();

        const auto existing = std::ranges::find(m_entries, text);
        const bool added = existing == m_entries.end();
        if (!added)
            m_entries.erase(existing);
        m_entries.emplace(m_entries.begin(), text);
        Truncate();
        return added;
    }


    void RemoveEntry(const size_t pos) {
        if (pos < m_entries.size())
            m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(pos));
    }


    /// The most entries kept. The default is 25.
    void SetMaxHistoryItems(const size_t maxEntries) {
        m_maxEntries = maxEntries;
        Truncate();
    }


    [[nodiscard]] size_t GetCount() const { return m_entries.size(); }
    [[nodiscard]] bool IsEmpty() const { return m_entries.empty(); }
    [[nodiscard]] const std::wstring& GetEntry(const size_t pos) const { return m_entries[pos]; }
};



/// open_clipboard, retried: OpenClipboard fails while another process holds the
/// clipboard, which it usually does only briefly. Up to 8 tries, 1 ms doubling,
/// at most 127 ms in all. Test the result with `if (!clipboard)`; keep it in a
/// variable scoped to the whole operation, like an if-init-statement testing
/// for validity, or the it closes before anything is written to it.
unique_close_clipboard_call open_clipboard_retrying(const HWND& owner) {
    constexpr auto NUM_RETRY_CALLS = 8;
    for (auto attempt = 0U; attempt < NUM_RETRY_CALLS; ++attempt) {
        if (attempt > 0)
            ::Sleep(1U << (attempt - 1));
        if (auto clipboard = open_clipboard(owner); clipboard)
            return clipboard;
    }
    // Explicitly false: a default-constructed unique_call *does* call CloseClipboard.
    return unique_close_clipboard_call{false};
}


/// A GMEM_MOVEABLE block holding a copy of \a bytes - the form SetClipboardData
/// and STGMEDIUM::hGlobal take. Empty on failure. Once the receiver takes it
/// (SetClipboardData succeeded, or it went into an STGMEDIUM), call release();
/// until then this frees it on every early return.
///
/// Takes bytes rather than (pointer, size) so that no caller multiplies a count
/// by sizeof: std::as_bytes(std::span(...)) does that for an object that already
/// exists, which is what replaces the SizeTMult/SizeTAdd overflow checks.
unique_hglobal make_moveable_hglobal(const std::span<const std::byte> bytes) {
    unique_hglobal block{::GlobalAlloc(GMEM_MOVEABLE, bytes.size())};
    if (!block)
        return {};
    void* const target = ::GlobalLock(block.get());
    if (!target)
        return {};
    std::ranges::copy(bytes, static_cast<std::byte*>(target));
    ::GlobalUnlock(block.get());
    return block;
}


/// The text plus a terminating NUL, which is what every text clipboard
/// format expects. The NUL is written here, so any view will do.
unique_hglobal make_moveable_hglobal(const wil::zwstring_view text) {
    return tgit_details::make_moveable_text(text);
}


unique_hglobal make_moveable_hglobal(const std::string_view text) {
    return tgit_details::make_moveable_text(text);
}


/// Puts \a text on the clipboard as CF_UNICODETEXT; the OS synthesizes CF_TEXT
/// from it. What StringUtils::WriteAsciiStringToClipboard(const CStringW&, HWND)
/// did, without the CString. A CString caller bridges visibly with a view.
///
/// The clipboard is one lock for the whole session: while it is open, every
/// other process's OpenClipboard fails. So everything that can fail or throw
/// (the allocation and copy) happens before it is opened, and EmptyClipboard
/// sits right beside SetClipboardData - a failure leaves the user's clipboard
/// as it was, and never leaves it locked.
bool SetClipboardText(const wil::zwstring_view text, const HWND& owner = nullptr) {
    auto block = make_moveable_hglobal(text);
    if (!block)
        return false;

    const auto clipboard = open_clipboard_retrying(owner);
    if (!clipboard)
        return false;
    if (!::EmptyClipboard() || !::SetClipboardData(CF_UNICODETEXT, block.get()))
        return false;
    block.release(); // the clipboard owns it now
    return true;
}


/// The known folder's path. Throws std::runtime_error (not wil::ResultException)
/// when SHGetKnownFolderPath fails: no caller catches either, and changing the
/// type is a decision of its own, not part of trimming this module.
fs::path GetKnownFolderPath(
    REFKNOWNFOLDERID folderId,
    const KNOWN_FOLDER_FLAG flags = KF_FLAG_DEFAULT,
    const std::optional<HANDLE> token = std::nullopt,
    const sloc_t loc = sloc_t::current()
) {
    wil::unique_cotaskmem_string result{};
    auto&& ret = ::SHGetKnownFolderPath(folderId, flags, token.value_or(nullptr), result.put());
    til::THROW_LIVE_ERROR_IF(ret != S_OK, "SHGetKnownFolderPath failed", loc);
    return fs::path{result.get()};
}



/// wil::TryGetEnvironmentVariableW, compiled in this module (see the note at the
/// re-exports). Empty when the variable is not set; throws wil::ResultException on
/// any other failure.
std::optional<std::wstring> TryGetEnvironmentVariable(const PCWSTR name) {
    const auto value = wil::TryGetEnvironmentVariableW(name);
    if (!value)
        return std::nullopt;
    return std::wstring{value.get()};
}



class CFormatMessageWrapper {
    DWORD err_id = {};
    size_t length = {};
    std::wstring message;

public:
    /// The Dark Art incantation that has lived for over 30 years. There is no
    /// two-call sizing here: with FORMAT_MESSAGE_ALLOCATE_BUFFER, lpBuffer is an
    /// LPWSTR* that FormatMessage fills with a LocalAlloc'd block. Treated as a
    /// two-call API, the sizing call failed (0) and the second wrote a pointer
    /// into a zero-length buffer, then returned more than resize_and_overwrite gave.
    explicit CFormatMessageWrapper(const std::optional<DWORD> maybe_err_id = std::nullopt)
        : err_id(maybe_err_id ? *maybe_err_id : ::GetLastError()) {
        wil::unique_hlocal_string buffer;
        length = size_t_cast(::FormatMessageW(
            FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr,
            err_id,
            MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), // Default language
            reinterpret_cast<LPWSTR>(buffer.put()),
            0,
            nullptr
        ));
        if (length)
            message.assign(buffer.get(), length);
    }


    explicit operator bool() const { return length != 0; }
    [[nodiscard]] auto code() const { return err_id; }
    [[nodiscard]] const auto& get() const { return message; }
    [[nodiscard]] auto empty() const { return length == 0; }
    [[nodiscard]] auto c_str() const { return message.c_str(); }
};



/// What sanity.h's SCOPE_EXIT expands against: `scope_exit_helper() << [&] { ... };`.
/// Global, because the macro names it unqualified. The guard is wil's: its move
/// disarms the source, which tgittypes' hand-rolled scope_exit_t did not (a moved-
/// from guard still ran its lambda). This is the only definition: a TU that
/// expands SCOPE_EXIT imports wil.
struct scope_guard {
    template <class F>
    [[nodiscard]] auto operator<<(F&& f) const {
        return wil::scope_exit(std::forward<F>(f));
    }
};



fs::path GetModulePath(const HMODULE module = {} /* current process module */) {
    const auto ret = ::wil::GetModuleFileNameW(module);
    return ret.get();
}


/// GetResourceView<WORD>(...) -> std::span<const WORD>; empty when the resource is missing.
/// Nothing to release: the span views the mapped image and stays valid while `module`
/// is loaded (UnlockResource is ((h), 0); FreeResource is a 16-bit leftover).
template <typename DataType>
    requires std::is_trivially_copyable_v<DataType>
auto GetResourceView(const HMODULE module, const LPCWSTR type, const LPCWSTR name, const std::optional<LANGID> language = {}) {
    using Elem = std::remove_const_t<DataType>;

    const HRSRC& info = language
                            ? ::FindResourceExW(module, type, name, *language)
                            : ::FindResourceW(module, name, type);
    const HGLOBAL data = info ? ::LoadResource(module, info) : nullptr;
    const auto* ptr = static_cast<const Elem*>(data ? ::LockResource(data) : nullptr);
    if (!ptr)
        return std::span<const Elem>{};
    return std::span<const Elem>{ptr, ::SizeofResource(module, info) / sizeof(Elem)};
}


auto LoadIconAuto(const HINSTANCE& hInstance, const LPCWSTR& lpIconName, int iconWidth, int iconHeight) {
    // the docs for LoadIconWithScaleDown don't mention that a size of 0 will
    // use the default system icon size like for e.g. LoadImage or LoadIcon.
    // So we don't assume that this works but do it ourselves.
    if (iconWidth == 0)
        iconWidth = GetSystemMetrics(SM_CXSMICON);
    if (iconHeight == 0)
        iconHeight = GetSystemMetrics(SM_CYSMICON);
    HICON hIcon = nullptr;
    if (FAILED(LoadIconWithScaleDown(hInstance, lpIconName, iconWidth, iconHeight, &hIcon))) {
        // fallback, just in case
        hIcon = static_cast<HICON>(LoadImage(hInstance, lpIconName, IMAGE_ICON, iconWidth, iconHeight, LR_DEFAULTCOLOR));
    }
    return wil::unique_hicon{hIcon};
}


HICON LoadIconEx(const HINSTANCE& hInstance, const LPCWSTR& lpIconName) {
    HICON hIcon = nullptr;
    if (FAILED(LoadIconWithScaleDown(hInstance, lpIconName, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), &hIcon))) {
        // fallback, just in case
        hIcon = LoadIcon(hInstance, lpIconName);
    }
    return hIcon;
}


HICON LoadIconEx(const HINSTANCE& hInstance, const LPCWSTR& lpIconName, const int iconWidth, const int iconHeight) {
    return LoadIconAuto(hInstance, lpIconName, iconWidth, iconHeight).release();
}



union ResourcePtr {
    const wchar_t* wstring = nullptr;
    const WORD* words;
    const std::byte* bytes;
};



void EatRibbon(const std::byte* _) {}

static_assert(!std::is_assignable_v<const std::byte*, ResourcePtr>);
static_assert(!std::invocable<decltype(EatRibbon), ResourcePtr>);
static_assert(std::invocable<decltype(EatRibbon), decltype(ResourcePtr::bytes)>);
static_assert(!std::invocable<decltype(EatRibbon), decltype(ResourcePtr::words)>);
static_assert(!std::invocable<decltype(EatRibbon), decltype(ResourcePtr::wstring)>);


using CAutoLocker = std::scoped_lock<std::recursive_mutex>;

}



export namespace til {

using std::literals::operator ""s;
using wstr::CString;

constexpr auto FailCode = static_cast<DWORD>(-1);



std::wstring GetOSVanityString() {
    using wil::reg::REG_SW_WINNT_CURVER;

    auto product = wil::reg::try_get_string(HKEY_LOCAL_MACHINE, REG_SW_WINNT_CURVER, L"ProductName").value_or(L"Windows"s); // e.g., "Windows 10 Pro"
    auto display = wil::reg::try_get_string(HKEY_LOCAL_MACHINE, REG_SW_WINNT_CURVER, L"DisplayVersion").value_or(L"11"s); // e.g., "24H2"
    auto build = wil::reg::try_get_string(HKEY_LOCAL_MACHINE, REG_SW_WINNT_CURVER, L"CurrentBuild").value_or(L"Legacy"s); // e.g., "26100"
    DWORD ubr = wil::reg::try_get_dword(HKEY_LOCAL_MACHINE, REG_SW_WINNT_CURVER, L"UBR").value_or(0);

    // Optional: Fix the Win 10 lie without touching NTDLL
    if (!build.empty() && std::wcstol(build.c_str(), nullptr, 10) >= 22000) {
        if (const auto pos = product.find(L"Windows 10"); pos != std::wstring::npos) {
            product.replace(pos, 10, L"Windows 11");
        }
    }

    return std::format(L"{} {} (Build {}.{})", product, display, build, ubr);
}


/**
 * Returns the path to the installation folder, in our case the TortoiseSVN/bin folder.
 * \remark the path returned has a trailing backslash
 */
fs_path GetAppDirectory(const HMODULE hMod = {}) {
    const auto path = wil::GetModulePath(hMod);
    return path.parent_path();
}


/**
 * Reads the string \text from the file \path in utf8 encoding.
 */
// Win32 rather than CStdioFile, which is MFC-only: this module is compiled in
// both flavors. Bytes are read raw (binary - text mode drops some \r) and
// decoded as UTF-8.
bool ReadStringFromTextFile(const CString& path, CString& text) {
    const wil::unique_hfile hFile{CreateFile(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (!hFile)
        return false;

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(hFile.get(), &size) || size.QuadPart >= INT_MAX)
        return false;

    std::string buf(static_cast<size_t>(size.QuadPart), '\0');
    DWORD bytesread = 0;
    if (!ReadFile(hFile.get(), buf.data(), static_cast<DWORD>(buf.size()), &bytesread, nullptr))
        return false;
    buf.resize(bytesread);

    text = CUnicodeUtils::StdGetUnicode<CString>(buf, CP_UTF8);   // the whole file: sized
    return true;
}


/**
 * Writes the string \text to the file \path, either in utf16 or utf8 encoding,
 * depending on the \c bUTF8 param.
 */
// std: std::ofstream(path, std::ios::binary) + CUnicodeUtils, modulo FILE_SHARE_DELETE
bool WriteStringToTextFile(const std::wstring_view path, const std::wstring_view text, const bool bUTF8 = true) {
    DWORD dwWritten = 0;
    const wil::unique_hfile hFile{CreateFile(path.data(), GENERIC_WRITE, FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (!hFile)
        return false;

    if (bUTF8) {
        const std::string buf = CUnicodeUtils::StdGetUTF8(text);
        if (!WriteFile(hFile.get(), buf.c_str(), static_cast<DWORD>(buf.length()), &dwWritten, nullptr)) {
            return false;
        }
    } else {
        if (!WriteFile(hFile.get(), text.data(), static_cast<DWORD>(text.length() * sizeof(wchar_t)), &dwWritten, nullptr)) {
            return false;
        }
    }
    return true;
}


bool WriteStringToTextFile(const LPCWSTR path, const LPCWSTR text, const bool bUTF8 = true) {
    return WriteStringToTextFile(std::wstring_view{path}, std::wstring_view{text}, bUTF8);
}



/// Short-lived: owns the UTF-8 copies plus the null-terminated pointer array.
class Utf8Argv {
    std::vector<std::string> _s{};
    std::vector<const char*> _p{};

public:
    explicit Utf8Argv(std::span<const std::wstring> a)
        : _s{std::from_range, std::views::transform(a, str::WStringToUTF8)}
    {
        // reserve, not _p(n): vector(n) is n nullptrs, and push_back would land after them
        _p.reserve(_s.size() + 1);
        for (auto& s : _s)
            _p.push_back(s.c_str());
        _p.push_back(nullptr);
    }


    [[nodiscard]] int argc() const { return gsl::narrow<int>(_s.size()); }
    [[nodiscard]] const char** argv() noexcept { return _p.data(); }
};



/// A C-style (argc, argv) over strings it owns, for gitdll's git_open_log /
/// git_open_diff, which take `int argc, const char** argv` as git's own main does.
/// gitdll copies what it keeps (dup_argv in gitdll.c), so an ArgvData only has to
/// outlive the open call - it is never handed over and never freed by gitdll.
///
/// argv points into the std::strings in _args. Moving is safe - moving a
/// std::vector hands over its buffer, so the std::string objects (and any SSO
/// characters inside them) stay where they are - but copying is not, since a
/// copy's pointers would still point into the original. Hence move-only.
class ArgvData {
    std::vector<std::wstring> _args{};

public:
    ArgvData() = default;

    ArgvData(const std::initializer_list<std::wstring> args) : _args{args} {}

    /// For an argv assembled conditionally before the call. Implicit, like the list
    /// constructors, so a vector reaches every `const ArgvData&` parameter; a braced
    /// list still picks the initializer_list constructor, which list-init prefers.
    // ReSharper disable once CppNonExplicitConvertingConstructor cppcoreguidelines-rvalue-reference-param-not-moved
    ArgvData(const std::vector<std::wstring>& args) : _args{args} {} // NOLINT(*-explicit-constructor)
    ArgvData(std::vector<std::wstring>&& args) : _args(::std::move(args)) {} // NOLINT(*-explicit-constructor)

    ArgvData(const std::initializer_list<std::string> args) :
        _args{std::from_range, std::views::transform(args, str::UTF8ToWString)} {}


    // keep a std::string_view / const char* ctor that converts with StdGetUTF16 / MultiByteToWideChar if callers need it

    template <str::TStrOfWide StrT>
    ArgvData& operator<<(const StrT& arg) {
        _args.emplace_back(str::to_std(arg));
        return *this;
    }


    ArgvData& push_range(std::initializer_list<std::wstring> args) {
        _args.append_range(args);
        return *this;
    }


    ArgvData& operator<<(const std::vector<std::wstring>& args) {
        _args.append_range(args);
        return *this;
    }


    [[nodiscard]] bool operator!() const noexcept { return _args.empty(); }
    [[nodiscard]] bool empty() const noexcept { return _args.empty(); }
    [[nodiscard]] const auto& args() const noexcept { return _args; }
    [[nodiscard]] std::wstring to_cmd() const { return wil::ArgvToCommandLine(_args); }         // NOLINT(*-convert-member-functions-to-static)
    [[nodiscard]] Utf8Argv utf8() const { return Utf8Argv{_args}; } // for gitdll

    /**
     * Two serializations, because RunAsync has two backends. Native git.exe gets
     * MSDN's backslash/quote rules, read back by CommandLineToArgvW. For
     * msys2/cygwin the line is written to a temp file and handed to bash.exe, so
     * there it is shell *source* and gets POSIX single-quoting instead.
     *
     * Elements are quoted only when quoting changes the reading. That is not an
     * optimization: RunAsync decides whether to prepend ms_LastMsysGitDir by
     * testing whether the line starts with "git", so a serializer that quoted
     * argv[0] unconditionally would silently resolve git through PATH instead.
     */
    [[nodiscard]] auto SerializeArgv(const bool is_weird) const {
        if (!is_weird)
            return to_cmd();

        std::wstring cmd;
        for (const auto& arg : _args) {
            if (!cmd.empty())
                cmd += L' ';
            cmd += str::NeedsPosixShellQuoting(arg) ? str::EscapePosixShellArgument(arg) : arg;
        }
        return cmd;
    }
};



/// The one thing CAutoRepository did that is not ownership: TGitCache and the
/// shell extension never initialize gitdll, so opening a repository here is the
/// only place their object format is ever established. Check the result with
/// is_valid(); on failure it is empty and git_error_last() says why.
///
/// UTF-8 only, deliberately: wil cannot see CUnicodeUtils. A caller holding a
/// wide path goes through the one wide overload that encodes with
/// CUnicodeUtils::StdGetUTF8, TGitH::OpenGitRepository(std::wstring_view) in
/// git_h - never its own conversion (CStringA(path) would be the ACP, not UTF-8).


}

export using namespace til::literals;
export using namespace til::fs;



export namespace RIAA {

template <typename type>
struct CDefaultHandleNull {
    static constexpr type DefaultHandle() {
        return nullptr;
    }
};



struct CDefaultHandleInvalid {
    static constexpr HANDLE DefaultHandle() {
        return INVALID_HANDLE_VALUE;
    }
};



/**
 * \ingroup Utils
 * Helper classes for handles.
 */
template <
    typename HandleType,
    typename CloseFunction,
    typename NullType = CDefaultHandleNull<HandleType>
>
class CSmartHandle {
public:
    CSmartHandle()
        : m_Handle(NullType::DefaultHandle()) {}


    CSmartHandle(HandleType&& h)                // NOLINT(*-explicit-constructor)
        : m_Handle(h) {}


    CSmartHandle(CSmartHandle&& h) noexcept
        : m_Handle(h.Detach()) {}


    CSmartHandle& operator=(CSmartHandle&& h) noexcept {
        *this = h.Detach();
        return *this;
    }


    CSmartHandle& operator=(HandleType&& h) {
        if (m_Handle != h) {
            CleanUp();
            m_Handle = h;
        }

        return *this;
    }


    bool CloseHandle() {
        return CleanUp();
    }


    HandleType Detach() noexcept {
        HandleType p = m_Handle;
        m_Handle = NullType::DefaultHandle();

        return p;
    }


    operator HandleType() const {               // NOLINT(*-explicit-constructor)
        return m_Handle;
    }


    HandleType* GetPointer() {
        return &m_Handle;
    }


    operator bool() const {                   // NOLINT(*-explicit-constructor)
        return IsValid();
    }


    bool IsValid() const {
        return m_Handle != NullType::DefaultHandle();
    }


    ~CSmartHandle() {
        CleanUp();
    }

    CSmartHandle(const HandleType&) = delete;
    CSmartHandle(const CSmartHandle&) = delete;
    HandleType& operator=(const HandleType&) = delete;
    CSmartHandle& operator=(const CSmartHandle&) = delete;

protected:
    bool CleanUp() {
        if (m_Handle != NullType::DefaultHandle()) {
            const bool b = CloseFunction::Close(m_Handle);
            m_Handle = NullType::DefaultHandle();
            return b;
        }
        return false;
    }


    HandleType m_Handle;
};



struct CCloseHandle {
    static bool Close(auto handle) {
        return !!::CloseHandle(handle);
    }
};



struct CCloseRegKey {
    static bool Close(auto handle) {
        return RegCloseKey(handle) == ERROR_SUCCESS;
    }
};



struct CCloseLibrary {
    static bool Close(auto handle) {
        return !!::FreeLibrary(handle);
    }
};



struct CCloseViewOfFile {
    static bool Close(auto handle) {
        return !!::UnmapViewOfFile(handle);
    }
};



struct CCloseFindFile {
    static bool Close(auto handle) {
        return !!::FindClose(handle);
    }
};



struct CCloseFILE {
    static bool Close(auto handle) {
        return !!std::fclose(handle);
    }
};



// template <typename T>
// struct CCloseThemeData
// {
// 	static bool Close(T hTheme)
// 	{
// 		return !!::CloseThemeData(hTheme);
// 	}
// };
// using CAutoThemeData		= CSmartHandle<HTHEME,	CCloseThemeData>;


struct CCloseIcon {
    static bool Close(auto handle) {
        return !!DestroyIcon(handle);
    }
};



// Client code (definitions of standard Windows handles).
using CAutoGeneralHandle = CSmartHandle<HANDLE, CCloseHandle>;
using CAutoRegKey = CSmartHandle<HKEY, CCloseRegKey>;
using CAutoViewOfFile = CSmartHandle<PVOID, CCloseViewOfFile>;
using CAutoLibrary = CSmartHandle<HMODULE, CCloseLibrary>;
using CAutoFile = CSmartHandle<HANDLE, CCloseHandle, CDefaultHandleInvalid>;
using CAutoFindFile = CSmartHandle<HANDLE, CCloseFindFile, CDefaultHandleInvalid>;
using CAutoFILE = CSmartHandle<FILE*, CCloseFILE>;
using CAutoIcon = CSmartHandle<HICON, CCloseIcon>;

/*
void CompilerTests()
{
	// compiler tests
	{
		HANDLE h = reinterpret_cast<HANDLE>(1);
		CAutoFile hFile = h;                    // C2280
		CAutoFile hFile2 = std::move(h);        // OK
		// OK, uses move semantics
		CAutoFile hFile3 = CreateFile(L"c:\\test.txt", GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		CAutoFile hFile4 = hFile3;              // C2280
		CAutoFile hFile5 = std::move(hFile3);   // OK
	}
}
*/
}

export using namespace RIAA;
