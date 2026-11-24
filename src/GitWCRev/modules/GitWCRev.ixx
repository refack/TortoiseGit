// NOLINTBEGIN(*-avoid-c-arrays,*-pro-bounds-array-to-pointer-decay)
module;
#include <cstdio>
#include <ctime>
#include <Windows.h>
export module GitWCRev;


import tgit;
using namespace std;


// Define the help text as a multi-line macro
// Every line except the last must be terminated with a backslash
constexpr auto HelpText1 = R"(Usage: GitWCRev Path [SrcVersionFile DstVersionFile] [-mMuUdqsFe]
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
)"_zv;

constexpr auto HelpText2 = R"(-s                 :   if given, submodules are not checked. This increases
                       the checking speed.
)"_zv;

constexpr auto HelpText3 = "-e                 :   changes the console output encoding to Unicode\n"_zv;

constexpr auto HelpText4 = R"(Switches must be given in a single argument, e.g. '-nm' not '-n -m'.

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
)"_zv;

constexpr auto HelpText5 = R"(The strftime format strings for $WCxxx=$ must not be longer than 1024
characters, and must not produce output greater than 1024 characters.

Placeholders of the form \"$WCxxx?TrueText:FalseText$\" are replaced with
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
)"_zv;

// End of multi-line help text.

constexpr auto VERDEF = "$WCREV$"_zv;
constexpr auto VERDEFSHORT = "$WCREV="_zv;
constexpr auto DATEDEF = "$WCDATE$"_zv;
constexpr auto DATEDEFUTC = "$WCDATEUTC$"_zv;
constexpr auto DATEWFMTDEF = "$WCDATE="_zv;
constexpr auto DATEWFMTDEFUTC = "$WCDATEUTC="_zv;
constexpr auto MODDEF = "$WCMODS?"_zv;
constexpr auto ISTAGGED = "$WCISTAGGED?"_zv;
constexpr auto NOWDEF = "$WCNOW$"_zv;
constexpr auto NOWDEFUTC = "$WCNOWUTC$"_zv;
constexpr auto NOWWFMTDEF = "$WCNOW="_zv;
constexpr auto NOWWFMTDEFUTC = "$WCNOWUTC="_zv;
constexpr auto ISINGIT = "$WCINGIT?"_zv;
constexpr auto UNVERDEF = "$WCUNVER?"_zv;
constexpr auto MODSFILEDEF = "$WCFILEMODS?"_zv;
constexpr auto SUBDEF = "$WCSUBMODULE?"_zv;
constexpr auto SUBUP2DATEDEF = "$WCSUBMODULEUP2DATE?"_zv;
constexpr auto MODINSUBDEF = "$WCMODSINSUBMODULE?"_zv;
constexpr auto UNVERINSUBDEF = "$WCUNVERINSUBMODULE?"_zv;
constexpr auto UNVERFULLDEF = "$WCUNVERFULL?"_zv;
constexpr auto MODFULLDEF = "$WCMODSFULL?"_zv;
constexpr auto VALDEF = "$WCLOGCOUNT$"_zv;
constexpr auto VALDEFAND = "$WCLOGCOUNT&"_zv;
constexpr auto VALDEFOFFSET1 = "$WCLOGCOUNT-"_zv;
constexpr auto VALDEFOFFSET2 = "$WCLOGCOUNT+"_zv;
constexpr auto BRANCHDEF = "$WCBRANCH$"_zv;

// Value for apr_time_t to signify "now"
constexpr auto USE_TIME_NOW = -2; // 0 and -1 might already be significant.



