// Which of the certificates Windows keeps as roots are trusted for servers (src/wire/ServerConnection.h, 911): Windows keeps
// beside a root what it is trusted for and until when, and OpenSSL, which is handed the roots, knows nothing of that.
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include "basics/WindowsNames.h"
#	include <wincrypt.h>
#endif

#include "Harness.h"
#include "worlds/PretendMail.h"
#include "worlds/TrustedRoots.h"

#include <basics/OpenSslLists.h>
#include <wire/ServerConnection.h>

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkMemory.h>

#include <openssl/pem.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <openssl/bio.h>
#include <openssl/crypto.h>
#include <openssl/obj_mac.h>
#include <openssl/objects.h>
#include <openssl/x509.h>
#include <string>
#include <vector>

using namespace Strata;

#ifdef _WIN32
namespace
{
	// A list of uses as Windows writes it beside a root.
	std::string Naming(const std::vector<int>& Uses)
	{
		const std::unique_ptr<EXTENDED_KEY_USAGE, decltype(&EXTENDED_KEY_USAGE_free)> List(EXTENDED_KEY_USAGE_new(), &EXTENDED_KEY_USAGE_free);
		for (const int Use : Uses)
		{
			CHECK(Core::OpenSsl::AddToList<ASN1_OBJECT>(List.get(), OBJ_nid2obj(Use)));
		}
		unsigned char* Bytes = nullptr;
		const int Length = i2d_EXTENDED_KEY_USAGE(List.get(), &Bytes);
		CHECK(Length > 0);
		std::string Out(Detail::TextFrom(Bytes, NumberAs<size_t>(Length)));
		OPENSSL_free(Bytes);
		return Out;
	}

	// One root in a list of Windows' that is in memory alone.
	class FKeptRoot
	{
	public:
		FKeptRoot() noexcept(false)
		{
			const std::string Text = Pretend::ShownFor({"root.example"}).Certificate;
			const std::unique_ptr<BIO, decltype(&BIO_free)> Memory(BIO_new_mem_buf(Text.data(), NumberAs<int>(Text.size())), &BIO_free);
			const FTrustedRoot Made(PEM_read_bio_X509(Memory.get(), nullptr, nullptr, nullptr), &X509_free);
			unsigned char* Bytes = nullptr;
			const int Length = i2d_X509(Made.get(), &Bytes);
			CHECK(Store && CertAddEncodedCertificateToStore(Store, X509_ASN_ENCODING, Bytes, NumberAs<DWORD>(Length), CERT_STORE_ADD_ALWAYS, &Root) != FALSE);
			OPENSSL_free(Bytes);
		}
		~FKeptRoot()
		{
			CertFreeCertificateContext(Root);
			CertCloseStore(Store, 0);
		}
		FKeptRoot(const FKeptRoot&) = delete;
		FKeptRoot& operator=(const FKeptRoot&) = delete;
		FKeptRoot(FKeptRoot&&) = delete;
		FKeptRoot& operator=(FKeptRoot&&) = delete;

		// Has Windows keep this beside it, in place of what it kept there.
		void Keep(DWORD Property, std::string Bytes) const
		{
			const TListView<unsigned char> Room = Detail::RoomIn(Bytes);
			const CRYPT_DATA_BLOB Blob{.cbData = NumberAs<DWORD>(Room.size()), .pbData = Room.data()};
			CHECK(CertSetCertificateContextProperty(Root, Property, 0, &Blob) != FALSE);
		}
		void TakeAway(DWORD Property) const
		{
			CHECK(CertSetCertificateContextProperty(Root, Property, 0, nullptr) != FALSE);
		}
		[[nodiscard]] bool IsTrusted(Network::ELimitedRoots Limited = Network::ELimitedRoots::LeaveOut) const
		{
			return !RootsAddedBy([this, Limited](X509_STORE* Trusted) noexcept
			{ Network::AddRootsForServers(Store, Trusted, Limited); })
			            .empty();
		}

	private:
		HCERTSTORE Store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, nullptr);
		PCCERT_CONTEXT Root = nullptr;
	};
} // namespace
#endif

