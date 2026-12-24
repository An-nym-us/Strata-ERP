// Where requests come in from the network, and answers go out (HttpEdge.h).
#include "server/HttpLibrary.h"

#include "basics/ComputerMemory.h"
#include "basics/Crypto.h"
#include "basics/Text.h"
#include "live/Presence.h"
#include "login/Agents.h"
#include "login/LoginSlowdown.h"
#include "server/BodyMemory.h"
#include "server/Certificate.h"
#include "server/HttpEdge.h"
#include "server/MonitorReport.h"
#include "server/ServerCertificate.h"
#include "server/ServerFiles.h"
#include "server/ServerOpenPage.h"
#include "server/ServerReply.h"
#include "server/ServerRoutes.h"
#include "server/Session.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <optional>

namespace Strata::Server
{

	namespace
	{
		// The request this thread is answering, while it is (FAnswering): only a POST waits for anything (a login, for the hash).
		thread_local const httplib::Request* GAnswering = nullptr;

		// The request of the network a thread answers, for as long as this lives.
		class FAnswering
		{
		public:
			explicit FAnswering(const httplib::Request& Request)
			{
				GAnswering = &Request;
			}
			~FAnswering()
			{
				GAnswering = nullptr; // untested: nothing asks once the answer is written; this keeps such a question from a request that is gone
			}
			FAnswering(const FAnswering&) = delete;
			FAnswering& operator=(const FAnswering&) = delete;
		};

		// Whether the other end of an encrypted connection has closed it: said so (close_notify), or left without saying
		// (the connection ended where a record was to come). Nothing that came is taken: it stays to be read.
		// review: SSL_peek on the connection whose answer this thread writes next; nothing come yet (WANT_READ) is "still there"
		bool HasClosedEncrypted(SSL* Connection)
		{
			const auto Socket = static_cast<socket_t>(SSL_get_fd(Connection));
			httplib::detail::set_nonblocking(Socket, true);
			// untested: the queue is empty after the calls httplib made before, which went well; this keeps it so should one not have
			ERR_clear_error(); // SSL_get_error reads the queue of this thread: only what SSL_peek leaves is to be there
			char Byte = 0;
			const int Read = SSL_peek(Connection, &Byte, 1);
			const int Error = Read > 0 ? SSL_ERROR_NONE : SSL_get_error(Connection, Read);
			// untested: nor is it left for the answer written next, though httplib looks at it only after a call of its own failed
			ERR_clear_error();
			httplib::detail::set_nonblocking(Socket, false); // untested: httplib waits for an encrypted connection to be ready either way
			// A connection broken so (left without a word, a garbled record) answers every later ask SYSCALL:
			// untested (without "Error == SSL_ERROR_SSL"): this sees it gone one ask sooner
			return Error == SSL_ERROR_ZERO_RETURN || Error == SSL_ERROR_SYSCALL || Error == SSL_ERROR_SSL;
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
			const bool bPort = Rest.size() > 1 && Rest.size() <= 6 && Rest[0] == ':' && std::all_of(Rest.begin() + 1, Rest.end(), [](unsigned char Character)
			{ return std::isdigit(Character) != 0; });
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
			for (size_t Index = 0, Count = HttpRequest.get_header_value_count("X-Forwarded-For"); Index < Count; ++Index)
			{
				All += (All.empty() ? "" : ",") + HttpRequest.get_header_value("X-Forwarded-For", "", Index);
			}
			return All;
		}

		// Whether a request says itself that another server passed it on: each of these is added by proxies and tunnels
		// (Cloudflare's among them) and by no browser.
		bool IsPassedOn(const httplib::Request& HttpRequest)
		{
			for (const char* Name : {"X-Forwarded-For", "Forwarded", "X-Forwarded-Host", "X-Forwarded-Proto", "X-Real-IP", "Via", "CF-Connecting-IP", "CF-Ray"})
			{
				if (HttpRequest.has_header(Name))
				{
					return true;
				}
			}
			return false;
		}

		// Whether a name in an address is this computer's: "acme.localhost" is too, in every browser, whatever anybody's DNS says.
		bool IsLocalName(const std::string& Name)
		{
			return IsLocalAddress(Name) || Name.ends_with(".localhost");
		}

		// Whether a page was served from this computer, under its plain name.
		bool LocalOrigin(const std::string& Origin)
		{
			for (const char* Scheme : {"http://", "https://"})
			{
				if (Origin.rfind(Scheme, 0) == 0)
				{
					return IsLocalAddress(NameOfAuthority(Origin.substr(std::strlen(Scheme))));
				}
			}
			return false;
		}

