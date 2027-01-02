// Where requests come in from the network, and answers go out (HttpEdge.h).
#include "wire/HttpLibrary.h"

#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/KeptToTheEnd.h"
#include "basics/StackRoom.h"
#include "basics/Values.h"

#include "access/PublicDemo.h"
#include "basics/ComputerMemory.h"
#include "basics/Crypto.h"
#include "basics/FairTurns.h"
#include "basics/MemoryLimits.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"
#include "login/Agents.h"
#include "login/LoginSlowdown.h"
#include "records/CurrentClasses.h"
#include "server/ArrivingTurns.h"
#include "server/Certificate.h"
#include "server/FormBody.h"
#include "server/Gate.h"
#include "server/HttpEdge.h"
#include "server/MonitorReport.h"
#include "server/PageRules.h"
#include "server/PersonsShare.h"
#include "server/PublicDemo.h"
#include "server/ServerAppRoutes.h"
#include "server/ServerCertificate.h"
#include "server/ServerFiles.h"
#include "server/ServerInput.h"
#include "server/ServerJobs.h"
#include "server/ServerOpenPage.h"
#include "server/ServerReply.h"
#include "server/ServerRoutes.h"
#include "server/Session.h"
#include "storage/Store.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{

	IAnswers::~IAnswers() = default;

	std::optional<FReply> IAnswers::AnswerToKey(const std::string& /*Path*/, const FHeaders& /*In*/) const noexcept(false)
	{
		return std::nullopt;
	}

	namespace
	{
		// The request this thread is answering, while it is (FAnswering).
		thread_local const httplib::Request* GAnswering = nullptr;

		// The request of the network a thread answers, for as long as this lives.
		class FAnswering
		{
		public:
			explicit FAnswering(const httplib::Request& Request) noexcept
			{
				GAnswering = &Request;
			}
			~FAnswering()
			{
				GAnswering = nullptr; // untested: nothing asks once the answer is written; this keeps such a question from a request that is gone
				Core::GiveFreedBack();
			}
			FAnswering(const FAnswering&) = delete;
			FAnswering& operator=(const FAnswering&) = delete;
			FAnswering(FAnswering&&) = delete;
			FAnswering& operator=(FAnswering&&) = delete;
		};

		// An encrypted connection keeps its own address from its first message on: the library gives a request's only to be looked
		// at, and HasClosedEncrypted changes it. Every connection begins with that message, one that goes on with an earlier
		// session too, and one asked to send it again comes by here twice.
		int KeepOwnAddress(SSL* Connection, int* /*unused*/, void* /*unused*/) noexcept
		{
			return SSL_set_ex_data(Connection, 0, Connection) == 1 ? SSL_CLIENT_HELLO_SUCCESS : SSL_CLIENT_HELLO_ERROR; // untested (never so): only without memory
		}

		// Whether the other end of an encrypted connection has closed it: said so (close_notify), or left without saying
		// (the connection ended where a record was to come). Nothing that came is taken: it stays to be read.
		// SSL_peek on the connection whose answer this thread writes next; nothing come yet (WANT_READ) is "still there"
		bool HasClosedEncrypted(SSL* Connection)
		{
			const auto Socket = NumberCutTo<socket_t>(SSL_get_fd(Connection));
			httplib::detail::set_nonblocking(Socket, true);
			// untested: the queue is empty after the calls httplib made before, which went well; this keeps it so should one not have
			ERR_clear_error(); // SSL_get_error reads the queue of this thread: only what SSL_peek leaves is to be there
			char Byte = 0;
			// review: which thread asks: whether AskerWatch's can be here while the answering thread uses the same connection or switches its socket
			const int Read = SSL_peek(Connection, &Byte, 1);
			const int Error = Read > 0 ? SSL_ERROR_NONE : SSL_get_error(Connection, Read);
			// untested: nor is it left for the answer written next, though httplib looks at it only after a call of its own failed
			ERR_clear_error();
			httplib::detail::set_nonblocking(Socket, false); // untested: httplib waits for an encrypted connection to be ready either way
			// A connection broken so (left without a word, a garbled record) answers every later ask SYSCALL:
			// untested (without "Error == SSL_ERROR_SSL"): this sees it gone one ask sooner
			return Error == SSL_ERROR_ZERO_RETURN || Error == SSL_ERROR_SYSCALL || Error == SSL_ERROR_SSL;
		}

		// Whether whoever sent this request has closed the connection.
		bool HasSenderLeft(const httplib::Request& HttpRequest)
		{
			auto* const Encrypted = (HttpRequest.ssl != nullptr) ? static_cast<SSL*>(SSL_get_ex_data(static_cast<const SSL*>(HttpRequest.ssl), 0)) : nullptr; // KeepOwnAddress
			return (Encrypted != nullptr) ? HasClosedEncrypted(Encrypted) : HttpRequest.is_connection_closed();
		}

		// The name in "localhost", "127.0.0.1:8700" or "[::1]:8700", in small letters and without brackets; empty when it
		// is written in no such way.
		std::string NameOfAuthority(const std::string& Given)
		{
			const std::string Address = Lower(Given);
			const bool bBrackets = Address.starts_with('[');
			const size_t End = bBrackets ? Address.find(']') : Address.find(':');
			if (bBrackets && End == std::string::npos)
			{
				return {};
			}
			const std::string Rest = End == std::string::npos ? "" : Address.substr(End + (bBrackets ? 1 : 0));
			const bool bPort = Rest.size() > 1 && Rest.size() <= 6 && Rest.front() == ':' && std::all_of(Rest.begin() + 1, Rest.end(), Ascii::IsDigit);
			if (!Rest.empty() && !bPort)
			{
				return {};
			}
			return bBrackets ? Address.substr(1, End - 1) : Address.substr(0, End);
		}

		// Every X-Forwarded-For line of a request as one list, in the order they came.
		std::string ForwardedFor(const httplib::Request& HttpRequest)
		{
			std::string All;
			const size_t Count = HttpRequest.get_header_value_count("X-Forwarded-For");
			for (size_t Index = 0; Index < Count; ++Index)
			{
				All += (All.empty() ? "" : ",") + HttpRequest.get_header_value("X-Forwarded-For", "", Index);
			}
			return All;
		}

		// Whether a request says itself that another server passed it on: each of these is added by proxies and tunnels
		// (Cloudflare's among them) and by no browser. A server told of the proxies in front of it (proxy_from) takes every
		// request for one: PassedOn, in WhoOf.
		constexpr auto PassingHeaders = std::to_array<std::string_view>({"forwarded", "via", "x-real-ip", "x-client-ip", "x-cluster-client-ip", "x-original-for", "x-original-host", "true-client-ip", "fly-client-ip", "fastly-client-ip"});
		bool IsPassedOn(const httplib::Request& HttpRequest)
		{
			return std::ranges::any_of(HttpRequest.headers, [](const auto& Header)
			{
				const std::string Name = Lower(Header.first);
				return Name.starts_with("x-forwarded") || Name.starts_with("cf-") || std::ranges::find(PassingHeaders, Name) != PassingHeaders.end();
			});
		}

		// Whether a name in an address is this computer's: "acme.localhost" is too, in every browser, whatever anybody's DNS says.
		bool IsLocalName(const std::string& Name) noexcept
		{
			return IsLocalAddress(Name) || Name.ends_with(".localhost");
		}

		// Whether a page was served from this computer, under its plain name.
		bool LocalOrigin(const std::string& Origin)
		{
			for (const std::string_view Scheme : {"http://", "https://"})
			{
				if (Origin.starts_with(Scheme))
				{
					return IsLocalAddress(NameOfAuthority(Origin.substr(Scheme.size())));
				}
			}
			return false;
		}

		// So many threads are there for long answers being sent, beside those for the work: each holds one for as long as its
		// reader takes. How many of them are whose is counted before the work is done (SendingTurns).
		constexpr int ThreadsForSending = 64;

		// A large one, and a long answer, has to go on arriving (FBodyPace).
		std::atomic<std::chrono::milliseconds>& LargeBodyStretch() noexcept
		{
			static std::atomic<std::chrono::milliseconds> Time{FBodyPace::Stretch};
			return Time;
		}

		// Sends a long answer a little at a time for as long as whoever reads it takes enough of it, however long that is all
		// together. The time its own bytes are waited for (a file in a bucket) is not theirs.
		class FSending
		{
		public:
			explicit FSending(FReply InReply) noexcept
				: Reply(std::move(InReply)), Pace(FBodyPace::FClock::time_point(), LargeBodyStretch().load())
			{
			}
			FSending(const FSending&) = delete;
			FSending& operator=(const FSending&) = delete;
			FSending(FSending&&) = delete;
			FSending& operator=(FSending&&) = delete;
			~FSending() = default;
			// Sends what comes at this place. False: the answer breaks off.
			bool Send(size_t At, size_t Left, const httplib::DataSink& Sink)
			{
				// speed: 256 KB at a time is a request each where the files are in a bucket
				constexpr size_t Most = size_t{256} * 1024;
				const std::string Read = Reply.Read ? Reply.Read(At, std::min(Left, Most)) : std::string();
				const std::string_view Piece = Reply.Read ? std::string_view(Read) : std::string_view(Reply.Body).substr(At, std::min(Left, Most));
				bool bSent = !Piece.empty(); // a piece of nothing breaks the answer off, too: the body was cut short
				for (size_t Place = 0; bSent && Place < Piece.size(); Place += AtOnce)
				{
					const std::string_view Some = Piece.substr(Place, AtOnce);
					const auto Began = FBodyPace::FClock::now();
					bSent = Sink.write(Some.data(), Some.size());
					Spent += FBodyPace::FClock::now() - Began;
					bSent = bSent && Pace.MayGoOn(Some.size(), FBodyPace::FClock::time_point() + Spent);
				}
				HeadIsNext(); // said when the answer began, too: a long one takes none of the time the next head has
				return bSent;
			}

		private:
			// So little that the network takes it whole once it takes any: what is slow is seen between two of them.
			static constexpr size_t AtOnce = size_t{16} * 1024;
			const FReply Reply; // with what it holds until it is sent
			FBodyPace Pace;
			FBodyPace::FClock::duration Spent{};
		};

		// What httplib sends a long answer with, a piece at a time.
		httplib::ContentProvider PiecesOf(FReply Reply)
		{
			return [Sending = std::make_shared<FSending>(std::move(Reply))](size_t At, size_t Left, httplib::DataSink& Sink)
			{
				try
				{
					return Sending->Send(At, Left, Sink);
				}
				catch (const std::exception& Problem)
				{
					std::cerr << "strata server: a file could not be sent: " << Core::ForLog(Problem) << "\n";
				}
				return false; // untested: the connection is dropped, a download that broke off; httplib takes a piece of nothing the same way
			};
		}

		// Sends a file, or the part of it that was asked for (a Range header: a film wound forward, a download that goes on
		// where it broke off), or another long answer, a piece at a time.
		void SendInPieces(httplib::Response& HttpResponse, FReply Reply)
		{
			const bool bFile = Reply.Read && Reply.Status == 200;
			HttpResponse.status = bFile ? -1 : Reply.Status; // httplib says which it is, as it cuts out the part: 200 the whole, 206 a part, 416 a part that is not there
			const size_t Size = Reply.Read ? NumberAs<size_t>(Reply.Size) : Reply.Body.size();
			const std::string Kind = Reply.Header("Content-Type");
			HttpResponse.set_content_provider(Size, Kind.empty() ? "application/json" : Kind, PiecesOf(std::move(Reply)));
		}

		// The answer's own headers: cookies, and when to try again.
		void SetHeaders(httplib::Response& HttpResponse, const FReply& Reply)
		{
			for (const auto& [Name, Value] : Reply.Headers)
			{
				HttpResponse.set_header(Name, Value);
			}
		}

		// Gives the front door a file: how long it is, or the piece it asks for.
		void SendFileToFront(const httplib::Request& HttpRequest, httplib::Response& HttpResponse, const FReply& Reply)
		{
			std::string Piece;
			if (HttpRequest.has_header(Behind::FileAt))
			{
				const uint64_t At = HttpRequest.get_header_value_u64(Behind::FileAt);
				Piece = At < Reply.Size ? Reply.Read(At, NumberAs<size_t>(std::min(Reply.Size - At, Behind::FilePiece))) : "";
			}
			HttpResponse.status = Reply.Status;
			SetHeaders(HttpResponse, Reply);
			HttpResponse.set_header(Behind::FileSize, std::to_string(Reply.Size));
			HttpResponse.set_content(Piece, Reply.Header("Content-Type"));
		}

		// Counts an answer's text until the last of it is sent (the response goes then): a reader may take long over it, and
		// the work that made it counts no more. False when the server has no room for it.
		bool HoldWhileSent(httplib::Response& HttpResponse, const std::string& Body)
		{
			auto Held = std::make_shared<Core::FMemoryShare>();
			if (Body.size() <= SentAtOnce) // untested (<= as <): a byte either way
			{
				Held->Keep(Body.size());
			}
			else
			{
				try
				{
					Held->Hold(Body.size());
				}
				catch (const FError&)
				{
					return false;
				}
			}
			HttpResponse.user_data.set("held", std::move(Held));
			return true;
		}

		void SendReply(httplib::Response& HttpResponse, FReply Reply)
		{
			if (!Reply.Read && !HoldWhileSent(HttpResponse, Reply.Body))
			{
				SendReply(HttpResponse, NoRoomForAnswer());
				return;
			}
			HttpResponse.status = Reply.Status;
			SetHeaders(HttpResponse, Reply);
			HttpResponse.set_header("X-Content-Type-Options", "nosniff"); // JSON is JSON, whatever a browser thinks it looks like
			if (!Reply.Read && Reply.Header("Cache-Control").empty())
			{ // answers hold records: no cache keeps one, but for an app's public page that says for how long (MayBeKept)
				HttpResponse.set_header("Cache-Control", "no-store");
			}
			if (Reply.Read || Reply.Body.size() > SentAtOnce)
			{
				SendInPieces(HttpResponse, std::move(Reply));
				return;
			}
			const std::string Kind = Reply.Header("Content-Type");
			HttpResponse.set_content(Reply.Body, Kind.empty() ? "application/json" : Kind);
		}

		// Refuses a request before anything is done for it when the server already holds all it may, as a front door does for
		// the answers it passes on. True: it has its answer.
		bool RefuseWhenFull(httplib::Response& HttpResponse)
		{
			const bool bFull = Core::FMemoryShare::IsFull();
			if (bFull)
			{
				SendReply(HttpResponse, ComeAgain(Core::NoMemoryNow));
			}
			return bFull;
		}

		// A body larger than this is only read from somebody who is logged in.
		constexpr uint64_t MostFromStrangers = Session::MostBody;
		// How long a body that is not large may take to arrive: somebody who sends one letter at a time would hold a thread for days.
		std::atomic<std::chrono::milliseconds>& SmallBodyTime() noexcept
		{
			static std::atomic<std::chrono::milliseconds> Time{std::chrono::seconds(20)};
			return Time;
		}

		// Whether requests to a path only ever say a few words: a password, a key, the name of a database.
		bool SaysLittle(const std::string& Path)
		{
			const std::vector<std::string> Parts = SplitPath(Path);
			return Parts.size() > 1 && Parts.at(0) == "api" && (Parts.at(1) == "session" || Parts.at(1) == "databases");
		}

		bool IsLarge(const httplib::Request& HttpRequest)
		{
			return HttpRequest.get_header_value_u64("Content-Length") > MostFromStrangers;
		}

		// Large forms come from people nobody knows: only so many are read at the same moment, and few from one network, and
		// none takes longer than this to arrive.
		constexpr int MostLargeForms = 8, MostLargeFormsEach = 2;
		constexpr std::chrono::minutes LargeFormTime{3};
		constexpr const char* TooLargeFromStranger = "log in first: a request this large is only read from somebody who is logged in";

		// The address of an encrypted server's pages, from what a request names it by ("ERP.example.com:8443").
		std::string PageOf(const std::string& Host)
		{
			return "https://" + Lower(Host);
		}

		// Who sends something cannot be said now, which is not that nobody is known.
		[[noreturn]] void RefuseAsBusy()
		{
			throw FProblem(503, "the server is busy: try again in a moment", "busy");
		}
		// Whose key an AI agent sends, by the number of their share (PersonsHolder).
		int64_t KeysHolder(const FHeaders& In)
		{
			int64_t Holder = 0;
			try
			{
				Core::DoWithCurrentClasses([&Holder, &In]
				{ Holder = PersonsHolder(Core::Auth::Agents::ByKey(Session::BearerOf(In)).Uid, In).Number; }, TakeUpClasses, 2);
			}
			catch (const FError& Problem)
			{
				if (!Core::IsOtherClasses(Problem.what()))
				{
					throw;
				}
				RefuseAsBusy(); // the apps were changed once more meanwhile
			}
			return Holder;
		}

		// The server's own answers, from the database it has open.
		class FOwnAnswers : public IAnswers
		{
		public:
			FOwnAnswers() = default;
			FOwnAnswers(const FOwnAnswers&) = delete;
			FOwnAnswers& operator=(const FOwnAnswers&) = delete;
			FOwnAnswers(FOwnAnswers&&) = delete;
			FOwnAnswers& operator=(FOwnAnswers&&) = delete;
			~FOwnAnswers() override = default;
			bool IsThere(const FHeaders& /*In*/) noexcept override
			{
				return true;
			}
			bool IsKnown(const std::string& Path, const FHeaders& In) override
			{
				return WhoSends(Path, In) != 0;
			}
			int64_t WhoSends(const std::string& Path, const FHeaders& In) override
			{
				if (Path == "/api/mcp")
				{
					return KeysHolder(In);
				}
				const FReply Session = Handle("GET", "/api/session", "", In);
				if (Session.Status == 503)
				{
					RefuseAsBusy();
				}
				return Session.Status == 200 ? PersonsHolder(ParseBody(Session.Body).value("uid", int64_t{0}), In).Number : 0;
			}
			std::optional<FReply> RefuseForm(const std::string& Path, const FHeaders& In, uint64_t Length) override
			{
				const FInside Inside(Gate()); // no app comes or goes while its routes are looked at
				return Server::RefuseForm(Path, In, Length);
			}
			FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In) override
			{
				return Handle(Method, Path, Body, In);
			}
		};

		// Lets a page served from this computer read the answers (a browser asks first, with OPTIONS, which nothing else answers:
		// httplib keeps the status given here).
		void AnswerOtherPage(const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{
			const std::string Origin = HttpRequest.get_header_value("Origin");
			if (!Origin.empty())
			{
				HttpResponse.set_header("Access-Control-Allow-Origin", Origin);
				HttpResponse.set_header("Vary", "Origin");
			}
			if (HttpRequest.method == "OPTIONS")
			{
				HttpResponse.set_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
				HttpResponse.set_header("Access-Control-Allow-Headers", "Content-Type");
				HttpResponse.set_header("Access-Control-Max-Age", "600");
				HttpResponse.status = 204;
			}
		}

		// Sets a header the answer does not have yet: given twice, a browser would have to choose.
		void SetOnce(httplib::Response& HttpResponse, const char* Name, const char* Value)
		{
			if (!HttpResponse.has_header(Name))
			{
				HttpResponse.set_header(Name, Value);
			}
		}

		// What the browser may do with the client's pages (UsualPageRules).
		void GuardPage(const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{
			SetOnce(HttpResponse, "Content-Security-Policy", UsualPageRules);
			SetOnce(HttpResponse, "X-Content-Type-Options", "nosniff");
			SetOnce(HttpResponse, "X-Frame-Options", "DENY");
			SetOnce(HttpResponse, "Referrer-Policy", "no-referrer");
			// The page names its scripts by their content, so they may be kept; the page itself is asked for each time,
			// or a browser would go on showing the client as it was before it was built again.
			if (!HttpRequest.path.starts_with("/assets/"))
			{
				SetOnce(HttpResponse, "Cache-Control", "no-cache");
			}
		}

		// A file of the web client's, as httplib found it, made into an answer read a piece at a time like any other.
		FReply FileOfClient(const httplib::Response& HttpResponse, FHeldTurn Turn)
		{
			FReply Out;
			Out.Size = HttpResponse.content_length_;
			Out.Held = std::move(Turn);
			Out.Read = [Whole = HttpResponse.content_provider_](uint64_t At, size_t Most)
			{
				std::string Piece;
				httplib::DataSink Into;
				Into.write = [&](const char* Data, size_t Size)
				{
					Piece.append(Data, Size);
					return true;
				};
				Whole(NumberAs<size_t>(At), Most, Into); // nothing, when the file is shorter by now: the answer breaks off
				return Piece;
			};
			return Out;
		}

		// How a socket the server listens on is set: a port another program listens on is refused, never shared, where the
		// option httplib sets (SO_REUSEADDR on Windows, SO_REUSEPORT elsewhere) would let a second program have it as well.
		void ListenAlone([[maybe_unused]] socket_t Socket) noexcept
		{
#ifndef _WIN32
			httplib::set_socket_opt(Socket, SOL_SOCKET, SO_REUSEADDR, 1); // untested: only that the port is free again at once after a stop
#endif
		}

		// Whether more came on an encrypted connection than the request that is answered: the start of the next, or all of it. No
		// browser sends that before it has its answer.
		bool HasMoreCome(const httplib::Request& HttpRequest) noexcept
		{
			return (HttpRequest.ssl != nullptr) && SSL_pending(static_cast<const SSL*>(HttpRequest.ssl)) > 0;
		}

		// Of a file asked for in more pieces than this the whole is sent, as a server may (RFC 9110 14.2). A browser asks for one,
		// a reader of documents for a few; each is read by itself, from a bucket with a request of its own.
		constexpr size_t MostPiecesAsked = 16;
		void LimitPiecesAsked(const httplib::Request& HttpRequest) noexcept
		{
			if (HttpRequest.ranges.size() > MostPiecesAsked)
			{
				const_cast<httplib::Request&>(HttpRequest).ranges.clear(); // the library's own, as in ReadAsItComes
			}
		}

		// The threads that answer: httplib's own, each looking after one connection at a time (FAtConnection). Those that wait,
		// for their person's other requests or for what strangers send slowly, are made beside the usual ones when they are needed.
		class FAnsweringThreads final : public httplib::TaskQueue
		{
		public:
			FAnsweringThreads() = default;
			FAnsweringThreads(const FAnsweringThreads&) = delete;
			FAnsweringThreads& operator=(const FAnsweringThreads&) = delete;
			FAnsweringThreads(FAnsweringThreads&&) = delete;
			FAnsweringThreads& operator=(FAnsweringThreads&&) = delete;
			~FAnsweringThreads() override = default;

			// Without memory for it this throws, and the library closes a new connection and tries again with one it has answered before (836).
			bool enqueue(std::function<void()> Job) override
			{
				return Threads.enqueue([Answer = std::move(Job)]
				{
					const Core::FRoomForCrash Room;
					FAtConnection const At; // changed while it lives, by those that read what comes
					Answer();
				});
			}
			void shutdown() override
			{
				Threads.shutdown();
			}

		private:
			static constexpr size_t MostThatWait = MostWaitingForShare + MostSmallBodies + (2 * MostHeadsEach);
			httplib::ThreadPool Threads{NumberAs<size_t>(AnsweringThreads()), NumberAs<size_t>(AnsweringThreads()) + MostThatWait};
		};

		const char* WhyNoAnswer(int Status) noexcept
		{
			if (Status == 413)
			{
				return "the request is too large";
			}
			return Status == 404 ? "nothing lives here; the interface is under /api" : "the request could not be handled";
		}

		// The web client at an address of its own, also while "/" is the client's: what links there goes on leading there once
		// it is not. `Client`: the folder of its pages; empty: none.
		void ServeClientPage(httplib::Server& Http, const std::string& Client)
		{
			if (!Client.empty())
			{
				Http.Get(std::string(ClientPage) + "/?", [Page = Client + "/index.html"](const httplib::Request&, httplib::Response& HttpResponse)
				{ HttpResponse.set_file_content(Page, "text/html"); });
			}
		}

		// What every request passes on its way in, as it is for one server: encrypted under the names of its certificate, or
		// not and for this computer alone; or behind a front door, which did all that already.
		class FEdge
		{
		public:
			explicit FEdge(const FEdgeSetup& Setup)
				: Certificate(Setup.Certificate), Answers(Setup.Answers), Secret(Setup.Secret), TrustedProxies(Setup.TrustedProxies)
			{
			}
			~FEdge() = default;
			FEdge(const FEdge&) = delete;
			FEdge& operator=(const FEdge&) = delete;
			FEdge(FEdge&&) = delete;
			FEdge& operator=(FEdge&&) = delete;

			// What is done with a request before anything of it is read but its headers. True: it has its answer.
			bool AnswerFromHeaders(const httplib::Request& HttpRequest, httplib::Response& HttpResponse) const
			{
				const FAnswering Answering(HttpRequest); // so that one who goes while it waits for a turn is seen to go
				if (!Secret.empty())
				{
					return AnswerFront(HttpRequest, HttpResponse);
				}
				std::optional<FReply> Refusal = RefuseOtherSites(HttpRequest);
				if (!Refusal && HttpRequest.method == "GET")
				{
					Refusal = Answers->AnswerToKey(HttpRequest.path, WhoOf(HttpRequest));
				}
				if (!Refusal && !Answers->IsThere(WhoOf(HttpRequest)))
				{
					Refusal = Problem(404, "there is nothing here");
				}
				if (!Refusal)
				{
					AnswerOtherPage(HttpRequest, HttpResponse);
					Refusal = UnlessBusy([&]
					{ return RefuseBody(HttpRequest); });
				}
				if (Refusal)
				{
					SendReply(HttpResponse, *Refusal);
				}
				return Refusal.has_value() || AnswerFrontPage(HttpRequest, HttpResponse);
			}

			void AnswerGet(const httplib::Request& HttpRequest, httplib::Response& HttpResponse) const
			{
				if (RefuseWhenFull(HttpResponse))
				{
					return;
				}
				const FAnswering Answering(HttpRequest); // so that one who goes while it is made is seen to go
				FReply Reply = Answers->Answer(HttpRequest.method, HttpRequest.path, "", WhoOf(HttpRequest));
				if (Reply.Read && !Secret.empty())
				{
					SendFileToFront(HttpRequest, HttpResponse, Reply);
				}
				else
				{
					SendReply(HttpResponse, std::move(Reply));
				}
			}

			// Sends one of the web client's files, which anybody may ask for: like every long answer, a larger one goes out as
			// fast as FBodyPace asks and in one of the sender's network's turns, or a few who read them a byte at a time would hold
			// every thread (522). httplib calls this once it has found the file and set how it is sent.
			// review: nobody is logged in here, so an office behind one address, or everybody behind a proxy the server was not told
			// of, shares the turns of one stranger (MostSentToOne + PersonsShare); a browser's own copies are answered without one (304).
			void SendClientFile(const httplib::Request& HttpRequest, httplib::Response& HttpResponse) const
			{
				if (HttpResponse.content_length_ > SentAtOnce) // untested (> as >=): to the byte
				{
					const FAnswering Waiting(HttpRequest);
					FHeldTurn Turn = TakeSendingTurn(StrangerOf(WhoOf(HttpRequest)));
					if (!Turn)
					{
						HttpResponse.headers.erase("ETag"); // of the file, not of what is said here
						HttpResponse.headers.erase("Last-Modified");
						SendReply(HttpResponse, ComeAgain(TooManySent));
						return;
					}
					HttpResponse.content_provider_ = PiecesOf(FileOfClient(HttpResponse, std::move(Turn)));
				}
				GuardPage(HttpRequest, HttpResponse);
			}

			// Has the library give the body of a request as it comes. One that says it has parts it would cut up itself, and give
			// no byte of it to whoever reads: FormBody.cpp cuts it, and the time it takes is counted by every byte. The kind is
			// in what WhoOf gave already.
			static void ReadAsItComes(const httplib::Request& HttpRequest)
			{
				const_cast<httplib::Request&>(HttpRequest).headers.erase("Content-Type"); // the library's own, which it made to be changed
			}

			// Reads the body of a POST for as long as it may take to arrive, and answers.
			// review: a body holds a thread for as long as it arrives. What bounds that is its pace, or SmallBodyTime for one that is
			// not large, and how many are read at a time of one person or network; that many of a person wait beside them, a thread
			// each too, for a minute at the most.
			void AnswerPost(const httplib::Request& HttpRequest, httplib::Response& HttpResponse, const httplib::ContentReader& Read) const
			{
				const FAnswering Answering(HttpRequest); // so that one who goes meanwhile is seen to go, also while it waits to be read
				const bool bLarge = IsLarge(HttpRequest);
				const FHeaders In = WhoOf(HttpRequest);
				FHeldTurn Turn;
				std::chrono::milliseconds MostTime = bLarge ? std::chrono::hours(24) : SmallBodyTime().load(); // a large one is held to its pace, and is there long before
				const std::optional<FReply> Refusal = UnlessBusy([&]
				{ return bLarge ? TakeTurnToRead(HttpRequest, In, Turn, MostTime) : TakeTurnForSmall(HttpRequest, In, Turn); });
				if (Refusal)
				{
					SendReply(HttpResponse, *Refusal);
					return;
				}
				ReadAsItComes(HttpRequest);
				Core::FMemoryShare Held; // of the body, until it is answered
				const std::optional<std::string> Body = ReadInTime(Read, bLarge, MostTime, Held, HttpResponse);
				Turn.reset(); // a login may wait long for its answer, and holds up nobody else's body meanwhile
				if (Body && !RefuseWhenFull(HttpResponse))
				{
					SendReply(HttpResponse, Answers->Answer(HttpRequest.method, HttpRequest.path, *Body, In));
				}
			}

		private:
			// The body of a request, when all of it arrives within `MostTime`, and a large one at its pace. Of an encrypted
			// connection the library gives nothing before a piece of up to 16 KB is whole: FReadUntil ends the wait for it, for a
			// large body after one stretch. None: a sender who took too long has been told, and one who left needs no answer.
			static std::optional<std::string> ReadInTime(const httplib::ContentReader& Read, bool bLarge, std::chrono::milliseconds MostTime, Core::FMemoryShare& Held, httplib::Response& HttpResponse)
			{
				const auto Began = std::chrono::steady_clock::now();
				const auto End = Began + MostTime;
				const std::chrono::milliseconds Stretch = LargeBodyStretch().load();
				const auto NextIsDue = [&](FReadUntil::FMoment Now)
				{ return bLarge ? std::min(End, Now + Stretch) : End; };
				const FReadUntil Until(NextIsDue(Began));
				FBodyPace Pace(Began, Stretch);
				std::string Body;
				bool bInTime = true;
				const bool bWhole = Read([&](const char* Data, size_t Size)
				{
					Body.append(Data, Size);
					Held.Keep(Body.size());
					const auto Now = std::chrono::steady_clock::now();
					bInTime = (!bLarge || Pace.MayGoOn(Size, Now)) && Now < End; // untested (< as <=): differs only for a piece that arrives in the very tick the time ends
					Strata::Server::FReadUntil::MoveTo(NextIsDue(Now));
					return bInTime;
				});
				if (!bWhole && (!bInTime || Strata::Server::FReadUntil::IsOver()))
				{
					SendReply(HttpResponse, Problem(408, "the request took too long to arrive"));
				}
				return bWhole ? std::optional(std::move(Body)) : std::nullopt;
			}

			// Answers "/" with the page of the app chosen for it. False: none is, and the web client's own page is there. Asked
			// before the client's files are, which the library would find first.
			bool AnswerFrontPage(const httplib::Request& HttpRequest, httplib::Response& HttpResponse) const
			{
				if (HttpRequest.path != "/" || HttpRequest.method == "POST" || HttpRequest.method == "OPTIONS") // untested (without either): "/" is answered by an app for GET and HEAD alone (FindFrontPage)
				{
					return false;
				}
				if (RefuseWhenFull(HttpResponse)) // untested (without it): only memory that runs out shows it, as for any other GET
				{
					return true;
				}
				FReply Reply = Answers->Answer(HttpRequest.method, HttpRequest.path, "", WhoOf(HttpRequest));
				const bool bOfApp = std::erase_if(Reply.Headers, [](const auto& One)
				{ return Core::Lower(One.first) == Core::Lower(Behind::FrontPage); }) > 0;
				// Of what the server says itself, that nothing is there and that the database is not open yet leave the page to
				// the client, which waits; a page that failed or was asked for too often is not covered up with the client.
				const bool bAnswered = bOfApp || (Reply.Status != 404 && Reply.Status != 503);
				if (bAnswered)
				{
					SendReply(HttpResponse, std::move(Reply));
				}
				return bAnswered;
			}

			// What asking who somebody is comes to, or that there is no turn for it now (FProblem, at a front door).
			static std::optional<FReply> UnlessBusy(const std::function<std::optional<FReply>()>& Ask)
			{
				try
				{
					return Ask();
				}
				catch (const FProblem& Busy)
				{
					return ComeAgain(Busy.what());
				}
			}

			// Why a large body is not read now, if it is not: `Turn` is its sender's. A form may come from somebody nobody knows:
			// it takes one of the few turns there are for those, and has `MostTime` to arrive beside its pace.
			// review: whoever is known goes by the first turns, a stranger's form by the second. One without either is of the
			// manager's visitors, whom its pass lets in, and is asked about here once more: a login may have ended since RefuseBody.
			std::optional<FReply> TakeTurnToRead(const httplib::Request& HttpRequest, const FHeaders& In, FHeldTurn& Turn, std::chrono::milliseconds& MostTime) const
			{
				const int64_t Sender = Answers->WhoSends(HttpRequest.path, In);
				if ((Sender == 0) && IsFormKind(HttpRequest.get_header_value("Content-Type")))
				{
					MostTime = LargeFormTime;
					Turn = TakeTurn(LargeForms(), StrangerOf(In), EWhenFull::GoWithout);
					return Turn ? std::nullopt : std::optional(ComeAgain("many files are being sent here: try again in a moment"));
				}
				if (Sender == 0)
				{
					return Answers->IsKnown(HttpRequest.path, In) ? std::nullopt : std::optional(Problem(413, TooLargeFromStranger));
				}
				return TakeTurnOfSender(In, Sender, Turn);
			}

			// The turn of somebody who is known, to have their body read.
			static std::optional<FReply> TakeTurnOfSender(const FHeaders& In, int64_t Sender, FHeldTurn& Turn)
			{
				Turn = TakeTurn(ReadingTurns(), HolderKnownAs(Sender, In));
				return Turn ? std::nullopt : std::optional(ComeAgain("many requests of yours are arriving already: try again when one of them is there"));
			}

			// Why a small body is not read now, if it is not. It takes a turn of where it comes from, which is given back as soon
			// as it is there; who sends it is asked only when those are taken.
			std::optional<FReply> TakeTurnForSmall(const httplib::Request& HttpRequest, const FHeaders& In, FHeldTurn& Turn) const
			{
				Turn = TakeTurnOrFirst(SmallBodies(), StrangerOf(In), EWhenFull::GoWithout);
				if (Turn)
				{
					return std::nullopt;
				}
				const int64_t Sender = Answers->WhoSends(HttpRequest.path, In);
				return (Sender != 0) ? TakeTurnOfSender(In, Sender, Turn) : std::optional(ComeAgain("many requests are arriving slowly from where you are: try again in a moment"));
			}

			// Behind a front door the address a request came from, and whether it was encrypted, are believed as they are
			// said: only who knows the secret may say them. It is asked for with every request, before anything else.
			bool AnswerFront(const httplib::Request& HttpRequest, httplib::Response& HttpResponse) const
			{
				if (!Core::Crypto::SameSecret(HttpRequest.get_header_value(Behind::Secret), Secret))
				{
					SendReply(HttpResponse, Problem(403, "this server only answers its front door"));
					return true;
				}
				if (HttpRequest.has_header(Behind::AsksWhether))
				{
					const std::optional<FReply> NotNow = UnlessBusy([&]
					{
						const FHeaders Who = WhoOf(HttpRequest);
						HttpResponse.status = Answers->IsKnown(HttpRequest.path, Who) ? 204 : 401;
						HttpResponse.set_header(Behind::Sender, std::to_string(Answers->WhoSends(HttpRequest.path, Who)));
						return std::optional<FReply>();
					});
					if (NotNow)
					{
						SendReply(HttpResponse, *NotNow);
					}
					return true;
				}
				if (HttpRequest.has_header(Behind::AsksForm))
				{
					const std::optional<FReply> Refused = Answers->RefuseForm(HttpRequest.path, WhoOf(HttpRequest), HttpRequest.get_header_value_u64(Behind::AsksForm));
					FReply NothingToSay;
					NothingToSay.Status = 204;
					SendReply(HttpResponse, Refused ? *Refused : NothingToSay);
					return true;
				}
				return false;
			}

			[[nodiscard]] bool IsEncrypted() const noexcept
			{
				return Certificate != nullptr;
			}

			// Who a request says it is from, what their browser says it is, the address it came from and whether the
			// connection is encrypted (the last two are not theirs to say), and the name it was addressed to (RefuseOtherSites
			// answers none but the server's own).
			[[nodiscard]] FHeaders WhoOf(const httplib::Request& HttpRequest) const
			{
				FHeaders In;
				if (Secret.empty())
				{
					const size_t Query = HttpRequest.target.find('?');
					In = {{RemoteAddress, AddressBehind(HttpRequest.remote_addr, ForwardedFor(HttpRequest), TrustedProxies)}, {EncryptedConnection, IsEncrypted() ? "1" : ""}, {HostName, Lower(NameOfAuthority(HttpRequest.get_header_value("Host")))}, {PageAddress, IsEncrypted() ? PageOf(HttpRequest.get_header_value("Host")) : ""}, {PassedOn, !TrustedProxies.empty() || IsPassedOn(HttpRequest) ? "1" : ""}, {QueryString, Query == std::string::npos ? "" : HttpRequest.target.substr(Query + 1)}, {BodyKind, HttpRequest.get_header_value("Content-Type")}};
				}
				else
				{ // the front door's word for it
					for (const char* Name : {RemoteAddress, EncryptedConnection, HostName, PageAddress, PassedOn, QueryString, BodyKind})
					{
						In.emplace_back(Name, HttpRequest.get_header_value(Name));
					}
				}
				for (const char* Name : {"Cookie", "Authorization", "User-Agent", "If-None-Match", AskedByItself, AskedForUser})
				{ // one that was not sent is empty: none of them means anything empty
					In.emplace_back(Name, HttpRequest.get_header_value(Name));
				}
				return In;
			}

			// Why a request is refused for where it comes from: a web page on another site can make the browser send
			// requests here, which shows by the name the request was addressed to and by the site the page came from.
			// Nothing, when it may go on.
			[[nodiscard]] std::optional<FReply> RefuseOtherSites(const httplib::Request& HttpRequest) const
			{
				const std::string Host = HttpRequest.get_header_value("Host");
				const std::string Origin = HttpRequest.get_header_value("Origin");
				const std::string Name = NameOfAuthority(Host);
				if ((Certificate == nullptr) ? !IsLocalName(Name) : !Certificate->IsFor(Name))
				{
					return Problem(403, (Certificate == nullptr) ? "this server only answers requests addressed to this computer" : "this server only answers under the names its certificate is for");
				}
				// Of an encrypted server only its own pages may ask; without, any page this computer serves (the client while it is developed).
				if (!Origin.empty() && !((Certificate == nullptr) ? LocalOrigin(Origin) || Lower(Origin) == "http://" + Lower(Host) : Lower(Origin) == PageOf(Host)))
				{
					return Problem(403, "requests made by pages of other websites are refused");
				}
				return std::nullopt;
			}

			// Why a request's body is refused before it is read. Nothing, when it may go on.
			[[nodiscard]] std::optional<FReply> RefuseBody(const httplib::Request& HttpRequest) const
			{
				if (HttpRequest.method != "POST")
				{
					const bool bBody = HttpRequest.has_header("Transfer-Encoding") || HttpRequest.get_header_value_u64("Content-Length") > 0;
					return bBody ? std::optional(Problem(400, "only a POST request has a body")) : std::nullopt;
				}
				if (HttpRequest.has_header("Transfer-Encoding"))
				{ // one sent in pieces of no length known could be drawn out for days
					return Problem(411, "say how long the body is: Content-Length");
				}
				// The bytes of a file come as they are. Neither kind can be sent by another site's page without asking first.
				const bool bBytes = (HttpRequest.path.starts_with(FilesPath) || HttpRequest.path.starts_with(BackupPiecesPath)) && HttpRequest.get_header_value("Content-Type") == "application/octet-stream";
				// Nor does a page opened from an email send JSON; whoever sends that has its secret address. Nor does a browser that
				// is to put a backup on the disk: whoever sends that has a word the manager gave a moment before, good for once.
				const bool bForm = (HttpRequest.path.starts_with(OpenPath) || HttpRequest.path == BackupFetchPath) && HttpRequest.get_header_value("Content-Type") == "application/x-www-form-urlencoded";
				if (!bForm && IsFormKind(HttpRequest.get_header_value("Content-Type")))
				{
					return RefuseForm(HttpRequest);
				}
				if (!bBytes && !bForm && !Lower(HttpRequest.get_header_value("Content-Type")).starts_with("application/json"))
				{
					return Problem(415, "send the request body as JSON, with the header Content-Type: application/json");
				}
				if (!bBytes && !bForm && HttpRequest.get_header_value_u64("Content-Length") > Session::MostBody && SaysLittle(HttpRequest.path))
				{ // nor from anybody else: turns and limits are not asked before a body has come (840)
					return Problem(413, Session::TooLargeBody);
				}
				if (IsLarge(HttpRequest) && !Answers->IsKnown(HttpRequest.path, WhoOf(HttpRequest)))
				{
					return Problem(413, TooLargeFromStranger);
				}
				return std::nullopt;
			}

			// Why a form for a route of an app is not read. It is the one body a page of another site could send without the
			// browser asking first, so it has to say which page it comes from, as every browser does with a form (Origin):
			// RefuseOtherSites let only this server's own go on.
			[[nodiscard]] std::optional<FReply> RefuseForm(const httplib::Request& HttpRequest) const
			{
				if (HttpRequest.get_header_value("Origin").empty())
				{
					return Problem(403, "a form is only taken from a page of this server");
				}
				return Answers->RefuseForm(HttpRequest.path, WhoOf(HttpRequest), HttpRequest.get_header_value_u64("Content-Length"));
			}

			const Core::FServedCertificate* Certificate; // the names an encrypted server has; none: it is not
			std::shared_ptr<IAnswers> Answers;
			std::string Secret; // the front door's; empty: there is none
			std::vector<std::string> TrustedProxies;
		};

	} // namespace

	bool HasAskerGone()
	{
		return (GAnswering != nullptr) && HasSenderLeft(*GAnswering);
	}

	std::function<bool()> AskerOfThisThread()
	{
		if (GAnswering == nullptr)
		{
			return nullptr;
		}
		return [Request = GAnswering]
		{ return HasSenderLeft(*Request); };
	}

	bool IsLocalAddress(const std::string& Address) noexcept
	{
		return Address == "127.0.0.1" || Address == "localhost" || Address == "::1";
	}

	std::string AddressBehind(const std::string& From, const std::string& ForwardedFor, const std::vector<std::string>& Trusted)
	{
		const auto IsTrusted = [&](std::string_view Address)
		{ return std::ranges::find(Trusted, Address) != Trusted.end(); };
		// review: which address counts when the trusted proxies' header is missing, doubled or cannot be read: every limit per sender rests on it
		if (!IsTrusted(From))
		{
			return From;
		}
		std::string_view Rest = ForwardedFor;
		while (!Rest.empty())
		{
			const size_t Comma = Rest.rfind(',');
			const std::string_view One = Core::Trimmed(Comma == std::string_view::npos ? Rest : Rest.substr(Comma + 1));
			Rest = Comma == std::string_view::npos ? std::string_view() : Rest.substr(0, Comma);
			// An address as proxies write it, read by the system: no port, no name. The system reads up to a zero byte, so
			// one with a zero byte in it is no address, whatever comes before.
			if (Strata::HasPart(One, '\0') || !httplib::detail::is_ip_address(std::string(One)))
			{
				return From;
			}
			if (!IsTrusted(One))
			{
				return std::string(One);
			}
		}
		return From;
	}

	Core::FFairTurns& LargeForms()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{ return Core::FTurnRules{.Most = MostLargeForms, .MostEach = MostLargeFormsEach, .MostOfGroup = 2 * MostLargeFormsEach}; });
		return *Turns; // counts and who waits: memory alone
	}

	void SetSmallBodyTime(std::chrono::milliseconds Time) noexcept
	{
		SmallBodyTime() = Time;
	}

	void SetLargeBodyStretch(std::chrono::milliseconds Time) noexcept
	{
		LargeBodyStretch() = Time;
	}

	bool FBodyPace::MayGoOn(uint64_t Bytes, FClock::time_point Now) noexcept
	{
		Arrived += Bytes;
		if (Now < End)
		{
			return true;
		}
		End = Now + Length;
		return std::exchange(Arrived, uint64_t{0}) >= LeastBytes;
	}

	std::string PathAsSent(std::string_view Path)
	{
		std::string Out;
		for (const char Letter : Path)
		{
			const auto Byte = NumberCutTo<unsigned char>(Letter);
			const bool bWritten = Letter == '%' || Letter == '?' || Letter == '#' || Byte <= 0x20 || Byte == 0x7F; // and what a request line may not hold
			Out += bWritten ? std::format("%{:02X}", Byte) : std::string(1, Letter);
		}
		return Out;
	}

	std::shared_ptr<IAnswers> AnswersOfThisServer()
	{
		return std::make_shared<FOwnAnswers>();
	}

	void ListenAloneOn(httplib::Server& Http)
	{
		Http.set_socket_options(ListenAlone);
	}

	int TakePort(httplib::Server& Http, const std::string& Address, int Port)
	{
		if (Port == 0)
		{
			return Http.bind_to_any_port(Address);
		}
		return Http.bind_to_port(Address, Port) ? Port : -1;
	}

	int AnsweringThreads() noexcept
	{
		// A login attempt that waits out a wrong password holds its thread asleep, and at most
		// 2 * MostWaiting do at once; a file being sent holds one as well. That many threads are added, so they are never all there are.
		// A stranger's large form holds one for as long as it takes to arrive.
		return NumberCutTo<int>(CPPHTTPLIB_THREAD_POOL_COUNT) + (2 * Core::Auth::MostWaiting) + ThreadsForSending + MostLargeForms;
	}

	namespace
	{
		// The threads that answer, and on an encrypted server the turns they take to wait for handshakes and heads.
		void SetUpThreads(httplib::Server& Http, const std::vector<std::string>& TrustedProxies)
		{
			const auto Heads = std::make_shared<FHeadsCounted>(TrustedProxies);
			if (const auto* const Encrypted = dynamic_cast<const httplib::SSLServer*>(&Http))
			{
				auto* const Context = static_cast<SSL_CTX*>(Encrypted->tls_context());
				Heads->Watch(Context);
				SSL_CTX_set_client_hello_cb(Context, &KeepOwnAddress, nullptr);
			}
			Http.new_task_queue = [Heads] // held here for as long as the server is there
			{ return std::make_unique<FAnsweringThreads>().release(); };
			// untested: without it many idle connections only make others wait a while
			Http.set_keep_alive_parking(true); // a connection nobody asks anything over holds no thread
		}
	} // namespace

	void SetUpAnswers(httplib::Server& Http, const FEdgeSetup& Setup)
	{
		Http.set_payload_max_length(Core::GPublicDemo ? MostDemoBody : size_t{32} * 1024 * 1024); // room for a large batch
		SetUpThreads(Http, Setup.TrustedProxies);
		ListenAloneOn(Http);
		const auto Edge = std::make_shared<const FEdge>(Setup); // one for all that httplib calls
		Core::KeepLittleFreedMemory();
		PrepareRequestCounts(); // untested: only the order in which the program ends depends on it (the fuzzer's Wire target saw it)
		Http.set_logger([](const httplib::Request& HttpRequest, const httplib::Response& HttpResponse)
		{
			NoteRequestAnswered(HttpRequest.method, HttpRequest.path, HttpResponse.status);
			HeadIsNext();
		});
		Http.set_pre_routing_handler([Edge](const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{
			HeadHasCome();
			NoteRequestBegun();
			LimitPiecesAsked(HttpRequest);
			return Edge->AnswerFromHeaders(HttpRequest, HttpResponse) ? httplib::Server::HandlerResponse::Handled : httplib::Server::HandlerResponse::Unhandled;
		});
		Http.set_file_request_handler([Edge](const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{ Edge->SendClientFile(HttpRequest, HttpResponse); });
		// httplib calls the file handler for a GET that sends the file only: a HEAD of a page (what scanners ask), and a 304
		// to a browser that asked whether its copy is still good, would say none of the page's rules (the tester's F11).
		// Every page answer, GET or HEAD, sent or not modified, carries GuardPage's headers.
		Http.set_post_routing_handler([Certificate = Setup.Certificate](const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{
			if (Certificate && Certificate->IsSignedByOthers(NameOfAuthority(HttpRequest.get_header_value("Host"))))
			{ // from now on browsers ask for this name encrypted only. Not with Strata's own certificate: one who has not
				// trusted it yet could then not reach the server at all.
				HttpResponse.set_header("Strict-Transport-Security", "max-age=31536000");
			}
			if (!HttpRequest.path.starts_with("/api") && !HttpResponse.has_header("Content-Security-Policy"))
			{
				GuardPage(HttpRequest, HttpResponse);
			}
			if (HasMoreCome(HttpRequest))
			{ // the rest of it would be waited for uncounted (ArrivingTurns.h)
				SetOnce(HttpResponse, "Connection", "close");
			}
		});
		ServeClientPage(Http, Setup.Client);
		Http.Get(".*", [Edge](const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{ Edge->AnswerGet(HttpRequest, HttpResponse); });
		Http.Post(".*", [Edge, TakeUpGiven = Setup.TakeUpGiven](const httplib::Request& HttpRequest, httplib::Response& HttpResponse, const httplib::ContentReader& Read)
		{
			Edge->AnswerPost(HttpRequest, HttpResponse, Read);
			if (HttpResponse.status == 200 && HttpRequest.path.starts_with(CertificatePath))
			{
				TakeUpGiven(); // not a minute later, with the next round of the jobs
			}
		});
		Http.set_error_handler([](const httplib::Request&, httplib::Response& HttpResponse)
		{
			if (HttpResponse.body.empty() && HttpResponse.content_length_ == 0) // a long answer is not in its body
			{
				SendReply(HttpResponse, Problem(HttpResponse.status, WhyNoAnswer(HttpResponse.status)));
			}
		});
	}

} // namespace Strata::Server
