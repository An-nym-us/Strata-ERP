// Connections to other servers. See ServerConnection.h.
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <winsock2.h>
#	include <ws2tcpip.h>
#	include <wincrypt.h>
#else
#	include <fcntl.h>
#	include <netdb.h>
#	include <poll.h>
#	include <sys/socket.h>
#	include <unistd.h>
#endif

#include "ServerConnection.h"

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <cctype>
#include <mutex>

namespace Strata::Network
{
	namespace
	{

#ifdef _WIN32
		using FHandle = SOCKET;
		constexpr FHandle NoHandle = INVALID_SOCKET;
		void CloseHandleOf(FHandle Handle)
		{
			closesocket(Handle);
		}
		int PollOne(pollfd& One, int Milliseconds)
		{
			return WSAPoll(&One, 1, Milliseconds);
		}
		void SetBlocking(FHandle Handle, bool bBlocking)
		{
			u_long Mode = bBlocking ? 0UL : 1UL;
			ioctlsocket(Handle, static_cast<long>(FIONBIO), &Mode); // untested: one that does not answer is then waited for as long as the system likes
		}
		void SetPatience(FHandle Handle, std::chrono::milliseconds Patience)
		{
			const DWORD Time = static_cast<DWORD>(Patience.count());
			setsockopt(Handle, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&Time), sizeof Time);
			setsockopt(Handle, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&Time), sizeof Time);
		}
		int SendSome(FHandle Handle, std::string_view Text)
		{
			return send(Handle, Text.data(), static_cast<int>(Text.size()), 0);
		}
		void StartNetwork()
		{
			static std::once_flag Once;
			std::call_once(Once, []
			{
				WSADATA Data;
				// Refused, the first connection fails and says so.
				static_cast<void>(WSAStartup(MAKEWORD(2, 2), &Data)); // untested: a program with httplib in it has started it before
			});
		}
#else
		using FHandle = int;
		constexpr FHandle NoHandle = -1;
		void CloseHandleOf(FHandle Handle)
		{
			close(Handle);
		}
		int PollOne(pollfd& One, int Milliseconds)
		{
			return poll(&One, 1, Milliseconds);
		}
		void SetBlocking(FHandle Handle, bool bBlocking)
		{
			const int Flags = fcntl(Handle, F_GETFL, 0);
			fcntl(Handle, F_SETFL, bBlocking ? Flags & ~O_NONBLOCK : Flags | O_NONBLOCK);
		}
		void SetPatience(FHandle Handle, std::chrono::milliseconds Patience)
		{
			const timeval Time{Patience.count() / 1000, (Patience.count() % 1000) * 1000};
			setsockopt(Handle, SOL_SOCKET, SO_RCVTIMEO, &Time, sizeof Time);
			setsockopt(Handle, SOL_SOCKET, SO_SNDTIMEO, &Time, sizeof Time);
		}
		int SendSome(FHandle Handle, std::string_view Text)
		{
			return static_cast<int>(send(Handle, Text.data(), Text.size(), MSG_NOSIGNAL));
		}
		void StartNetwork()
		{
		}
