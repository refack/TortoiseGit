// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2018, 2020, 2025 - TortoiseGit

// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software Foundation,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
//

#include "stdafx.h"
import RepositoryFixtures;
import str_utils;
import libgit2;
import GitWCRev;
import WCStatus;

class GitWCRevStatusCBasicGitWithTestRepoFixture : public CBasicGitWithTestRepoFixture
{
};

class GitWCRevStatusCBasicGitWithEmptyRepositoryFixture : public CBasicGitWithEmptyRepositoryFixture
{
};

class GitWCRevStatusCBasicGitWithTestBareRepositoryFixture : public CBasicGitWithTestRepoBareFixture
{
};

INSTANTIATE_TEST_SUITE_P(GitWCRevStatus, GitWCRevStatusCBasicGitWithTestRepoFixture, testing::Values(LIBGIT2));
INSTANTIATE_TEST_SUITE_P(GitWCRevStatus, GitWCRevStatusCBasicGitWithEmptyRepositoryFixture, testing::Values(LIBGIT2));
INSTANTIATE_TEST_SUITE_P(GitWCRevStatus, GitWCRevStatusCBasicGitWithTestBareRepositoryFixture, testing::Values(LIBGIT2));

TEST(GitWCRevStatus, NotExists)
{
	GitWCRev_t GitStat;
	EXPECT_EQ(ERR_NOWC, GetStatusUnCleanPath(L"C:\\Windows\\does-not-exist", GitStat));
}

TEST(GitWCRevStatus, NoWorkingTree)
{
	GitWCRev_t GitStat;
	EXPECT_EQ(ERR_NOWC, GetStatusUnCleanPath(L"C:\\Windows", GitStat));
}

TEST(GitWCRevStatus, EmptyBareRepo)
{
	CAutoTempDir tempdir;

	git_repository_init_options options = GIT_REPOSITORY_INIT_OPTIONS_INIT;
	options.flags = GIT_REPOSITORY_INIT_MKPATH | GIT_REPOSITORY_INIT_BARE | GIT_REPOSITORY_INIT_NO_DOTGIT_DIR;
	wil::unique_git_repository repo;
	ASSERT_EQ(0, git_repository_init_ext(repo.put(), CUnicodeUtils::StdGetUTF8(tempdir.GetTempDir().native()).c_str(), &options));

	GitWCRev_t GitStat;
	EXPECT_EQ(ERR_NOWC, GetStatusUnCleanPath(tempdir.GetTempDir().c_str(), GitStat));
}

TEST_P(GitWCRevStatusCBasicGitWithTestBareRepositoryFixture, BareRepo)
{
	GitWCRev_t GitStat;
	EXPECT_EQ(ERR_NOWC, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat));
}

TEST_P(GitWCRevStatusCBasicGitWithEmptyRepositoryFixture, EmptyRepo)
{
	GitWCRev_t GitStat;
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat));
	EXPECT_TRUE(GitStat.bIsGitItem);
	EXPECT_TRUE(GitStat.bIsUnborn);
	EXPECT_EQ("master", GitStat.CurrentBranch);
	EXPECT_FALSE(GitStat.bHasSubmodule);
	EXPECT_FALSE(GitStat.HasMods);
	EXPECT_FALSE(GitStat.HasUnversioned);
	EXPECT_EQ(0u, GitStat.NumCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat.HeadHashReadable);
	EXPECT_EQ("", GitStat.HeadAuthor);
}

TEST_P(GitWCRevStatusCBasicGitWithEmptyRepositoryFixture, EmptyRepoFile)
{
	const fs::path file = m_Dir.GetTempDir() / L"somefile.txt";

	GitWCRev_t GitStat;
	EXPECT_TRUE(til::WriteStringToTextFile(file.c_str(), L"something\n"));
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat));
	EXPECT_TRUE(GitStat.bIsGitItem);
	EXPECT_TRUE(GitStat.bIsUnborn);
	EXPECT_EQ("master", GitStat.CurrentBranch);
	EXPECT_FALSE(GitStat.bHasSubmodule);
	EXPECT_FALSE(GitStat.HasMods);
	EXPECT_TRUE(GitStat.HasUnversioned);
	EXPECT_EQ(0u, GitStat.NumCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat.HeadHashReadable);
	EXPECT_EQ("", GitStat.HeadAuthor);

	GitWCRev_t GitStat2;
	EXPECT_EQ(0, GetStatusUnCleanPath(file.c_str(), GitStat2));
	EXPECT_FALSE(GitStat2.bIsGitItem);
	EXPECT_TRUE(GitStat2.bIsUnborn);
	EXPECT_EQ("master", GitStat2.CurrentBranch);
	EXPECT_FALSE(GitStat2.bHasSubmodule);
	EXPECT_FALSE(GitStat2.HasMods);
	EXPECT_TRUE(GitStat2.HasUnversioned);
	EXPECT_EQ(0u, GitStat2.NumCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat2.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat2.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat2.HeadHashReadable);
	EXPECT_EQ("", GitStat2.HeadAuthor);
}

