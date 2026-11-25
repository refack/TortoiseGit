module;
#include <stdafx.h>
#include <gitdll.h>
#include "ProtoModules/LoglistUtils.h"
export module GitLogListBase;


// NOLINTBEGIN(*-convert-member-functions-to-static,*-function-cognitive-complexity)
import tgit;
import wil.MFC;
import grist;
import GitRevLoglist;
import FindDlg;
import FilterHelper;
import GitMailmap;
import TGitMessageBox;
import ProjectProperties;
import ResizableColumnsListCtrl;
import HintCtrl;
import IconMenu;
import ColumnManager;
import LogDataVector;
import lanes;


using namespace tgit;


/**
 * What the log list asks its owner for when a context-menu command opens a dialog
 * above the controls: the rebase dialog (cherry-pick, rebase onto a commit), the
 * commit dialog (combine commits) and the which-refs-contain-this-commit dialog. The
 * list keeps the menu, the selection, the git work around the dialogs and the
 * async-diff thread; it hands up only the call that opens the window - so this module
 * includes no dialog. That also removed a cycle: RebaseDlg contains a CGitLogList,
 * and this module's GMF included RebaseDlg.h.
 *
 * An owner passes one with CGitLogList::SetActions(); LogListActions::Default (module
 * LogListActions, above the dialogs) is the stock implementation. Without one these
 * items are not offered (CGitLogList::OffersCommand).
 */
export class ILogListActions {
public:
    virtual ~ILogListActions() = default;

    /// Cherry-picks revs onto upstream, in the rebase dialog. \return whether it completed (IDOK).
    virtual bool CherryPick(const CString& upstream, std::span<const GitRevLoglist> revs) = 0;
    /// Rebases the current branch onto upstream, in the rebase dialog. \return whether it completed (IDOK).
    virtual bool RebaseOnto(const CString& upstream) = 0;
    /// Shows the refs that contain rev, in a modeless dialog owned by parent.
    virtual void ShowRefsContaining(CWnd* parent, const CString& rev) = 0;
    /// The commit dialog for combine-commits: an amend of the whole project with message
    /// prefilled and the author time set, no post actions. \return whether committed (IDOK).
    virtual bool CommitCombined(const CString& message, const CTime& time, bool amendDiffToLastCommit) = 0;
};



export namespace GitLogList {

using Locker = CComCritSecLock<CComCriticalSection>;
using hash_hash_multimap_t = std::unordered_map<CGitHash, std::unordered_set<CGitHash>>;

constexpr auto LOGLIST_MESSAGE_MIN_WIDTH = 200;



enum class RollUpState {
    Expand, // Parents of the node should be shown even in a compressed graph
    Collapse, // Parents of the node should be hidden
};



class CGitLogListBase;



/// The log list's live filter: one plain value behind one lock.
/// Viewers copy the whole filter out and work on their copy, lock released.
/// A writer builds the new filter outside, then swaps it in whole. A reader sees
/// the old filter or the new one, never a mix; nobody holds the lock while matching.
class CLogDlgFilter {
    mutable std::mutex m_lock{};
    CFilterHelper m_filter{};

public:
    CLogDlgFilter() = default;
    CLogDlgFilter(const CLogDlgFilter&) = delete;
    CLogDlgFilter& operator=(const CLogDlgFilter&) = delete;


    [[nodiscard]] CFilterHelper Snapshot() const {
        std::scoped_lock _{m_lock};
        return m_filter;
    }


    void Replace(CFilterHelper next) {
        std::scoped_lock _{m_lock};
        m_filter = std::move(next); // noexcept move: the commit cannot fail halfway
    }
};



/// Does pRev pass `filter`? Writes `filter.scratch`, so pass your own snapshot, not a shared one.
bool FilterAccepts(const CFilterHelper& filter, GitRevLoglist* pRev, CGitLogListBase* loglist, const MAP_HASH_NAME& hashMapRefs);


/// Highlight ranges for the subject column: subject matches, plus message matches when the
/// column shows the full message.
char_range_vector SubjectMatchRanges(const CFilterHelper& filter, const CString& msg, const bool fullMessage) {
    char_range_vector ranges;
    const DWORD columns = LOGFILTER_SUBJECT | (fullMessage ? LOGFILTER_MESSAGES : 0);
    if ((filter.GetSelectedFilters() & columns) && filter.IsFilterActive())
        filter.GetMatchRanges(ranges, msg, 0);
    return ranges;
}



class CGitLogListBase : public CHintCtrl<CResizableColumnsListCtrl<CListCtrl>>, public IAsyncDiffCB {
public:
    // don't forget to bump columnVersion in CGitLogListBase::InsertGitColumn if you change columns

    enum : std::uint32_t { // NOLINT(*-enum-initial-value)
        LOGLIST_GRAPH = 0,
        LOGLIST_REBASE,
        LOGLIST_ID,
        LOGLIST_HASH,
        LOGLIST_ACTION,
        LOGLIST_MESSAGE,
        LOGLIST_AUTHOR,
        LOGLIST_DATE,
        LOGLIST_EMAIL,
        LOGLIST_COMMIT_NAME,
        LOGLIST_COMMIT_EMAIL,
        LOGLIST_COMMIT_DATE,
        LOGLIST_BUG,
        LOGLIST_NPOS = static_cast<std::uint32_t>(-1),

        GIT_LOG_GRAPH = 1U << LOGLIST_GRAPH,
        GIT_LOG_REBASE = 1U << LOGLIST_REBASE,
        GIT_LOG_ID = 1U << LOGLIST_ID,
        GIT_LOG_HASH = 1U << LOGLIST_HASH,
        GIT_LOG_ACTIONS = 1U << LOGLIST_ACTION,
        GIT_LOG_MESSAGE = 1U << LOGLIST_MESSAGE,
        GIT_LOG_AUTHOR = 1U << LOGLIST_AUTHOR,
        GIT_LOG_DATE = 1U << LOGLIST_DATE,
        GIT_LOG_EMAIL = 1U << LOGLIST_EMAIL,
        GIT_LOG_COMMIT_NAME = 1U << LOGLIST_COMMIT_NAME,
        GIT_LOG_COMMIT_EMAIL = 1U << LOGLIST_COMMIT_EMAIL,
        GIT_LOG_COMMIT_DATE = 1U << LOGLIST_COMMIT_DATE,
        GIT_LOGLIST_BUG = 1U << LOGLIST_BUG,
    };



    enum {
        // needs to start with 1, since 0 is the return value if *nothing* is clicked on in the context menu
        ID_COMPARE = 1, // compare revision with WC
        ID_SAVEAS,
        ID_COMPARETWO, // compare two revisions
        ID_REVERTREV,
        ID_MERGEREV,
        ID_GNUDIFF1, // compare with WC, unified
        ID_GNUDIFF2, // compare two revisions, unified
        ID_FINDENTRY,
        ID_OPEN,
        ID_BLAME,
        ID_REPOBROWSE,
        ID_LOG,
        ID_EDITNOTE,
        ID_DIFF,
        ID_OPENWITH,
        ID_COPYCLIPBOARD,
        ID_REVERTTOREV,
        ID_BLAMECOMPARE,
        ID_BLAMEDIFF,
        ID_VIEWREV,
        ID_VIEWPATHREV,
        ID_EXPORT,
        ID_COMPAREWITHPREVIOUS,
        ID_BLAMEPREVIOUS,
        ID_CHERRY_PICK,
        ID_CREATE_BRANCH,
        ID_CREATE_TAG,
        ID_SWITCHTOREV,
        ID_SWITCHBRANCH,
        ID_RESET,
        ID_REBASE_PICK,
        ID_REBASE_EDIT,
        ID_REBASE_SQUASH,
        ID_REBASE_SKIP,
        ID_COMBINE_COMMIT,
        ID_STASH_SAVE,
        ID_STASH_LIST,
        ID_STASH_POP,
        ID_REFLOG_STASH_APPLY,
        ID_REFLOG_DEL,
        ID_REBASE_TO_VERSION,
        ID_CREATE_PATCH,
        ID_DELETE,
        ID_COMMIT,
        ID_PUSH,
        ID_PULL,
        ID_FETCH,
        ID_SHOWBRANCHES,
        ID_BISECTSTART,
        ID_LOG_VIEWRANGE,
        ID_LOG_VIEWRANGE_REVERSE,
        ID_LOG_VIEWRANGE_REACHABLEFROMONLYONE,
        ID_MERGE_ABORT,
        ID_CLEANUP,
        ID_SUBMODULE_UPDATE,
        ID_BISECTGOOD,
        ID_BISECTBAD,
        ID_BISECTRESET,
        ID_BISECTSKIP,
        ID_COMPARETWOCOMMITCHANGES,
        ID_TOGGLE_ROLLUP,
        // the following can be >= 64 as those are not used for GetContextMenuBit(), all others must be < 64 in order to fit into __int64
        ID_COPYCLIPBOARDFULL,
        ID_COPYCLIPBOARDFULLNOPATHS,
        ID_COPYCLIPBOARDHASH,
        ID_COPYCLIPBOARDAUTHORSFULL,
        ID_COPYCLIPBOARDAUTHORSNAME,
        ID_COPYCLIPBOARDAUTHORSEMAIL,
        ID_COPYCLIPBOARDSUBJECTS,
        ID_COPYCLIPBOARDMESSAGES,
        ID_COPYCLIPBOARDBRANCHTAG,
    };



    enum FilterShow { // NOLINT(*-use-enum-class)
        FILTERSHOW_REFS = 1,
        FILTERSHOW_MERGEPOINTS = 2,
        FILTERSHOW_ANYCOMMIT = 4,
        FILTERSHOW_ALL = FILTERSHOW_ANYCOMMIT | FILTERSHOW_REFS | FILTERSHOW_MERGEPOINTS,
    };



    enum : unsigned int {
        // For Rebase only
        LOGACTIONS_REBASE_CURRENT = 0x08000000,
        LOGACTIONS_REBASE_PICK = 0x04000000,
        LOGACTIONS_REBASE_SQUASH = 0x02000000,
        LOGACTIONS_REBASE_EDIT = 0x01000000,
        LOGACTIONS_REBASE_DONE = 0x00800000,
        LOGACTIONS_REBASE_SKIP = 0x00400000,
        LOGACTIONS_REBASE_MASK = 0x0FC00000,
        LOGACTIONS_REBASE_MODE_MASK = 0x07C00000,
    };



    DECLARE_DYNAMIC(CGitLogListBase)

    CGitLogListBase();
    ~CGitLogListBase() override;
    ProjectProperties m_ProjectProperties;
    volatile LONG m_bNoDispUpdates = FALSE;
    BOOL m_IsIDReplaceAction = FALSE;
    BOOL m_IsOldFirst = FALSE;
    BOOL m_IsRebaseReplaceGraph = FALSE;
    BOOL m_bNoHightlightHead = FALSE;
    BOOL m_bShowBugtraqColumn = FALSE;
    bool m_bIsCherryPick = false;
    unsigned __int64 m_ContextMenuMask = UINT64_MAX;
    bool m_hasWC = true;
    bool m_bShowWC = false;
    static volatile LONG s_bThreadRunning;
    CString m_sRange;
    GitRevLoglist m_wcRev;
    CLogCache m_LogCache;
    CFindDlg* m_pFindDialog = nullptr;
    CThreadSafePtrArray m_arShownList;
    FilterShow m_ShowFilter = FILTERSHOW_ALL;
    CLogDataVector m_logEntries;

    CFilterData m_Filter;

    CLogDlgFilter m_LogFilter;



    using RollUpStateMap = std::unordered_map<CGitHash, RollUpState>;
    std::atomic<std::shared_ptr<RollUpStateMap>> m_RollUpStates = std::make_shared<RollUpStateMap>();

    CTGitPath m_Path;
    int m_ShowMask = 0;
    std::atomic<CGitHash> m_lastSelectedHash;
    SelectionHistory m_selectionHistory;
    CGitHash m_highlight;
    int m_ShowRefMask = LOGLIST_SHOWALLREFS;


    void UpdateProjectProperties() {
        m_ProjectProperties.ReadProps();

        if ((!m_ProjectProperties.sUrl.IsEmpty()) || (!m_ProjectProperties.sCheckRe.IsEmpty()))
            m_bShowBugtraqColumn = true;
        else
            m_bShowBugtraqColumn = false;
    }


    void ResetWcRev(const bool refresh = false) {
        if (GetSafeHwnd()) {
            const CWnd* pParent = GetParent();
            if (pParent && pParent->GetSafeHwnd())
                std::ignore = pParent->SendMessage(LOGLIST_RESET_WCREV);
        }
        m_wcRev.Clear();
        m_wcRev.GetSubject().LoadString(IDS_LOG_WORKINGDIRCHANGES);
        m_wcRev.m_Mark = L'-';
        m_wcRev.GetBody().LoadString(IDS_LOG_FETCHINGSTATUS);
        m_wcRev.GetBody() = L'\n' + m_wcRev.GetBody();
        m_wcRev.m_CallDiffAsync = DiffAsync;
        InterlockedExchange(&m_wcRev.m_IsDiffFiles, FALSE);
        if (refresh && m_bShowWC)
            m_arShownList[0] = &m_wcRev;
    }


    void GetTimeRange(CTime& oldest, CTime& latest);

    static_assert(ID_COMPARETWOCOMMITCHANGES < 64 && ID_COPYCLIPBOARDFULL <= 64, "IDs must be <64 in order to be usable in a bitfield");
    static constexpr std::uint64_t GetContextMenuBit(const int i) noexcept { return 1ULL << i; }
    static CString GetRebaseActionName(int action);
    void InsertGitColumn();
    virtual void CopySelectionToClipBoard(int toCopy = ID_COPYCLIPBOARDFULL);
    void DiffSelectedRevWithPrevious();
    bool IsSelectionContinuous();

    int FillGitLog(const CTGitPath* path,
                   const CString* range = nullptr,
                   int infomask = TGitH::LOG_INFO_STAT | TGitH::LOG_INFO_FILESTATE | TGitH::LOG_INFO_SHOW_MERGEDFILE);
    int FillGitLog(const std::unordered_set<CGitHash>& hashes);
    void ShowGraphColumn(bool bShow);
    CString GetTagInfo(const GitRev* pLogEntry) const;
    CString GetTagInfo(const std::vector<std::wstring>& refs) const;

    static const UINT m_FindDialogMessage;
    void OnFind();
    static const UINT m_ScrollToRef;
    static const UINT m_RebaseActionMessage;
    static const UINT LOGLIST_RESET_WCREV;

    void FetchLogAsync(void* data = nullptr);
    void Refresh(BOOL IsCleanFilter = TRUE);
    void Clear();


    void SafeTerminateThread() {
        if (m_LoadingThread && InterlockedExchange(&m_bExitThread, TRUE) == FALSE) {
            int i = 0;
            std::uint32_t ret = WAIT_TIMEOUT;
            while (ret == WAIT_TIMEOUT && s_bThreadRunning) {
                if (i++ >= 10)
                    TracePrintf(_T(__FUNCTION__) L": waiting for loading thread to exit since %d seconds...\n", i);
                ret = ::WaitForSingleObject(m_LoadingThread->m_hThread, 1000);
            }
            delete m_LoadingThread;
            m_LoadingThread = nullptr;
        }
    };


    void SetRange(const CString& range) {
        Locker _(m_critSec);
        m_sRange = range;
    }


    CString GetRange() const { return m_sRange; }

    int m_nSearchIndex = 0;
    std::atomic<std::shared_ptr<MAP_HASH_NAME>> m_HashMap = std::make_shared<MAP_HASH_NAME>();
    void SetStyle();

    CString m_ColumnRegKey;
    // needs to be called from LogDlg.cpp and FileDiffDlg.cpp
    static LRESULT DrawListItemWithMatches(const CFilterHelper& filter, const CListCtrl& listCtrl, NMLVCUSTOMDRAW* pLVCD);


    bool IsCached(GitRevLoglist* rev) {
        const ULONGLONG offset = m_LogCache.GetOffset(rev->m_CommitHash);
        if (offset && !m_LogCache.LoadOneItem(*rev, offset)) {
            InterlockedExchange(&rev->m_IsDiffFiles, TRUE);
            return true;
        }

        return false;
    }


    void SafeTerminateAsyncDiffThread() {
        if (m_DiffingThread && InterlockedExchange(&m_AsyncThreadExit, TRUE) == FALSE) {
            ::SetEvent(m_AsyncDiffEvent);
            while (::WaitForSingleObject(m_DiffingThread->m_hThread, 1000) == WAIT_TIMEOUT)
                TracePrintf(_T(__FUNCTION__) L": Waiting for async diff thread to exit...\n");
            delete m_DiffingThread;
            m_DiffingThread = nullptr;
            InterlockedExchange(&m_AsyncThreadExit, FALSE);
        }
    };
    std::atomic<int> m_nCacheSelectedItem;
    void EnableDragnDrop(const bool enable) { m_bDragndropEnabled = enable; }

protected:
    void hideFromContextMenu(unsigned __int64 hideMask, bool exclusivelyShow);
    void MeasureItem(LPMEASUREITEMSTRUCT lpMeasureItemStruct);
    /// Whether this list can carry out cmd: the context menu offers an item only if the
    /// mask allows it and this says yes. CGitLogList says no to the commands it hands up
    /// (ILogListActions) when it has no actions object; lists that run a command
    /// themselves - CGitBlameLogList's show-branches - keep this default.
    virtual bool OffersCommand(int /*cmd*/) const { return true; }
    std::expected<bool, CString> BeginFetchLog();
    HWND GetParentHWND();
    CString MessageDisplayStr(const GitRev* pLogEntry);
    bool ShouldShowFilter(GitRevLoglist* pRev, const hash_hash_multimap_t& commitChildren, const MAP_HASH_NAME& hashMap);
    bool ShouldShowAnyFilter();
    bool ShouldShowRefsFilter(const GitRevLoglist* pRev, const MAP_HASH_NAME& hashMap);
    bool ShouldShowMergePointsFilter(const GitRevLoglist* pRev, const hash_hash_multimap_t& commitChildren);
    static const UINT m_ScrollToMessage;
    TGitH::SubmoduleInfo m_submoduleInfo;

    virtual void GetParentHashes(GitRev* pRev, GIT_REV_LIST& parentHash);
    virtual void ContextMenuAction(int cmd, int FirstSelect, int LastSelect, CMenu* menu, const MAP_HASH_NAME& hashMap) = 0;


    void ReloadHashMap() {
        m_RefLabelPosMap.clear();
        m_TrackingMap.clear();
        const auto newHashMap = std::make_shared<MAP_HASH_NAME>();
        if (g_Git.GetMapHashToFriendName(*newHashMap.get()))
            MessageBox(g_Git.GetGitLastErr(L"Could not get all refs."), L"TortoiseGit", MB_ICONERROR);
        m_HashMap = newHashMap;

        m_CurrentBranch = g_Git.GetCurrentBranch();

        if (g_Git.GetHash(m_HeadHash, L"HEAD")) {
            MessageBox(g_Git.GetGitLastErr(L"Could not get HEAD hash. Quitting..."), L"TortoiseGit", MB_ICONERROR);
            ExitProcess(1);
        }

        m_wcRev.m_ParentHash.clear();
        m_wcRev.m_ParentHash.push_back(m_HeadHash);

        FetchRemoteList();

        TGitH::GetSubmodulePointer(m_submoduleInfo);
    }


    void StartAsyncDiffThread();
    void StartLoadingThread();

    bool IsInWorkingThread() { return (AfxGetThread() == m_LoadingThread); }
    volatile LONG m_bExitThread = FALSE;
    CWinThread* m_LoadingThread = nullptr;
    std::map<CString, std::pair<CString, CString>> m_TrackingMap;



    struct REFLABEL {
        CString name;
        COLORREF color = 0;
        CString simplifiedName;
        CString fullName;
        bool singleRemote = false;
        bool hasTracking = false;
        bool sameName = false;
        TGitH::REF_TYPE refType = TGitH::REF_TYPE::UNKNOWN;
    };



