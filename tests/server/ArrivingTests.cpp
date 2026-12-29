// What somebody nobody knows may hold of the server by sending slowly (src/server/ArrivingTurns.h, 486): small bodies, and on
// encrypted connections handshakes and heads.
#include "server/ArrivingTurns.h"
#include "Harness.h"
#include "OutgoingRule.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "login/PasswordLine.h"
#include "server/Certificate.h"
#include "server/HttpEdge.h"
#include "server/PersonsShare.h"
#include "wire/ServerConnection.h"
#include "worlds/FixedText.h"
#include "worlds/LoginWorld.h"
#include "worlds/SharePatience.h"

#include <openssl/err.h>
#include <openssl/ssl.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <openssl/bio.h>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;

namespace
{
	constexpr std::chrono::milliseconds ShortTime{1000}; // in place of the time a sender has
	constexpr FFixedText Local = "127.0.0.1", Nobody = R"({"login": "nobody", "password": "x"})";

	Network::FConnection Connected(int Port, const std::string& Certificate = "")
	{
		return Network::FConnection({.Host = Local, .Port = Port, .Safety = Certificate.empty() ? Network::ESafety::None : Network::ESafety::Tls, .Certificate = Certificate, .Patience = std::chrono::minutes(5), .Rule = Network::OperatorsOwnRule()});
	}

	// A login whose body is said to be longer than what comes, a space at a time, for as long as this lives.
	struct FSlowLogin
	{
		FSlowLogin(int Port, const std::string& Address)
			: Connection(Connected(Port))
		{
			Connection.Write("POST /api/session/login HTTP/1.1\r\nHost: 127.0.0.1\r\nX-Forwarded-For: " + Address + "\r\nContent-Type: application/json\r\nContent-Length: 60000\r\n\r\n{");
			Dripping = std::jthread([this]
			{
				try
				{
					for (; !bEnd; std::this_thread::sleep_for(std::chrono::milliseconds(20)))
					{
						Connection.Write(" ");
					}
				}
				catch (const Network::FWireError&)
				{
					return; // the server hung up: what it holds then says so
				}
			});
		}
		~FSlowLogin()
		{
			bEnd = true; // and its thread is waited for, as it goes first
		}
		FSlowLogin(const FSlowLogin&) = delete;
		FSlowLogin& operator=(const FSlowLogin&) = delete;
		FSlowLogin(FSlowLogin&&) = delete;
		FSlowLogin& operator=(FSlowLogin&&) = delete;

	private:
		Network::FConnection Connection;
		std::atomic<bool> bEnd = false;
		std::jthread Dripping{}; // last: it uses the others
	};

	// The browser's end of an encrypted connection, whose bytes the test sends itself, as few at a time as it likes.
	class FSentByHand
	{
	public:
		// `Earlier`: a session the server gave another one, to go on with.
		explicit FSentByHand(int Port, SSL_SESSION* Earlier = nullptr)
			: Wire(Connected(Port))
		{
			CHECK(!Earlier || SSL_set_session(Session.get(), Earlier) == 1);
			SSL_set_bio(Session.get(), Came, Goes);
			while (SSL_connect(Session.get()) != 1)
			{
				Wire.Write(Encrypted());
				Hear();
			}
			Wire.Write(Encrypted());
		}
		FSentByHand(const FSentByHand&) = delete;
		FSentByHand& operator=(const FSentByHand&) = delete;
		FSentByHand(FSentByHand&&) = delete;
		FSentByHand& operator=(FSentByHand&&) = delete;
		~FSentByHand() = default;

