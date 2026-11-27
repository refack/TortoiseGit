module;
#include <wil/resource.h>
#include <gitdll.h>
#include <git2/config.h>
#include <git2/errors.h>
#include <git2/index.h>
#include <git2/sys/errors.h>
#include <git2/sys/transport.h>
#include <git2/sys/filter.h>

#include <git2.h>
export module libgit2;


import std;
import til;
import str_utils;
import invarients;


export namespace wil {


// Owners for libgit2 handles. Every one is wil's, so there is no class to get
// wrong - the hand-rolled ones they replaced re-exposed a conversion operator
// through a using-declaration that MSVC refuses across a module boundary (C2248).
// No implicit conversion to the raw pointer: pass .get(), and .put() (or &x,
// which frees first) for an out-parameter.
template <typename T, void Free(T*)>
using unique_git = wil::unique_any<T*, decltype(Free), Free>;

using unique_git_object = unique_git<git_object, git_object_free>;
using unique_git_commit = unique_git<git_commit, git_commit_free>;
using unique_git_tree = unique_git<git_tree, git_tree_free>;
using unique_git_blob = unique_git<git_blob, git_blob_free>;
using unique_git_tag = unique_git<git_tag, git_tag_free>;
using unique_git_tree_entry = unique_git<git_tree_entry, git_tree_entry_free>;
using unique_git_reference = unique_git<git_reference, git_reference_free>;
using unique_git_repository = unique_git<git_repository, git_repository_free>;
using unique_git_config = unique_git<git_config, git_config_free>;
using unique_git_config_entry = unique_git<git_config_entry, git_config_entry_free>;
using unique_git_index = unique_git<git_index, git_index_free>;
using unique_git_submodule = unique_git<git_submodule, git_submodule_free>;
using unique_git_diff = unique_git<git_diff, git_diff_free>;
using unique_git_patch = unique_git<git_patch, git_patch_free>;
using unique_git_diff_stats = unique_git<git_diff_stats, git_diff_stats_free>;
using unique_git_remote = unique_git<git_remote, git_remote_free>;
using unique_git_reflog = unique_git<git_reflog, git_reflog_free>;
using unique_git_revwalk = unique_git<git_revwalk, git_revwalk_free>;
using unique_git_branch_iterator = unique_git<git_branch_iterator, git_branch_iterator_free>;
using unique_git_reference_iterator = unique_git<git_reference_iterator, git_reference_iterator_free>;
using unique_git_describe_result = unique_git<git_describe_result, git_describe_result_free>;
using unique_git_status_list = unique_git<git_status_list, git_status_list_free>;
using unique_git_note = unique_git<git_note, git_note_free>;
using unique_git_signature = unique_git<git_signature, git_signature_free>;
using unique_git_mailmap = unique_git<git_mailmap, git_mailmap_free>;
using unique_git_worktree = unique_git<git_worktree, git_worktree_free>;

// Structs libgit2 fills in place and disposes of by address; unique_struct
// derives from the struct, so &buf is a git_buf* and buf.ptr just works.
using unique_git_buf = wil::unique_struct<git_buf, decltype(&git_buf_dispose), git_buf_dispose>;
using unique_git_strarray = wil::unique_struct<git_strarray, decltype(&git_strarray_dispose), git_strarray_dispose>;

}


