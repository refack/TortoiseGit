module;
#include <gitdll.h>	// GIT_LOG, git_get_log_*, git_get_notes; textual, so before the imports LogDataVector.h brings


export module LogDataVector;
import tgit;
import GitMailmap;
import GitRevLoglist;
import lanes;

export class CLogDlg;

/**
 * \ingroup TortoiseProc
 * Instances of CStoreSelection save the selection of the CLogDlg. When the instance
 * is deleted the destructor restores the selection.
 */
using MAP_HASH_REV = std::unordered_map<CGitHash, size_t>;

/**
 * \ingroup TortoiseProc
 * Helper class for the log dialog, handles all the log entries, including
 * sorting.
 */
export struct CLogDataVector : private std::vector<CGitHash> {
	CLogCache* m_pLogCache{};

	MAP_HASH_REV m_HashMap{};
	Lanes m_Lns{};

	int m_FirstFreeLane{};
	// Log order: LOG_ORDER_CHRONOLOGIALREVERSED, LOG_ORDER_TOPOORDER, LOG_ORDER_DATEORDER, LOG_ORDER_AUTHORDATEORDER
	int m_logOrderBy;

	/// De-allocates log items.
	CLogDataVector(CLogCache* pLogCache = nullptr)
		: m_pLogCache(pLogCache)
		, m_logOrderBy(wil::reg::try_get_tgit_dword(L"LogOrderBy").value_or(TGitH::LOG_ORDER_TOPOORDER))
	{}


	void SetLogCache(CLogCache* pLogCache) { m_pLogCache = pLogCache; }


	[[nodiscard]] GitRevLoglist& GetGitRevAt(const size_t i) const { return m_pLogCache->m_HashMap[at(i)]; }


	void ClearAll();
	int ParserFromLog(
		const CTGitPath* path = nullptr,
	    DWORD count = 0,
	    DWORD infomask = TGitH::LOG_INFO_STAT | TGitH::LOG_INFO_FILESTATE | TGitH::LOG_INFO_SHOW_MERGEDFILE,
	    const CString* range = nullptr
	);
	int Fill(const std::unordered_set<CGitHash>& hashes);

	static void updateLanes(GitRevLoglist& c, Lanes& lns, const CGitHash& sha, bool onlyFirstParent);
	void setLane(const CGitHash& sha, bool onlyFirstParent);
	void append(const CGitHash& sha, bool storeInVector, bool onlyFirstParent);

	using std::vector<CGitHash>::at;
	using std::vector<CGitHash>::begin;
	using std::vector<CGitHash>::end;
	using std::vector<CGitHash>::cbegin;
	using std::vector<CGitHash>::cend;
	using std::vector<CGitHash>::clear;
	using std::vector<CGitHash>::empty;
	using std::vector<CGitHash>::erase;
	using std::vector<CGitHash>::insert;
	using std::vector<CGitHash>::push_back;
	using std::vector<CGitHash>::size;
	using std::vector<CGitHash>::operator[];

#if 0
	/// Ascending date sorting.
	struct AscDateSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			return pStart->tmDate < pEnd->tmDate;
		}
	};
	/// Descending date sorting.
	struct DescDateSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			return pStart->tmDate > pEnd->tmDate;
		}
	};
	/// Ascending revision sorting.
	struct AscRevSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			return pStart->Rev < pEnd->Rev;
		}
	};
	/// Descending revision sorting.
	struct DescRevSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			return pStart->Rev > pEnd->Rev;
		}
	};
	/// Ascending author sorting.
	struct AscAuthorSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			int ret = pStart->sAuthor.CompareNoCase(pEnd->sAuthor);
			if (ret == 0)
				return pStart->Rev < pEnd->Rev;
			return ret < 0;
		}
	};
	/// Descending author sorting.
	struct DescAuthorSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			int ret = pStart->sAuthor.CompareNoCase(pEnd->sAuthor);
			if (ret == 0)
				return pStart->Rev > pEnd->Rev;
			return ret > 0;
		}
	};
	/// Ascending bugID sorting.
	struct AscBugIDSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			int ret = pStart->sBugIDs.CompareNoCase(pEnd->sBugIDs);
			if (ret == 0)
				return pStart->Rev < pEnd->Rev;
			return ret < 0;
		}
	};
	/// Descending bugID sorting.
	struct DescBugIDSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			int ret = pStart->sBugIDs.CompareNoCase(pEnd->sBugIDs);
			if (ret == 0)
				return pStart->Rev > pEnd->Rev;
			return ret > 0;
		}
	};
	/// Ascending message sorting.
	struct AscMessageSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			return pStart->sShortMessage.CompareNoCase(pEnd->sShortMessage) < 0;
		}
	};
	/// Descending message sorting.
	struct DescMessageSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			return pStart->sShortMessage.CompareNoCase(pEnd->sShortMessage) > 0;
		}
	};
	/// Ascending action sorting
	struct AscActionSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			if (pStart->actions == pEnd->actions)
				return pStart->Rev < pEnd->Rev;
			return pStart->actions < pEnd->actions;
		}
	};
	/// Descending action sorting
	struct DescActionSort {
		bool operator()(GitRev& pStart, GitRev& pEnd) {
			if (pStart->actions == pEnd->actions)
				return pStart->Rev > pEnd->Rev;
			return pStart->actions > pEnd->actions;
		}
	};
