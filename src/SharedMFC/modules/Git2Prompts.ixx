module;
#include "stdafx.h"
// VerifyServerCertificate is `static` in this header: keep the callers below non-inline,
// so no importer ever compiles a body that names it.
#include "Utils/CertificateValidationHelper.h"
#include "ProtoModules/CheckCertificateDlg.h"
#include "ProtoModules/UserPassword.h"
#include <tgitlib/sanity.h>		// SCOPE_EXIT


/// The libgit2 transport callbacks that ask the user something: credentials, and
/// whether to trust a certificate. They live above the dialogs they open, so that
/// module TortoiseProc - the launcher and app services every control and dialog
/// imports - no longer has dialogs in its GMF. Only the app installs them
/// (TortoiseProcApp.cpp, Clone/FetchProgressCommand.cpp); the namespace stays
/// TortoiseProc so those call sites read as they did.
export module Git2Prompts;
import tgit;


using cert_t = std::vector<char>;
cert_t last_accepted_cert{};

constexpr boolean cert_t_cmp(const git_cert_x509* cert) {
	const std::span received{ static_cast<const char*>(cert->data), cert->len };
	return std::ranges::equal(last_accepted_cert, received);
}

constexpr void cert_t_set(const git_cert_x509* cert) {
	last_accepted_cert.assign(static_cast<const char*>(cert->data), static_cast<const char*>(cert->data) + cert->len);
}


export namespace TortoiseProc {

int Git2GetUserPassword(git_credential **out, const char *url, const char *username_from_url, unsigned int /*allowed_types*/, void * /*payload*/)
{
	CUserPassword dlg;
	dlg.m_URL = CUnicodeUtils::GetUnicode<CString>(url);
	if (username_from_url)
		dlg.m_UserName = CUnicodeUtils::GetUnicode<CString>(username_from_url);

	if (dlg.DoModal() == IDOK)
		return git_credential_userpass_plaintext_new(out, CUnicodeUtils::GetUTF8<CStringA>(dlg.m_UserName), dlg.m_passwordA);

	git_error_set_str(git_error_t::GIT_ERROR_NONE, "User cancelled.");
	return git_error_code::GIT_EUSER;
}

int Git2CertificateCheck(git_cert* base_cert, int /*valid*/, const char* host, void* /*payload*/)
{
	if (base_cert->cert_type == git_cert_t::GIT_CERT_X509)
	{
		auto cert = reinterpret_cast<git_cert_x509*>(base_cert);

		if (cert_t_cmp(cert))
			return 0;

		PCCERT_CONTEXT pServerCert = CertCreateCertificateContext(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, static_cast<BYTE*>(cert->data), static_cast<DWORD>(cert->len));
		SCOPE_EXIT { CertFreeCertificateContext(pServerCert); };

		DWORD verificationError = VerifyServerCertificate(pServerCert, CUnicodeUtils::GetUnicode<CString>(host).GetBuffer(), 0);
		if (!verificationError)
		{
			cert_t_set(cert);
			return 0;
		}

		CString servernameInCert;
		CertGetNameString(pServerCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, nullptr, CStrBuf(servernameInCert, 128), 128);

		CString issuer;
		CertGetNameString(pServerCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, CERT_NAME_ISSUER_FLAG, nullptr, CStrBuf(issuer, 128), 128);

		CCheckCertificateDlg dlg;
		dlg.cert = cert;
		dlg.m_sCertificateCN = servernameInCert;
		dlg.m_sCertificateIssuer = issuer;
		dlg.m_sHostname = CUnicodeUtils::GetUnicode<CString>(host);
		dlg.m_sError = wil::CFormatMessageWrapper(verificationError).c_str();
		if (dlg.DoModal() == IDOK)
		{
			cert_t_set(cert);
			return 0;
		}
	}
	return git_error_code::GIT_ECERTIFICATE;
}

}
