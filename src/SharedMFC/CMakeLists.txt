add_library(SharedMFC STATIC)

target_precompile_headers(SharedMFC PRIVATE stdafx.h)

target_sources(SharedMFC
    PRIVATE
        ResText/codecvt.cpp
        ResText/POFile.cpp
        ResText/ResModule.cpp
        ResText/ResText.cpp
        ResText/Utils.cpp

        Utils/BranchCombox.h
        Utils/BstrSafeVector.h
        Utils/ChooseVersion.cpp
        Utils/ChooseVersion.h
        Utils/EnableStagingTypes.h
        Utils/FileTextLines.cpp
        Utils/SysImageList.cpp

        # MFC controls the shared library itself uses (FindDlg, GitLogListBase, GravatarPictureBox,
        # TortoiseProc.ixx); compiled once here so every MFC app links them. Sources stay in MiscUI.
        MiscUI/AnimationManager.cpp
        MiscUI/HistoryCombo.cpp
        MiscUI/Picture.cpp
        MiscUI/BufferDC.cpp
        MiscUI/LinkControl.cpp
        MiscUI/MyGraph.cpp
        MiscUI/RegexEdit.cpp
        MiscUI/SVG.cpp
        MiscUI/SplitterControl.cpp
        MiscUI/WaterEffect.cpp

        TreePropSheet/PropPageFrame.cpp
        TreePropSheet/PropPageFrameDefault.cpp
        TreePropSheet/TreePropSheet.cpp
)

target_sources(SharedMFC
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS .
        FILES

)