TEST_P(GitWCRevStatusCBasicGitWithEmptyRepositoryFixture, EmptyRepoStagedFile)
{
	const fs::path file = m_Dir.GetTempDir() / L"somefile.txt";

	EXPECT_TRUE(til::WriteStringToTextFile(file.c_str(), L"something\n"));

	wil::unique_git_repository repo;
	ASSERT_EQ(0, git_repository_open(repo.put(), CUnicodeUtils::StdGetUTF8(m_Dir.GetTempDir().native()).c_str()));
	wil::unique_git_index index;
	ASSERT_EQ(0, git_repository_index(index.put(), repo.get()));
	ASSERT_EQ(0, git_index_add_bypath(index.get(), "somefile.txt"));
	ASSERT_EQ(0, git_index_write(index.get()));

	GitWCRev_t GitStat3;
	EXPECT_TRUE(til::WriteStringToTextFile(file.c_str(), L"something\n"));
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat3));
	EXPECT_TRUE(GitStat3.bIsGitItem);
	EXPECT_TRUE(GitStat3.bIsUnborn);
	EXPECT_EQ("master", GitStat3.CurrentBranch);
	EXPECT_FALSE(GitStat3.bHasSubmodule);
	EXPECT_FALSE(GitStat3.HasMods);
	EXPECT_TRUE(GitStat3.HasUnversioned);
	EXPECT_EQ(0u, GitStat3.NumCommits);
	EXPECT_FALSE(GitStat3.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat3.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat3.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat3.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat3.HeadHashReadable);
	EXPECT_EQ("", GitStat3.HeadAuthor);

	GitWCRev_t GitStat4;
	EXPECT_EQ(0, GetStatusUnCleanPath(file.c_str(), GitStat4));
	EXPECT_FALSE(GitStat4.bIsGitItem);
	EXPECT_TRUE(GitStat4.bIsUnborn);
	EXPECT_EQ("master", GitStat4.CurrentBranch);
	EXPECT_FALSE(GitStat4.bHasSubmodule);
	EXPECT_FALSE(GitStat4.HasMods);
	EXPECT_TRUE(GitStat4.HasUnversioned);
	EXPECT_EQ(0u, GitStat4.NumCommits);
	EXPECT_FALSE(GitStat4.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat4.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat4.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat4.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat4.HeadHashReadable);
	EXPECT_EQ("", GitStat4.HeadAuthor);
}

TEST_P(GitWCRevStatusCBasicGitWithEmptyRepositoryFixture, EmptyRepoFolder)
{
	const fs::path folder = m_Dir.GetTempDir() / L"folder";
	GitWCRev_t GitStat;
	ASSERT_TRUE(fs::create_directory(folder));
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat));
	EXPECT_TRUE(GitStat.bIsGitItem);
	EXPECT_TRUE(GitStat.bIsUnborn);
	EXPECT_EQ("master", GitStat.CurrentBranch);
	EXPECT_FALSE(GitStat.bHasSubmodule);
	EXPECT_FALSE(GitStat.HasMods);
	EXPECT_FALSE(GitStat.HasUnversioned);
	EXPECT_EQ(0u, GitStat.NumCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat.HeadHashReadable);
	EXPECT_EQ("", GitStat.HeadAuthor);

	GitWCRev_t GitStat2;
	EXPECT_EQ(0, GetStatusUnCleanPath(folder.c_str(), GitStat2));
	EXPECT_FALSE(GitStat2.bIsGitItem);
	EXPECT_TRUE(GitStat2.bIsUnborn);
	EXPECT_EQ("master", GitStat2.CurrentBranch);
	EXPECT_FALSE(GitStat2.bHasSubmodule);
	EXPECT_FALSE(GitStat2.HasMods);
	EXPECT_FALSE(GitStat2.HasUnversioned);
	EXPECT_EQ(0u, GitStat2.NumCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat2.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat2.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat2.HeadHashReadable);
	EXPECT_EQ("", GitStat2.HeadAuthor);
}

