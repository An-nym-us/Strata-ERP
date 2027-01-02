// Connections to other servers. See ServerConnection.h.
#include "SocketParts.h"
#include "Strata/Sdk.h"
#include "wire/OutgoingRule.h"
#ifdef _WIN32
#	include <WinSock2.h>

#	include "basics/WindowsNames.h"
#	include <WS2tcpip.h>
#	include <wincrypt.h>
#endif

#include "ServerConnection.h"
#include "SocketAddress.h"
#include "basics/OpenSslLists.h"

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkLetters.h>

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <openssl/bio.h>
#include <openssl/crypto.h>
#include <openssl/obj_mac.h>
#include <openssl/objects.h>
#include <openssl/prov_ssl.h>
#include <openssl/safestack.h>
#include <openssl/tls1.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#ifndef _WIN32
#	include <cerrno>
#endif

namespace Strata::Network
{
	const char* FWireError::what() const noexcept
	{
		try
		{
			return std::runtime_error::what();
		}
		catch (...) // the library of Visual Studio does not promise that it throws nothing
		{
			return "";
		}
	}

	namespace
	{

		using FHandle = FSocketHandle;
		constexpr FHandle NoHandle = NoSocket;

#ifdef _WIN32
		int PollOne(pollfd& One, int Milliseconds) noexcept
		{
			return WSAPoll(&One, 1, Milliseconds);
		}
		// A connection that never blocks, not connected yet; NoHandle when the system has none left.
		FHandle NewConnection(const FFoundAddress& To) noexcept
		{
			const FHandle Handle = socket(To.Family, To.SocketType, To.Protocol);
			u_long Mode = 1UL;
			ioctlsocket(Handle, NumberCutTo<int32_t>(FIONBIO), &Mode);
			return Handle;
		}
		// Whether the system did nothing only because the other side is not ready.
		bool HasToWait() noexcept
		{
			return WSAGetLastError() == WSAEWOULDBLOCK;
		}
		// Whether connecting was only begun, and goes on by itself.
		bool GoesOnConnecting() noexcept
		{
			return HasToWait();
		}
		int SendSome(FHandle Handle, TListView<const char> Bytes) noexcept
		{
			return send(Handle, Bytes.data(), NumberCutTo<int>(Bytes.size()), 0);
		}
#else
		int PollOne(pollfd& One, int Milliseconds) noexcept
		{
			return poll(&One, 1, Milliseconds);
		}
		// A connection that never blocks, not connected yet; NoHandle when the system has none left.
		FHandle NewConnection(const FFoundAddress& To) noexcept
		{
			return socket(To.Family, To.SocketType | SOCK_NONBLOCK, To.Protocol);
		}
		// Whether the system did nothing only because the other side is not ready.
		bool HasToWait() noexcept
		{
			return errno == EAGAIN; // on Linux EWOULDBLOCK is the same number
		}
		// Whether connecting was only begun, and goes on by itself.
		bool GoesOnConnecting() noexcept
		{
			return errno == EINPROGRESS;
		}
		int SendSome(FHandle Handle, TListView<const char> Bytes) noexcept
		{
			return NumberCutTo<int>(send(Handle, Bytes.data(), Bytes.size(), MSG_NOSIGNAL));
		}
#endif

		using FMoment = std::chrono::steady_clock::time_point;

		// Whether one of these happens within this time; less than none is none.
		bool IsWithin(FHandle Handle, int16_t Events, std::chrono::nanoseconds Most)
		{
			pollfd One{.fd = Handle, .events = Events, .revents = 0};
			return PollOne(One, NumberCutTo<int>(std::clamp<int64_t>(std::chrono::ceil<std::chrono::milliseconds>(Most).count(), 0, INT_MAX))) > 0; // untested (another most): nobody waits so long
		}

