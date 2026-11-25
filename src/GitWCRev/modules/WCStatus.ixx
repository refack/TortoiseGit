module;
#include <Windows.h>
#include <git2.h>
export module WCStatus;

import std;
import wil;
import libgit2;
import str_utils;
import PathUtils;
import GitWCRev;

// The wil shim's LoadIconEx imports LoadIconWithScaleDown, which only comctl32 v6 exports:
// an executable that links the shim without this does not load (STATUS_ORDINAL_NOT_FOUND).
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace fs = std::filesystem;
using namespace std::string_view_literals;


namespace TGitWCRev::status {

#pragma region Config search paths
// Deliberately not TGitH's GetHomeDirectory & co. (Git.ixx): those read state that
// CGit::CheckMsysGitDir sets up, and a build-step tool does not go looking for git.exe.

fs::path Env(const PCWSTR name) {
    return wil::TryGetEnvironmentVariable(name).value_or(std::wstring{});
}


DWORD Setting(const wil::zwstring_view name) {
    return wil::reg::try_get_dword(HKEY_CURRENT_USER, wil::reg::TortoiseGitKey, name).value_or(0);
}


bool IsDirectory(const fs::path& path) {
    std::error_code ec;
    return fs::is_directory(path, ec);
}


fs::path HomeDir() {
    if (auto home = Env(L"HOME"); !home.empty())
        return home;

    const auto drive = wil::TryGetEnvironmentVariable(L"HOMEDRIVE");
    const auto path = wil::TryGetEnvironmentVariable(L"HOMEPATH");
    if (drive && path && IsDirectory(*drive + *path))
        return *drive + *path;

    return Env(L"USERPROFILE");
}


fs::path XdgConfigDir() {
    if (const auto xdg = Env(L"XDG_CONFIG_HOME"); !xdg.empty())
        return xdg / L"git";

    constexpr DWORD git_2_46 = 2 << 24 | 46 << 16; // the first to read %APPDATA%\Git
    const bool posixGit = Setting(L"CygwinHack") == 1 || Setting(L"Msys2Hack") == 1;
    if (const auto appData = Env(L"APPDATA"); !appData.empty() && !posixGit && Setting(L"git_cached_version") >= git_2_46) {
        std::error_code ec;
        if (const auto dir = appData / L"Git"; fs::exists(dir / L"config", ec))
            return dir;
    }

    const auto home = HomeDir();
    return home.empty() ? home : home / L".config" / L"git";
}


/// The directory of the system gitconfig, as TortoiseGit recorded it.
fs::path SystemConfigDir() {
    return fs::path{wil::reg::try_get_string(HKEY_CURRENT_USER, wil::reg::TortoiseGitKey, L"SystemConfig").value_or(std::wstring{})}.parent_path();
}


void SetConfigSearchPaths() {
    const auto set = [](const git_config_level_t level, const fs::path& dir) {
        tgit::libgit2::SetLibGit2SearchPath(level, std::string_view{tgit::str::WStringToUTF8(dir.native())});
    };
    set(GIT_CONFIG_LEVEL_SYSTEM, SystemConfigDir());
    set(GIT_CONFIG_LEVEL_GLOBAL, HomeDir());
    set(GIT_CONFIG_LEVEL_XDG, XdgConfigDir());
    set(GIT_CONFIG_LEVEL_PROGRAMDATA, {});
}
#pragma endregion


int ReadUnbornHead(git_repository* repo, GitWCRev_t& stat) {
    // unborn HEAD keeps the SHA1-sized zero id (GIT_REV_ZERO) until app-level SHA256 support lands
    stat.HeadHashReadable.assign(GIT_OID_SHA1_HEXSIZE, '0');
    stat.bIsUnborn = true;

    wil::unique_git_reference head;
    if (git_reference_lookup(head.put(), repo, "HEAD"))
        return ERR_GIT_ERR;

    const auto* const target = git_reference_symbolic_target(head.get());
    if (!target)
        return ERR_GIT_ERR;
    std::string_view branch{target};
    for (const auto prefix : {"refs/heads/"sv, "refs/"sv}) {
        if (branch.starts_with(prefix)) {
            branch.remove_prefix(prefix.size());
            break;
        }
    }
    stat.CurrentBranch = branch;
    return 0;
}


int ReadAuthor(git_repository* repo, const git_signature* sig, GitWCRev_t& stat) {
    wil::unique_git_signature resolved;
    if (wil::reg::try_get_tgit_bool(L"UseMailmap").value_or(true)) {
        wil::unique_git_mailmap mailmap;
        if (git_mailmap_from_repository(mailmap.put(), repo) || git_mailmap_resolve_signature(resolved.put(), mailmap.get(), sig))
            return ERR_GIT_ERR;
        sig = resolved.get();
    }
    stat.HeadAuthor = sig->name;
    stat.HeadEmail = sig->email;
    return 0;
}


int ReadHead(git_repository* repo, GitWCRev_t& stat) {
    wil::unique_git_reference head;
    if (git_repository_head(head.put(), repo) < 0)
        return ERR_GIT_ERR;
    stat.CurrentBranch = git_reference_shorthand(head.get());

    wil::unique_git_object object;
    if (git_reference_peel(object.put(), head.get(), GIT_OBJECT_COMMIT) < 0)
        return ERR_GIT_ERR;
    const git_oid* oid = git_object_id(object.get());
    stat.HeadHashReadable = git_oid_tostr_s(oid);

    wil::unique_git_commit commit;
    if (git_commit_lookup(commit.put(), repo, oid) < 0)
        return ERR_GIT_ERR;
    const git_signature* sig = git_commit_author(commit.get());
    stat.HeadTime = sig->when.time;
    if (const int err = ReadAuthor(repo, sig, stat))
        return err;

    auto tag_foreach_callback = [&](const char*, const git_oid* tagoid) {
        if (git_oid_cmp(tagoid, oid) == 0) {
            stat.bIsTagged = true;
            return 0;
        }

        wil::unique_git_tag tag;
        if (git_tag_lookup(tag.put(), repo, tagoid))
            return 0; // not an annotated tag

        wil::unique_git_object tagObject;
        if (git_tag_peel(tagObject.put(), tag.get()))
            return -1;

        if (git_oid_cmp(git_object_id(tagObject.get()), oid) == 0)
            stat.bIsTagged = true;
        return 0;
    };
    if (tgit::libgit2::tag_foreach(repo, tag_foreach_callback))
        return ERR_GIT_ERR;

    // count the first-parent revisions from HEAD to the first commit
    wil::unique_git_revwalk walker;
    if (git_revwalk_new(walker.put(), repo) < 0)
        return ERR_GIT_ERR;
    git_revwalk_simplify_first_parent(walker.get());
    if (git_revwalk_push_head(walker.get()) < 0)
        return ERR_GIT_ERR;
    for (git_oid ancestor; !git_revwalk_next(&ancestor, walker.get());)
        ++stat.NumCommits;

    return 0;
}


/// The patterns in .GitWCRevignore, as negated pathspecs.
std::set<std::string> IgnorePatterns(const fs::path& workdir) {
    std::set<std::string> patterns;
    std::ifstream file{workdir / L".GitWCRevignore"};
    for (std::string line; std::getline(file, line);) {
        if (!line.empty())
            patterns.insert('!' + line);
    }
    return patterns;
}


void ReadSubmodule(git_repository* repo, const char* name, GitWCRev_t& stat) {
    stat.bHasSubmodule = true;

    unsigned int status = 0;
    if (git_submodule_status(&status, repo, name, GIT_SUBMODULE_IGNORE_UNSPECIFIED))
        return;
    if (status & GIT_SUBMODULE_STATUS_WD_MODIFIED) // HEAD of submodule not matching
        stat.bHasSubmoduleNewCommits = true;
    else if (status & (GIT_SUBMODULE_STATUS_WD_INDEX_MODIFIED | GIT_SUBMODULE_STATUS_WD_WD_MODIFIED))
        stat.bHasSubmoduleMods = true;
    else if (status & GIT_SUBMODULE_STATUS_WD_UNTRACKED)
        stat.bHasSubmoduleUnversioned = true;
}


int ReadWorkTree(git_repository* repo, const std::wstring& path, GitWCRev_t& stat) {
    const std::string workdir{git_repository_workdir(repo)};

    // workdir always ends with a slash, however, path is not guaranteed to
    auto relative = tgit::str::WStringToUTF8(path);
    std::ranges::replace(relative, '\\', '/');
    relative.erase(0, workdir.size());

    const auto ignored = stat.bNoIgnoreFile ? std::set<std::string>{} : IgnorePatterns(tgit::str::UTF8ToWString(workdir));
    std::vector<const char*> pathspec;
    if (!relative.empty())
        pathspec.push_back(relative.c_str());
    for (const auto& pattern : ignored)
        pathspec.push_back(pattern.c_str());
    if (relative.empty() && !ignored.empty())
        pathspec.push_back("*");

    git_status_options options = GIT_STATUS_OPTIONS_INIT;
    options.flags = GIT_STATUS_OPT_INCLUDE_UNTRACKED | GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS;
    if (stat.bNoSubmodules)
        options.flags |= GIT_STATUS_OPT_EXCLUDE_SUBMODULES;
    options.pathspec = {const_cast<char**>(pathspec.data()), pathspec.size()};

    wil::unique_git_status_list list;
    if (git_status_list_new(list.put(), repo, &options) < 0)
        return ERR_GIT_ERR;

    for (size_t i = 0, count = git_status_list_entrycount(list.get()); i < count; ++i) {
        const git_status_entry* entry = git_status_byindex(list.get(), i);
        if (entry->index_to_workdir && entry->index_to_workdir->new_file.mode == GIT_FILEMODE_COMMIT)
            ReadSubmodule(repo, entry->index_to_workdir->new_file.path, stat);
        else if (entry->status == GIT_STATUS_WT_NEW || entry->status == GIT_STATUS_INDEX_NEW)
            stat.HasUnversioned = true;
        else if (entry->status != GIT_STATUS_CURRENT)
            stat.HasMods = true;
    }

    if (relative.empty())
        stat.bIsGitItem = true; // working tree root is always versioned
    else if (IsDirectory(path))
        stat.bIsGitItem = false; // directories are unversioned in Git
    else {
        unsigned int status = 0;
        stat.bIsGitItem = git_status_file(&status, repo, relative.c_str()) == GIT_OK
            && !(status & (GIT_STATUS_WT_NEW | GIT_STATUS_IGNORED | GIT_STATUS_INDEX_NEW));
    }
    return 0;
}

}