#endif
};



// MFC CString meets the modules' std::wstring. This is the MFC UI, which keeps
// CString (CLAUDE.md, "Making src\ cohesive"), so concatenating across the
// boundary is spelled once here rather than as .c_str() at every site.
// Concatenation only, deliberately: an implicit conversion either way would
// re-bind existing overloads without any line changing (failure mode 3).
inline CString& operator+=(CString& lhs, const std::wstring& rhs) {
	lhs.Append(rhs.c_str(), static_cast<int>(rhs.size()));
	return lhs;
}


inline CString operator+(const CString& lhs, const std::wstring& rhs) {
	CString result(lhs);
	result += rhs;
	return result;
}


inline CString operator+(const std::wstring& lhs, const CString& rhs) {
	CString result(lhs.c_str(), static_cast<int>(lhs.size()));
	result += rhs;
	return result;
}


void CLogDataVector::ClearAll() {
	clear();
	m_HashMap.clear();
	m_Lns.clear();

	m_FirstFreeLane = 0;
	m_Lns.clear();
	if (m_pLogCache)
		m_pLogCache->ClearAllLanes();
}


//CLogDataVector Class
int CLogDataVector::ParserFromLog(const CTGitPath* path, const DWORD count, DWORD infomask, const CString* range) {
	ATLASSERT(m_pLogCache);
	ATLASSERT(!(infomask & TGitH::LOG_INFO_FULL_DIFF));
	// only enable --follow on files
	if ((!path || path->IsDirectory()) && (infomask & TGitH::LOG_INFO_FOLLOW))
		infomask = infomask ^ TGitH::LOG_INFO_FOLLOW;

	CString gitrange = L"HEAD";
	if (range != nullptr)
		gitrange = *range;
	CFilterData filter;
	if (count == 0) {
		filter.m_NumberOfLogsScale = CFilterData::SHOW_NO_LIMIT;
	} else {
		filter.m_NumberOfLogs = count;
		filter.m_NumberOfLogsScale = CFilterData::SHOW_LAST_N_COMMITS;
	}
	til::ArgvData argvData = TGitH::GetLogCmd(gitrange, path, infomask, &filter, m_logOrderBy);


	// if not all branches, all basic refs, all local refs etc. are selected, check whether the selected branch is unborn
	if (!(infomask & TGitH::LOG_INFO_ALL_BRANCH) && !(infomask & TGitH::LOG_INFO_BASIC_REFS) && !(infomask & TGitH::LOG_INFO_LOCAL_BRANCHES)) {
		if (const int ret = g_Git.IsUnbornBranch(gitrange); ret < 0) {
			::MessageBox(nullptr, g_Git.GetGitLastErr(L"Could not check whether the current branch is unborn."), L"TortoiseGit", MB_ICONERROR);
			return -1;
		} else if (ret == TRUE) {
			return 0;
		}
	}

	try {
		CAutoLocker lock(g_Git.m_critGitDllSec);
		g_Git.ForceReInitDll();
	} catch (const std::exception& msg) {
		MessageBox(nullptr, L"Could not initialize libgit.\nlibgit reports:\n" + CUnicodeUtils::GetUnicode<CString>(msg.what()), L"TortoiseGit", MB_ICONERROR);
		return -1;
	}

	GIT_LOG handle = nullptr;
	try {
		CAutoLocker lock(g_Git.m_critGitDllSec);
		if (auto&& ret = CGit::git_open_log_ex(&handle, argvData); ret)
			return ret;
	} catch (const std::exception& msg) {
		CAutoLocker lock(g_Git.m_critGitDllSec);
		git_close_log(handle, 0);
		MessageBox(nullptr, L"Could not open log.\nlibgit reports:\n" + CUnicodeUtils::GetUnicode<CString>(msg.what()), L"TortoiseGit", MB_ICONERROR);
		return -1;
	}

	try {
		CAutoLocker lock(g_Git.m_critGitDllSec);
		if (auto&& ret = git_get_log_firstcommit(handle); ret < 0) {
			MessageBox(nullptr, L"Getting first commit and preparing the revision walk failed. Broken repository?", L"TortoiseGit", MB_ICONERROR);
			git_close_log(handle, 0);
			return ret;
		}
	} catch (const std::exception& msg) {
		MessageBox(nullptr, L"Could not get first commit.\nlibgit reports:\n" + CUnicodeUtils::GetUnicode<CString>(msg.what()), L"TortoiseGit", MB_ICONERROR);
		return GitCall::GFail;
	}

	if (GitMailmap::CGitMailmap::ShouldLoadMailmap())
		GitRevLoglist::s_Mailmap = std::make_shared<GitMailmap::CGitMailmap>();
	else if (GitRevLoglist::s_Mailmap.load())
		GitRevLoglist::s_Mailmap.store(nullptr);
	const auto mailmap{ GitRevLoglist::s_Mailmap.load() };

	int ret = 0;
	while (ret == 0) {
		GIT_COMMIT commit;

		try {
			CAutoLocker lock(g_Git.m_critGitDllSec);
			[&] { ret = git_get_log_nextcommit(handle, &commit, infomask & TGitH::LOG_INFO_FOLLOW); }();
		} catch (const std::exception& msg) {
			MessageBox(nullptr,
			           L"Could not get next commit.\nlibgit reports:\n" + CUnicodeUtils::GetUnicode<CString>(msg.what()),
			           L"TortoiseGit",
			           MB_ICONERROR);
			break;
		}

		if (ret) {
			if (ret != -2) // other than end of revision walking
				MessageBox(nullptr, (L"Could not get next commit.\nlibgit returns:" + std::to_wstring(ret)).c_str(), L"TortoiseGit", MB_ICONERROR);
			break;
		}

		if (commit.m_ignore == 1) {
			git_free_commit(&commit);
			continue;
		}

		CGitHash hash = CGitHash::FromRaw(commit.m_hash);

		GitRevLoglist* pRev = this->m_pLogCache->GetCacheData(hash);

		char* pNote = nullptr;
		{
			CAutoLocker lock(g_Git.m_critGitDllSec);
			git_get_notes(commit.m_hash, &pNote);
		}
		if (pNote) {
			pRev->m_Notes = CUnicodeUtils::GetUnicode<CString>(pNote);
			free(pNote);
			pNote = nullptr;
		}

		pRev->Parse(&commit, mailmap.get());
		git_free_commit(&commit);

		this->push_back(pRev->m_CommitHash);

		m_HashMap[pRev->m_CommitHash] = size() - 1;
	}

	{
		CAutoLocker lock(g_Git.m_critGitDllSec);
		git_close_log(handle, 1);
	}

	return 0;
}



