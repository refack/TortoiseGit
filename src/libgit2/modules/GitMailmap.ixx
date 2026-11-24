module;
#include <windows.h>
#include <gitdll.h>
#include <tgitlib/sanity.h>

export module GitMailmap;
import std;
import wil;
import git_h;
import Registry;
import str_utils;

using namespace tgit;
using tgit::wstr::CString;


export namespace GitMailmap {

struct CGitMailmap {
	CGitMailmap() {
		if (ShouldLoadMailmap()) {
			try {
				[[maybe_unused]] TGitH::CAutoLocker lock(g_Git.m_critGitDllSec);
				g_Git.CheckAndInitDll();
			} catch (const std::exception& ex) {
				MessageBox(
					nullptr,
				    L"Could not initialize libgit. Disabling Mailmap support.\nlibgit reports:\n" + CString(ex.what()),
				    L"TortoiseGit",
				    MB_ICONERROR
				);
				return;
			}
			git_read_mailmap(&m_pMailmap);
		}
	}


	~CGitMailmap() { git_free_mailmap(m_pMailmap); }

	CGitMailmap& operator=(CGitMailmap&) = delete;
	CGitMailmap(const CGitMailmap&) = delete;

	operator bool() const { return m_pMailmap != nullptr; } // NOLINT(*-explicit-constructor)

	static bool ShouldLoadMailmap() { return CRegDWORD(L"Software\\TortoiseGit\\UseMailmap", TRUE) == TRUE; }


	[[nodiscard]] CString TranslateAuthor(const CString& name, const CString& email) const;
	[[nodiscard]] CString TranslateEmail(const CString& name, const CString& email) const;
	void Translate(CString& name, CString& email) const;


private:
	GIT_MAILMAP m_pMailmap = nullptr;
};


void CGitMailmap::Translate(CString& name, CString& email) const
{
	Expects(m_pMailmap);
	struct payload_struct
	{
		const CString* name{};
		const char* authorName{};
	} payload = { &name, nullptr };
	const char* author1 = nullptr;
	const char* email1 = nullptr;
	const auto lamb = [](void* payload) -> const char* {
		return reinterpret_cast<payload_struct*>(payload)->authorName = _strdup(
			   CUnicodeUtils::GetUTF8<tgit::zstr::CString>(*reinterpret_cast<payload_struct*>(payload)->name));
	};
	git_lookup_mailmap(m_pMailmap, &email1, &author1, CUnicodeUtils::GetUTF8<tgit::zstr::CString>(email), &payload, lamb);
	free((void*)payload.authorName);
	if (email1)
		email = CUnicodeUtils::DecodeUtf8UpToNul(email1).c_str();
	if (author1)
		name = CUnicodeUtils::DecodeUtf8UpToNul(author1).c_str();
}

std::wstring GetMailmapMapping(GIT_MAILMAP mailmap, wil::zwstring_view email, std::wstring_view name, bool returnEmail)
{
	const char* author1{};
	const char* email1{};
	const auto emailA = CUnicodeUtils::GetUTF8<str::CStringA>(email);
	auto callback = [](void* vd) -> const char* {
		const auto _name = *static_cast<std::wstring_view*>(vd);
		return CUnicodeUtils::StdGetUTF8(_name).data();
	};

	if (git_lookup_mailmap(mailmap, &email1, &author1, emailA, &name, callback) == -1)
		return {};
	if (returnEmail && email1)
		return CUnicodeUtils::DecodeUtf8UpToNul(email1);
	if (returnEmail)
		return {};
	if (author1)
		return CUnicodeUtils::DecodeUtf8UpToNul(author1);
	return {};
}


CString CGitMailmap::TranslateAuthor(const CString& name, const CString& email) const
{
	Expects(m_pMailmap);
	const std::wstring ret = GetMailmapMapping(m_pMailmap, email, str::str_view_cast{name}, false);
	if (ret.empty())
		return name;
	return CString{ ret.data(), gsl::narrow<int>(ret.size()) };
}


CString CGitMailmap::TranslateEmail(const CString& name, const CString& email) const
{
	Expects(m_pMailmap);
	const std::wstring ret = GetMailmapMapping(m_pMailmap, email, str::str_view_cast{name}, true);
	if (!ret.empty())
		return email;
	return str::to_atl(ret);
}


}

export using namespace GitMailmap;