TEST_P(GitWCRevStatusCBasicGitWithEmptyRepositoryFixture, EmptyRepoFolderFile)
{
	const fs::path folder = m_Dir.GetTempDir() / L"folder";

	GitWCRev_t GitStat;
	ASSERT_TRUE(fs::create_directory(folder));
	EXPECT_TRUE(til::WriteStringToTextFile((folder / L"somefile.txt").c_str(), L"something\n"));
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat));
	EXPECT_TRUE(GitStat.bIsGitItem);
	EXPECT_TRUE(GitStat.bIsUnborn);
	EXPECT_EQ("master", GitStat.CurrentBranch);
	EXPECT_FALSE(GitStat.bHasSubmodule);
	EXPECT_FALSE(GitStat.HasMods);
	EXPECT_TRUE(GitStat.HasUnversioned);
	EXPECT_EQ(0u, GitStat.NumCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat.HeadHashReadable);
	EXPECT_EQ("", GitStat.HeadAuthor);

	GitWCRev_t GitStat2;
	EXPECT_EQ(0, GetStatusUnCleanPath(folder.c_str(), GitStat2));
	EXPECT_FALSE(GitStat2.bIsGitItem);
	EXPECT_TRUE(GitStat2.bIsUnborn);
	EXPECT_EQ("master", GitStat2.CurrentBranch);
	EXPECT_FALSE(GitStat2.bHasSubmodule);
	EXPECT_FALSE(GitStat2.HasMods);
	EXPECT_TRUE(GitStat2.HasUnversioned);
	EXPECT_EQ(0u, GitStat2.NumCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat2.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat2.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat2.HeadHashReadable);
	EXPECT_EQ("", GitStat2.HeadAuthor);

	GitWCRev_t GitStat3;
	EXPECT_EQ(0, GetStatusUnCleanPath((folder / L"somefile.txt").c_str(), GitStat3));
	EXPECT_FALSE(GitStat3.bIsGitItem);
	EXPECT_TRUE(GitStat3.bIsUnborn);
	EXPECT_EQ("master", GitStat3.CurrentBranch);
	EXPECT_FALSE(GitStat3.bHasSubmodule);
	EXPECT_FALSE(GitStat3.HasMods);
	EXPECT_TRUE(GitStat3.HasUnversioned);
	EXPECT_EQ(0u, GitStat3.NumCommits);
	EXPECT_FALSE(GitStat3.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat3.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat3.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat3.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat3.HeadHashReadable);
	EXPECT_EQ("", GitStat3.HeadAuthor);

	const fs::path folder2 = m_Dir.GetTempDir() / L"folder2";
	ASSERT_TRUE(fs::create_directory(folder2));
	GitWCRev_t GitStat4;
	EXPECT_EQ(0, GetStatusUnCleanPath(folder2.c_str(), GitStat4));
	EXPECT_FALSE(GitStat4.bIsGitItem);
	EXPECT_TRUE(GitStat4.bIsUnborn);
	EXPECT_EQ("master", GitStat4.CurrentBranch);
	EXPECT_FALSE(GitStat4.bHasSubmodule);
	EXPECT_FALSE(GitStat4.HasMods);
	EXPECT_FALSE(GitStat4.HasUnversioned);
	EXPECT_EQ(0u, GitStat4.NumCommits);
	EXPECT_FALSE(GitStat4.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat4.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat4.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat4.bIsTagged);
	EXPECT_EQ(std::string(GIT_OID_SHA1_HEXSIZE, '0'), GitStat4.HeadHashReadable);
	EXPECT_EQ("", GitStat4.HeadAuthor);
}