		// The server may have had enough before the end: what it says then, or that it hung up, is asked for next.
		void Send(const std::string& Text)
		{
			Wire.TryWrite(Encrypted(Text));
		}
		// Says that nothing more comes. The connection below it stays open.
		void SayGoodbye()
		{
			CHECK(SSL_shutdown(Session.get()) >= 0);
			Wire.Write(Encrypted());
		}
		// Whether it goes on with an earlier session, and what another needs to go on with this one, once it was answered.
		[[nodiscard]] bool GoesOn() const noexcept
		{
			return SSL_session_reused(Session.get()) == 1;
		}
		[[nodiscard]] std::unique_ptr<SSL_SESSION, decltype(&SSL_SESSION_free)> ForAnother() const noexcept
		{
			return {SSL_get1_session(Session.get()), &SSL_SESSION_free};
		}
		// Sends this in two parts, and this long nothing between them.
		void SendInTwo(const std::string& Text, std::chrono::milliseconds Pause)
		{
			const std::string Bytes = Encrypted(Text);
			Wire.Write(Bytes.substr(0, Bytes.size() / 2));
			std::this_thread::sleep_for(Pause);
			Wire.TryWrite(Bytes.substr(Bytes.size() / 2));
		}
		// Sends the first whole and of the second a half, all at once.
		void SendAndHalf(const std::string& Whole, const std::string& Half)
		{
			const std::string First = Encrypted(Whole);
			const std::string Second = Encrypted(Half);
			Wire.Write(First + Second.substr(0, Second.size() / 2));
		}
		// Sends this a byte at a time, but for the last. Whether the server had enough of it before that.
		bool IsEndedWhileSending(const std::string& Text)
		{
			const std::string Bytes = Encrypted(Text);
			try
			{
				for (size_t At = 0; At + 1 < Bytes.size(); ++At)
				{
					Wire.Write(Bytes.substr(At, 1));
					while (Wire.Wait(std::chrono::milliseconds(20)))
					{
						if (!Hear().empty())
						{
							return true;
						}
					}
				}
			}
			catch (const Network::FWireError&) // it hung up
			{
				return true;
			}
			return false;
		}
		// What the server says, up to these words; without them if it hangs up before.
		std::string SaysUntil(const std::string& Words)
		{
			std::string Said;
			try
			{
				while (!Has(Said, Words))
				{
					Said += Hear();
				}
			}
			catch (const Network::FWireError&)
			{
				return Said; // it hung up
			}
			return Said;
		}

	private:
		// What has to go over the wire now, with this text encrypted behind it.
		std::string Encrypted(const std::string& Text = "")
		{
			CHECK(Text.empty() || SSL_write(Session.get(), Text.data(), static_cast<int>(Text.size())) == static_cast<int>(Text.size()));
			std::string Out(BIO_ctrl_pending(Goes), '\0');
			CHECK(Out.empty() || BIO_read(Goes, Out.data(), static_cast<int>(Out.size())) == static_cast<int>(Out.size()));
			return Out;
		}
		// Waits for one byte more, and gives the words that are whole with it.
		std::string Hear()
		{
			const std::string Byte = Wire.ReadBytes(1);
			CHECK_EQ(BIO_write(Came, Byte.data(), 1), 1);
			constexpr int MostOfRecord = 16384;
			std::string Out(MostOfRecord, '\0');
			const int Read = (SSL_is_init_finished(Session.get()) != 0) ? SSL_read(Session.get(), Out.data(), MostOfRecord) : 0;
			Out.resize(Read > 0 ? static_cast<size_t>(Read) : 0);
			return Out;
		}

