#include <Windows.h>
#include <fcntl.h>
#include <io.h>
#include <cstdio>
#include <tgitlib/version.h>

import std;
import wil;
import libgit2;
import str_utils;
import GitWCRev;
import WCStatus;

namespace fs = std::filesystem;

constexpr auto HelpText = LR"(Usage: GitWCRev Path [SrcVersionFile DstVersionFile] [-mMuUdqsFe]

Params:
Path               :   path to a Git working tree OR
                       a directory/file inside a working tree.
SrcVersionFile     :   path to a template file containing keywords.
DstVersionFile     :   path to save the resulting parsed file.
-m                 :   if given, then GitWCRev will error if the passed
                       path contains local modifications.
-M                 :   same as above, but recursively
-u                 :   if given, then GitWCRev will error if the passed
                       path contains unversioned items.
-U                 :   same as above, but recursively
-d                 :   if given, then GitWCRev will only do its job if
                       DstVersionFile does not exist.
-q                 :   if given, then GitWCRev will perform keyword
                       substitution but will not show status on stdout.

-s                 :   if given, submodules are not checked. This increases
                       the checking speed.

-F                 :   if given, the .GitWCRevignore file is not read, so that
                       no files are ignored on its account.

-e                :   changes the console output encoding to Unicode

Switches must be given in a single argument, e.g. '-nm' not '-n -m'.

GitWCRev reads the Git status of all files in the passed path
including submodules. If SrcVersionFile is specified, it is scanned
for special placeholders of the form "$WCxxx$".
SrcVersionFile is then copied to DstVersionFile but the placeholders
are replaced with information about the working tree as follows:

$WCREV$         HEAD commit revision
$WCREV=$        HEAD commit revision, truncated after the numner of chars
                provided after the =
$WCDATE$        Date of the HEAD revision
$WCDATE=$       Like $WCDATE$ with an added strftime format after the =
$WCNOW$         Current system date & time
$WCNOW=$        Like $WCNOW$ with an added strftime format after the =


The strftime format strings for $WCxxx=$ must not be longer than 1024
characters, and must not produce output greater than 1024 characters.

Placeholders of the form "$WCxxx?TrueText:FalseText$" are replaced with
TrueText if the tested condition is true, and FalseText if false.

$WCMODS$        True if uncommitted modifications were found
$WCUNVER        True if unversioned and unignored files were found
$WCISTAGGED$    True if the HEAD commit is tagged
$WCINGIT$       True if the item is versioned
$WCLOGCOUNT$    Number of first-parent commits for the current branch
$WCLOGCOUNT&$   Number of commits ANDed with the number after the &
$WCLOGCOUNT+$   Number of commits added with the number after the &
$WCLOGCOUNT-$   Number of commits subtracted with the number after the &
$WCBRANCH$      Current branch name, SHA1 if head is detached
)";


static bool Exists(const wchar_t* path) {
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}


/// The whole file, or the Err that was reported.
static std::expected<std::string, int> ReadAll(const HANDLE file, const wchar_t* name) {
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size)) {
        wprintf(L"Could not determine file size of '%s'\n", name);
        return std::unexpected{ERR_READ};
    }
    if (size.QuadPart > 100 * 1024 * 1024) {
        wprintf(L"File too big (>100 MiB)\n");
        return std::unexpected{ERR_READ};
    }

    std::string bytes(size.LowPart, '\0');
    DWORD read = 0;
    if (!ReadFile(file, bytes.data(), size.LowPart, &read, nullptr)) {
        wprintf(L"Could not read the file '%s'\n", name);
        return std::unexpected{ERR_READ};
    }
    if (read != bytes.size()) {
        wprintf(L"Could not read the file '%s' to the end!\n", name);
        return std::unexpected{ERR_READ};
    }
    return bytes;
}


static std::expected<std::string, int> ReadTemplate(const wchar_t* name) {
    const wil::unique_hfile file{CreateFileW(name, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)};
    if (!file) {
        wprintf(L"Unable to open input file '%s'\n", name);
        return std::unexpected{ERR_OPEN};
    }
    return ReadAll(file.get(), name);
}