TEST_P(GitWCRevStatusCBasicGitWithTestRepoFixture, Basic)
{
	GitWCRev_t GitStat;
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat));
	EXPECT_TRUE(GitStat.bIsGitItem);
	EXPECT_FALSE(GitStat.bIsUnborn);
	EXPECT_EQ("master", GitStat.CurrentBranch);
	EXPECT_FALSE(GitStat.bHasSubmodule);
	EXPECT_TRUE(GitStat.HasMods);
	EXPECT_FALSE(GitStat.HasUnversioned);
	EXPECT_EQ(12u, GitStat.NumCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat.bIsTagged);
	EXPECT_EQ("7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6", GitStat.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat.HeadEmail);

	std::string output;
	EXPECT_EQ(0, m_Git.Run({L"git.exe", L"checkout", L"-f", L"master2"}, &output));
	EXPECT_EQ("", output);

	GitWCRev_t GitStat2;
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat2));
	EXPECT_TRUE(GitStat2.bIsGitItem);
	EXPECT_FALSE(GitStat2.bIsUnborn);
	EXPECT_EQ("master2", GitStat2.CurrentBranch);
	EXPECT_FALSE(GitStat2.bHasSubmodule);
	EXPECT_FALSE(GitStat2.HasMods);
	EXPECT_FALSE(GitStat2.HasUnversioned);
	EXPECT_EQ(10u, GitStat2.NumCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat2.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleUnversioned);
	EXPECT_TRUE(GitStat2.bIsTagged);
	EXPECT_EQ("49ecdfff36bfe2b9b499b33e5034f427e2fa54dd", GitStat2.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat2.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat2.HeadEmail);

	EXPECT_TRUE(fs::remove(m_Dir.GetTempDir() / L"utf8-bom.txt"));

	GitWCRev_t GitStat3;
	EXPECT_EQ(0, GetStatusUnCleanPath((m_Dir.GetTempDir() / L"ansi.txt").c_str(), GitStat3));
	EXPECT_TRUE(GitStat3.bIsGitItem);
	EXPECT_FALSE(GitStat3.bIsUnborn);
	EXPECT_EQ("master2", GitStat3.CurrentBranch);
	EXPECT_FALSE(GitStat3.bHasSubmodule);
	EXPECT_FALSE(GitStat3.HasMods);
	EXPECT_FALSE(GitStat3.HasUnversioned);
	EXPECT_EQ(10u, GitStat3.NumCommits);
	EXPECT_FALSE(GitStat3.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat3.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat3.bHasSubmoduleUnversioned);
	EXPECT_TRUE(GitStat3.bIsTagged);
	EXPECT_EQ("49ecdfff36bfe2b9b499b33e5034f427e2fa54dd", GitStat3.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat3.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat3.HeadEmail);

	GitWCRev_t GitStat4;
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat4));
	EXPECT_TRUE(GitStat4.bIsGitItem);
	EXPECT_FALSE(GitStat4.bIsUnborn);
	EXPECT_EQ("master2", GitStat4.CurrentBranch);
	EXPECT_FALSE(GitStat4.bHasSubmodule);
	EXPECT_TRUE(GitStat4.HasMods); // missing file: utf8-bom.txt
	EXPECT_FALSE(GitStat4.HasUnversioned);
	EXPECT_EQ(10u, GitStat4.NumCommits);
	EXPECT_FALSE(GitStat4.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat4.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat4.bHasSubmoduleUnversioned);
	EXPECT_TRUE(GitStat4.bIsTagged);
	EXPECT_EQ("49ecdfff36bfe2b9b499b33e5034f427e2fa54dd", GitStat4.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat4.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat4.HeadEmail);

	EXPECT_TRUE(til::WriteStringToTextFile((m_Dir.GetTempDir() / L"copy\\ba.txt").c_str(), L"something\n"));
	GitWCRev_t GitStat5;
	EXPECT_EQ(0, GetStatusUnCleanPath((m_Dir.GetTempDir() / L"copy").c_str(), GitStat5));
	EXPECT_FALSE(GitStat5.bIsGitItem);
	EXPECT_FALSE(GitStat5.bIsUnborn);
	EXPECT_EQ("master2", GitStat5.CurrentBranch);
	EXPECT_FALSE(GitStat5.bHasSubmodule);
	EXPECT_FALSE(GitStat5.HasMods);
	EXPECT_TRUE(GitStat5.HasUnversioned);
	EXPECT_EQ(10u, GitStat5.NumCommits);
	EXPECT_FALSE(GitStat5.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat5.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat5.bHasSubmoduleUnversioned);
	EXPECT_TRUE(GitStat5.bIsTagged);
	EXPECT_EQ("49ecdfff36bfe2b9b499b33e5034f427e2fa54dd", GitStat5.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat5.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat5.HeadEmail);

	EXPECT_TRUE(til::WriteStringToTextFile((m_Dir.GetTempDir() / L"copy\\aaa.txt").c_str(), L"something\n"));
	GitWCRev_t GitStat6;
	EXPECT_EQ(0, GetStatusUnCleanPath((m_Dir.GetTempDir() / L"copy").c_str(), GitStat6));
	EXPECT_FALSE(GitStat6.bIsGitItem);
	EXPECT_FALSE(GitStat6.bIsUnborn);
	EXPECT_EQ("master2", GitStat6.CurrentBranch);
	EXPECT_FALSE(GitStat6.bHasSubmodule);
	EXPECT_FALSE(GitStat6.HasMods);
	EXPECT_TRUE(GitStat6.HasUnversioned);
	EXPECT_EQ(10u, GitStat6.NumCommits);
	EXPECT_FALSE(GitStat6.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat6.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat6.bHasSubmoduleUnversioned);
	EXPECT_TRUE(GitStat6.bIsTagged);
	EXPECT_EQ("49ecdfff36bfe2b9b499b33e5034f427e2fa54dd", GitStat6.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat6.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat6.HeadEmail);
}

