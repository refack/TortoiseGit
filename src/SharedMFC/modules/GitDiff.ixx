module;
#include "stdafx.h"
export module GitDiff;

import tgit;
import TortoiseProc;
import AppUtils.Launch;
import AppUtils.Window;
import TGitMessageBox;
import TempFiles;
import ConfigureGitExe;

#include "ProtoModules/SubmoduleDiffDlg.h"



export class CGitDiff {
public:
    CGitDiff() = delete;



    // if you change something here, also update SubmoduleDiffDlg.cpp and SubmoduleResolveConflictDlg.cpp!
    enum class ChangeType {
        Unknown,
        Identical,
        NewSubmodule,
        DeleteSubmodule,
        FastForward,
        Rewind,
        NewerTime,
        OlderTime,
        SameTime
    };



    static void GetSubmoduleChangeType(CGit& subgit, const CGitHash& oldhash, const CGitHash& newhash, bool& oldOK, bool& newOK, ChangeType& changeType,
                                       CString& oldsub, CString& newsub) {
        const int encode = TGitH::GetLogOutputEncode(subgit);
        int oldTime = 0, newTime = 0;

        if (!oldhash.IsEmpty()) {
            CString cmdout, cmderr;
            oldOK = !GitCall::Run({L"git.exe", L"log", L"-n1", L"--pretty=format:%ct %s", std::wstring(oldhash.ToString()), L"--"}, &cmdout, &cmderr, encode);
            // CGit::Run has no codepage; subgit's directory is GitCall's
            if (oldOK) {
                const int pos = cmdout.Find(L' ');
                oldTime = _wtoi(cmdout.Left(pos));
                oldsub = cmdout.Mid(pos + 1);
            } else
                oldsub = cmderr;
        }
        if (!newhash.IsEmpty()) {
            CString cmdout, cmderr;
            newOK = !GitCall::Run({L"git.exe", L"log", L"-n1", L"--pretty=format:%ct %s", std::wstring(newhash.ToString()), L"--"}, &cmdout, &cmderr, encode);
            if (newOK) {
                const int pos = cmdout.Find(L' ');
                newTime = _wtoi(cmdout.Left(pos));
                newsub = cmdout.Mid(pos + 1);
            } else
                newsub = cmderr;
        }

        if (oldhash.IsEmpty()) {
            oldOK = true;
            changeType = ChangeType::NewSubmodule;
        } else if (newhash.IsEmpty()) {
            newOK = true;
            changeType = ChangeType::DeleteSubmodule;
        } else if (oldhash != newhash) {
            const bool ffNewer = subgit.IsFastForward(CString((oldhash.ToString()).c_str()), CString((newhash.ToString()).c_str()));
            if (!ffNewer) {
                const bool ffOlder = subgit.IsFastForward(CString((newhash.ToString()).c_str()), CString((oldhash.ToString()).c_str()));
                if (!ffOlder) {
                    if (newTime > oldTime)
                        changeType = ChangeType::NewerTime;
                    else if (newTime < oldTime)
                        changeType = ChangeType::OlderTime;
                    else
                        changeType = ChangeType::SameTime;
                } else
                    changeType = ChangeType::Rewind;
            } else
                changeType = ChangeType::FastForward;
        } else if (oldhash == newhash)
            changeType = ChangeType::Identical;

        if (!oldOK || !newOK)
            changeType = ChangeType::Unknown;
    }


