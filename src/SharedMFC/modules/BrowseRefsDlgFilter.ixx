export module BrowseRefsDlgFilter;
import tgit;
import GitLogListBase;
import FilterHelper;


export class CShadowTree {
public:
	using TShadowTreeMap = std::map<CString, CShadowTree>;

	CShadowTree() = default;

	CShadowTree* GetNextSub(CString& nameLeft, bool bCreateIfNotExist) {
		const int posSlash = nameLeft.Find('/');
		CString nameSub;
		if (posSlash < 0) {
			nameSub = nameLeft;
			nameLeft.Empty(); //Nothing left
		} else {
			nameSub = nameLeft.Left(posSlash);
			nameLeft = nameLeft.Mid(posSlash + 1);
		}
		if (nameSub.IsEmpty())
			return nullptr;

		if (!bCreateIfNotExist && m_ShadowTree.find(nameSub) == m_ShadowTree.end())
			return nullptr;

		CShadowTree& nextNode = m_ShadowTree[nameSub];
		nextNode.m_csRefName = nameSub;
		nextNode.m_pParent = this;
		return &nextNode;
	}

	bool IsLeaf() const { return m_ShadowTree.empty(); }


	CString GetRefName() const {
		if (!m_pParent)
			return m_csRefName;
		return m_pParent->GetRefName() + "/" + m_csRefName;
	}


	/**
	 * from = refs/heads, refname = refs/heads/master => true
	 * from = refs/heads, refname = refs/heads => true
	 * from = refs/heads, refname = refs/headsh => false
	 * from = refs/heads/, refname = refs/heads/master => true
	 * from = refs/heads/, refname = refs/heads => false
	 */
	bool IsFrom(const wchar_t* from) const {
		const CString name = GetRefName();
		const int len = static_cast<int>(wcslen(from));
		if (from[len - 1] != '/' && wcsncmp(name, from, len) == 0) {
			if (len == name.GetLength())
				return true;
			if (len < name.GetLength() && name[len] == '/')
				return true;
			return false;
		}

		return wcsncmp(name, from, len) == 0;
	}


	CString GetRefsHeadsName() const {
		return GetRefName().Mid(static_cast<int>(wcslen(L"refs/heads/")));
	}


	const CShadowTree* FindLeaf(const CString& partialRefName) const {
		if (IsLeaf()) {
			if (StringUtils::EndsWith(partialRefName, m_csRefName)) {
				//Match of leaf name. Try match on total name.
				CString totalRefName = GetRefName();
				if (StringUtils::EndsWith(totalRefName, partialRefName))
					return this; //Also match. Found.
			}
		} else {
			//Not a leaf. Search all nodes.
			for (auto itShadowTree = m_ShadowTree.begin(); itShadowTree != m_ShadowTree.end(); ++itShadowTree) {
				auto pSubtree = itShadowTree->second.FindLeaf(partialRefName);
				if (pSubtree)
					return pSubtree; //Found
			}
		}
		return nullptr; //Not found
	}

	CString m_csRefName;
	CString m_csUpstream;
	CString m_csRefHash;
	CTime m_csAuthorDate;
	CString m_csCommitter;
	CTime m_csCommitterDate;
	CString m_csAuthor;
	CString m_csSubject;
	CString m_csDescription;

	libgit2::git_object_t m_objectType{};

	HTREEITEM m_hTree = nullptr;

	TShadowTreeMap m_ShadowTree{};
	CShadowTree* m_pParent = nullptr;
};




export class CBrowseRefsDlgFilter : public CFilterHelper {
public:
	/// construction
	using CFilterHelper::CFilterHelper;

	/// assignment operator
	using CFilterHelper::operator=;

	/// compare filter specs
	using CFilterHelper::operator==;
	using CFilterHelper::operator!=;

	/// apply filter
	bool operator()(const CShadowTree* pTree, const CString& ref) const
	{
		if (!IsFilterActive())
			return CalculateFinalResult(true);

		// we need to perform expensive string / pattern matching
		scratch.clear();

		if (GetSelectedFilters() & LOGFILTER_REFNAME)
		{
			scratch += ref;
			scratch += L'\n';
		}
		if (GetSelectedFilters() & LOGFILTER_SUBJECT)
		{
			scratch += pTree->m_csSubject;
			scratch += L'\n';
		}

		if (GetSelectedFilters() & LOGFILTER_AUTHORS)
		{
			scratch += pTree->m_csAuthor;
			scratch += L'\n';
		}

		if (GetSelectedFilters() & LOGFILTER_REVS)
		{
			scratch += pTree->m_csRefHash;
			scratch += L'\n';
		}

		return CalculateFinalResult(Match(scratch));
	}
};