/// Leaves a file that already holds \a bytes untouched, so that its timestamp does not change.
static int WriteIfDifferent(const wchar_t* name, const std::string& bytes) {
    const wil::unique_hfile file{CreateFileW(name, GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr)};
    if (!file) {
        wprintf(L"Unable to open output file '%s' for writing\n", name);
        return ERR_OPEN;
    }

    const auto existing = ReadAll(file.get(), name);
    if (!existing)
        return existing.error();
    if (*existing == bytes)
        return 0;

    DWORD written = 0;
    SetFilePointer(file.get(), 0, nullptr, FILE_BEGIN);
    WriteFile(file.get(), bytes.data(), win32_cast(bytes.size()), &written, nullptr);
    if (written != bytes.size()) {
        wprintf(L"Could not write the file '%s' to the end!\n", name);
        return ERR_READ;
    }
    if (!SetEndOfFile(file.get())) {
        wprintf(L"Could not truncate the file '%s' to the end!\n", name);
        return ERR_READ;
    }
    return 0;
}


static int ShowHelp() {
    wprintf(L"GitWCRev %d.%d.%d, Build %d - %s\n\n", TGIT_VERMAJOR, TGIT_VERMINOR, TGIT_VERMICRO, TGIT_VERBUILD, TEXT(TGIT_PLATFORM));
    _putws(HelpText);
    return ERR_SYNTAX;
}


// GitWCRev Path [Tmpl.in Tmpl.out] [-switches]
static int Run(const std::span<const wchar_t* const> args) {
    if (args.empty() || args.size() > 4)
        return ShowHelp();

    const bool hasTemplate = args.size() >= 3;
    const auto* const src = hasTemplate ? args[1] : nullptr;
    const auto* const dst = hasTemplate ? args[2] : nullptr;
    if (src && !Exists(src)) {
        wprintf(L"File '%s' does not exist\n", src);
        return ERR_FNF;
    }

    std::wstring_view switches;
    if (args.size() % 2 == 0) {
        switches = args.back();
        if (!switches.starts_with(L'-'))
            return ShowHelp();
    }
    const auto given = [&](const std::wstring_view any) { return switches.find_first_of(any) != switches.npos; };

    if (given(L"e"))
        _setmode(_fileno(stdout), _O_U16TEXT);
    const bool quiet = given(L"q");
    const bool recursive = given(L"MU");
    if (given(L"d") && dst && Exists(dst)) {
        wprintf(L"File '%s' already exists\n", dst);
        return ERR_OUT_EXISTS;
    }

    const auto wc = CanonicalPath(args[0]);
    if (!Exists(wc.c_str())) {
        wprintf(L"Directory or file '%s' does not exist\n", wc.c_str());
        if (wc.contains(L'"')) {
            wprintf(LR"(The Path contains a quotation mark.
this indicates a problem when calling GitWCRev from an interpreter which treats
a backslash char specially.
Try using double backslashes or insert a dot after the last backslash when
calling GitWCRev
Examples:
GitWCRev "path to wc\\"
GitWCRev "path to wc\."
)");
        }
        return ERR_FNF;
    }

    std::string text;
    if (src) {
        auto contents = ReadTemplate(src);
        if (!contents)
            return contents.error();
        text = std::move(*contents);
    }

    GitWCRev_t stat{.bNoSubmodules = given(L"s"), .bNoIgnoreFile = given(L"F")};
    {
        tgit::libgit2::libgit2_token _{};
        if (const int err = GetStatus(wc, stat))
            return err;
    }

    if (!quiet)
        wprintf(L"GitWCRev: '%hs'\n", CUnicodeUtils::StdGetMulti(wc, CP_OEMCP).c_str());

    if (given(L"mM") && (stat.HasMods || stat.bHasSubmoduleNewCommits || (recursive && stat.bHasSubmoduleMods))) {
        if (!quiet)
            wprintf(L"Working tree has uncomitted modifications!\n");
        return ERR_GIT_MODS;
    }
    if (given(L"uU") && (stat.HasUnversioned || (recursive && stat.bHasSubmoduleUnversioned))) {
        if (!quiet)
            wprintf(L"Working tree has unversioned items!\n");
        return ERR_GIT_UNVER;
    }

    if (!quiet) {
        wprintf(L"HEAD is %hs\n", stat.HeadHashReadable.c_str());
        if (stat.HasMods)
            wprintf(L"Uncommitted modifications found\n");
        if (stat.HasUnversioned)
            wprintf(L"Unversioned items found\n");
    }

    if (!dst)
        return 0;
    ExpandKeywords(text, stat);
    return WriteIfDifferent(dst, text);
}


int wmain(const int argc, const wchar_t* const argv[]) {
    SetDllDirectory(L"");
    try {
        return Run(std::span{argv, size_t_cast(argc)}.subspan(1));
    } catch (const std::bad_alloc&) {
        wprintf(L"Could not allocate enough memory!\n");
        return ERR_ALLOC;
    } catch (const std::exception& e) {
        wprintf(L"%hs\n", e.what());
        return ERR_GIT_ERR;
    }
}