export namespace TGitWCRev {
/**
 * \ingroup GitWCRev
 * This structure is used as the status baton for WC crawling
 * and contains all the information we are collecting.
 */
struct GitWCRev_t {
    char HeadHashReadable[tgit::invarients::HASH_MAX_HEXSIZE + 1]{};
    std::string HeadAuthor{};
    std::string HeadEmail{};
    std::int64_t HeadTime{};
    bool HasMods{}; // True if local modifications found
    bool HasUnversioned{}; // True if unversioned items found
    bool bIsGitItem{}; // True if the item is under Git version control
    bool bNoSubmodules{}; // If TRUE if submodules should be omitted
    bool bHasSubmodule{}; // True if working tree has submodules
    bool bHasSubmoduleNewCommits{}; // True if HEAD of submodule does not match committed rev. in parent repo
    bool bHasSubmoduleMods{}; // True if local modifications in an submodule found
    bool bHasSubmoduleUnversioned{}; // True if unversioned items in submodule found
    bool bIsTagged{}; // True if HEAD is tagged
    bool bIsUnborn{}; // True if branch in unborn
    size_t NumCommits{}; // Number of commits for the current branch
    std::string CurrentBranch{}; // Name of the current branch, SHA-1 if detached head
    std::set<std::string> ignorepatterns{}; // a list of file patterns to ignore
};



bool FindPlaceholder(const char* def, const char* pBuf, size_t& index, size_t filelength) {
    const size_t deflen = strlen(def);
    while (index + deflen <= filelength) {
        if (memcmp(pBuf + index, def, deflen) == 0)
            return true;
        index++;
    }
    return false;
}


bool FindPlaceholderW(const wchar_t* def, const wchar_t* pBuf, size_t& index, size_t filelength) {
    const size_t deflen = wcslen(def);
    while ((index + deflen) * sizeof(wchar_t) <= filelength) {
        if (memcmp(pBuf + index, def, deflen * sizeof(wchar_t)) == 0)
            return true;
        index++;
    }

    return false;
}


bool InsertRevision(const char* def, char* pBuf, size_t& index, size_t& filelength, size_t maxlength, const GitWCRev_t* GitStat) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholder(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }
    size_t hashlen = strlen(GitStat->HeadHashReadable);
    ptrdiff_t exp = 0;
    if ((strcmp(def, VERDEFSHORT.c_str()) == 0)) {
        char format[1024] = {};
        char* pStart = pBuf + index + strlen(def);
        const char* pEnd = pStart;

        while (*pEnd != '$') {
            ++pEnd;
            if (pEnd - pBuf >= static_cast<__int64>(filelength))
                return false; // No terminator - malformed so give up.
        }
        if ((pEnd - pStart) > 1024)
            return false; // value specifier too big
        exp = pEnd - pStart + 1;
        memcpy(format, pStart, pEnd - pStart);
        const unsigned long number = strtoul(format, nullptr, 0);
        if (strcmp(def, VERDEFSHORT.c_str()) == 0 && number < hashlen)
            hashlen = number;
    }
    // Replace the $WCxxx$ string with the actual revision number
    char* pBuild = pBuf + index;
    const ptrdiff_t Expansion = hashlen - exp - strlen(def);
    if (Expansion < 0) {
        memmove(pBuild, pBuild - Expansion, filelength - ((pBuild - Expansion) - pBuf));
    } else if (Expansion > 0) {
        // Check for buffer overflow
        if (maxlength < Expansion + filelength)
            return false;
        memmove(pBuild + Expansion, pBuild, filelength - (pBuild - pBuf));
    }
    memmove(pBuild, GitStat->HeadHashReadable, hashlen);
    filelength += Expansion;
    return true;
}


bool InsertRevisionW(const wchar_t* def, wchar_t* pBuf, size_t& index, size_t& filelength, size_t maxlength, const GitWCRev_t* GitStat) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholderW(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }
    size_t hashlen = strlen(GitStat->HeadHashReadable);
    ptrdiff_t exp = 0;
    if ((wcscmp(def, CStringW(VERDEFSHORT.c_str())) == 0)) {
        wchar_t format[1024] = {};
        wchar_t* pStart = pBuf + index + wcslen(def);
        const wchar_t* pEnd = pStart;

        while (*pEnd != '$') {
            ++pEnd;
            if (static_cast<__int64>(pEnd - pBuf) * static_cast<__int64>(sizeof(wchar_t)) >= static_cast<__int64>(filelength))
                return false; // No terminator - malformed so give up.
        }
        if ((pEnd - pStart) > 1024)
            return false; // Format specifier too big
        exp = pEnd - pStart + 1;
        memcpy(format, pStart, (pEnd - pStart) * sizeof(wchar_t));
        const unsigned long number = wcstoul(format, nullptr, 0);
        if (wcscmp(def, CStringW(VERDEFSHORT.c_str())) == 0 && number < hashlen)
            hashlen = number;
    }
    // Replace the $WCxxx$ string with the actual revision number
    wchar_t* pBuild = pBuf + index;
    const ptrdiff_t Expansion = hashlen - exp - wcslen(def);
    if (Expansion < 0) {
        memmove(pBuild, pBuild - Expansion, (filelength - (pBuild - Expansion - pBuf) * sizeof(wchar_t)));
    } else if (Expansion > 0) {
        // Check for buffer overflow
        if (maxlength < Expansion * sizeof(wchar_t) + filelength)
            return false;
        memmove(pBuild + Expansion, pBuild, (filelength - (pBuild - pBuf) * sizeof(wchar_t)));
    }
    const std::wstring hash = tgit::str::GitUTF8ToWString(GitStat->HeadHashReadable);
    memmove(pBuild, hash.c_str(), hashlen * sizeof(wchar_t));
    filelength += (Expansion * sizeof(wchar_t));
    return true;
}