#endif

		bool IsWithin(FHandle Handle, short Events, std::chrono::milliseconds Most)
		{
			pollfd One{Handle, Events, 0};
			return PollOne(One, static_cast<int>(Most.count())) > 0;
		}

		// Connects to one of a server's addresses; NoHandle when it does not answer in time.
		FHandle Reach(const addrinfo& To, std::chrono::milliseconds Patience)
		{
			const FHandle Handle = socket(To.ai_family, To.ai_socktype, To.ai_protocol);
			if (Handle == NoHandle) // untested (never so): connecting without a socket fails too, only later
			{
				return NoHandle; // untested: a system without sockets left
			}
			SetBlocking(Handle, false);
			static_cast<void>(connect(Handle, To.ai_addr, static_cast<socklen_t>(To.ai_addrlen))); // it goes on by itself, and what came of it is asked for below
			sockaddr_storage Other;
			socklen_t Size = sizeof Other;
			const bool bReached = IsWithin(Handle, POLLOUT, Patience) && getpeername(Handle, reinterpret_cast<sockaddr*>(&Other), &Size) == 0; // only a connection has another end
			if (!bReached)
			{
				CloseHandleOf(Handle);
				return NoHandle;
			}
			SetBlocking(Handle, true);
			SetPatience(Handle, Patience);
			return Handle;
		}

		FHandle Connect(const FServerAddress& Address)
		{
			StartNetwork(); // untested: as above, it was started before
			const addrinfo Wanted{0, AF_UNSPEC, SOCK_STREAM, 0, 0, nullptr, nullptr, nullptr};
			addrinfo* Found = nullptr;
			// A name under localhost is this computer and nobody is asked about it (RFC 6761): some systems answer it
			// themselves, others ask the network.
			std::string Lowered = Address.Host;
			std::transform(Lowered.begin(), Lowered.end(), Lowered.begin(), [](unsigned char Letter)
			{ return static_cast<char>(std::tolower(Letter)); });
			const bool bThisComputer = Lowered.ends_with(".localhost") || Lowered.ends_with(".localhost."); // untested: Windows 10 answers these by itself; GitHub's Windows Server, where the tests run too, does not
			if (getaddrinfo(bThisComputer ? "localhost" : Address.Host.c_str(), std::to_string(Address.Port).c_str(), &Wanted, &Found) != 0)
			{
				throw FWireError(ETrouble::Later, "There is no server called " + Address.Host + ".");
			}
			const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> Free(Found, &freeaddrinfo);
			for (const addrinfo* One = Found; One; One = One->ai_next)
			{
				if (const FHandle Handle = Reach(*One, Address.Patience); Handle != NoHandle)
				{
					return Handle;
				}
			}
			throw FWireError(ETrouble::Later, Address.Host + " does not answer on port " + std::to_string(Address.Port) + ".");
		}

		std::string WhyOfOpenSsl()
		{
			const char* const Reason = ERR_reason_error_string(ERR_get_error());
			return Reason ? Reason : "the connection was closed";
		}