		// How many files are being sent. Each holds a thread for as long as its reader takes, so there are only so many.
		constexpr int MostSending = 64;
		Live::FTurns& FilesSent()
		{
			static Live::FTurns Turns(MostSending);
			return Turns;
		}

		// Sends a file a piece at a time, or the part of it that was asked for (a Range header: a film wound forward,
		// a download that goes on where it broke off).
		void SendFile(httplib::Response& HttpResponse, const FReply& Reply)
		{
			const auto Turn = std::make_shared<Live::FTurns::FTurn>(FilesSent()); // over when the last of the answer is sent, or its reader is gone
			if (!Turn->IsMine())                                                  // untested (always so; never so): no test has 65 readers at once
			{
				HttpResponse.status = 503;                                                                                         // untested: as above
				HttpResponse.set_content("{\"error\": \"many files are being sent: try again in a moment\"}", "application/json"); // untested: as above
				return;                                                                                                            // untested: as above
			}
			HttpResponse.status = -1; // httplib says which it is, as it cuts out the part: 200 the whole, 206 a part, 416 a part that is not there
			// speed: 256 KB at a time is a request each where the files are in a bucket
			HttpResponse.set_content_provider(Reply.Size, Reply.Header("Content-Type"), [Read = Reply.Read, Turn](size_t At, size_t Left, httplib::DataSink& Sink)
			{
				try
				{
					constexpr size_t Most = size_t(256) * 1024;
					const std::string Piece = Read(At, std::min(Left, Most));
					return Sink.write(Piece.data(), Piece.size()); // a piece of nothing breaks the answer off: httplib takes it for a body cut short
				}
				catch (const std::exception& Problem)
				{
					std::cerr << "strata server: a file could not be sent: " << Problem.what() << "\n";
				}
				return false; // untested: the connection is dropped, a download that broke off; httplib takes a piece of nothing the same way
			});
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
				Piece = At < Reply.Size ? Reply.Read(At, static_cast<size_t>(std::min(Reply.Size - At, Behind::FilePiece))) : "";
			}
			HttpResponse.status = Reply.Status;
			SetHeaders(HttpResponse, Reply);
			HttpResponse.set_header(Behind::FileSize, std::to_string(Reply.Size));
			HttpResponse.set_content(Piece, Reply.Header("Content-Type"));
		}

		void SendReply(httplib::Response& HttpResponse, const FReply& Reply)
		{
			HttpResponse.status = Reply.Status;
			SetHeaders(HttpResponse, Reply);
			HttpResponse.set_header("X-Content-Type-Options", "nosniff"); // JSON is JSON, whatever a browser thinks it looks like
			if (Reply.Read)
			{
				SendFile(HttpResponse, Reply);
				return;
			}
			HttpResponse.set_header("Cache-Control", "no-store"); // answers hold records: no cache keeps them
			const std::string Kind = Reply.Header("Content-Type");
			HttpResponse.set_content(Reply.Body, Kind.empty() ? "application/json" : Kind);
		}

		// How long a body may take to arrive: somebody who sends one letter at a time would hold a thread for days.
		constexpr std::chrono::minutes LargeBodyTime{10};

		// How long a body that is not large may take.
		std::atomic<std::chrono::milliseconds>& SmallBodyTime()
		{
			static std::atomic<std::chrono::milliseconds> Time{std::chrono::seconds(20)};
			return Time;
		}

		bool IsLarge(const httplib::Request& HttpRequest)
		{
			return HttpRequest.get_header_value_u64("Content-Length") > SmallBody;
		}

		// Whether a request brings the bytes of a file, which come as they are: nothing is read into them.
		bool BringsBytes(const httplib::Request& HttpRequest)
		{
			return (HttpRequest.path.rfind(FilesPath, 0) == 0 || HttpRequest.path.starts_with(BackupPiecesPath)) && HttpRequest.get_header_value("Content-Type") == "application/octet-stream";
		}

		// Whether requests to a path only ever say a few words: a password, a key, the name of a database.
		bool SaysLittle(const std::string& Path)
		{
			const std::vector<std::string> Parts = SplitPath(Path);
			return Parts.size() > 1 && Parts[0] == "api" && (Parts[1] == "session" || Parts[1] == "databases");
		}

		// The address of an encrypted server's pages, from what a request names it by ("ERP.example.com:8443").
		std::string PageOf(const std::string& Host)
		{
			return "https://" + Lower(Host);
		}

