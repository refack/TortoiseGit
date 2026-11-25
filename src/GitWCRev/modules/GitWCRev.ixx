module;
#include <crtdbg.h>
#include <cerrno>
#include <cstdlib>
#include <ctime>
#include <cwchar>
export module GitWCRev;

import std;
import gsl;
import str_utils;


export namespace TGitWCRev {

// The exit codes. Documented in doc/source/en/TortoiseGit/tgit_gitwcrev.xml
enum Err : int {
    ERR_SYNTAX = 1, // Syntax error
    ERR_FNF = 2, // File/folder not found
    ERR_OPEN = 3, // File open error
    ERR_ALLOC = 4, // Memory allocation error
    ERR_READ = 5, // File read/write/size error
    ERR_GIT_ERR = 6, // Git error
    ERR_GIT_MODS = 7, // Local mods found (-mM)
    ERR_OUT_EXISTS = 9, // Output file already exists (-d)
    ERR_NOWC = 10, // the path is not a working copy or part of one
    ERR_GIT_UNVER = 11, // Unversioned items found (-uU)
};



/// Everything GitWCRev knows about a working tree.
struct GitWCRev_t {
    std::string HeadHashReadable{};
    std::string HeadAuthor{};
    std::string HeadEmail{};
    std::int64_t HeadTime{};
    bool HasMods{}; // True if local modifications found
    bool HasUnversioned{}; // True if unversioned items found
    bool bIsGitItem{}; // True if the item is under Git version control
    bool bNoSubmodules{}; // True if submodules should be omitted
    bool bNoIgnoreFile{}; // True if .GitWCRevignore should not be read
    bool bHasSubmodule{}; // True if working tree has submodules
    bool bHasSubmoduleNewCommits{}; // True if HEAD of submodule does not match committed rev. in parent repo
    bool bHasSubmoduleMods{}; // True if local modifications in an submodule found
    bool bHasSubmoduleUnversioned{}; // True if unversioned items in submodule found
    bool bIsTagged{}; // True if HEAD is tagged
    bool bIsUnborn{}; // True if branch in unborn
    size_t NumCommits{}; // Number of first-parent commits for the current branch
    std::string CurrentBranch{}; // Name of the current branch, SHA-1 if detached head
};

}


namespace TGitWCRev::keywords {

// What a keyword stands for. Which operators apply to it is the visitor's business (Render).
struct Text { std::string utf8; };
struct Count { std::int64_t value; };
struct Date { std::time_t time; bool utc = false; };
struct Flag { bool value; };

/// `$NAME` plus the operator character. '$' closes the keyword on the spot; any
/// other operator takes an argument that runs up to the next '$'.
struct Keyword {
    std::string_view opener;
    std::variant<Text, Count, Date, Flag> value;


