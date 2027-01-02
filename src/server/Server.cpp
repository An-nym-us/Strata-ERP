// The remote interface: JSON over HTTP. See Strata/Server.h for the requests.
//
// Everything a client sends is checked against the models before it reaches
// them: names are looked up, never added, and each value is converted to the
// type its field or method argument has. The parts are in the Server*.cpp files beside this one.
#include "wire/HttpLibrary.h"

#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "login/Auth.h"

#include "basics/Crypto.h"
#include "basics/WithoutThrowing.h"
#include "basics/WorkMeasure.h"
#include "live/ChangeLog.h"
#include "live/Presence.h"
#include "login/LoginSlowdown.h"
#include "login/Passwords.h"
#include "login/Sessions.h"
#include "mounting/AppsTurn.h"
#include "records/Connections.h"
#include "records/Files.h"
#include "server/Certificate.h"
#include "server/DeprecatedUse.h"
#include "server/FormBody.h"
#include "server/Gate.h"
#include "server/HttpEdge.h"
#include "server/LongAnswer.h"
#include "server/PersonsShare.h"
#include "server/PublicDemo.h"
#include "server/ServerActions.h"
#include "server/ServerAppRoutes.h"
#include "server/ServerApps.h"
#include "server/ServerCertificate.h"
#include "server/ServerFiles.h"
#include "server/ServerJobs.h"
#include "server/ServerMcp.h"
#include "server/ServerOpenPage.h"
#include "server/ServerReply.h"
#include "server/ServerRoutes.h"
#include "server/Session.h"
#include "server/SessionHeaders.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Server
{

	std::string FReply::Header(const std::string& Name) const
	{
		for (const auto& [Key, Value] : Headers)
		{
			if (Lower(Key) == Lower(Name))
			{
				return Value;
			}
		}
		return {};
	}

	std::vector<std::string> Paths()
	{
		std::vector<std::string> Out{"/api"};
		for (const auto& [First, Rest] : KnownPaths())
		{
			for (const std::string_view More : Rest.All())
			{
				Out.push_back(std::string("/api/").append(First).append(More));
			}
		}
		for (const std::string& Action : BuiltIn())
		{
			Out.push_back("/api/models/<model>/" + Action);
		}
		for (const std::string& More : Session::Known())
		{
			Out.push_back("/api/session" + (More.empty() ? "" : "/" + More));
		}
		return Out;
	}

	namespace
	{
		// The answer to one request, or what went wrong with it thrown.
		FReply AnswerSignedIn(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In,
		                      const std::vector<std::string>& Parts, std::optional<FInside>& Inside)
		{
			const bool bApps = Parts.size() > 2 && Parts.at(1) == "apps";
			if (bApps)
			{ // it goes in by itself, and then waits until nobody is inside
				Inside.reset();
			}
			const bool bFiles = Parts.size() > 1 && Parts.at(1) == "files" && (Method == "GET" || Method == "POST");
			const bool bCertificate = Parts.size() > 1 && Parts.size() < 4 && Parts.at(1) == "certificate";
			const FLongAnswer Long;
			FReply Out;
			if (bApps)
			{
				Out = ChangeApps(Who, Method, Parts, Body);
				Live::Changes().NoteSaver(Who.Uid); // the system made the change, and it is theirs; after a mere look the main database is asked, no more
			}
			else if (bFiles)
			{
				Out = AnswerFiles(Who, Method == "POST", Parts, Body, In);
			}
			else
			{
				Out = bCertificate ? AnswerCertificate(Who, Method, Path, Body, In) : Route(Who, Method, Path, Body, PersonsHolder(Who.Uid, In).Number);
			}
			// untested (always so; never so): whoever is inside goes out and in again; outside, only the cookie is made
			if (bApps)
			{
				Inside.emplace(Gate()); // untested: see above
			}
			Session::Renew(Out, Who, In);
			return Out;
		}

		// What a screen that only looks is told while too much else is going on.
		FReply LookLater()
		{
			return Reply(FJson{{"later", true}, {"wait", Live::FPace::Soonest}});
		}

		// Why a request is not answered once it has had to ask for its person's share: there is none for a screen that only looks,
		// or their login ended while it waited. Nothing, when it may go on.
		std::optional<FReply> RefusedByNow(const FPersonsTurn& Share, const FHeaders& In)
		{
			if (!Share.IsMine())
			{
				return LookLater();
			}
			return Share.HasWaited() ? Session::RefusedBeforeAnything(Session::Identify(In, false), In) : std::nullopt;
		}

		// The answer to a request of somebody known, in one of their turns.
		FReply AnswerInTurn(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In, const std::vector<std::string>& Parts, std::optional<FInside>& Inside, EWhenFull WhenFull)
		{
			FPersonsTurn Share(PersonsHolder(Who.Uid, In), WhenFull);
			if (std::optional<FReply> Refused = RefusedByNow(Share, In))
			{
				return std::move(*Refused);
			}
			std::optional<FReply> Out = AnswerUserAppRoute(Who, Method, Path, Body, In);
			if (Out)
			{
				Session::Renew(*Out, Who, In);
			}
			else
			{
				Out = AnswerSignedIn(Who, Method, Path, Body, In, Parts, Inside);
			}
			Share.Answered(*Out);
			return std::move(*Out);
		}

		// The answer to one request, or what went wrong with it thrown.
		FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In, bool& bCounted)
		{
			// Every request is somebody's. Only the session routes can be reached without
			// being logged in, and a user who must choose a new password reaches nothing else.
			const std::vector<std::string> Parts = SplitPath(Path);
			if (std::optional<FReply> Refused = RefusedInPublicDemo(Method, Parts))
			{
				return std::move(*Refused);
			}
			const bool bBytes = Path.starts_with(FilesPath) || IsFormKind(Session::FSentHeaders(In).Of(Core::Lower(BodyKind).c_str())); // no JSON
			if (!bBytes && Core::NestedDeeperThan(Body, Core::DeepestJson))
			{ // the functions that read a request call themselves once per level (values inside commands inside values)
				return Problem(400, "the request body is nested more than " + std::to_string(Core::DeepestJson) + " deep");
			}
			if (!bBytes)
			{ // here for every route, whoever reads the body: those under /api/session did not count it, and a few large ones of one person took all of the memory (840)
				Core::FWorkMeasure::CountAsked(Body);
			}
			Core::Auth::Slowdown().TellOfWaits(&FInside::WaitOutside);
			std::optional<FInside> Inside(std::in_place, Gate());
			if (Core::IsLeftBehind())
			{ // why is in the log: a stranger is told nothing of the apps
				return ComeAgain("this server is being brought up to date: try again in a moment");
			}
			if (Parts.size() >= 2 && Parts.at(0) == "api" && Parts.at(1) == "session")
			{
				return Session::Route(Method, Parts, Body, In);
			}
			if (std::optional<FReply> AppReply = AnswerPublicAppRoute(Method, Path, Body, In, bCounted))
			{
				return *AppReply;
			}
			if (!Parts.empty() && Parts.front() == "open")
			{
				return AnswerOpenPage(Method, Parts, Body);
			}
			if (Parts.empty() || Parts.front() != "api")
			{
				return Problem(404, "nothing lives here; the interface is under /api");
			}
			if (Parts.size() == 2 && Parts.at(1) == "mcp")
			{ // an agent's key is good here and nowhere else, and nothing else is good here
				return AnswerAgent(Method, Body, In);
			}
			const bool bOnlyLooks = Parts.size() == 2 && Parts.at(1) == "live"; // a screen left open: its login ends as if it were closed
			const Core::Auth::FWho Who = Session::Identify(In, !bOnlyLooks && !Session::IsAskedByItself(In));
			if (std::optional<FReply> Refused = Session::RefusedBeforeAnything(Who, In))
			{
				return std::move(*Refused);
			}
			// Only once it is known whose it is: a stranger takes no turn, and nobody all of them (544).
			const FHeldTurn Turn = bOnlyLooks ? TakeTurn(LookTurns(), PersonsHolder(Who.Uid, In), EWhenFull::GoWithout) : nullptr;
			if (bOnlyLooks && !Turn)
			{
				return LookLater();
			}
			return AnswerInTurn(Who, Method, Path, Body, In, Parts, Inside, bOnlyLooks ? EWhenFull::GoWithout : EWhenFull::Wait);
		}
	} // namespace

	FReply Handle(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In)
	{
		bool bCounted = false; // towards its sender's limit; once, however often a clash has the work done again
		// Outside what is done again after a clash with somebody else's work: every try is a part of the same request's time.
		const Core::FWorkMeasure Measure{std::chrono::seconds(Core::GWholeRequestSeconds.load())};
		LimitDemoWriting();
		FDeprecatedUse Uses;
		static_cast<void>(Live::TakeSavedHere()); // what this thread did before is not this request's
		FReply Out = AnswerOrProblem(Method + " " + Path, [&]
		{
			Core::FWorkMeasure::AnswerIs(0); // a try before this one is gone, with its answer
			return Answer(Method, Path, Body, In, bCounted);
		});
		Uses.Say(Out, Path);
		// Also where the request was refused in the end: what an app kept by itself stays kept (told by the change log, where
		// anybody listens to it). Not for an API key, which keeps no cookies.
		if (const Session::FSentHeaders Sent(In); Live::TakeSavedHere() && !Sent.SessionToken().empty())
		{
			Out.Headers.emplace_back("Set-Cookie", Sent.JustSavedCookie());
		}
		return Out;
	}

	// How long after the start a certificate is first asked for: the server answers the certificate authority by then.
	constexpr std::chrono::seconds AskFirstAfter{5};

	struct FServer::FImpl
	{
		FImpl() = default;
		FImpl(const FImpl&) = delete;
		FImpl& operator=(const FImpl&) = delete;
		FImpl(FImpl&&) = delete;
		FImpl& operator=(FImpl&&) = delete;
		~FImpl() = default;

		std::unique_ptr<Core::FServedCertificate> Certificate{}; // what connections are encrypted with; none: they are not
		std::function<std::pair<std::string, std::string>()> LookForCertificate{};
		std::function<std::vector<std::tuple<std::string, std::string, std::string>>()> LookForDatabaseCertificates{};
		std::function<std::string(const std::string&)> DatabaseOf{};
		std::unique_ptr<httplib::Server> Http = std::make_unique<httplib::Server>(); // after the certificate: it goes first
		std::thread Thread{};
		int Port = 0;
		std::atomic<bool> bAsked{false};     // asked to stop
		bool bLooksHourly = false;           // LookForCertificatesHourly()
		std::unique_ptr<FJobThreads> Jobs{}; // once StartJobs() was called
		std::string Client{};                // the folder of pages ServeClient() was given
		std::shared_ptr<IAnswers> Answers = AnswersOfThisServer();
		std::string Secret{};                      // of the front door it stands behind; empty: none
		std::vector<std::string> TrustedProxies{}; // that may say who a request came from
		std::function<bool()> AskForCertificate{}; // none: certificates are not asked for
		std::thread Asking{};
		std::mutex AskingLock{};
		std::condition_variable AskingWakes{};
		Core::FFileRounds FileRounds{}; // of LookAfterFiles()
		std::future<void> FilesWork{};  // the last of them, or the one under way

		// What the hour brings for the file store; it goes on for as long as there are files to bring over. It is nobody's
		// request: on a busy server it waits for a connection, where it was given up until the next hour.
		void LookAfterFiles()
		{
			const Core::FWithoutHurry Patient;
			TryJob([this](std::string&)
			{
				FileRounds.LookAfterFiles([this](const std::function<void()>& Work)
				{
					if (bAsked) // untested (never so): a server that stops while files are brought over is only slower to stop
					{
						return false; // untested: as above
					}
					const FInside Inside(Gate());
					if (Core::IsLeftBehind()) // untested (never so): the round of files ends as at a stop, and the next hour begins another
					{
						return false; // untested: as above
					}
					Work();
					return true;
				});
			});
		}
	};

	FServer::FServer() noexcept(false)
		: Impl(std::make_unique<FImpl>())
	{
	}

	FServer::~FServer()
	{
		Core::WithoutThrowing("stopping the server", [this]
		{ Stop(); });
	}

	int FServer::Port() const noexcept
	{
		return Impl->Port;
	}

	bool FServer::Encrypt(const std::string& Certificate, const std::string& Key, std::string& ErrorText)
	{
		if (Impl->Thread.joinable())
		{
			ErrorText = "a server is given its certificate before it starts";
			return false;
		}
		auto Served = std::make_unique<Core::FServedCertificate>();
		try
		{
			Served->Take({.Certificate = Certificate, .Key = Key});
		}
		catch (const FError& Exception)
		{
			ErrorText = std::string("connections cannot be encrypted: ") + Exception.what();
			return false;
		}
		Impl->Http = std::make_unique<httplib::SSLServer>([&](httplib::tls::ctx_t Context) noexcept
		{
			Served->ServeWith(Context);
			return true;
		});
		Impl->Certificate = std::move(Served); // the server before this one is gone, and with it what used the old one
		return true;
	}

	void FServer::RenewCertificateFrom(std::function<std::pair<std::string, std::string>()> Look) noexcept
	{
		Impl->LookForCertificate = std::move(Look);
	}

	void FServer::RenewDatabaseCertificatesFrom(std::function<std::vector<std::tuple<std::string, std::string, std::string>>()> Look,
	                                            std::function<std::string(const std::string&)> DatabaseOf) noexcept
	{
		Impl->LookForDatabaseCertificates = std::move(Look);
		Impl->DatabaseOf = std::move(DatabaseOf);
	}

	void FServer::AskForCertificatesWith(std::function<bool()> Ask) noexcept
	{
		Impl->AskForCertificate = std::move(Ask);
	}

	void FServer::LookForCertificatesHourly() noexcept
	{
		Impl->bLooksHourly = true;
	}

	// Asks for a certificate, or only looks for a newer one, until the server stops: soon after the start, then once an hour.
	void FServer::KeepAskingForCertificates()
	{
		std::unique_lock<std::mutex> Held(Impl->AskingLock);
		for (std::chrono::seconds Wait = AskFirstAfter; !Impl->AskingWakes.wait_for(Held, Wait, [this]() noexcept
		{ return Impl->bAsked.load(); });
		     Wait = std::chrono::hours(1))
		{
			Held.unlock();
			TryJob([this](std::string&)
			{
				if (!Impl->AskForCertificate)
				{
					LookForNewerCertificate();
				}
				else if (Impl->AskForCertificate())
				{
					RenewCertificate();
					std::cout << "the certificate given out is in use\n";
				}
			});
			Held.lock();
		}
	}

	bool FServer::RenewCertificate()
	{
		if (Impl->LookForDatabaseCertificates && Impl->Certificate)
		{
			std::map<std::string, Core::FCertificate> ByDatabase;
			for (auto& [Database, Certificate, Key] : Impl->LookForDatabaseCertificates())
			{
				ByDatabase[Database] = Core::FCertificate{.Certificate = std::move(Certificate), .Key = std::move(Key)};
			}
			for (const std::string& Problem : Impl->Certificate->TakeForDatabases(ByDatabase, Impl->DatabaseOf))
			{
				std::cerr << "warning: a certificate given on the Settings screen is not used: " + Problem + "\n";
			}
		}
		if (!Impl->LookForCertificate)
		{
			return false;
		}
		const auto [Certificate, Key] = Impl->LookForCertificate();
		if (Certificate == Impl->Certificate->Certificate())
		{
			return false;
		}
		Impl->Certificate->Take({.Certificate = Certificate, .Key = Key});
		return true;
	}

	bool FServer::Start(const std::string& Address, int Port, std::string& ErrorText)
	{
		if (Impl->Thread.joinable())
		{
			ErrorText = "the server is already running";
			return false;
		}
		if (!Impl->Certificate && !IsLocalAddress(Address))
		{
			ErrorText = "without encrypted connections (HTTPS) the server only listens on this computer: use 127.0.0.1";
			return false;
		}
		if (!Core::Crypto::SelfTest(ErrorText))
		{
			ErrorText = "the server does not start: " + ErrorText;
			return false;
		}
		Core::Auth::MakeNobodysPassword(); // no login pays for it: every refusal takes one run of the hash, the first one too
		httplib::Server& Http = *Impl->Http;
		SetUpAnswers(Http, FEdgeSetup{.Certificate = Impl->Certificate.get(), .Answers = Impl->Answers, .Secret = Impl->Secret, .TakeUpGiven = [this]
		{ RenewCertificate(); },
		                              .TrustedProxies = Impl->TrustedProxies,
		                              .Client = Impl->Client});
		// The web client's pages, when ServeClient() named their folder (no name is no folder): files are looked for first,
		// so /api stays what it is.
		Http.set_mount_point("/", Impl->Client);
		const int Bound = TakePort(Http, Address, Port);
		if (Bound == -1)
		{
			ErrorText = "could not listen on " + Address + ((Port != 0) ? ":" + std::to_string(Port) : "") + " (is another program using that port?)";
			return false;
		}
		Impl->Port = Bound;
		// Made before the threads that use it, so that it goes only after they stopped: at the end of a program that keeps
		// its server in a static, it went first while a login still waited in it (the Wire fuzz target, under ASan).
		// untested (always so): only the order in which a program's statics go at its end changes
		Core::Auth::Slowdown().TellOfWaits(&FInside::WaitOutside);
		// untested (always so): nothing a test can do makes httplib throw when it begins to listen; ForVitalThread is tested by itself
		Impl->Thread = std::thread(Core::ForVitalThread("answering requests", [this]
		{ Impl->Http->listen_after_bind(); }));
		// untested (always so): a server that asks nobody would call nothing five seconds after it starts, and say so
		if (Impl->AskForCertificate || Impl->bLooksHourly)
		{
			Impl->Asking = std::thread(Core::ForLastingThread("asking for certificates", [this]
			{ KeepAskingForCertificates(); }, [this](std::chrono::milliseconds Rest)
			{
				std::unique_lock<std::mutex> Held(Impl->AskingLock);
				return Impl->AskingWakes.wait_for(Held, Rest, [this]() noexcept
				{ return Impl->bAsked.load(); });
			}));
		}
		return true; // it listens already: whoever connects now is answered once the thread is there
	}

	bool FServer::ServeClient(const std::string& Folder, std::string& ErrorText)
	{
		if (Impl->Thread.joinable())
		{
			ErrorText = "the pages to serve are named before the server starts";
			return false;
		}
		if (!std::ifstream(Folder + "/index.html").good())
		{
			ErrorText = "there is no index.html in " + Folder + " (build the web client first: npm run build, in the client folder)";
			return false;
		}
		Impl->Client = Folder;
		return true;
	}

	void FServer::AnswerWith(std::shared_ptr<IAnswers> Answers) noexcept
	{
		Impl->Answers = std::move(Answers);
	}

	void FServer::StandBehind(const std::string& Secret)
	{
		Impl->Secret = Secret;
	}

	void FServer::TrustProxies(std::vector<std::string> Addresses) noexcept
	{
		Impl->TrustedProxies = std::move(Addresses);
	}

	void FServer::DoHourlyWork()
	{
		TryJobInside([](std::string&)
		{
			Host::Vacuum(3600); // wizards' records that nobody needs any more
		});
		TryJobInside([](std::string&) // logins and browsers whose end has come
		{
			Core::Auth::ForgetEndedLogins();
		});
		if (!Impl->FilesWork.valid() || Impl->FilesWork.wait_for(std::chrono::seconds(0)) == std::future_status::ready) // untested (always so): it then waits for the last round
		{                                                                                                               // in a thread of its own: bringing many files over takes hours, and jobs are planned meanwhile
			Impl->FilesWork = std::async(std::launch::async, Core::ForThread("looking after the files", [this]
			{ Impl->LookAfterFiles(); }));
		}
		TryJob([this](std::string&) // a newer one, or one given on the Settings screen of another server of the database
		{ LookForNewerCertificate(); });
	}

	void FServer::LookForNewerCertificate()
	{
		if (RenewCertificate()) // untested (always so; never so): it is taken up either way, this only says so
		{
			std::cout << "the certificate was renewed; its fingerprint (SHA-256) is now:\n  " << Core::CertificateFingerprint(Impl->Certificate->Certificate()) << "\n";
		}
		// untested: once an hour, which no test waits for; NoteIfCertificateEnds is tested by itself
		for (const std::string& One : Impl->Certificate ? Impl->Certificate->Certificates() : std::vector<std::string>())
		{
			NoteIfCertificateEnds(One); // untested: as above
		}
	}

	void FServer::StartJobs(int Workers, int EverySeconds)
	{
		Impl->Jobs = std::make_unique<FJobThreads>(EverySeconds, Workers, [this]
		{ DoHourlyWork(); });
	}

	void FServer::Wait()
	{
		if (Impl->Thread.joinable())
		{
			Impl->Thread.join();
			{
				const std::scoped_lock<std::mutex> Held(Impl->AskingLock); // it is not between looking and waiting now
			}
			Impl->AskingWakes.notify_all();
			if (Impl->Asking.joinable())
			{
				Impl->Asking.join();
			}
		}
		else
		{
			while (Impl->Jobs && !Impl->bAsked)
			{                                                                // it only runs jobs
				std::this_thread::sleep_for(std::chrono::milliseconds(200)); // untested: without it this thread only spins
			}
		}
		Impl->Jobs.reset();          // a job that runs starts over when a server is there again
		if (Impl->FilesWork.valid()) // untested (always so): there is a round to wait for
		{
			Impl->FilesWork.wait(); // untested: the file it is at is brought over whole
		}
	}

	void FServer::RequestStop() noexcept
	{
		Impl->bAsked = true;
		Impl->Http->stop();
	}

	void FServer::Stop()
	{
		RequestStop();
		Wait();
	}

} // namespace Strata::Server