struct SortByParentDate {
	bool operator()(GitRevLoglist* pLhs, GitRevLoglist* pRhs) const {
		if (pLhs->m_CommitHash == pRhs->m_CommitHash)
			return false;
		if (std::ranges::any_of(std::as_const(pLhs->m_ParentHash), [&pRhs](auto& hash) { return hash == pRhs->m_CommitHash; }))
			return true;
		if (std::ranges::any_of(std::as_const(pRhs->m_ParentHash), [&pLhs](auto& hash) { return hash == pLhs->m_CommitHash; }))
			return false;
		return pLhs->GetCommitterDate() > pRhs->GetCommitterDate();
	}
};



int CLogDataVector::Fill(const std::unordered_set<CGitHash>& hashes) {
	ATLASSERT(m_pLogCache);
	try {
		g_Git.ForceReInitDll();
	} catch (const std::exception& msg) {
		MessageBox(nullptr, L"Could not initialize libgit.\nlibgit reports:\n" + CUnicodeUtils::GetUnicode<CString>(msg.what()), L"TortoiseGit", MB_ICONERROR);
		return -1;
	}

	if (GitMailmap::CGitMailmap::ShouldLoadMailmap())
		GitRevLoglist::s_Mailmap = std::make_shared<GitMailmap::CGitMailmap>();
	else if (GitRevLoglist::s_Mailmap.load())
		GitRevLoglist::s_Mailmap.store(nullptr);
	const auto mailmap{ GitRevLoglist::s_Mailmap.load() };

	std::set<GitRevLoglist*, SortByParentDate> revs;
	for (const auto& hash : hashes) {
		GIT_COMMIT commit;
		try {
			CAutoLocker lock(g_Git.m_critGitDllSec);
			if (git_get_commit_from_hash(&commit, hash.ToRaw()))
				return -1;
		} catch (const std::exception& msg) {
			MessageBox(nullptr,
			           L"Could not get commit \"" + hash.ToString() + L"\".\nlibgit reports:\n" + CUnicodeUtils::GetUnicode<CString>(msg.what()),
			           L"TortoiseGit",
			           MB_ICONERROR);
			return -1;
		}

		GitRevLoglist* pRev = this->m_pLogCache->GetCacheData(hash);

		// right now this code is only used by TortoiseGitBlame,
		// as such git notes are not needed to be loaded

		pRev->Parse(&commit, mailmap.get());
		git_free_commit(&commit);

		revs.insert(pRev);
	}

	for (const auto& pRev : revs) {
		this->push_back(pRev->m_CommitHash);
		m_HashMap[pRev->m_CommitHash] = size() - 1;
	}

	return 0;
}