    DECLARE_MESSAGE_MAP()
    afx_msg void OnDestroy();
    virtual afx_msg void OnNMCustomdrawLoglist(NMHDR* pNMHDR, LRESULT* pResult);
    virtual afx_msg void OnLvnGetdispinfoLoglist(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg LRESULT OnFindDialogMessage(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnScrollToMessage(WPARAM itemToSelect, LPARAM lParam);
    afx_msg LRESULT OnScrollToRef(WPARAM wParam, LPARAM lParam);
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnContextMenu(CWnd* pWnd, CPoint point);
    afx_msg LRESULT OnLoad(WPARAM wParam, LPARAM lParam);
    virtual void OnNMDblclkLoglist(NMHDR* /*pNMHDR*/, LRESULT* pResult);
    afx_msg void OnLvnOdfinditemLoglist(NMHDR* pNMHDR, LRESULT* pResult);
    void PreSubclassWindow() override;
    BOOL PreTranslateMessage(MSG* pMsg) override;
    ULONG GetGestureStatus(CPoint ptTouch) override;
    static UINT LogThreadEntry(LPVOID pVoid);
    UINT LogThread();
    bool IsOnStash(int index);
    bool IsStash(const GitRev* pSelLogEntry);
    bool IsBisect(const GitRev* pSelLogEntry);
    void FetchRemoteList();
    const std::pair<CString, CString>& GetTrackingBranch(const CString& localBranch);

    virtual afx_msg BOOL OnToolTipText(UINT id, NMHDR* pNMHDR, LRESULT* pResult);
    INT_PTR OnToolHitTest(CPoint point, TOOLINFO* pTI) const override;
    CString GetToolTipText(int nItem, int nSubItem);

    /** Checks whether a referenfe label is under pt and returns the index/type
     * pLogEntry  IN: the entry of commit
     * pt         IN: the mouse position in client coordinate
     * type       IN: give the specific reference type, then check if it is the same reference type.
     *            OUT: give TGitH::REF_TYPE::UNKNOWN for getting the real type it is.
     * pShortname OUT: the short name of that reference label
     * pIndex     OUT: the index value of label of that entry
     */
    bool IsMouseOnRefLabel(
        const GitRevLoglist* pLogEntry,
        const POINT& pt,
        TGitH::REF_TYPE& type,
        const MAP_HASH_NAME& hashMap,
        CString* pShortname = nullptr,
        size_t* pIndex = nullptr
    );
    bool IsMouseOnRefLabelFromPopupMenu(
        const GitRevLoglist* pLogEntry,
        const CPoint& pt,
        TGitH::REF_TYPE& type,
        const MAP_HASH_NAME& hashMap,
        CString* pShortname = nullptr,
        size_t* pIndex = nullptr
    );

    void FillBackGround(const HDC& hdc, DWORD_PTR Index, const CRect& rect);
    void DrawTagBranchMessage(NMLVCUSTOMDRAW* pLVCD, const CRect& rect, INT_PTR index, const std::vector<REFLABEL>& refList);
    void DrawTagBranch(
        const HDC& hdc,
        CDC& W_Dc,
        HTHEME hTheme,
        const CRect& rect,
        CRect& rt,
        LVITEM& rItem,
        const GitRevLoglist* data,
        const std::vector<REFLABEL>& refList
    );
    void DrawGraph(const HDC& hdc, CRect& rect, INT_PTR index);
    bool DrawListItemWithMatchesIfEnabled(std::int32_t selectedFilter, NMLVCUSTOMDRAW* pLVCD, LRESULT* pResult);

    void paintGraphLane(
        const HDC& hdc,
        int laneHeight,
        Lanes::LaneType type,
        bool rolledUp,
        int x1,
        int x2,
        const COLORREF& col,
        const COLORREF& activeColor,
        int top
    );


    void DrawLine(const HDC& hdc, const int x1, const int y1, const int x2, const int y2) {
        ::MoveToEx(hdc, x1, y1, nullptr);
        ::LineTo(hdc, x2, y2);
    }


    /**
    * Save column widths to the registry
    */
    void SaveColumnWidths() override; // save col widths to the registry

    int GetHeadIndex();

    std::vector<GitRevLoglist*> m_AsynDiffList;
    CComAutoCriticalSection m_AsynDiffListLock;
    HANDLE m_AsyncDiffEvent = nullptr;
    volatile LONG m_AsyncThreadExit = FALSE;
    CWinThread* m_DiffingThread = nullptr;
    volatile LONG m_AsyncThreadRunning = FALSE;


    static void DiffAsync(GitRevLoglist* rev, IAsyncDiffCB* pdata) {
        const auto data = static_cast<CGitLogListBase*>(pdata);
        if (data->IsCached(rev))
            return;

        std::ignore = data->m_AsynDiffListLock.Lock();
        data->m_AsynDiffList.push_back(rev);
        std::ignore = data->m_AsynDiffListLock.Unlock();
        ::SetEvent(data->m_AsyncDiffEvent);
    }


    static UINT AsyncThread(const LPVOID data) {
        return reinterpret_cast<CGitLogListBase*>(data)->AsyncDiffThread();
    }


    int AsyncDiffThread();

    CComAutoCriticalSection m_critSec;

    CAutoIcon m_hModifiedIcon;
    CAutoIcon m_hReplacedIcon;
    CAutoIcon m_hConflictedIcon;
    CAutoIcon m_hAddedIcon;
    CAutoIcon m_hDeletedIcon;
    CAutoIcon m_hFetchIcon;
    CAutoIcon m_hErrorIcon;

    CFont m_Font;
    CFont m_boldFont;
    CFont m_FontItalics;
    CFont m_boldItalicsFont;

    CRegDWORD m_regMaxBugIDColWidth;

    CString m_CurrentBranch;
    CGitHash m_HeadHash;

    std::int32_t m_LineWidth = 0;
    std::int32_t m_NodeSize = 0;
    std::int32_t m_DateFormat = DATE_SHORTDATE; // DATE_SHORTDATE or DATE_LONGDATE
    bool m_bRelativeTimes = false; // Show relative times
    GIT_LOG m_DllGitLog = nullptr;
    CString m_SingleRemote;
    bool m_bTagsBranchesOnRightSide = false;
    bool m_bFullCommitMessageOnLogLine = false;
    bool m_bSymbolizeRefNames = false;
    bool m_bIncludeBoundaryCommits = false;

    wchar_t m_wszTip[8192];
    char m_szTip[8192];
    std::map<CString, CRect> m_RefLabelPosMap; // ref name vs. label position
    int m_OldTopIndex = -1;

    bool m_bDragndropEnabled = false;
    bool m_bDragging = false;
    int m_nDropIndex = -1;
    int m_nDropMarkerLast = -1;
    int m_nDropMarkerLastHot = -1;
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
    afx_msg void OnBeginDrag(NMHDR* pNMHDR, LRESULT* pResult);
    void DrawDropInsertMarker(int nIndex);
    void DrawDropInsertMarkerLine(int nIndex);
    std::atomic<int> m_nCacheTopIndex;
    std::atomic<int> m_nCacheItemsPerPage;
    afx_msg void OnSize(UINT nType, int cx, int cy);
};



bool FilterAccepts(const CFilterHelper& core, GitRevLoglist* pRev, CGitLogListBase* loglist, const MAP_HASH_NAME& hashMapRefs) {
    if (!core.IsFilterActive())
        return core.CalculateFinalResult(true);

    // we need to perform expensive string / pattern matching
    core.scratch.clear();
    if (core.GetSelectedFilters() & (LOGFILTER_SUBJECT | LOGFILTER_MESSAGES)) {
        core.scratch += pRev->GetSubject();
        core.scratch += L'\n';
    }
    if (core.GetSelectedFilters() & LOGFILTER_MESSAGES) {
        core.scratch += pRev->GetBody();
        core.scratch += L'\n';
    }
    if (core.GetSelectedFilters() & LOGFILTER_BUGID) {
        core.scratch += loglist->m_ProjectProperties.FindBugID(pRev->GetSubjectBody());
        core.scratch += L'\n';
    }
    if (core.GetSelectedFilters() & LOGFILTER_AUTHORS) {
        core.scratch += pRev->GetAuthorName();
        core.scratch += L'\n';
        core.scratch += pRev->GetCommitterName();
        core.scratch += L'\n';
    }
    if (core.GetSelectedFilters() & LOGFILTER_EMAILS) {
        core.scratch += pRev->GetAuthorEmail();
        core.scratch += L'\n';
        core.scratch += pRev->GetCommitterEmail();
        core.scratch += L'\n';
    }
    if (core.GetSelectedFilters() & LOGFILTER_REVS) {
        core.scratch += pRev->m_CommitHash.ToString();
        core.scratch += L'\n';
    }
    if (core.GetSelectedFilters() & LOGFILTER_NOTES) {
        core.scratch += pRev->m_Notes;
        core.scratch += L'\n';
    }
    if (core.GetSelectedFilters() & (LOGFILTER_REFNAME | LOGFILTER_ANNOTATEDTAG)) {
        const auto refList = hashMapRefs.find(pRev->m_CommitHash);
        if (refList != hashMapRefs.cend()) {
            if (core.GetSelectedFilters() & LOGFILTER_REFNAME) {
                for (const auto& ref : (*refList).second) {
                    core.scratch += ref;
                    core.scratch += L'\n';
                }
            }
            if (core.GetSelectedFilters() & LOGFILTER_ANNOTATEDTAG) {
                core.scratch += loglist->GetTagInfo((*refList).second);
                core.scratch += L'\n';
            }
        }
    }
    if (core.GetSelectedFilters() & LOGFILTER_PATHS) {
        /* Because changed files list is loaded on demand when gui show, files will empty when files have not fetched.
           we can add it back by using one-way diff(with outnumber changed and rename detect.
           here just need changed filename list. one-way is much quicker.
         */
        if (pRev->m_IsDiffFiles || loglist->IsCached(pRev)) {
            const auto pathList = pRev->GetFiles(loglist);
            for (int i = 0; i < pathList.GetCount(); ++i) {
                core.scratch += pathList[i].GetGitPathString().c_str();
                core.scratch += L'|';
                core.scratch += pathList[i].GetGitOldPathString().c_str();
                core.scratch += L'\n';
            }
        } else {
            if (!pRev->m_IsSimpleListReady)
                pRev->SafeGetSimpleList(&g_Git);

            for (size_t i = 0; i < pRev->m_SimpleFileList.size(); ++i) {
                core.scratch += pRev->m_SimpleFileList[i];
                core.scratch += L'\n';
            }
        }
    }

    return core.CalculateFinalResult(core.Match(core.scratch));
}



const UINT CGitLogListBase::m_FindDialogMessage = RegisterWindowMessage(FINDMSGSTRING);
const UINT CGitLogListBase::m_ScrollToMessage = RegisterWindowMessage(L"TORTOISEGIT_LOG_SCROLLTO");
const UINT CGitLogListBase::m_ScrollToRef = RegisterWindowMessage(L"TORTOISEGIT_LOG_SCROLLTOREF");
const UINT CGitLogListBase::m_RebaseActionMessage = RegisterWindowMessage(L"TORTOISEGIT_LOG_REBASEACTION");
const UINT CGitLogListBase::LOGLIST_RESET_WCREV = RegisterWindowMessage(L"TORTOISEGIT_LOG_RESET_WCREV");

volatile long CGitLogListBase::s_bThreadRunning = FALSE;

IMPLEMENT_DYNAMIC(CGitLogListBase, CHintCtrl<CResizableColumnsListCtrl<CListCtrl>>)


CGitLogListBase::CGitLogListBase() :
    CHintCtrl<CResizableColumnsListCtrl<CListCtrl>>()
    , m_regMaxBugIDColWidth(L"Software\\TortoiseGit\\MaxBugIDColWidth", 200)
    , m_logEntries(&m_LogCache)
    , m_arShownList(&m_critSec) {
    // use the default GUI font, create a copy of it and
    // change the copy to BOLD (leave the rest of the font
    // the same)

    ResetWcRev(false);

    const int cx = GetSystemMetrics(SM_CXSMICON);
    const int cy = GetSystemMetrics(SM_CYSMICON);
    m_hModifiedIcon = wil::MFC::LoadIconEx(IDI_ACTIONMODIFIED, cx, cy);
    m_hReplacedIcon = wil::MFC::LoadIconEx(IDI_ACTIONREPLACED, cx, cy);
    m_hConflictedIcon = wil::MFC::LoadIconEx(IDI_ACTIONCONFLICTED, cx, cy);
    m_hAddedIcon = wil::MFC::LoadIconEx(IDI_ACTIONADDED, cx, cy);
    m_hDeletedIcon = wil::MFC::LoadIconEx(IDI_ACTIONDELETED, cx, cy);
    m_hFetchIcon = wil::MFC::LoadIconEx(IDI_ACTIONFETCHING, cx, cy);
    m_hErrorIcon = wil::MFC::LoadIconEx(IDI_ACTIONERROR, cx, cy);

    auto value_or = wil::reg::try_get_tgit_dword(L"LogDialog\\NumberOfLogsScale").value_or(CFilterData::SHOW_NO_LIMIT);
    m_Filter.m_NumberOfLogsScale = static_cast<CFilterData::SHOW_MODE>(value_or);
    if (m_Filter.m_NumberOfLogsScale == CFilterData::SHOW_LAST_SEL_DATE) {
        CString key;
        key.Format(L"Software\\TortoiseGit\\History\\LogDlg_Limits\\%s\\FromDate", GitCall::m_CurrentDirStorage.c_str());
        key.Replace(L':', L'_');
        const CString lastSelFromDate = CRegString(key);
        if (lastSelFromDate.GetLength() == 10) {
            const CTime time = CTime(_wtoi(lastSelFromDate.Left(4)), _wtoi(lastSelFromDate.Mid(5, 2)), _wtoi(lastSelFromDate.Mid(8, 2)), 0, 0, 0);
            m_Filter.m_From = static_cast<std::int32_t>(time.GetTime());
        }
    }
    m_Filter.m_NumberOfLogs = CRegDWORD(L"Software\\TortoiseGit\\LogDialog\\NumberOfLogs", 1);

    // get short/long datetime setting from registry
    const std::int32_t RegUseShortDateFormat = CRegDWORD(L"Software\\TortoiseGit\\LogDateFormat", TRUE);
    if (RegUseShortDateFormat) {
        m_DateFormat = DATE_SHORTDATE;
    } else {
        m_DateFormat = DATE_LONGDATE;
    }
    // get relative time display setting from registry
    const std::int32_t regRelativeTimes = CRegDWORD(L"Software\\TortoiseGit\\RelativeTimes", FALSE);
    m_bRelativeTimes = (regRelativeTimes != 0);

    m_ContextMenuMask &= ~GetContextMenuBit(ID_REBASE_PICK);
    m_ContextMenuMask &= ~GetContextMenuBit(ID_REBASE_SQUASH);
    m_ContextMenuMask &= ~GetContextMenuBit(ID_REBASE_EDIT);
    m_ContextMenuMask &= ~GetContextMenuBit(ID_REBASE_SKIP);
    m_ContextMenuMask &= ~GetContextMenuBit(ID_LOG);
    m_ContextMenuMask &= ~GetContextMenuBit(ID_BLAME);
    m_ContextMenuMask &= ~GetContextMenuBit(ID_BLAMEPREVIOUS);

    m_ColumnRegKey = L"log";

    m_bTagsBranchesOnRightSide = !!CRegDWORD(L"Software\\TortoiseGit\\DrawTagsBranchesOnRightSide", FALSE);
    m_bSymbolizeRefNames = !!CRegDWORD(L"Software\\TortoiseGit\\SymbolizeRefNames", FALSE);
    m_bIncludeBoundaryCommits = !!CRegDWORD(L"Software\\TortoiseGit\\LogIncludeBoundaryCommits", FALSE);
    m_bFullCommitMessageOnLogLine = !!CRegDWORD(L"Software\\TortoiseGit\\FullCommitMessageOnLogLine", FALSE);

    m_LineWidth = std::max(1, static_cast<int>(CRegDWORD(L"Software\\TortoiseGit\\TortoiseProc\\Graph\\LogLineWidth", 2)));
    m_NodeSize = std::max(1, static_cast<int>(CRegDWORD(L"Software\\TortoiseGit\\TortoiseProc\\Graph\\LogNodeSize", 10)));

    m_AsyncDiffEvent = ::CreateEvent(nullptr, FALSE, TRUE, nullptr);
    StartAsyncDiffThread();
}


HWND CGitLogListBase::GetParentHWND() {
    const auto owner = GetSafeOwner();
    if (!owner)
        return GetSafeHwnd();
    return owner->GetSafeHwnd();
}


int CGitLogListBase::AsyncDiffThread() {
    while (!m_AsyncThreadExit) {
        ::WaitForSingleObject(m_AsyncDiffEvent, INFINITE);

        while (!m_AsyncThreadExit) {
            GitRevLoglist* pRev;
            {
                Locker _(m_AsynDiffListLock);
                if (m_AsynDiffList.empty())
                    break;
                pRev = m_AsynDiffList.back();
                m_AsynDiffList.pop_back();
            }

            if (pRev->m_IsDiffFiles)
                continue;

            if (pRev->m_CommitHash.IsEmpty()) {
                auto filesWrapper = pRev->GetFilesWriter();
                auto& files = filesWrapper.m_files;
                files.Clear();
                pRev->m_ParentHash.clear();
                pRev->m_ParentHash.push_back(m_HeadHash);
                g_Git.RefreshGitIndex();
                g_Git.GetWorkingTreeChanges(files, false, nullptr, true); // filtering is done in LogDlg.cpp
                auto& action = pRev->GetAction(this);
                action = 0;
                for (int j = 0; j < files.GetCount(); ++j)
                    action |= files[j].m_Action;

                // FillUnRev takes the git runner it used to reach for itself, and reports into err
                std::wstring err;
                if (pRev->GetUnRevFiles().FillUnRev([](const auto& argv, auto* out, auto* errOut) { return g_Git.Run(argv, out, errOut); },
                                                    TGitPath::Actions::LOGACTIONS_UNVER,
                                                    nullptr,
                                                    &err)) {
                    ::MessageBox(nullptr, std::format(L"Failed to get UnRev file list\n{}", err).c_str(), L"TortoiseGit", MB_OK | MB_ICONERROR);
                    InterlockedExchange(&m_AsyncThreadRunning, FALSE);
                    return -1;
                }

                InterlockedExchange(&pRev->m_IsDiffFiles, TRUE);

                CString body = L"\n";
                body.AppendFormat(IDS_FILESCHANGES, files.GetCount());
                pRev->GetBody() = body;
                ::PostMessage(m_hWnd, MSG_LOADED, 0, 0);
                if (const auto selectedHash = m_lastSelectedHash.load(); m_nCacheSelectedItem == 0 && selectedHash.IsEmpty())
                    this->GetParent()->PostMessage(WM_COMMAND, MSG_FETCHED_DIFF, 0);
                continue;
            }

            pRev->CheckAndDiff();
            {
                const int start = m_nCacheTopIndex;
                const int end = start + m_nCacheItemsPerPage;
                for (int i = start; !m_AsyncThreadExit && i <= end; ++i) {
                    const auto* data = m_arShownList.SafeGetAt(i);
                    if (!data)
                        break;
                    if (data->m_CommitHash == pRev->m_CommitHash) {
                        ::PostMessage(m_hWnd, MSG_LOADED, i, 0);
                        break;
                    }
                }

                const auto selectedHash = m_lastSelectedHash.load();
                if (!m_AsyncThreadExit && pRev->m_CommitHash == selectedHash) {
                    const auto* data = m_arShownList.SafeGetAt(m_nCacheSelectedItem);
                    if (data && data->m_CommitHash == pRev->m_CommitHash)
                        this->GetParent()->PostMessage(WM_COMMAND, MSG_FETCHED_DIFF, 0);
                }
            }
        }
    }
    InterlockedExchange(&m_AsyncThreadRunning, FALSE);
    return 0;
}


void CGitLogListBase::hideFromContextMenu(const unsigned __int64 hideMask, const bool exclusivelyShow) {
    if (exclusivelyShow)
        m_ContextMenuMask &= hideMask;
    else
        m_ContextMenuMask &= ~hideMask;
}


CGitLogListBase::~CGitLogListBase() {
    InterlockedExchange(&m_bNoDispUpdates, TRUE);
    this->m_arShownList.SafeRemoveAll();

    m_logEntries.ClearAll();

    SafeTerminateThread();
    SafeTerminateAsyncDiffThread();

    if (m_AsyncDiffEvent)
        CloseHandle(m_AsyncDiffEvent);
}


BEGIN_MESSAGE_MAP(CGitLogListBase, CHintCtrl<CResizableColumnsListCtrl<CListCtrl>>)
    ON_REGISTERED_MESSAGE(m_FindDialogMessage, &CGitLogListBase::OnFindDialogMessage)
    ON_REGISTERED_MESSAGE(m_ScrollToMessage, &CGitLogListBase::OnScrollToMessage)
    ON_REGISTERED_MESSAGE(m_ScrollToRef, &CGitLogListBase::OnScrollToRef)
    ON_NOTIFY_REFLECT(NM_CUSTOMDRAW, &CGitLogListBase::OnNMCustomdrawLoglist)
    ON_NOTIFY_REFLECT(LVN_GETDISPINFO, &CGitLogListBase::OnLvnGetdispinfoLoglist)
    ON_WM_CONTEXTMENU()
    ON_NOTIFY_REFLECT(NM_DBLCLK, &CGitLogListBase::OnNMDblclkLoglist)
    ON_NOTIFY_REFLECT(LVN_ODFINDITEM, &CGitLogListBase::OnLvnOdfinditemLoglist)
    ON_WM_CREATE()
    ON_WM_DESTROY()
    ON_MESSAGE(MSG_LOADED, &CGitLogListBase::OnLoad)
    ON_WM_MEASUREITEM()
    ON_WM_MEASUREITEM_REFLECT()
    ON_NOTIFY_EX_RANGE(TTN_NEEDTEXTW, 0, 0xFFFF, &CGitLogListBase::OnToolTipText)
    ON_NOTIFY_EX_RANGE(TTN_NEEDTEXTA, 0, 0xFFFF, &CGitLogListBase::OnToolTipText)
    ON_WM_MOUSEMOVE()
    ON_WM_LBUTTONUP()
    ON_NOTIFY_REFLECT(LVN_BEGINDRAG, &CGitLogListBase::OnBeginDrag)
    ON_WM_SIZE()
END_MESSAGE_MAP()


void CGitLogListBase::MeasureItem(const LPMEASUREITEMSTRUCT lpMeasureItemStruct) { // NOLINT(*-misplaced-const)
    //if (m_nRowHeight>0)
    lpMeasureItemStruct->itemHeight = CDPIAware::Instance().ScaleY(GetSafeHwnd(), 50);
}


int CGitLogListBase::OnCreate(const LPCREATESTRUCT lpCreateStruct) {
    PreSubclassWindow();
    return __super::OnCreate(lpCreateStruct);
}


void CGitLogListBase::SetStyle() {
    SetExtendedStyle(LVS_EX_INFOTIP | LVS_EX_DOUBLEBUFFER | LVS_EX_SUBITEMIMAGES | LVS_EX_FULLROWSELECT);
}


void CGitLogListBase::PreSubclassWindow() {
    SetStyle();
    // load the icons for the action columns
    //	m_Theme.Open(m_hWnd, L"ListView");
    __super::PreSubclassWindow();
}


CString CGitLogListBase::GetRebaseActionName(const int action) {
    if (action & LOGACTIONS_REBASE_EDIT)
        return MAKEINTRESOURCE(IDS_PATHACTIONS_EDIT);
    if (action & LOGACTIONS_REBASE_SQUASH)
        return MAKEINTRESOURCE(IDS_PATHACTIONS_SQUASH);
    if (action & LOGACTIONS_REBASE_PICK)
        return MAKEINTRESOURCE(IDS_PATHACTIONS_PICK);
    if (action & LOGACTIONS_REBASE_SKIP)
        return MAKEINTRESOURCE(IDS_PATHACTIONS_SKIP);

    return MAKEINTRESOURCE(IDS_PATHACTIONS_UNKNOWN);
}


void CGitLogListBase::InsertGitColumn() {
    Init();

    if (CRegDWORD(L"Software\\TortoiseGit\\LogFontForLogCtrl", FALSE)) {
        wil::MFC::CreateFontForLogs(GetSafeHwnd(), m_Font);
        SetFont(&m_Font);
    }

    // use the default font, create a copy of it and
    // change the copy to BOLD (leave the rest of the font
    // the same)
    LOGFONT lf = {};
    GetFont()->GetLogFont(&lf);
    lf.lfWeight = FW_BOLD;
    m_boldFont.CreateFontIndirect(&lf);
    lf.lfWeight = FW_DONTCARE;
    lf.lfItalic = TRUE;
    m_FontItalics.CreateFontIndirect(&lf);
    lf.lfWeight = FW_BOLD;
    m_boldItalicsFont.CreateFontIndirect(&lf);

    // only load properties if we have a repository
    if (GitAdminDir::IsWorkingTreeOrBareRepo(GitCall::m_CurrentDirStorage.wstring()))
        UpdateProjectProperties();

    const auto iconItemBorder = CDPIAware::Instance().ScaleX(GetSafeHwnd(), ICONITEMBORDER);
    const auto columnWidth = CDPIAware::Instance().ScaleX(GetSafeHwnd(), ICONITEMBORDER + 16 * 4);

    const auto columns = std::array<ColumnDefinition, 13>{
        ColumnDefinition{
            .localId = LOGLIST_GRAPH, .title = IDS_LOG_GRAPH, .visibleByDefault = true, .available = !m_IsRebaseReplaceGraph,
            .defaultWidth = columnWidth
        },
        {LOGLIST_REBASE, IDS_LOG_REBASE, m_IsRebaseReplaceGraph != 0, m_IsRebaseReplaceGraph != 0, columnWidth},
        {LOGLIST_ID, IDS_LOG_ID, m_IsIDReplaceAction != 0, m_IsIDReplaceAction != 0, columnWidth},
        {LOGLIST_HASH, IDS_LOG_HASH, m_IsIDReplaceAction != 0, true, columnWidth},
        {LOGLIST_ACTION, IDS_LOG_ACTIONS, true, !m_IsIDReplaceAction, 2 * iconItemBorder + GetSystemMetrics(SM_CXSMICON) * 5},
        {LOGLIST_MESSAGE, IDS_LOG_MESSAGE, true, true, CDPIAware::Instance().ScaleX(GetSafeHwnd(), LOGLIST_MESSAGE_MIN_WIDTH)},
        {LOGLIST_AUTHOR, IDS_LOG_AUTHOR, true, true, columnWidth},
        {LOGLIST_DATE, IDS_LOG_DATE, true, true, columnWidth},
        {LOGLIST_EMAIL, IDS_LOG_EMAIL, false, true, columnWidth},
        {LOGLIST_COMMIT_NAME, IDS_LOG_COMMIT_NAME, false, true, columnWidth},
        {LOGLIST_COMMIT_EMAIL, IDS_LOG_COMMIT_EMAIL, false, true, columnWidth},
        {LOGLIST_COMMIT_DATE, IDS_LOG_COMMIT_DATE, false, true, columnWidth},
        {LOGLIST_BUG, IDS_LOG_BUGIDS, m_bShowBugtraqColumn != 0, m_bShowBugtraqColumn != 0, columnWidth},
    };

    SetRedraw(false);

    constexpr int columnVersion = 7; // adjust when changing number/names/etc. of columns (7: SVN-rev column removed)
    m_ColumnManager.ReadSettings(columns, m_ColumnRegKey + L"loglist", columnVersion);
    m_ColumnManager.SetRightAlign(LOGLIST_ID);

    if (columns[LOGLIST_ACTION].available) {
        // Configure fake a imagelist for LogList with 1px width and height = GetSystemMetrics(SM_CYSMICON)
        // to set the minimum item height: we draw icons in the actions column, but on High-DPI the
        // display's font height may be less than small icon height.
        ASSERT((GetStyle() & LVS_SHAREIMAGELISTS) == 0);
        const HIMAGELIST& hImageList = ImageList_Create(1, GetSystemMetrics(SM_CYSMICON), 0, 1, 0);
        ListView_SetImageList(GetSafeHwnd(), hImageList, LVSIL_SMALL);
    }

    SetRedraw(true);
}


void CGitLogListBase::FillBackGround(const HDC& hdc, const DWORD_PTR Index, const CRect& rect) {
    LVITEM rItem = {};
    rItem.mask = LVIF_STATE;
    rItem.iItem = static_cast<int>(Index);
    rItem.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    GetItem(&rItem);

    GitRevLoglist* pLogEntry = m_arShownList.SafeGetAt(Index);
    HBRUSH brush = nullptr;

    if (pLogEntry && !(rItem.state & LVIS_SELECTED)) {
        const int action = pLogEntry->GetRebaseAction();
        if (action & LOGACTIONS_REBASE_SQUASH)
            brush = ::CreateSolidBrush(RGB(156, 156, 156));
        else if (action & LOGACTIONS_REBASE_EDIT)
            brush = ::CreateSolidBrush(RGB(200, 200, 128));
    } else if (!IsAppThemed()) {
        if (rItem.state & LVIS_SELECTED) {
            if (::GetFocus() == m_hWnd)
                brush = ::CreateSolidBrush(::GetSysColor(COLOR_HIGHLIGHT));
            else
                brush = ::CreateSolidBrush(::GetSysColor(COLOR_BTNFACE));
        }
    }
    if (brush) {
        ::FillRect(hdc, &rect, brush);
        ::DeleteObject(brush);
    }
}




auto DrawListItemWithMatchesRect(
    const NMLVCUSTOMDRAW* pLVCD,
    const char_range_vector& ranges,
    CRect rect,
    const CString& text,
    const HTHEME& hTheme = {},
    const int txtState = 0
) {
    int drawPos = 0;
    const COLORREF textColor = pLVCD->clrText;
    RECT rc = rect;
    const auto& hdc = pLVCD->nmcd.hdc;
    if (!hTheme) {
        ::SetTextColor(hdc, textColor);
        SetBkMode(hdc, TRANSPARENT);
    }
    DTTOPTS opts = {};
    opts.dwSize = sizeof(opts);
    opts.crText = textColor;
    opts.dwFlags = DTT_TEXTCOLOR;

    constexpr auto txt_flgs_base = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS;
    constexpr auto txt_flgs_crec = DT_CALCRECT | txt_flgs_base;
    const auto text_mid = text.Mid(drawPos);
    for (auto it = ranges.cbegin(); it != ranges.cend(); ++it) {
        rc = rect;
        if (it->cpMin - drawPos) {
            if (!hTheme) {
                DrawText(hdc, text_mid, it->cpMin - drawPos, &rc, txt_flgs_base);
                DrawText(hdc, text_mid, it->cpMin - drawPos, &rc, txt_flgs_crec);
            } else {
                std::ignore = DrawThemeTextEx(hTheme, hdc, LVP_LISTITEM, txtState, text_mid, it->cpMin - drawPos, txt_flgs_base, &rc, &opts);
                std::ignore = GetThemeTextExtent(hTheme, hdc, LVP_LISTITEM, txtState, text_mid, it->cpMin - drawPos, txt_flgs_crec, &rect, &rc);
            }
            rect.left = rc.right;
        }
        rc = rect;
        drawPos = it->cpMin;
        if (it->cpMax - drawPos) {
            if (!hTheme) {
                ::SetTextColor(hdc, CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::FilterMatch), true));
                DrawText(hdc, text_mid, it->cpMax - drawPos, &rc, txt_flgs_base);
                DrawText(hdc, text_mid, it->cpMax - drawPos, &rc, txt_flgs_crec);
                ::SetTextColor(hdc, textColor);
            } else {
                opts.crText = CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::FilterMatch), true);
                std::ignore = DrawThemeTextEx(hTheme, hdc, LVP_LISTITEM, txtState, text_mid, it->cpMax - drawPos, txt_flgs_base, &rc, &opts);
                std::ignore = GetThemeTextExtent(hTheme, hdc, LVP_LISTITEM, txtState, text_mid, it->cpMax - drawPos, txt_flgs_crec, &rect, &rc);
                opts.crText = textColor;
            }
            rect.left = rc.right;
        }
        rc = rect;
        drawPos = it->cpMax;
    }
    if (!hTheme)
        std::ignore = DrawText(hdc, text_mid, -1, &rc, txt_flgs_base);
    else
        std::ignore = DrawThemeTextEx(hTheme, hdc, LVP_LISTITEM, txtState, text_mid, -1, txt_flgs_base, &rc, &opts);
}



