// The remote interface: JSON over HTTP. See Strata/Server.h for the requests.
//
// Everything a client sends is checked against the models before it reaches
// them: names are looked up, never added, and each value is converted to the
// type its field or method argument has. The parts are in the Server*.cpp files beside this one.
#include "server/HttpLibrary.h"

#include "basics/Crypto.h"
#include "basics/Text.h"
#include "live/Presence.h"
#include "login/LoginSlowdown.h"
#include "login/Passwords.h"
#include "login/Sessions.h"
#include "mounting/Runtime.h"
#include "server/Certificate.h"
#include "server/Gate.h"
#include "server/HttpEdge.h"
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

#include <atomic>
#include <condition_variable>
#include <fstream>
#include <functional>
#include <memory>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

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
		return std::string();
	}

	std::vector<std::string> Paths()
	{
		std::vector<std::string> Out{"/api"};
		for (const auto& [First, Rest] : KnownPaths())
		{
			for (const std::string& More : Rest)
			{
				Out.push_back("/api/" + First + More);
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

	// The answer to one request, or what went wrong with it thrown.
	static FReply AnswerSignedIn(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In,
	                             const std::vector<std::string>& Parts, std::optional<FInside>& Inside)
	{
		const bool bApps = Parts.size() > 2 && Parts[1] == "apps";
		if (bApps)
		{ // it goes in by itself, and then waits until nobody is inside
			Inside.reset();
		}
		const bool bFiles = Parts.size() > 1 && Parts[1] == "files" && (Method == "GET" || Method == "POST");
		const bool bCertificate = Parts.size() > 1 && Parts.size() < 4 && Parts[1] == "certificate";
		FReply Out = bApps ? ChangeApps(Who, Method, Parts, Body) : bFiles     ? AnswerFiles(Who, Method == "POST", Parts, Body, In)
		                                                        : bCertificate ? AnswerCertificate(Who, Method, Path, Body, In)
		                                                                       : Route(Who, Method, Path, Body);
		// untested (always so; never so): whoever is inside goes out and in again; outside, only the cookie is made
		if (bApps)
		{
			Inside.emplace(); // untested: see above
		}
		Session::Renew(Out, Who, In);
		return Out;
	}

	// The answer to one request, or what went wrong with it thrown.
	static FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In)
	{
		if (Path.rfind(FilesPath, 0) != 0 && Core::NestedDeeperThan(Body, Core::DeepestJson))
		{ // the functions that read a request call themselves once per level (values inside commands inside values)
			return Problem(400, "the request body is nested more than " + std::to_string(Core::DeepestJson) + " deep");
		}
		// Every request is somebody's. Only the session routes can be reached without
		// being logged in, and a user who must choose a new password reaches nothing else.
		const std::vector<std::string> Parts = SplitPath(Path);
		Core::Auth::Slowdown().TellOfWaits(&FInside::WaitOutside);
		std::optional<FInside> Inside(std::in_place);
		if (Parts.size() >= 2 && Parts[0] == "api" && Parts[1] == "session")
		{
			return Session::Route(Method, Parts, Body, In);
		}
		if (std::optional<FReply> AppReply = AnswerPublicAppRoute(Method, Path, Body, In))
		{
			return *AppReply;
		}
		if (!Parts.empty() && Parts[0] == "open")
		{
			return AnswerOpenPage(Method, Parts, Body);
		}
		if (Parts.empty() || Parts[0] != "api")
		{
			return Problem(404, "nothing lives here; the interface is under /api");
		}
		if (Parts.size() == 2 && Parts[1] == "mcp")
		{ // an agent's key is good here and nowhere else, and nothing else is good here
			return AnswerAgent(Method, Body, In);
		}
		const bool bOnlyLooks = Parts.size() == 2 && Parts[1] == "live"; // a screen left open: its login ends as if it were closed
		std::optional<Live::FTurns::FTurn> Turn;
		if (bOnlyLooks && !Turn.emplace(Live::Looks()).IsMine())
		{
			return Reply(FJson{{"later", true}, {"wait", Live::FPace::Soonest}});
		}
		const Core::Auth::FWho Who = Session::Identify(In, !bOnlyLooks && !Session::IsAskedByItself(In));
		if (std::optional<FReply> Refused = Session::RefusedBeforeAnything(Who, In))
		{
			return std::move(*Refused);
		}
		if (std::optional<FReply> AppReply = AnswerUserAppRoute(Who, Method, Path, Body, In))
		{
			Session::Renew(*AppReply, Who, In);
			return *AppReply;
		}
		return AnswerSignedIn(Who, Method, Path, Body, In, Parts, Inside);
	}

	FReply Handle(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In)
	{
		return AnswerOrProblem(Method + " " + Path, [&]
		{ return Answer(Method, Path, Body, In); });
	}

	// How long after the start a certificate is first asked for: the server answers the certificate authority by then.
	constexpr std::chrono::seconds AskFirstAfter{5};

	struct FServer::FImpl
	{
		std::unique_ptr<Core::FServedCertificate> Certificate; // what connections are encrypted with; none: they are not
		std::function<std::pair<std::string, std::string>()> LookForCertificate;
		std::function<std::vector<std::tuple<std::string, std::string, std::string>>()> LookForDatabaseCertificates;
		std::function<std::string(const std::string&)> DatabaseOf;
		std::unique_ptr<httplib::Server> Http = std::make_unique<httplib::Server>(); // after the certificate: it goes first
		std::thread Thread;
		int Port = 0;
		std::unique_ptr<FJobThreads> Jobs; // once StartJobs() was called
		std::atomic<bool> bAsked{false};   // asked to stop
		std::string Client;                // the folder of pages ServeClient() was given
		std::shared_ptr<IAnswers> Answers = AnswersOfThisServer();
		std::string Secret;                      // of the front door it stands behind; empty: none
		std::vector<std::string> TrustedProxies; // that may say who a request came from
		std::function<bool()> AskForCertificate; // none: certificates are not asked for
		std::thread Asking;
		bool bLooksHourly = false; // LookForCertificatesHourly()
		std::mutex AskingLock;
		std::condition_variable AskingWakes;
	};

	FServer::FServer()
		: Impl(std::make_unique<FImpl>())
	{
	}

	FServer::~FServer()
	{
		Stop();
	}

	int FServer::Port() const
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
			Served->Take({Certificate, Key});
		}
		catch (const FError& Exception)
		{
			ErrorText = std::string("connections cannot be encrypted: ") + Exception.what();
			return false;
		}
		Impl->Http = std::make_unique<httplib::SSLServer>([&](httplib::tls::ctx_t Context)
		{
			Served->ServeWith(Context);
			return true;
		});
		Impl->Certificate = std::move(Served); // the server before this one is gone, and with it what used the old one
		return true;
	}

	void FServer::RenewCertificateFrom(std::function<std::pair<std::string, std::string>()> Look)
	{
		Impl->LookForCertificate = std::move(Look);
	}

	void FServer::RenewDatabaseCertificatesFrom(std::function<std::vector<std::tuple<std::string, std::string, std::string>>()> Look,
	                                            std::function<std::string(const std::string&)> DatabaseOf)
	{
		Impl->LookForDatabaseCertificates = std::move(Look);
		Impl->DatabaseOf = std::move(DatabaseOf);
	}

	void FServer::AskForCertificatesWith(std::function<bool()> Ask)
	{
		Impl->AskForCertificate = std::move(Ask);
	}

	void FServer::LookForCertificatesHourly()
	{
		Impl->bLooksHourly = true;
	}

	// Asks for a certificate, or only looks for a newer one, until the server stops: soon after the start, then once an hour.
	void FServer::KeepAskingForCertificates()
	{
		std::unique_lock<std::mutex> Held(Impl->AskingLock);
		for (std::chrono::seconds Wait = AskFirstAfter; !Impl->AskingWakes.wait_for(Held, Wait, [this]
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
				else if (Impl->AskForCertificate() && RenewCertificate()) // untested (always so): both say the same once the database holds the new one
				{
					std::printf("the certificate given out is in use; its fingerprint (SHA-256) is\n  %s\n", Core::CertificateFingerprint(Impl->Certificate->Certificate()).c_str());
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
				ByDatabase[Database] = Core::FCertificate{std::move(Certificate), std::move(Key)};
			}
			for (const std::string& Problem : Impl->Certificate->TakeForDatabases(ByDatabase, Impl->DatabaseOf))
			{
				std::fprintf(stderr, "warning: a certificate given on the Settings screen is not used: %s\n", Problem.c_str());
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
		Impl->Certificate->Take({Certificate, Key});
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
		SetUpAnswers(Http, FEdgeSetup{Impl->Certificate.get(), Impl->Answers, Impl->Secret, [this]
		{ RenewCertificate(); }, Impl->TrustedProxies});
		if (Impl->Certificate && !Core::IsOwnCertificate(Impl->Certificate->Certificate()))
		{ // from now on browsers ask for this name encrypted only. Not with Strata's own certificate: one who has not
			// trusted it yet could then not reach the server at all.
			Http.set_default_headers({{"Strict-Transport-Security", "max-age=31536000"}});
		}
		// The web client's pages, when ServeClient() named their folder (no name is no folder): files are looked for first,
		// so /api stays what it is.
		Http.set_mount_point("/", Impl->Client);
		const int Bound = Port ? (Http.bind_to_port(Address, Port) ? Port : -1) : Http.bind_to_any_port(Address);
		if (Bound == -1)
		{
			ErrorText = "could not listen on " + Address + (Port ? ":" + std::to_string(Port) : "") + " (is another program using that port?)";
			return false;
		}
		Impl->Port = Bound;
		// Made before the threads that use it, so that it goes only after they stopped: at the end of a program that keeps
		// its server in a static, it went first while a login still waited in it (the Wire fuzz target, under ASan).
		// untested (always so): only the order in which a program's statics go at its end changes
		Core::Auth::Slowdown().TellOfWaits(&FInside::WaitOutside);
		Impl->Thread = std::thread([this]
		{ Impl->Http->listen_after_bind(); });
		// untested (always so): a server that asks nobody would call nothing five seconds after it starts, and say so
		if (Impl->AskForCertificate || Impl->bLooksHourly)
		{
			Impl->Asking = std::thread([this]
			{ KeepAskingForCertificates(); });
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

	void FServer::AnswerWith(std::shared_ptr<IAnswers> Answers)
	{
		Impl->Answers = std::move(Answers);
	}

	void FServer::StandBehind(const std::string& Secret)
	{
		Impl->Secret = Secret;
	}

	void FServer::TrustProxies(std::vector<std::string> Addresses)
	{
		Impl->TrustedProxies = std::move(Addresses);
	}

	void FServer::DoHourlyWork()
	{
		TryJob([](std::string&)
		{
			const FInside Inside;
			Host::Vacuum(3600); // wizards' records that nobody needs any more
		});
		TryJob([](std::string&) // logins and browsers whose end has come
		{
			const FInside Inside;
			Core::Auth::ForgetEndedLogins();
		});
		TryJob([this](std::string&) // a newer one, or one given on the Settings screen of another server of the database
		{ LookForNewerCertificate(); });
	}

	void FServer::LookForNewerCertificate()
	{
		if (RenewCertificate()) // untested (always so; never so): it is taken up either way, this only says so
		{
			std::printf("the certificate was renewed; its fingerprint (SHA-256) is now:\n  %s\n", Core::CertificateFingerprint(Impl->Certificate->Certificate()).c_str());
		}
		// untested: once an hour, which no test waits for; NoteIfCertificateEnds is tested by itself
		if (Impl->Certificate)
		{
			NoteIfCertificateEnds(Impl->Certificate->Certificate()); // untested: as above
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
				const std::lock_guard<std::mutex> Held(Impl->AskingLock); // it is not between looking and waiting now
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
		Impl->Jobs.reset(); // a job that runs starts over when a server is there again
	}

	void FServer::RequestStop()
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
