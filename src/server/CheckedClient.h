// A client that sends only to a server whose certificate it checks: one signed by somebody this computer trusts, or by
// whoever signed `TrustedFile`, for the very name it was asked under. Every request Strata sends outside goes so, and
// nothing a certificate names is fetched for it (ROADMAP 461).
#pragma once

#include "wire/HttpLibrary.h"

#include "wire/ServerConnection.h"

#include <string>

namespace Strata::Server
{
	inline void CheckServersOf(httplib::Client& Client, const std::string& TrustedFile)
	{
		// untested (always so): httplib checks both by itself; said here so that it never depends on that
		Client.enable_server_certificate_verification(true);
		Client.enable_server_hostname_verification(true);
		// untested (always so): only a server the system trusts, as Let's Encrypt or Sentry, tells the two apart
		if (!TrustedFile.empty())
		{
			Client.set_ca_cert_path(TrustedFile);
		}
		else if (Client.tls_context() != nullptr) // none: an address without encryption
		{
			Network::JudgeAsThisComputer(static_cast<ssl_ctx_st*>(Client.tls_context()));
#ifdef _WIN32
			Client.enable_system_ca(false); // httplib takes every root Windows has, whatever it is for
#endif
		}
#ifdef _WIN32
		// Windows' own check, httplib's usual one here, connects to wherever a certificate says its signer's stands.
		// review: that the other check is on in every case then: with a trusted file, without, after a redirect, on a connection made anew
		Client.enable_windows_certificate_verification(false);
#endif
	}
} // namespace Strata::Server