// NOLINTBEGIN(*-pro-type-vararg, bugprone-suspicious-stringview-data-usage)
export namespace tgit::libgit2 {
using str::CStringA;
using str::CStringW;


constexpr auto TGIT_INDEX_ENTRY_STAGEMASK = GIT_INDEX_ENTRY_STAGEMASK;
constexpr auto TGIT_INDEX_ENTRY_SKIP_WORKTREE = GIT_INDEX_ENTRY_SKIP_WORKTREE;


void SetLibGit2SearchPath(const int level, const CStringW& value) {
    const auto valueA = str::WStringToUTF8(value);
    git_libgit2_opts(GIT_OPT_SET_SEARCH_PATH, level, valueA.c_str());
}


void SetLibGit2SearchPath(const int level, const std::string_view value) {
    git_libgit2_opts(GIT_OPT_SET_SEARCH_PATH, level, value.data());
}


void SetLibGit2TemplatePath(const CStringW& value) {
    const auto valueA = CUnicodeUtils::StdGetUTF8(value);
    git_libgit2_opts(GIT_OPT_SET_TEMPLATE_PATH, valueA.c_str());
}


void libgit2_transport_register(const std::string_view prefix, const git_smart_subtransport_cb& callback) {
    static auto def = git_smart_subtransport_definition{.callback = callback};
    git_transport_register(prefix.data(), git_transport_smart, &def);
}


void SetLibGit2UserAgent() {
    git_libgit2_opts(GIT_OPT_SET_USER_AGENT, "TortoiseGit libgit2");
}


// The re-exported C API. An inline namespace, so `tgit::libgit2::git_x` and
// `using namespace libgit2;` keep working, while the global using-directive at
// the end of the file exposes only these C names to every importer. That is
// deliberate: headers like FetchProgressCommand.h spell them unqualified, and
// the rest of tgit::libgit2 (CStringA/CStringW, the SetLibGit2* helpers) stays
// out of the global namespace, where a CStringW from stdafx.h may already live.
inline namespace c_api {
using ::GIT_ENOTFOUND;
using ::GIT_FETCH_NO_PRUNE;
using ::GIT_FETCH_PRUNE;
using ::GIT_FETCH_PRUNE_UNSPECIFIED;
using ::GIT_FILEMODE_BLOB_EXECUTABLE;
using ::GIT_FILEMODE_COMMIT;
using ::GIT_FILEMODE_LINK;
using ::GIT_INDEX_ENTRY_SKIP_WORKTREE;
using ::GIT_INDEX_ENTRY_VALID;
using ::GIT_REMOTE_DOWNLOAD_TAGS_ALL;
using ::GIT_REMOTE_DOWNLOAD_TAGS_AUTO;
using ::GIT_REMOTE_DOWNLOAD_TAGS_NONE;
using ::GIT_WORKTREE_PRUNE_LOCKED;
using ::git_blob;
using ::git_blob_lookup;
using ::git_blob_rawsize;
using ::git_buf;
using ::git_cert;
using ::git_cert_t;
using ::git_cert_x509;
using ::git_checkout_options;
using ::git_commit;
using ::git_commit_committer;
using ::git_commit_lookup;
using ::git_commit_message;
using ::git_commit_message_encoding;
using ::git_commit_parent;
using ::git_commit_parentcount;
using ::git_commit_tree;
using ::git_config;
using ::git_config_add_file_ondisk;
using ::git_config_delete_entry;
using ::git_config_entry;
using ::git_config_foreach_cb;
using ::git_config_foreach_match;
using ::git_config_get_entry;
using ::git_config_get_multivar_foreach;
using ::git_config_level_t;
using ::git_config_new;
using ::git_config_set_bool;
using ::git_config_set_string;
using ::git_config_snapshot;
using ::git_credential;
using ::git_credential_userpass_plaintext_new;
using ::git_delta_t;
using ::git_diff_delta;
using ::git_diff_find_options;
using ::git_diff_find_similar;
using ::git_diff_options;
using ::git_diff_num_deltas;
using ::git_diff_tree_to_tree;
using ::git_error;
using ::git_error_clear;
using ::git_error_code;
using ::git_error_last;
using ::git_error_set_str;
using ::git_error_t;
using ::git_fetch_prune_t;
using ::git_filemode_t;
using ::git_filter_lookup;
using ::git_filter_register;
using ::git_graph_ahead_behind;
using ::git_index;
using ::git_index_add;
using ::git_index_add_bypath;
using ::git_index_conflict_get;
using ::git_index_entry;
using ::git_index_entrycount;
using ::git_index_find;
using ::git_index_get_byindex;
using ::git_index_get_bypath;
using ::git_index_new;
using ::git_index_read_tree;
using ::git_index_remove_bypath;
using ::git_index_write;
using ::git_indexer_progress;
using ::git_object;
using ::git_object_id;
using ::git_object_lookup;
using ::git_object_t;
using ::git_object_type;
using ::git_off_t;
using ::git_oid;
using ::git_patch_from_diff;
using ::git_patch_get_delta;
using ::git_patch_line_stats;
using ::git_reference;
using ::git_reference_shorthand;
using ::git_reference_target;
using ::git_reflog;
using ::git_reflog_append;
using ::git_reflog_entry_byindex;
using ::git_reflog_entry_committer;
using ::git_reflog_entry_id_new;
using ::git_reflog_entry_message;
using ::git_reflog_entrycount;
using ::git_reflog_read;
using ::git_reflog_write;
using ::git_remote_autotag_option_t;
using ::git_remote_completion_t;
using ::git_repository;
using ::git_repository_commondir;
using ::git_repository_config;
using ::git_repository_head;
using ::git_repository_head_detached;
using ::git_repository_head_for_worktree;
using ::git_repository_head_unborn;
using ::git_repository_index;
using ::git_repository_is_bare;
using ::git_repository_is_shallow;
using ::git_repository_is_worktree;
using ::git_repository_workdir;
using ::git_revparse_single;
using ::git_reset;
using ::git_reset_t;
using ::git_signature;
using ::git_signature_default;
using ::git_strarray;
using ::git_submodule;
using ::git_submodule_branch;
using ::git_submodule_foreach;
using ::git_submodule_lookup;
using ::git_submodule_path;
using ::git_time_t;
using ::git_tree;
using ::git_tree_entry;
using ::git_tree_entry_byindex;
using ::git_tree_entry_bypath;
using ::git_tree_entry_filemode;
using ::git_tree_entry_id;
using ::git_tree_entry_name;
using ::git_tree_entry_to_object;
using ::git_tree_entry_type;
using ::git_tree_entrycount;
using ::git_tree_id;
using ::git_tree_lookup;
using ::git_worktree;
using ::git_worktree_is_locked;
using ::git_worktree_is_prunable;
using ::git_worktree_list;
using ::git_worktree_lock;
using ::git_worktree_lookup;
using ::git_worktree_path;
using ::git_worktree_prune_options;
using ::git_worktree_prune_t;
using ::git_worktree_unlock;
using ::git_checkout_notify_t;
using ::git_diff_file;
using ::git_error_code;
using ::git_checkout_notify_t;
using ::git_remote_update_flags;
using ::git_remote_lookup;
using ::git_remote_create_anonymous;
using ::git_fetch_options;
using ::git_remote_callbacks;
using ::git_remote_add_fetch;
using ::git_remote_name;
using ::git_remote_fetch;
using ::git_checkout_strategy_t;
using ::git_clone_options;
using ::git_index_read;
using ::git_repository_init_options;
using ::git_remote;
using ::git_remote_create;
using ::git_repository_init_flag_t;
using ::git_repository_init_ext;
using ::git_clone;
using ::git_oid_is_zero;
using ::git_oid_equal;
using ::git_reference_name;
using ::git_reference_symbolic_target;
using ::git_note_message;
using ::git_tag_name;
using ::git_tag_message;

#pragma region GitRev
using ::git_oid_cmp;
using ::git_reference_t;
using ::git_commit_parent_id;
using ::git_commit_id;
using ::git_commit_author;
using ::git_commit_message_raw;
using ::git_reference_iterator_new;
using ::git_reference_next;
using ::git_reference_type;
using ::git_reference_resolve;
using ::git_reference_is_tag;
using ::git_tag_lookup;
using ::git_tag_target_id;
using ::git_graph_descendant_of;
using ::git_tag_tagger;
using ::git_commit_summary;
using ::git_reference_is_branch;
using ::git_branch_upstream_name;
#pragma endregion


// Reigning in MACROS
// NOLINTBEGIN(*-invalid-enum-default-initialization)
constexpr auto GIT_CHECKOUT_OPTIONS_INIT_V = git_checkout_options GIT_CHECKOUT_OPTIONS_INIT;
constexpr auto GIT_FETCH_OPTIONS_INIT_V = git_fetch_options GIT_FETCH_OPTIONS_INIT;
constexpr auto GIT_WORKTREE_PRUNE_OPTIONS_INIT_V = git_worktree_prune_options GIT_WORKTREE_PRUNE_OPTIONS_INIT;
constexpr auto GIT_CLONE_OPTIONS_INIT_V = git_clone_options GIT_CLONE_OPTIONS_INIT;
constexpr auto GIT_REPOSITORY_INIT_OPTIONS_INIT_V = git_repository_init_options GIT_REPOSITORY_INIT_OPTIONS_INIT;
constexpr auto GIT_DIFF_OPTIONS_INIT_V = git_diff_options GIT_DIFF_OPTIONS_INIT;
// NOLINTEND(*-invalid-enum-default-initialization)
static_assert(GIT_FILTER_CRLF_PRIORITY == 0);
static_assert(GIT_FILTER_IDENT_PRIORITY == 100);
static_assert(GIT_FILTER_DRIVER_PRIORITY == 200);
#undef GIT_FILTER_CRLF_PRIORITY
#undef GIT_FILTER_IDENT_PRIORITY
#undef GIT_FILTER_DRIVER_PRIORITY
constexpr auto GIT_FILTER_CRLF_PRIORITY = 0;
constexpr auto GIT_FILTER_IDENT_PRIORITY = 100;
constexpr auto GIT_FILTER_DRIVER_PRIORITY = 200;

// boundary; this is its value, visible unqualified like the C names above.
} // inline namespace c_api

// Overload
int git_config_add_file_ondisk(
    git_config* cfg,
    const std::filesystem::path& path,
    const git_config_level_t level,
    const git_repository* repo,
    const int force
) {
    return ::git_config_add_file_ondisk(cfg, path.string().c_str(), level, repo, force);
}


auto OpenGitRepository(const wil::zstring_view gitDirUtf8) {
    wil::unique_git_repository repo;
    if (!git_repository_open(repo.put(), gitDirUtf8.c_str()))
        tgit::invarients::LatchObjectFormat(git_repository_oid_type(repo.get()));
    return repo;
}


constexpr bool is_mode_tree(const int filemode) {
    return filemode & git_filemode_t::GIT_FILEMODE_TREE;
}
constexpr bool is_not_mode_tree(const int filemode) {
    return filemode && !is_mode_tree(filemode);
}


using libgit2_token = til::scoped_lib<git_libgit2_init, git_libgit2_shutdown>;


#pragma region Trampolines

template <typename Fn>
int tag_foreach(git_repository* repo, Fn&& fn) {
    return git_tag_foreach(
        repo,
        [](const char* name, git_oid* oid, void* payload) { return (*static_cast<std::remove_reference_t<Fn>*>(payload))(name, oid); },
        std::addressof(fn)
    );
}

template <typename Fn>
int lookup_mailmap(const GIT_MAILMAP& mailmap, const char** email1, const char** name1, const char* email2, Fn&& fn) {
    return git_lookup_mailmap(
        mailmap,
        email1,
        name1,
        email2,
        std::addressof(fn),
        [](void* payload) -> const char* { return (*static_cast<std::remove_reference_t<Fn>*>(payload))(); }
    );
}

#pragma endregion


namespace gitdll {
using ::GIT_COMMIT;
using ::GIT_COMMIT_LIST;
using ::GIT_HASH;
using ::git_get_commit_from_hash;
using ::git_free_commit;
using ::git_get_sha1;
using ::git_get_commit_first_parent;
using ::git_get_commit_next_parent;
}


}

// Global visibility for the C API only (see c_api above); same entities as
// git2.h's, so a TU that also includes git2.h textually sees no ambiguity.
export using namespace tgit::libgit2::c_api;

// NOLINTEND(*-pro-type-vararg, bugprone-suspicious-stringview-data-usage)