void CGitLogListBase::DrawTagBranchMessage(NMLVCUSTOMDRAW* pLVCD, const CRect& rect, const INT_PTR index, const std::vector<REFLABEL>& refList) {
    GitRevLoglist* data = m_arShownList.SafeGetAt(index);
    CRect rt = rect;
    LVITEM rItem = {};
    rItem.mask = LVIF_STATE;
    rItem.iItem = static_cast<int>(index);
    rItem.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    GetItem(&rItem);

    CDC W_Dc;
    W_Dc.Attach(pLVCD->nmcd.hdc);

    auto hTheme = ThemeAPI::unique_htheme{};
    if (IsAppThemed())
        hTheme = ThemeAPI::OpenThemeData(m_hWnd, L"Explorer::ListView;ListView");

    if (m_bTagsBranchesOnRightSide) {
        const HFONT& oldFont = static_cast<HFONT>(SelectObject(pLVCD->nmcd.hdc, GetStockObject(DEFAULT_GUI_FONT)));
        SIZE oneSpaceSize;
        GetTextExtentPoint32(pLVCD->nmcd.hdc, L" ", 1, &oneSpaceSize);
        int borderWidth = 0;
        if (hTheme)
            std::ignore = GetThemeMetric(hTheme.get(), pLVCD->nmcd.hdc, LVP_LISTITEM, LISS_NORMAL, TMT_BORDERSIZE, &borderWidth);
        SelectObject(pLVCD->nmcd.hdc, oldFont);
        rt.left += borderWidth + oneSpaceSize.cx;
    } else {
        SIZE oneSpaceSize;
        GetTextExtentPoint32(pLVCD->nmcd.hdc, L" ", 1, &oneSpaceSize);
        DrawTagBranch(pLVCD->nmcd.hdc, W_Dc, hTheme.get(), rect, rt, rItem, data, refList);
        rt.left += oneSpaceSize.cx;
    }

    const auto action = data->GetRebaseAction();
    const auto skip = !!(action & (LOGACTIONS_REBASE_DONE | LOGACTIONS_REBASE_SKIP));
    const auto msg = MessageDisplayStr(data);
    const auto ranges = SubjectMatchRanges(m_LogFilter.Snapshot(), msg, m_bFullCommitMessageOnLogLine);

    constexpr auto txt_flgs = DT_NOPREFIX | DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS;
    constexpr auto MidGrey = RGB(128, 128, 128);

    if (hTheme) {
        int txtState = LISS_NORMAL;
        if (rItem.state & LVIS_SELECTED)
            txtState = LISS_SELECTED;

        if (ranges.empty()) {
            DTTOPTS opts = {};
            opts.dwSize = sizeof(opts);
            opts.crText = skip ? MidGrey : CTheme::Instance().IsDarkTheme() ? CTheme::darkTextColor : GetSysColor(COLOR_WINDOWTEXT);
            opts.dwFlags = DTT_TEXTCOLOR;
            std::ignore = DrawThemeTextEx(hTheme.get(), pLVCD->nmcd.hdc, LVP_LISTITEM, txtState, msg, -1, txt_flgs, &rt, &opts);
        } else {
            DrawListItemWithMatchesRect(pLVCD, ranges, rt, msg, hTheme.get(), txtState);
        }
    } else {
        if ((rItem.state & LVIS_SELECTED) && ::GetFocus() == m_hWnd)
            pLVCD->clrText = skip ? MidGrey : ::GetSysColor(COLOR_HIGHLIGHTTEXT);
        else
            pLVCD->clrText = skip ? MidGrey : CTheme::Instance().IsDarkTheme() ? CTheme::darkTextColor : GetSysColor(COLOR_WINDOWTEXT);
        if (ranges.empty()) {
            const COLORREF clrOld = ::SetTextColor(pLVCD->nmcd.hdc, pLVCD->clrText);
            ::DrawText(pLVCD->nmcd.hdc, msg, msg.GetLength(), &rt, txt_flgs);
            ::SetTextColor(pLVCD->nmcd.hdc, clrOld);
        } else {
            DrawListItemWithMatchesRect(pLVCD, ranges, rt, msg, hTheme.get());
        }
    }

    if (m_bTagsBranchesOnRightSide) {
        SIZE oneSpaceSize;
        GetTextExtentPoint32(pLVCD->nmcd.hdc, L" ", 1, &oneSpaceSize);

        SIZE size;
        GetTextExtentPoint32(pLVCD->nmcd.hdc, msg, msg.GetLength(), &size);

        rt.left += oneSpaceSize.cx + size.cx;

        DrawTagBranch(pLVCD->nmcd.hdc, W_Dc, hTheme.get(), rect, rt, rItem, data, refList);
    }

    W_Dc.Detach();
}


void CGitLogListBase::DrawTagBranch(const HDC& hdc,
                                    CDC& W_Dc,
                                    const HTHEME hTheme,
                                    const CRect& rect,
                                    CRect& rt,
                                    LVITEM& rItem,
                                    const GitRevLoglist* data,
                                    const std::vector<REFLABEL>& refList) {
    for (unsigned int i = 0; i < refList.size(); ++i) {
        CString shortname = !refList[i].simplifiedName.IsEmpty() ? refList[i].simplifiedName : refList[i].name;
        HBRUSH brush = 0;
        COLORREF colRef = refList[i].color;
        const bool singleRemote = refList[i].singleRemote;
        const bool hasTracking = refList[i].hasTracking;
        const TGitH::REF_TYPE refType = refList[i].refType;

        //When row selected, ajust label color
        if (!IsAppThemed()) {
            if (rItem.state & LVIS_SELECTED)
                colRef = CColors::MixColors(colRef, ::GetSysColor(COLOR_HIGHLIGHT), 150);
        }

        brush = ::CreateSolidBrush(colRef);

        if (!shortname.IsEmpty() && (rt.left < rect.right)) {
            SIZE size = {};
            GetTextExtentPoint32(hdc, shortname, shortname.GetLength(), &size);

            rt.SetRect(rt.left, rt.top, rt.left + size.cx, rt.bottom);
            rt.right += 8;

            int textpos = DT_CENTER;

            if (rt.right > rect.right) {
                rt.right = rect.right;
                textpos = 0;
            }

            CRect textRect = rt;

            if (singleRemote) {
                rt.right += 5;
                textRect.OffsetRect(5, 0);
            }

            if (hasTracking)
                DrawTrackingRoundRect(hdc, rt, brush, CColors::Darken(colRef, 100));
            else {
                //Fill interior of ref label
                ::FillRect(hdc, &rt, brush);
            }

            //Draw edge of label
            CRect rectEdge = rt;

            if (!hasTracking) {
                W_Dc.Draw3dRect(rectEdge, CColors::Lighten(colRef, 100), CColors::Darken(colRef, 100));
                rectEdge.DeflateRect(1, 1);
                W_Dc.Draw3dRect(rectEdge, CColors::Lighten(colRef, 50), CColors::Darken(colRef, 50));
            }

            if (refType == TGitH::REF_TYPE::ANNOTATED_TAG) {
                rt.right += 8;
                const POINT trianglept[3] = {{rt.right - 8, rt.top}, {rt.right, (rt.top + rt.bottom) / 2}, {rt.right - 8, rt.bottom}};
                const HRGN hrgn = ::CreatePolygonRgn(trianglept, 3, ALTERNATE);
                ::FillRgn(hdc, hrgn, brush);
                ::DeleteObject(hrgn);
                ::MoveToEx(hdc, trianglept[0].x - 1, trianglept[0].y, nullptr);
                HPEN pen;
                const HPEN oldpen = static_cast<HPEN>(SelectObject(hdc, pen = ::CreatePen(PS_SOLID, 2, CColors::Lighten(colRef, 50))));
                ::LineTo(hdc, trianglept[1].x - 1, trianglept[1].y - 1);
                ::DeleteObject(pen);
                SelectObject(hdc, pen = ::CreatePen(PS_SOLID, 2, CColors::Darken(colRef, 50)));
                ::LineTo(hdc, trianglept[2].x - 1, trianglept[2].y - 1);
                ::DeleteObject(pen);
                SelectObject(hdc, pen = ::CreatePen(PS_SOLID, 2, colRef));
                ::MoveToEx(hdc, trianglept[0].x - 1, trianglept[2].y - 3, nullptr);
                ::LineTo(hdc, trianglept[0].x - 1, trianglept[0].y);
                ::DeleteObject(pen);
                SelectObject(hdc, oldpen);
            }

            //Draw text inside label
            const bool customColor = (colRef & 0xff) * 30 + ((colRef >> 8) & 0xff) * 59 + ((colRef >> 16) & 0xff) * 11 <= 12800; // check if dark background
            if (!customColor && IsAppThemed()) {
                int txtState = LISS_NORMAL;
                if (rItem.state & LVIS_SELECTED)
                    txtState = LISS_SELECTED;

                DTTOPTS opts = {};
                opts.dwSize = sizeof(opts);
                opts.crText = GetSysColor(COLOR_WINDOWTEXT);
                opts.dwFlags = DTT_TEXTCOLOR;
                DrawThemeTextEx(hTheme, hdc, LVP_LISTITEM, txtState, shortname, -1, textpos | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER, &textRect, &opts);
            } else {
                W_Dc.SetBkMode(TRANSPARENT);
                if (customColor || (rItem.state & LVIS_SELECTED)) {
                    const COLORREF clrNew = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
                    const COLORREF clrOld = ::SetTextColor(hdc, clrNew);
                    ::DrawText(hdc, shortname, shortname.GetLength(), &textRect, textpos | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER);
                    ::SetTextColor(hdc, clrOld);
                } else {
                    const COLORREF clrOld = ::SetTextColor(hdc, CTheme::Instance().IsDarkTheme() ? CTheme::darkTextColor : GetSysColor(COLOR_WINDOWTEXT));
                    ::DrawText(hdc, shortname, shortname.GetLength(), &textRect, textpos | DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER);
                    ::SetTextColor(hdc, clrOld);
                }
            }

            if (singleRemote) {
                COLORREF color = ::GetSysColor(customColor ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT);
                const int bold = data->m_CommitHash == m_HeadHash ? 2 : 1;
                CRect newRect;
                newRect.SetRect(rt.left + 2, rt.top + 4, rt.left + 6, rt.bottom - 4);
                DrawUpstream(hdc, newRect, color, bold);
            }

            if (!refList[i].fullName.IsEmpty())
                m_RefLabelPosMap[refList[i].fullName] = rt;

            rt.left = rt.right + 1;
        }
        if (brush)
            ::DeleteObject(brush);
    }
    rt.right = rect.right;
}


void CGitLogListBase::paintGraphLane(const HDC& hdc,
                                     const int laneHeight,
                                     const Lanes::LaneType type,
                                     const bool rolledUp,
                                     int x1,
                                     const int x2,
                                     const COLORREF& col,
                                     const COLORREF& activeColor,
                                     const int top
) {
    const int h = laneHeight / 2;
    const int m = (x1 + x2) / 2;
    const int r = (x2 - x1) * m_NodeSize / 30;
    const int d = 2 * r;

#define P_CENTER		m , h+top
#define P_CENTER_0		m+r, h+top
#define P_CENTER_90		m,  h-r+top
#define P_CENTER_180	m-r, h+top
#define P_CENTER_270	m,  h+r+top
#define P_0				x2, h+top
#define P_90			m , 0+top-1
#define P_180			x1, h+top
#define P_270			m , 2 * h+top +1
#define R_CENTER		m - r, h - r+top, d, d


#define DELTA_UR_B 2*(x1 - m), 2*h +top
#define DELTA_UR_E 0*16, 90*16 +top  // -,

#define DELTA_DR_B 2*(x1 - m), 2*-h +top
#define DELTA_DR_E 270*16, 90*16 +top  // -'

#define DELTA_UL_B 2*(x2 - m), 2*h +top
#define DELTA_UL_E 90*16, 90*16 +top //  ,-

#define DELTA_DL_B 2*(x2 - m),2*-h +top
#define DELTA_DL_E 180*16, 90*16  //  '-

#define CENTER_UR x1, 2*h, 225
#define CENTER_DR x1, 0  , 135
#define CENTER_UL x2, 2*h, 315
#define CENTER_DL x2, 0  ,  45


    Gdiplus::Graphics graphics(hdc);

    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    // arc
    switch (type) {
    case Lanes::LaneType::JOIN:
    case Lanes::LaneType::JOIN_R:
    case Lanes::LaneType::HEAD:
    case Lanes::LaneType::HEAD_R: {
        const Gdiplus::LinearGradientBrush gradient(
            Gdiplus::Point(x1 - 2, h + top - 2),
            Gdiplus::Point(P_270),
            GetGdiColor(activeColor),
            GetGdiColor(col));


        const Gdiplus::Pen mypen(&gradient, static_cast<Gdiplus::REAL>(m_LineWidth));
        //Gdiplus::Pen mypen(Gdiplus::Color(0,0,0),2);

        //graphics.DrawRectangle(&mypen,x1-(x2-x1)/2,top+h, x2-x1,laneHeight);
        graphics.DrawArc(&mypen, x1 - (x2 - x1) / 2 - 1, top + h - 1, x2 - x1, laneHeight, 270, 90);
        //graphics.DrawLine(&mypen,x1-1,h+top,P_270);

        break;
    }
    case Lanes::LaneType::JOIN_L: {
        const Gdiplus::LinearGradientBrush gradient(
            Gdiplus::Point(P_270),
            Gdiplus::Point(x2 + 1, h + top - 1),
            GetGdiColor(col),
            GetGdiColor(activeColor));


        const Gdiplus::Pen mypen(&gradient, static_cast<Gdiplus::REAL>(m_LineWidth));
        //Gdiplus::Pen mypen(Gdiplus::Color(0,0,0),2);

        //graphics.DrawRectangle(&mypen,x1-(x2-x1)/2,top+h, x2-x1,laneHeight);
        graphics.DrawArc(&mypen, x1 + (x2 - x1) / 2, top + h - 1, x2 - x1, laneHeight, 180, 90);
        //graphics.DrawLine(&mypen,x1-1,h+top,P_270);


        break;
    }
    case Lanes::LaneType::TAIL:
    case Lanes::LaneType::TAIL_R: {
        const Gdiplus::LinearGradientBrush gradient(
            Gdiplus::Point(x1 - 2, h + top - 2),
            Gdiplus::Point(P_90),
            GetGdiColor(activeColor),
            GetGdiColor(col));

        const Gdiplus::Pen mypen(&gradient, static_cast<Gdiplus::REAL>(m_LineWidth));

        graphics.DrawArc(&mypen, x1 - (x2 - x1) / 2 - 1, top - h - 1, x2 - x1, laneHeight, 0, 90);

#if 0
        QConicalGradient gradient(CENTER_DR);
        gradient.setColorAt(0.375, activeCol);
        gradient.setColorAt(0.625, col);
        myPen.setBrush(gradient);
        p->setPen(myPen);
        p->drawArc(P_CENTER, DELTA_DR);
#endif
        break;
    }
    default:
        break;
    }


    //static QPen myPen(Qt::black, 2); // fast path here
    CPen pen;
    pen.CreatePen(PS_SOLID, 2, col);
    //myPen.setColor(col);
    const HPEN oldpen = static_cast<HPEN>(::SelectObject(hdc, pen));

    Gdiplus::Pen myPen(GetGdiColor(col), static_cast<Gdiplus::REAL>(m_LineWidth));

    graphics.SetSmoothingMode(Gdiplus::SmoothingModeNone);

    //p->setPen(myPen);

    // vertical line
    switch (type) {
    case Lanes::LaneType::ACTIVE:
    case Lanes::LaneType::MERGE_FORK:
    case Lanes::LaneType::MERGE_FORK_R:
    case Lanes::LaneType::MERGE_FORK_L:
        if (rolledUp) {
            graphics.DrawLine(&myPen, P_90, P_CENTER_90);
            graphics.DrawLine(&myPen, P_CENTER_270, P_270);
            break;
        }
        [[fallthrough]];
    case Lanes::LaneType::NOT_ACTIVE:
    case Lanes::LaneType::JOIN:
    case Lanes::LaneType::JOIN_R:
    case Lanes::LaneType::JOIN_L:
    case Lanes::LaneType::CROSS:
        //DrawLine(hdc,P_90,P_270);
        graphics.DrawLine(&myPen,P_90,P_270);
        //p->drawLine(P_90, P_270);
        break;
    case Lanes::LaneType::BRANCH:
        if (rolledUp) {
            graphics.DrawLine(&myPen, P_CENTER_270, P_270);
            break;
        }
        [[fallthrough]];
    case Lanes::LaneType::HEAD_L:
        //DrawLine(hdc,P_CENTER,P_270);
        graphics.DrawLine(&myPen,P_CENTER,P_270);
        //p->drawLine(P_CENTER, P_270);
        break;
    case Lanes::LaneType::INITIAL:
    case Lanes::LaneType::MERGE_FORK_L_INITIAL:
    case Lanes::LaneType::BOUNDARY:
    case Lanes::LaneType::BOUNDARY_C:
    case Lanes::LaneType::BOUNDARY_R:
    case Lanes::LaneType::BOUNDARY_L:
        if (rolledUp) {
            graphics.DrawLine(&myPen, P_90, P_CENTER_90);
            break;
        }
        [[fallthrough]];
    case Lanes::LaneType::TAIL_L:
        //DrawLine(hdc,P_90, P_CENTER);
        graphics.DrawLine(&myPen,P_90,P_CENTER);
        //p->drawLine(P_90, P_CENTER);
        break;
    default:
        break;
    }

    myPen.SetColor(GetGdiColor(activeColor));

    // horizontal line
    switch (type) {
    case Lanes::LaneType::MERGE_FORK:
    case Lanes::LaneType::BOUNDARY_C:
        if (rolledUp) {
            graphics.DrawLine(&myPen, P_180, P_CENTER_180);
            graphics.DrawLine(&myPen, P_CENTER_0, P_0);
            break;
        }
        [[fallthrough]];
    case Lanes::LaneType::JOIN:
    case Lanes::LaneType::HEAD:
    case Lanes::LaneType::TAIL:
    case Lanes::LaneType::CROSS:
    case Lanes::LaneType::CROSS_EMPTY:
        //DrawLine(hdc,P_180,P_0);
        graphics.DrawLine(&myPen,P_180,P_0);
        //p->drawLine(P_180, P_0);
        break;
    case Lanes::LaneType::MERGE_FORK_R:
    case Lanes::LaneType::BOUNDARY_R:
        //DrawLine(hdc,P_180,P_CENTER);
        if (rolledUp)
            graphics.DrawLine(&myPen, P_180, P_CENTER_180);
        else
            graphics.DrawLine(&myPen, P_180, P_CENTER);
        //p->drawLine(P_180, P_CENTER);
        break;
    case Lanes::LaneType::MERGE_FORK_L:
    case Lanes::LaneType::MERGE_FORK_L_INITIAL:
    case Lanes::LaneType::BOUNDARY_L:
        if (rolledUp) {
            graphics.DrawLine(&myPen, P_CENTER_0, P_0);
            break;
        }
        [[fallthrough]];
    case Lanes::LaneType::HEAD_L:
    case Lanes::LaneType::TAIL_L:
        //DrawLine(hdc,P_CENTER,P_0);
        graphics.DrawLine(&myPen,P_CENTER,P_0);
        //p->drawLine(P_CENTER, P_0);
        break;
    default:
        break;
    }

    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    CBrush brush;
    brush.CreateSolidBrush(col);
    const HBRUSH oldbrush = static_cast<HBRUSH>(::SelectObject(hdc, brush));

    const Gdiplus::SolidBrush myBrush(GetGdiColor(col));
    const Gdiplus::Pen myPen1(GetGdiColor(col), 1);
    // center symbol, e.g. rect or ellipse
    switch (type) {
    case Lanes::LaneType::ACTIVE:
    case Lanes::LaneType::INITIAL:
    case Lanes::LaneType::BRANCH:

        //p->setPen(Qt::NoPen);
        //p->setBrush(col);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        if (rolledUp)
            graphics.DrawEllipse(&myPen1, R_CENTER);
        else
            graphics.FillEllipse(&myBrush, R_CENTER);
        //p->drawEllipse(R_CENTER);
        break;
    case Lanes::LaneType::MERGE_FORK:
    case Lanes::LaneType::MERGE_FORK_R:
    case Lanes::LaneType::MERGE_FORK_L:
    case Lanes::LaneType::MERGE_FORK_L_INITIAL:
        //p->setPen(Qt::NoPen);
        //p->setBrush(col);
        //p->drawRect(R_CENTER);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeNone);
        if (rolledUp)
            graphics.DrawRectangle(&myPen1, R_CENTER);
        else
            graphics.FillRectangle(&myBrush, R_CENTER);
        break;
    case Lanes::LaneType::UNAPPLIED:
        // Red minus sign
        //p->setPen(Qt::NoPen);
        //p->setBrush(Qt::red);
        //p->drawRect(m - r, h - 1, d, 2);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeNone);
        graphics.FillRectangle(&myBrush, m - r, h - 1, d, 2);
        break;
    case Lanes::LaneType::APPLIED:
        // Green plus sign
        //p->setPen(Qt::NoPen);
        //p->setBrush(DARK_GREEN);
        //p->drawRect(m - r, h - 1, d, 2);
        //p->drawRect(m - 1, h - r, 2, d);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeNone);
        graphics.FillRectangle(&myBrush, m - r, h - 1, d, 2);
        graphics.FillRectangle(&myBrush, m - 1, h - r, 2, d);
        break;
    case Lanes::LaneType::BOUNDARY:
        //p->setBrush(back);
        //p->drawEllipse(R_CENTER);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.DrawEllipse(&myPen, R_CENTER);
        break;
    case Lanes::LaneType::BOUNDARY_C:
    case Lanes::LaneType::BOUNDARY_R:
    case Lanes::LaneType::BOUNDARY_L:
        //p->setBrush(back);
        //p->drawRect(R_CENTER);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeNone);
        if (rolledUp)
            graphics.DrawRectangle(&myPen1, R_CENTER);
        else
            graphics.FillRectangle(&myBrush, R_CENTER);
        break;
    default:
        break;
    }

    ::SelectObject(hdc, oldpen);
    ::SelectObject(hdc, oldbrush);
#undef P_CENTER
#undef P_CENTER_0
#undef P_CENTER_90
#undef P_CENTER_180
#undef P_CENTER_270
#undef P_0
#undef P_90
#undef P_180
#undef P_270
#undef R_CENTER
}


void CGitLogListBase::DrawGraph(const HDC& hdc, CRect& rect, const INT_PTR index) {
    // TODO: unfinished
    //	return;
    GitRevLoglist* data = m_arShownList.SafeGetAt(index);
    if (data->m_CommitHash.IsEmpty())
        return;

    CRect rt = rect;
    LVITEM rItem = {};
    rItem.mask = LVIF_STATE;
    rItem.iItem = static_cast<int>(index);
    rItem.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    GetItem(&rItem);

    //	p->translate(QPoint(opt.rect.left(), opt.rect.top()));

    if (data->m_Lanes.empty())
        m_logEntries.setLane(data->m_CommitHash, m_ShowMask & TGitH::LOG_INFO_FIRST_PARENT);

    std::vector<Lanes::LaneType>& lanes = data->m_Lanes;
    const size_t laneNum = lanes.size();
    UINT activeLane = 0;
    for (UINT i = 0; i < laneNum; ++i)
        if (Lanes::isMerge(lanes[i])) {
            activeLane = i;
            break;
        }

    int x2 = 0;
    const int maxWidth = rect.Width();
    const int lw = 3 * rect.Height() / 4; // laneWidth()

    const COLORREF activeColor = CTheme::Instance().GetThemeColor(g_Colors.GetColor((CColors::Colors)(CColors::BranchLine1 + (activeLane % Lanes::COLORS_NUM))),
                                                                  true);

    for (unsigned int i = 0; i < laneNum && x2 < maxWidth; ++i) {
        const int x1 = x2;
        x2 += lw;

        const Lanes::LaneType ln = lanes[i];
        if (ln == Lanes::LaneType::EMPTY)
            continue;

        COLORREF color = i == activeLane
                             ? activeColor
                             : CTheme::Instance().GetThemeColor(g_Colors.GetColor((CColors::Colors)(CColors::BranchLine1 + (i % Lanes::COLORS_NUM))), true);
        paintGraphLane(hdc, rect.Height(), ln, data->m_RolledUp, x1 + rect.left, x2 + rect.left, color, activeColor, rect.top);
    }

#if 0
    for (UINT i = 0; i < laneNum && x2 < maxWidth; ++i) {
        int x1 = x2;
        x2 += lw;

        int ln = lanes[i];
        if (ln == Lanes::EMPTY)
            continue;

        UINT col = (Lanes::isHead(ln) || Lanes::isTail(ln) || Lanes::isJoin(ln)
                       || ln == Lanes::CROSS_EMPTY)
                       ? activeLane
                       : i;

        if (ln == Lanes::CROSS) {
            paintGraphLane(hdc, rect.Height(), Lanes::NOT_ACTIVE, x1, x2, m_LineColors[col % Lanes::COLORS_NUM], rect.top);
            paintGraphLane(hdc, rect.Height(), Lanes::CROSS, x1, x2, m_LineColors[activeLane % Lanes::COLORS_NUM], rect.top);
        } else
            paintGraphLane(hdc, rect.Height(), ln, x1, x2, m_LineColors[col % Lanes::COLORS_NUM], rect.top);
    }
#endif
}