// NOLINTNEXTLINE(*-function-cognitive-complexity)
bool InsertNumber(const char* def, char* pBuf, size_t& index, size_t& filelength, size_t maxlength, size_t Value) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholder(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }
    ptrdiff_t exp = 0;
    if ((strcmp(def, VALDEFAND.c_str()) == 0) || (strcmp(def, VALDEFOFFSET1.c_str()) == 0) || (strcmp(def, VALDEFOFFSET2.c_str()) == 0)) {
        char format[1024] = {};
        char* pStart = pBuf + index + strlen(def);
        const char* pEnd = pStart;

        while (*pEnd != '$') {
            ++pEnd;
            if (pEnd - pBuf >= static_cast<__int64>(filelength))
                return false; // No terminator - malformed so give up.
        }
        if ((pEnd - pStart) > 1024)
            return false; // value specifier too big

        exp = pEnd - pStart + 1;
        memcpy(format, pStart, pEnd - pStart);
        const unsigned long number = strtoul(format, nullptr, 0);
        if (strcmp(def, VALDEFAND.c_str()) == 0) {
            if (Value != -1)
                Value &= number;
        }
        if (strcmp(def, VALDEFOFFSET1.c_str()) == 0) {
            if (Value != -1)
                Value -= number;
        }
        if (strcmp(def, VALDEFOFFSET2.c_str()) == 0) {
            if (Value != -1)
                Value += number;
        }
    }
    // Format the text to insert at the placeholder
    const auto destbuf = std::to_string(Value);

    // Replace the $WCxxx$ string with the actual revision number
    char* pBuild = pBuf + index;
    const ptrdiff_t Expansion = destbuf.length() - exp - strlen(def);
    if (Expansion < 0) {
        memmove(pBuild, pBuild - Expansion, filelength - ((pBuild - Expansion) - pBuf));
    } else if (Expansion > 0) {
        // Check for buffer overflow
        if (maxlength < Expansion + filelength)
            return false;
        memmove(pBuild + Expansion, pBuild, filelength - (pBuild - pBuf));
    }
    memmove(pBuild, destbuf.c_str(), destbuf.length());
    filelength += Expansion;
    return true;
}


bool InsertNumberW(const wchar_t* def, wchar_t* pBuf, size_t& index, size_t& filelength, size_t maxlength, size_t Value) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholderW(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }

    ptrdiff_t exp = 0;
    if ((wcscmp(def, CStringW(VALDEFAND.c_str())) == 0) || (wcscmp(def, CStringW(VALDEFOFFSET1.c_str())) == 0) || (wcscmp(def, CStringW(VALDEFOFFSET2.c_str()))
        == 0)) {
        wchar_t format[1024] = {};
        wchar_t* pStart = pBuf + index + wcslen(def);
        const wchar_t* pEnd = pStart;

        while (*pEnd != '$') {
            ++pEnd;
            if (static_cast<__int64>(pEnd - pBuf) * static_cast<__int64>(sizeof(wchar_t)) >= static_cast<__int64>(filelength))
                return false; // No terminator - malformed so give up.
        }
        if ((pEnd - pStart) > 1024)
            return false; // Format specifier too big

        exp = pEnd - pStart + 1;
        memcpy(format, pStart, (pEnd - pStart) * sizeof(wchar_t));
        const unsigned long number = wcstoul(format, NULL, 0);
        if (wcscmp(def, CStringW(VALDEFAND.c_str())) == 0) {
            if (Value != -1)
                Value &= number;
        }
        if (wcscmp(def, CStringW(VALDEFOFFSET1.c_str())) == 0) {
            if (Value != -1)
                Value -= number;
        }
        if (wcscmp(def, CStringW(VALDEFOFFSET2.c_str())) == 0) {
            if (Value != -1)
                Value += number;
        }
    }

    // Format the text to insert at the placeholder
    wchar_t destbuf[40];
    swprintf_s(destbuf, L"%zd", Value);
    // Replace the $WCxxx$ string with the actual revision number
    wchar_t* pBuild = pBuf + index;
    const ptrdiff_t Expansion = wcslen(destbuf) - exp - wcslen(def);
    if (Expansion < 0)
        memmove(pBuild, pBuild - Expansion, (filelength - ((pBuild - Expansion) - pBuf) * sizeof(wchar_t)));
    else if (Expansion > 0) {
        // Check for buffer overflow
        if (maxlength < Expansion * sizeof(wchar_t) + filelength)
            return false;
        memmove(pBuild + Expansion, pBuild, (filelength - (pBuild - pBuf) * sizeof(wchar_t)));
    }
    memmove(pBuild, destbuf, wcslen(destbuf) * sizeof(wchar_t));
    filelength += (Expansion * sizeof(wchar_t));
    return true;
}