void CLogDataVector::append(const CGitHash& sha, const bool storeInVector, const bool onlyFirstParent) {
	if (storeInVector)
		this->push_back(sha);

	GitRevLoglist* r = &m_pLogCache->m_HashMap[sha];
	updateLanes(*r, this->m_Lns, sha, onlyFirstParent);
}


void CLogDataVector::setLane(const CGitHash& sha, const bool onlyFirstParent) {
	Lanes* l = &(this->m_Lns);
	int i = m_FirstFreeLane;

	//	QVector<QByteArray> ba;
	//	const ShaString& ss = toPersistentSha(sha, ba);
	//	const ShaVect& shaVec(fh->revOrder);

	for (const int cnt = win32_cast(size()); i < cnt; ++i) {
		GitRevLoglist* r = &this->GetGitRevAt(i);
		CGitHash curSha = r->m_CommitHash;

		if (r->m_Lanes.empty())
			updateLanes(*r, *l, curSha, onlyFirstParent);

		if (curSha == sha)
			break;
	}
	m_FirstFreeLane = ++i;

#if 0
	Lanes* l = &(this->m_Lanes);
	int i = m_FirstFreeLane;

	QVector<QByteArray> ba;
	const ShaString& ss = toPersistentSha(sha, ba);
	const ShaVect& shaVec(fh->revOrder);

	for (uint cnt = shaVec.count(); i < cnt; ++i) {
		const ShaString& curSha = shaVec[i];
		Rev* r = m_HashMap[curSha]
		const_cast<Rev*>(revLookup(curSha, fh));
		if (r->lanes.count() == 0)
			updateLanes(*r, *l, curSha);

		if (curSha == ss)
			break;
	}
	fh->firstFreeLane = ++i;
#endif
}


void CLogDataVector::updateLanes(GitRevLoglist& c, Lanes& lns, const CGitHash& sha, const bool onlyFirstParent) {
	// we could get third argument from c.sha(), but we are in fast path here
	// and c.sha() involves a deep copy, so we accept a little redundancy

	if (lns.isEmpty())
		lns.init(sha);

	bool isDiscontinuity;
	const bool isFork = lns.isFork(sha, isDiscontinuity);
	const bool isMerge = (c.ParentsCount() > 1);
	const bool isInitial = (c.ParentsCount() == 0);

	if (isDiscontinuity)
		lns.changeActiveLane(sha); // uses previous isBoundary state

	lns.setBoundary(c.IsBoundary() == TRUE, isInitial); // update must be here
	//TRACE(L"%s %d", static_cast<LPCWSTR>(c.m_CommitHash.ToString()), c.IsBoundary());

	if (isFork)
		lns.setFork(sha);
	if (isMerge)
		lns.setMerge(c.m_ParentHash, onlyFirstParent);
	//if (c.isApplied)
	//	lns.setApplied();
	if (isInitial)
		lns.setInitial();

	lns.getLanes(c.m_Lanes); // here lanes are snapshotted

	CGitHash nextSha;
	if (!isInitial)
		nextSha = c.m_ParentHash[0];

	lns.nextParent(nextSha);

	//if (c.isApplied)
	//	lns.afterApplied();
	if (isMerge)
		lns.afterMerge();
	if (isFork) {
		lns.afterFork();
		if (isInitial)
			lns.setInitial();
	}
	if (lns.isBranch())
		lns.afterBranch();
}