    [[nodiscard]] char op() const { return opener.back(); }
};

// Documented limit for an argument, and for what strftime makes of it. The texts of a Flag are exempt.
constexpr auto MAX_ARGUMENT = 1024UZ;


// The order is part of the contract: each row is a pass of its own, so a Flag's
// texts may hold any keyword that stands above it, and none that stands below.
std::vector<Keyword> Table(const GitWCRev_t& s) {
    const Text hash{s.HeadHashReadable};
    const Count commits{static_cast<std::int64_t>(s.NumCommits)};
    const Date head{s.HeadTime}, headUtc{s.HeadTime, true};
    const Date now{std::time(nullptr)}, nowUtc{now.time, true};

    return {
        {"$WCREV$", hash},
        {"$WCREV=", hash},

        {"$WCDATE$", head},
        {"$WCDATEUTC$", headUtc},
        {"$WCDATE=", head},
        {"$WCDATEUTC=", headUtc},
        {"$WCNOW$", now},
        {"$WCNOWUTC$", nowUtc},
        {"$WCNOW=", now},
        {"$WCNOWUTC=", nowUtc},

        {"$WCMODS?", Flag{s.HasMods || s.bHasSubmoduleNewCommits}},
        {"$WCUNVER?", Flag{s.HasUnversioned}},
        {"$WCISTAGGED?", Flag{s.bIsTagged}},
        {"$WCINGIT?", Flag{s.bIsGitItem}},
        {"$WCSUBMODULE?", Flag{s.bHasSubmodule}},
        {"$WCSUBMODULEUP2DATE?", Flag{!s.bHasSubmoduleNewCommits}},
        {"$WCMODSINSUBMODULE?", Flag{s.bHasSubmoduleMods}},
        {"$WCUNVERINSUBMODULE?", Flag{s.bHasSubmoduleUnversioned}},
        {"$WCUNVERFULL?", Flag{s.HasUnversioned || s.bHasSubmoduleUnversioned}},
        {"$WCMODSFULL?", Flag{s.HasMods || s.bHasSubmoduleNewCommits || s.bHasSubmoduleMods}}, // $WCMODS$ or $WCMODSINSUBMODULE$
        {"$WCFILEMODS?", Flag{s.HasMods}},

        {"$WCLOGCOUNT$", commits},
        {"$WCLOGCOUNT&", commits},
        {"$WCLOGCOUNT-", commits},
        {"$WCLOGCOUNT+", commits},

        {"$WCBRANCH$", Text{s.CurrentBranch}},
    };
}


// The narrow/wide twins of the C library, under one name each.
unsigned long ToNumber(const std::string& s) { return std::strtoul(s.c_str(), nullptr, 0); }
unsigned long ToNumber(const std::wstring& s) { return std::wcstoul(s.c_str(), nullptr, 0); }
size_t StrFTime(const std::span<char> out, const std::string& format, const std::tm& tm) { return std::strftime(out.data(), out.size(), format.c_str(), &tm); }
size_t StrFTime(const std::span<wchar_t> out, const std::wstring& format, const std::tm& tm) { return std::wcsftime(out.data(), out.size(), format.c_str(), &tm); }


template <typename Char>
std::basic_string<Char> FromUtf8(const std::string& utf8) {
    if constexpr (std::same_as<Char, char>)
        return utf8;
    else
        return tgit::str::UTF8ToWString(utf8);
}


std::optional<std::tm> BrokenDown(const Date& date) {
    std::tm tm{};
    if (date.utc ? _gmtime64_s(&tm, &date.time) : _localtime64_s(&tm, &date.time))
        return std::nullopt;
    return tm;
}


/// yyyy/mm/dd hh:mm:ss
std::string Format(const std::tm& tm) {
    return std::format("{:04}/{:02}/{:02} {:02}:{:02}:{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
}


template <typename Char>
std::basic_string<Char> Format(const std::tm& tm, const std::basic_string<Char>& format) {
    // A format the CRT rejects is the template author's typo: by default the
    // CRT aborts (and asserts first, in Debug) instead of reporting EINVAL.
    const auto oldHandler = _set_thread_local_invalid_parameter_handler([](auto...) {});
    [[maybe_unused]] const auto oldMode = _CrtSetReportMode(_CRT_ASSERT, 0);
    const auto restore = gsl::finally([&] {
        _CrtSetReportMode(_CRT_ASSERT, oldMode);
        _set_thread_local_invalid_parameter_handler(oldHandler);
    });

    errno = 0; // a format that legitimately yields nothing leaves it alone
    std::array<Char, MAX_ARGUMENT> out{};
    const auto length = StrFTime(out, format, tm);
    if (length == 0 && errno == EINVAL)
        return FromUtf8<Char>("Invalid Time Format Specified");
    return {out.data(), length};
}


/// A keyword's replacement; nullopt when the placeholder is malformed.
template <typename Char>
struct Render {
    using String = std::basic_string<Char>;
    char op;
    String arg;


    std::optional<String> operator()(const Text& text) const {
        return FromUtf8<Char>(op == '=' ? text.utf8.substr(0, ToNumber(arg)) : text.utf8);
    }


    std::optional<String> operator()(const Count& count) const {
        const std::int64_t n = ToNumber(arg);
        const auto value = op == '&' ? count.value & n : op == '+' ? count.value + n : op == '-' ? count.value - n : count.value;
        return FromUtf8<Char>(std::to_string(value));
    }


    std::optional<String> operator()(const Date& date) const {
        const auto tm = BrokenDown(date);
        if (!tm)
            return std::nullopt;
        return op == '=' ? Format(*tm, arg) : FromUtf8<Char>(Format(*tm));
    }


    std::optional<String> operator()(const Flag& flag) const {
        const auto colon = arg.find(Char{':'});
        if (colon == String::npos)
            return std::nullopt;
        return flag.value ? arg.substr(0, colon) : arg.substr(colon + 1);
    }
};


/// Expands one keyword throughout \a text, up to its first malformed placeholder.
template <typename Char>
void Expand(std::basic_string<Char>& text, const Keyword& keyword) {
    const std::basic_string<Char> opener{std::from_range, keyword.opener}; // ASCII
    for (auto at = text.find(opener); at != text.npos; at = text.find(opener, at)) {
        const auto arg = at + opener.size();
        auto end = arg, next = arg;
        if (keyword.op() != '$') {
            end = text.find(Char{'$'}, arg);
            if (end == text.npos || (keyword.op() != '?' && end - arg > MAX_ARGUMENT))
                return;
            next = end + 1;
        }

        const auto replacement = std::visit(Render<Char>{keyword.op(), text.substr(arg, end - arg)}, keyword.value);
        if (!replacement)
            return;
        text.replace(at, next - at, *replacement);
        at += replacement->size();
    }
}

}


export namespace TGitWCRev {

/// yyyy/mm/dd hh:mm:ss in local time, as `$WCDATE$` has it.
std::optional<std::string> FormatLocalTime(const std::int64_t time) {
    return keywords::BrokenDown({time}).transform([](const std::tm& tm) { return keywords::Format(tm); });
}


/// Expands every keyword in the contents of a template file. Its encoding is not
/// detected: the bytes are read as 8-bit text, then once more as UTF-16.
void ExpandKeywords(std::string& bytes, const GitWCRev_t& stat) {
    const auto table = keywords::Table(stat);
    for (const auto& keyword : table)
        keywords::Expand(bytes, keyword);

    std::wstring wide(bytes.size() / sizeof(wchar_t), L'\0');
    const auto wideBytes = wide.size() * sizeof(wchar_t); // an odd last byte stays where it is
    std::memcpy(wide.data(), bytes.data(), wideBytes);
    for (const auto& keyword : table)
        keywords::Expand(wide, keyword);
    bytes.replace(0, wideBytes, reinterpret_cast<const char*>(wide.data()), wide.size() * sizeof(wchar_t));
}

}
export using namespace TGitWCRev;