void CGitLogListBase::OnNMCustomdrawLoglist(NMHDR* pNMHDR, LRESULT* pResult) {
    NMLVCUSTOMDRAW* pLVCD = reinterpret_cast<NMLVCUSTOMDRAW*>(pNMHDR);
    // Take the default processing unless we set this to something else below.
    *pResult = CDRF_DODEFAULT;

    if (m_bNoDispUpdates)
        return;

    switch (pLVCD->nmcd.dwDrawStage) {
    case CDDS_PREPAINT: {
        *pResult = CDRF_NOTIFYITEMDRAW;
        return;
    }
    break;
    case CDDS_ITEMPREPAINT: {
        // This is the prepaint stage for an item. Here's where we set the
        // item's text color.

        // Tell Windows to send draw notifications for each subitem.
        *pResult = CDRF_NOTIFYSUBITEMDRAW;

        COLORREF crText = CTheme::Instance().IsDarkTheme() ? CTheme::darkTextColor : GetSysColor(COLOR_WINDOWTEXT);

        if (m_arShownList.size() > pLVCD->nmcd.dwItemSpec) {
            GitRevLoglist* data = m_arShownList.SafeGetAt(pLVCD->nmcd.dwItemSpec);
            if (data) {
                HGDIOBJ hGdiObj = nullptr;
                const int action = data->GetRebaseAction();
                if (action & (LOGACTIONS_REBASE_DONE | LOGACTIONS_REBASE_SKIP))
                    crText = RGB(128, 128, 128);

                if (action & LOGACTIONS_REBASE_SQUASH)
                    pLVCD->clrTextBk = RGB(156, 156, 156);
                else if (action & LOGACTIONS_REBASE_EDIT)
                    pLVCD->clrTextBk = CTheme::Instance().GetThemeColor(RGB(200, 200, 128));
                else
                    pLVCD->clrTextBk = CTheme::Instance().IsDarkTheme() ? CTheme::darkBkColor : GetSysColor(COLOR_WINDOW);

                if (action & LOGACTIONS_REBASE_CURRENT)
                    hGdiObj = m_boldFont.GetSafeHandle();

                const BOOL isHeadHash = data->m_CommitHash == m_HeadHash && m_bNoHightlightHead == FALSE;
                const BOOL isHighlight = data->m_CommitHash == m_highlight && !m_highlight.IsEmpty();
                if (isHeadHash && isHighlight)
                    hGdiObj = m_boldItalicsFont.GetSafeHandle();
                else if (isHeadHash)
                    hGdiObj = m_boldFont.GetSafeHandle();
                else if (isHighlight)
                    hGdiObj = m_FontItalics.GetSafeHandle();

                if (hGdiObj) {
                    SelectObject(pLVCD->nmcd.hdc, hGdiObj);
                    *pResult = CDRF_NOTIFYSUBITEMDRAW | CDRF_NEWFONT;
                }

                //					if ((data->childStackDepth)||(m_mergedRevs.find(data->Rev) != m_mergedRevs.end()))
                //						crText = GetSysColor(COLOR_GRAYTEXT);

                if (data->m_CommitHash.IsEmpty()) {
                    //crText = GetSysColor(RGB(200,200,0));
                    //SelectObject(pLVCD->nmcd.hdc, m_boldFont);
                    // We changed the font, so we're returning CDRF_NEWFONT. This
                    // tells the control to recalculate the extent of the text.
                    *pResult = CDRF_NOTIFYSUBITEMDRAW | CDRF_NEWFONT;
                }
            }
        }
        // Store the color back in the NMLVCUSTOMDRAW struct.
        pLVCD->clrText = crText;
        return;
    }
    break;

    case CDDS_ITEMPREPAINT | CDDS_ITEM | CDDS_SUBITEM: {
        auto gui_status = LOGFILTER_NONE;
        switch (pLVCD->iSubItem) {
        case LOGLIST_GRAPH: {
            if ((m_ShowFilter & FILTERSHOW_MERGEPOINTS) && !m_LogFilter.Snapshot().IsFilterActive()) {
                if (m_arShownList.size() > pLVCD->nmcd.dwItemSpec && !this->m_IsRebaseReplaceGraph) {
                    CRect rect;
                    GetSubItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), pLVCD->iSubItem, LVIR_LABEL, rect);

                    //TRACE(L"A Graphic left %d right %d\r\n", rect.left, rect.right);
                    FillBackGround(pLVCD->nmcd.hdc, pLVCD->nmcd.dwItemSpec, rect);

                    GitRevLoglist* data = m_arShownList.SafeGetAt(pLVCD->nmcd.dwItemSpec);
                    if (!data->m_CommitHash.IsEmpty())
                        DrawGraph(pLVCD->nmcd.hdc, rect, pLVCD->nmcd.dwItemSpec);

                    *pResult = CDRF_SKIPDEFAULT;
                    return;
                }
            }
            break;
        }

        case LOGLIST_MESSAGE: {
            // If the top index of list is changed, the position map of reference label is outdated.
            if (m_OldTopIndex != GetTopIndex()) {
                m_OldTopIndex = GetTopIndex();
                m_RefLabelPosMap.clear();
            }

            if (m_arShownList.size() > pLVCD->nmcd.dwItemSpec) {
                GitRevLoglist* data = m_arShownList.SafeGetAt(pLVCD->nmcd.dwItemSpec);

                auto hashMapSharedPtr{m_HashMap.load()};
                const auto& hashMap = *hashMapSharedPtr;
                if ((hashMap.find(data->m_CommitHash) != hashMap.cend() || m_submoduleInfo.AnyMatches(data->m_CommitHash)) && !(data->GetRebaseAction() &
                    LOGACTIONS_REBASE_DONE)) {
                    CRect rect;
                    GetSubItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), pLVCD->iSubItem, LVIR_BOUNDS, rect);

                    FillBackGround(pLVCD->nmcd.hdc, pLVCD->nmcd.dwItemSpec, rect);

                    std::vector<REFLABEL> refsToShow;
                    std::vector<std::wstring> remoteTrackingList;
                    std::vector<std::wstring>::const_iterator refListIt;
                    std::vector<std::wstring>::const_iterator refListItEnd;
                    auto commitRefsIt = hashMap.find(data->m_CommitHash);
                    if (commitRefsIt != hashMap.cend()) {
                        refListIt = (*commitRefsIt).second.cbegin();
                        refListItEnd = (*commitRefsIt).second.cend();
                    }
                    for (; refListIt != refListItEnd; ++refListIt) {
                        REFLABEL refLabel;
                        refLabel.color = RGB(255, 255, 255);
                        refLabel.singleRemote = false;
                        refLabel.hasTracking = false;
                        refLabel.sameName = false;
                        refLabel.name = TGitH::GetShortName(refListIt->c_str(), &refLabel.refType);
                        refLabel.fullName = refListIt->c_str();

                        switch (refLabel.refType) {
                        case TGitH::REF_TYPE::LOCAL_BRANCH: {
                            if (!(m_ShowRefMask & LOGLIST_SHOWLOCALBRANCHES))
                                continue;
                            if (refLabel.name == m_CurrentBranch)
                                refLabel.color = CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::CurrentBranch), true);
                            else
                                refLabel.color = CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::LocalBranch), true);

                            const auto& trackingEntry = GetTrackingBranch(refLabel.name);
                            CString pullRemote = trackingEntry.first;
                            CString pullBranch = trackingEntry.second;
                            if (!pullRemote.IsEmpty() && !pullBranch.IsEmpty()) {
                                CString defaultUpstream;
                                defaultUpstream.Format(L"refs/remotes/%s/%s", pullRemote, pullBranch);
                                refLabel.hasTracking = true;
                                if (m_ShowRefMask & LOGLIST_SHOWREMOTEBRANCHES) {
                                    bool found = false;
                                    for (auto it2 = refListIt + 1; it2 != refListItEnd; ++it2) {
                                        if (*it2 == str::StringView(defaultUpstream)) {
                                            found = true;
                                            break;
                                        }
                                    }

                                    if (found) {
                                        const bool sameName = pullBranch == refLabel.name;
                                        refsToShow.push_back(refLabel);
                                        TGitH::GetShortName(defaultUpstream, refLabel.name, L"refs/remotes/");
                                        refLabel.color = CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::RemoteBranch), true);
                                        if (m_bSymbolizeRefNames) {
                                            if (!m_SingleRemote.IsEmpty() && m_SingleRemote == pullRemote) {
                                                refLabel.simplifiedName = L'/';
                                                if (sameName)
                                                    refLabel.simplifiedName += L'≡';
                                                else
                                                    refLabel.simplifiedName += pullBranch;
                                                refLabel.singleRemote = true;
                                            } else if (sameName)
                                                refLabel.simplifiedName = pullRemote + L"/≡";
                                            refLabel.sameName = sameName;
                                        }
                                        refLabel.fullName = defaultUpstream;
                                        refsToShow.push_back(refLabel);
                                        remoteTrackingList.push_back(std::wstring(defaultUpstream));
                                        continue;
                                    }
                                }
                            }
                            break;
                        }
                        case TGitH::REF_TYPE::REMOTE_BRANCH: {
                            if (!(m_ShowRefMask & LOGLIST_SHOWREMOTEBRANCHES))
                                continue;
                            bool found = false;
                            for (size_t j = 0; j < remoteTrackingList.size(); ++j) {
                                if (remoteTrackingList[j] == *refListIt) {
                                    found = true;
                                    break;
                                }
                            }
                            if (found)
                                continue;

                            refLabel.color = CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::RemoteBranch), true);
                            if (m_bSymbolizeRefNames) {
                                if (!m_SingleRemote.IsEmpty() && StringUtils::StartsWith(refLabel.name, m_SingleRemote + L"/")) {
                                    refLabel.simplifiedName = L'/' + refLabel.name.Mid(m_SingleRemote.GetLength() + 1);
                                    refLabel.singleRemote = true;
                                }
                            }
                            break;
                        }
                        case TGitH::REF_TYPE::ANNOTATED_TAG:
                            [[fallthrough]];
                        case TGitH::REF_TYPE::TAG:
                            if (!(m_ShowRefMask & LOGLIST_SHOWTAGS))
                                continue;
                            refLabel.color = CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::Tag), true);
                            break;

                        case TGitH::REF_TYPE::STASH:
                            if (!(m_ShowRefMask & LOGLIST_SHOWSTASH))
                                continue;
                            refLabel.color = CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::Stash), true);
                            break;

                        case TGitH::REF_TYPE::BISECT_GOOD:
                            [[fallthrough]];
                        case TGitH::REF_TYPE::BISECT_BAD:
                            [[fallthrough]];
                        case TGitH::REF_TYPE::BISECT_SKIP:
                            if (!(m_ShowRefMask & LOGLIST_SHOWBISECT))
                                continue;
                            refLabel.color = CTheme::Instance().GetThemeColor(
                                (refLabel.refType == TGitH::REF_TYPE::BISECT_GOOD)
                                    ? g_Colors.GetColor(CColors::BisectGood)
                                    : ((refLabel.refType == TGitH::REF_TYPE::BISECT_SKIP)
                                           ? g_Colors.GetColor(CColors::BisectSkip)
                                           : g_Colors.GetColor(CColors::BisectBad)),
                                true);
                            break;

                        case TGitH::REF_TYPE::NOTES:
                            if (!(m_ShowRefMask & LOGLIST_SHOWOTHERREFS))
                                continue;
                            refLabel.color = CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::NoteNode), true);
                            break;

                        default:
                            if (!(m_ShowRefMask & LOGLIST_SHOWOTHERREFS))
                                continue;
                            refLabel.color = CTheme::Instance().GetThemeColor(g_Colors.GetColor(CColors::OtherRef), true);
                            break;
                        }
                        refsToShow.push_back(refLabel);
                    }

                    const auto fnAddSuperProjectHash = [&](const CGitHash& hash, const CString& label) {
                        if (hash.IsEmpty() || data->m_CommitHash != hash)
                            return;

                        REFLABEL refLabel;
                        refLabel.color = CTheme::Instance().GetThemeColor(RGB(246, 153, 253), true);
                        refLabel.singleRemote = false;
                        refLabel.hasTracking = false;
                        refLabel.sameName = false;
                        refLabel.name = label;
                        refsToShow.push_back(refLabel);
                    };
                    fnAddSuperProjectHash(m_submoduleInfo.superProjectHash, L"super-project-pointer");
                    fnAddSuperProjectHash(m_submoduleInfo.mergeconflictMineHash, m_submoduleInfo.mineLabel);
                    fnAddSuperProjectHash(m_submoduleInfo.mergeconflictTheirsHash, m_submoduleInfo.theirsLabel);

                    if (refsToShow.empty()) {
                        *pResult = CDRF_DODEFAULT;
                        return;
                    }

                    DrawTagBranchMessage(pLVCD, rect, pLVCD->nmcd.dwItemSpec, refsToShow);

                    *pResult = CDRF_SKIPDEFAULT;
                    return;
                } else if (DrawListItemWithMatchesIfEnabled(LOGFILTER_SUBJECT | LOGFILTER_MESSAGES, pLVCD, pResult)) { //from here
                    return;
                }
            }
            break;
        }

        case LOGLIST_ACTION: {
            if (m_IsIDReplaceAction || !m_ColumnManager.IsVisible(LOGLIST_ACTION)) {
                *pResult = CDRF_DODEFAULT;
                return;
            }
            *pResult = CDRF_DODEFAULT;

            if (m_arShownList.size() <= pLVCD->nmcd.dwItemSpec)
                return;

            m_nCacheTopIndex = GetTopIndex();

            int nIcons = 0;
            const int iconwidth = ::GetSystemMetrics(SM_CXSMICON);
            const int iconheight = ::GetSystemMetrics(SM_CYSMICON);

            CRect rect;
            GetSubItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), pLVCD->iSubItem, LVIR_BOUNDS, rect);
            //TRACE(L"Action left %d right %d\r\n", rect.left, rect.right);
            // Get the selected state of the
            // item being drawn.

            CMemDC myDC(*CDC::FromHandle(pLVCD->nmcd.hdc), rect);
            BitBlt(myDC.GetDC(), rect.left, rect.top, rect.Width(), rect.Height(), pLVCD->nmcd.hdc, rect.left, rect.top, SRCCOPY);

            // Fill the background if necessary
            FillBackGround(myDC.GetDC(), pLVCD->nmcd.dwItemSpec, rect);

            // Get the log entry
            GitRevLoglist* pLogEntry = m_arShownList.SafeGetAt(pLVCD->nmcd.dwItemSpec);

            // Draw the icon(s) into the compatible DC
            auto iconItemBorder = CDPIAware::Instance().ScaleX(GetSafeHwnd(), ICONITEMBORDER);
            auto* ico = HICON{};
            if (!pLogEntry->m_IsDiffFiles) {
                ico = m_hFetchIcon;
            } else if (pLogEntry->m_IsDiffFiles == 2) {
                ico = m_hErrorIcon;
            }
            if (ico) {
                ::DrawIconEx(myDC.GetDC(), rect.left + iconItemBorder, rect.top, ico, iconwidth, iconheight, 0, nullptr, DI_NORMAL);
                *pResult = CDRF_SKIPDEFAULT;
                return;
            }

            const auto action = pLogEntry->GetAction(this);
            if (action & TGitPath::Actions::LOGACTIONS_MODIFIED)
                ::DrawIconEx(myDC.GetDC(), rect.left + iconItemBorder, rect.top, m_hModifiedIcon, iconwidth, iconheight, 0, nullptr, DI_NORMAL);
            ++nIcons;

            const auto x_left = rect.left + (nIcons * iconwidth) + iconItemBorder;
            if (action & (TGitPath::Actions::LOGACTIONS_ADDED | TGitPath::Actions::LOGACTIONS_COPY))
                ::DrawIconEx(myDC.GetDC(), x_left, rect.top, m_hAddedIcon, iconwidth, iconheight, 0, nullptr, DI_NORMAL);
            ++nIcons;

            if (action & TGitPath::Actions::LOGACTIONS_DELETED)
                ::DrawIconEx(myDC.GetDC(), x_left, rect.top, m_hDeletedIcon, iconwidth, iconheight, 0, nullptr, DI_NORMAL);
            ++nIcons;

            if (action & TGitPath::Actions::LOGACTIONS_REPLACED)
                ::DrawIconEx(myDC.GetDC(), x_left, rect.top, m_hReplacedIcon, iconwidth, iconheight, 0, nullptr, DI_NORMAL);
            ++nIcons;

            if (action & TGitPath::Actions::LOGACTIONS_UNMERGED)
                ::DrawIconEx(myDC.GetDC(), x_left, rect.top, m_hConflictedIcon, iconwidth, iconheight, 0, nullptr, DI_NORMAL);
            ++nIcons;

            *pResult = CDRF_SKIPDEFAULT;
            return;
        }

        case LOGLIST_HASH: {
            if (DrawListItemWithMatchesIfEnabled(LOGFILTER_REVS, pLVCD, pResult))
                return;
            break;
        }

        case LOGLIST_AUTHOR:
        case LOGLIST_COMMIT_NAME:
            gui_status = LOGFILTER_AUTHORS;
            break;

        case LOGLIST_EMAIL:
        case LOGLIST_COMMIT_EMAIL:
            gui_status = LOGFILTER_EMAILS;
            break;

        case LOGLIST_BUG:
            gui_status = LOGFILTER_EMAILS;
            break;

        default:
            break;
        }

        if (gui_status && DrawListItemWithMatchesIfEnabled(gui_status, pLVCD, pResult))
            return;

    }
    break;
    }
    *pResult = CDRF_DODEFAULT;
}


CString CGitLogListBase::MessageDisplayStr(const GitRev* pLogEntry) {
    if (!m_bFullCommitMessageOnLogLine || pLogEntry->GetBody().IsEmpty())
        return pLogEntry->GetSubject();

    CString txt(pLogEntry->GetSubject());
    txt += L' ';
    txt += pLogEntry->GetBody();

    // Deal with CRLF
    txt.Replace(L'\n', L' ');
    txt.Replace(L'\r', L' ');

    return txt;
}


// CGitLogListBase message handlers

void CGitLogListBase::OnLvnGetdispinfoLoglist(NMHDR* pNMHDR, LRESULT* pResult) {
    NMLVDISPINFO* pDispInfo = reinterpret_cast<NMLVDISPINFO*>(pNMHDR);

    // Create a pointer to the item
    LV_ITEM* pItem = &pDispInfo->item;

    // Do the list need text information?
    if (!(pItem->mask & LVIF_TEXT))
        return;

    // By default, clear text buffer.
    lstrcpyn(pItem->pszText, L"", pItem->cchTextMax - 1);

    const bool bOutOfRange = pItem->iItem >= static_cast<int>(m_arShownList.size());

    *pResult = 0;
    if (m_bNoDispUpdates || bOutOfRange)
        return;

    // Which item number?
    GitRevLoglist* pLogEntry = m_arShownList.SafeGetAt(pItem->iItem);

    CString temp;
    if (m_IsOldFirst)
        temp.Format(L"%d", pItem->iItem + 1);
    else
        temp.Format(L"%zu", m_arShownList.size() - pItem->iItem);

    if (!pLogEntry)
        return;

    // Which column?
    switch (pItem->iSubItem) {
    case LOGLIST_GRAPH: //Graphic
        break;
    case LOGLIST_REBASE:
        if (m_IsRebaseReplaceGraph)
            lstrcpyn(pItem->pszText, GetRebaseActionName(pLogEntry->GetRebaseAction() & LOGACTIONS_REBASE_MODE_MASK), pItem->cchTextMax - 1);
        break;
    case LOGLIST_ACTION: //action -- no text in the column
        break;
    case LOGLIST_HASH:
        lstrcpyn(pItem->pszText, pLogEntry->m_CommitHash.ToString().c_str(), pItem->cchTextMax - 1);
        break;
    case LOGLIST_ID:
        if (this->m_IsIDReplaceAction)
            lstrcpyn(pItem->pszText, temp, pItem->cchTextMax - 1);
        break;
    case LOGLIST_MESSAGE: //Message
        lstrcpyn(pItem->pszText, MessageDisplayStr(pLogEntry), pItem->cchTextMax - 1);
        break;
    case LOGLIST_AUTHOR: //Author
        lstrcpyn(pItem->pszText, pLogEntry->GetAuthorName(), pItem->cchTextMax - 1);
        break;
    case LOGLIST_DATE: //Date
        if (!pLogEntry->m_CommitHash.IsEmpty())
            lstrcpyn(pItem->pszText,
                     CLoglistUtils::FormatDateAndTime(pLogEntry->GetAuthorDate(), m_DateFormat, true, m_bRelativeTimes),
                     pItem->cchTextMax - 1);
        break;

    case LOGLIST_EMAIL:
        lstrcpyn(pItem->pszText, pLogEntry->GetAuthorEmail(), pItem->cchTextMax - 1);
        break;

    case LOGLIST_COMMIT_NAME: //Commit
        lstrcpyn(pItem->pszText, pLogEntry->GetCommitterName(), pItem->cchTextMax - 1);
        break;

    case LOGLIST_COMMIT_EMAIL: //Commit Email
        lstrcpyn(pItem->pszText, pLogEntry->GetCommitterEmail(), pItem->cchTextMax - 1);
        break;

    case LOGLIST_COMMIT_DATE: //Commit Date
        if (!pLogEntry->m_CommitHash.IsEmpty())
            lstrcpyn(pItem->pszText,
                     CLoglistUtils::FormatDateAndTime(pLogEntry->GetCommitterDate(), m_DateFormat, true, m_bRelativeTimes),
                     pItem->cchTextMax - 1);
        break;
    case LOGLIST_BUG: //Bug ID
        lstrcpyn(pItem->pszText, this->m_ProjectProperties.FindBugID(pLogEntry->GetSubjectBody()), pItem->cchTextMax - 1);
        break;
    default:
        ASSERT(false);
    }
}


bool CGitLogListBase::IsOnStash(const int index) {
    const GitRevLoglist* rev = this->m_arShownList.SafeGetAt(index);
    if (IsStash(rev))
        return true;
    if (index > 0) {
        const GitRevLoglist* preRev = m_arShownList.SafeGetAt(index - 1);
        if (IsStash(preRev))
            return preRev->m_ParentHash.size() == 2 && preRev->m_ParentHash[1] == rev->m_CommitHash;
    }
    return false;
}


bool CGitLogListBase::IsStash(const GitRev* pSelLogEntry) {
    const auto hashMap{this->m_HashMap.load()};
    const auto refList = hashMap.get()->find(pSelLogEntry->m_CommitHash);
    if (refList == hashMap.get()->cend())
        return false;
    return any_of((*refList).second, [](const auto& ref) { return ref == L"refs/stash"; });
}


bool CGitLogListBase::IsBisect(const GitRev* pSelLogEntry) {
    const auto hashMap{m_HashMap.load()};
    const auto refList = hashMap->find(pSelLogEntry->m_CommitHash);
    if (refList == hashMap->cend())
        return false;
    return any_of((*refList).second, [](const auto& ref) { return ref.starts_with(L"refs/bisect/"); });
}


void CGitLogListBase::GetParentHashes(GitRev* pRev, GIT_REV_LIST& parentHash) {
    if (pRev->m_ParentHash.empty() && !pRev->m_CommitHash.IsEmpty()) {
        if (pRev->GetParentFromHash(pRev->m_CommitHash))
            MessageBox(pRev->GetLastErr(), L"TortoiseGit", MB_ICONERROR);
    }
    parentHash = pRev->m_ParentHash;
}