		// Connects to one of a server's addresses; NoHandle when it does not answer in time. The connection never blocks:
		// what waits on it is FSocket::Finish, which knows when that is over.
		FHandle Reach(const FFoundAddress& To, std::chrono::nanoseconds Patience)
		{
			const FHandle Handle = NewConnection(To);
			if (Handle == NoHandle) // untested (never so): connecting without a socket fails too, only later
			{
				return NoHandle; // untested: a system without sockets left
			}
			const bool bBegun = connect(Handle, &To.Raw(), NumberAs<socklen_t>(To.Bytes.size())) == 0 || GoesOnConnecting(); // by itself; what came of it is asked for here
			sockaddr_storage Other{};
			socklen_t Size = sizeof Other;
			const bool bReached = bBegun && IsWithin(Handle, POLLOUT, Patience) && getpeername(Handle, AddressIn(Other), &Size) == 0; // only a connection has another end
			if (!bReached)
			{
				CloseSocket(Handle);
				return NoHandle;
			}
			return Handle;
		}

		// Connects to the first of the server's addresses that answers. Which addresses there are, and that the rule lets
		// anybody connect to them, is AllowedAddressesOf's: the name is not looked up a second time.
		// review: how long the system takes to look a name up is its own affair: it is counted here, and cannot be cut short
		FHandle Connect(const FServerAddress& Address, FMoment Ends, bool& bThisComputer)
		{
			const std::vector<FFoundAddress> Found = AllowedAddressesOf(Address.Host, Address.Port, Address.Rule);
			for (size_t At = 0; At < Found.size(); ++At)
			{
				// untested (another share): one that says nothing at all leaves its share of the time to those after it, and no address of this computer is so
				const std::chrono::nanoseconds Share = (Ends - std::chrono::steady_clock::now()) / NumberAs<int64_t>(Found.size() - At);
				const FFoundAddress& One = Found.at(At);
				if (const FHandle Handle = Reach(One, std::min<std::chrono::nanoseconds>(Address.Patience, Share)); Handle != NoHandle)
				{
					bThisComputer = IsThisComputerItself(One.Raw());
					return Handle;
				}
			}
			FailToConnect(ETrouble::Later, Address.Host, Address.Port, Address.Host + " does not answer on port " + std::to_string(Address.Port) + ".");
		}

		std::string WhyOfOpenSsl()
		{
			const char* const Reason = ERR_reason_error_string(ERR_get_error());
			return (Reason != nullptr) ? Reason : "the connection was closed";
		}

#ifdef _WIN32
		bool HasBeside(PCCERT_CONTEXT Root, DWORD Property) noexcept
		{
			DWORD Size = 0;
			return CertGetCertificateContextProperty(Root, Property, nullptr, &Size) != FALSE;
		}
		// Whether a list of uses that Windows keeps beside a certificate names servers; one that cannot be read here does.
		bool NamesServers(PCCERT_CONTEXT Root, DWORD Uses) noexcept
		{
			std::array<unsigned char, 2048> Room{};
			auto Size = NumberCutTo<DWORD>(Room.size());
			const unsigned char* Bytes = Room.data();
			const bool bRead = CertGetCertificateContextProperty(Root, Uses, Room.data(), &Size) != FALSE;
			const std::unique_ptr<EXTENDED_KEY_USAGE, decltype(&EXTENDED_KEY_USAGE_free)> Named(bRead ? d2i_EXTENDED_KEY_USAGE(nullptr, &Bytes, NumberCutTo<int32_t>(Size)) : nullptr, &EXTENDED_KEY_USAGE_free);
			bool bServers = !Named;
			for (int Index = 0; Index < Core::OpenSsl::CountInList<ASN1_OBJECT>(Named.get()); ++Index)
			{
				const int Use = OBJ_obj2nid(Core::OpenSsl::InList<ASN1_OBJECT>(Named.get(), Index));
				bServers = bServers || Use == NID_server_auth || Use == NID_anyExtendedKeyUsage;
			}
			return bServers;
		}
		// Whether Windows trusts a root for servers only up to some date. Beside each root that was limited it keeps the date from
		// which it is trusted no longer, or from which what it signs is not, and which uses that is about: none named are all.
		bool IsLimitedForServers(PCCERT_CONTEXT Root) noexcept
		{
			const bool bEnds = HasBeside(Root, CERT_DISALLOWED_FILETIME_PROP_ID) || HasBeside(Root, CERT_DISALLOWED_CA_FILETIME_PROP_ID) ||
			                   (HasBeside(Root, CERT_DISALLOWED_ENHKEY_USAGE_PROP_ID) && NamesServers(Root, CERT_DISALLOWED_ENHKEY_USAGE_PROP_ID));
			return bEnds || (HasBeside(Root, CERT_NOT_BEFORE_FILETIME_PROP_ID) && (!HasBeside(Root, CERT_NOT_BEFORE_ENHKEY_USAGE_PROP_ID) || NamesServers(Root, CERT_NOT_BEFORE_ENHKEY_USAGE_PROP_ID)));
		}

