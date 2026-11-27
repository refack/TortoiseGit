module;
#include <windows.h>
#include <gitdll.h>
#include <libtgit/sanity.h>

export module GitMailmap;
import std;
import str_utils;
import wil;
import git_h;
import libgit2;

using namespace tgit;
using str::CStringW;


export namespace GitMailmap {

class CGitMailmap {
    GIT_MAILMAP m_pMailmap = nullptr;

public:
    static bool ShouldLoadMailmap() { return wil::reg::try_get_tgit_bool(L"UseMailmap").value_or(true); }

    CGitMailmap() {
        if (!ShouldLoadMailmap())
            return;

        try {
            g_Git.CheckAndInitDllAtomic();
        } catch (const std::exception& ex) {
            MessageBox(
                nullptr,
                L"Could not initialize libgit. Disabling Mailmap support.\nlibgit reports:\n" + CStringW(ex.what()),
                L"TortoiseGit",
                MB_ICONERROR
            );
            return;
        }
        git_read_mailmap(&m_pMailmap);
    }

    ~CGitMailmap() { git_free_mailmap(m_pMailmap); }

    CGitMailmap& operator=(CGitMailmap&) = delete;
    CGitMailmap(const CGitMailmap&) = delete;

    operator bool() const { return m_pMailmap != nullptr; } // NOLINT(*-explicit-constructor)


    auto Map(const str::cwstr_range_s name, const str::cwstr_range_s email) const {
        Expects(m_pMailmap);
        const char* author1 = nullptr;
        const char* email1 = nullptr;
        const auto emailA = str::WStringToUTF8(email);
        const auto nameA = str::WStringToUTF8(name);
        libgit2::lookup_mailmap(m_pMailmap, &email1, &author1, emailA.c_str(), [&nameA] -> const char* { return nameA.c_str(); });
        const auto ret_name = CUnicodeUtils::DecodeUtf8UpToNul(author1);
        const auto ret_mail = CUnicodeUtils::DecodeUtf8UpToNul(email1);
        return std::pair{ret_name, ret_mail};
    }

    [[deprecated("Use CGitMailmap::Map() instead")]]
    void Translate(CStringW& name, CStringW& mail) const {
        const auto& [ret_name, ret_mail] = this->Map(name, mail);
        name = ret_name.c_str();
        mail = ret_name.c_str();
    }
    [[deprecated("Use CGitMailmap::Map() instead")]]
    [[nodiscard]] CStringW TranslateAuthor(const CStringW& name, const CStringW& mail) const {
        const auto& [ret_name, _] = this->Map(name, mail);
        return ret_name.c_str();
    }
    [[deprecated("Use CGitMailmap::Map() instead")]]
    [[nodiscard]] CStringW TranslateEmail(const CStringW& name, const CStringW& mail) const {
        const auto& [_, ret_mail] = this->Map(name, mail);
        return ret_mail.c_str();
    }
};


}

export using namespace GitMailmap;