void CGitLogListBase::OnContextMenu(CWnd* pWnd, CPoint point) {
    __super::OnContextMenu(pWnd, point);

    if (pWnd != this)
        return;

    const int selIndex = GetSelectionMark();
    if (selIndex < 0)
        return; // nothing selected, nothing to do with a context menu

    // if the context menu is invoked through the keyboard, we have to use
    // a calculated position on where to anchor the menu on
    if ((point.x == -1) && (point.y == -1)) {
        CRect rect;
        GetItemRect(selIndex, &rect, LVIR_LABEL);
        ClientToScreen(&rect);
        point = rect.CenterPoint();
    }
    m_nSearchIndex = selIndex;

    const bool showExtendedMenu = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

    POSITION pos = GetFirstSelectedItemPosition();
    const int FirstSelect = GetNextSelectedItem(pos);
    if (FirstSelect < 0)
        return;

    GitRevLoglist* pSelLogEntry = m_arShownList.SafeGetAt(FirstSelect);
    if (pSelLogEntry == nullptr)
        return;

    int LastSelect = -1;
    UINT selectedCount = 1;
    while (pos) {
        LastSelect = GetNextSelectedItem(pos);
        ++selectedCount;
    }

    ASSERT(GetSelectedCount() == selectedCount);

    //entry is selected, now show the popup menu
    CIconMenu popup;
    CIconMenu subbranchmenu, submenu, gnudiffmenu, diffmenu, blamemenu, revertmenu;

    if (popup.CreatePopupMenu()) {
        CGitHash headHash;
        if (g_Git.GetHash(headHash, L"HEAD")) {
            MessageBox(g_Git.GetGitLastErr(L"Could not get HEAD hash."), L"TortoiseGit", MB_ICONERROR);
            return;
        }
        auto hashMapSharedPtr{m_HashMap.load()};
        const auto& hashMap = *hashMapSharedPtr;
        const bool isHeadCommit = (pSelLogEntry->m_CommitHash == headHash);
        CString currentBranch = L"refs/heads/" + g_Git.GetCurrentBranch();
        CTGitPath workingTree(GitCall::m_CurrentDirStorage);
        const bool isMergeActive = workingTree.IsMergeActive();
        const bool isBisectActive = workingTree.IsBisectActive();
        const bool isStash = IsOnStash(FirstSelect);
        GIT_REV_LIST parentHash;
        GetParentHashes(pSelLogEntry, parentHash);
        std::vector<std::wstring> parentInfo;
        for (size_t i = 0; i < parentHash.size(); ++i) {
            CString str;
            str.Format(IDS_PARENT, i + 1);
            GitRev rev;
            if (rev.GetCommit(parentHash[i].ToString()) == 0) {
                CString commitTitle = rev.GetSubject();
                if (commitTitle.GetLength() > 20) {
                    commitTitle.Truncate(20);
                    commitTitle += L"...";
                }
                str.AppendFormat(L": \"%s\" (%s)", StringUtils::EscapeAccellerators(commitTitle), (parentHash[i].ToString(g_Git.GetShortHASHLength())).c_str());
            } else
                str.AppendFormat(L" (%s)", (parentHash[i].ToString(g_Git.GetShortHASHLength())).c_str());
            parentInfo.push_back(std::wstring(str));
        }

        if (m_ContextMenuMask & GetContextMenuBit(ID_REBASE_PICK) &&
            !(pSelLogEntry->GetRebaseAction() & (LOGACTIONS_REBASE_CURRENT | LOGACTIONS_REBASE_DONE)))
            popup.AppendMenuIcon(ID_REBASE_PICK, IDS_REBASE_PICK, IDI_PICK);

        if (m_ContextMenuMask & GetContextMenuBit(ID_REBASE_SQUASH) &&
            !(pSelLogEntry->GetRebaseAction() & (LOGACTIONS_REBASE_CURRENT | LOGACTIONS_REBASE_DONE)) && FirstSelect != GetItemCount() - 1 && LastSelect !=
            GetItemCount() - 1 && (m_bIsCherryPick || pSelLogEntry->ParentsCount() == 1))
            popup.AppendMenuIcon(ID_REBASE_SQUASH, IDS_REBASE_SQUASH, IDI_SQUASH);

        if (m_ContextMenuMask & GetContextMenuBit(ID_REBASE_EDIT) &&
            !(pSelLogEntry->GetRebaseAction() & (LOGACTIONS_REBASE_CURRENT | LOGACTIONS_REBASE_DONE)))
            popup.AppendMenuIcon(ID_REBASE_EDIT, IDS_REBASE_EDIT, IDI_EDIT);

        if (m_ContextMenuMask & GetContextMenuBit(ID_REBASE_SKIP) &&
            !(pSelLogEntry->GetRebaseAction() & (LOGACTIONS_REBASE_CURRENT | LOGACTIONS_REBASE_DONE)))
            popup.AppendMenuIcon(ID_REBASE_SKIP, IDS_REBASE_SKIP, IDI_SKIP);

        if (m_ContextMenuMask & (GetContextMenuBit(ID_REBASE_SKIP) | GetContextMenuBit(ID_REBASE_EDIT) | GetContextMenuBit(ID_REBASE_SQUASH) |
            GetContextMenuBit(ID_REBASE_PICK)) && !(pSelLogEntry->GetRebaseAction() & (LOGACTIONS_REBASE_CURRENT | LOGACTIONS_REBASE_DONE)))
            popup.AppendMenu(MF_SEPARATOR, NULL);

        if (selectedCount == 1) {
            {
                bool requiresSeparator = false;
                if (!pSelLogEntry->m_CommitHash.IsEmpty()) {
                    if (m_ContextMenuMask & GetContextMenuBit(ID_COMPARE) && m_hasWC) // compare revision with WC
                    {
                        popup.AppendMenuIcon(ID_COMPARE, IDS_LOG_POPUP_COMPARE, IDI_DIFF);
                        requiresSeparator = true;
                    }
                } else {
                    if (m_ContextMenuMask & GetContextMenuBit(ID_COMMIT)) {
                        popup.AppendMenuIcon(ID_COMMIT, IDS_LOG_POPUP_COMMIT, IDI_COMMIT);
                        requiresSeparator = true;
                    }
                    if (isMergeActive && (m_ContextMenuMask & GetContextMenuBit(ID_MERGE_ABORT))) {
                        popup.AppendMenuIcon(ID_MERGE_ABORT, IDS_MENUMERGEABORT, IDI_MERGEABORT);
                        requiresSeparator = true;
                    }
                }

                if (m_ContextMenuMask & GetContextMenuBit(ID_BLAMEPREVIOUS)) {
                    if (parentHash.size() == 1) {
                        popup.AppendMenuIcon(ID_BLAMEPREVIOUS, IDS_LOG_POPUP_BLAMEPREVIOUS, IDI_BLAME);
                        requiresSeparator = true;
                    } else if (parentHash.size() > 1) {
                        blamemenu.CreatePopupMenu();
                        popup.AppendMenuIcon(ID_BLAMEPREVIOUS, IDS_LOG_POPUP_BLAMEPREVIOUS, IDI_BLAME, blamemenu.m_hMenu);
                        for (size_t i = 0; i < parentInfo.size(); ++i) {
                            blamemenu.AppendMenuIcon(ID_BLAMEPREVIOUS + ((i + 1) << 16), parentInfo[i].c_str());
                        }
                        requiresSeparator = true;
                    }
                }

                if (m_ContextMenuMask & GetContextMenuBit(ID_GNUDIFF1) && m_hasWC) // compare with WC, unified
                {
                    if (parentHash.size() == 1) {
                        popup.AppendMenuIcon(ID_GNUDIFF1, IDS_LOG_POPUP_GNUDIFF, IDI_DIFF);
                        requiresSeparator = true;
                    } else if (parentHash.size() > 1) {
                        gnudiffmenu.CreatePopupMenu();
                        popup.AppendMenuIcon(ID_GNUDIFF1,IDS_LOG_POPUP_GNUDIFF_PARENT, IDI_DIFF, gnudiffmenu.m_hMenu);

                        gnudiffmenu.AppendMenuIcon(static_cast<UINT_PTR>(ID_GNUDIFF1 + (0xFFFF << 16)), CString(MAKEINTRESOURCE(IDS_ALLPARENTS)));
                        gnudiffmenu.AppendMenuIcon(static_cast<UINT_PTR>(ID_GNUDIFF1 + (0xFFFE << 16)), CString(MAKEINTRESOURCE(IDS_ONLYMERGEDFILES)));
                        gnudiffmenu.AppendMenuIcon(static_cast<UINT_PTR>(ID_GNUDIFF1 + (0xFFFD << 16)), CString(MAKEINTRESOURCE(IDS_DIFFWITHMERGE)));

                        for (size_t i = 0; i < parentInfo.size(); ++i) {
                            gnudiffmenu.AppendMenuIcon(ID_GNUDIFF1 + ((i + 1) << 16), parentInfo[i].c_str());
                        }
                        requiresSeparator = true;
                    }
                }

                if (m_ContextMenuMask & GetContextMenuBit(ID_COMPAREWITHPREVIOUS)) {
                    if (parentHash.size() == 1) {
                        popup.AppendMenuIcon(ID_COMPAREWITHPREVIOUS, IDS_LOG_POPUP_COMPAREWITHPREVIOUS, IDI_DIFF);
                        if (CRegDWORD(L"Software\\TortoiseGit\\DiffByDoubleClickInLog", FALSE) && m_ColumnRegKey != L"reflog")
                            popup.SetDefaultItem(ID_COMPAREWITHPREVIOUS, FALSE);
                        requiresSeparator = true;
                    } else if (parentHash.size() > 1) {
                        diffmenu.CreatePopupMenu();
                        popup.AppendMenuIcon(ID_COMPAREWITHPREVIOUS, IDS_LOG_POPUP_COMPAREWITHPREVIOUS, IDI_DIFF, diffmenu.m_hMenu);
                        for (size_t i = 0; i < parentInfo.size(); ++i) {
                            diffmenu.AppendMenuIcon(ID_COMPAREWITHPREVIOUS + ((i + 1) << 16), parentInfo[i].c_str());
                            if (i == 0 && CRegDWORD(L"Software\\TortoiseGit\\DiffByDoubleClickInLog", FALSE) && m_ColumnRegKey != L"reflog") {
                                popup.SetDefaultItem(ID_COMPAREWITHPREVIOUS, FALSE);
                                diffmenu.SetDefaultItem(static_cast<UINT>(ID_COMPAREWITHPREVIOUS + ((i + 1) << 16)), FALSE);
                            }
                        }
                        requiresSeparator = true;
                    }
                }

                if (m_ContextMenuMask & GetContextMenuBit(ID_BLAME)) {
                    popup.AppendMenuIcon(ID_BLAME, IDS_LOG_POPUP_BLAME, IDI_BLAME);
                    requiresSeparator = true;
                }

                if (requiresSeparator) {
                    popup.AppendMenu(MF_SEPARATOR, NULL);
                    requiresSeparator = false;
                }

                if (pSelLogEntry->m_CommitHash.IsEmpty() && !isMergeActive) {
                    if (m_ContextMenuMask & GetContextMenuBit(ID_STASH_SAVE)) {
                        popup.AppendMenuIcon(ID_STASH_SAVE, IDS_MENUSTASHSAVE, IDI_SHELVE);
                        requiresSeparator = true;
                    }
                }

                if ((pSelLogEntry->m_CommitHash.IsEmpty() || isStash) && workingTree.HasStashDir()) {
                    if (m_ContextMenuMask & GetContextMenuBit(ID_STASH_POP)) {
                        popup.AppendMenuIcon(ID_STASH_POP, IDS_MENUSTASHPOP, IDI_UNSHELVE);
                        requiresSeparator = true;
                    }

                    if (m_ContextMenuMask & GetContextMenuBit(ID_STASH_LIST)) {
                        popup.AppendMenuIcon(ID_STASH_LIST, IDS_MENUSTASHLIST, IDI_LOG);
                        requiresSeparator = true;
                    }
                }

                if (requiresSeparator) {
                    popup.AppendMenu(MF_SEPARATOR, NULL);
                    requiresSeparator = false;
                }

                if (isBisectActive) {
                    GitRevLoglist* pFirstEntry = m_arShownList.SafeGetAt(FirstSelect);
                    if (m_ContextMenuMask & GetContextMenuBit(ID_BISECTGOOD) &&
                        !IsBisect(pFirstEntry)) {
                        popup.AppendMenuIcon(ID_BISECTGOOD, IDS_MENUBISECTGOOD, IDI_THUMB_UP);
                        requiresSeparator = true;
                    }

                    if (m_ContextMenuMask & GetContextMenuBit(ID_BISECTBAD) &&
                        !IsBisect(pFirstEntry)) {
                        popup.AppendMenuIcon(ID_BISECTBAD, IDS_MENUBISECTBAD, IDI_THUMB_DOWN);
                        requiresSeparator = true;
                    }
                    if (m_ContextMenuMask & GetContextMenuBit(ID_BISECTSKIP) &&
                        !IsBisect(pFirstEntry)) {
                        popup.AppendMenuIcon(ID_BISECTSKIP, IDS_MENUBISECTSKIP, IDI_BISECT);
                        requiresSeparator = true;
                    }
                }

                if (pSelLogEntry->m_CommitHash.IsEmpty() && isBisectActive) {
                    if (m_ContextMenuMask & GetContextMenuBit(ID_BISECTRESET)) {
                        popup.AppendMenuIcon(ID_BISECTRESET, IDS_MENUBISECTRESET, IDI_BISECT_RESET);
                        requiresSeparator = true;
                    }
                }

                if (requiresSeparator) {
                    popup.AppendMenu(MF_SEPARATOR, NULL);
                    requiresSeparator = false;
                }

                if (pSelLogEntry->m_CommitHash.IsEmpty()) {
                    if (m_ContextMenuMask & GetContextMenuBit(ID_PULL) &&
                        !isMergeActive)
                        popup.AppendMenuIcon(ID_PULL, IDS_MENUPULL, IDI_PULL);

                    if (m_ContextMenuMask & GetContextMenuBit(ID_FETCH))
                        popup.AppendMenuIcon(ID_FETCH, IDS_MENUFETCH, IDI_UPDATE);

                    if ((m_ContextMenuMask & GetContextMenuBit(ID_SUBMODULE_UPDATE)) && workingTree.HasSubmodules())
                        popup.AppendMenuIcon(ID_SUBMODULE_UPDATE, IDS_PROC_SYNC_SUBKODULEUPDATE, IDI_UPDATE);

                    popup.AppendMenu(MF_SEPARATOR, NULL);

                    if (m_ContextMenuMask & GetContextMenuBit(ID_CLEANUP))
                        popup.AppendMenuIcon(ID_CLEANUP, IDS_MENUCLEANUP, IDI_CLEANUP);

                    popup.AppendMenu(MF_SEPARATOR, NULL);
                }
            }

            //			if (!m_ProjectProperties.sWebViewerRev.IsEmpty())
            //			{
            //				popup.AppendMenuIcon(ID_VIEWREV, IDS_LOG_POPUP_VIEWREV);
            //			}
            //			if (!m_ProjectProperties.sWebViewerPathRev.IsEmpty())
            //			{
            //				popup.AppendMenuIcon(ID_VIEWPATHREV, IDS_LOG_POPUP_VIEWPATHREV);
            //			}
            //			if ((!m_ProjectProperties.sWebViewerPathRev.IsEmpty())||
            //				(!m_ProjectProperties.sWebViewerRev.IsEmpty()))
            //			{
            //				popup.AppendMenu(MF_SEPARATOR, NULL);
            //			}

            CString str;
            //if (m_hasWC)
            //	popup.AppendMenuIcon(ID_REVERTTOREV, IDS_LOG_POPUP_REVERTTOREV, IDI_REVERT);

            if (!pSelLogEntry->m_CommitHash.IsEmpty()) {
                if (m_ContextMenuMask & GetContextMenuBit(ID_LOG) || ((!isStash && hashMap.find(pSelLogEntry->m_CommitHash) != hashMap.cend()) ||
                    showExtendedMenu)) {
                    popup.AppendMenuIcon(ID_LOG, IDS_LOG_POPUP_LOG, IDI_LOG);
                    if (m_ColumnRegKey == L"reflog")
                        popup.SetDefaultItem(ID_LOG, FALSE);
                }

                if (m_ContextMenuMask & GetContextMenuBit(ID_REPOBROWSE))
                    popup.AppendMenuIcon(ID_REPOBROWSE, IDS_LOG_BROWSEREPO, IDI_REPOBROWSE);

                str.Format(IDS_LOG_POPUP_MERGEREV, g_Git.GetCurrentBranch());

                if (m_ContextMenuMask & GetContextMenuBit(ID_MERGEREV) &&
                    !isHeadCommit && m_hasWC && !isMergeActive && !isStash) {
                    popup.AppendMenuIcon(ID_MERGEREV, str, IDI_MERGE);

                    size_t index = static_cast<size_t>(-1);
                    TGitH::REF_TYPE type = TGitH::REF_TYPE::UNKNOWN;
                    if (IsMouseOnRefLabelFromPopupMenu(pSelLogEntry, point, type, hashMap, nullptr, &index))
                        popup.SetMenuItemData(ID_MERGEREV, reinterpret_cast<LONG_PTR>(&hashMap.find(pSelLogEntry->m_CommitHash)->second[index]));
                }

                str.Format(IDS_RESET_TO_THIS_FORMAT, g_Git.GetCurrentBranch());

                if (m_ContextMenuMask & GetContextMenuBit(ID_RESET) && m_hasWC &&
                    !isStash)
                    popup.AppendMenuIcon(ID_RESET, str, IDI_RESET);


                // Add Switch Branch express Menu
                if (hashMap.find(pSelLogEntry->m_CommitHash) != hashMap.end()
                    && (m_ContextMenuMask & GetContextMenuBit(ID_SWITCHBRANCH) && m_hasWC && !isStash)
                ) {
                    std::vector<const std::wstring*> branchs;
                    auto addCheck = [&](const std::wstring& ref) {
                        if (!ref.starts_with(L"refs/heads/") || ref == tgit::str::StringView(currentBranch))
                            return;
                        branchs.push_back(&ref);
                    };
                    size_t index = static_cast<size_t>(-1);
                    TGitH::REF_TYPE type = TGitH::REF_TYPE::UNKNOWN;
                    if (IsMouseOnRefLabelFromPopupMenu(pSelLogEntry, point, type, hashMap, nullptr, &index))
                        addCheck(hashMap.find(pSelLogEntry->m_CommitHash)->second[index]);
                    else
                        for_each(hashMap.find(pSelLogEntry->m_CommitHash)->second, addCheck);

                    CString str2;
                    str2.LoadString(IDS_SWITCH_BRANCH);

                    if (branchs.size() == 1) {
                        str2 += L' ';
                        str2 += std::format(L"\"{}\"", tgit::wstr::Mid(*branchs[0], static_cast<int>(wcslen(L"refs/heads/")))).c_str();
                        popup.AppendMenuIcon(ID_SWITCHBRANCH, str2, IDI_SWITCH);

                        popup.SetMenuItemData(ID_SWITCHBRANCH, reinterpret_cast<LONG_PTR>(branchs[0]));

                    } else if (branchs.size() > 1) {
                        subbranchmenu.CreatePopupMenu();
                        for (size_t i = 0; i < branchs.size(); ++i) {
                            if (*branchs[i] != tgit::str::StringView(currentBranch)) {
                                subbranchmenu.AppendMenuIcon(ID_SWITCHBRANCH + (i << 16),
                                                             tgit::wstr::Mid(*branchs[i], static_cast<int>(wcslen(L"refs/heads/"))).c_str());
                                subbranchmenu.SetMenuItemData(ID_SWITCHBRANCH + (i << 16), reinterpret_cast<LONG_PTR>(branchs[i]));
                            }
                        }

                        popup.AppendMenuIcon(ID_SWITCHBRANCH, str2, IDI_SWITCH, subbranchmenu.m_hMenu);
                    }
                }

                if (m_ContextMenuMask & GetContextMenuBit(ID_SWITCHTOREV) &&
                    !isHeadCommit && m_hasWC && !isStash) {
                    popup.AppendMenuIcon(ID_SWITCHTOREV, IDS_SWITCH_TO_THIS, IDI_SWITCH);
                    size_t index = static_cast<size_t>(-1);
                    TGitH::REF_TYPE type = TGitH::REF_TYPE::UNKNOWN;
                    if (IsMouseOnRefLabelFromPopupMenu(pSelLogEntry, point, type, hashMap, nullptr, &index))
                        popup.SetMenuItemData(ID_SWITCHTOREV, reinterpret_cast<LONG_PTR>(&hashMap.find(pSelLogEntry->m_CommitHash)->second[index]));
                }

                if (m_ContextMenuMask & GetContextMenuBit(ID_CREATE_BRANCH) &&
                    !isStash) {
                    popup.AppendMenuIcon(ID_CREATE_BRANCH, IDS_CREATE_BRANCH_AT_THIS, IDI_COPY);

                    size_t index = static_cast<size_t>(-1);
                    TGitH::REF_TYPE type = TGitH::REF_TYPE::REMOTE_BRANCH;
                    if (IsMouseOnRefLabelFromPopupMenu(pSelLogEntry, point, type, hashMap, nullptr, &index))
                        popup.SetMenuItemData(ID_CREATE_BRANCH, reinterpret_cast<LONG_PTR>(&hashMap.find(pSelLogEntry->m_CommitHash)->second[index]));
                }

                if (m_ContextMenuMask & GetContextMenuBit(ID_CREATE_TAG) &&
                    !isStash)
                    popup.AppendMenuIcon(ID_CREATE_TAG,IDS_CREATE_TAG_AT_THIS, IDI_TAG);

                str.Format(IDS_REBASE_THIS_FORMAT, g_Git.GetCurrentBranch());

                if (pSelLogEntry->m_CommitHash != headHash && m_hasWC && !isMergeActive && !isStash)
                    if (OffersCommand(ID_REBASE_TO_VERSION) && (m_ContextMenuMask & GetContextMenuBit(ID_REBASE_TO_VERSION)))
                        popup.AppendMenuIcon(ID_REBASE_TO_VERSION, str, IDI_REBASE);

                if (m_ContextMenuMask & GetContextMenuBit(ID_EXPORT))
                    popup.AppendMenuIcon(ID_EXPORT,IDS_EXPORT_TO_THIS, IDI_EXPORT);

                if (m_ContextMenuMask & GetContextMenuBit(ID_REVERTREV) && m_hasWC &&
                    !isMergeActive && !isStash) {
                    if (parentHash.size() == 1)
                        popup.AppendMenuIcon(ID_REVERTREV, IDS_LOG_POPUP_REVERTREV, IDI_REVERT);
                    else if (parentHash.size() > 1) {
                        revertmenu.CreatePopupMenu();
                        popup.AppendMenuIcon(ID_REVERTREV, IDS_LOG_POPUP_REVERTREV, IDI_REVERT, revertmenu.m_hMenu);

                        for (size_t i = 0; i < parentInfo.size(); ++i) {
                            revertmenu.AppendMenuIcon(ID_REVERTREV + ((i + 1) << 16), parentInfo[i].c_str());
                        }
                    }
                }

                if (m_ContextMenuMask & GetContextMenuBit(ID_EDITNOTE) &&
                    !isStash)
                    popup.AppendMenuIcon(ID_EDITNOTE, IDS_EDIT_NOTES, IDI_EDIT);

                popup.AppendMenu(MF_SEPARATOR, NULL);
            }
        }

        if (!pSelLogEntry->m_Ref.IsEmpty()) {
            popup.AppendMenuIcon(ID_REFLOG_DEL, IDS_REFLOG_DEL, IDI_DELETE);
            if (selectedCount == 1 && StringUtils::StartsWith(pSelLogEntry->m_Ref, L"refs/stash"))
                popup.AppendMenuIcon(ID_REFLOG_STASH_APPLY, IDS_MENUSTASHAPPLY, IDI_UNSHELVE);
            if (selectedCount <= 2)
                popup.AppendMenu(MF_SEPARATOR, NULL);
        }

        if (selectedCount >= 2) {
            bool bAddSeparator = false;
            if ((selectedCount == 2) || IsSelectionContinuous()) {
                if (m_ContextMenuMask & GetContextMenuBit(ID_COMPARETWO)) // compare two revisions
                {
                    popup.AppendMenuIcon(ID_COMPARETWO, IDS_LOG_POPUP_COMPARETWO, IDI_DIFF);
                    bAddSeparator = true;
                }
            }

            if (selectedCount == 2) {
                if (m_ContextMenuMask & GetContextMenuBit(ID_GNUDIFF2) && m_hasWC) // compare two revisions, unified
                {
                    popup.AppendMenuIcon(ID_GNUDIFF2, IDS_LOG_POPUP_GNUDIFF, IDI_DIFF);
                    bAddSeparator = true;
                }

                if (!pSelLogEntry->m_CommitHash.IsEmpty()) {
                    CString firstSelHash = (pSelLogEntry->m_CommitHash.ToString(g_Git.GetShortHASHLength())).c_str();
                    GitRevLoglist* pLastEntry = m_arShownList.SafeGetAt(LastSelect);
                    CString lastSelHash = (pLastEntry->m_CommitHash.ToString(g_Git.GetShortHASHLength())).c_str();
                    CString menu;
                    menu.Format(IDS_SHOWLOG_OF, lastSelHash + L".." + firstSelHash);
                    popup.AppendMenuIcon(ID_LOG_VIEWRANGE, menu, IDI_LOG);
                    menu.Format(IDS_SHOWLOG_OF, firstSelHash + L".." + lastSelHash);
                    popup.AppendMenuIcon(ID_LOG_VIEWRANGE_REVERSE, menu, IDI_LOG);
                    menu.Format(IDS_SHOWLOG_OF, lastSelHash + L"..." + firstSelHash);
                    popup.AppendMenuIcon(ID_LOG_VIEWRANGE_REACHABLEFROMONLYONE, menu, IDI_LOG);
                    bAddSeparator = true;
                }
            }

            if ((m_ContextMenuMask & GetContextMenuBit(ID_COMPARETWOCOMMITCHANGES)) && selectedCount == 2) {
                bAddSeparator = true;
                popup.AppendMenuIcon(ID_COMPARETWOCOMMITCHANGES, IDS_LOG_POPUP_COMPARECHANGESET, IDI_DIFF);
            }

            if (bAddSeparator) {
                popup.AppendMenu(MF_SEPARATOR, NULL);
                bAddSeparator = false;
            }

            if (m_ContextMenuMask & GetContextMenuBit(ID_REVERTREV) && m_hasWC &&
                !isMergeActive)
                popup.AppendMenuIcon(ID_REVERTREV, IDS_LOG_POPUP_REVERTREVS, IDI_REVERT);

            if (bAddSeparator)
                popup.AppendMenu(MF_SEPARATOR, NULL);
        }

        if (selectedCount > 1 && isBisectActive && (m_ContextMenuMask & GetContextMenuBit(ID_BISECTSKIP)) && !IsBisect(pSelLogEntry)) {
            popup.AppendMenuIcon(ID_BISECTSKIP, IDS_MENUBISECTSKIP, IDI_BISECT);
            popup.AppendMenu(MF_SEPARATOR, NULL);
        }

        if (!pSelLogEntry->m_CommitHash.IsEmpty()) {
            bool bAddSeparator = false;
            if (selectedCount >= 2 && IsSelectionContinuous()) {
                if (OffersCommand(ID_COMBINE_COMMIT) && (m_ContextMenuMask & GetContextMenuBit(ID_COMBINE_COMMIT)) && m_hasWC &&
                    !isMergeActive) {
                    const int headindex = this->GetHeadIndex();
                    if (headindex >= 0 && LastSelect >= headindex && FirstSelect >= headindex) {
                        CString head;
                        head.Format(L"HEAD~%d", FirstSelect - headindex);
                        CGitHash hashFirst;
                        int ret = g_Git.GetHash(hashFirst, head);
                        head.Format(L"HEAD~%d", LastSelect - headindex);
                        CGitHash hash;
                        ret = ret || g_Git.GetHash(hash, head);
                        GitRevLoglist* pFirstEntry = m_arShownList.SafeGetAt(FirstSelect);
                        GitRevLoglist* pLastEntry = m_arShownList.SafeGetAt(LastSelect);
                        if (!ret && pFirstEntry->m_CommitHash == hashFirst && pLastEntry->m_CommitHash == hash) {
                            popup.AppendMenuIcon(ID_COMBINE_COMMIT,IDS_COMBINE_TO_ONE,IDI_COMBINE);
                            bAddSeparator = true;
                        }
                    }
                }
            }
            if (OffersCommand(ID_CHERRY_PICK) && (m_ContextMenuMask & GetContextMenuBit(ID_CHERRY_PICK)) &&
                !isHeadCommit && m_hasWC && !isMergeActive) {
                if (selectedCount >= 2)
                    popup.AppendMenuIcon(ID_CHERRY_PICK, IDS_CHERRY_PICK_VERSIONS, IDI_CHERRYPICK);
                else
                    popup.AppendMenuIcon(ID_CHERRY_PICK, IDS_CHERRY_PICK_VERSION, IDI_CHERRYPICK);
                bAddSeparator = true;
            }

            if (!isStash && (selectedCount <= 2 || IsSelectionContinuous()))
                if (m_ContextMenuMask & GetContextMenuBit(ID_CREATE_PATCH)) {
                    popup.AppendMenuIcon(ID_CREATE_PATCH, IDS_CREATE_PATCH, IDI_PATCH);
                    bAddSeparator = true;
                }

            if (bAddSeparator)
                popup.AppendMenu(MF_SEPARATOR, NULL);
        }

        if (m_hasWC && !isMergeActive && !isStash && (m_ContextMenuMask & GetContextMenuBit(ID_BISECTSTART)) && selectedCount == 2 && !m_arShownList.
            SafeGetAt(FirstSelect)->m_CommitHash.IsEmpty() && !isBisectActive) {
            popup.AppendMenuIcon(ID_BISECTSTART, IDS_MENUBISECTSTART, IDI_BISECT);
            popup.AppendMenu(MF_SEPARATOR, NULL);
        }

        if (selectedCount == 1) {
            bool bAddSeparator = false;
            if ((m_ContextMenuMask & GetContextMenuBit(ID_PUSH)) && ((!isStash && hashMap.find(pSelLogEntry->m_CommitHash) != hashMap.cend()) ||
                showExtendedMenu)) {
                // show the push-option only if the log entry has an associated local branch
                const bool isLocal = hashMap.find(pSelLogEntry->m_CommitHash) != hashMap.cend() && any_of(
                    hashMap.find(pSelLogEntry->m_CommitHash)->second,
                    [](const std::wstring& ref) { return ref.starts_with(L"refs/heads/") || ref.starts_with(L"refs/tags/"); });
                if (isLocal || showExtendedMenu) {
                    CString str;
                    str.LoadString(IDS_MENUPUSH);

                    CString branch;
                    size_t index = static_cast<size_t>(-1);
                    TGitH::REF_TYPE type = TGitH::REF_TYPE::UNKNOWN;
                    if (IsMouseOnRefLabelFromPopupMenu(pSelLogEntry, point, type, hashMap, &branch, &index))
                        if (type == TGitH::REF_TYPE::LOCAL_BRANCH || type == TGitH::REF_TYPE::ANNOTATED_TAG || type == TGitH::REF_TYPE::TAG)
                            str.Insert(str.Find(L'.'), L" \"" + branch + L'"');

                    popup.AppendMenuIcon(ID_PUSH, str, IDI_PUSH);

                    if (auto refList = hashMap.find(pSelLogEntry->m_CommitHash); index != static_cast<size_t>(-1) && index < refList->second.size())
                        popup.SetMenuItemData(ID_PUSH, reinterpret_cast<LONG_PTR>(&refList->second[index]));

                    bAddSeparator = true;
                }
            }
            if (m_ContextMenuMask & GetContextMenuBit(ID_PULL) && isHeadCommit &&
                !isMergeActive && m_hasWC) {
                popup.AppendMenuIcon(ID_PULL, IDS_MENUPULL, IDI_PULL);
                bAddSeparator = true;
            }


            if (m_ContextMenuMask & GetContextMenuBit(ID_DELETE)) {
                if (auto refList = hashMap.find(pSelLogEntry->m_CommitHash); refList != hashMap.end()) {
                    std::vector<const std::wstring*> branchs;
                    auto addCheck = [&](const std::wstring& ref) {
                        if (ref == tgit::str::StringView(currentBranch))
                            return;
                        branchs.push_back(&ref);
                    };
                    size_t index = static_cast<size_t>(-1);
                    TGitH::REF_TYPE type = TGitH::REF_TYPE::UNKNOWN;
                    if (IsMouseOnRefLabelFromPopupMenu(pSelLogEntry, point, type, hashMap, nullptr, &index))
                        addCheck(refList->second[index]);
                    else
                        for_each(refList->second, addCheck);

                    CString str;
                    if (branchs.size() == 1) {
                        str.LoadString(IDS_DELETE_BRANCHTAG_SHORT);
                        str += L' ';
                        str += branchs[0]->c_str();
                        popup.AppendMenuIcon(ID_DELETE, str, IDI_DELETE);
                        popup.SetMenuItemData(ID_DELETE, reinterpret_cast<LONG_PTR>(branchs[0]));
                        bAddSeparator = true;
                    } else if (branchs.size() > 1) {
                        str.LoadString(IDS_DELETE_BRANCHTAG);
                        submenu.CreatePopupMenu();
                        for (size_t i = 0; i < branchs.size(); ++i) {
                            submenu.AppendMenuIcon(ID_DELETE + (i << 16), branchs[i]->c_str());
                            submenu.SetMenuItemData(ID_DELETE + (i << 16), reinterpret_cast<LONG_PTR>(branchs[i]));
                        }
                        submenu.AppendMenuIcon(ID_DELETE + (branchs.size() << 16), IDS_ALL);
                        submenu.SetMenuItemData(ID_DELETE + (branchs.size() << 16), reinterpret_cast<LONG_PTR>(MAKEINTRESOURCE(IDS_ALL)));

                        popup.AppendMenuIcon(ID_DELETE, str, IDI_DELETE, submenu.m_hMenu);
                        bAddSeparator = true;
                    }
                }
            } // m_ContextMenuMask &GetContextMenuBit(ID_DELETE)
            if (bAddSeparator)
                popup.AppendMenu(MF_SEPARATOR, NULL);

            if ((m_ContextMenuMask & GetContextMenuBit(ID_TOGGLE_ROLLUP)) && (m_ShowFilter & FILTERSHOW_MERGEPOINTS) && !m_LogFilter.Snapshot().
                IsFilterActive() &&
                !pSelLogEntry->m_CommitHash.IsEmpty()) {
                popup.AppendMenuIcon(ID_TOGGLE_ROLLUP, pSelLogEntry->m_RolledUp ? IDS_LOG_POPUP_EXPAND : IDS_LOG_POPUP_COLLAPSE);
                popup.AppendMenu(MF_SEPARATOR, NULL);
            }

        } // selectedCount == 1

        CIconMenu clipSubMenu;
        if (!clipSubMenu.CreatePopupMenu())
            return;
        if (m_ContextMenuMask & GetContextMenuBit(ID_COPYCLIPBOARD) && m_ColumnRegKey != L"reflog") {
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDFULL, IDS_LOG_POPUP_CLIPBOARD_FULL, IDI_COPYCLIP);
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDFULLNOPATHS, IDS_LOG_POPUP_CLIPBOARD_FULLNOPATHS, IDI_COPYCLIP);
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDHASH, IDS_LOG_HASH, IDI_COPYCLIP);
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDAUTHORSFULL, IDS_LOG_POPUP_CLIPBOARD_AUTHORSFULL, IDI_COPYCLIP);
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDAUTHORSNAME, IDS_LOG_POPUP_CLIPBOARD_AUTHORSNAME, IDI_COPYCLIP);
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDAUTHORSEMAIL, IDS_LOG_POPUP_CLIPBOARD_AUTHORSEMAIL, IDI_COPYCLIP);
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDSUBJECTS, IDS_LOG_POPUP_CLIPBOARD_SUBJECTS, IDI_COPYCLIP);
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDMESSAGES, IDS_LOG_POPUP_CLIPBOARD_MSGS, IDI_COPYCLIP);
            if (hashMap.find(pSelLogEntry->m_CommitHash) != hashMap.cend() && selectedCount == 1) {
                clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDBRANCHTAG, IDS_LOG_POPUP_CLIPBOARD_TAGBRANCHES, IDI_COPYCLIP);
                size_t index = static_cast<size_t>(-1);
                TGitH::REF_TYPE type = TGitH::REF_TYPE::UNKNOWN;
                if (IsMouseOnRefLabelFromPopupMenu(pSelLogEntry, point, type, hashMap, nullptr, &index))
                    clipSubMenu.SetMenuItemData(ID_COPYCLIPBOARDBRANCHTAG,
                                                reinterpret_cast<LONG_PTR>(&hashMap.find(pSelLogEntry->m_CommitHash)->second[index]));
            }

            CString temp;
            temp.LoadString(IDS_LOG_POPUP_COPYTOCLIPBOARD);
            popup.InsertMenu(static_cast<UINT>(-1), MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(clipSubMenu.m_hMenu), temp);
        } else if (m_ContextMenuMask & GetContextMenuBit(ID_COPYCLIPBOARD) && m_ColumnRegKey == L"reflog") {
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDFULL, IDS_LOG_POPUP_CLIPBOARD_FULL, IDI_COPYCLIP);
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDHASH, IDS_LOG_HASH, IDI_COPYCLIP);
            clipSubMenu.AppendMenuIcon(ID_COPYCLIPBOARDMESSAGES, IDS_LOG_POPUP_CLIPBOARD_MSGS, IDI_COPYCLIP);

            CString temp;
            temp.LoadString(IDS_LOG_POPUP_COPYTOCLIPBOARD);
            popup.InsertMenu(static_cast<UINT>(-1), MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(clipSubMenu.m_hMenu), temp);
        }

        if (m_ContextMenuMask & GetContextMenuBit(ID_FINDENTRY))
            popup.AppendMenuIcon(ID_FINDENTRY, IDS_LOG_POPUP_FIND, IDI_FILTEREDIT);

        if (selectedCount == 1 && OffersCommand(ID_SHOWBRANCHES) && (m_ContextMenuMask & GetContextMenuBit(ID_SHOWBRANCHES)) && !pSelLogEntry->m_CommitHash.
            IsEmpty())
            popup.AppendMenuIcon(ID_SHOWBRANCHES, IDS_LOG_POPUP_SHOWBRANCHES, IDI_SHOWBRANCHES);

        const int cmd = popup.TrackPopupMenu(TPM_RETURNCMD | TPM_LEFTALIGN | TPM_NONOTIFY, point.x, point.y, this);
        //		DialogEnableWindow(IDOK, FALSE);
        //		SetPromptApp(&theApp);

        this->ContextMenuAction(cmd, FirstSelect, LastSelect, &popup, hashMap);

        //		EnableOKButton();
    } // if (popup.CreatePopupMenu())
}