		// Windows' own judgement of the chain a server sent, for the name it was asked for: what a browser on Windows does.
		// Asked only when OpenSSL found no root for it: Windows trusts one only up to a date (AddRootsForServers), or fetched it a
		// moment ago; and on one computer (2026-12-17) neither OpenSSL's way to Windows' store nor the roots read from it reached
		// the check inside the running server, while both did in tests on the same computer.
		// Windows judges with what the server sent and what this computer holds already, and fetches nothing: a certificate
		// names addresses (of who signed it, of lists of withdrawn ones), and left to itself Windows connects to them,
		// wherever the other server says (ROADMAP 461).
		// review: what is lost by not fetching: a root or a certificate in between that Windows has not yet got is not
		// trusted until something else on this computer has fetched it. Whether a certificate was withdrawn was not asked
		// before either (no flag for it), and is not now.
		bool IsTrustedByWindows(const X509_STORE_CTX* Asked, const std::string& Host)
		{
			const auto CertificateOf = [](X509* One) noexcept -> PCCERT_CONTEXT
			{
				unsigned char* Bytes = nullptr;
				const int Length = i2d_X509(One, &Bytes);
				const auto* const Made = Length > 0 ? CertCreateCertificateContext(X509_ASN_ENCODING, Bytes, NumberCutTo<DWORD>(Length)) : nullptr;
				OPENSSL_free(Bytes);
				return Made;
			};
			auto* const Sent = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, nullptr);
			const auto* const Leaf = CertificateOf(X509_STORE_CTX_get0_cert(Asked));
			bool bTrusted = false;
			if ((Sent != nullptr) && (Leaf != nullptr))
			{
				const STACK_OF(X509)* const Others = X509_STORE_CTX_get0_untrusted(Asked);
				for (int Index = 0; (Others != nullptr) && Index < Core::OpenSsl::CountInList<X509>(Others); ++Index)
				{
					if (const auto* const Other = CertificateOf(Core::OpenSsl::InList<X509>(Others, Index)))
					{
						CertAddCertificateContextToStore(Sent, Other, CERT_STORE_ADD_ALWAYS, nullptr);
						CertFreeCertificateContext(Other);
					}
				}
				std::string ServerUse = szOID_PKIX_KP_SERVER_AUTH;
				LPSTR Uses = ServerUse.data();
				CERT_CHAIN_PARA Para{};
				Para.cbSize = sizeof(Para);
				Para.RequestedUsage.dwType = USAGE_MATCH_TYPE_AND;
				Para.RequestedUsage.Usage = {.cUsageIdentifier = 1, .rgpszUsageIdentifier = &Uses};
				PCCERT_CHAIN_CONTEXT Chain = nullptr;
				if (CertGetCertificateChain(nullptr, Leaf, nullptr, Sent, &Para, CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL | CERT_CHAIN_DISABLE_AIA, nullptr, &Chain) != 0)
				{
					std::wstring Name = InLettersOf<wchar_t>(Host); // a name Strata connects to is ASCII; another is not matched
					SSL_EXTRA_CERT_CHAIN_POLICY_PARA Server{{sizeof(Server)}, AUTHTYPE_SERVER, 0, Name.data()};
					CERT_CHAIN_POLICY_PARA Policy{};
					Policy.cbSize = sizeof(Policy);
					Policy.pvExtraPolicyPara = &Server;
					CERT_CHAIN_POLICY_STATUS Status{};
					Status.cbSize = sizeof(Status);
					bTrusted = (CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, Chain, &Policy, &Status) != 0) && Status.dwError == 0;
					CertFreeCertificateChain(Chain);
				}
			}
			if (Leaf != nullptr)
			{
				CertFreeCertificateContext(Leaf);
			}
			if (Sent != nullptr)
			{
				CertCloseStore(Sent, 0);
			}
			return bTrusted;
		}

		// As IsTrustedByWindows; not trusted when it could not be asked (no memory for the name).
		bool IsTrustedByWindowsSafely(const X509_STORE_CTX* Asked, const char* Host) noexcept
		{
			try
			{
				return IsTrustedByWindows(Asked, Host);
			}
			catch (...) // untested (always so): only memory running out throws here
			{
				return false;
			}
		}

		// review: OpenSSL checks first, name included; only a chain it found no root for is put to Windows, with the name again.
		// A server may send its root as well: one OpenSSL was not given is then "self signed" to it, which says no more than that.
		// The name is the one the connection asks its server for: of a server known by its address alone Windows is not asked.
		int CheckChain(X509_STORE_CTX* Asked, void* /*unused*/) noexcept
		{
			if (X509_verify_cert(Asked) == 1)
			{
				return 1;
			}
			const int Error = X509_STORE_CTX_get_error(Asked);
			const SSL* const Ssl = static_cast<const SSL*>(X509_STORE_CTX_get_ex_data(Asked, SSL_get_ex_data_X509_STORE_CTX_idx()));
			const char* const Host = (Ssl != nullptr) ? SSL_get_servername(Ssl, TLSEXT_NAMETYPE_host_name) : nullptr; // untested (without "Ssl ?"): OpenSSL always says which connection asks
			const bool bNoRoot = Error == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY || Error == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT ||
			                     Error == X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN; // untested (without "Error == X509_V_ERR_SELF_SIGNED_CERT_IN_CHAIN"): needs a root Windows trusts that OpenSSL is not given
			if (!bNoRoot || (Host == nullptr) || !IsTrustedByWindowsSafely(Asked, Host))
			{
				return 0;
			}
			X509_STORE_CTX_set_error(Asked, X509_V_OK); // untested: needs a root Windows trusts that OpenSSL is not given
			return 1;
		}
