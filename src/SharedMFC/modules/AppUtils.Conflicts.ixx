module;
#include "stdafx.h"

#include "../Resources/resource.h"


/// The labels for the two sides of a conflict, and of its base: what is being
/// merged, cherry-picked, reverted or rebased onto what, read from the repository
/// state. No UI and no dialogs, so a control may import it: GitStatusListCtrl labels
/// its resolve menu with it, and AppUtils.WorkingTree's ConflictEdit titles the merge
/// tool with it. It used to live in AppUtils.WorkingTree, whose GMF includes dialogs.
export module AppUtils.Conflicts;
import tgit;
import Registry;


export namespace CAppUtils {

void GetConflictTitles(CString* baseText, CString& mineText, CString& theirsText, const bool rebaseActive)
{
	if (baseText)
		baseText->LoadString(IDS_PROC_DIFF_BASE);
	static bool guessBranch = (CRegDWORD(L"Software\\TortoiseGit\\ConflictDontGuessBranchNames", FALSE) == FALSE);
	if (rebaseActive)
	{
		CString adminDir;
		if (const auto adminDirMaybe = GitAdminDir::GetAdminDirPath(GitCall::m_CurrentDirStorage.native()))
			adminDir = adminDirMaybe->path.c_str();
		mineText = L"Branch being rebased onto";
		if (!til::ReadStringFromTextFile(adminDir + L"tgitrebase.active\\onto", mineText))
		{
			if (CGitHash hash; guessBranch && !g_Git.GetHash(hash, L"rebase-apply/onto"))
			{
				if (g_Git.GuessRefForHash(mineText, hash) == 0)
					mineText.AppendFormat(L", %s", (hash.ToString(TGitH::CGit::GetShortHASHLength())).c_str());
			}
		}
		theirsText = L"Branch being rebased";
		if (!til::ReadStringFromTextFile(adminDir + L"tgitrebase.active\\head-name", theirsText))
		{
			if (til::ReadStringFromTextFile(adminDir + L"rebase-apply/head-name", theirsText))
				theirsText = TGitH::StripRefName(theirsText);
		}
		return;
	}

	constexpr struct {
		const wchar_t*	headref;
		bool			guessRef;
		UINT			theirstext;
	} infotexts[] = {
		{ .headref = L"MERGE_HEAD", .guessRef = true, .theirstext = IDS_CONFLICT_INFOTEXT },
		{ .headref = L"CHERRY_PICK_HEAD", .guessRef = false, .theirstext = IDS_CONFLICT_INFOTEXT },
		{ .headref = L"REVERT_HEAD", .guessRef = false, .theirstext = IDS_CONFLICT_REVERT },
	};
	mineText = L"HEAD";
	theirsText.LoadString(IDS_CONFLICT_REFTOBEMERGED);
	for (const auto& [headref, guessRef, theirstext] : infotexts) {
		CGitHash hash;
		if (!g_Git.GetHash(hash, headref))
		{
			CString guessedRef;
			if (!guessBranch || !guessRef)
				guessedRef = (hash.ToString(TGitH::CGit::GetShortHASHLength())).c_str();
			else
			{
				if (g_Git.GuessRefForHash(guessedRef, hash) == 0)
					guessedRef.AppendFormat(L", %s", (hash.ToString(TGitH::CGit::GetShortHASHLength())).c_str());
			}
			theirsText.FormatMessage(theirstext, headref, guessedRef);
			break;
		}
	}
}

}