bool CGitLogListBase::IsSelectionContinuous() {
    if (GetSelectedCount() == 1) {
        // if only one revision is selected, the selection is of course
        // continuous
        return true;
    }

    POSITION pos = GetFirstSelectedItemPosition();
    bool bContinuous = (m_arShownList.size() == m_logEntries.size());
    if (bContinuous) {
        int itemindex = GetNextSelectedItem(pos);
        while (pos) {
            const int nextindex = GetNextSelectedItem(pos);
            if (nextindex - itemindex > 1) {
                bContinuous = false;
                break;
            }
            itemindex = nextindex;
        }
    }
    return bContinuous;
}


void CGitLogListBase::CopySelectionToClipBoard(const int toCopy) {
    CString sClipdata;
    POSITION pos = GetFirstSelectedItemPosition();
    if (pos) {
        CString sRev;
        sRev.LoadString(IDS_LOG_REVISION);
        CString sAuthor;
        sAuthor.LoadString(IDS_LOG_AUTHOR);
        CString sDate;
        sDate.LoadString(IDS_LOG_DATE);
        CString sMessage;
        sMessage.LoadString(IDS_LOG_MESSAGE);
        const CString from(MAKEINTRESOURCE(IDS_STATUSLIST_FROM));
        bool first = true;
        while (pos) {
            CString sLogCopyText;
            CString sPaths;
            GitRevLoglist* pLogEntry = m_arShownList.SafeGetAt(GetNextSelectedItem(pos));

            if (toCopy == ID_COPYCLIPBOARDFULL) {
                sPaths = L"----\r\n";
                auto files = pLogEntry->GetFiles(nullptr);
                for (int cpPathIndex = 0; cpPathIndex < files.GetCount(); ++cpPathIndex) {
                    auto& file = files[cpPathIndex];
                    sPaths += std::format(L"{}: {}", file.GetActionName(), file.GetGitPathString()).c_str();
                    if (file.m_Action & (TGitPath::Actions::LOGACTIONS_REPLACED | TGitPath::Actions::LOGACTIONS_COPY) && !file.GetGitOldPathString().empty()) {
                        sPaths += L' ';
                        sPaths.AppendFormat(from, file.GetGitOldPathString().c_str());
                    }
                    sPaths += L"\r\n";
                }
                sPaths.Trim();
                sPaths += L"\r\n";
            }

            if (toCopy == ID_COPYCLIPBOARDFULL || toCopy == ID_COPYCLIPBOARDFULLNOPATHS) {
                CString sNotesTags;
                if (!pLogEntry->m_Notes.IsEmpty()) {
                    sNotesTags = L"----\n" + CString(MAKEINTRESOURCE(IDS_NOTES));
                    sNotesTags += L":\n";
                    sNotesTags += pLogEntry->m_Notes;
                    sNotesTags.Replace(L"\n", L"\r\n");
                }
                CString tagInfo = GetTagInfo(pLogEntry);
                if (!tagInfo.IsEmpty()) {
                    sNotesTags += L"----\r\n" + CString(MAKEINTRESOURCE(IDS_PROC_LOG_TAGINFO)) + L":\r\n";
                    tagInfo.Replace(L"\n", L"\r\n");
                    sNotesTags += tagInfo;
                }

                sLogCopyText.Format(L"%s: %s\r\n%s: %s <%s>\r\n%s: %s\r\n%s:\r\n%s\r\n%s%s\r\n",
                                    sRev,
                                    (pLogEntry->m_CommitHash.ToString()).c_str(),
                                    sAuthor,
                                    pLogEntry->GetAuthorName(),
                                    pLogEntry->GetAuthorEmail(),
                                    sDate,
                                    CLoglistUtils::FormatDateAndTime(pLogEntry->GetAuthorDate(), m_DateFormat, true, m_bRelativeTimes),
                                    sMessage,
                                    pLogEntry->GetSubjectBody(true),
                                    sNotesTags,
                                    sPaths);
                sClipdata += sLogCopyText;
            } else if (toCopy == ID_COPYCLIPBOARDAUTHORSFULL) {
                if (!first)
                    sClipdata += L"\r\n";
                sClipdata += pLogEntry->GetAuthorName();
                sClipdata += L" <";
                sClipdata += pLogEntry->GetAuthorEmail();
                sClipdata += L">";
            } else if (toCopy == ID_COPYCLIPBOARDAUTHORSNAME) {
                if (!first)
                    sClipdata += L"\r\n";
                sClipdata += pLogEntry->GetAuthorName();
            } else if (toCopy == ID_COPYCLIPBOARDAUTHORSEMAIL) {
                if (!first)
                    sClipdata += L"\r\n";
                sClipdata += pLogEntry->GetAuthorEmail();
            } else if (toCopy == ID_COPYCLIPBOARDMESSAGES) {
                sClipdata += L"* ";
                sClipdata += pLogEntry->GetSubjectBody(true);
                sClipdata += L"\r\n\r\n";
            } else if (toCopy == ID_COPYCLIPBOARDSUBJECTS) {
                sClipdata += L"* ";
                sClipdata += pLogEntry->GetSubject().Trim();
                sClipdata += L"\r\n\r\n";
            } else {
                if (!first)
                    sClipdata += L"\r\n";
                sClipdata += pLogEntry->m_CommitHash.ToString().c_str();
            }

            first = false;
        }
        wil::SetClipboardText(sClipdata, GetSafeHwnd());
    }
}


void CGitLogListBase::DiffSelectedRevWithPrevious() {
    if (s_bThreadRunning)
        return;

    POSITION pos = GetFirstSelectedItemPosition();
    const auto FirstSelect = GetNextSelectedItem(pos);
    int LastSelect = -1;
    while (pos)
        LastSelect = GetNextSelectedItem(pos);

    const auto hashMap{m_HashMap.load()};
    ContextMenuAction(ID_COMPAREWITHPREVIOUS, FirstSelect, LastSelect, nullptr, *hashMap.get());
}


void CGitLogListBase::OnLvnOdfinditemLoglist(NMHDR* pNMHDR, LRESULT* pResult) {
    LPNMLVFINDITEM pFindInfo = reinterpret_cast<LPNMLVFINDITEM>(pNMHDR);
    *pResult = -1;

    if (pFindInfo->lvfi.flags & LVFI_PARAM)
        return;
    if (pFindInfo->iStart < 0 || pFindInfo->iStart >= static_cast<int>(m_arShownList.size()))
        return;
    if (!pFindInfo->lvfi.psz)
        return;
#if 0
    CString sCmp = pFindInfo->lvfi.psz;
    CString sRev;
    for (int i = pFindInfo->iStart; i < m_arShownList.GetCount(); ++i) {
        GitRev* pLogEntry = reinterpret_cast<GitRev*>(m_arShownList.SafeGetAt(i));
        sRev.Format(L"%ld", pLogEntry->Rev);
        if (pFindInfo->lvfi.flags & LVFI_PARTIAL) {
            if (sCmp.Compare(sRev.Left(sCmp.GetLength())) == 0) {
                *pResult = i;
                return;
            }
        } else {
            if (sCmp.Compare(sRev) == 0) {
                *pResult = i;
                return;
            }
        }
    }
    if (pFindInfo->lvfi.flags & LVFI_WRAP) {
        for (int i = 0; i < pFindInfo->iStart; ++i) {
            PLOGENTRYDATA pLogEntry = reinterpret_cast<PLOGENTRYDATA>(m_arShownList.SafeGetAt(i));
            sRev.Format(L"%ld", pLogEntry->Rev);
            if (pFindInfo->lvfi.flags & LVFI_PARTIAL) {
                if (sCmp.Compare(sRev.Left(sCmp.GetLength())) == 0) {
                    *pResult = i;
                    return;
                }
            } else {
                if (sCmp.Compare(sRev) == 0) {
                    *pResult = i;
                    return;
                }
            }
        }
    }
#endif
    *pResult = -1;
}


int CGitLogListBase::FillGitLog(const CTGitPath* path, const CString* range, const int info) {
    ClearText();

    this->m_arShownList.SafeRemoveAll();

    this->m_logEntries.ClearAll();
    if (this->m_logEntries.ParserFromLog(path, 0, info, range))
        return -1;

    SetItemCountEx(static_cast<int>(m_logEntries.size()));

    for (unsigned int i = 0; i < m_logEntries.size(); ++i) {
        if (m_IsOldFirst)
            this->m_arShownList.SafeAdd(&m_logEntries.GetGitRevAt(m_logEntries.size() - i - 1));
        else
            this->m_arShownList.SafeAdd(&m_logEntries.GetGitRevAt(i));
    }

    std::ignore = m_critSec.Lock();
    std::ranges::for_each(m_arShownList, [](auto entry) { entry->m_CallDiffAsync = DiffAsync; });
    std::ignore = m_critSec.Unlock();

    ReloadHashMap();

    if (path)
        m_Path = *path;
    return 0;
}


int CGitLogListBase::FillGitLog(const std::unordered_set<CGitHash>& hashes) {
    ClearText();

    m_arShownList.SafeRemoveAll();

    m_logEntries.ClearAll();
    if (m_logEntries.Fill(hashes))
        return -1;

    SetItemCountEx(static_cast<int>(m_logEntries.size()));

    for (unsigned int i = 0; i < m_logEntries.size(); ++i) {
        if (m_IsOldFirst)
            m_arShownList.SafeAdd(&m_logEntries.GetGitRevAt(m_logEntries.size() - i - 1));
        else
            m_arShownList.SafeAdd(&m_logEntries.GetGitRevAt(i));
    }

    std::ignore = m_critSec.Lock();
    std::for_each(m_arShownList.begin(), m_arShownList.end(), [](auto entry) { entry->m_CallDiffAsync = DiffAsync; });
    std::ignore = m_critSec.Unlock();

    ReloadHashMap();

    return 0;
}


std::expected<bool, CString> CGitLogListBase::BeginFetchLog() {
    ATLASSERT(IsInWorkingThread());

    this->m_arShownList.SafeRemoveAll();

    this->m_logEntries.ClearAll();

    this->m_LogCache.ClearAllParent();

    m_LogCache.FetchCacheIndex(GitCall::m_CurrentDirStorage.c_str());

    CTGitPath* path;
    if (this->m_Path.IsEmpty())
        path = nullptr;
    else
        path = &this->m_Path;

    int mask = TGitH::LOG_INFO_ONLY_HASH;
    if (m_bIncludeBoundaryCommits)
        mask |= TGitH::LOG_INFO_BOUNDARY;
    //	if(this->m_bAllBranch)
    mask |= m_ShowMask;

    if (m_bShowWC) {
        this->m_logEntries.insert(m_logEntries.cbegin(), m_wcRev.m_CommitHash);
        this->m_LogCache.m_HashMap[m_wcRev.m_CommitHash] = m_wcRev;
    }

    CString range;
    {
        Locker _(m_critSec);
        range = m_sRange;
    }
    if (range.IsEmpty())
        range = L"HEAD";

    // follow does not work for directories
    if (!path || path->IsDirectory())
        mask &= ~TGitH::LOG_INFO_FOLLOW;
    // follow does not work with all branches 8at least in TGit)
    if (mask & TGitH::LOG_INFO_FOLLOW)
        mask &= ~(TGitH::LOG_INFO_ALL_BRANCH | TGitH::LOG_INFO_BASIC_REFS | TGitH::LOG_INFO_LOCAL_BRANCHES);

    auto cmd = TGitH::GetLogCmd(range, path, mask, &m_Filter, CRegDWORD(L"Software\\TortoiseGit\\LogOrderBy", TGitH::LOG_ORDER_TOPOORDER));

    PostMessage(LVM_SETITEMCOUNT, m_logEntries.size(), LVSICF_NOINVALIDATEALL);

    try {
        CAutoLocker lock(g_Git.m_critGitDllSec);
        // a (re)load is the user's retry: a latched init failure must not outlive the fix
        g_Git.RetryDllInit();
    } catch (const std::exception& msg) {
        return std::unexpected(L"Could not initialize libgit.\nlibgit reports:\n" + CString(msg.what()));
    }

    // if not all branches, all basic refs, all local refs etc. are selected, check whether the selected branch is unborn
    if (!(mask & TGitH::LOG_INFO_ALL_BRANCH) && !(mask & TGitH::LOG_INFO_BASIC_REFS) && !(mask & TGitH::LOG_INFO_LOCAL_BRANCHES)) {
        if (const int ret = g_Git.IsUnbornBranch(range); ret < 0)
            return std::unexpected(g_Git.GetGitLastErr(L"Could not check whether the current branch is unborn."));
        else if (ret == TRUE)
            return false;
    }

    CAutoLocker lock{g_Git.m_critGitDllSec};
    try {
        m_DllGitLog = nullptr;
        if (!cmd || CGit::git_open_log_ex(&m_DllGitLog, cmd))
            return std::unexpected(L"Could not open log.");
    } catch (const std::exception& msg) {
        git_close_log(m_DllGitLog, 0);
        m_DllGitLog = nullptr;
        return std::unexpected(L"Could not open log.\nlibgit reports:\n" + CString(msg.what()));
    }

    return true;
}


