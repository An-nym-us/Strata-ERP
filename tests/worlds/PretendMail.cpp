// The tests' mail server. See PretendMail.h.
#ifdef _WIN32
#	include <WinSock2.h>

#	include "basics/WindowsNames.h"
#	include <WS2tcpip.h>
#else
#	include <netdb.h>
#	include <netinet/in.h>
#	include <netinet/tcp.h>
#	include <poll.h>
#	include <sys/select.h>
#	include <sys/socket.h>
#	include <unistd.h>
#endif

#include "OutgoingRule.h"
#include "Strata/Sdk.h"
#include "mail/wire/Mime.h"
#include "worlds/OfTest.h"
#include "worlds/PretendMail.h"
#include "worlds/TrustedRoots.h"

#include <basics/Crypto.h>
#include <basics/Text.h>
#include <basics/WithoutThrowing.h>
#include <server/Certificate.h>
#include <wire/ServerConnection.h>
#include <wire/SocketAddress.h>

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkMemory.h>

#include <openssl/param_build.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <openssl/asn1.h>
#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/params.h>
#include <openssl/tls1.h>
#include <openssl/x509.h>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Pretend
{
	namespace
	{

#ifdef _WIN32
		using FHandle = SOCKET;
		using FSendLength = int; // what send() takes: int on Windows, size_t elsewhere
		void CloseHandleOf(FHandle Handle) noexcept
		{
			closesocket(Handle);
		}
#else
		using FHandle = int;
		using FSendLength = size_t;
		void CloseHandleOf(FHandle Handle) noexcept
		{
			shutdown(Handle, SHUT_RDWR);
			close(Handle);
		}
#endif

		// One certificate for every pretend server of a test: making one takes a while.
		const FShown& OwnPair()
		{
			static constinit TOfTest<FShown> Pair;
			if (Pair->Certificate.empty())
			{
				*Pair = ShownFor({"localhost", "127.0.0.1"});
			}
			return *Pair;
		}

		using FContext = std::shared_ptr<SSL_CTX>;
		using FMemory = std::unique_ptr<BIO, decltype(&BIO_free)>;
		using FX509 = std::unique_ptr<X509, decltype(&X509_free)>;
		using FPrivateKey = std::shared_ptr<EVP_PKEY>;

		FX509 CertificateIn(const FShown& Shown) noexcept
		{
			const FMemory Text(BIO_new_mem_buf(Shown.Certificate.data(), -1), &BIO_free);
			return {PEM_read_bio_X509(Text.get(), nullptr, nullptr, nullptr), &X509_free};
		}

		FPrivateKey KeyIn(const FShown& Shown)
		{
			if (Shown.OddKey)
			{
				return Shown.OddKey;
			}
			const FMemory Text(BIO_new_mem_buf(Shown.Key.data(), -1), &BIO_free);
			return {PEM_read_bio_PrivateKey(Text.get(), nullptr, nullptr, nullptr), &EVP_PKEY_free};
		}

		std::string PemOf(const X509* Certificate)
		{
			const FMemory Out(BIO_new(BIO_s_mem()), &BIO_free);
			PEM_write_bio_X509(Out.get(), Certificate);
			char* Text = nullptr;
			const auto Size = BIO_get_mem_data(Out.get(), &Text);
			return {Text, static_cast<size_t>(Size)};
		}

		FContext ServerContext(const FShown& Shown)
		{
			const FContext Context(SSL_CTX_new(TLS_server_method()), &SSL_CTX_free);
			SSL_CTX_use_certificate(Context.get(), CertificateIn(Shown).get());
			SSL_CTX_use_PrivateKey(Context.get(), KeyIn(Shown).get());
			SSL_CTX_set_max_proto_version(Context.get(), Shown.Newest);
			return Context;
		}

#ifdef _WIN32
		// A key that looks like the one a certificate was made for, and signs nothing anybody would believe: its secret half is made up.
		FPrivateKey KeyLikeThatOf(const X509* Certificate)
		{
			BIGNUM* Product = nullptr;
			BIGNUM* Public = nullptr;
			const EVP_PKEY* const Theirs = X509_get0_pubkey(Certificate);
			EVP_PKEY_get_bn_param(Theirs, "n", &Product);
			EVP_PKEY_get_bn_param(Theirs, "e", &Public);
			const std::unique_ptr<BIGNUM, decltype(&BN_free)> FreeProduct(Product, &BN_free);
			const std::unique_ptr<BIGNUM, decltype(&BN_free)> FreePublic(Public, &BN_free);
			const std::unique_ptr<OSSL_PARAM_BLD, decltype(&OSSL_PARAM_BLD_free)> Parts(OSSL_PARAM_BLD_new(), &OSSL_PARAM_BLD_free);
			OSSL_PARAM_BLD_push_BN(Parts.get(), "n", Product);
			OSSL_PARAM_BLD_push_BN(Parts.get(), "e", Public);
			OSSL_PARAM_BLD_push_BN(Parts.get(), "d", Public);
			const std::unique_ptr<OSSL_PARAM, decltype(&OSSL_PARAM_free)> Values(OSSL_PARAM_BLD_to_param(Parts.get()), &OSSL_PARAM_free);
			const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> Maker(EVP_PKEY_CTX_new_from_name(nullptr, "RSA", nullptr), &EVP_PKEY_CTX_free);
			EVP_PKEY* Made = nullptr;
			EVP_PKEY_fromdata_init(Maker.get());
			EVP_PKEY_fromdata(Maker.get(), &Made, EVP_PKEY_KEYPAIR, Values.get());
			const FPrivateKey Key(Made, &EVP_PKEY_free);
			if (X509_check_private_key(Certificate, Made) != 1)
			{
				throw std::runtime_error("no key could be made up for the certificate");
			}
			return Key;
		}
#endif

		// Whether something comes at a connection, or somebody to be let in at a listening port, in so many milliseconds.
		bool HearsSomething(FHandle Handle, int Milliseconds) noexcept
		{
#ifdef _WIN32
			WSAPOLLFD One{.fd = Handle, .events = POLLRDNORM, .revents = 0};
			return WSAPoll(&One, 1, Milliseconds) > 0;
#else
			pollfd One{Handle, POLLIN, 0};
			return poll(&One, 1, Milliseconds) > 0;
#endif
		}

		// One of this computer's own addresses, as the system takes it.
		struct FPlace
		{
			sockaddr_storage Bytes{};
			socklen_t Size = 0;
			FPlace(const std::string& Address, int Port)
			{
				addrinfo Wanted{};
				Wanted.ai_flags = AI_NUMERICHOST;
				Wanted.ai_socktype = SOCK_STREAM;
				addrinfo* Found = nullptr;
				if (getaddrinfo(Address.c_str(), std::to_string(Port).c_str(), &Wanted, &Found) != 0)
				{
					throw std::runtime_error("the pretended mail server knows no address " + Address);
				}
				std::array<char, sizeof(sockaddr_storage)> Room{};
				size_t Place = 0;
				for (const char Byte : Strata::Network::BytesOfAddress(Found->ai_addr, Found->ai_addrlen))
				{
					Room.at(Place) = Byte;
					++Place;
				}
				Bytes = std::bit_cast<sockaddr_storage>(Room);
				Size = Strata::NumberAs<socklen_t>(Found->ai_addrlen);
				freeaddrinfo(Found);
			}
			sockaddr* Get() noexcept
			{
				return Strata::Network::AddressIn(Bytes);
			}
		};

		// What a server says in place of its own answer to `Line`, by how the line begins; nothing where it answers itself.
		const std::string* SaidFor(const std::map<std::string, std::string>& Says, const std::string& Line)
		{
			const auto Said = std::ranges::find_if(Says, [&Line](const auto& One) noexcept
			{ return Line.starts_with(One.first); });
			return Said == Says.end() ? nullptr : &Said->second;
		}

		// Makes a pretended server late, as on a computer too busy to give its thread a turn: so many milliseconds
		// (STRATA_TEST_LATE) before it takes a connection and before each thing it says. A test that only holds while
		// the server is quick then fails every time, and not once in some hundred runs (tools/test.ps1 -Late).
		void BeLate()
		{
			static const std::chrono::milliseconds Late(Strata::Core::WholeNumber(Strata::Core::EnvironmentValue("STRATA_TEST_LATE")).value_or(0));
			std::this_thread::sleep_for(Late);
		}

		class FSocketTalk : public FTalk
		{
			FHandle Handle;
			FContext Context;
			std::unique_ptr<SSL, decltype(&SSL_free)> Ssl{nullptr, &SSL_free};
			std::string Came{};

		public:
			FSocketTalk(FHandle InHandle, FContext InContext) noexcept
				: Handle(InHandle), Context(std::move(InContext))
			{
				// What is written goes at once: held back until the other end has confirmed what came before, each answer in pieces takes 40 ms longer.
				constexpr int Yes = 1;
				const void* const On = &Yes;
				setsockopt(Handle, IPPROTO_TCP, TCP_NODELAY, static_cast<const char*>(On), sizeof Yes);
			}
			FSocketTalk(const FSocketTalk&) = delete;
			FSocketTalk& operator=(const FSocketTalk&) = delete;
			FSocketTalk(FSocketTalk&&) = delete;
			FSocketTalk& operator=(FSocketTalk&&) = delete;
			~FSocketTalk() override = default;
			void Encrypt() override
			{
				Ssl.reset(SSL_new(Context.get()));
				SSL_set_fd(Ssl.get(), Strata::NumberAs<int>(Handle));
				SSL_accept(Ssl.get());
			}
			bool ReadMore()
			{
				constexpr int Room = 4096;
				std::array<char, Room> Part{};
				const int Read = Ssl ? SSL_read(Ssl.get(), Part.data(), Room) : Strata::NumberAs<int>(recv(Handle, Part.data(), Room, 0));
				Came.append(Part.data(), Strata::NumberAs<size_t>((std::max)(Read, 0)));
				return Read > 0;
			}
			std::string ReadBytes(size_t Count) override
			{
				while (Came.size() < Count && ReadMore())
				{
				}
				const std::string Out = Came.substr(0, Count);
				Came.erase(0, Out.size());
				return Out;
			}
			bool ReadLine(std::string& Out) override
			{
				size_t End = 0;
				while ((End = Came.find('\n')) == std::string::npos)
				{
					if (!ReadMore())
					{
						return false;
					}
				}
				Out = Came.substr(0, End);
				Came.erase(0, End + 1);
				if (Out.ends_with('\r'))
				{
					Out.pop_back();
				}
				return true;
			}
			bool Wait(int Milliseconds) noexcept override
			{
				if (!Came.empty() || (Ssl && SSL_pending(Ssl.get()) > 0))
				{
					return true;
				}
				return HearsSomething(Handle, Milliseconds);
			}
			[[nodiscard]] std::string AskedName() const override
			{
				const char* const Name = Ssl ? SSL_get_servername(Ssl.get(), TLSEXT_NAMETYPE_host_name) : nullptr;
				return (Name != nullptr) ? Name : "";
			}
			[[nodiscard]] bool SaidItEnds() const noexcept override
			{
				return Ssl && (Strata::NumberCutTo<unsigned>(SSL_get_shutdown(Ssl.get())) & unsigned{SSL_RECEIVED_SHUTDOWN}) != 0;
			}
			void Write(const std::string& Text) override
			{
				BeLate();
				if (Ssl)
				{
					SSL_write(Ssl.get(), Text.data(), Strata::NumberAs<int>(Text.size()));
				}
				else
				{
					send(Handle, Text.data(), Strata::NumberAs<FSendLength>(Text.size()), 0);
				}
			}
		};

		// The address between "<" and ">".
		std::string Between(const std::string& Line)
		{
			const size_t From = Line.find('<');
			const size_t To = Line.find('>');
			return From == std::string::npos || To == std::string::npos ? std::string() : Line.substr(From + 1, To - From - 1);
		}

		// An answer with the name of the command it is for in place of each "%".
		std::string WithName(std::string Answer, const std::string& Name)
		{
			for (size_t At = Answer.find('%'); At != std::string::npos; At = Answer.find('%', At + Name.size()))
			{
				Answer.replace(At, 1, Name);
			}
			return Answer;
		}

		std::string Clear(const std::string& Base64)
		{
			std::string Out;
			Strata::Core::Crypto::FromBase64(Base64, Strata::Core::Crypto::EBase64::Standard, Out);
			return Out;
		}

	} // namespace

	FShown ShownFor(const std::vector<std::string>& Names)
	{
		const Strata::Core::FCertificate Made = Strata::Core::MakeCertificate(Names);
		return {.Certificate = Made.Certificate, .Key = Made.Key};
	}

	FShown ShownSignedByAnother(const std::string& SignerAt)
	{
		const FShown Own = ShownFor({"localhost"});
		const FShown Another = ShownFor({"somebody.example"});
		const FX509 Certificate = CertificateIn(Own);
		const std::unique_ptr<X509_NAME, decltype(&X509_NAME_free)> Name(X509_NAME_new(), &X509_NAME_free);
		X509_NAME_add_entry_by_txt(Name.get(), "CN", MBSTRING_UTF8, Strata::Detail::BytesOf("Somebody").data(), -1, -1, 0);
		X509_set_issuer_name(Certificate.get(), Name.get());
		if (!SignerAt.empty())
		{
			const std::unique_ptr<X509_EXTENSION, decltype(&X509_EXTENSION_free)> Where(X509V3_EXT_conf_nid(nullptr, nullptr, NID_info_access, ("caIssuers;URI:" + SignerAt).c_str()), &X509_EXTENSION_free);
			X509_add_ext(Certificate.get(), Where.get(), -1);
		}
		X509_sign(Certificate.get(), KeyIn(Another).get(), EVP_sha256());
		return {.Certificate = PemOf(Certificate.get()), .Key = Own.Key};
	}

	std::optional<FShown> ShownTrustedHere()
	{
		std::optional<FShown> Out;
#ifdef _WIN32
		for (const FTrustedRoot& Certificate : RootsAddedBy([](X509_STORE* Trusted) noexcept
		{ Strata::Network::AddRootsOfThisComputer(Trusted, Strata::Network::ELimitedRoots::LeaveOut); }))
		{
			const bool bGood = X509_cmp_current_time(X509_get0_notAfter(Certificate.get())) > 0 && X509_check_purpose(Certificate.get(), X509_PURPOSE_SSL_SERVER, 0) == 1;
			if (!Out && bGood && (EVP_PKEY_is_a(X509_get0_pubkey(Certificate.get()), "RSA") != 0) && EVP_PKEY_get_bits(X509_get0_pubkey(Certificate.get())) >= 2048)
			{
				Out = FShown{.Certificate = PemOf(Certificate.get()), .Key = "", .OddKey = KeyLikeThatOf(Certificate.get())};
			}
		}
#endif
		return Out;
	}

	int OpenHandles()
	{
#ifdef _WIN32
		DWORD Count = 0;
		if (GetProcessHandleCount(GetCurrentProcess(), &Count) == 0)
		{
			throw std::runtime_error("the system does not say how many things this process holds open");
		}
		return Strata::NumberAs<int>(Count);
#else
		return Strata::NumberAs<int>(std::distance(std::filesystem::directory_iterator("/proc/self/fd"), std::filesystem::directory_iterator()));
#endif
	}

	bool CanListenBeside(int Port)
	{
#ifdef _WIN32
		constexpr int Sharing = SO_REUSEADDR; // on Windows, what lets a second program have the port
#else
		constexpr int Sharing = SO_REUSEPORT; // elsewhere, what does
#endif
		FPlace Own("127.0.0.1", Port);
		const FHandle Other = socket(Own.Bytes.ss_family, SOCK_STREAM, 0);
		constexpr int Yes = 1;
		const void* const On = &Yes;
		setsockopt(Other, SOL_SOCKET, Sharing, static_cast<const char*>(On), sizeof Yes);
		const bool bListens = bind(Other, Own.Get(), Own.Size) == 0 && listen(Other, 1) == 0;
		CloseHandleOf(Other);
		return bListens;
	}

	FTalk::~FTalk() = default;

	bool TalkTo(const std::string& Address, int Port, const std::function<void(FTalk&)>& Say)
	{
		FPlace Server(Address, Port);
		const FHandle Connection = socket(Server.Bytes.ss_family, SOCK_STREAM, 0);
		const bool bConnected = connect(Connection, Server.Get(), Server.Size) == 0;
		if (bConnected)
		{
			FSocketTalk Talking(Connection, nullptr);
			Say(Talking);
		}
		CloseHandleOf(Connection);
		return bConnected;
	}

	bool FHeardLines::Hear(FTalk& Talk, std::string& Line)
	{
		const bool bThere = Talk.ReadLine(Line);
		if (bThere)
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Lines.push_back(Line);
		}
		return bThere;
	}

	std::vector<std::string> FHeardLines::All() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Lines;
	}

	namespace
	{
		// Takes a free port at an address and gives its number; who connects to it is let in only when `bListening`.
		int TakePort(FHandle& Taken, const std::string& Address, bool bListening)
		{
#ifdef _WIN32
			WSADATA Data;
			static_cast<void>(WSAStartup(MAKEWORD(2, 2), &Data)); // refused, taking the port below fails
#endif
			FPlace Own(Address, 0);
			Taken = socket(Own.Bytes.ss_family, SOCK_STREAM, 0);
			if (bind(Taken, Own.Get(), Own.Size) != 0 || (bListening && listen(Taken, 8) != 0))
			{
				throw std::runtime_error("the pretended mail server cannot listen at " + Address);
			}
			getsockname(Taken, Own.Get(), &Own.Size);
			constexpr unsigned Room = 16;
			std::array<char, Room> Digits{};
			getnameinfo(Own.Get(), Own.Size, nullptr, 0, Digits.data(), Room, NI_NUMERICSERV);
			return std::stoi(Digits.data());
		}
	} // namespace

	struct FNobody::FState
	{
		FHandle Taken{};
	};

	FNobody::FNobody() noexcept(false)
		: State(std::make_unique<FState>())
	{
		Port = TakePort(State->Taken, "127.0.0.1", false);
	}

	FNobody::~FNobody()
	{
		CloseHandleOf(State->Taken);
	}

	struct FListener::FState
	{
		FState() = default;
		FState(const FState&) = delete;
		FState& operator=(const FState&) = delete;
		FState(FState&&) = delete;
		FState& operator=(FState&&) = delete;
		~FState() = default;

		FHandle Listening{};
		std::atomic<bool> bStop = false;
	};

	void AllowPretendServers()
	{
		Strata::Network::FOutgoingRule Rule;
		for (const char* const Place : {"127.0.0.1:*", "127.0.0.2:*", "[::1]:*"})
		{
			Rule.Inside.push_back(Strata::Network::ReadInsidePlace(Place, true));
		}
		Strata::Network::SetRuleOfTheSettings(Rule);
	}

	FListener::FListener(bool bTls, std::function<void(FTalk&)> InServe, std::string InAddress, const std::optional<FShown>& InShown, bool bTogether)
		: Address(std::move(InAddress)), State(std::make_unique<FState>())
	{
		AllowPretendServers();
		const FShown& Shown = InShown ? *InShown : OwnPair();
		Certificate = Shown.Certificate;
		Port = TakePort(State->Listening, Address, true);
		Thread = std::thread([this, bTls, bTogether, Serve = std::move(InServe), Context = ServerContext(Shown)]
		{
			const auto Talk = [&](FHandle One)
			{
				BeLate();
				{
					FSocketTalk Talking(One, Context);
					if (bTls)
					{
						Talking.Encrypt();
					}
					Serve(Talking);
				}
				CloseHandleOf(One);
			};
			std::vector<std::thread> Together;
			while (!State->bStop)
			{
				if (!HearsSomething(State->Listening, 100))
				{
					continue;
				}
				const FHandle One = accept(State->Listening, nullptr, nullptr);
				if (bTogether)
				{
					Together.emplace_back(Talk, One);
				}
				else
				{
					Talk(One);
				}
			}
			for (std::thread& One : Together)
			{
				One.join();
			}
		});
	}

	FListener::~FListener()
	{
		State->bStop = true; // seen within a tenth of a second: waking it by connecting failed when the computer had no ports left
		Strata::Core::WithoutThrowing("waiting for a pretended server to end", [this]
		{ Thread.join(); });
		CloseHandleOf(State->Listening);
	}

	FPostOffice::FPostOffice(ESafety InSafety, const std::string& Address, const std::optional<FShown>& Shown) noexcept(false)
		: Safety(InSafety)
	{
		Listener = std::make_unique<FListener>(Safety == ESafety::Tls, [this](FTalk& Talk)
		{ Serve(Talk); }, Address, Shown);
	}

	std::vector<FTaken> FPostOffice::Taken() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Letters;
	}

	FTaken FPostOffice::LastTaken() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		if (Letters.empty())
		{
			throw std::runtime_error("the pretended mail server took no letter");
		}
		return Letters.back();
	}

	// The login, in whichever of the three ways it is asked for. Gives the answer, which begins with 235 for who is let in.
	std::string FPostOffice::LetIn(FTalk& Talk, const std::string& Line)
	{
		const std::string Way = Line.substr(5, Line.find(' ', 5) - 5);
		if (User.empty())
		{
			return "503 5.5.1 nobody logs in here";
		}
		if (Way != "XOAUTH2" && Offers.find(Way) == std::string::npos)
		{
			return "504 5.5.4 no login by " + Way;
		}
		const auto Ask = [&](const char* Question)
		{
			std::string Answer;
			Talk.Write(std::string("334 ") + Question + "\r\n");
			Lines.Hear(Talk, Answer);
			return Clear(Answer);
		};
		bool bRight = false;
		if (Way == "PLAIN")
		{
			bRight = Clear(Line.substr(11)) == std::string(1, '\0') + User + std::string(1, '\0') + Password;
		}
		else if (Way == "LOGIN")
		{
			const std::string Name = Ask("VXNlcm5hbWU6");
			const std::string Word = Ask("UGFzc3dvcmQ6");
			bRight = Name == User && Word == Password;
		}
		else
		{
			bRight = !Token.empty() && Clear(Line.substr(13)) == "user=" + User + "\x01" + "auth=Bearer " + Token + "\x01\x01";
			if (!bRight && bAsksWhy)
			{
				Ask("eyJzdGF0dXMiOiI0MDEifQ==");
			}
		}
		return bRight ? "235 welcome" : "535 5.7.8 wrong name or password";
	}

	// The answer to "MAIL FROM" and "RCPT TO", with what they name put into the letter that begins.
	std::string FPostOffice::Begin(const std::string& Line, bool bIn, FTaken& Now) const
	{
		if (Line.starts_with("MAIL FROM"))
		{
			if (!bIn || bBusy)
			{
				return bBusy ? "451 4.3.2 busy, try later" : "530 log in first";
			}
			if (!Now.From.empty())
			{
				return "503 5.5.1 one letter after the other";
			}
			Now.From = Between(Line);
			Now.bLetters = Line.ends_with("> SMTPUTF8");
			return "250 ok";
		}
		Now.To = Between(Line);
		const std::string Both = Now.From + Now.To;
		if (Now.bLetters != std::ranges::any_of(Both, [](char One) noexcept
		{ return Strata::NumberCutTo<unsigned char>(One) > 127; }))
		{
			return "553 5.6.7 letters beyond ASCII, and nobody said so";
		}
		return Now.To == Unknown ? "550 5.1.1 no such mailbox here" : "250 ok";
	}

	void FPostOffice::Take(FTalk& Talk, FTaken& Now)
	{
		Talk.Write("354 go on\r\n");
		for (std::string Line; Talk.ReadLine(Line) && Line != ".";)
		{
			Now.Raw += (Line.starts_with('.') ? Line.substr(1) : Line) + "\r\n";
		}
		if (WhileTaken)
		{
			WhileTaken();
		}
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Letters.push_back(std::exchange(Now, {}));
	}

	void FPostOffice::Serve(FTalk& Talk)
	{
		++Count;
		Talk.Write(Hello + "\r\n");
		bool bIn = User.empty();
		bool bOpen = Safety == ESafety::StartTls;
		FTaken Now;
		for (std::string Line; Lines.Hear(Talk, Line) && Line != "QUIT";)
		{
			if (const std::string* Said = SaidFor(Says, Line))
			{ // always a whole line: a test that forgot its end had each client wait its ten minutes for the rest
				Talk.Write(*Said + (Said->ends_with("\r\n") ? "" : "\r\n"));
			}
			else if (Line.starts_with("EHLO"))
			{
				Talk.Write("250-pretend\r\n250-" + (bOpen ? OffersOpen : Offers) + "\r\n250 8BITMIME\r\n");
			}
			else if (Line == "STARTTLS" && bOpen)
			{
				Talk.Write("220 go on\r\n" + Injected);
				Talk.Encrypt();
				bOpen = false;
			}
			else if (bOpen)
			{
				Talk.Write("530 5.7.0 encrypt first\r\n");
			}
			else if (Line.starts_with("AUTH"))
			{
				const std::string Answer = LetIn(Talk, Line);
				bIn = Answer.starts_with("235");
				Talk.Write(Answer + "\r\n");
			}
			else if (Line.starts_with("MAIL FROM") || Line.starts_with("RCPT TO"))
			{
				Talk.Write(Begin(Line, bIn, Now) + "\r\n");
			}
			else if (Line == "DATA")
			{
				Take(Talk, Now);
				if (bHangsUp)
				{
					return;
				}
				Talk.Write(Verdict + "\r\n");
			}
			else
			{
				Now = Line == "RSET" ? FTaken() : Now;
				Talk.Write(Line == "RSET" ? "250 ok\r\n" : "500 what?\r\n");
			}
		}
	}

	FProvider::FProvider() noexcept(false)
	{
		Listener = std::make_unique<FListener>(true, [this](FTalk& Talk)
		{ Serve(Talk); });
	}

	std::vector<std::string> FProvider::Asked() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Forms;
	}

	// What the form gets: a permission for the code or for the one to get the next with, else an error.
	std::string FProvider::Answer(const std::string& Form)
	{
		const auto Says = [&Form](const std::string& Value)
		{
			return ("&" + Form + "&").find("&" + Value + "&") != std::string::npos;
		};
		const bool bCode = Says("grant_type=authorization_code") && Says("code=" + Code);
		const bool bNext = Says("grant_type=refresh_token") && Says("refresh_token=" + Refresh);
		if (!Trouble.empty() || (!bCode && !bNext))
		{
			return R"({"error": ")" + (Trouble.empty() ? "invalid_grant" : Trouble) + R"(", "error_description": "No more of that."})";
		}
		std::string Out = R"({"access_token": ")" + Access + R"(", "token_type": "Bearer", "expires_in": )" + std::to_string(Lasts);
		if (bNext && bGivesNewEachTime)
		{
			Refresh += "-next";
			Out += R"(, "refresh_token": ")" + Refresh + R"(")";
		}
		if (bCode)
		{
			std::string Who = Mail::Wire::ToBase64(Claims.empty() ? R"({"email": ")" + Address + R"("})" : Claims);
			std::erase_if(Who, [](char One) noexcept
			{ return One == '=' || One == '\r' || One == '\n'; });
			Out += R"(, "refresh_token": ")" + Refresh + R"(", "id_token": "e30.)" + Who + R"(.x")";
		}
		return Out + "}";
	}

	void FProvider::Serve(FTalk& Talk)
	{
		size_t Length = 0;
		for (std::string Line; Talk.ReadLine(Line) && !Line.empty();)
		{
			if (Line.starts_with("Content-Length: "))
			{
				Length = std::stoul(Line.substr(16));
			}
		}
		if (Length == 0)
		{
			return; // it did not trust this server, and said nothing
		}
		if (WhileAsked)
		{
			WhileAsked();
		}
		const std::string Form = Talk.ReadBytes(Length);
		std::string Said = WholeAnswer;
		if (Said.empty() && Trouble != "away")
		{
			Said = Answer(Form);
		}
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Forms.push_back(Form);
		}
		const std::string Went = WholeAnswer.empty() && Said.starts_with(R"({"error")") ? "400 Bad Request" : Status;
		Talk.Write("HTTP/1.1 " + (Said.empty() ? "503 Away" : Went) +
		           "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(Said.size()) + "\r\nConnection: close\r\n\r\n" + Said);
	}

	FMailbox::FMailbox(FPostOffice::ESafety InSafety, const std::string& Address) noexcept(false)
		: Safety(InSafety)
	{
		Listener = std::make_unique<FListener>(Safety == FPostOffice::ESafety::Tls, [this](FTalk& Talk)
		{ Serve(Talk); }, Address);
	}

	uint32_t FMailbox::Put(const std::string& Raw)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Letters.push_back({.Number = Next, .Raw = Raw});
		return Next++;
	}

	void FMailbox::Remove(uint32_t Number)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		std::erase_if(Letters, [Number](const FKept& One) noexcept
		{ return One.Number == Number; });
	}

	std::vector<uint32_t> FMailbox::Read() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		std::vector<uint32_t> Out;
		for (const FKept& One : Letters)
		{
			if (One.bRead)
			{
				Out.push_back(One.Number);
			}
		}
		return Out;
	}

	// What a "UID FETCH" gives: of every letter from a number on its size, or one letter.
	std::string FMailbox::Fetched(const std::string& Command)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const auto Number = Strata::NumberAs<uint32_t>(std::stoul(Command.substr(10)));
		const bool bSizes = Strata::HasPart(Command, "RFC822.SIZE");
		const bool bHead = Strata::HasPart(Command, "[HEADER]");
		std::string Out;
		for (size_t At = 0; At < Letters.size(); ++At)
		{
			const FKept& One = Letters.at(At);
			const std::string Begin = "* " + std::to_string(At + 1) + " FETCH (UID " + std::to_string(One.Number);
			if (bSizes && (One.Number >= Number || At + 1 == Letters.size())) // "*" is the last one, however low its number
			{
				Out += Begin + " RFC822.SIZE " + std::to_string((SaidSize != 0U) ? SaidSize.load() : One.Raw.size()) + ")\r\n";
			}
			else if (!bSizes && One.Number == Number && Number != Gone)
			{
				const std::string Text = bHead ? One.Raw.substr(0, One.Raw.find("\r\n\r\n") + 4) : One.Raw;
				Out.append(Begin).append(bHead ? " BODY[HEADER] {" : " BODY[] {").append(std::to_string((LieAboutSize != 0U) ? LieAboutSize.load() : Text.size())).append("}\r\n").append(Text).append(")\r\n");
			}
		}
		return Out;
	}

	void FMailbox::Idle(FTalk& Talk)
	{
		const auto Last = [this]
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return Next;
		};
		const uint32_t Before = Last();
		++Listening; // only now: a letter put in once this is counted is told of
		Talk.Write(BeforeListening + "+ idling\r\n");
		bool bTold = false;
		while (!Talk.Wait(5))
		{
			if (!bTold && Last() != Before)
			{
				Talk.Write("* 9 EXISTS\r\n");
				bTold = true;
			}
		}
		std::string Done;
		Lines.Hear(Talk, Done);
	}

	// Whether the name and the password are right, or the permission is.
	bool FMailbox::LetIn(FTalk& Talk, const std::string& Command)
	{
		if (Command.starts_with("LOGIN "))
		{
			return Command == "LOGIN \"" + User + "\" \"" + Password + "\"";
		}
		const bool bRight = !Token.empty() && Clear(Command.substr(21)) == "user=" + User + "\x01" + "auth=Bearer " + Token + "\x01\x01";
		if (!bRight)
		{
			Talk.Write("+ eyJzdGF0dXMiOiI0MDEifQ==\r\n");
			std::string Empty;
			Lines.Hear(Talk, Empty);
		}
		return bRight;
	}

	std::string FMailbox::Opened()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return "* " + std::to_string(Letters.size()) + " EXISTS\r\n* OK [UIDVALIDITY " + std::to_string(Edition) + "] same numbers\r\n* OK [UIDNEXT " + std::to_string(Next) + "] next\r\n";
	}

	void FMailbox::MarkRead(uint32_t Number)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		for (FKept& One : Letters)
		{
			One.bRead = One.bRead || One.Number == Number;
		}
	}

	void FMailbox::Serve(FTalk& Talk)
	{
		++Count;
		Talk.Write("* OK pretend mailbox\r\n");
		bool bIn = false;
		bool bOpen = Safety == FPostOffice::ESafety::StartTls;
		for (std::string Line; Lines.Hear(Talk, Line);)
		{
			const size_t Space = Line.find(' ');
			const std::string Name = Line.substr(0, Space);
			const std::string Command = Space == std::string::npos ? "" : Line.substr(Space + 1);
			const auto End = [&](bool bGood, const std::string& Text)
			{
				Talk.Write(std::string(Name).append(bGood ? " OK " : " NO ").append(Text).append("\r\n"));
			};
			if (Command == "LOGOUT")
			{
				End(true, "bye");
				return;
			}
			if (const std::string* Said = SaidFor(Says, Command))
			{
				Talk.Write(WithName(*Said, Name));
			}
			else if (Command == "STARTTLS" && bOpen)
			{
				End(true, "go on");
				Talk.Encrypt();
				bOpen = false;
			}
			else if (Command == "CAPABILITY")
			{
				Talk.Write("* CAPABILITY IMAP4rev1 " + (bIn ? OffersWithin.value_or(Offers) : Offers) + "\r\n");
				End(true, "that is all");
			}
			else if (bOpen)
			{
				End(false, "[PRIVACYREQUIRED] encrypt first");
			}
			else if (Command.starts_with("LOGIN ") || Command.starts_with("AUTHENTICATE XOAUTH2 "))
			{
				bIn = LetIn(Talk, Command);
				End(bIn, bIn ? "welcome" : "[AUTHENTICATIONFAILED] wrong name, password or permission");
			}
			else if (!bIn)
			{
				End(false, "log in first");
			}
			else if (Command == "SELECT INBOX")
			{
				Talk.Write(Opened());
				End(true, "[READ-WRITE] open");
			}
			else if (Command.starts_with("UID FETCH " + std::to_string(BreaksAt) + " "))
			{
				return;
			}
			else if (Command.starts_with("UID FETCH "))
			{
				if (WhileFetched && !Strata::HasPart(Command, "RFC822.SIZE"))
				{
					WhileFetched(Talk);
				}
				Talk.Write(Fetched(Command));
				End(true, "fetched");
			}
			else if (Command.starts_with("UID STORE "))
			{
				MarkRead(Strata::NumberAs<uint32_t>(std::stoul(Command.substr(10))));
				End(true, "stored");
			}
			else if (Command == "IDLE")
			{
				Idle(Talk);
				End(true, "enough");
			}
			else
			{
				End(false, "what?");
			}
		}
	}

	std::string SentAsWritten(int Port, const std::vector<std::string>& Pieces, std::chrono::milliseconds Between, bool bLeaves)
	{
		BIO* const Connection = BIO_new_connect(("127.0.0.1:" + std::to_string(Port)).c_str());
		if ((Connection == nullptr) || BIO_do_connect(Connection) != 1) // the fuzz programs use this file too, without the test macros
		{
			BIO_free_all(Connection);
			throw std::runtime_error("The pretended server does not answer on port " + std::to_string(Port) + ".");
		}
		for (const std::string& Piece : Pieces)
		{
			BIO_write(Connection, Piece.data(), Strata::NumberAs<int>(Piece.size()));
			std::this_thread::sleep_for(Between);
		}
		std::string Out;
		constexpr int Room = 4096;
		std::array<char, Room> Part{};
		for (int Size = 1; !bLeaves && Size > 0;)
		{
			Size = BIO_read(Connection, Part.data(), Room);
			Out.append(Part.data(), Strata::NumberAs<size_t>((std::max)(Size, 0)));
		}
		BIO_free_all(Connection);
		return Out;
	}
} // namespace Pretend