#endif

		// Who signed the last certificate a server sent, as "; signed by ...": the one this computer would have to trust.
		std::string SignerSought(const SSL* Ssl)
		{
			const STACK_OF(X509)* const Sent = SSL_get_peer_cert_chain(Ssl);
			const int Count = (Sent != nullptr) ? Core::OpenSsl::CountInList<X509>(Sent) : 0;
			if (Count == 0)
			{
				return "";
			}
			std::array<char, 256> Name{};
			X509_NAME_oneline(X509_get_issuer_name(Core::OpenSsl::InList<X509>(Sent, Count - 1)), Name.data(), NumberAs<int>(Name.size()));
			return std::string("; the last certificate it sent is signed by ") + Name.data() + "." + MissingRootRemedy;
		}

		using FContext = std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)>;

		// What a connection trusts: what this computer trusts, and the server's own certificate where one was given. On Windows a
		// chain OpenSSL finds no root for is also put to Windows itself.
		FContext MakeContext(const std::string& Certificate)
		{
			FContext Context(SSL_CTX_new(TLS_client_method()), &SSL_CTX_free);
			if (!Context || SSL_CTX_set_min_proto_version(Context.get(), TLS1_2_VERSION) != 1) // untested (never so): only memory running out at this very call
			{
				throw FWireError(ETrouble::Later, "This computer cannot encrypt a connection now."); // untested: as above
			}
			SSL_CTX_set_verify(Context.get(), SSL_VERIFY_PEER, nullptr);
			// Roots that could not be read are roots not trusted: the connection is then refused, never made unchecked.
			AddRootsOfThisComputer(SSL_CTX_get_cert_store(Context.get()), ELimitedRoots::LeaveOut);
			if (!Certificate.empty())
			{
				const std::unique_ptr<BIO, decltype(&BIO_free)> Text(BIO_new_mem_buf(Certificate.data(), NumberAs<int>(Certificate.size())), &BIO_free);
				const std::unique_ptr<X509, decltype(&X509_free)> Own(Text ? PEM_read_bio_X509(Text.get(), nullptr, nullptr, nullptr) : nullptr, &X509_free); // untested (without "Text ?"): only memory running out
				X509_STORE* const Trusted = SSL_CTX_get_cert_store(Context.get());
				// untested (without what follows "!Own"): a certificate that was read is kept, unless memory runs out
				if (!Own || X509_STORE_add_cert(Trusted, Own.get()) != 1 || X509_STORE_set_flags(Trusted, X509_V_FLAG_PARTIAL_CHAIN) != 1)
				{
					throw FWireError(ETrouble::ForGood, "What was given as the server's certificate is none.");
				}
			}
#ifdef _WIN32
			else
			{
				SSL_CTX_set_cert_verify_callback(Context.get(), &CheckChain, nullptr);
			}
#endif
			return Context;
		}

		// For the log: one line, whatever a server put into what it sent.
		std::string OnOneLine(std::string Text)
		{
			std::ranges::replace_if(Text, Ascii::IsControl, ' ');
			return Text;
		}

	} // namespace

	FWireError::FWireError(ETrouble InTrouble, const std::string& What)
		: FWireError(InTrouble, What, What)
	{
	}

	FWireError::FWireError(ETrouble InTrouble, const std::string& What, const std::string& InReason)
		: std::runtime_error(ToUtf8(What, "")), Kind(InTrouble), Told(std::make_shared<const std::string>(ToUtf8(InReason, "")))
	{
	}