void _invalid_parameter_donothing(
    const wchar_t* /*expression*/,
    const wchar_t* /*function*/,
    const wchar_t* /*file*/,
    unsigned int /*line*/,
    uintptr_t /*pReserved*/
) {
    // do nothing
}


bool InsertDate(const char* def, char* pBuf, size_t& index, size_t& filelength, size_t maxlength, __time64_t ttime) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholder(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }
    // Format the text to insert at the placeholder
    if (ttime == USE_TIME_NOW)
        _time64(&ttime);

    struct tm newtime;
    if (strstr(def, "UTC")) {
        if (_gmtime64_s(&newtime, &ttime))
            return false;
    } else {
        if (_localtime64_s(&newtime, &ttime))
            return false;
    }
    char destbuf[1024] = {};
    char* pBuild = pBuf + index;
    ptrdiff_t Expansion;
    if ((strcmp(def, DATEWFMTDEF.c_str()) == 0) || (strcmp(def, NOWWFMTDEF.c_str()) == 0) || (strcmp(def, DATEWFMTDEFUTC.c_str()) == 0) || (strcmp(
        def, NOWWFMTDEFUTC.c_str()) == 0)) {
        // Format the date/time according to the supplied strftime format string
        char format[1024] = {};
        char* pStart = pBuf + index + strlen(def);
        const char* pEnd = pStart;

        while (*pEnd != '$') {
            ++pEnd;
            if (pEnd - pBuf >= static_cast<__int64>(filelength))
                return false; // No terminator - malformed so give up.
        }
        if ((pEnd - pStart) > 1024)
            return false; // Format specifier too big
        memcpy(format, pStart, pEnd - pStart);

        // to avoid wcsftime aborting if the user specified an invalid time format,
        // we set a custom invalid parameter handler that does nothing at all:
        // that makes wcsftime do nothing and set errno to EINVAL.
        // we restore the invalid parameter handler right after
        const _invalid_parameter_handler oldHandler = _set_invalid_parameter_handler(_invalid_parameter_donothing);

        if (strftime(destbuf, 1024, format, &newtime) == 0) {
            if (errno == EINVAL)
                strcpy_s(destbuf, "Invalid Time Format Specified");
        }
        _set_invalid_parameter_handler(oldHandler);
        Expansion = strlen(destbuf) - (strlen(def) + pEnd - pStart + 1);
    } else {
        // Format the date/time in international format as yyyy/mm/dd hh:mm:ss
        sprintf_s(
            destbuf,
            "%04d/%02d/%02d %02d:%02d:%02d",
            newtime.tm_year + 1900,
            newtime.tm_mon + 1,
            newtime.tm_mday,
            newtime.tm_hour,
            newtime.tm_min,
            newtime.tm_sec
        );
        Expansion = strlen(destbuf) - strlen(def);
    }
    // Replace the def string with the actual commit date
    if (Expansion < 0)
        memmove(pBuild, pBuild - Expansion, filelength - ((pBuild - Expansion) - pBuf));
    else if (Expansion > 0) {
        // Check for buffer overflow
        if (maxlength < Expansion + filelength)
            return false;
        memmove(pBuild + Expansion, pBuild, filelength - (pBuild - pBuf));
    }
    memmove(pBuild, destbuf, strlen(destbuf));
    filelength += Expansion;
    return true;
}


