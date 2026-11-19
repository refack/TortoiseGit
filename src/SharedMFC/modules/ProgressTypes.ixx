module;
#include "stdafx.h"


/// The vocabulary the progress dialogs and the progress list share: how a progress
/// window closes itself, and the actions it offers once the command has finished.
/// It used to live in ProgressDlg, a concrete dialog, while GitProgressList (the
/// control below it) and GitProgressDlg (a sibling dialog) need it as well - so the
/// control could only have reached it by importing a dialog. It depends on nothing
/// but strings and std, which is the point: anything may import it.
///
/// ProgressDlg and GitProgressList re-export it, since these types appear in their
/// public members (m_AutoClose, m_PostCmdCallback); their importers are unchanged.
export module ProgressTypes;
import tgit;	// CString


export enum class GitProgressAutoClose{
	AUTOCLOSE_NO,
	AUTOCLOSE_IF_NO_OPTIONS,
	AUTOCLOSE_IF_NO_ERRORS,
};

export using PostCmdAction = std::function<void()>;

export class PostCmd
{
public:
	PostCmd(UINT icon, UINT msgId, PostCmdAction action)
	: icon(icon)
	, action(action)
	{
		label.LoadString(msgId);
	}

	PostCmd(UINT msgId, PostCmdAction action)
	: PostCmd(0, msgId, action)
	{
	}

	PostCmd(UINT icon, const CString& label, PostCmdAction action)
	: icon(icon)
	, action(action)
	, label(label)
	{
	}

	PostCmd(const CString& label, PostCmdAction action)
	: PostCmd(0, label, action)
	{
	}

	UINT			icon;
	CString			label;
	PostCmdAction	action;
};

/// Which side a resolve takes. Here rather than beside ResolveProgressCommand, because
/// GitStatusListCtrl names it in the actions it hands up and must not include a command.
export enum class ResolveWith
{
	Current,
	Mine,
	Theirs,
};

export using PostCmdList = std::vector<PostCmd>;
export using PostCmdCallback = std::function<void(DWORD status, PostCmdList&)>;
export using PostExecCallback = std::function<void(HWND hWnd, DWORD& exitCode, CString& extraMsg)>;
