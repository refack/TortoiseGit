module;
#include <cstring>
#include <exception>
#include <libtgit/sanity.h>
export module GitRev;


import std;
import wil;
import libgit2;
import str_utils;
import git_h;
import GitMailmap;
import GitHash;
import invarients;

using namespace tgit;
using namespace libgit2;
using str::CStringW;


enum {
    LOG_REV_AUTHOR_NAME = L'0',
    LOG_REV_AUTHOR_EMAIL = L'1',
    LOG_REV_AUTHOR_DATE = L'2',
    LOG_REV_COMMIT_NAME = L'3',
    LOG_REV_COMMIT_EMAIL = L'4',
    LOG_REV_COMMIT_DATE = L'5',
    LOG_REV_COMMIT_SUBJECT = L'6',
    LOG_REV_COMMIT_BODY = L'7',
    LOG_REV_COMMIT_HASH = L'8',
    LOG_REV_COMMIT_PARENT = L'9',
    LOG_REV_COMMIT_FILE = L'A',
    LOG_REV_ITEM_BEGIN = L'B',
    LOG_REV_ITEM_END = L'C',
};



export namespace TGitRev {

// PickRef's kind mask: callers (ChooseVersion, BranchCombox, PushDlg, FormatPatchDlg, ...) pass it.
constexpr auto gPickRef_Head = 1U;
constexpr auto gPickRef_Tag = 2U;
constexpr auto gPickRef_Remote = 4U;
constexpr auto gPickRef_All = gPickRef_Head | gPickRef_Tag | gPickRef_Remote;
constexpr auto gPickRef_NoTag = gPickRef_All & ~gPickRef_Tag;

constexpr auto REFS_HEADS_PREFIX = L"refs/heads/"_zv;


struct GitRev {
    using TimeType = tgit::wstr::CTime;

protected:
    CStringW m_AuthorName{};
    CStringW m_AuthorEmail{};
    TimeType m_AuthorDate{};
    CStringW m_CommitterName{};
    CStringW m_CommitterEmail{};
    TimeType m_CommitterDate{};
    CStringW m_Subject{};
    CStringW m_Body{};
    git_object_t m_objectType = libgit2::git_object_t::GIT_OBJECT_INVALID;

    CStringW m_sErr{};

public:
    // public for the unit tests, which build revisions by hand
    CGitHash m_CommitHash{};
    GIT_REV_LIST m_ParentHash{};

    GitRev() = default;
    virtual ~GitRev() = default;

    [[nodiscard]] CStringW GetAuthorName() const { return m_AuthorName; }
    [[nodiscard]] CStringW GetAuthorEmail() const { return m_AuthorEmail; }
    [[nodiscard]] TimeType GetAuthorDate() const { return m_AuthorDate; }
    [[nodiscard]] CStringW GetCommitterName() const { return m_CommitterName; }
    [[nodiscard]] CStringW GetCommitterEmail() const { return m_CommitterEmail; }
    [[nodiscard]] TimeType GetCommitterDate() const { return m_CommitterDate; }
    [[nodiscard]] CStringW GetSubject() const { return m_Subject; }
    [[nodiscard]] CStringW GetBody() const { return m_Body; }
    [[nodiscard]] int ParentsCount() const { return static_cast<int>(m_ParentHash.size()); }
    [[nodiscard]] bool IsCommit() const { return m_objectType == git_object_t::GIT_OBJECT_COMMIT; }
    [[nodiscard]] CStringW GetLastErr() const { return m_sErr; }

    virtual void Clear();

    /*
     * The pseudo-revision standing for "the working copy" rather than a commit.
     * Not constexpr: its width follows the repository's object format, so it is only
     * known once that has been latched (see GitObjectFormat.h).
     */
    [[nodiscard]] static const wchar_t* GetWorkingCopyRef() noexcept { return tgit::invarients::ZeroRevSV().data(); } // a literal: NUL-terminated

    /// refname is the working-copy sentinel, or an abbreviation of it at least 8 characters long
    [[nodiscard]] static bool IsWorkingCopyRef(const CStringW& refname) noexcept {
        return refname.GetLength() >= 8 && tgit::invarients::ZeroRevSV().starts_with(str::as_view(refname));
    }