target_include_directories(SharedMFC
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(SharedMFC
    PUBLIC
        gitdll
        libtgit
        ResizableLib

    PRIVATE
        imm32
        msimg32
        ole32
        oleaut32
        comdlg32
        winhttp
        rpcrt4
        gdi32
        crypt32

        IBugTraqProvider # MIDL header; also orders the MIDL step before our compiles
)

target_sources(SharedMFC
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/modules"
    FILES
        modules/AppHelp.ixx
        modules/AppUtils.Conflicts.ixx		# GetConflictTitles: repository state, no UI; below the controls
        modules/AppUtils.Launch.ixx
        modules/AppUtils.Window.ixx
        modules/AppUtils.Workflow.ixx
        modules/AppUtils.WorkingTree.ixx
        modules/AutoTextTestDlg.ixx
        modules/BrowseFolder.ixx
        modules/BrowseRefsDlg.ixx
        modules/BrowseRefsDlgFilter.ixx
        modules/ColumnManager.ixx
        modules/CommitDlg.ixx
        modules/CommitIsOnRefsDlg.ixx
        modules/ConfigureGitExe.ixx
        modules/FileDiffDlg.ixx
        modules/FilterHelper.ixx
        modules/FindDlg.ixx
        modules/Git2Prompts.ixx		# libgit2 credential/certificate prompts; above the dialogs, installed by the app
        modules/GitLogListBase.ixx
        modules/GitLogList.ixx
        modules/GitProgressList.ixx
        modules/GitRefCompareList.ixx
        modules/GitRevLoglist.ixx
        modules/GitStatusListCtrl.ixx
        modules/GitTagCompareList.ixx
        modules/HintCtrl.ixx
        modules/HistoryDlg.ixx
        modules/Hooks.ixx
        modules/IconBitmapUtils.ixx
        modules/IconExtractor.ixx
        modules/IconMenu.ixx
        modules/ItemIDList.ixx		# TortoiseShell's PIDL helper
        modules/LogDlg.ixx		# CLogDlg, the class; its bodies are the implementation unit Utils/LogDlg.cpp
        modules/LogDlgFileFilter.ixx
        modules/LogListActions.ixx		# what GitLogList hands up: rebase, commit and which-refs dialogs
        modules/MassiveGitTask.ixx
        modules/MenuButton.ixx
        modules/MenuInfo.ixx		# module MenuItem: TortoiseShell's context menu table; TortoiseProc's settings pages read it
        modules/MessageBox.ixx
        modules/ProgressDlg.ixx
        modules/ProgressTypes.ixx		# GitProgressAutoClose, PostCmd*: shared by ProgressDlg, GitProgressDlg and GitProgressList
        modules/ProjectProperties.ixx
        modules/RefLoglist.ixx
        modules/ResizableColumnsListCtrl.ixx
        modules/SciEdit.ixx
        modules/SettingGitCredential.ixx
        modules/StandAloneDlg.ixx
        modules/StatusListActions.ixx	# what GitStatusListCtrl hands up: progress dialogs, ignore/conflict workflows
        modules/SyncDlg.ixx
        modules/SysProgressDlg.ixx
        modules/ThemeControls.ixx
        modules/Tooltip.ixx
        modules/TortoiseProc.ixx
        modules/UpdateDownloader.ixx
        modules/wil_MFC.ixx
        modules/utils/LogDataVector.ixx
        modules/MiscUI/FileDropEdit.ixx
        modules/MiscUI/FilterEdit.ixx
        modules/MiscUI/ACEdit.ixx
        modules/MiscUI/ACListWnd.ixx
        modules/RefLogDlg.ixx
        modules/GitDiff.ixx
)
target_sources(SharedMFC
    PUBLIC
        FILE_SET CXX_MODULES
        BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/Settings"
    FILES
        Settings/SettingsPropPage.ixx
)

# Module implementation units: a .cpp whose first declaration is `module X;` (after an
# optional GMF). Plain PRIVATE sources, never in the CXX_MODULES file set - nothing imports
# them. They hold the bodies that must import modules sitting above X's interface, which
# the interface itself cannot import without a cycle.
target_sources(SharedMFC
    PRIVATE
        modules/leafs/AppUtils.Workflow.cpp	# AppUtils.Workflow: Commit, which opens CCommitDlg
        modules/leafs/BrowseRefsDlg.cpp		# FileDiffDlg: ClickRevButton, which opens BrowseRefsDlg (it constructs a CFileDiffDlg)
        modules/leafs/CommitIsOnRefsDlg.cpp	# FileDiffDlg: ClickRevButton, which opens BrowseRefsDlg (it constructs a CFileDiffDlg)
        modules/leafs/FileDiffDlg.cpp		# FileDiffDlg: ClickRevButton, which opens BrowseRefsDlg (it constructs a CFileDiffDlg)
        modules/leafs/GitLogListAction.cpp	# GitLogList: ContextMenuAction, which runs AppUtils.Workflow
        modules/leafs/LogDlg.cpp			# LogDlg: CLogDlg's bodies, which wire LogListActions -> CommitDlg -> CLogDlg
)


# Moved from TortoiseProc
# PRIVATE: PUBLIC plain sources would make every consumer (TortoiseShell,
# TortoiseProc, TortoiseGitBlame) compile all of these again itself.
target_sources(SharedMFC
    PRIVATE
        ProtoModules/AboutDlg.cpp
        ProtoModules/AboutDlg.h
        ProtoModules/AddDlg.cpp
        ProtoModules/AddDlg.h
        ProtoModules/AddRemoteDlg.cpp
        ProtoModules/AddRemoteDlg.h
        ProtoModules/BisectStartDlg.cpp
        ProtoModules/BisectStartDlg.h
        ProtoModules/BugtraqRegexTestDlg.cpp
        ProtoModules/BugtraqRegexTestDlg.h
        ProtoModules/COMError.cpp
        ProtoModules/COMError.h
        ProtoModules/ChangedDlg.cpp
        ProtoModules/ChangedDlg.h
        ProtoModules/CheckCertificateDlg.cpp
        ProtoModules/CheckCertificateDlg.h
        ProtoModules/CheckForUpdatesDlg.cpp
        ProtoModules/CheckForUpdatesDlg.h
        ProtoModules/CleanTypeDlg.cpp
        ProtoModules/CleanTypeDlg.h
        ProtoModules/CloneDlg.cpp
        ProtoModules/CloneDlg.h
        ProtoModules/CreateBranchTagDlg.cpp
        ProtoModules/CreateBranchTagDlg.h
        ProtoModules/CreateChangelistDlg.cpp
        ProtoModules/CreateChangelistDlg.h
        ProtoModules/CreateRepoDlg.cpp
        ProtoModules/CreateRepoDlg.h
        ProtoModules/CreateWorktreeDlg.cpp
        ProtoModules/CreateWorktreeDlg.h
        ProtoModules/DeleteConflictDlg.cpp
        ProtoModules/DeleteConflictDlg.h
        ProtoModules/DeleteRemoteTagDlg.cpp
        ProtoModules/DeleteRemoteTagDlg.h
        ProtoModules/DiffLinesForStaging.cpp
        ProtoModules/DiffLinesForStaging.h
        ProtoModules/EditWordBreak.cpp
        ProtoModules/EditWordBreak.h
        ProtoModules/ExportDlg.cpp
        ProtoModules/ExportDlg.h
        ProtoModules/FindBar.cpp
        ProtoModules/FindBar.h
        ProtoModules/FirstStartWizard.cpp
        ProtoModules/FirstStartWizard.h
        ProtoModules/FirstStartWizardAuthentication.cpp
        ProtoModules/FirstStartWizardAuthentication.h
        ProtoModules/FirstStartWizardBasePage.cpp
        ProtoModules/FirstStartWizardBasePage.h
        ProtoModules/FirstStartWizardGit.cpp
        ProtoModules/FirstStartWizardGit.h
        ProtoModules/FirstStartWizardLanguage.cpp
        ProtoModules/FirstStartWizardLanguage.h
        ProtoModules/FirstStartWizardStart.cpp
        ProtoModules/FirstStartWizardStart.h
        ProtoModules/FirstStartWizardUser.cpp
        ProtoModules/FirstStartWizardUser.h
        ProtoModules/FormatPatchDlg.cpp
        ProtoModules/FormatPatchDlg.h
        ProtoModules/GitCliOutputParser.cpp
        ProtoModules/GitCliOutputParser.h
        ProtoModules/GitProgressDlg.cpp
        ProtoModules/GitProgressDlg.h
        ProtoModules/GitSwitchDlg.cpp
        ProtoModules/GitSwitchDlg.h
        ProtoModules/GravatarPictureBox.cpp
        ProtoModules/GravatarPictureBox.h
        ProtoModules/HyperLink.cpp
        ProtoModules/HyperLink.h
        ProtoModules/IgnoreDlg.cpp
        ProtoModules/IgnoreDlg.h
        ProtoModules/InputDlg.cpp
        ProtoModules/InputDlg.h
        ProtoModules/LFSLocksDlg.cpp
        ProtoModules/LFSLocksDlg.h
        ProtoModules/LogFile.cpp
        ProtoModules/LogFile.h
        ProtoModules/LogOrdering.cpp
        ProtoModules/LogOrdering.h
        ProtoModules/LoglistUtils.cpp
        ProtoModules/LoglistUtils.h
        ProtoModules/MergeAbortDlg.cpp
        ProtoModules/MergeAbortDlg.h
        ProtoModules/MergeDlg.cpp
        ProtoModules/MergeDlg.h
        ProtoModules/PatchViewDlg.cpp
        ProtoModules/PatchViewDlg.h
        ProtoModules/PromptDlg.cpp
        ProtoModules/PromptDlg.h
        ProtoModules/PullFetchDlg.cpp
        ProtoModules/PullFetchDlg.h
        ProtoModules/PushDlg.cpp
        ProtoModules/PushDlg.h
        ProtoModules/RebaseDlg.cpp
        ProtoModules/RebaseDlg.h
        ProtoModules/RenameDlg.cpp
        ProtoModules/RenameDlg.h
        ProtoModules/RepositoryBrowser.cpp
        ProtoModules/RepositoryBrowser.h
        ProtoModules/RequestPullDlg.cpp
        ProtoModules/RequestPullDlg.h
        ProtoModules/ResetDlg.cpp
        ProtoModules/ResetDlg.h
        ProtoModules/ResolveDlg.cpp
        ProtoModules/ResolveDlg.h
        ProtoModules/RevertDlg.cpp
        ProtoModules/RevertDlg.h
        ProtoModules/SelectRemoteRefDlg.cpp
        ProtoModules/SelectRemoteRefDlg.h
        ProtoModules/SimplePrompt.cpp
        ProtoModules/SimplePrompt.h
        ProtoModules/SinglePropSheetDlg.cpp
        ProtoModules/SinglePropSheetDlg.h
        ProtoModules/StagingOperations.cpp
        ProtoModules/StagingOperations.h
        ProtoModules/StashSave.cpp
        ProtoModules/StashSave.h
        ProtoModules/StatGraphDlg.cpp
        ProtoModules/StatGraphDlg.h
        ProtoModules/SubmoduleAddDlg.cpp
        ProtoModules/SubmoduleAddDlg.h
        ProtoModules/SubmoduleDiffDlg.cpp
        ProtoModules/SubmoduleDiffDlg.h
        ProtoModules/SubmoduleResolveConflictDlg.cpp
        ProtoModules/SubmoduleResolveConflictDlg.h
        ProtoModules/SubmoduleUpdateDlg.cpp
        ProtoModules/SubmoduleUpdateDlg.h
        ProtoModules/SyncTabCtrl.cpp
        ProtoModules/SyncTabCtrl.h
        ProtoModules/ThemeMFCVisualManager.cpp
        ProtoModules/ThemeMFCVisualManager.h
        ProtoModules/URLDlg.cpp
        ProtoModules/URLDlg.h
        ProtoModules/UpdateCrypto.cpp
        ProtoModules/UpdateCrypto.h
        ProtoModules/UpdateListCtrl.cpp
        ProtoModules/UpdateListCtrl.h
        ProtoModules/UserPassword.cpp
        ProtoModules/UserPassword.h
        ProtoModules/VersioncheckParser.cpp
        ProtoModules/VersioncheckParser.h
        ProtoModules/WorktreeListDlg.cpp
        ProtoModules/WorktreeListDlg.h
)


# The ProgressCommand implementations GitProgressList runs. Moved from TortoiseProc:
# SharedMFC's own controls, dialogs and workflows (GitStatusListCtrl, SyncDlg,
# AppUtils.Workflow, LFSLocksDlg, ...) include them, and a library must not reach up
# into the executable that links it. The exe's Commands/ still include them as
# "ProgressCommands/X.h", through this directory's FILE_SET base.
target_sources(SharedMFC
    PRIVATE
        ProgressCommands/AddProgressCommand.cpp
        ProgressCommands/AddProgressCommand.h
        ProgressCommands/CloneProgressCommand.cpp
        ProgressCommands/CloneProgressCommand.h
        ProgressCommands/FetchProgressCommand.cpp
        ProgressCommands/FetchProgressCommand.h
        ProgressCommands/LFSSetLockedProgressCommand.cpp
        ProgressCommands/LFSSetLockedProgressCommand.h
        ProgressCommands/RemoteProgressCommand.cpp
        ProgressCommands/RemoteProgressCommand.h
        ProgressCommands/ResetProgressCommand.cpp
        ProgressCommands/ResetProgressCommand.h
        ProgressCommands/ResolveProgressCommand.cpp
        ProgressCommands/ResolveProgressCommand.h
        ProgressCommands/RevertProgressCommand.cpp
        ProgressCommands/RevertProgressCommand.h
)