#ifdef _WIN32
	// review: which of Windows' roots are handed to OpenSSL, which knows nothing of what Windows keeps beside them (911). Windows
	// itself says which are for servers: by the uses in the root and by those kept beside it, both. One with a limit is left out,
	// and what it signed is put to Windows, which reads the date (CheckChain); of a server known by its address alone, nobody is
	// asked then. Not looked at: Windows' list of certificates it was told never to trust, where a root may stand as well.
	void AddRootsForServers(void* Store, x509_store_st* Trusted, ELimitedRoots Limited) noexcept
	{
		std::array<char, sizeof(szOID_PKIX_KP_SERVER_AUTH)> ServerUse{{szOID_PKIX_KP_SERVER_AUTH}};
		std::array<LPSTR, 1> Uses{{ServerUse.data()}};
		const CERT_ENHKEY_USAGE ForServers{.cUsageIdentifier = 1, .rgpszUsageIdentifier = Uses.data()};
		const auto After = [&](PCCERT_CONTEXT One) noexcept
		{ return CertFindCertificateInStore(Store, X509_ASN_ENCODING, CERT_FIND_VALID_ENHKEY_USAGE_FLAG, CERT_FIND_ENHKEY_USAGE, &ForServers, One); };
		for (PCCERT_CONTEXT One = After(nullptr); One != nullptr; One = After(One))
		{
			const unsigned char* Bytes = One->pbCertEncoded;
			const std::unique_ptr<X509, decltype(&X509_free)> Root(Limited == ELimitedRoots::LeaveOut && IsLimitedForServers(One) ? nullptr : d2i_X509(nullptr, &Bytes, NumberCutTo<int32_t>(One->cbCertEncoded)), &X509_free);
			if (Root)
			{
				X509_STORE_add_cert(Trusted, Root.get()); // one already there may stand in it twice, which changes nothing in what is trusted
			}
		}
		ERR_clear_error(); // a root added twice is no failure for whoever asks OpenSSL next
	}