    int GetCommit(const CStringW& refname, bool allowTree = false);


    int GetCommit(const std::wstring_view refname) {
        return GitRev::GetCommit(CStringW{refname.data(), win32_cast(refname.size())});
    }


    int GetParentFromHash(const CGitHash& hash);


    int GetCommitFromHash(const CGitHash& hash) {
        [[maybe_unused]] CAutoLocker lock(g_Git.m_critGitDllSec);
        g_Git.CheckAndInitDll();
        return this->GetCommitFromHash_withoutLock(hash);
    }


    void ApplyMailmap(const GitMailmap::CGitMailmap& mailmap = CGitMailmap());

protected:
    int ParserFromCommit(const gitdll::GIT_COMMIT* commit);
    int ParserParentFromCommit(const gitdll::GIT_COMMIT* commit);
    int ParserFromCommit(const git_commit* commit);


    int GetCommitFromHash(git_repository* repo, const CGitHash& hash) {
        Expects(repo);
        wil::unique_git_commit commit;
        if (git_commit_lookup(commit.put(), repo, hash) < 0) {
            m_sErr = TGitH::GetLibGit2LastErr();
            return -1;
        }

        return ParserFromCommit(commit.get());
    }


    int GetCommit(git_repository* repo, const CStringW& refname);


    int ParserParentFromCommit(const git_commit* commit) {
        m_ParentHash.clear();
        const unsigned int parentCount = git_commit_parentcount(commit);
        for (unsigned int i = 0; i < parentCount; ++i)
            m_ParentHash.emplace_back(git_commit_parent_id(commit, i));

        return 0;
    }

private:
    int GetCommitFromHash_withoutLock(const CGitHash& hash);
};



class GitRevRefBrowser : public GitRev {
public:
    using MAP_REF_GITREVREFBROWSER = std::map<CStringW, GitRevRefBrowser>;
    using GitRev::m_objectType;

    GitRevRefBrowser() = default;

    CStringW m_Description{};
    CStringW m_UpstreamRef{};


    void Clear() override {
        GitRev::Clear();
        m_Description.Empty();
        m_UpstreamRef.Empty();
    }