    // Use two path to handle rename cases
    static int Diff(
        HWND hWnd,
        const CTGitPath& pPath,
        const CTGitPath& pPath2,
        const CString& rev1,
        const CString& rev2,
        bool blame = false,
        bool unified = false,
        int jumpToLine = 0,
        bool bAlternativeTool = false,
        bool mustExist = true
    ) {
        // make sure we have HASHes here, otherwise filenames might be invalid
        CGitHash rev1Hash;
        CGitHash rev2Hash;
        if (rev1 != GitRev::GetWorkingCopyRef() && TGitH::CGit::GetHash(rev1Hash, rev1 + L"^{}")) {
            // add ^{} in order to dereference signed tags
            MessageBox(hWnd, g_Git.GetGitLastErr(L"Could not get hash of \"" + rev1 + L"^{}\"."), L"TortoiseGit", MB_ICONERROR);
            return -1;
        }
        if (rev2 != GitRev::GetWorkingCopyRef() && TGitH::CGit::GetHash(rev2Hash, rev2 + L"^{}")) {
            // add ^{} in order to dereference signed tags
            MessageBox(hWnd, g_Git.GetGitLastErr(L"Could not get hash of \"" + rev2 + L"^{}\"."), L"TortoiseGit", MB_ICONERROR);
            return -1;
        }

        CString file1;
        CString title1;

        if (pPath.IsDirectory() || pPath2.IsDirectory()) {
            int result;
            // refresh if result = 1
            CTGitPath path = pPath;
            CTGitPath path2 = pPath2;
            while ((result = SubmoduleDiff(hWnd, &path, &path2, rev1Hash, rev2Hash)) == 1) {
                path.SetFromGit(pPath.GetGitPathString().c_str());
                path2.SetFromGit(pPath2.GetGitPathString().c_str());
            }
            return result;
        }

        if (!rev1Hash.IsEmpty()) {
            // use original file extension, an external diff tool might need it
            file1 = TempFiles::GetTempFilePath(false, pPath, rev1Hash).GetWinPathString().c_str();
            title1 = std::format(L"{}: {}", pPath.GetGitPathString(), rev1Hash.ToString(g_Git.GetShortHASHLength())).c_str();
            const auto ret = g_Git.GetOneFile(CString((rev1Hash.ToString()).c_str()), pPath.GetStdPath(), file1);
            if (ret && !(!mustExist && ret == git_error_code::GIT_ENOTFOUND)) {
                CString out;
                out.FormatMessage(IDS_STATUSLIST_CHECKOUTFILEFAILED, pPath.GetGitPathString().c_str(), rev1Hash.ToString().c_str(), file1);
                CMessageBox::Show(hWnd, g_Git.GetGitLastErr(out, TGitH::GIT_CMD_GETONEFILE), L"TortoiseGit", MB_OK);
                return -1;
            }
            ::SetFileAttributes(file1, FILE_ATTRIBUTE_READONLY);
        } else {
            if (PathIsRelative(pPath.GetWinPath())) {
                file1 = g_Git.CombinePath(pPath).c_str();
                title1.Format(IDS_DIFF_WCNAME, pPath.GetGitPathString().c_str());
            } else {
                file1 = pPath.GetWinPathString().c_str();
                title1 = pPath.GetWinPathString().c_str();
            }
            if (!PathFileExists(file1)) {
                CString sMsg;
                sMsg.Format(IDS_PROC_DIFFERROR_FILENOTINWORKINGTREE, file1);
                if (MessageBox(hWnd, sMsg, L"TortoiseGit", MB_ICONEXCLAMATION | MB_YESNO) != IDYES)
                    return 1;
                if (!ConfigureGitExe::FileOpenSave(file1, nullptr, IDS_SELECTFILE, IDS_COMMONFILEFILTER, true))
                    return 1;
                title1 = file1;
            }
        }

        CString file2;
        CString title2;
        if (!rev2Hash.IsEmpty()) {
            CTGitPath fileName = pPath2;
            if (pPath2.m_Action & TGitPath::Actions::LOGACTIONS_REPLACED)
                fileName = CTGitPath(pPath2.GetGitOldPathString().c_str());

            file2 = TempFiles::GetTempFilePath(false, fileName, rev2Hash).GetWinPathString().c_str();
            title2 = std::format(L"{}: {}", fileName.GetGitPathString(), rev2Hash.ToString(g_Git.GetShortHASHLength())).c_str();
            const auto ret = g_Git.GetOneFile(CString((rev2Hash.ToString()).c_str()), fileName.GetStdPath(), file2);
            if (ret && !(!mustExist && ret == git_error_code::GIT_ENOTFOUND)) {
                CString out;
                out.FormatMessage(IDS_STATUSLIST_CHECKOUTFILEFAILED, pPath2.GetGitPathString().c_str(), rev2Hash.ToString().c_str(), file2);
                CMessageBox::Show(hWnd, g_Git.GetGitLastErr(out, TGitH::GIT_CMD_GETONEFILE), L"TortoiseGit", MB_OK);
                return -1;
            }
            ::SetFileAttributes(file2, FILE_ATTRIBUTE_READONLY);
        } else {
            if (PathIsRelative(pPath2.GetWinPath())) {
                file2 = g_Git.CombinePath(pPath2).c_str();
                title2.Format(IDS_DIFF_WCNAME, pPath2.GetGitPathString().c_str());
            } else {
                file2 = pPath2.GetWinPathString().c_str();
                title2 = pPath2.GetWinPathString().c_str();
            }
        }

        CAppUtils::StartExtDiff(
            file2,
            file1,
            title2,
            title1,
            g_Git.CombinePath(pPath2).c_str(),
            g_Git.CombinePath(pPath).c_str(),
            rev2Hash,
            rev1Hash,
            CAppUtils::DiffFlags().AlternativeTool(bAlternativeTool),
            jumpToLine
        );

        return 0;
    }