		// The server's own answers, from the database it has open.
		class FOwnAnswers : public IAnswers
		{
		public:
			bool IsThere(const FHeaders&) override
			{
				return true;
			}
			bool IsKnown(const std::string& Path, const FHeaders& In) override
			{
				return Path == "/api/mcp" ? Core::Auth::Agents::ByKey(Session::BearerOf(In)).Uid != 0 : Handle("GET", "/api/session", "", In).Status == 200;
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

		// What the browser may do with the client's pages: run only the scripts that came from this
		// server (so text that reached a screen can never run as code), load nothing from elsewhere,
		// send what it reads to nowhere else, and never show the pages inside another site's frame. Frames show only this
		// server's pages and the PDFs a page made itself (blob:): Chrome counts blob: as no 'self', and the Print Station
		// prints from such a frame (problem 354).
		void GuardPage(const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{
			HttpResponse.set_header("Content-Security-Policy", "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; "
			                                                   "connect-src 'self'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'; "
			                                                   "frame-src 'self' blob:");
			HttpResponse.set_header("X-Content-Type-Options", "nosniff");
			HttpResponse.set_header("X-Frame-Options", "DENY");
			HttpResponse.set_header("Referrer-Policy", "no-referrer");
			// The page names its scripts by their content, so they may be kept; the page itself is asked for each time,
			// or a browser would go on showing the client as it was before it was built again.
			if (HttpRequest.path.rfind("/assets/", 0) != 0)
			{
				HttpResponse.set_header("Cache-Control", "no-cache");
			}
		}

		// How a socket the server listens on is set: a port another program listens on is refused, never shared, where the
		// option httplib sets (SO_REUSEADDR on Windows, SO_REUSEPORT elsewhere) would let a second program have it as well.
		void ListenAlone([[maybe_unused]] socket_t Socket)
		{
#ifndef _WIN32
			httplib::set_socket_opt(Socket, SOL_SOCKET, SO_REUSEADDR, 1); // untested: only that the port is free again at once after a stop
#endif
		}

		// The threads that answer: httplib's own. A connection there is no memory for is closed: what is thrown from here would go
		// through the loop that accepts them all, and end the server.
		class FAnsweringThreads final : public httplib::TaskQueue
		{
		public:
			FAnsweringThreads() = default;
			FAnsweringThreads(const FAnsweringThreads&) = delete;
			FAnsweringThreads& operator=(const FAnsweringThreads&) = delete;
			bool enqueue(std::function<void()> Job) override
			{
				try
				{
					return Threads.enqueue(std::move(Job));
				}
				catch (const std::exception&) // untested: needs memory to run out in the thread that accepts connections
				{
					return false;
				}
			}
			void shutdown() override
			{
				Threads.shutdown();
			}

		private:
			// A login attempt that waits out a wrong password holds its thread asleep, and at most
			// 2 * MostWaiting do at once; a file being sent holds one as well. That many threads are added, so they are never all there are.
			httplib::ThreadPool Threads{static_cast<size_t>(CPPHTTPLIB_THREAD_POOL_COUNT + 2 * Core::Auth::MostWaiting + MostSending)};
		};

		const char* WhyNoAnswer(int Status)
		{
			return Status == 413 ? "the request is too large" : Status == 404 ? "nothing lives here; the interface is under /api"
			                                                                  : "the request could not be handled";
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

			// What is done with a request before anything of it is read but its headers. True: it has its answer.
			bool AnswerFromHeaders(const httplib::Request& HttpRequest, httplib::Response& HttpResponse) const
			{
				if (!Secret.empty())
				{
					return AnswerFront(HttpRequest, HttpResponse);
				}
				std::optional<FReply> Refusal = RefuseOtherSites(HttpRequest);
				if (!Refusal && !Answers->IsThere(WhoOf(HttpRequest)))
				{
					Refusal = Problem(404, "there is nothing here");
				}
				if (!Refusal)
				{
					AnswerOtherPage(HttpRequest, HttpResponse);
					Refusal = RefuseBody(HttpRequest);
				}
				if (Refusal)
				{
					SendReply(HttpResponse, *Refusal);
				}
				return Refusal.has_value();
			}

			void AnswerGet(const httplib::Request& HttpRequest, httplib::Response& HttpResponse) const
			{
				const FReply Reply = Answers->Answer(HttpRequest.method, HttpRequest.path, "", WhoOf(HttpRequest));
				if (Reply.Read && !Secret.empty())
				{
					SendFileToFront(HttpRequest, HttpResponse, Reply);
				}
				else
				{
					SendReply(HttpResponse, Reply);
				}
			}

			// Reads the body of a POST for as long as it may take to arrive, and answers.
			void AnswerPost(const httplib::Request& HttpRequest, httplib::Response& HttpResponse, const httplib::ContentReader& Read) const
			{
				const auto Until = std::chrono::steady_clock::now() + (IsLarge(HttpRequest) ? std::chrono::milliseconds(LargeBodyTime) : SmallBodyTime().load());
				FBodyMemory Memory; // before the body, to end after it
				std::string Body;
				bool bInTime = true, bRoom = true;
				const bool bWhole = Read([&](const char* Data, size_t Size)
				{
					if (bRoom && Memory.HasRoomFor(Body.size() + Size))
					{
						Body.append(Data, Size);
					}
					else if (bRoom)
					{ // the rest is let go by: who sends it reads no answer before all of it is sent
						bRoom = false;
						std::string().swap(Body);
					}
					bInTime = std::chrono::steady_clock::now() < Until; // untested (< as <=): differs only for a piece that arrives in the very tick the time ends
					return bInTime;
				});
				if (bWhole && !bRoom)
				{
					SendReply(HttpResponse, NoRoomForBody());
				}
				else if (bWhole)
				{ // counted here, for every address and before anything is made of it (840)
					const FAnswering Answering(HttpRequest);
					const std::optional<FReply> Refused = BringsBytes(HttpRequest) ? std::nullopt : Memory.Refuses(Body);
					SendReply(HttpResponse, Refused ? *Refused : Answers->Answer(HttpRequest.method, HttpRequest.path, Body, WhoOf(HttpRequest)));
				}
				else if (!bInTime)
				{
					SendReply(HttpResponse, Problem(408, "the request took too long to arrive"));
				}
			}

		private:
			// review: behind a front door the address a request came from, and whether it was encrypted, are believed as they are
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
					HttpResponse.status = Answers->IsKnown(HttpRequest.path, WhoOf(HttpRequest)) ? 204 : 401;
					return true;
				}
				return false;
			}

			bool IsEncrypted() const
			{
				return Certificate != nullptr;
			}

			// Who a request says it is from, what their browser says it is, the address it came from and whether the
			// connection is encrypted (the last two are not theirs to say), and the name it was addressed to (RefuseOtherSites
			// answers none but the server's own).
			FHeaders WhoOf(const httplib::Request& HttpRequest) const
			{
				FHeaders In;
				if (Secret.empty())
				{
					const size_t Query = HttpRequest.target.find('?');
					In = {{RemoteAddress, AddressBehind(HttpRequest.remote_addr, ForwardedFor(HttpRequest), TrustedProxies)}, {EncryptedConnection, IsEncrypted() ? "1" : ""}, {HostName, Lower(NameOfAuthority(HttpRequest.get_header_value("Host")))}, {PageAddress, IsEncrypted() ? PageOf(HttpRequest.get_header_value("Host")) : ""}, {PassedOn, IsPassedOn(HttpRequest) ? "1" : ""}, {QueryString, Query == std::string::npos ? "" : HttpRequest.target.substr(Query + 1)}};
				}
				else
				{ // the front door's word for it
					for (const char* Name : {RemoteAddress, EncryptedConnection, HostName, PageAddress, PassedOn, QueryString})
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
			std::optional<FReply> RefuseOtherSites(const httplib::Request& HttpRequest) const
			{
				const std::string Host = HttpRequest.get_header_value("Host"), Origin = HttpRequest.get_header_value("Origin"), Name = NameOfAuthority(Host);
				if (!Certificate ? !IsLocalName(Name) : !Certificate->IsFor(Name))
				{
					return Problem(403, !Certificate ? "this server only answers requests addressed to this computer" : "this server only answers under the names its certificate is for");
				}
				// Of an encrypted server only its own pages may ask; without, any page this computer serves (the client while it is developed).
				if (!Origin.empty() && !(!Certificate ? LocalOrigin(Origin) || Lower(Origin) == "http://" + Lower(Host) : Lower(Origin) == PageOf(Host)))
				{
					return Problem(403, "requests made by pages of other websites are refused");
				}
				return std::nullopt;
			}

			// Why a request's body is refused before it is read. Nothing, when it may go on.
			std::optional<FReply> RefuseBody(const httplib::Request& HttpRequest) const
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
				const bool bBytes = BringsBytes(HttpRequest); // neither these nor JSON can be sent by another site's page without asking first
				// Nor does a page opened from an email send JSON; whoever sends that has its secret address.
				const bool bForm = HttpRequest.path.rfind(OpenPath, 0) == 0 && HttpRequest.get_header_value("Content-Type") == "application/x-www-form-urlencoded";
				if (!bBytes && !bForm && Lower(HttpRequest.get_header_value("Content-Type")).rfind("application/json", 0) != 0)
				{
					return Problem(415, "send the request body as JSON, with the header Content-Type: application/json");
				}
				if (IsLarge(HttpRequest) && !Answers->IsKnown(HttpRequest.path, WhoOf(HttpRequest)))
				{
					return Problem(413, "log in first: a request this large is only read from somebody who is logged in");
				}
				if (!bBytes && !bForm && IsLarge(HttpRequest) && SaysLittle(HttpRequest.path))
				{ // nor from anybody else: what limits a login or a person is not asked before the body has come (840)
					return Problem(413, Session::TooLargeBody);
				}
				return std::nullopt;
			}

			const Core::FServedCertificate* Certificate; // the names an encrypted server has; none: it is not
			std::shared_ptr<IAnswers> Answers;
			std::string Secret; // the front door's; empty: there is none
			std::vector<std::string> TrustedProxies;
		};

	} // namespace