BOOL CGitLogListBase::PreTranslateMessage(MSG* pMsg) {
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == '\r' && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) {
        //if (GetFocus()==GetDlgItem(IDC_LOGLIST))
        {
            if (CRegDWORD(L"Software\\TortoiseGit\\DiffByDoubleClickInLog", FALSE)) {
                DiffSelectedRevWithPrevious();
                return TRUE;
            }
        }
#if 0
        if (GetFocus() == GetDlgItem(IDC_LOGMSG)) {
            DiffSelectedFile();
            return TRUE;
        }
#endif
    } else if (pMsg->message == WM_KEYDOWN && pMsg->wParam == 'A' && GetAsyncKeyState(VK_CONTROL) & 0x8000) {
        // select all entries
        for (int i = 0; i < GetItemCount(); ++i)
            SetItemState(i, LVIS_SELECTED, LVIS_SELECTED);
        return TRUE;
    }

#if 0
    if (m_hAccel && !bSkipAccelerator) {
        int ret = TranslateAccelerator(m_hWnd, m_hAccel, pMsg);
        if (ret)
            return TRUE;
    }

#endif
    //m_tooltips.RelayEvent(pMsg);
    return __super::PreTranslateMessage(pMsg);
}


void CGitLogListBase::OnNMDblclkLoglist(NMHDR* /*pNMHDR*/, LRESULT* pResult) {
    // a double click on an entry in the revision list has happened
    *pResult = 0;

    if (CRegDWORD(L"Software\\TortoiseGit\\DiffByDoubleClickInLog", FALSE))
        DiffSelectedRevWithPrevious();
}


void CGitLogListBase::FetchLogAsync(void*) {
    ReloadHashMap();
    StartLoadingThread();
}


UINT CGitLogListBase::LogThreadEntry(const LPVOID pVoid) {
    return static_cast<CGitLogListBase*>(pVoid)->LogThread();
}


void CGitLogListBase::GetTimeRange(CTime& oldest, CTime& latest) {
    //CTime time;
    oldest = CTime::GetCurrentTime();
    latest = CTime(1971, 1, 2, 0, 0, 0);
    for (unsigned int i = 0; i < m_logEntries.size(); ++i) {
        if (m_logEntries[i].IsEmpty())
            continue;

        if (m_logEntries.GetGitRevAt(i).GetCommitterDate().GetTime() < oldest.GetTime())
            oldest = m_logEntries.GetGitRevAt(i).GetCommitterDate().GetTime();

        if (m_logEntries.GetGitRevAt(i).GetCommitterDate().GetTime() > latest.GetTime())
            latest = m_logEntries.GetGitRevAt(i).GetCommitterDate().GetTime();

    }

    if (latest < oldest)
        latest = oldest;
}


UINT CGitLogListBase::LogThread() {
    ::PostMessage(this->GetParent()->m_hWnd, MSG_LOAD_PERCENTAGE, GITLOG_START, 0);

    ULONGLONG t1, t2;

    bool shouldWalk = false;
    if (auto ret = BeginFetchLog(); ret)
        shouldWalk = ret.value();
    else {
        PostMessage(LVM_SETITEMCOUNT, 0, LVSICF_NOINVALIDATEALL);

        CString temp;
        temp.LoadString(IDS_ERR_ERROR);
        temp += L": " + ret.error();
        if (temp.GetLength() >= _countof(m_wszTip)) {
            temp.Truncate(_countof(m_wszTip) - 1 - static_cast<int>(wcslen(L"...")));
            temp += L"...";
        }
        wcsncpy_s(m_wszTip, temp, _TRUNCATE);

        ::PostMessage(this->GetParent()->m_hWnd, MSG_LOAD_PERCENTAGE, GITLOG_FAILED, reinterpret_cast<LPARAM>(m_wszTip));

        InterlockedExchange(&s_bThreadRunning, FALSE);
        InterlockedExchange(&m_bNoDispUpdates, FALSE);

        return 1;
    }

    TRACE(L"\n===Begin===\n");

    //Update work copy item;
    if (!m_logEntries.empty()) {
        GitRevLoglist* pRev = &m_logEntries.GetGitRevAt(0);
        m_arShownList.SafeAdd(pRev);
    }


    InterlockedExchange(&m_bNoDispUpdates, FALSE);

    // store commit number of the last selected commit/line before the refresh or -1
    int lastSelectedHashNItem = -1;
    const auto lastSelectedHash = m_lastSelectedHash.load();
    if (lastSelectedHash.IsEmpty())
        lastSelectedHashNItem = 0;

    int ret = 0;

    if (shouldWalk) {
        g_Git.m_critGitDllSec.lock();
        if (!m_DllGitLog) {
            ::MessageBox(nullptr, L"Opening log failed.", L"TortoiseGit", MB_ICONERROR);
            g_Git.m_critGitDllSec.unlock();
            InterlockedExchange(&s_bThreadRunning, FALSE);
            InterlockedExchange(&m_bNoDispUpdates, FALSE);
            return 1;
        }
        int total = 0;
        try {
            if (git_get_log_firstcommit(m_DllGitLog) < 0) {
                ::MessageBox(nullptr, L"Getting first commit and preparing the revision walk failed. Broken repository?", L"TortoiseGit", MB_ICONERROR);
                git_close_log(m_DllGitLog, 0);
                g_Git.m_critGitDllSec.unlock();
                InterlockedExchange(&s_bThreadRunning, FALSE);
                InterlockedExchange(&m_bNoDispUpdates, FALSE);
                return 1;
            }
            total = git_get_log_estimate_commit_count(m_DllGitLog);
        } catch (const std::exception& msg) {
            ::MessageBox(nullptr,
                         L"Could not get first commit.\nlibgit reports:\n" + CString(msg.what()),
                         L"TortoiseGit",
                         MB_ICONERROR);
            ret = -1;
        }
        g_Git.m_critGitDllSec.unlock();

        if (GitMailmap::CGitMailmap::ShouldLoadMailmap())
            GitRevLoglist::s_Mailmap = std::make_shared<GitMailmap::CGitMailmap>();
        else if (GitRevLoglist::s_Mailmap.load())
            GitRevLoglist::s_Mailmap.store(nullptr);
        auto mailmap{GitRevLoglist::s_Mailmap.load()};

        auto hashMapSharedPtr{m_HashMap.load()};
        const auto& hashMap = *hashMapSharedPtr;

        auto rollUpStatesSharedPtr{m_RollUpStates.load()};
        const auto& rollUpStates = *rollUpStatesSharedPtr;
        std::unordered_set<CGitHash> collapsedNodes, expandedNodes;

        // this thread's own copy: the whole run filters against one version, and a
        // filter change on the UI thread lands via Refresh(), which restarts us
        const auto filter = m_LogFilter.Snapshot();

        GIT_COMMIT commit;
        t2 = t1 = GetTickCount64();
        int oldprecentage = 0;
        size_t oldsize = m_logEntries.size();
        hash_hash_multimap_t commitChildren;
        while (ret == 0 && !m_bExitThread) {
            g_Git.m_critGitDllSec.lock();
            try {
                [&] { ret = git_get_log_nextcommit(this->m_DllGitLog, &commit, m_ShowMask & TGitH::LOG_INFO_FOLLOW); }();
            } catch (const std::exception& msg) {
                g_Git.m_critGitDllSec.unlock();
                ::MessageBox(nullptr,
                             L"Could not get next commit.\nlibgit reports:\n" + CString(msg.what()),
                             L"TortoiseGit",
                             MB_ICONERROR);
                break;
            }

            if (ret) {
                g_Git.m_critGitDllSec.unlock();
                if (ret != -2) // other than end of revision walking
                    ::MessageBox(nullptr, (L"Could not get next commit.\nlibgit returns:" + std::to_wstring(ret)).c_str(), L"TortoiseGit", MB_ICONERROR);
                break;
            }

            if (commit.m_ignore == 1) {
                git_free_commit(&commit);
                g_Git.m_critGitDllSec.unlock();
                continue;
            }

            //printf("%s\r\n",commit.GetSubject());
            if (m_bExitThread) {
                git_free_commit(&commit);
                g_Git.m_critGitDllSec.unlock();
                break;
            }

            CGitHash hash = CGitHash::FromRaw(commit.m_hash);

            GitRevLoglist* pRev = m_LogCache.GetCacheData(hash);
            pRev->Parse(&commit, mailmap.get()); // better parse here than on GITLOG_END in LogDlg::OnLogListLoading for updating the DateSelectors

            char* note = nullptr;
            try {
                git_get_notes(commit.m_hash, &note);
            } catch (const std::exception& msg) {
                g_Git.m_critGitDllSec.unlock();
                ::MessageBox(nullptr,
                             L"Could not get commit notes.\nlibgit reports:\n" + CString(msg.what()),
                             L"TortoiseGit",
                             MB_ICONERROR);
                break;
            }

            if (note) {
                pRev->m_Notes = tgit::str::GitUTF8ToCStringW(note);
                free(note);
                note = nullptr;
            }
            git_free_commit(&commit);
            g_Git.m_critGitDllSec.unlock();

            if (!pRev->m_IsDiffFiles) {
                pRev->m_CallDiffAsync = DiffAsync;
            }

            if (m_ShowFilter & FILTERSHOW_MERGEPOINTS) // See also ShouldShowFilter()
            {
                for (size_t i = 0; i < pRev->m_ParentHash.size(); ++i) {
                    const CGitHash& parentHash = pRev->m_ParentHash[i];
                    auto it = commitChildren.find(parentHash);
                    if (it == commitChildren.end())
                        it = commitChildren.insert(make_pair(parentHash, std::unordered_set<CGitHash>())).first;
                    it->second.insert(pRev->m_CommitHash);
                }
            }

#ifdef DEBUG
            //pRev->DbgPrint();
#endif
            bool visible;
            if (rollUpStates.empty() || !(m_ShowFilter & FILTERSHOW_MERGEPOINTS)) {
                visible = ShouldShowFilter(pRev, commitChildren, hashMap);
                pRev->m_RolledUp = !ShouldShowAnyFilter();
                pRev->m_RolledUpIsForced = false;
            } else // !(rollUpStates.empty())
            {
                auto itChildren = commitChildren.find(pRev->m_CommitHash);
                const bool hasChildren = itChildren != commitChildren.end();
                const bool isFork = hasChildren && (itChildren->second.size() > 1);
                const bool isChildExpanded = hasChildren && !isFork && expandedNodes.count(*itChildren->second.begin());
                const bool isChildCollapsed = hasChildren && !isFork && !isChildExpanded && collapsedNodes.count(*itChildren->second.begin());

                auto itForcedState = rollUpStates.find(pRev->m_CommitHash);
                const bool hasForcedState = itForcedState != rollUpStates.end();
                const bool forcedRollUp = hasForcedState && (itForcedState->second == RollUpState::Collapse);

                const bool shouldShowAny = ShouldShowAnyFilter();
                const bool shouldShowSpecial = ShouldShowRefsFilter(pRev, hashMap) || ShouldShowMergePointsFilter(pRev, commitChildren);

                const bool isSpecial = isFork || shouldShowSpecial;
                const bool isRegular = !isSpecial;

                visible = isSpecial || isChildExpanded || (shouldShowAny && !isChildCollapsed);

                const bool rolledUpByDefault = (isSpecial && !shouldShowAny) || (isRegular && isChildCollapsed);
                pRev->m_RolledUp = (visible && hasForcedState) ? forcedRollUp : rolledUpByDefault;
                pRev->m_RolledUpIsForced = (pRev->m_RolledUp != rolledUpByDefault);

                if (pRev->m_RolledUp)
                    collapsedNodes.insert(pRev->m_CommitHash);
                else
                    expandedNodes.insert(pRev->m_CommitHash);
            }

            if (visible && !FilterAccepts(filter, pRev, this, hashMap))
                visible = false;
            this->m_critSec.Lock();
            m_logEntries.append(hash, visible, m_ShowMask & TGitH::LOG_INFO_FIRST_PARENT);
            if (visible)
                m_arShownList.push_back(pRev); // push_back is ok here, because we use the very same lock, otherwise use SafeAdd
            this->m_critSec.Unlock();

            if (!visible)
                continue;

            if (lastSelectedHashNItem == -1 && hash == lastSelectedHash)
                lastSelectedHashNItem = static_cast<int>(m_arShownList.size()) - 1;

            t2 = GetTickCount64();

            if (t2 - t1 > 500UL || (m_logEntries.size() - oldsize > 100)) {
                //update UI
                int percent = static_cast<int>(m_logEntries.size() * 100 / (total + 1));
                if (percent > 99)
                    percent = 99;
                if (percent <= GITLOG_START)
                    percent = GITLOG_START + 1;

                oldsize = m_logEntries.size();
                PostMessage(LVM_SETITEMCOUNT, this->m_logEntries.size(), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);

                if (percent > oldprecentage) {
                    ::PostMessage(this->GetParent()->m_hWnd, MSG_LOAD_PERCENTAGE, percent, 0);
                    oldprecentage = percent;
                }

                if (lastSelectedHashNItem >= 0)
                    PostMessage(m_ScrollToMessage, lastSelectedHashNItem);

                t1 = t2;
            }
        }
        g_Git.m_critGitDllSec.lock();
        git_close_log(m_DllGitLog, 1);
        g_Git.m_critGitDllSec.unlock();
    }

    if (m_bExitThread) {
        InterlockedExchange(&s_bThreadRunning, FALSE);
        return 0;
    }

    //Update UI;
    PostMessage(LVM_SETITEMCOUNT, this->m_logEntries.size(), LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);

    if (lastSelectedHashNItem >= 0)
        PostMessage(m_ScrollToMessage, lastSelectedHashNItem);

    if (this->m_hWnd)
        ::PostMessage(this->GetParent()->m_hWnd, MSG_LOAD_PERCENTAGE, GITLOG_END, 0);

    InterlockedExchange(&s_bThreadRunning, FALSE);

    return 0;
}


void CGitLogListBase::FetchRemoteList() {
    std::vector<std::wstring> remoteList;
    m_SingleRemote.Empty();
    if (!g_Git.GetRemoteList(remoteList) && remoteList.size() == 1)
        m_SingleRemote = remoteList[0].c_str();
}


const std::pair<CString, CString>& CGitLogListBase::GetTrackingBranch(const CString& localBranch) {
    const auto it = m_TrackingMap.find(localBranch);
    if (it != m_TrackingMap.cend())
        return it->second;

    CString pullRemote;
    CString pullBranch;
    g_Git.GetRemoteTrackedBranch(localBranch, pullRemote, pullBranch);

    return m_TrackingMap.emplace(localBranch, std::make_pair(pullRemote, pullBranch)).first->second;
}


void CGitLogListBase::Refresh(const BOOL IsCleanFilter) {
    SafeTerminateThread();

    this->SetItemCountEx(0);
    this->Clear();

    ResetWcRev();

    ShowGraphColumn((m_ShowMask & TGitH::LOG_INFO_FOLLOW) ? false : true);

    //Update branch and Tag info
    ReloadHashMap();
    if (m_pFindDialog)
        m_pFindDialog->RefreshList();
    //Assume Thread have exited
    //if(!s_bThreadRunning)
    {
        m_logEntries.clear();

        if (IsCleanFilter)
            m_LogFilter.Replace(CFilterHelper{});

        SafeTerminateAsyncDiffThread();
        std::ignore = m_AsynDiffListLock.Lock();
        m_AsynDiffList.clear();
        std::ignore = m_AsynDiffListLock.Unlock();
        StartAsyncDiffThread();

        StartLoadingThread();
    }
}


void CGitLogListBase::StartAsyncDiffThread() {
    if (m_AsyncThreadExit)
        return;
    if (InterlockedExchange(&m_AsyncThreadRunning, TRUE) != FALSE)
        return;
    m_DiffingThread = AfxBeginThread(AsyncThread, this, THREAD_PRIORITY_BELOW_NORMAL, 0, CREATE_SUSPENDED);
    if (!m_DiffingThread) {
        InterlockedExchange(&m_AsyncThreadRunning, FALSE);
        CMessageBox::Show(GetSafeHwnd(), IDS_ERR_THREADSTARTFAILED, IDS_APPNAME, MB_OK | MB_ICONERROR);
        return;
    }
    m_DiffingThread->m_bAutoDelete = FALSE;
    m_DiffingThread->ResumeThread();
}


void CGitLogListBase::StartLoadingThread() {
    if (InterlockedExchange(&s_bThreadRunning, TRUE) != FALSE)
        return;
    InterlockedExchange(&m_bNoDispUpdates, TRUE);
    InterlockedExchange(&m_bExitThread, FALSE);
    m_LoadingThread = AfxBeginThread(LogThreadEntry, this, THREAD_PRIORITY_LOWEST, 0, CREATE_SUSPENDED);
    if (!m_LoadingThread) {
        InterlockedExchange(&s_bThreadRunning, FALSE);
        InterlockedExchange(&m_bNoDispUpdates, FALSE);
        CMessageBox::Show(GetSafeHwnd(), IDS_ERR_THREADSTARTFAILED, IDS_APPNAME, MB_OK | MB_ICONERROR);
        return;
    }
    m_LoadingThread->m_bAutoDelete = FALSE;
    m_LoadingThread->ResumeThread();
}


bool CGitLogListBase::ShouldShowAnyFilter() {
    return m_ShowFilter & FILTERSHOW_ANYCOMMIT;
}


bool CGitLogListBase::ShouldShowRefsFilter(const GitRevLoglist* pRev, const MAP_HASH_NAME& hashMap) {
    if (!(m_ShowFilter & FILTERSHOW_REFS))
        return false;

    // Keep the head.
    if (pRev->m_CommitHash == m_HeadHash)
        return true;

    // Keep all refs.
    const auto refsIt = hashMap.find(pRev->m_CommitHash);
    if (refsIt == hashMap.cend())
        return false;
    const auto& refList = refsIt->second;
    for (const std::wstring& str : refList) {
        if (str.starts_with(L"refs/heads/")) {
            if (m_ShowRefMask & LOGLIST_SHOWLOCALBRANCHES)
                return true;
        } else if (str.starts_with(L"refs/remotes/")) {
            if (m_ShowRefMask & LOGLIST_SHOWREMOTEBRANCHES)
                return true;
        } else if (str.starts_with(L"refs/tags/")) {
            if (m_ShowRefMask & LOGLIST_SHOWTAGS)
                return true;
        } else if (str.starts_with(L"refs/stash")) {
            if (m_ShowRefMask & LOGLIST_SHOWSTASH)
                return true;
        } else if (str.starts_with(L"refs/bisect/")) {
            if (m_ShowRefMask & LOGLIST_SHOWBISECT)
                return true;
        }
    }
    return false;
}


bool CGitLogListBase::ShouldShowMergePointsFilter(const GitRevLoglist* pRev, const hash_hash_multimap_t& commitChildren) {
    if (!(m_ShowFilter & FILTERSHOW_MERGEPOINTS))
        return false;

    if (pRev->ParentsCount() > 1)
        return true;

    if (const auto childrenIt = commitChildren.find(pRev->m_CommitHash); childrenIt != commitChildren.end()) {
        const std::unordered_set<CGitHash>& children = childrenIt->second;
        if (children.size() > 1)
            return true;
    }
    return false;
}


bool CGitLogListBase::ShouldShowFilter(GitRevLoglist* pRev,
                                       const hash_hash_multimap_t& commitChildren,
                                       const MAP_HASH_NAME& hashMap) {
    return ShouldShowAnyFilter() || ShouldShowRefsFilter(pRev, hashMap) || ShouldShowMergePointsFilter(pRev, commitChildren);
}


void CGitLogListBase::ShowGraphColumn(const bool bShow) {
    // HACK to hide graph column
    if (bShow)
        SetColumnWidth(0, m_ColumnManager.GetWidth(0, false));
    else
        SetColumnWidth(0, 0);
}


CString CGitLogListBase::GetTagInfo(const GitRev* pLogEntry) const {
    const auto hashMap{m_HashMap.load()};
    const auto refs = hashMap->find(pLogEntry->m_CommitHash);
    if (refs == hashMap->end())
        return L"";

    return GetTagInfo(refs->second);
}


CString CGitLogListBase::GetTagInfo(const std::vector<std::wstring>& refs) const {
    CString tagInfo;
    for (auto& it : refs) {
        if (!it.starts_with(L"refs/tags/"))
            continue;
        if (!it.ends_with(L"^{}"))
            continue;

        TGitH::time_formater_f fmt = [&](const CTime& time) { return CLoglistUtils::FormatDateAndTime(time, m_DateFormat, true, m_bRelativeTimes); };
        CString output;
        auto basic_string = it.substr(0, it.size() - wstr::SUFFIX_TAG_PLACEHOLDER.size());
        g_Git.get_value_libgit2(basic_string.c_str(), output, fmt);

        tagInfo += output;
    }
    return tagInfo;
}


void CGitLogListBase::Clear() {
    m_arShownList.SafeRemoveAll();
    DeleteAllItems();

    m_logEntries.ClearAll();
}


void CGitLogListBase::OnDestroy() {
    SafeTerminateThread();
    SafeTerminateAsyncDiffThread();

    int retry = 0;
    while (m_LogCache.SaveCache()) {
        if (retry > 5)
            break;
        Sleep(1000);

        ++retry;

        //if(CMessageBox::Show(nullptr, L"Cannot Save Log Cache to Disk. To retry click yes. To give up click no.", L"TortoiseGit",
        //					MB_YESNO) == IDNO)
        //					break;
    }

    __super::OnDestroy();
}


LRESULT CGitLogListBase::OnLoad(const WPARAM wParam, LPARAM /*lParam*/) {
    CRect rect;
    const int i = static_cast<int>(wParam);
    this->GetItemRect(i, &rect,LVIR_BOUNDS);
    this->InvalidateRect(rect);

    return 0;
}


/**
 * Save column widths to the registry
 */
void CGitLogListBase::SaveColumnWidths() {
    // HACK that graph column is always shown
    if (m_ColumnManager.GetColumnCount() > 0)
        SetColumnWidth(0, m_ColumnManager.GetWidth(0, false));

    __super::SaveColumnWidths();
}


int CGitLogListBase::GetHeadIndex() {
    if (m_HeadHash.IsEmpty())
        return -1;

    for (size_t i = 0; i < m_arShownList.size(); ++i) {
        const GitRev* pRev = m_arShownList.SafeGetAt(i);
        if (pRev) {
            if (pRev->m_CommitHash == m_HeadHash)
                return static_cast<int>(i);
        }
    }
    return -1;
}


void CGitLogListBase::OnFind() {
    if (!m_pFindDialog) {
        m_pFindDialog = new CFindDlg(this);
        m_pFindDialog->Create(this);
    } else {
        m_pFindDialog->SetFocus();
        return;
    }
}