		Network::FConnection Wire;
		const std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)> Rules{SSL_CTX_new(TLS_client_method()), &SSL_CTX_free};
		const std::unique_ptr<SSL, decltype(&SSL_free)> Session{SSL_new(Rules.get()), &SSL_free}; // has the two below
		BIO* const Came = BIO_new(BIO_s_mem());
		BIO* const Goes = BIO_new(BIO_s_mem());
	};

	// Whether it comes true, tried again when the server hung up. It waits five seconds for whoever falls silent, and a computer too
	// busy to give the test its turn for as long looks just like that.
	bool ComesTrue(const std::function<bool()>& Try)
	{
		return Becomes([&]
		{
			try
			{
				return Try();
			}
			catch (const Network::FWireError&)
			{
				return false;
			}
		});
	}
	// One that has shaken hands with the server.
	std::unique_ptr<FSentByHand> Greeted(int Port, SSL_SESSION* Earlier = nullptr)
	{
		std::unique_ptr<FSentByHand> Browser;
		CHECK(ComesTrue([&]
		{
			Browser = std::make_unique<FSentByHand>(Port, Earlier);
			return true;
		}));
		return Browser;
	}

	// Answers after a while, and says whether whoever asked had gone by then; at /api/long with one in two parts, each
	// of them that late. Leaves an error of OpenSSL's behind before a body is read, as a key that does not fit does.
	struct FAnswersLate : Server::IAnswers
	{
		FAnswersLate() noexcept = default;
		FAnswersLate(const FAnswersLate&) = delete;
		FAnswersLate& operator=(const FAnswersLate&) = delete;
		FAnswersLate(FAnswersLate&&) = delete;
		FAnswersLate& operator=(FAnswersLate&&) = delete;
		~FAnswersLate() override = default;

		bool IsThere(const Server::FHeaders& /*In*/) noexcept override
		{
			ERR_raise(ERR_LIB_USER, ERR_R_INTERNAL_ERROR);
			return true;
		}
		bool IsKnown(const std::string& /*Path*/, const Server::FHeaders& /*In*/) noexcept override
		{
			return true;
		}
		std::optional<Server::FReply> RefuseForm(const std::string& /*Path*/, const Server::FHeaders& /*In*/, uint64_t /*Length*/) noexcept override
		{
			return std::nullopt;
		}
		int64_t WhoSends(const std::string& /*Path*/, const Server::FHeaders& /*In*/) noexcept override
		{
			return 0;
		}
		Server::FReply Answer(const std::string& /*Method*/, const std::string& Path, const std::string& Body, const Server::FHeaders& /*In*/) override
		{
			Server::FReply Out;
			if (Path == "/api/long")
			{
				static constexpr std::string_view Words = "begun, ended";
				Out.Size = Words.size();
				Out.Read = [Pause = Takes](uint64_t At, size_t)
				{
					std::this_thread::sleep_for(Pause);
					return std::string(At == 0 ? Words.substr(0, Words.find(',')) : Words.substr(At));
				};
				return Out;
			}
			std::this_thread::sleep_for(Takes);
			Out.Body = Server::HasAskerGone() ? "gone" : "there" + Body;
			return Out;
		}
		std::chrono::milliseconds Takes{0};
	};

	// Answers at once, but at /api/leaves only when whoever asked is seen to have gone.
	struct FSeesThemGo final : FAnswersLate
	{
		FSeesThemGo() = default;
		FSeesThemGo(const FSeesThemGo&) = delete;
		FSeesThemGo& operator=(const FSeesThemGo&) = delete;
		FSeesThemGo(FSeesThemGo&&) = delete;
		FSeesThemGo& operator=(FSeesThemGo&&) = delete;
		~FSeesThemGo() override = default;

		Server::FReply Answer(const std::string& /*unused*/, const std::string& Path, const std::string& /*Body*/, const Server::FHeaders& /*unused*/) override
		{
			++Asked;
			SeenToGo += Path == "/api/leaves" && Becomes(Server::HasAskerGone) ? 1 : 0;
			Server::FReply Out;
			Out.Body = "there";
			return Out;
		}
		std::atomic<int> Asked{0}, SeenToGo{0};
	};

	// Has a login wait for its hash while `Look` runs, and says what it was answered.
	int LookWhileOneWaits(const std::function<int()>& LogsIn, const std::function<void()>& Look)
	{
		auto& Line = Core::Auth::PasswordLine();
		Line.SetSize({.Turns = 0});
		int Status = 0;
		std::thread Asking([&]
		{ Status = LogsIn(); });
		CHECK(Becomes([&]
		{ return Line.WaitingNow() == 1; }));
		Look();
		Line.SetSize();
		Asking.join();
		return Status;
	}

	void BodyTests()
	{
		Run("arriving: so many small bodies of one address are waited for, one more is told to come again, and other addresses, those who are logged in and what has no body are answered (486)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			std::string ErrorText;
			Server::FServer Http;
			Http.TrustProxies({Local});
			CHECK(Http.Start(Local, 0, ErrorText));
			Server::SetSmallBodyTime(std::chrono::minutes(10)); // so slow a body is not waited for else
			const auto Ask = [&](const char* Method, const char* Path, const std::string& Address, Server::FHeaders Who = {})
			{
				Who.emplace_back("X-Forwarded-For", Address);
				const std::string Posted = Who.size() > 1 ? "{}" : Nobody;
				return Server::Request(Local, Http.Port(), Method, Path, Method == std::string("POST") ? Posted : "", Who);
			};
			const std::string Slow = "198.51.100.1";
			const std::string Other = "198.51.100.2";
			Core::FFairTurns& Bodies = Server::SmallBodies();
			{
				FTurnsTaken Taken(Bodies, Server::CustomerOf(Slow), Server::MostSmallBodiesEach - 1);
				CHECK_EQ(Ask("POST", "/api/session/login", Slow).Status, 401); // the last there is
				const FSlowLogin Last(Http.Port(), Slow);
				CHECK(Becomes([&]
				{ return Bodies.Held() == Server::MostSmallBodiesEach; }));
				const Server::FReply Refused = Ask("POST", "/api/session/login", Slow);
				CHECK(Refused.Status == 503 && Has(Refused.Body, "arriving slowly") && Refused.Header("Retry-After") == "5");
				CHECK_EQ(Ask("POST", "/api/session/login", Other).Status, 401);
				CHECK_EQ(Ask("GET", "/api/session", Slow).Status, 401);
				CHECK_EQ(Ask("POST", "/api/models/sale.order/search", Slow, Sal).Status, 200);
				Taken.EndOne();
				CHECK_EQ(Ask("POST", "/api/session/login", Slow).Status, 401);
			}
			CHECK(Becomes([&]
			{ return Bodies.Held() == 0; })); // the slow one left without the rest: its turn comes free all the same
			{
				const FTurnsTaken All(Bodies, 1, Server::MostSmallBodies); // as if of many addresses
				CHECK_EQ(Ask("POST", "/api/session/login", Other).Status, 503);
				CHECK_EQ(Ask("POST", "/api/models/sale.order/search", Other, Sal).Status, 200);
			}
			Server::SetSmallBodyTime(std::chrono::seconds(20));
			// One whose body is there holds none, however long its answer takes.
			const int Answered = LookWhileOneWaits([&]
			{ return Ask("POST", "/api/session/login", Slow).Status; }, [&]
			{ CHECK_EQ(Bodies.Held(), 0); });
			CHECK_EQ(Answered, 401);
		});

		Run("arriving: a few addresses that take all the small bodies they may leave some for others, one customer's networks count together, and somebody known waits their own turn", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			std::string ErrorText;
			Server::FServer Http;
			Http.TrustProxies({Local});
			CHECK(Http.Start(Local, 0, ErrorText));
			const auto Enter = [&](const std::string& Address)
			{ return Server::Request(Local, Http.Port(), "POST", "/api/session/login", Nobody, {{"X-Forwarded-For", Address}}).Status; };
			const auto Taken = [](const std::string& Address, int Count)
			{ return std::make_unique<FTurnsTaken>(Server::SmallBodies(), Server::StrangerOf({{Server::RemoteAddress, Address}}), Count); };
			constexpr int Each = Server::MostSmallBodiesEach;
			{
				const auto First = Taken("2001:db8:5:1::1", Each);
				const auto Second = Taken("2001:db8:5:2::1", Each);
				CHECK(Enter("2001:db8:5:3::1") == 503 && Enter("2001:db8:6::1") == 401);
			}
			const auto First = Taken("198.51.100.3", Each);
			const auto Second = Taken("198.51.100.4", Each);
			const auto Third = Taken("198.51.100.5", Each);
			const auto Fourth = Taken("198.51.100.6", Each - 1);
			CHECK_EQ(Enter("198.51.100.1"), 401); // the last there is, for one who has none
			CHECK(Becomes([]
			{ return Server::SmallBodies().Held() == Server::MostSmallBodies - 1; }));
			CHECK_EQ(Enter("198.51.100.6"), 503); // their sixteenth, of what is kept for others
			const auto Fifth = Taken("198.51.100.7", 1);
			CHECK_EQ(Enter("198.51.100.1"), 503);
			const FSharePatience Short(20);
			const FTurnsTaken Reading(Server::ReadingTurns(), World.Sal, Server::MostReadOfOne);
			Server::FHeaders Known = Sal;
			Known.emplace_back("X-Forwarded-For", "198.51.100.1");
			const Server::FReply Refused = Server::Request(Local, Http.Port(), "POST", "/api/models/sale.order/search", "{}", Known);
			CHECK(Refused.Status == 503 && Has(Refused.Body, "many requests of yours are arriving already"));
		});

		Run("arriving: a customer is one address, however it is written, or the whole site of an IPv6 one (486)", []
		{
			CHECK_EQ(Server::CustomerOf("2001:db8:1:2::1"), Server::CustomerOf("2001:db8:1:3::9"));
			CHECK(Server::CustomerOf("2001:db8:1:2::1") != Server::CustomerOf("2001:db8:2:2::1"));
			CHECK_EQ(Server::CustomerOf("203.0.113.7"), Server::CustomerOf("::ffff:203.0.113.7"));
			CHECK(Server::CustomerOf("203.0.113.7") != Server::CustomerOf("203.0.113.8"));
		});
	}

	void HeadTests()
	{
		Run("arriving: so many handshakes and heads of one address are waited for on encrypted connections, and one more is closed; a named proxy's are not counted (486)", []
		{
			const FLoginWorld World;
			const Core::FCertificate Own = Core::MakeCertificate({Local});
			std::string ErrorText;
			Server::FServer Http;
			Server::FServer Behind;
			Behind.TrustProxies({Local});
			for (Server::FServer& One : {std::ref(Http), std::ref(Behind)})
			{
				CHECK(One.Encrypt(Own.Certificate, Own.Key, ErrorText));
				CHECK(One.Start(Local, 0, ErrorText));
			}
			const auto Ask = [&](const Server::FServer& Whom)
			{ return Server::Request(Local, Whom.Port(), "GET", "/api/session", "", {}, "application/json", Own.Certificate).Status; };
			Core::FFairTurns& Heads = Server::HeadsAwaited();
			{
				FTurnsTaken Taken(Heads, Server::CustomerOf(Local), Server::MostHeadsEach);
				CHECK_EQ(Ask(Http), 0);
				CHECK_EQ(Ask(Behind), 401);
				Taken.EndOne();
				CHECK(Becomes([&]
				{ return Ask(Http) == 401; })); // the last there is does for the handshake and the head
				CHECK(Becomes([&]
				{ return Heads.Held() == Server::MostHeadsEach - 1; }));
				// One that begins a handshake and says no more holds it. The server gives up on it after a while: then the next does.
				std::vector<std::unique_ptr<Network::FConnection>> Silent;
				CHECK(Becomes([&]
				{
					Silent.push_back(std::make_unique<Network::FConnection>(Network::FServerAddress{.Host = Local, .Port = Http.Port(), .Safety = Network::ESafety::None, .Patience = std::chrono::minutes(5), .Rule = Network::OperatorsOwnRule()}));
					Silent.back()->Write("\x16");
					return Heads.Held() == Server::MostHeadsEach;
				}));
				Silent.clear();
				CHECK(Becomes([&]
				{ return Ask(Http) == 401; }));
			}
			// One whose head is there holds none, however long its answer takes.
			CHECK_EQ(LookWhileOneWaits([&]
			{ return Server::Request(Local, Http.Port(), "POST", "/api/session/login", Nobody, {}, "application/json", Own.Certificate).Status; }, [&]
			{
				CHECK(Becomes([&] // the connections before it may still be ending
				{ return Heads.Held() == 0; }));
			}),
			         401);
		});

		Run("arriving: an encrypted connection is kept for the next request, and closed after the answer when more came with the first (486)", []
		{
			const FLoginWorld World;
			const Core::FCertificate Own = Core::MakeCertificate({Local});
			std::string ErrorText;
			Server::FServer Http;
			CHECK(Http.Encrypt(Own.Certificate, Own.Key, ErrorText));
			CHECK(Http.Start(Local, 0, ErrorText));
			const std::string Token = CookieSet(Server::Request(Local, Http.Port(), "POST", "/api/session/login", FJsonDoc{{"login", "sal"}, {"password", SalPw}}.dump(), {}, "application/json", Own.Certificate), "__Secure-session_id");
			const std::string One = "GET /api/session HTTP/1.1\r\nHost: 127.0.0.1\r\nCookie: __Secure-session_id=" + Token + "\r\n\r\n";
			Network::FConnection Browser = Connected(Http.Port(), Own.Certificate);
			for (const bool bMore : {false, false, true})
			{
				Browser.Write(bMore ? One + "GET /api" : One); // all of it in one piece
				CHECK(Has(Browser.ReadLine(), " 200 "));
				size_t Length = 0;
				bool bCloses = false;
				for (std::string Line = Core::Lower(Browser.ReadLine()); !Line.empty(); Line = Core::Lower(Browser.ReadLine()))
				{
					bCloses = bCloses || Line == "connection: close";
					Length = Line.starts_with("content-length: ") ? std::stoul(Line.substr(16)) : Length;
				}
				CHECK_EQ(Browser.ReadBytes(Length).size(), Length);
				CHECK_EQ(bCloses, bMore);
			}
		});
	}

	// One piece of an encrypted connection is up to 16 KB, and nothing of it is there for the library before it is whole.
	void PieceTests()
	{
		Run("arriving: a head or a body sent a byte at a time within one encrypted piece is waited for no longer than any other (852)", []
		{
			const std::string Head = "POST /api/models/res.partner/search HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nContent-Length: ";
			// At 20 ms a byte and more this takes well over a minute to send, however fast the computer is.
			const std::string Long(4000, ' ');
			const FLoginWorld World;
			const Core::FCertificate Own = Core::MakeCertificate({Local});
			std::string ErrorText;
			Server::FServer Http;
			CHECK(Http.Encrypt(Own.Certificate, Own.Key, ErrorText));
			CHECK(Http.Start(Local, 0, ErrorText));
			const std::string Cookie = "Cookie: __Secure-session_id=" + CookieSet(Server::Request(Local, Http.Port(), "POST", "/api/session/login", FJsonDoc{{"login", "sal"}, {"password", SalPw}}.dump(), {}, "application/json", Own.Certificate), "__Secure-session_id") + "\r\n";
			{
				std::unique_ptr<FSentByHand> Slow;
				CHECK(ComesTrue([&]
				{
					Server::SetHeadTime(std::chrono::seconds(20));
					Slow = Greeted(Http.Port());
					Server::SetHeadTime(ShortTime); // from the first answer on: a busy computer may take longer to connect
					Slow->Send("GET /api/session HTTP/1.1\r\nHost: 127.0.0.1\r\n" + Cookie + "\r\n");
					return Has(Slow->SaysUntil("}"), " 200 "); // and the connection is kept
				}));
				CHECK(Slow->IsEndedWhileSending("GET /api/session HTTP/1.1\r\nX-Long: " + Long + "\r\n\r\n"));
				Server::SetHeadTime(std::chrono::seconds(20));
			}
			Server::SetSmallBodyTime(ShortTime);
			const std::unique_ptr<FSentByHand> Slow = Greeted(Http.Port());
			Slow->Send(Head + "4000\r\n\r\n");
			CHECK(Slow->IsEndedWhileSending(Long));
			CHECK(ComesTrue([&] // one that says no more in the middle of a piece is told why it is not answered
			{
				FSentByHand Silent(Http.Port());
				Silent.SendAndHalf(Head + "4000\r\n\r\n", Long);
				return Has(Silent.SaysUntil("took too long to arrive"), " 408 ");
			}));
			Server::SetSmallBodyTime(std::chrono::seconds(20));
			// Of a large one, which may take long all together, no piece may.
			const std::unique_ptr<FSentByHand> Large = Greeted(Http.Port());
			Server::SetLargeBodyStretch(ShortTime);
			Large->Send(Head + "70000\r\n" + Cookie + "\r\n" + std::string(66'000, ' '));
			CHECK(Large->IsEndedWhileSending(Long));
			Server::SetLargeBodyStretch(Server::FBodyPace::Stretch);
		});

		Run("arriving: once a request is there its time counts no more, and an error OpenSSL noted before is not taken for one of the connection (852, 857)", []
		{
			const FLoginWorld World;
			const Core::FCertificate Own = Core::MakeCertificate({Local});
			const auto Answers = std::make_shared<FAnswersLate>();
			std::string ErrorText;
			Server::FServer Http;
			Http.AnswerWith(Answers);
			CHECK(Http.Encrypt(Own.Certificate, Own.Key, ErrorText));
			CHECK(Http.Start(Local, 0, ErrorText));
			// The library waits five seconds for the rest of a piece, and once more, unless it takes the pause for a broken connection.
			CHECK(ComesTrue([&] // a busy computer may pause longer than that
			{
				FSentByHand Browser(Http.Port());
				Browser.Send("POST /api/x HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nContent-Length: 7\r\n\r\n");
				Browser.SendInTwo(" whole.", std::chrono::seconds(6));
				return Has(Browser.SaysUntil("there whole."), "there whole.");
			}));
			Answers->Takes = ShortTime + ShortTime / 2;
			Server::SetHeadTime(ShortTime);
			Server::SetSmallBodyTime(ShortTime);
			for (const char* const Method : {"GET", "POST"})
			{
				CHECK(Becomes([&] // a busy computer may take longer than that to connect
				{ return Server::Request(Local, Http.Port(), Method, "/api/x", "", {}, "application/json", Own.Certificate).Body == "there"; }));
			}
			// Nor does the time an answer takes to send count for the head after it, sent once that time is over and before the end.
			CHECK(ComesTrue([&]
			{
				FSentByHand Browser(Http.Port());
				Browser.Send("GET /api/long HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
				const bool bBegun = Has(Browser.SaysUntil("begun"), "begun");
				Browser.Send("GET /api/x HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
				return bBegun && Has(Browser.SaysUntil("there"), "there");
			}));
			Server::SetHeadTime(std::chrono::seconds(20));
			Server::SetSmallBodyTime(std::chrono::seconds(20));
		});
	}

	void GoneTests()
	{
		Run("arriving: who says goodbye on an encrypted connection and leaves the one below it open is seen to have gone, going on with an earlier session or not", []
		{
			const FLoginWorld World;
			const Core::FCertificate Own = Core::MakeCertificate({Local});
			const auto Answers = std::make_shared<FSeesThemGo>();
			std::string ErrorText;
			Server::FServer Http;
			Http.AnswerWith(Answers);
			CHECK(Http.Encrypt(Own.Certificate, Own.Key, ErrorText));
			CHECK(Http.Start(Local, 0, ErrorText));
			const std::string Rest = " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
			const auto Leaves = [&](FSentByHand& Browser)
			{
				const int Before = Answers->SeenToGo;
				Browser.Send("GET /api/stays" + Rest);
				CHECK(Has(Browser.SaysUntil("there"), "there"));
				const int Asked = Answers->Asked;
				Browser.Send("GET /api/leaves" + Rest);
				CHECK(Becomes([&]() noexcept
				{ return Answers->Asked > Asked; }));
				CHECK_EQ(Answers->SeenToGo.load(), Before); // still there
				Browser.SayGoodbye();
				CHECK(Becomes([&]() noexcept
				{ return Answers->SeenToGo > Before; }));
			};
			const std::unique_ptr<FSentByHand> First = Greeted(Http.Port());
			Leaves(*First);
			const std::unique_ptr<FSentByHand> Again = Greeted(Http.Port(), First->ForAnother().get());
			CHECK(!First->GoesOn() && Again->GoesOn());
			Leaves(*Again);
		});
	}

	void ServerArrivingTestsEach()
	{
		PieceTests();
		BodyTests();
		HeadTests();
		GoneTests();
	}
} // namespace

extern const FArea ServerArrivingTests;
constinit const FArea ServerArrivingTests("arriving", {}, ServerArrivingTestsEach);