    // static, as it was before the module move: it builds a map of fresh entries and
    // reads nothing of *this. Every caller (BrowseRefsDlg, the unit tests) calls it so.
    // NOLINTNEXTLINE(*-function-cognitive-complexity)
    static int GetGitRevRefMap(MAP_REF_GITREVREFBROWSER& map, int mergefilter, CStringW& err, const int m_pickRef_Kind) {
        const auto filterCallback = [m_pickRef_Kind](const str::CStringW& refName) {
            //Use ref based on m_pickRef_Kind
            if (StringUtils::StartsWith(refName, REFS_HEADS_PREFIX.c_str()) && !(m_pickRef_Kind & gPickRef_Head))
                return false; //Skip
            if (StringUtils::StartsWith(refName, L"refs/tags/") && !(m_pickRef_Kind & gPickRef_Tag))
                return false; //Skip
            if (StringUtils::StartsWith(refName, L"refs/remotes/") && !(m_pickRef_Kind & gPickRef_Remote))
                return false; //Skip
            if (m_pickRef_Kind == gPickRef_Remote && !StringUtils::StartsWith(refName, L"refs/remotes/"))
                // do not show refs/stash if only remote branches are requested
                    return false;
            return true;
        };
        err.Empty();
        TGitH::dict_t descriptions;
        TGitH::g_Git.GetBranchDescriptions(descriptions);

        CGitMailmap mailmap;
        if (g_Git.UsingLibGit2(TGitH::GIT_CMD_FOREACHREF) && mergefilter <= 0)
        // libgit2 implementation is significantly slower because of "git_graph_descendant_of", hence, only use it when merge status is not a filter
        {
            wil::unique_git_repository repo = g_Git.GetGitRepository();
            if (!repo) {
                err = TGitH::GetLibGit2LastErr();
                return -1;
            }

            wil::unique_git_reference head;
            if (mergefilter > 0) {
                if (const auto ret = git_repository_head(head.put(), repo.get()); ret == git_error_code::GIT_EUNBORNBRANCH) {
                    mergefilter = 0;
                } else if (ret < 0) {
                    err = TGitH::GetLibGit2LastErr();
                    return -1;
                }
            }

            wil::unique_git_reference_iterator iter;
            if (git_reference_iterator_new(iter.put(), repo.get()) < 0) {
                err = TGitH::GetLibGit2LastErr();
                return -1;
            }

            wil::unique_git_reference ref;
            int error;
            while (!(error = git_reference_next(ref.put(), iter.get()))) {
                CStringW refName = str::GitUTF8ToCStringW(libgit2::git_reference_name(ref.get()));
                if (filterCallback(refName))
                    continue;

                if (git_reference_type(ref.get()) == git_reference_t::GIT_REFERENCE_SYMBOLIC) {
                    wil::unique_git_reference target;
                    if (git_reference_resolve(target.put(), ref.get())) {
                        err = TGitH::GetLibGit2LastErr();
                        return -1;
                    }
                    ref.swap(target);
                }

                wil::unique_git_tag tag;
                if (git_reference_is_tag(ref.get()))
                    git_tag_lookup(tag.put(), repo.get(), git_reference_target(ref.get()));

                if (mergefilter > 0) {
                    const git_oid* oid = git_reference_target(ref.get());
                    if (tag)
                        oid = git_tag_target_id(tag.get());

                    const int ret = git_graph_descendant_of(repo.get(), git_reference_target(head.get()), oid);
                    if (ret < 0) {
                        err = TGitH::GetLibGit2LastErr();
                        return -1;
                    }
                    if (mergefilter == 1 && ret == 0 && git_oid_cmp(oid, git_reference_target(head.get())) != 0)
                        continue;
                    if (mergefilter == 2 && (ret == 1 || git_oid_cmp(oid, git_reference_target(head.get())) == 0))
                        continue;
                }

                GitRevRefBrowser entry;
                entry.m_CommitHash = CGitHash(git_reference_target(ref.get())); // the git_oid* constructor is explicit
                if (git_reference_is_tag(ref.get()) && tag) {
                    entry.m_objectType = git_object_t::GIT_OBJECT_TAG;
                    const char* msg = git_tag_message(tag.get());
                    if (const char* body = std::strchr(msg, '\n'); !body)
                        entry.m_Subject = str::UTF8ToWString(str::cstr_range_s(msg)).c_str();
                    else
                        entry.m_Subject = CUnicodeUtils::StdGetUnicode<CStringW>(std::string_view(msg, body - msg)); // a slice: sized
                    auto tagger = git_tag_tagger(tag.get());
                    if (tagger) {
                        entry.m_CommitterName = str::UTF8ToWString(str::cstr_range_s(tagger->name)).c_str();
                        entry.m_CommitterEmail = str::UTF8ToWString(str::cstr_range_s(tagger->email)).c_str();
                        entry.m_CommitterDate = tagger->when.time;
                        if (mailmap)
                            entry.m_CommitterEmail = mailmap.TranslateAuthor(entry.m_CommitterEmail, entry.m_AuthorEmail);
                        entry.m_AuthorName = entry.m_CommitterName;
                        entry.m_AuthorEmail = entry.m_CommitterEmail;
                        entry.m_AuthorDate = entry.m_CommitterDate;
                    }

                    map.emplace(refName, entry);

                    continue;
                }

                wil::unique_git_object object;
                if (git_object_lookup(object.put(), repo.get(), git_reference_target(ref.get()), git_object_t::GIT_OBJECT_ANY) < 0) {
                    err = TGitH::GetLibGit2LastErr();
                    return -1;
                }

                entry.m_objectType = git_object_type(object.get());

                if (git_object_type(object.get()) != git_object_t::GIT_OBJECT_COMMIT) {
                    map.emplace(refName, entry);
                    continue;
                }
                // the object is known to be a commit: ownership moves over as it did in CAutoCommit(CAutoObject&&)
                wil::unique_git_commit commit{reinterpret_cast<git_commit*>(object.release())};
                auto author = git_commit_author(commit.get());
                auto committer = git_commit_committer(commit.get());
                entry.m_Subject = str::GitUTF8ToCStringW(git_commit_summary(commit.get()));
                entry.m_AuthorName = str::GitUTF8ToCStringW(author->name);
                entry.m_AuthorEmail = str::GitUTF8ToCStringW(author->email);
                entry.m_AuthorDate = author->when.time;
                entry.m_CommitterName = str::GitUTF8ToCStringW(committer->name);
                entry.m_CommitterEmail = str::GitUTF8ToCStringW(committer->email);
                entry.m_CommitterDate = committer->when.time;
                if (mailmap) {
                    entry.m_AuthorName = mailmap.TranslateAuthor(entry.m_AuthorName, entry.m_AuthorEmail);
                    entry.m_CommitterName = mailmap.TranslateAuthor(entry.m_CommitterName, entry.m_CommitterEmail);
                }

                if (git_reference_is_branch(ref.get())) {
                    const auto key = refName.Mid(win32_size(REFS_HEADS_PREFIX));
                    entry.m_Description = descriptions[key.GetString()].c_str();

                    wil::unique_git_buf buf;
                    if (const auto ret = git_branch_upstream_name(&buf, repo.get(), git_reference_name(ref.get())); ret == 0) {
                        entry.m_UpstreamRef = CUnicodeUtils::DecodeUtf8UpToNul({buf.ptr, buf.ptr + buf.size}).c_str();
                    } else if (ret != GIT_ENOTFOUND) {
                        err = TGitH::GetLibGit2LastErr();
                        return -1;
                    }
                }

                map.emplace(refName, entry);
            }
            if (error != git_error_code::GIT_ITEROVER) {
                err = TGitH::GetLibGit2LastErr();
                return -1;
            }

            return 0;
        }

        std::vector<std::wstring> cmd{L"git.exe", L"for-each-ref"};
        switch (mergefilter) {
        case 1:
            cmd.insert(cmd.cend(), {L"--merged", L"HEAD"});
            break;
        case 2:
            cmd.insert(cmd.cend(), {L"--no-merged", L"HEAD"});
            break;
        default:
            break;
        }

        // One element. The %% doubling was Format's, and the surrounding quotes were
        // the command line's; neither is needed now.
        cmd.emplace_back(
            L"--format=%(refname)%04 %(objectname)%04 %(objecttype)%04 %(upstream)%04 %(subject)%04 %(authorname)%04 %(authoremail)%04 %(authordate:raw)%04 %(committername)%04 %(committeremail)%04 %(committerdate:raw)%04%(creator)%04 %(creatordate:raw)%03");

        CStringW allRefs;
        if (GitCall::Run(cmd, &allRefs, &err))
            return -1;

        int linePos = 0;
        CStringW singleRef;
        while (!(singleRef = allRefs.Tokenize(L"\03", linePos)).IsEmpty()) {
            singleRef.TrimLeft(L"\r\n");
            int valuePos = 0;
            CStringW refName = singleRef.Tokenize(L"\04", valuePos);

            if (refName.IsEmpty() || filterCallback(refName))
                continue;

            GitRevRefBrowser ref;
            ref.m_CommitHash = CGitHash::FromHexStr(singleRef.Tokenize(L"\04", valuePos).Trim());
            if (valuePos < 0)
                continue;
            CStringW objectType = singleRef.Tokenize(L"\04", valuePos).Trim();
            if (valuePos < 0)
                continue;
            if (objectType == L"commit")
                ref.m_objectType = git_object_t::GIT_OBJECT_COMMIT;
            else if (objectType == L"tag")
                ref.m_objectType = git_object_t::GIT_OBJECT_TAG;
            else if (objectType == L"tree")
                ref.m_objectType = git_object_t::GIT_OBJECT_TREE;
            ref.m_UpstreamRef = singleRef.Tokenize(L"\04", valuePos).Trim();
            if (valuePos < 0)
                continue;
            ref.m_Subject = singleRef.Tokenize(L"\04", valuePos).Trim();
            if (valuePos < 0)
                continue;
            ref.m_AuthorName = singleRef.Tokenize(L"\04", valuePos).Trim();
            if (valuePos < 0)
                continue;
            CStringW email = singleRef.Tokenize(L"\04", valuePos).Trim().Trim(L"<>");
            if (valuePos < 0)
                continue;
            CStringW date = singleRef.Tokenize(L"\04", valuePos).Trim();
            ref.m_AuthorDate = _wtoll(date);
            ref.m_CommitterName = singleRef.Tokenize(L"\04", valuePos).Trim();
            if (valuePos < 0)
                continue;
            CStringW committerEmail = singleRef.Tokenize(L"\04", valuePos).Trim().Trim(L"<>");
            if (valuePos < 0)
                continue;
            ref.m_CommitterDate = _wtoll(singleRef.Tokenize(L"\04", valuePos).Trim());
            if (ref.m_AuthorName.IsEmpty()) {
                ref.m_AuthorName = singleRef.Tokenize(L"\04", valuePos).Trim();
                if (valuePos < 0)
                    continue;
                constexpr auto DELIM = L" <"_zv;
                email = ref.m_AuthorName.Mid(ref.m_AuthorName.Find(DELIM.c_str()) + win32_size(DELIM));
                email.Truncate((std::max)(0, email.Find(L'>')));
                ref.m_AuthorName.Truncate((std::max)(0, ref.m_AuthorName.Find(L" <")));
                date = singleRef.Tokenize(L"\04", valuePos).Trim();
                ref.m_AuthorDate = _wtoll(date);
                if (ref.m_CommitterName.IsEmpty()) {
                    ref.m_CommitterName = ref.m_AuthorName;
                    committerEmail = email;
                    ref.m_CommitterDate = ref.m_AuthorDate;
                }
            }
            if (mailmap) {
                ref.m_AuthorName = mailmap.TranslateAuthor(ref.m_AuthorName, email);
                ref.m_CommitterName = mailmap.TranslateAuthor(ref.m_CommitterName, committerEmail);
            }

            if (tgit::wstr::StartsWith(refName, L"refs/heads/"))
                ref.m_Description = descriptions[std::wstring(refName.Mid(win32_size(REFS_HEADS_PREFIX)))].c_str();

            map.emplace(refName, ref);
        }

        return 0;
    }
};



// TortoiseProc spells it unqualified, as the header-era typedef was
using MAP_REF_GITREVREFBROWSER = GitRevRefBrowser::MAP_REF_GITREVREFBROWSER;


void GitRev::Clear() {
    this->m_ParentHash.clear();
    m_AuthorName.Empty();
    m_AuthorEmail.Empty();
    m_AuthorDate = 0;
    m_CommitterName.Empty();
    m_CommitterEmail.Empty();
    m_CommitterDate = 0;
    m_Body.Empty();
    m_Subject.Empty();
    m_CommitHash.Empty();
    m_objectType = git_object_t::GIT_OBJECT_INVALID;
    m_sErr.Empty();
}


int GitRev::ParserParentFromCommit(const gitdll::GIT_COMMIT* commit) {
    _ASSERTE(commit);
    this->m_ParentHash.clear();
    gitdll::GIT_COMMIT_LIST list{};
    gitdll::GIT_HASH parent;

    gitdll::git_get_commit_first_parent(commit, &list);
    while (gitdll::git_get_commit_next_parent(&list, parent) == 0)
        m_ParentHash.emplace_back(CGitHash::FromRaw(parent));
    return 0;
}



int GitRev::ParserFromCommit(const gitdll::GIT_COMMIT* commit) {
    _ASSERTE(commit);
    // GIT_COMMIT's fields are (ptr, len) slices of the raw commit buffer, not
    // NUL-terminated strings: every conversion here passes a sized view, whose
    // size is the horizon (a bare pointer would run m_Author.Name on into the
    // email). No encoding header (m_Encode null) means UTF-8, as git defines it.
    const auto cp_name = std::span{commit->m_Encode, size_t_cast(commit->m_EncodeSize)};
    const int code_page = cp_name.empty() ? str::UTF8_CODE : CUnicodeUtils::StdGetCPCode(CUnicodeUtils::StdGetUnicode(cp_name));
    auto decode_lam = [code_page](const char* str, const int len) {
        return CUnicodeUtils::StdGetUnicode<CStringW>({str, size_t_cast(len)}, code_page);
    };

    this->m_CommitHash = CGitHash::FromRaw(commit->m_hash);

    this->m_AuthorDate = commit->m_Author.Date;
    this->m_AuthorEmail = decode_lam(commit->m_Author.Email, commit->m_Author.EmailSize);
    this->m_AuthorName = decode_lam(commit->m_Author.Name, commit->m_Author.NameSize);

    this->m_Body = decode_lam(commit->m_Body, commit->m_BodySize);

    this->m_CommitterDate = commit->m_Committer.Date;
    this->m_CommitterEmail = decode_lam(commit->m_Committer.Email, commit->m_Committer.EmailSize);
    this->m_CommitterName = decode_lam(commit->m_Committer.Name, commit->m_Committer.NameSize);

    this->m_Subject = decode_lam(commit->m_Subject, commit->m_SubjectSize);

    return 0;
}


int GitRev::ParserFromCommit(const git_commit* commit) {
    _ASSERTE(commit);
    Clear();
    m_objectType = git_object_t::GIT_OBJECT_COMMIT;

    int codepage = str::UTF8_CODE;

    const char* encodingstr = git_commit_message_encoding(commit);
    if (encodingstr) {
        codepage = CUnicodeUtils::StdGetCPCode(str::GitUTF8ToWString(encodingstr));
    }

    m_CommitHash = git_commit_id(commit);

    const git_signature* author = git_commit_author(commit);
    m_AuthorDate = author->when.time;
    m_AuthorEmail = CUnicodeUtils::StdGetUnicode<CStringW>(std::string_view{author->email}, codepage);
    m_AuthorName = CUnicodeUtils::StdGetUnicode<CStringW>(std::string_view{author->name}, codepage);

    const git_signature* committer = git_commit_committer(commit);
    m_CommitterDate = committer->when.time;
    m_CommitterEmail = CUnicodeUtils::StdGetUnicode<CStringW>(std::string_view{committer->email}, codepage);
    m_CommitterName = CUnicodeUtils::StdGetUnicode<CStringW>(std::string_view{committer->name}, codepage);

    const auto msg = str::MultiByteToWideChar(str::cstr_range_s{git_commit_message_raw(commit)}, {.code_page = codepage});
    const auto subject = msg.substr(0, msg.find('\n'));
    const auto body = msg.substr(subject.length());
    if (body.empty()) {
        m_Subject = msg.c_str();
    } else {
        m_Subject = str::to_atl(subject);
        m_Body = body.c_str();
    }

    return 0;
}


int GitRev::GetCommit(git_repository* repo, const CStringW& refname) {
    _ASSERTE(repo);
    if (IsWorkingCopyRef(refname)) {
        Clear();
        m_Subject = L"Working Tree";
        return 0;
    }

    CGitHash hash;
    if (CGit::GetHash(repo, hash, std::wstring(refname) + L"^{}")) // add ^{} in order to dereference signed tags
    {
        m_sErr = TGitH::GetLibGit2LastErr();
        return -1;
    }

    return GetCommitFromHash(repo, hash);
}


int GitRev::GetParentFromHash(const CGitHash& hash) {
    CAutoLocker _(g_Git.m_critGitDllSec);

    gitdll::GIT_COMMIT commit;
    try {
        g_Git.CheckAndInitDll();

        if (gitdll::git_get_commit_from_hash(&commit, hash.ToRaw())) {
            m_sErr = (L"git_get_commit_from_hash failed for " + hash.ToString()).c_str();
            return -1;
        }
    } catch (const std::exception& ex) {
        m_sErr = std::format(L"Could not get parents of commit \"{}\".\nlibgit reports:\n{}", hash.ToString(), CStringW(ex.what())).c_str();
        return -1;
    }

    this->ParserParentFromCommit(&commit);
    gitdll::git_free_commit(&commit);

    this->m_CommitHash = hash;

    return 0;
}


int GitRev::GetCommitFromHash_withoutLock(const CGitHash& hash) {
    gitdll::GIT_COMMIT commit;
    try {
        if (gitdll::git_get_commit_from_hash(&commit, hash.ToRaw())) {
            m_sErr = (L"git_get_commit_from_hash failed for " + hash.ToString()).c_str();
            return -1;
        }
    } catch (const std::exception& ex) {
        m_sErr = std::format(L"Could not get commit \"{}\".\nlibgit reports:\n{}", hash.ToString(), CStringW(ex.what())).c_str();
        return -1;
    }

    m_objectType = git_object_t::GIT_OBJECT_COMMIT;
    this->ParserFromCommit(&commit);
    gitdll::git_free_commit(&commit);

    m_sErr.Empty();

    return 0;
}


int GitRev::GetCommit(const CStringW& refname, bool allowTree /* false */) {
    if (g_Git.UsingLibGit2(GIT_CMD_GET_COMMIT)) {
        const wil::unique_git_repository repo(g_Git.GetGitRepository());
        if (!repo) {
            m_sErr = TGitH::GetLibGit2LastErr();
            return -1;
        }
        if (const int ret = GetCommit(repo.get(), refname); ret == 0 || ret < 0 && !allowTree)
            return ret;

        CGitHash hash;
        if (g_Git.GetHash(repo.get(), hash, refname)) {
            m_sErr = TGitH::GetLibGit2LastErr();
            return -1;
        }
        wil::unique_git_tree tree;
        if (git_tree_lookup(tree.put(), repo.get(), hash) < 0) {
            m_sErr = TGitH::GetLibGit2LastErr();
            return -1;
        }

        Clear();
        m_CommitHash = hash;
        m_objectType = git_object_t::GIT_OBJECT_TREE;

        return 0;
    }

    [[maybe_unused]] CAutoLocker lock(g_Git.m_critGitDllSec);

    try {
        g_Git.CheckAndInitDll();
    } catch (const std::exception& ex) {
        m_sErr = L"Could not initiate libgit.\nlibgit reports:\n" + CStringW(ex.what());
        return -1;
    }

    if (IsWorkingCopyRef(refname)) {
        this->m_CommitHash.Empty();
        this->m_Subject = L"Working Tree";
        m_sErr.Empty();
        return 0;
    }
    const auto rev = str::WStringToUTF8(g_Git.FixBranchName(refname + L"^{}")); // add ^{} in order to dereference signed tags
    gitdll::GIT_HASH sha;
    try {
        if (gitdll::git_get_sha1(rev.c_str(), sha)) {
            m_sErr = L"Could not get SHA-1 of ref \"" + g_Git.FixBranchName(refname);
            return -1;
        }
    } catch (const std::exception& ex) {
        m_sErr = L"Could not get SHA-1 of ref \"" + g_Git.FixBranchName(refname) + L"\".\nlibgit reports:\n" + CStringW(ex.what());
        return -1;
    }

    const CGitHash hash = CGitHash::FromRaw(sha);
    if (const int ret = GetCommitFromHash_withoutLock(hash); ret == 0 || ret < 0 && !allowTree)
        return ret;

    const auto revTree = str::WStringToUTF8(g_Git.FixBranchName(refname + L"^{tree}"));
    try {
        if (gitdll::git_get_sha1(revTree.c_str(), sha)) {
            m_sErr = L"Ref \"" + g_Git.FixBranchName(refname) + L"\" is neither a commit nor a tree.";
            return -1;
        }
    } catch (const std::exception& ex) {
        m_sErr = L"Could not parse ref.\nlibgit reports:\n" + CStringW(ex.what());
        return -1;
    }

    Clear();
    m_CommitHash = hash;
    m_objectType = git_object_t::GIT_OBJECT_TREE;

    return 0;
}


void GitRev::ApplyMailmap(const CGitMailmap& mailmap) {
    if (!mailmap)
        return;
    mailmap.Translate(m_AuthorName, m_AuthorEmail);
    mailmap.Translate(m_CommitterName, m_CommitterEmail);
}

}
export using namespace TGitRev;