#endif

	void AddRootsOfThisComputer(x509_store_st* Trusted, [[maybe_unused]] ELimitedRoots Limited) noexcept // Windows alone has any
	{
#ifdef _WIN32
		if (auto* const Roots = CertOpenSystemStoreW(0, L"ROOT")) // untested (always so): every Windows has the store of roots
		{
			AddRootsForServers(Roots, Trusted, Limited);
			CertCloseStore(Roots, 0);
		}
#else
		static_cast<void>(X509_STORE_set_default_paths(Trusted));
#endif
	}

	void JudgeAsThisComputer([[maybe_unused]] ssl_ctx_st* Context) noexcept // Windows alone
	{
#ifdef _WIN32
		AddRootsOfThisComputer(SSL_CTX_get_cert_store(Context), ELimitedRoots::LeaveOut);
		SSL_CTX_set_cert_verify_callback(Context, &CheckChain, nullptr);
#endif
	}

	void NoteInLog(const std::string& Host, int Port, const std::string& Why)
	{
		const std::string Line = OnOneLine("strata: no connection to " + Host + " on port " + std::to_string(Port) + ": " + Why) + "\n";
		std::cerr << Line << std::flush;
	}

	void FailToConnect(ETrouble Trouble, const std::string& Host, int Port, const std::string& Why)
	{
		NoteInLog(Host, Port, ToUtf8(Why, "")); // it may hold what a server said
		throw FWireError(Trouble, NoConnection, Why);
	}

	struct FConnection::FSocket
	{
		FHandle Handle = NoHandle;
		bool bThisComputer = false; // connected to this computer itself
		FContext Context{nullptr, &SSL_CTX_free};
		std::unique_ptr<SSL, decltype(&SSL_free)> Ssl{nullptr, &SSL_free};

		// What came of a piece of work: what it gave (more than 0: how much was done), and whether its time was over first.
		struct FDone
		{
			int Result = 0;
			bool bLate = false;
		};

		// Does `Work` once it can be done, waiting for the other side as often as it takes, until `Ends` at the most. `Open`:
		// what a connection without encryption waits for; an encrypted one says so itself, and may have to wait for either.
		template <typename WorkType>
		[[nodiscard]] FDone Finish(const WorkType& Work, int16_t Open, FMoment Ends) const
		{
			for (;;)
			{
				ERR_clear_error(); // what went wrong before is not why this does
				const int Result = Work();
				const int16_t Waits = WaitsFor(Result, Open);
				if (Waits == 0)
				{
					return {.Result = Result, .bLate = false};
				}
				const std::chrono::nanoseconds Left = Ends - std::chrono::steady_clock::now();
				if (Left.count() <= 0 || !IsWithin(Handle, Waits, Left)) // a server that keeps saying a little ends here too
				{
					return {.Result = -1, .bLate = true};
				}
			}
		}
		[[nodiscard]] int16_t WaitsFor(int Result, int16_t Open) const noexcept
		{
			if (Result > 0)
			{
				return 0;
			}
			if (!Ssl)
			{
				return Result < 0 && HasToWait() ? Open : int16_t{0};
			}
			switch (SSL_get_error(Ssl.get(), Result))
			{
				case SSL_ERROR_WANT_READ:
					return POLLIN;
				case SSL_ERROR_WANT_WRITE:
					return POLLOUT;
				default:
					return 0;
			}
		}

		~FSocket()
		{
			if (Ssl) // untested (always so): this OpenSSL ends nothing where there is nothing, and older ones break down
			{
				SSL_shutdown(Ssl.get());
			}
			ERR_clear_error(); // what went wrong here is nothing to whoever asks OpenSSL next
			CloseSocket(Handle);
		}
		FSocket() = default;
		FSocket(const FSocket&) = delete;
		FSocket& operator=(const FSocket&) = delete;
		FSocket(FSocket&&) = delete;
		FSocket& operator=(FSocket&&) = delete;
	};

	FConnection::FConnection(FServerAddress InAddress)
		: Socket(std::make_unique<FSocket>()), Address(std::move(InAddress))
	{
		const FMoment Began = std::chrono::steady_clock::now();
		EntryEnds = Began + 2 * Address.Patience;
		if (Address.Safety != ESafety::None)
		{ // what was given as its certificate is read first: whether that is one says nothing of who answers where
			Socket->Context = MakeContext(Address.Certificate);
		}
		try
		{
			Socket->Handle = Connect(Address, EntryEnds, Socket->bThisComputer);
			if (Address.Safety == ESafety::Tls)
			{
				Encrypt();
			}
		}
		catch (const FWireError&)
		{
			WaitToRefuse(Began, Address.Rule);
			throw;
		}
	}

	FConnection::~FConnection() = default;

	// The other end is the server that was meant, by its certificate, and nothing said before the encryption counts after it
	void FConnection::Encrypt()
	{
		if (!Came.empty())
		{
			throw FWireError(ETrouble::ForGood, Address.Host + " spoke before the connection was encrypted: somebody may be between it and this server.");
		}
		Socket->Ssl.reset(SSL_new(Socket->Context.get()));
		SSL* const Ssl = Socket->Ssl.get();
		if (Ssl == nullptr) // nothing to encrypt with: an address that says None, or (untested) no memory
		{
			FailToConnect(ETrouble::Later, Address.Host, Address.Port, "OpenSSL made no connection to encrypt.");
		}
		SSL_set_mode(Ssl, SSL_MODE_ENABLE_PARTIAL_WRITE); // a long letter goes a piece at a time, each with a time of its own
		SSL_set_hostflags(Ssl, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
		// A certificate is for a name or for an address, and each is asked for in its own way. A check that could not be
		// asked for is a connection that is not made: without it any certificate somebody trusted signed would do (611).
		X509_VERIFY_PARAM* const Asked = SSL_get0_param(Ssl);
		std::string Named = Address.Host; // OpenSSL takes a name it could write to
		const char* const Name = Named.c_str();
		// review: that exactly the name or address asked for is checked, whichever way is taken, and the same when Windows is asked after
		// untested (without "SSL_ctrl(Ssl, SSL_CTRL_SET_TLSEXT_HOSTNAME, ...) == 1"; without "SSL_set_fd ... != 1"): only memory running out at that very call
		const bool bAsked = X509_VERIFY_PARAM_set1_ip_asc(Asked, Name) == 1 || (SSL_set1_host(Ssl, Name) == 1 && SSL_ctrl(Ssl, SSL_CTRL_SET_TLSEXT_HOSTNAME, TLSEXT_NAMETYPE_host_name, Named.data()) == 1);
		if (!bAsked || SSL_set_fd(Ssl, NumberAs<int>(Socket->Handle)) != 1)
		{
			Socket->Ssl.reset();
			FailToConnect(ETrouble::Later, Address.Host, Address.Port, "OpenSSL could not be told whose certificate to ask for.");
		}
		if (const FSocket::FDone Done = Socket->Finish([Ssl]() noexcept
		{ return SSL_connect(Ssl); }, 0, EntryEnds);
		    Done.Result != 1)
		{
			const auto Verified = SSL_get_verify_result(Ssl);
			std::string Why;
			if (Verified != X509_V_OK)
			{
				Why = "its certificate is not trusted (" + std::string(X509_verify_cert_error_string(Verified)) + (Verified == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY ? SignerSought(Ssl) : "") + ")";
			}
			else
			{
				Why = Done.bLate ? "it took too long" : WhyOfOpenSsl();
			}
			Socket->Ssl.reset();
			FailToConnect(Verified != X509_V_OK ? ETrouble::ForGood : ETrouble::Later, Address.Host, Address.Port, "No encrypted connection to " + Address.Host + ": " + Why + ".");
		}
	}

	void FConnection::KeepOpen() noexcept
	{
		EntryEnds = FMoment::max();
	}

	bool FConnection::IsEncrypted() const noexcept
	{
		return Socket->Ssl != nullptr;
	}

	bool FConnection::IsPrivate() const noexcept
	{
		return IsEncrypted() || Socket->bThisComputer;
	}

	void FConnection::Write(std::string_view Text)
	{
		if (!TryWrite(Text))
		{
			throw FWireError(ETrouble::Later, "The connection to " + Address.Host + " broke.");
		}
	}

	bool FConnection::TryWrite(std::string_view Text)
	{
		while (!Text.empty())
		{
			const std::string_view Part = Text.substr(0, size_t{1} << 20U);
			const int Sent = Socket->Finish([&]
			{ return Socket->Ssl ? SSL_write(Socket->Ssl.get(), Part.data(), NumberAs<int>(Part.size())) : SendSome(Socket->Handle, Part); }, POLLOUT, std::min(std::chrono::steady_clock::now() + Address.Patience, EntryEnds))
			                     .Result;
			if (Sent < 1)
			{
				return false;
			}
			Text.remove_prefix(static_cast<size_t>(Sent));
		}
		return true;
	}

	void FConnection::ReadUntil(std::chrono::steady_clock::time_point Moment) noexcept
	{
		Deadline = Moment;
	}

	void FConnection::ReadMore()
	{
		const FMoment Now = std::chrono::steady_clock::now();
		const FMoment All = std::min(Deadline, EntryEnds);
		const FMoment Idle = Now + Address.Patience;
		const auto [Read, bLate] = Now >= All ? FSocket::FDone{.Result = -1, .bLate = true} : Socket->Finish([&] // untested (>= as >): the very instant it is over
		{ return Socket->Ssl ? SSL_read(Socket->Ssl.get(), Piece.data(), PieceSize) : NumberCutTo<int>(recv(Socket->Handle, Piece.data(), PieceSize, 0)); }, POLLIN, std::min(All, Idle));
		if (bLate && All < Idle)
		{ // each piece came in time, and all of them together did not
			throw FWireError(ETrouble::Later, Address.Host + " takes too long to answer.");
		}
		if (Read <= 0)
		{
			throw FWireError(ETrouble::Later, Address.Host + (Read == 0 ? " closed the connection." : " stopped answering."));
		}
		Came.append(Piece.data(), static_cast<size_t>(Read));
	}

	std::string FConnection::ReadLine(size_t Most)
	{
		size_t End = Came.find('\n');
		while (End == std::string::npos)
		{
			if (Came.size() > Most)
			{
				throw FWireError(ETrouble::ForGood, Address.Host + " sent a line without an end.");
			}
			const size_t Had = Came.size();
			ReadMore();
			End = Came.find('\n', Had);
		}
		std::string Line = Came.substr(0, End);
		Came.erase(0, End + 1);
		if (Line.ends_with('\r'))
		{
			Line.pop_back();
		}
		return Line;
	}

	std::string FConnection::ReadBytes(size_t Count)
	{
		while (Came.size() < Count)
		{
			ReadMore();
		}
		std::string Out = Came.substr(0, Count);
		Came.erase(0, Count);
		return Out;
	}

	bool FConnection::Wait(std::chrono::milliseconds Most)
	{
		return !Came.empty() || IsWithin(Socket->Handle, POLLIN, Most);
	}

} // namespace Strata::Network