LRESULT CGitLogListBase::OnScrollToMessage(const WPARAM itemToSelect, LPARAM /*lParam*/) {
    if (GetSelectedCount() != 0)
        return 0;

    const CGitHash theSelectedHash = m_lastSelectedHash;
    SetItemState(static_cast<int>(itemToSelect), LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    m_lastSelectedHash = theSelectedHash;

    const int countPerPage = GetCountPerPage();
    EnsureVisible(std::max(0, static_cast<int>(itemToSelect) - countPerPage / 2), FALSE);
    EnsureVisible(std::min(GetItemCount(), static_cast<int>(itemToSelect) + countPerPage / 2), FALSE);
    EnsureVisible(static_cast<int>(itemToSelect), FALSE);
    return 0;
}


LRESULT CGitLogListBase::OnScrollToRef(const WPARAM wParam, LPARAM /*lParam*/) {
    const std::wstring* ref = reinterpret_cast<const std::wstring*>(wParam);
    if (!ref || ref->empty())
        return 1;

    const bool bShift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

    CGitHash hash;
    if (g_Git.GetHash(hash, (*ref + L"^{}").c_str())) // add ^{} in order to get the correct SHA-1 (especially for signed tags)
        MessageBox(g_Git.GetGitLastErr((L"Could not get hash of ref \"" + *ref + L"^{}\".").c_str()), L"TortoiseGit", MB_ICONERROR);

    if (hash.IsEmpty())
        return 1;

    bool bFound = false;
    const int cnt = static_cast<int>(m_arShownList.size());
    int i;
    for (i = 0; i < cnt; ++i) {
        const GitRev* pLogEntry = m_arShownList.SafeGetAt(i);
        if (pLogEntry && pLogEntry->m_CommitHash == hash) {
            bFound = true;
            break;
        }
    }
    if (!bFound)
        return 1;

    EnsureVisible(i, FALSE);
    if (!bShift) {
        SetItemState(GetSelectionMark(), 0, LVIS_SELECTED);
        SetItemState(i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        SetSelectionMark(i);
    } else {
        const GitRev* pLogEntry = m_arShownList.SafeGetAt(i);
        if (pLogEntry)
            m_highlight = pLogEntry->m_CommitHash;
    }
    Invalidate();
    UpdateData(FALSE);

    return 0;
}


LRESULT CGitLogListBase::OnFindDialogMessage(WPARAM /*wParam*/, LPARAM /*lParam*/) {
    ASSERT(m_pFindDialog);
    bool bFound = false;
    int i = 0;

    if (m_pFindDialog->IsTerminating()) {
        // invalidate the handle identifying the dialog box.
        m_pFindDialog = nullptr;
        return 0;
    }

    const int cnt = static_cast<int>(m_arShownList.size());
    const bool bShift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

    if (m_pFindDialog->IsRef()) {
        CString str;
        str = m_pFindDialog->GetFindString();

        CGitHash hash;

        if (!str.IsEmpty()) {
            if (g_Git.GetHash(hash, str + L"^{}")) // add ^{} in order to get the correct SHA-1 (especially for signed tags)
                MessageBox(g_Git.GetGitLastErr(L"Could not get hash of ref \"" + str + L"^{}\"."), L"TortoiseGit", MB_ICONERROR);
        }

        if (!hash.IsEmpty()) {
            for (i = 0; i < cnt; ++i) {
                const GitRev* pLogEntry = m_arShownList.SafeGetAt(i);
                if (pLogEntry && pLogEntry->m_CommitHash == hash) {
                    bFound = true;
                    break;
                }
            }
        }
        if (!bFound) {
            m_pFindDialog->FlashWindowEx(FLASHW_ALL, 2, 100);
            return 0;
        }
    }

    if (m_pFindDialog->FindNext() && !bFound) {
        //read data from dialog
        const auto filter = CFilterHelper{m_pFindDialog->GetFindString(), m_pFindDialog->Regex(), LOGFILTER_ALL, m_pFindDialog->MatchCase() == TRUE};

        const auto hashMapSharedPtr{m_HashMap.load()};
        const auto& hashMap = *hashMapSharedPtr;

        for (i = m_nSearchIndex + 1; ; ++i) {
            if (i >= cnt) {
                i = 0;
                m_pFindDialog->FlashWindowEx(FLASHW_ALL, 2, 100);
            }
            if (m_nSearchIndex >= 0) {
                if (i == m_nSearchIndex) {
                    ::MessageBeep(0xFFFFFFFF);
                    m_pFindDialog->FlashWindowEx(FLASHW_ALL, 3, 100);
                    break;
                }
            }

            if (FilterAccepts(filter, m_arShownList.SafeGetAt(i), this, hashMap)) {
                bFound = true;
                break;
            }
        }
    } // if(m_pFindDialog->FindNext())

    if (bFound) {
        m_nSearchIndex = i;
        EnsureVisible(i, FALSE);
        if (!bShift) {
            SetItemState(GetSelectionMark(), 0, LVIS_SELECTED);
            SetItemState(i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            SetSelectionMark(i);
        } else {
            const GitRev* pLogEntry = m_arShownList.SafeGetAt(i);
            if (pLogEntry)
                m_highlight = pLogEntry->m_CommitHash;
        }
        Invalidate();
        //FillLogMessageCtrl();
        UpdateData(FALSE);
    }

    return 0;
}


INT_PTR CGitLogListBase::OnToolHitTest(const CPoint point, TOOLINFO* pTI) const {
    LVHITTESTINFO lvhitTestInfo;

    lvhitTestInfo.pt = point;

    const int nItem = ListView_SubItemHitTest(m_hWnd, &lvhitTestInfo);
    const int nSubItem = lvhitTestInfo.iSubItem;

    const UINT nFlags = lvhitTestInfo.flags;

    // nFlags is 0 if the SubItemHitTest fails
    // Therefore, 0 & <anything> will equal false
    if (nFlags & LVHT_ONITEM) {
        // Get the client area occupied by this control
        RECT rcClient;
        GetClientRect(&rcClient);

        // Fill in the TOOLINFO structure
        pTI->hwnd = m_hWnd;
        pTI->uId = static_cast<UINT>((nItem << 10) + (nSubItem & 0x3ff) + 1);
        pTI->lpszText = LPSTR_TEXTCALLBACK;
        pTI->rect = rcClient;

        return pTI->uId; // By returning a unique value per listItem,
        // we ensure that when the mouse moves over another list item,
        // the tooltip will change
    } else {
        // Otherwise, we aren't interested, so let the message propagate
        return -1;
    }
}


BOOL CGitLogListBase::OnToolTipText(UINT /*id*/, NMHDR* pNMHDR, LRESULT* pResult) {
    const auto pTTTA = reinterpret_cast<TOOLTIPTEXTA*>(pNMHDR);
    const auto pTTTW = reinterpret_cast<TOOLTIPTEXTW*>(pNMHDR);

    *pResult = 0;

    // Ignore messages from the built in tooltip, we are processing them internally
    if ((pNMHDR->idFrom == reinterpret_cast<UINT_PTR>(m_hWnd)) &&
        (((pNMHDR->code == TTN_NEEDTEXTA) && (pTTTA->uFlags & TTF_IDISHWND)) ||
            ((pNMHDR->code == TTN_NEEDTEXTW) && (pTTTW->uFlags & TTF_IDISHWND))))
        return FALSE;

    // Get the mouse position
    const MSG* pMessage = GetCurrentMessage();

    CPoint pt;
    pt = pMessage->pt;
    ScreenToClient(&pt);

    // Check if the point falls onto a list item
    LVHITTESTINFO lvhitTestInfo;
    lvhitTestInfo.pt = pt;

    const int nItem = SubItemHitTest(&lvhitTestInfo);

    if (lvhitTestInfo.flags & LVHT_ONITEM) {
        // Get branch description first
        CString strTipText;
        if (lvhitTestInfo.iSubItem == LOGLIST_MESSAGE) {
            CString branch;
            TGitH::REF_TYPE type = TGitH::REF_TYPE::LOCAL_BRANCH;
            const auto hashMap{m_HashMap.load()};
            if (IsMouseOnRefLabel(m_arShownList.SafeGetAt(nItem), lvhitTestInfo.pt, type, *hashMap.get(), &branch)) {
                std::map<std::wstring, std::wstring> descriptions;
                g_Git.GetBranchDescriptions(descriptions);
                if (const auto it = descriptions.find(std::wstring(branch)); it != descriptions.cend()) {
                    strTipText.LoadString(IDS_DESCRIPTION);
                    strTipText += L":\n";
                    strTipText += it->second.c_str();
                }
            }
        }

        bool followMousePos = false;
        if (!strTipText.IsEmpty())
            followMousePos = true;
        else
            strTipText = GetToolTipText(nItem, lvhitTestInfo.iSubItem);
        if (strTipText.IsEmpty())
            return FALSE;

        // we want multiline tooltips
        ::SendMessage(pNMHDR->hwndFrom, TTM_SETMAXTIPWIDTH, 0, SHRT_MAX);

        if (strTipText.GetLength() >= _countof(m_wszTip)) {
            strTipText.Truncate(_countof(m_wszTip) - 1 - 3);
            strTipText += L"...";
        }
        wcsncpy_s(m_wszTip, strTipText, _TRUNCATE);
        // handle Unicode as well as non-Unicode requests
        if (pNMHDR->code == TTN_NEEDTEXTA) {
            pTTTA->hinst = nullptr;
            pTTTA->lpszText = m_szTip;
            ::WideCharToMultiByte(CP_ACP, 0, m_wszTip, -1, m_szTip, 8192, nullptr, nullptr);
        } else {
            pTTTW->hinst = nullptr;
            pTTTW->lpszText = m_wszTip;
        }

        CRect rect;
        GetSubItemRect(nItem, lvhitTestInfo.iSubItem, LVIR_LABEL, rect);
        if (followMousePos)
            rect.MoveToXY(pt.x, pt.y + CDPIAware::Instance().ScaleY(GetSafeHwnd(), 18)); // 18: to act like a normal tooltip
        ClientToScreen(rect);
        ::SetWindowPos(pNMHDR->hwndFrom, HWND_TOP, rect.left, rect.top, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOOWNERZORDER);

        return TRUE; // We found a tool tip,
        // tell the framework this message has been handled
    }

    return FALSE; // We didn't handle the message,
    // let the framework continue propagating the message
}


CString CGitLogListBase::GetToolTipText(const int nItem, const int nSubItem) {
    if (nSubItem == LOGLIST_MESSAGE && !m_bTagsBranchesOnRightSide) {
        GitRevLoglist* pLogEntry = m_arShownList.SafeGetAt(nItem);
        if (pLogEntry == nullptr)
            return CString();
        const auto hashMap{m_HashMap.load()};
        if (hashMap->find(pLogEntry->m_CommitHash) == hashMap->cend() && !m_submoduleInfo.AnyMatches(pLogEntry->m_CommitHash))
            return CString();
        return pLogEntry->GetSubject();
    } else if (nSubItem == LOGLIST_DATE && m_bRelativeTimes) {
        GitRevLoglist* pLogEntry = m_arShownList.SafeGetAt(nItem);
        if (pLogEntry == nullptr)
            return CString();
        return CLoglistUtils::FormatDateAndTime(pLogEntry->GetAuthorDate(), m_DateFormat, true, false);
    } else if (nSubItem == LOGLIST_COMMIT_DATE && m_bRelativeTimes) {
        GitRevLoglist* pLogEntry = m_arShownList.SafeGetAt(nItem);
        if (pLogEntry == nullptr)
            return CString();
        return CLoglistUtils::FormatDateAndTime(pLogEntry->GetCommitterDate(), m_DateFormat, true, false);
    } else if (nSubItem == LOGLIST_ACTION) {
        GitRevLoglist* pLogEntry = m_arShownList.SafeGetAt(nItem);
        if (pLogEntry == nullptr)
            return CString();

        const int actions = pLogEntry->GetAction(this);
        if (!pLogEntry->m_IsDiffFiles)
            return CString(MAKEINTRESOURCE(IDS_PROC_LOG_FETCHINGFILES));
        else if (pLogEntry->m_IsDiffFiles == 2)
            return CString(MAKEINTRESOURCE(IDS_PROC_LOG_FETCHFILESERROR));

        CString actionText;
        if (actions & TGitPath::Actions::LOGACTIONS_MODIFIED)
            actionText += TGitPath::GetActionName(TGitPath::Actions::LOGACTIONS_MODIFIED).c_str();

        if (actions & TGitPath::Actions::LOGACTIONS_ADDED) {
            if (!actionText.IsEmpty())
                actionText += L"\r\n";
            actionText += TGitPath::GetActionName(TGitPath::Actions::LOGACTIONS_ADDED).c_str();
        }

        if (actions & TGitPath::Actions::LOGACTIONS_DELETED) {
            if (!actionText.IsEmpty())
                actionText += L"\r\n";
            actionText += TGitPath::GetActionName(TGitPath::Actions::LOGACTIONS_DELETED).c_str();
        }

        if (actions & TGitPath::Actions::LOGACTIONS_REPLACED) {
            if (!actionText.IsEmpty())
                actionText += L"\r\n";
            actionText += TGitPath::GetActionName(TGitPath::Actions::LOGACTIONS_REPLACED).c_str();
        }

        if (actions & TGitPath::Actions::LOGACTIONS_UNMERGED) {
            if (!actionText.IsEmpty())
                actionText += L"\r\n";
            actionText += TGitPath::GetActionName(TGitPath::Actions::LOGACTIONS_UNMERGED).c_str();
        }

        if (!actionText.IsEmpty()) {
            const CString sTitle(MAKEINTRESOURCE(IDS_LOG_ACTIONS));
            return sTitle + L":\r\n" + actionText;
        }
    }
    return CString();
}


bool CGitLogListBase::IsMouseOnRefLabelFromPopupMenu(const GitRevLoglist* pLogEntry,
                                                     const CPoint& point,
                                                     TGitH::REF_TYPE& type,
                                                     const MAP_HASH_NAME& hashMap,
                                                     CString* pShortname /*nullptr*/,
                                                     size_t* pIndex /*nullptr*/) {
    POINT pt = point;
    ScreenToClient(&pt);
    return IsMouseOnRefLabel(pLogEntry, pt, type, hashMap, pShortname, pIndex);
}


bool CGitLogListBase::IsMouseOnRefLabel(const GitRevLoglist* pLogEntry,
                                        const POINT& pt,
                                        TGitH::REF_TYPE& type,
                                        const MAP_HASH_NAME& hashMap,
                                        CString* pShortname /*nullptr*/,
                                        size_t* pIndex /*nullptr*/) {
    if (!pLogEntry)
        return false;

    const auto refList = hashMap.find(pLogEntry->m_CommitHash);
    if (refList == hashMap.cend())
        return false;

    for (size_t i = 0; i < refList->second.size(); ++i) {
        const auto labelpos = m_RefLabelPosMap.find(refList->second[i].c_str());
        if (labelpos == m_RefLabelPosMap.cend() || !labelpos->second.PtInRect(pt))
            continue;

        TGitH::REF_TYPE foundType;
        if (pShortname)
            *pShortname = TGitH::GetShortName(refList->second[i].c_str(), &foundType);
        else
            TGitH::GetShortName(refList->second[i].c_str(), &foundType);
        if (foundType != type && type != TGitH::REF_TYPE::UNKNOWN)
            return false;

        type = foundType;
        if (pIndex)
            *pIndex = i;
        return true;
    }
    return false;
}


void CGitLogListBase::OnBeginDrag(NMHDR* /*pnmhdr*/, LRESULT* pResult) {
    *pResult = 0;

    if (!m_bDragndropEnabled || GetSelectedCount() == 0 || !IsSelectionContinuous())
        return;

    m_bDragging = true;
    m_nDropIndex = -1;
    m_nDropMarkerLast = -1;
    m_nDropMarkerLastHot = GetHotItem();
    SetCapture();
}


void CGitLogListBase::OnMouseMove(const UINT nFlags, const CPoint point) {
    __super::OnMouseMove(nFlags, point);

    if (!m_bDragging)
        return;

    CPoint dropPoint = point;
    ClientToScreen(&dropPoint);

    if (WindowFromPoint(dropPoint) != this) {
        SetCursor(LoadCursor(nullptr, IDC_NO));
        m_nDropIndex = -1;
        DrawDropInsertMarker(m_nDropIndex);
        return;
    }

    SetCursor(LoadCursor(nullptr, IDC_ARROW));
    ScreenToClient(&dropPoint);

    dropPoint.y += 10;
    m_nDropIndex = HitTest(dropPoint);

    if (m_nDropIndex == -1) // might be last item, allow to move past last item
    {
        dropPoint.y -= 10;
        m_nDropIndex = HitTest(dropPoint);
        if (m_nDropIndex != -1)
            m_nDropIndex = GetItemCount();
    }

    POSITION pos = GetFirstSelectedItemPosition();
    const int first = GetNextSelectedItem(pos);
    int last = first;
    while (pos)
        last = GetNextSelectedItem(pos);
    if (m_nDropIndex == -1 || (m_nDropIndex >= first && m_nDropIndex - 1 <= last)) {
        SetCursor(LoadCursor(nullptr, IDC_NO));
        m_nDropIndex = -1;
    }

    // handle auto scrolling
    const int hotItem = GetHotItem();
    const int topindex = GetTopIndex();
    if (hotItem == topindex && hotItem != 0)
        EnsureVisible(hotItem - 1, FALSE);
    else if (hotItem >= topindex + GetCountPerPage() - 1 && hotItem + 1 < GetItemCount())
        EnsureVisible(hotItem + 1, FALSE);

    DrawDropInsertMarker(m_nDropIndex);
}


void CGitLogListBase::OnLButtonUp(const UINT nFlags, const CPoint point) {
    if (m_bDragging) {
        ::ReleaseCapture();
        SetCursor(LoadCursor(nullptr, IDC_HAND));
        m_bDragging = false;

        CRect rect;
        GetItemRect(m_nDropMarkerLast, &rect, 0);
        rect.bottom = rect.top + 2;
        rect.top -= 2;
        InvalidateRect(&rect, 0);

        CPoint pt(point);
        ClientToScreen(&pt);
        if (WindowFromPoint(pt) == this && m_nDropIndex != -1)
            GetParent()->PostMessage(MSG_COMMITS_REORDERED, m_nDropIndex, 0);
    }

    __super::OnLButtonUp(nFlags, point);
}


void CGitLogListBase::DrawDropInsertMarker(const int nIndex) {
    if (m_nDropMarkerLast != nIndex) {
        CRect rect;
        if (GetItemRect(m_nDropMarkerLast, &rect, 0)) {
            rect.bottom = rect.top + 2;
            rect.top -= 2;
            InvalidateRect(&rect, 0);
        } else if (m_nDropMarkerLast == GetItemCount())
            DrawDropInsertMarkerLine(m_nDropMarkerLast); // double painting = removal
        m_nDropMarkerLast = nIndex;

        if (nIndex < 0)
            return;

        DrawDropInsertMarkerLine(m_nDropMarkerLast);
    } else if (m_nDropMarkerLastHot != GetHotItem()) {
        m_nDropMarkerLastHot = GetHotItem();
        m_nDropMarkerLast = -1;
    }
}


void CGitLogListBase::DrawDropInsertMarkerLine(const int nIndex) {
    CBrush* pBrush = CDC::GetHalftoneBrush();
    CDC* pDC = GetDC();

    CRect rect;
    if (nIndex < GetItemCount()) {
        GetItemRect(nIndex, &rect, 0);
        rect.bottom = rect.top + 2;
        rect.top -= 2;
    } else {
        GetItemRect(nIndex - 1, &rect, 0);
        rect.top = rect.bottom - 2;
        rect.bottom += 2;
    }

    CBrush* pBrushOld = pDC->SelectObject(pBrush);
    pDC->PatBlt(rect.left, rect.top, rect.Width(), rect.Height(), PATINVERT);
    pDC->SelectObject(pBrushOld);

    ReleaseDC(pDC);
}


ULONG CGitLogListBase::GetGestureStatus(CPoint /*ptTouch*/) {
    return 0;
}


bool CGitLogListBase::DrawListItemWithMatchesIfEnabled(const std::int32_t selectedFilter, NMLVCUSTOMDRAW* pLVCD, LRESULT* pResult) {
    const auto filter = m_LogFilter.Snapshot();
    if ((filter.GetSelectedFilters() & selectedFilter) && filter.IsFilterActive()) {
        CRect rect;
        GetSubItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), pLVCD->iSubItem, LVIR_BOUNDS, rect);

        FillBackGround(pLVCD->nmcd.hdc, pLVCD->nmcd.dwItemSpec, rect);

        *pResult = DrawListItemWithMatches(filter, *this, pLVCD);
        return true;
    }
    return false;
}


ThemeAPI::unique_htheme get_value(const CListCtrl& listCtrl, NMLVCUSTOMDRAW* pLVCD, const CString& text, CRect& rect, int& txtState) {
    rect = pLVCD->nmcd.rc;

    // find the margin where the text label starts
    CRect labelRC;
    CRect boundsRC;
    CRect iconRC;
    listCtrl.GetItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), &labelRC, LVIR_LABEL);
    listCtrl.GetItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), &iconRC, LVIR_ICON);
    listCtrl.GetItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), &boundsRC, LVIR_BOUNDS);

    int leftmargin = labelRC.left - boundsRC.left;
    if (pLVCD->iSubItem)
        leftmargin -= iconRC.Width();

    if (pLVCD->iSubItem != 0)
        listCtrl.GetSubItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), pLVCD->iSubItem, LVIR_BOUNDS, rect);

    ThemeAPI::unique_htheme hTheme;
    int borderWidth = 0;
    if (IsAppThemed()) {
        hTheme = ThemeAPI::OpenThemeData(listCtrl.m_hWnd, L"Explorer::ListView;ListView");
        std::ignore = GetThemeMetric(hTheme.get(), pLVCD->nmcd.hdc, LVP_LISTITEM, LISS_NORMAL, TMT_BORDERSIZE, &borderWidth);
    } else {
        borderWidth = GetSystemMetrics(SM_CXBORDER);
    }

    if (listCtrl.GetExtendedStyle() & LVS_EX_CHECKBOXES) {
        // I'm not very happy about this fixed margin here
        // but I haven't found a way to ask the system what
        // the margin really is.
        // At least it works on XP/Vista/win7/win8, and even with
        // increased font sizes
        leftmargin = 4;
    }

    LVITEM item = {};
    item.iItem = static_cast<int>(pLVCD->nmcd.dwItemSpec);
    item.iSubItem = 0;
    item.mask = LVIF_IMAGE | LVIF_STATE;
    item.stateMask = static_cast<UINT>(-1);
    listCtrl.GetItem(&item);

    txtState = LISS_NORMAL;
    if (!hTheme) {
        HBRUSH brush = nullptr;
        if (item.state & LVIS_SELECTED) {
            if (::GetFocus() == listCtrl.GetSafeHwnd()) {
                brush = ::CreateSolidBrush(::GetSysColor(COLOR_HIGHLIGHT));
                pLVCD->clrText = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
            } else {
                brush = ::CreateSolidBrush(::GetSysColor(COLOR_BTNFACE));
                pLVCD->clrText = CTheme::Instance().IsDarkTheme() ? CTheme::darkTextColor : GetSysColor(COLOR_WINDOWTEXT);;
            }
        } else {
            brush = ::CreateSolidBrush(::GetSysColor(COLOR_WINDOW));
        }
        CRect my;
        listCtrl.GetSubItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), pLVCD->iSubItem, LVIR_LABEL, my);
        ::FillRect(pLVCD->nmcd.hdc, my, brush);
        ::DeleteObject(brush);
    } else {
        if (listCtrl.GetHotItem() == static_cast<int>(pLVCD->nmcd.dwItemSpec)) {
            if (item.state & LVIS_SELECTED)
                txtState = LISS_HOTSELECTED;
            else
                txtState = LISS_HOT;
        } else if (item.state & LVIS_SELECTED) {
            if (::GetFocus() == listCtrl.GetSafeHwnd())
                txtState = LISS_SELECTED;
            else
                txtState = LISS_SELECTEDNOTFOCUS;
        }

        if (IsThemeBackgroundPartiallyTransparent(hTheme.get(), LVP_LISTDETAIL, txtState)) {
            std::ignore = DrawThemeParentBackground(listCtrl.m_hWnd, pLVCD->nmcd.hdc, &rect);
        } else {
            HBRUSH brush = ::CreateSolidBrush(pLVCD->clrTextBk);
            ::FillRect(pLVCD->nmcd.hdc, rect, brush);
            ::DeleteObject(brush);
        }
        if (txtState != LISS_NORMAL) {
            CRect my;
            listCtrl.GetSubItemRect(static_cast<int>(pLVCD->nmcd.dwItemSpec), pLVCD->iSubItem, LVIR_LABEL, my);
            if (pLVCD->iSubItem == 0) {
                // also fill the icon part of the line
                my.top = 0;
                my.left = 0;
            }

            // calculate background for rect of whole line, but limit redrawing to SubItem rect
            std::ignore = DrawThemeBackground(hTheme.get(), pLVCD->nmcd.hdc, LVP_LISTITEM, txtState, boundsRC, my);
        }
    }

    // draw the icon for the first column
    if (pLVCD->iSubItem == 0) {
        rect = boundsRC;
        rect.right = rect.left + listCtrl.GetColumnWidth(0);
        rect.left = iconRC.left;

        if (item.iImage >= 0) {
            POINT pt;
            pt.x = rect.left;
            pt.y = rect.top;
            CDC dc;
            dc.Attach(pLVCD->nmcd.hdc);
            int style = ILD_TRANSPARENT;
            if (!hTheme) {
                auto* whitebrush = ::CreateSolidBrush(::GetSysColor(COLOR_WINDOW));
                ::FillRect(dc, iconRC, whitebrush);
                ::DeleteObject(whitebrush);
                if (item.state & LVIS_SELECTED) {
                    if (::GetFocus() == listCtrl.GetSafeHwnd())
                        style = ILD_SELECTED;
                    else
                        style = ILD_FOCUS;
                }
            }
            listCtrl.GetImageList(LVSIL_SMALL)->Draw(&dc, item.iImage, pt, style);
            dc.Detach();
            leftmargin -= iconRC.left;
        } else {
            RECT irc = boundsRC;
            irc.left += borderWidth;
            irc.right = iconRC.left;

            int state = 0;
            if (item.state & LVIS_SELECTED) {
                if (listCtrl.GetHotItem() == item.iItem)
                    state = CBS_CHECKEDHOT;
                else
                    state = CBS_CHECKEDNORMAL;
            } else {
                if (listCtrl.GetHotItem() == item.iItem)
                    state = CBS_UNCHECKEDHOT;
            }
            if (state && (listCtrl.GetExtendedStyle() & LVS_EX_CHECKBOXES)) {
                auto hTheme2 = ThemeAPI::OpenThemeData(listCtrl.m_hWnd, L"BUTTON");
                std::ignore = DrawThemeBackground(hTheme2.get(), pLVCD->nmcd.hdc, BP_CHECKBOX, state, &irc, NULL);
            }
        }
    }
    InflateRect(&rect, -(2 * borderWidth), 0);

    rect.left += leftmargin;
    RECT rc = rect;

    // is the column left- or right-aligned? (we don't handle centered (yet))
    LVCOLUMN Column;
    Column.mask = LVCF_FMT;
    listCtrl.GetColumn(pLVCD->iSubItem, &Column);
    if (Column.fmt & LVCFMT_RIGHT) {
        DrawText(pLVCD->nmcd.hdc, text, -1, &rc, DT_CALCRECT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        rect.left = rect.right - (rc.right - rc.left);
        if (!hTheme) {
            rect.left += 2 * borderWidth;
            rect.right += 2 * borderWidth;
        }
    }
    return std::move(hTheme);
}


LRESULT CGitLogListBase::DrawListItemWithMatches(const CFilterHelper& filter, const CListCtrl& listCtrl, NMLVCUSTOMDRAW* pLVCD) {
    const CString text = static_cast<LPCWSTR>(listCtrl.GetItemText(static_cast<int>(pLVCD->nmcd.dwItemSpec), pLVCD->iSubItem));
    if (text.IsEmpty())
        return CDRF_DODEFAULT;

    char_range_vector ranges;
    filter.GetMatchRanges(ranges, text, 0);
    if (ranges.empty())
        return CDRF_DODEFAULT;


    CRect rect;
    int txtState{};
    auto hTheme = get_value(listCtrl, pLVCD, text, rect, txtState);

    DrawListItemWithMatchesRect(pLVCD, ranges, rect, text, hTheme.get(), txtState);

    return CDRF_SKIPDEFAULT;
}


void CGitLogListBase::OnSize(const UINT nType, const int cx, const int cy) {
    __super::OnSize(nType, cx, cy);
    m_nCacheItemsPerPage = GetCountPerPage();
}



}
export using namespace GitLogList;
// NOLINTEND(*-convert-member-functions-to-static,*-function-cognitive-complexity)