TEST_P(GitWCRevStatusCBasicGitWithTestRepoFixture, GitWCRevignore)
{
	std::string output;
	EXPECT_EQ(0, m_Git.Run({L"git.exe", L"checkout", L"-f", L"master"}, &output));
	EXPECT_NE("", output);

	EXPECT_TRUE(til::WriteStringToTextFile((m_Dir.GetTempDir() / L".GitWCRevignore").c_str(), L"\n"));

	GitWCRev_t GitStat;
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat));
	EXPECT_TRUE(GitStat.bIsGitItem);
	EXPECT_FALSE(GitStat.bIsUnborn);
	EXPECT_EQ("master", GitStat.CurrentBranch);
	EXPECT_FALSE(GitStat.bHasSubmodule);
	EXPECT_FALSE(GitStat.HasMods);
	EXPECT_TRUE(GitStat.HasUnversioned);
	EXPECT_EQ(12u, GitStat.NumCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat.bIsTagged);
	EXPECT_EQ("7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6", GitStat.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat.HeadEmail);

	EXPECT_TRUE(til::WriteStringToTextFile((m_Dir.GetTempDir() / L".GitWCRevignore").c_str(), L".GitWCRevignore\n"));
	GitWCRev_t GitStat2;
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat2));
	EXPECT_TRUE(GitStat2.bIsGitItem);
	EXPECT_FALSE(GitStat2.bIsUnborn);
	EXPECT_EQ("master", GitStat2.CurrentBranch);
	EXPECT_FALSE(GitStat2.bHasSubmodule);
	EXPECT_FALSE(GitStat2.HasMods);
	EXPECT_FALSE(GitStat2.HasUnversioned);
	EXPECT_EQ(12u, GitStat2.NumCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat2.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat2.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat2.bIsTagged);
	EXPECT_EQ("7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6", GitStat2.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat2.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat2.HeadEmail);

	EXPECT_TRUE(til::WriteStringToTextFile((m_Dir.GetTempDir() / L"utf8-bom.txt").c_str(), L"modified!"));
	EXPECT_TRUE(til::WriteStringToTextFile((m_Dir.GetTempDir() / L".GitWCRevignore").c_str(), L".GitWCRevignore\nutf8-bom.txt\n"));

	GitWCRev_t GitStat3;
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat3));
	EXPECT_TRUE(GitStat3.bIsGitItem);
	EXPECT_FALSE(GitStat3.bIsUnborn);
	EXPECT_EQ("master", GitStat3.CurrentBranch);
	EXPECT_FALSE(GitStat3.bHasSubmodule);
	EXPECT_FALSE(GitStat3.HasMods);
	EXPECT_FALSE(GitStat3.HasUnversioned);
	EXPECT_EQ(12u, GitStat3.NumCommits);
	EXPECT_FALSE(GitStat3.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat3.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat3.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat3.bIsTagged);
	EXPECT_EQ("7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6", GitStat3.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat3.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat3.HeadEmail);

	GitWCRev_t GitStat4;
	EXPECT_EQ(0, GetStatusUnCleanPath((m_Dir.GetTempDir() / L"utf8-bom.txt").c_str(), GitStat4));
	EXPECT_TRUE(GitStat4.bIsGitItem);
	EXPECT_FALSE(GitStat4.bIsUnborn);
	EXPECT_EQ("master", GitStat4.CurrentBranch);
	EXPECT_FALSE(GitStat4.bHasSubmodule);
	EXPECT_TRUE(GitStat4.HasMods); // requesting a specific file which is also ignored, the unignoring has precedence!
	EXPECT_FALSE(GitStat4.HasUnversioned);
	EXPECT_EQ(12u, GitStat4.NumCommits);
	EXPECT_FALSE(GitStat4.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat4.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat4.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat4.bIsTagged);
	EXPECT_EQ("7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6", GitStat4.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat4.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat4.HeadEmail);

	GitWCRev_t GitStat5;
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat5));
	EXPECT_TRUE(GitStat5.bIsGitItem);
	EXPECT_FALSE(GitStat5.bIsUnborn);
	EXPECT_EQ("master", GitStat5.CurrentBranch);
	EXPECT_FALSE(GitStat5.bHasSubmodule);
	EXPECT_FALSE(GitStat5.HasMods); // ignore changes in modified file
	EXPECT_FALSE(GitStat5.HasUnversioned);
	EXPECT_EQ(12u, GitStat5.NumCommits);
	EXPECT_FALSE(GitStat5.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat5.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat5.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat5.bIsTagged);
	EXPECT_EQ("7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6", GitStat5.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat5.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat5.HeadEmail);

	GitWCRev_t GitStatF{ .bNoIgnoreFile = true };
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStatF));
	EXPECT_TRUE(GitStatF.HasMods); // utf8-bom.txt
	EXPECT_TRUE(GitStatF.HasUnversioned); // .GitWCRevignore

	EXPECT_TRUE(til::WriteStringToTextFile((m_Dir.GetTempDir() / L"ansi.txt").c_str(), L"modified!"));
	GitWCRev_t GitStat6;
	EXPECT_EQ(0, GetStatusUnCleanPath(m_Dir.GetTempDir().c_str(), GitStat6));
	EXPECT_TRUE(GitStat6.bIsGitItem);
	EXPECT_FALSE(GitStat6.bIsUnborn);
	EXPECT_EQ("master", GitStat6.CurrentBranch);
	EXPECT_FALSE(GitStat6.bHasSubmodule);
	EXPECT_TRUE(GitStat6.HasMods);
	EXPECT_FALSE(GitStat6.HasUnversioned);
	EXPECT_EQ(12u, GitStat6.NumCommits);
	EXPECT_FALSE(GitStat6.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat6.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat6.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat6.bIsTagged);
	EXPECT_EQ("7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6", GitStat6.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat6.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat6.HeadEmail);
}

