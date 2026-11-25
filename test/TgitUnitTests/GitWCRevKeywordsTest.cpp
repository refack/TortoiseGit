#include "stdafx.h"
import GitWCRev;

// Every expectation here was checked byte for byte against the pre-refactor GitWCRev.exe,
// except where a comment says that one was wrong.

namespace {

GitWCRev_t Stat() {
	return {
		.HeadHashReadable = "7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6",
		.HeadTime = 1709618828, // 2024/03/05 06:07:08 UTC
		.HasMods = true,
		.bIsGitItem = true,
		.NumCommits = 12,
		.CurrentBranch = "master",
	};
}


std::string Expand(std::string text, const GitWCRev_t& stat = Stat()) {
	ExpandKeywords(text, stat);
	return text;
}


std::string Bytes(const std::wstring_view wide) {
	return { reinterpret_cast<const char*>(wide.data()), wide.size() * sizeof(wchar_t) };
}


// The same template in both encodings a template file comes in.
void ExpectBoth(const std::wstring_view expected, const std::wstring_view text, const GitWCRev_t& stat = Stat()) {
	EXPECT_EQ(CUnicodeUtils::StdGetUTF8(expected), Expand(CUnicodeUtils::StdGetUTF8(text), stat));
	EXPECT_EQ(Bytes(expected), Expand(Bytes(text), stat));
}

}


TEST(GitWCRevKeywords, NoKeywords) {
	ExpectBoth(L"", L"");
	ExpectBoth(L"$", L"$");
	ExpectBoth(L"$WC $WCREV $UNKNOWN$", L"$WC $WCREV $UNKNOWN$");
}


TEST(GitWCRevKeywords, Revision) {
	ExpectBoth(L"[7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6]", L"[$WCREV$]");
	ExpectBoth(L"7c3cbfe", L"$WCREV=7$");
	ExpectBoth(L"7c3c", L"$WCREV=0x4$"); // strtoul, base 0
	ExpectBoth(L"", L"$WCREV=$");
	ExpectBoth(L"7c3cbfe13a929d2291a574dca45e4fd2d2ac1aa6", L"$WCREV=99$");
	ExpectBoth(L"7c7c3c", L"$WCREV=2$$WCREV=4$");
}


TEST(GitWCRevKeywords, Dates) {
	ExpectBoth(L"2024/03/05 06:07:08", L"$WCDATEUTC$");
	ExpectBoth(L"Tue, 05 March 2024", L"$WCDATEUTC=%a, %d %B %Y$");
	ExpectBoth(L"", L"$WCDATEUTC=$");
	ExpectBoth(L"Invalid Time Format Specified", L"$WCDATEUTC=%a, %q$");

	EXPECT_EQ(FormatLocalTime(Stat().HeadTime), Expand("$WCDATE$"));
	EXPECT_EQ(std::format("{:%Y}", std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now())), Expand("$WCNOWUTC=%Y$"));
}


TEST(GitWCRevKeywords, ArgumentLimit) {
	const std::wstring longest(1024, L'x');
	const auto tooLong = L"$WCDATEUTC=" + longest + L"x$ $WCDATEUTC=%Y$";
	ExpectBoth(tooLong, tooLong); // given up on, along with the rest of that keyword's placeholders
	ExpectBoth(L"2024", L"$WCDATEUTC=%Y$");
	EXPECT_NO_FATAL_FAILURE(Expand("$WCREV=" + std::string(1024, '1') + "$")); // overran its buffer by the terminator
}


TEST(GitWCRevKeywords, Flags) {
	ExpectBoth(L"yes", L"$WCMODS?yes:no$");
	ExpectBoth(L"no", L"$WCUNVER?yes:no$");
	ExpectBoth(L"b:c", L"$WCISTAGGED?a:b:c$"); // the first colon splits
	ExpectBoth(L"", L"$WCINGIT?:x$");
	ExpectBoth(L"yes", L"$WCSUBMODULEUP2DATE?yes:no$");

	auto stat = Stat();
	stat.HasMods = false;
	stat.bHasSubmoduleNewCommits = true;
	ExpectBoth(L"1 0 1 0", L"$WCMODS?1:0$ $WCFILEMODS?1:0$ $WCMODSFULL?1:0$ $WCSUBMODULEUP2DATE?1:0$", stat);
}


// $WCMODSFULL$ is $WCMODS$ or $WCMODSINSUBMODULE$, as documented. TortoiseGit 2 left out
// submodules at a new commit, and took their unversioned items for modifications.
TEST(GitWCRevKeywords, ModsFull) {
	constexpr auto text = L"$WCMODS?1:0$ $WCMODSINSUBMODULE?1:0$ $WCMODSFULL?1:0$ $WCUNVERFULL?1:0$";
	ExpectBoth(L"0 0 0 0", text, {});
	ExpectBoth(L"1 0 1 0", text, { .HasMods = true });
	ExpectBoth(L"1 0 1 0", text, { .bHasSubmoduleNewCommits = true });
	ExpectBoth(L"0 1 1 0", text, { .bHasSubmoduleMods = true });
	ExpectBoth(L"0 0 0 1", text, { .bHasSubmoduleUnversioned = true });
}


TEST(GitWCRevKeywords, Malformed) {
	ExpectBoth(L"a $WCDATE=%Y b", L"a $WCDATE=%Y b");
	ExpectBoth(L"$WCMODS?abc$ $WCMODS?x:y$", L"$WCMODS?abc$ $WCMODS?x:y$");
}


// The order of the keyword table is observable.
TEST(GitWCRevKeywords, KeywordsInsideFlags) {
	ExpectBoth(L"7c3cbfe-dirty", L"$WCMODS?$WCREV=7$-dirty:$WCREV=7$$");
	ExpectBoth(L"$WCMODS?12:0$", L"$WCMODS?$WCLOGCOUNT$:0$");
}


TEST(GitWCRevKeywords, LogCount) {
	ExpectBoth(L"12 8 112 -88", L"$WCLOGCOUNT$ $WCLOGCOUNT&010$ $WCLOGCOUNT+100$ $WCLOGCOUNT-100$");
	ExpectBoth(L"0 12", L"$WCLOGCOUNT&$ $WCLOGCOUNT+abc$");
}


TEST(GitWCRevKeywords, Branch) {
	ExpectBoth(L"[master]", L"[$WCBRANCH$]");

	auto stat = Stat();
	stat.CurrentBranch = "f\xC3\xA9\xE4\xB8\xAD";
	ExpectBoth(L"[fé中] tail", L"[$WCBRANCH$] tail", stat); // UTF-16 counted the UTF-8 bytes
	stat.CurrentBranch = "$WCBRANCH$";
	ExpectBoth(L"$WCBRANCH$", L"$WCBRANCH$", stat); // never came back
}


TEST(GitWCRevKeywords, GrowsAsNeeded) {
	std::string text, expected;
	for (int i = 0; i < 1000; ++i) {
		text += "$WCREV$ ";
		expected += Stat().HeadHashReadable + ' ';
	}
	EXPECT_EQ(expected, Expand(text)); // stopped after 8192 bytes
}


TEST(GitWCRevKeywords, OddLastByteOfUtf16) {
	EXPECT_EQ(Bytes(L"7c3cbfe x") + 'A', Expand(Bytes(L"$WCREV=7$ x") + 'A'));
}