export namespace TGitWCRev {

/// The full path, in the case the file system has it. GetFullPathName() keeps the
/// case it was given; Windows does not mind, but the git index is case sensitive.
/// The round trip through the short form is what fixes it.
std::wstring CanonicalPath(const wchar_t* path) {
    using PathUtils::FillFromWinApi;
    auto full = FillFromWinApi(GetFullPathNameW(path, 0, nullptr, nullptr), [&](wchar_t* buf, DWORD n) { return GetFullPathNameW(path, n, buf, nullptr); });
    const auto shortened = FillFromWinApi(GetShortPathNameW(full.c_str(), nullptr, 0), [&](wchar_t* buf, DWORD n) { return GetShortPathNameW(full.c_str(), buf, n); });
    if (shortened.empty())
        return full;
    return FillFromWinApi(GetLongPathNameW(shortened.c_str(), nullptr, 0), [&](wchar_t* buf, DWORD n) { return GetLongPathNameW(shortened.c_str(), buf, n); });
}


/// \param path a CanonicalPath. \return 0 or an Err.
int GetStatus(const std::wstring& path, GitWCRev_t& stat) {
    status::SetConfigSearchPaths();

    wil::unique_git_buf dotgitdir;
    if (git_repository_discover(&dotgitdir, tgit::str::WStringToUTF8(path).c_str(), 0, nullptr) < 0)
        return ERR_NOWC;

    // A raw open, as before: routing this through til::OpenGitRepository would also
    // latch the object format, a behaviour change of its own (step 11), not part of
    // retiring the bridge.
    wil::unique_git_repository repo;
    if (git_repository_open(repo.put(), dotgitdir.ptr) || git_repository_is_bare(repo.get()))
        return ERR_NOWC;

    const int unborn = git_repository_head_unborn(repo.get());
    if (unborn < 0)
        return ERR_GIT_ERR;
    if (const int err = unborn ? status::ReadUnbornHead(repo.get(), stat) : status::ReadHead(repo.get(), stat))
        return err;
    return status::ReadWorkTree(repo.get(), path, stat);
}


int GetStatusUnCleanPath(const wchar_t* path, GitWCRev_t& stat) {
    return GetStatus(CanonicalPath(path), stat);
}

}