namespace
{
	void ServerWindowsRootsTestsEach()
	{
		Run("windows roots: one is trusted for servers when what Windows keeps beside it says so, and no date limits it there (911)", []
		{
#ifdef _WIN32
			const std::string ForServers = Naming({NID_email_protect, NID_server_auth});
			const std::string ForOthers = Naming({NID_email_protect, NID_code_sign});
			const std::string Date(8, '\1');
			const FKeptRoot Root;
			CHECK(Root.IsTrusted()); // nothing beside it: for everything
			Root.Keep(CERT_ENHKEY_USAGE_PROP_ID, ForServers);
			CHECK(Root.IsTrusted());
			for (const std::string& Not : {ForOthers, Naming({})})
			{
				Root.Keep(CERT_ENHKEY_USAGE_PROP_ID, Not);
				CHECK(!Root.IsTrusted() && !Root.IsTrusted(Network::ELimitedRoots::TakeToo));
			}
			Root.TakeAway(CERT_ENHKEY_USAGE_PROP_ID);
			CHECK(Root.IsTrusted());
			// Trusted no longer, or not for what it signs from a day on; Windows also keeps one without a day.
			for (const DWORD Ends : std::initializer_list<DWORD>{CERT_DISALLOWED_FILETIME_PROP_ID, CERT_DISALLOWED_CA_FILETIME_PROP_ID, CERT_NOT_BEFORE_FILETIME_PROP_ID})
			{
				for (const std::string& When : {Date, std::string()})
				{
					Root.Keep(Ends, When);
					CHECK(!Root.IsTrusted() && Root.IsTrusted(Network::ELimitedRoots::TakeToo)); // the second where nobody can be asked for the date
				}
				Root.TakeAway(Ends);
				CHECK(Root.IsTrusted());
			}
			// A limit for other uses is none for servers, and one that cannot be read is one.
			Root.Keep(CERT_NOT_BEFORE_FILETIME_PROP_ID, Date);
			Root.Keep(CERT_NOT_BEFORE_ENHKEY_USAGE_PROP_ID, ForOthers);
			for (const DWORD Uses : std::initializer_list<DWORD>{CERT_NOT_BEFORE_ENHKEY_USAGE_PROP_ID, CERT_DISALLOWED_ENHKEY_USAGE_PROP_ID})
			{
				for (const std::string& Limits : {ForServers, Naming({NID_anyExtendedKeyUsage}), std::string("no list"), std::string(3000, 'x')})
				{
					Root.Keep(Uses, Limits);
					CHECK(!Root.IsTrusted());
				}
				Root.Keep(Uses, ForOthers);
				CHECK(Root.IsTrusted());
			}
#else
			Skip("roots with limits beside them are kept by Windows", "Windows");
#endif
		});

		Run("windows roots: those of this computer are read, and asked for again they are the same", []
		{
			// How many different ones: OpenSSL (3.5) takes a root it has already once more when another of the same name does not stand
			// right beside it. That does no harm, and a connection's list is filled once.
			const auto Added = [](int Times, Network::ELimitedRoots Limited)
			{
				std::vector<const X509*> Different;
				const std::vector<FTrustedRoot> All = RootsAddedBy([Times, Limited](X509_STORE* Trusted) noexcept
				{
					for (int Time = 0; Time < Times; ++Time)
					{
						Network::AddRootsOfThisComputer(Trusted, Limited);
					}
				});
				for (const FTrustedRoot& Root : All)
				{
					if (std::ranges::none_of(Different, [&](const X509* Other) noexcept
					{ return X509_cmp(Root.get(), Other) == 0; }))
					{
						Different.push_back(Root.get());
					}
				}
				return Different.size();
			};
			const size_t Once = Added(1, Network::ELimitedRoots::LeaveOut);
			CHECK_EQ(Added(2, Network::ELimitedRoots::LeaveOut), Once);
			CHECK(Added(1, Network::ELimitedRoots::TakeToo) >= Once);
#ifdef _WIN32
			CHECK(Once > 0);
#endif
		});
	}
} // namespace

extern const FArea ServerWindowsRootsTests;
constinit const FArea ServerWindowsRootsTests("windows roots", {}, ServerWindowsRootsTestsEach);