#ifdef _WIN32
		// The certificates Windows trusts as roots, read from its own store and added to `Trusted`. OpenSSL's way to
		// Windows' store did not find Gmail's root on one computer where Windows has it (2026-12-17); read this way,
		// what Windows trusts is trusted whatever OpenSSL's way does.
		void AddWindowsRoots(X509_STORE* Trusted)
		{
			const HCERTSTORE Roots = CertOpenSystemStoreW(0, L"ROOT");
			if (!Roots) // untested (always so): every Windows has the store of roots
			{
				return;
			}
			for (PCCERT_CONTEXT One = CertEnumCertificatesInStore(Roots, nullptr); One; One = CertEnumCertificatesInStore(Roots, One))
			{
				const unsigned char* Bytes = One->pbCertEncoded;
				const std::unique_ptr<X509, decltype(&X509_free)> Root(d2i_X509(nullptr, &Bytes, static_cast<long>(One->cbCertEncoded)), &X509_free);
				if (Root) // untested (always so): Windows keeps only certificates it could read
				{
					X509_STORE_add_cert(Trusted, Root.get()); // one already there is kept once
				}
			}
			CertCloseStore(Roots, 0);
			ERR_clear_error(); // a root added twice is no failure for whoever asks OpenSSL next
		}

		// Windows' own judgement of the chain a server sent, for the name it was asked for: what a browser on Windows does.
		// Asked only when OpenSSL found no root for it: on one computer (2026-12-17) neither its way to Windows' store nor the
		// roots read from it reached the check inside the running server, while both did in tests on the same computer.
		bool IsTrustedByWindows(X509_STORE_CTX* Asked, const std::string& Host)
		{
			const auto CertificateOf = [](X509* One) -> PCCERT_CONTEXT
			{
				unsigned char* Bytes = nullptr;
				const int Length = i2d_X509(One, &Bytes);
				const PCCERT_CONTEXT Made = Length > 0 ? CertCreateCertificateContext(X509_ASN_ENCODING, Bytes, static_cast<DWORD>(Length)) : nullptr;
				OPENSSL_free(Bytes);
				return Made;
			};
			const HCERTSTORE Sent = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, nullptr);
			const PCCERT_CONTEXT Leaf = CertificateOf(X509_STORE_CTX_get0_cert(Asked));
			bool bTrusted = false;
			if (Sent && Leaf)
			{
				const STACK_OF(X509)* const Others = X509_STORE_CTX_get0_untrusted(Asked);
				for (int Index = 0; Others && Index < sk_X509_num(Others); ++Index)
				{
					if (const PCCERT_CONTEXT Other = CertificateOf(sk_X509_value(Others, Index)))
					{
						CertAddCertificateContextToStore(Sent, Other, CERT_STORE_ADD_ALWAYS, nullptr);
						CertFreeCertificateContext(Other);
					}
				}
				LPSTR ServerUse = const_cast<LPSTR>(szOID_PKIX_KP_SERVER_AUTH);
				CERT_CHAIN_PARA Para{};
				Para.cbSize = sizeof(Para);
				Para.RequestedUsage.dwType = USAGE_MATCH_TYPE_AND;
				Para.RequestedUsage.Usage = {1, &ServerUse};
				PCCERT_CHAIN_CONTEXT Chain = nullptr;
				if (CertGetCertificateChain(nullptr, Leaf, nullptr, Sent, &Para, 0, nullptr, &Chain))
				{
					std::wstring Name(Host.begin(), Host.end()); // a name Strata connects to is ASCII; another is not matched
					SSL_EXTRA_CERT_CHAIN_POLICY_PARA Server{};
					Server.cbStruct = sizeof(Server);
					Server.dwAuthType = AUTHTYPE_SERVER;
					Server.pwszServerName = Name.data();
					CERT_CHAIN_POLICY_PARA Policy{};
					Policy.cbSize = sizeof(Policy);
					Policy.pvExtraPolicyPara = &Server;
					CERT_CHAIN_POLICY_STATUS Status{};
					Status.cbSize = sizeof(Status);
					bTrusted = CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, Chain, &Policy, &Status) && Status.dwError == 0;
					CertFreeCertificateChain(Chain);
				}
			}
			if (Leaf)
			{
				CertFreeCertificateContext(Leaf);
			}
			if (Sent)
			{
				CertCloseStore(Sent, 0);
			}
			return bTrusted;
		}

		// As IsTrustedByWindows; not trusted when it could not be asked (no memory for the name).
		bool IsTrustedByWindowsSafely(X509_STORE_CTX* Asked, const std::string& Host) noexcept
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

		// review: OpenSSL checks first, name included; only a chain it found no root for is put to Windows, with the name again
		int CheckChain(X509_STORE_CTX* Asked, void* Host) noexcept
		{
			if (X509_verify_cert(Asked) == 1)
			{
				return 1;
			}
			const int Error = X509_STORE_CTX_get_error(Asked);
			if ((Error != X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY && Error != X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT) ||
			    !IsTrustedByWindowsSafely(Asked, *static_cast<const std::string*>(Host)))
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
			const int Count = Sent ? sk_X509_num(Sent) : 0;
			if (Count == 0)
			{
				return "";
			}
			char Name[256] = {};
			X509_NAME_oneline(X509_get_issuer_name(sk_X509_value(Sent, Count - 1)), Name, sizeof Name);
			return std::string("; the last certificate it sent is signed by ") + Name;
		}

		using FContext = std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)>;

		// What a connection trusts: what this computer trusts, and the server's own certificate where one was given. On Windows a
		// chain OpenSSL finds no root for is also put to Windows itself, for `Host`.
		FContext MakeContext(const std::string& Certificate, [[maybe_unused]] const std::string& Host) // Host: Windows alone
		{
			FContext Context(SSL_CTX_new(TLS_client_method()), &SSL_CTX_free);
			SSL_CTX_set_min_proto_version(Context.get(), TLS1_2_VERSION);
			SSL_CTX_set_verify(Context.get(), SSL_VERIFY_PEER, nullptr);
#ifdef _WIN32
			SSL_CTX_load_verify_store(Context.get(), "org.openssl.winstore://");
			AddWindowsRoots(SSL_CTX_get_cert_store(Context.get())); // untested: on the computers tests run on, OpenSSL's own way finds the same roots
#else
			SSL_CTX_set_default_verify_paths(Context.get());
#endif
			if (!Certificate.empty())
			{
				const std::unique_ptr<BIO, decltype(&BIO_free)> Text(BIO_new_mem_buf(Certificate.data(), static_cast<int>(Certificate.size())), &BIO_free);
				const std::unique_ptr<X509, decltype(&X509_free)> Own(PEM_read_bio_X509(Text.get(), nullptr, nullptr, nullptr), &X509_free);
				if (!Own)
				{
					throw FWireError(ETrouble::ForGood, "What was given as the server's certificate is none.");
				}
				X509_STORE* const Trusted = SSL_CTX_get_cert_store(Context.get());
				X509_STORE_add_cert(Trusted, Own.get());
				X509_STORE_set_flags(Trusted, X509_V_FLAG_PARTIAL_CHAIN);
			}
#ifdef _WIN32
			else
			{
				// `Host` lives in the connection, which outlives its context
				SSL_CTX_set_cert_verify_callback(Context.get(), &CheckChain, const_cast<std::string*>(&Host));
			}
#endif
			return Context;
		}

	} // namespace

	FWireError::FWireError(ETrouble InTrouble, const std::string& What)
		: std::runtime_error(ToUtf8(What, "")), Trouble(InTrouble)
	{
	}

	struct FConnection::FSocket
	{
		FHandle Handle = NoHandle;
		FContext Context{nullptr, &SSL_CTX_free};
		std::unique_ptr<SSL, decltype(&SSL_free)> Ssl{nullptr, &SSL_free};

		~FSocket()
		{
			if (Ssl) // untested (always so): this OpenSSL ends nothing where there is nothing, and older ones break down
			{
				SSL_shutdown(Ssl.get());
			}
			ERR_clear_error(); // what went wrong here is nothing to whoever asks OpenSSL next
			CloseHandleOf(Handle);
		}
	};

	FConnection::FConnection(const FServerAddress& InAddress)
		: Socket(std::make_unique<FSocket>()), Address(InAddress)
	{
		Socket->Handle = Connect(Address);
		if (Address.Safety == ESafety::Tls)
		{
			Encrypt();
		}
	}

	FConnection::~FConnection() = default;

	// review: with whom a mail connection is encrypted, and that nothing said before the encryption counts after it
	void FConnection::Encrypt()
	{
		if (!Came.empty())
		{
			throw FWireError(ETrouble::ForGood, Address.Host + " spoke before the connection was encrypted: somebody may be between it and this server.");
		}
		Socket->Context = MakeContext(Address.Certificate, Address.Host);
		Socket->Ssl.reset(SSL_new(Socket->Context.get()));
		SSL* const Ssl = Socket->Ssl.get();
		SSL_set_hostflags(Ssl, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
		// A certificate is for a name or for an address, and each is asked for in its own way.
		X509_VERIFY_PARAM* const Asked = SSL_get0_param(Ssl);
		if (X509_VERIFY_PARAM_set1_ip_asc(Asked, Address.Host.c_str()) != 1)
		{
			SSL_set1_host(Ssl, Address.Host.c_str());
			SSL_set_tlsext_host_name(Ssl, Address.Host.c_str());
		}
		SSL_set_fd(Ssl, static_cast<int>(Socket->Handle));
		if (SSL_connect(Ssl) != 1) // it forgets first what went wrong before, which is not why this fails
		{
			const long Verified = SSL_get_verify_result(Ssl);
			const std::string Why = Verified != X509_V_OK ? "its certificate is not trusted (" + std::string(X509_verify_cert_error_string(Verified)) + (Verified == X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY ? SignerSought(Ssl) : "") + ")" : WhyOfOpenSsl();
			Socket->Ssl.reset();
			throw FWireError(Verified != X509_V_OK ? ETrouble::ForGood : ETrouble::Later, "No encrypted connection to " + Address.Host + ": " + Why + ".");
		}
	}

	bool FConnection::IsEncrypted() const
	{
		return Socket->Ssl != nullptr;
	}

	bool FConnection::IsPrivate() const
	{
		return IsEncrypted() || Address.Host == "127.0.0.1" || Address.Host == "localhost" || Address.Host == "::1";
	}

	void FConnection::Write(std::string_view Text)
	{
		while (!Text.empty())
		{
			const std::string_view Part = Text.substr(0, size_t(1) << 20);
			const int Sent = Socket->Ssl ? SSL_write(Socket->Ssl.get(), Part.data(), static_cast<int>(Part.size())) : SendSome(Socket->Handle, Part);
			if (Sent < 1)
			{
				throw FWireError(ETrouble::Later, "The connection to " + Address.Host + " broke.");
			}
			Text.remove_prefix(static_cast<size_t>(Sent));
		}
	}

	void FConnection::ReadUntil(std::chrono::steady_clock::time_point Moment)
	{
		Deadline = Moment;
	}

	void FConnection::ReadMore()
	{
		if (std::chrono::steady_clock::now() >= Deadline) // untested (>= as >): the very instant it is over
		{                                                 // each piece came in time, and all of them together did not
			throw FWireError(ETrouble::Later, Address.Host + " takes too long to answer.");
		}
		const int Read = Socket->Ssl ? SSL_read(Socket->Ssl.get(), Piece.data(), PieceSize) : static_cast<int>(recv(Socket->Handle, Piece.data(), PieceSize, 0));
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
