module;
#include "stdafx.h"

#include "ProtoModules/GitProgressDlg.h"
#include "ProtoModules/CreateChangelistDlg.h"
#include "ProgressCommands/AddProgressCommand.h"
#include "ProgressCommands/LFSSetLockedProgressCommand.h"
#include "ProgressCommands/RevertProgressCommand.h"
#include "ProgressCommands/ResolveProgressCommand.h"


/// The stock IStatusListActions: what GitStatusListCtrl hands up to its owner, done
/// the way the control used to do it itself - a progress dialog running a progress
/// command, AppUtils.WorkingTree's ignore and conflict-edit workflows, and the
/// changelist-name prompt. It sits above the dialogs it opens; the owners of a status
/// list pass it in with SetActions(&StatusListActions::Default).
export module StatusListActions;
import tgit;
import GitStatusListCtrl;		// IStatusListActions
import AppUtils.WorkingTree;	// ConflictEdit, IgnoreFile


export class CDefaultStatusListActions final : public IStatusListActions {
public:
	void Add(const CTGitPathList& paths, const AddAs as, const bool offerCommit) override {
		CGitProgressDlg progDlg;
		AddProgressCommand addCommand;
		progDlg.SetCommand(&addCommand);
		addCommand.SetShowCommitButtonAfterAdd(offerCommit);
		addCommand.SetPathList(paths);
		if (as == AddAs::Executable)
			addCommand.SetExecutable();
		else if (as == AddAs::Symlink)
			addCommand.SetSymlink();
		progDlg.SetItemCount(paths.GetCount());
		progDlg.DoModal();
	}

	void SetLfsLocked(const CTGitPathList& paths, const bool lock) override {
		CGitProgressDlg progDlg;
		LFSSetLockedProgressCommand lfsCommand(lock, false);
		progDlg.SetCommand(&lfsCommand);
		lfsCommand.SetPathList(paths);
		progDlg.SetItemCount(paths.GetCount());
		progDlg.DoModal();
	}

	bool Resolve(const CTGitPathList& paths, const ResolveWith with) override {
		CGitProgressDlg progDlg;
		ResolveProgressCommand resolveCommand{ with };
		progDlg.SetAutoClose(GitProgressAutoClose::AUTOCLOSE_IF_NO_ERRORS);
		progDlg.SetCommand(&resolveCommand);
		progDlg.SetItemCount(paths.GetCount());
		resolveCommand.SetPathList(paths);
		progDlg.DoModal();
		return progDlg.DidErrorsOccur();
	}

	bool Revert(const CTGitPathList& paths, const CString& toCommit) override {
		CGitProgressDlg progDlg;
		RevertProgressCommand revertCommand{ toCommit };
		progDlg.SetAutoClose(GitProgressAutoClose::AUTOCLOSE_IF_NO_OPTIONS);
		progDlg.SetCommand(&revertCommand);
		progDlg.SetItemCount(paths.GetCount());
		revertCommand.SetPathList(paths);
		progDlg.DoModal();
		return progDlg.DidErrorsOccur();
	}

	bool EditConflict(const HWND hWnd, CTGitPath& path, const bool bAlternativeTool, const bool isRebase, const HWND resolveMsgHwnd) override {
		return CAppUtils::ConflictEdit(hWnd, path, bAlternativeTool, isRebase, resolveMsgHwnd);
	}

	bool Ignore(const HWND hWnd, const CTGitPathList& paths, const bool isMask) override {
		return CAppUtils::IgnoreFile(hWnd, paths, isMask);
	}

	bool AskChangelistName(CString& name) override {
		CCreateChangelistDlg dlg;
		if (dlg.DoModal() != IDOK)
			return false;
		name = dlg.m_sName;
		return true;
	}
};


export namespace StatusListActions {
/// Stateless, so one instance serves every status list in the process.
CDefaultStatusListActions Default;
}