    static int SubmoduleDiff(HWND hWnd, const CTGitPath* pPath, const CTGitPath* pPath2, const CGitHash& rev1, const CGitHash& rev2, bool blame = false,
                             bool unified = false) {
        CGitHash oldhash;
        CGitHash newhash;
        bool dirty = false;

        const std::wstring gitPath = pPath->GetGitPathString();

        bool isWorkingCopy = false;
        if (rev2.IsEmpty() || rev1.IsEmpty()) {
            CGitHash rev;
            if (!rev2.IsEmpty())
                rev = rev2;
            if (!rev1.IsEmpty())
                rev = rev1;

            isWorkingCopy = true;

            CString output, err;
            if (g_Git.Run({L"git.exe", L"diff", L"--submodule=short", std::wstring(rev.ToString()), L"--", gitPath}, &output, &err)) {
                CMessageBox::Show(hWnd, output + L'\n' + err, L"TortoiseGit", MB_OK | MB_ICONERROR);
                return -1;
            }

            if (output.IsEmpty()) {
                output.Empty();
                err.Empty();
                // also compare against index
                if (g_Git.Run({L"git.exe", L"diff", L"--submodule=short", L"--", gitPath}, &output, &err)) {
                    CMessageBox::Show(hWnd, output + L'\n' + err, L"TortoiseGit", MB_OK | MB_ICONERROR);
                    return -1;
                }

                if (output.IsEmpty()) {
                    CMessageBox::Show(hWnd, IDS_ERR_EMPTYDIFF, IDS_APPNAME, MB_OK | MB_ICONERROR);
                    return -1;
                } else if (CMessageBox::Show(hWnd, IDS_SUBMODULE_EMPTYDIFF, IDS_APPNAME, 1, IDI_QUESTION, IDS_MSGBOX_YES, IDS_MSGBOX_NO) == 1) {
                    CString sCmd;
                    sCmd.Format(L"/command:subupdate /bkpath:\"%s\"", GitCall::m_CurrentDirStorage.c_str());
                    TortoiseProc::RunTortoiseGitProc(sCmd);
                }
                return -1;
            }

            int start = 0;
            const int oldstart = output.Find(L"-Subproject commit", start);
            if (oldstart < 0) {
                CMessageBox::Show(hWnd, L"Subproject Diff Format error", L"TortoiseGit", MB_OK | MB_ICONERROR);
                return -1;
            }
            oldhash = CGitHash::FromHexStr(output.Mid(oldstart + static_cast<int>(wcslen(L"-Subproject commit")) + 1,
                                                      static_cast<int>(tgit::invarients::GitFormatHolder::GitHashSize()) * 2));
            start = 0;
            const int newstart = output.Find(L"+Subproject commit", start);
            if (newstart < 0) {
                CMessageBox::Show(hWnd, L"Subproject Diff Format error", L"TortoiseGit", MB_OK | MB_ICONERROR);
                return -1;
            }
            newhash = CGitHash::FromHexStr(output.Mid(newstart + static_cast<int>(wcslen(L"+Subproject commit")) + 1,
                                                      static_cast<int>(tgit::invarients::GitFormatHolder::GitHashSize()) * 2));
            dirty = output.Mid(
                    newstart + static_cast<int>(wcslen(L"+Subproject commit")) + static_cast<int>(tgit::invarients::GitFormatHolder::GitHashSize()) * 2 + 1) ==
                L"-dirty\n";
        } else {
            std::string bytes, errBytes;
            if (g_Git.Run({L"git.exe", L"diff-tree", L"-r", L"-z", std::wstring(rev2.ToString()), std::wstring(rev1.ToString()), L"--", gitPath}, &bytes,
                          &errBytes)) {
                CString err = CUnicodeUtils::DecodeUtf8UpToNul(errBytes).c_str();
                CMessageBox::Show(hWnd, err, L"TortoiseGit", MB_OK | MB_ICONERROR);
                return -1;
            }

            if (bytes.size() < strlen(":000000 000000 ") + 2 * static_cast<int>(tgit::invarients::GitFormatHolder::GitHashSize()) + 1 + 2 * static_cast<int>(
                tgit::invarients::GitFormatHolder::GitHashSize())) {
                CMessageBox::Show(hWnd, L"git diff-tree gives invalid output", L"TortoiseGit", MB_OK | MB_ICONERROR);
                return -1;
            }
            oldhash = CGitHash::FromHexStr(std::string_view(&bytes[strlen(":000000 000000 ")],
                                                            2 * static_cast<int>(tgit::invarients::GitFormatHolder::GitHashSize())));
            newhash = CGitHash::FromHexStr(std::string_view(
                &bytes[strlen(":000000 000000 ") + 2 * static_cast<int>(tgit::invarients::GitFormatHolder::GitHashSize()) + 1],
                2 * static_cast<int>(tgit::invarients::GitFormatHolder::GitHashSize())));
        }

        CString oldsub;
        CString newsub;
        bool oldOK = false, newOK = false;

        // Same shared directory as in SubmoduleDiffNull: resolve before CGit's constructor overwrites it, restore before the dialog.
        const auto superprojectDir = GitCall::m_CurrentDirStorage;
        const auto submoduleDir = g_Git.CombinePath(*pPath);
        CGit subgit;
        subgit.m_IsUseGitDLL = false;
        subgit.SetCurrentDirExact(submoduleDir);
        ChangeType changeType = ChangeType::Unknown;

        if (CTGitPath{subgit.m_CurrentDir}.HasAdminDir())
            GetSubmoduleChangeType(subgit, oldhash, newhash, oldOK, newOK, changeType, oldsub, newsub);
        GitCall::m_CurrentDirStorage = superprojectDir;

        CSubmoduleDiffDlg submoduleDiffDlg(TortoiseProc::GetParentCWnd(hWnd));
        submoduleDiffDlg.SetDiff(pPath->GetWinPathString().c_str(), isWorkingCopy, oldhash, oldsub, oldOK, newhash, newsub, newOK, dirty, changeType);
        submoduleDiffDlg.DoModal();
        if (submoduleDiffDlg.IsRefresh())
            return 1;

        return 0;
    }


