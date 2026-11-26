module;
#include <git2.h>
export module GitOps;

// Library entry points collapsed out of SharedMFC dialogs: each one was spelled
// inline as a cast/convert/lookup chain over one or two libgit2 calls, often
// twice. A holding pen for now - the functions are expected to move to their
// natural owners once the set is big enough to show where those are.
//
// MFC-free and string-free on purpose: results are enums and std::wstring, and
// the dialogs keep the IDS_* text.

import std;
import wil;
import str_utils;
import libgit2;
import TGitPath;
import git_h;

namespace fs = std::filesystem;


export namespace GitOps {


// ---- Config files by level ------------------------------------------------------

/// Adds the file TortoiseGit locates for \a level (LOCAL, GLOBAL, XDG or SYSTEM)
/// to \a config, UTF-8 encoded. libgit2's error, GIT_EINVALID for any other level.
/// Priority is libgit2's (by level), not the order of calls.
int AddConfigFile(git_config* const config, const git_config_level_t level, const git_repository* const repo = nullptr) {
    fs::path path;
    switch (level) {
    case GIT_CONFIG_LEVEL_LOCAL:
        path = TGitH::GetGitLocalConfig();
        break;
    case GIT_CONFIG_LEVEL_GLOBAL:
        path = TGitH::GetGitGlobalConfig();
        break;
    case GIT_CONFIG_LEVEL_XDG:
        path = TGitH::GetGitGlobalXDGConfig();
        break;
    case GIT_CONFIG_LEVEL_SYSTEM:
        path = TGitH::GetGitSystemConfig();
        break;
    default:
        return GIT_EINVALID;
    }
    return git_config_add_file_ondisk(config, TGitPath::ToGitPathA(path.native()).c_str(), level, repo, /*force*/ 0);
}


/// LOCAL, GLOBAL, XDG and SYSTEM at TortoiseGit's locations - git_repository_config
/// would use libgit2's own search paths. Errors are not reported: a level that
/// fails to load is absent, and git_error_last() says why.
wil::unique_git_config OpenConfig(const git_repository* const repo = nullptr) {
    wil::unique_git_config config;
    git_config_new(config.put());
    for (const auto level : {GIT_CONFIG_LEVEL_LOCAL, GIT_CONFIG_LEVEL_GLOBAL, GIT_CONFIG_LEVEL_XDG, GIT_CONFIG_LEVEL_SYSTEM})
        AddConfigFile(config.get(), level, repo);
    return config;
}


/// The config `git config --global` writes to: libgit2 writes to the highest
/// level present, so ~/.gitconfig wins unless only the XDG file exists.
std::expected<wil::unique_git_config, int> OpenGlobalConfigForWrite() {
    wil::unique_git_config config;
    git_config_new(config.put());
    if (const int err = AddConfigFile(config.get(), GIT_CONFIG_LEVEL_XDG))
        return std::unexpected{err};
    std::error_code ec;
    if (fs::exists(TGitH::GetGitGlobalConfig(), ec) || !fs::exists(TGitH::GetGitGlobalXDGConfig(), ec)) {
        if (const int err = AddConfigFile(config.get(), GIT_CONFIG_LEVEL_GLOBAL))
            return std::unexpected{err};
    }
    return config;
}


// ---- Pull ----------------------------------------------------------------------

enum class PullRebase : std::uint8_t {
    Off,
    On,
    Merges,	///< pull.rebase=merges, git's successor to "preserve"
};


/// What `git pull` would do on \a branch: branch.<name>.rebase, else pull.rebase.
/// Off for a detached HEAD, an unset key, or a value that is neither a bool nor
/// "merges". Only an *unset* branch key falls through to pull.rebase.
PullRebase GetPullRebase(git_repository* const repo, const std::wstring_view branch) {
    if (!repo || git_repository_head_detached(repo) == 1)
        return PullRebase::Off;

    wil::unique_git_config config;
    if (git_repository_config(config.put(), repo))
        return PullRebase::Off;

    const std::wstring branchKey = std::format(L"branch.{}.rebase", branch);
    for (const std::wstring_view key : {std::wstring_view{branchKey}, std::wstring_view{L"pull.rebase"}}) {
        const auto value = TGitH::TryGetConfigBool(config.get(), key);
        if (value)
            return *value ? PullRebase::On : PullRebase::Off;
        if (value.error() == GIT_ENOTFOUND)
            continue;
        // set, but not a bool
        return TGitH::TryGetConfigString(config.get(), key).value_or(std::wstring{}) == L"merges" ? PullRebase::Merges : PullRebase::Off;
    }
    return PullRebase::Off;
}


// ---- Submodules ----------------------------------------------------------------

/// submodule.<name>.branch of the submodule checked out at \a workTree, as its
/// superproject configures it; empty if \a workTree is not a registered
/// submodule, or names no branch.
std::wstring GetDefaultTrackingBranch(const fs::path& workTree) {
    std::wstring superRoot;
    if (!TGitPath::CTGitPath(workTree.c_str()).IsRegisteredSubmoduleOfParentProject(&superRoot))
        return {};
    const wil::unique_git_repository superRepo = TGitH::OpenGitRepository(superRoot);
    if (!superRepo)
        return {};
    // UTF-8 with forward slashes, as .gitmodules spells it - generic_string() is the ACP
    const std::string submodulePath = TGitPath::ToGitPathA(workTree.lexically_relative(superRoot).native());
    wil::unique_git_submodule submodule;
    if (git_submodule_lookup(submodule.put(), superRepo.get(), submodulePath.c_str()))
        return {};
    return tgit::str::GitUTF8ToWString(git_submodule_branch(submodule.get()));	// "or NULL": reads as empty
}


// ---- Ref updates ---------------------------------------------------------------

/// How a ref moved. The order is the sort order of CGitRefCompareList's Change
/// column, so do not reorder.
enum class RefChange : std::uint8_t {
    Unknown,	///< nothing to compare, or the commit graph could not be walked
    New,
    Deleted,
    FastForward,
    NewerTime,	///< diverged; the new tip is committed later
    Rewind,
    OlderTime,	///< diverged; the new tip is committed earlier
    SameTime,	///< diverged; both tips committed at the same second
    Same,
};


struct RefChangeResult {
    RefChange kind = RefChange::Unknown;
    std::size_t commits = 0;	///< ahead for FastForward, behind for Rewind
};


/// Classifies a ref moving from \a oldOid to \a newOid. A null or zero oid is
/// an absent side (New / Deleted).
RefChangeResult ClassifyRefChange(git_repository* const repo, const git_oid* const oldOid, const git_oid* const newOid) {
    const bool hasOld = oldOid && !git_oid_is_zero(oldOid);
    const bool hasNew = newOid && !git_oid_is_zero(newOid);
    if (!hasOld && !hasNew)
        return {};
    if (!hasOld)
        return {RefChange::New};
    if (!hasNew)
        return {RefChange::Deleted};
    if (git_oid_equal(oldOid, newOid))
        return {RefChange::Same};

    std::size_t ahead = 0, behind = 0;
    if (git_graph_ahead_behind(&ahead, &behind, repo, newOid, oldOid))
        return {};
    if (ahead > 0 && behind == 0)
        return {RefChange::FastForward, ahead};
    if (ahead == 0 && behind > 0)
        return {RefChange::Rewind, behind};

    // diverged: fall back to committer time; a commit that cannot be read counts as 0
    const auto committed = [repo](const git_oid* const oid) -> git_time_t {
        wil::unique_git_commit commit;
        return git_commit_lookup(commit.put(), repo, oid) ? 0 : git_commit_committer(commit.get())->when.time;
    };
    const git_time_t oldTime = committed(oldOid);
    const git_time_t newTime = committed(newOid);
    if (oldTime < newTime)
        return {RefChange::NewerTime};
    if (oldTime > newTime)
        return {RefChange::OlderTime};
    return {RefChange::SameTime};
}


} // namespace GitOps