bool InsertDateW(const wchar_t* def, wchar_t* pBuf, size_t& index, size_t& filelength, size_t maxlength, __time64_t ttime) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholderW(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }
    // Format the text to insert at the placeholder
    if (ttime == USE_TIME_NOW)
        _time64(&ttime);

    struct tm newtime;
    if (wcsstr(def, L"UTC")) {
        if (_gmtime64_s(&newtime, &ttime))
            return false;
    } else {
        if (_localtime64_s(&newtime, &ttime))
            return false;
    }
    wchar_t destbuf[1024];
    wchar_t* pBuild = pBuf + index;
    ptrdiff_t Expansion;
    if ((wcscmp(def, CStringW(DATEWFMTDEF.c_str())) == 0) || (wcscmp(def, CStringW(NOWWFMTDEF.c_str())) == 0) ||
        (wcscmp(def, CStringW(DATEWFMTDEFUTC.c_str())) == 0) || (wcscmp(def, CStringW(NOWWFMTDEFUTC.c_str())) == 0)) {
        // Format the date/time according to the supplied strftime format string
        wchar_t format[1024] = {};
        wchar_t* pStart = pBuf + index + wcslen(def);
        const wchar_t* pEnd = pStart;

        while (*pEnd != '$') {
            ++pEnd;
            if (static_cast<__int64>(pEnd - pBuf) * static_cast<__int64>(sizeof(wchar_t)) >= static_cast<__int64>(filelength))
                return false; // No terminator - malformed so give up.
        }
        if ((pEnd - pStart) > 1024)
            return false; // Format specifier too big
        memcpy(format, pStart, (pEnd - pStart) * sizeof(wchar_t));

        // to avoid wcsftime aborting if the user specified an invalid time format,
        // we set a custom invalid parameter handler that does nothing at all:
        // that makes wcsftime do nothing and set errno to EINVAL.
        // we restore the invalid parameter handler right after
        const _invalid_parameter_handler oldHandler = _set_invalid_parameter_handler(_invalid_parameter_donothing);

        if (wcsftime(destbuf, 1024, format, &newtime) == 0) {
            if (errno == EINVAL)
                wcscpy_s(destbuf, L"Invalid Time Format Specified");
        }
        _set_invalid_parameter_handler(oldHandler);

        Expansion = wcslen(destbuf) - (wcslen(def) + pEnd - pStart + 1);
    } else {
        // Format the date/time in international format as yyyy/mm/dd hh:mm:ss
        swprintf_s(
            destbuf,
            L"%04d/%02d/%02d %02d:%02d:%02d",
            newtime.tm_year + 1900,
            newtime.tm_mon + 1,
            newtime.tm_mday,
            newtime.tm_hour,
            newtime.tm_min,
            newtime.tm_sec
        );
        Expansion = wcslen(destbuf) - wcslen(def);
    }
    // Replace the def string with the actual commit date
    if (Expansion < 0)
        memmove(pBuild, pBuild - Expansion, (filelength - ((pBuild - Expansion) - pBuf) * sizeof(wchar_t)));
    else if (Expansion > 0) {
        // Check for buffer overflow
        if (maxlength < Expansion * sizeof(wchar_t) + filelength)
            return false;
        memmove(pBuild + Expansion, pBuild, (filelength - (pBuild - pBuf) * sizeof(wchar_t)));
    }
    memmove(pBuild, destbuf, wcslen(destbuf) * sizeof(wchar_t));
    filelength += Expansion * sizeof(wchar_t);
    return true;
}


int InsertBoolean(const char* def, char* pBuf, size_t& index, size_t& filelength, bool isTrue) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholder(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }
    // Look for the terminating '$' character
    char* pBuild = pBuf + index;
    char* pEnd = pBuild + 1;
    while (*pEnd != '$') {
        ++pEnd;
        if (pEnd - pBuf >= static_cast<__int64>(filelength))
            return false; // No terminator - malformed so give up.
    }

    // Look for the ':' dividing TrueText from FalseText
    char* pSplit = pBuild + 1;
    // this loop is guaranteed to terminate due to test above.
    while (*pSplit != ':' && *pSplit != '$')
        pSplit++;

    if (*pSplit == '$')
        return false; // No split - malformed so give up.

    if (isTrue) {
        // Replace $WCxxx?TrueText:FalseText$ with TrueText
        // Remove :FalseText$
        memmove(pSplit, pEnd + 1, filelength - (pEnd + 1 - pBuf));
        filelength -= (pEnd + 1 - pSplit);
        // Remove $WCxxx?
        const size_t deflen = strlen(def);
        memmove(pBuild, pBuild + deflen, filelength - (pBuild + deflen - pBuf));
        filelength -= deflen;
    } else {
        // Replace $WCxxx?TrueText:FalseText$ with FalseText
        // Remove terminating $
        memmove(pEnd, pEnd + 1, filelength - (pEnd + 1 - pBuf));
        filelength--;
        // Remove $WCxxx?TrueText:
        memmove(pBuild, pSplit + 1, filelength - (pSplit + 1 - pBuf));
        filelength -= (pSplit + 1 - pBuild);
    }
    return true;
}