    static int DiffNull(HWND hWnd, const CTGitPath* pPath, const CString& rev1, bool bIsAdd = true, int jumpToLine = 0, bool bAlternative = false) {
        CGitHash rev1Hash;
        if (rev1 != GitRev::GetWorkingCopyRef() && g_Git.GetHash(rev1Hash, rev1 + L"^{}")) {
            // make sure we have a HASH here, otherwise filenames might be invalid, also add ^{} in order to dereference signed tags
            MessageBox(hWnd, g_Git.GetGitLastErr(L"Could not get hash of \"" + rev1 + L"^{}\"."), L"TortoiseGit", MB_ICONERROR);
            return -1;
        }
        CString file1;
        CString nullfile;

        if (pPath->IsDirectory()) {
            int result;
            // refresh if result = 1
            CTGitPath path = *pPath;
            while ((result = SubmoduleDiffNull(hWnd, &path, rev1Hash)) == 1)
                path.SetFromGit(pPath->GetGitPathString().c_str());
            return result;
        }

        if (!rev1Hash.IsEmpty()) {
            file1 = TempFiles::GetTempFilePath(false, *pPath, rev1Hash).GetWinPathString().c_str();
            if (g_Git.GetOneFile(rev1Hash.ToString(), pPath->GetStdPath(), file1)) {
                CString out;
                out.FormatMessage(IDS_STATUSLIST_CHECKOUTFILEFAILED, pPath->GetGitPathString().c_str(), rev1Hash.ToString().c_str(), file1);
                CMessageBox::Show(hWnd, g_Git.GetGitLastErr(out, TGitH::GIT_CMD_GETONEFILE), L"TortoiseGit", MB_OK);
                return -1;
            }
            ::SetFileAttributes(file1, FILE_ATTRIBUTE_READONLY);
        } else {
            file1 = g_Git.CombinePath(*pPath).c_str();
        }

        const CString tempfile = TempFiles::GetTempFilePath(false, *pPath, rev1Hash).GetWinPathString().c_str();
        ::SetFileAttributes(tempfile, FILE_ATTRIBUTE_READONLY);

        const auto flags = CAppUtils::DiffFlags().AlternativeTool(bAlternative);
        if (bIsAdd)
            CAppUtils::StartExtDiff(tempfile, file1,
                                    pPath->GetGitPathString().c_str(),
                                    std::format(L"{}:{}", pPath->GetGitPathString(), rev1Hash.ToString(g_Git.GetShortHASHLength())).c_str(),
                                    g_Git.CombinePath(*pPath).c_str(), g_Git.CombinePath(*pPath).c_str(),
                                    CGitHash(), rev1Hash
                                    , flags, jumpToLine);
        else
            CAppUtils::StartExtDiff(file1, tempfile,
                                    std::format(L"{}:{}", pPath->GetGitPathString(), rev1Hash.ToString(g_Git.GetShortHASHLength())).c_str(),
                                    pPath->GetGitPathString().c_str(),
                                    g_Git.CombinePath(*pPath).c_str(), g_Git.CombinePath(*pPath).c_str(),
                                    rev1Hash, CGitHash()
                                    , flags, jumpToLine);

        return 0;
    }