TEST_P(GitWCRevStatusCBasicGitWithTestRepoFixture, PathNormalize)
{
	std::string output;
	EXPECT_EQ(0, m_Git.Run({L"git.exe", L"checkout", L"-f", L"master"}, &output));
	EXPECT_NE("", output);

	GitWCRev_t GitStat;
	EXPECT_EQ(0, GetStatusUnCleanPath((m_Dir.GetTempDir() / L"copy\\.\\ansi.txt").c_str(), GitStat));
	EXPECT_TRUE(GitStat.bIsGitItem);
	EXPECT_FALSE(GitStat.bIsUnborn);
	EXPECT_EQ("master", GitStat.CurrentBranch);
	EXPECT_FALSE(GitStat.bHasSubmodule);
	EXPECT_FALSE(GitStat.HasMods);
	EXPECT_FALSE(GitStat.HasUnversioned);
	EXPECT_EQ(12u, GitStat.NumCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleMods);
	EXPECT_FALSE(GitStat.bHasSubmoduleNewCommits);
	EXPECT_FALSE(GitStat.bHasSubmoduleUnversioned);
	EXPECT_FALSE(GitStat.bIsTagged);
	EXPECT_EQ("7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6", GitStat.HeadHashReadable);
	EXPECT_EQ("Sven Strickroth", GitStat.HeadAuthor);
	EXPECT_EQ("email@cs-ware.de", GitStat.HeadEmail);
}
