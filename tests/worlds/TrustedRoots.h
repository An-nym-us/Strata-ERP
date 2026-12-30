// The certificates that something adds to a list of trusted ones (src/wire/ServerConnection.h).
#pragma once

#include <basics/OpenSslLists.h>

#include <openssl/x509.h>

#include <functional>
#include <memory>
#include <vector>

using FTrustedRoot = std::unique_ptr<X509, decltype(&X509_free)>;

inline std::vector<FTrustedRoot> RootsAddedBy(const std::function<void(X509_STORE*)>& Add)
{
	using namespace Strata::Core;
	const std::unique_ptr<X509_STORE, decltype(&X509_STORE_free)> Trusted(X509_STORE_new(), &X509_STORE_free);
	Add(Trusted.get());
	STACK_OF(X509)* const All = X509_STORE_get1_all_certs(Trusted.get());
	std::vector<FTrustedRoot> Out;
	for (int Index = 0; Index < OpenSsl::CountInList<X509>(All); ++Index)
	{
		X509* const One = OpenSsl::InList<X509>(All, Index);
		X509_up_ref(One);
		Out.emplace_back(One, &X509_free);
	}
	OpenSsl::FreeList<X509, X509_free>(All);
	return Out;
}