	bool HasAskerGone()
	{
		if (!GAnswering)
		{
			return false;
		}
		if (GAnswering->ssl)
		{
			return HasClosedEncrypted(static_cast<SSL*>(const_cast<void*>(GAnswering->ssl)));
		}
		return GAnswering->is_connection_closed();
	}

	bool IsLocalAddress(const std::string& Address)
	{
		return Address == "127.0.0.1" || Address == "localhost" || Address == "::1";
	}

	std::string AddressBehind(const std::string& From, const std::string& ForwardedFor, const std::vector<std::string>& Trusted)
	{
		const auto IsTrusted = [&](std::string_view Address)
		{ return std::ranges::find(Trusted, Address) != Trusted.end(); };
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
			if (One.find('\0') != std::string_view::npos || !httplib::detail::is_ip_address(std::string(One)))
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

	void SetSmallBodyTime(std::chrono::milliseconds Time)
	{
		SmallBodyTime() = Time;
	}

	std::string PathAsSent(std::string_view Path)
	{
		std::string Out;
		for (const char Letter : Path)
		{
			const unsigned char Byte = static_cast<unsigned char>(Letter);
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

	void SetUpAnswers(httplib::Server& Http, const FEdgeSetup& Setup)
	{
		Http.set_payload_max_length(size_t(32) * 1024 * 1024); // room for a large batch
		Http.new_task_queue = []
		{ return new FAnsweringThreads; };
		// untested: without it many idle connections only make others wait a while
		Http.set_keep_alive_parking(true); // a connection nobody asks anything over holds no thread
		ListenAloneOn(Http);
		const FEdge Edge(Setup);
		Core::KeepLittleFreedMemory();
		PrepareRequestCounts(); // untested: only the order in which the program ends depends on it (the fuzzer's Wire target saw it)
		Http.set_logger([](const httplib::Request& HttpRequest, const httplib::Response& HttpResponse)
		{ NoteRequestAnswered(HttpRequest.method, HttpRequest.path, HttpResponse.status); });
		Http.set_pre_routing_handler([Edge](const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{
			NoteRequestBegun();
			using FResult = httplib::Server::HandlerResponse;
			return Edge.AnswerFromHeaders(HttpRequest, HttpResponse) ? FResult::Handled : FResult::Unhandled;
		});
		Http.set_file_request_handler(GuardPage);
		// httplib calls the file handler for a GET that sends the file only: a HEAD of a page (what scanners ask), and a 304
		// to a browser that asked whether its copy is still good, would say none of the page's rules (the tester's F11).
		// review: opus: every page answer, GET or HEAD, sent or not modified, carries GuardPage's headers.
		Http.set_post_routing_handler([](const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{
			if (!HttpRequest.path.starts_with("/api") && !HttpResponse.has_header("Content-Security-Policy"))
			{
				GuardPage(HttpRequest, HttpResponse);
			}
		});
		Http.Get(".*", [Edge](const httplib::Request& HttpRequest, httplib::Response& HttpResponse)
		{ Edge.AnswerGet(HttpRequest, HttpResponse); });
		Http.Post(".*", [Edge, TakeUpGiven = Setup.TakeUpGiven](const httplib::Request& HttpRequest, httplib::Response& HttpResponse, const httplib::ContentReader& Read)
		{
			Edge.AnswerPost(HttpRequest, HttpResponse, Read);
			if (HttpResponse.status == 200 && HttpRequest.path.starts_with(CertificatePath))
			{
				TakeUpGiven(); // not a minute later, with the next round of the jobs
			}
		});
		Http.set_error_handler([](const httplib::Request&, httplib::Response& HttpResponse)
		{
			if (HttpResponse.body.empty())
			{
				SendReply(HttpResponse, Problem(HttpResponse.status, WhyNoAnswer(HttpResponse.status)));
			}
		});
	}

} // namespace Strata::Server