    static int SubmoduleDiffNull(HWND hWnd, const CTGitPath* pPath, const CGitHash& hash) {
        CString newsub;
        CGitHash newhash;

        std::vector<std::wstring> argv;
        if (!hash.IsEmpty())
            argv = {L"git.exe", L"ls-tree", std::wstring(hash.ToString()), L"--", pPath->GetGitPathString()};
        else
            argv = {L"git.exe", L"ls-files", L"-s", L"--", pPath->GetGitPathString()};

        CString output;
        CString err;
        if (g_Git.Run(argv, &output, &err)) {
            CMessageBox::Show(hWnd, output + L'\n' + err, L"TortoiseGit", MB_OK | MB_ICONERROR);
            return -1;
        }

        int start = output.Find(L' ');
        if (start > 0) {
            if (!hash.IsEmpty()) // in ls-files the hash is in the second column; in ls-tree it's in the third one
                start = output.Find(L' ', start + 1);
            if (start > 0)
                newhash = CGitHash::FromHexStr(output.Mid(start + 1, static_cast<int>(tgit::invarients::GitFormatHolder::GitHashSize()) * 2));

            // CGit's constructor (fs::current_path()) and SetCurrentDirExact both write GitCall::m_CurrentDirStorage, which is
            // g_Git's directory too: resolve the submodule before the constructor overwrites it, and hand g_Git its directory
            // back before the dialog, which resolves its paths against the superproject.
            const auto superprojectDir = GitCall::m_CurrentDirStorage;
            const auto submoduleDir = g_Git.CombinePath(*pPath);
            CGit subgit;
            subgit.m_IsUseGitDLL = false;
            subgit.SetCurrentDirExact(submoduleDir);
            const int encode = TGitH::GetLogOutputEncode(subgit);

            // The format used to be spelled --pretty=format:"%s" - the quotes were
            // there so the flat command line survived being parsed back into argv.
            // As an argv element it is one string and the quotes would be literal.
            const bool toOK = !GitCall::Run({L"git.exe", L"log", L"-n1", L"--pretty=format:%s", std::wstring(newhash.ToString()), L"--"}, &newsub, encode);
            // stderr merged into newsub, as upstream's Run(cmd, &out, code); subgit's directory is GitCall's

            bool dirty = false;
            if (hash.IsEmpty() && !(pPath->m_Action & TGitPath::Actions::LOGACTIONS_DELETED)) {
                CString dirtyList;
                GitCall::Run({L"git.exe", L"status", L"--porcelain"}, &dirtyList, encode); // stderr merged, as upstream's Run(cmd, &out, code)
                dirty = !dirtyList.IsEmpty();
            }
            GitCall::m_CurrentDirStorage = superprojectDir;

            CSubmoduleDiffDlg submoduleDiffDlg(TortoiseProc::GetParentCWnd(hWnd));
            if (pPath->m_Action & TGitPath::Actions::LOGACTIONS_DELETED)
                submoduleDiffDlg.SetDiff(pPath->GetWinPathString().c_str(), false, newhash, newsub, toOK, CGitHash(), L"", false, dirty,
                                         ChangeType::DeleteSubmodule);
            else
                submoduleDiffDlg.SetDiff(pPath->GetWinPathString().c_str(), false, CGitHash(), L"", true, newhash, newsub, toOK, dirty,
                                         ChangeType::NewSubmodule);
            submoduleDiffDlg.DoModal();
            if (submoduleDiffDlg.IsRefresh())
                return 1;

            return 0;
        }

        if (!hash.IsEmpty())
            CMessageBox::Show(hWnd, L"ls-tree output format error", L"TortoiseGit", MB_OK | MB_ICONERROR);
        else
            CMessageBox::Show(hWnd, L"ls-files output format error", L"TortoiseGit", MB_OK | MB_ICONERROR);
        return -1;
    }
};