bool InsertBooleanW(const wchar_t* def, wchar_t* pBuf, size_t& index, size_t& filelength, bool isTrue) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholderW(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }
    // Look for the terminating '$' character
    wchar_t* pBuild = pBuf + index;
    wchar_t* pEnd = pBuild + 1;
    while (*pEnd != L'$') {
        ++pEnd;
        if (pEnd - pBuf >= static_cast<__int64>(filelength))
            return false; // No terminator - malformed so give up.
    }

    // Look for the ':' dividing TrueText from FalseText
    wchar_t* pSplit = pBuild + 1;
    // this loop is guaranteed to terminate due to test above.
    while (*pSplit != L':' && *pSplit != L'$')
        pSplit++;

    if (*pSplit == L'$')
        return false; // No split - malformed so give up.

    if (isTrue) {
        // Replace $WCxxx?TrueText:FalseText$ with TrueText
        // Remove :FalseText$
        memmove(pSplit, pEnd + 1, (filelength - (pEnd + 1 - pBuf) * sizeof(wchar_t)));
        filelength -= ((pEnd + 1 - pSplit) * sizeof(wchar_t));
        // Remove $WCxxx?
        const size_t deflen = wcslen(def);
        memmove(pBuild, pBuild + deflen, (filelength - (pBuild + deflen - pBuf) * sizeof(wchar_t)));
        filelength -= (deflen * sizeof(wchar_t));
    } else {
        // Replace $WCxxx?TrueText:FalseText$ with FalseText
        // Remove terminating $
        memmove(pEnd, pEnd + 1, (filelength - (pEnd + 1 - pBuf) * sizeof(wchar_t)));
        filelength -= sizeof(wchar_t);
        // Remove $WCxxx?TrueText:
        memmove(pBuild, pSplit + 1, (filelength - (pSplit + 1 - pBuf) * sizeof(wchar_t)));
        filelength -= ((pSplit + 1 - pBuild) * sizeof(wchar_t));
    }
    return true;
}


bool InsertText(const char* def, char* pBuf, size_t& index, size_t& filelength, size_t maxlength, const std::string& Value) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholder(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }
    // Replace the $WCxxx$ string with the actual value
    char* pBuild = pBuf + index;
    const ptrdiff_t Expansion = Value.length() - strlen(def);
    if (Expansion < 0) {
        memmove(pBuild, pBuild - Expansion, filelength - ((pBuild - Expansion) - pBuf));
    } else if (Expansion > 0) {
        // Check for buffer overflow
        if (maxlength < Expansion + filelength)
            return false;
        memmove(pBuild + Expansion, pBuild, filelength - (pBuild - pBuf));
    }
    memmove(pBuild, Value.c_str(), Value.length());
    filelength += Expansion;
    return true;
}


bool InsertTextW(const wchar_t* def, wchar_t* pBuf, size_t& index, size_t& filelength, size_t maxlength, const std::string& Value) {
    // Search for first occurrence of def in the buffer, starting at index.
    if (!FindPlaceholderW(def, pBuf, index, filelength)) {
        // No more matches found.
        return false;
    }
    // Replace the $WCxxx$ string with the actual revision number
    wchar_t* pBuild = pBuf + index;
    const ptrdiff_t Expansion = Value.length() - wcslen(def);
    if (Expansion < 0) {
        memmove(pBuild, pBuild - Expansion, (filelength - ((pBuild - Expansion) - pBuf) * sizeof(wchar_t)));
    } else if (Expansion > 0) {
        // Check for buffer overflow
        if (maxlength < (Expansion * sizeof(wchar_t)) + filelength)
            return false;
        memmove(pBuild + Expansion, pBuild, (filelength - (pBuild - pBuf) * sizeof(wchar_t)));
    }
    const std::wstring wValue = tgit::str::GitUTF8ToWString(Value.c_str());
    memmove(pBuild, wValue.c_str(), wValue.length() * sizeof(wchar_t));
    filelength += (Expansion * sizeof(wchar_t));
    return true;
}


}
export using namespace TGitWCRev;
// NOLINTEND(*-avoid-c-arrays,*-pro-bounds-array-to-pointer-decay)
