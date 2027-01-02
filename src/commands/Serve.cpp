// strata serve: opens the database with its apps, and answers requests and runs background jobs until it is stopped.
#include "commands/Commands.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "basics/MemoryLimits.h"
#include "basics/WorkMeasure.h"
#include "crashes/CrashReport.h"
#include "server/ServerReply.h"
#include "server/ServerSettings.h"
#include "wire/RedisTalk.h"

#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "access/PublicDemo.h"
#include "basics/Crypto.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"
#include "basics/Version.h"
#include "crashes/CrashCatcher.h"
#include "databases/DatabaseServers.h"
#include "jobs/Jobs.h"
#include "login/FirstLogin.h"
#include "login/Passwords.h"
#include "login/TwoFactor.h"
#include "mounting/AppsTurn.h"
#include "mounting/DatabaseCapitals.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "server/AcmeRenewal.h"
#include "server/BucketStore.h"
#include "server/Certificate.h"
#include "server/CrashSending.h"
#include "server/MonitorReport.h"
#include "server/PublicDemo.h"
#include "server/RedisBridge.h"
#include "server/ServerCertificate.h"
#include "server/ServerInput.h"
#include "storage/PostgresReach.h"
#include "storage/Store.h"
#include <base/models/ir_job.h>
#include <base/models/ir_secret.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#endif

namespace Strata::Commands
{

	namespace
	{

		// Whether the process was asked to stop. Whoever asks may still run when the server is gone, as a second Ctrl+C or the
		// thread that saw the front door go: they set this and never touch the server (ROADMAP 839).
		std::atomic<bool> GStopAsked{false};
		void OnStopSignal(int /*unused*/) noexcept
		{
			GStopAsked = true;
		}

		void StopAtSignal(int Signal)
		{
			if (std::signal(Signal, OnStopSignal) == SIG_ERR)
			{ // untested: no system refuses the two it is called with
				std::cerr << "warning: signal " << Signal << " cannot be listened to, and will not end the server in good order\n";
			}
		}

#ifdef _WIN32
		// Windows ends a program whose window is closed, or whose computer shuts down, as soon as this returns, and some seconds
		// later whatever it does: so it stays, and the program ends by itself meanwhile (867). Whoever logs off ends what they
		// started, but no service, which is told of it as well.
		// untested (always so): a test has no window of its own to close; tried by hand
		BOOL WINAPI OnWindowClosed(DWORD What) noexcept
		{
			DWORD Session = 0;
			const bool bService = ProcessIdToSessionId(GetCurrentProcessId(), &Session) != 0 && Session == 0;
			if (What != CTRL_CLOSE_EVENT && What != CTRL_SHUTDOWN_EVENT && (What != CTRL_LOGOFF_EVENT || bService))
			{
				return FALSE; // Ctrl+C is a signal
			}
			GStopAsked = true;
			Sleep(INFINITE);
			return TRUE;
		}
#endif

		// Installs or upgrades what the command line asks for. Another server started at the same moment may have changed the
		// apps between the opening and this one's turn: what it did is then taken up first, as often as one did.
		bool ChangeAfterOthers(const std::function<bool(std::string&)>& Change, std::string& ErrorText)
		{
			while (!Change(ErrorText))
			{
				std::string Why;
				if (!Core::LookAtStoredApps().bOther || !Host::FollowStoredApps(Why))
				{
					return false;
				}
			}
			return true;
		}

		// What a server looks after in the secrets of its database as it starts (476, 606): that its key is the one of the other
		// servers, and that nothing sealed since a later version is left as it was. It starts whatever comes of it.
		void LookAfterSecrets()
		{
			try
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const Strata::FEnv Env(Handle.get());
				const bool bOurs = Strata::Cast<FIrSecret>(Env["ir.secret"]).CheckKey();
				Env.Commit();
				if (bOurs) // with another key than the other servers' it would take the phones' codes from them
				{
					Core::Auth::TwoFactor::SealOldSeeds();
				}
			}
			catch (const std::exception& Problem) // untested: a folder of secrets that cannot be written to, or the database gone since it was opened
			{
				std::cerr << "strata: the secrets of the database could not be looked after: " << Core::ForLog(Problem) << "\n"; // untested: as above
			}
		}

		// Opens the database, and installs and upgrades what was asked for. Gives 0, or what the command ends with.
		int OpenToServe(const Server::FServerSettings& Options)
		{
			std::string ErrorText;
			// The storage settings may hold a password: they are never printed.
			if (!Host::Open(Options.Storage, ErrorText))
			{
				std::vector<Host::FAppProblem> Problems;
				std::string Why;
				if (Host::CheckApps(Options.Storage, Problems, Why) && !SayProblems(Problems, Options))
				{
					std::cerr << "THE SERVER DOES NOT START.\n";
					return 1;
				}
				std::cerr << "could not open the database: " << ErrorText << "\n";
				return 1;
			}
			const auto Install = [&](std::string& Why)
			{ return Host::Install(Options.Install, Why); };
			const auto Upgrade = [&](std::string& Why)
			{ return Host::Upgrade(Options.Upgrade, Why); };
			if (!Options.Install.empty() && !ChangeAfterOthers(Install, ErrorText))
			{
				std::cerr << "install failed: " << ErrorText << "\n";
				return 1;
			}
			if (!Options.Upgrade.empty() && !ChangeAfterOthers(Upgrade, ErrorText))
			{
				std::cerr << "upgrade failed: " << ErrorText << "\n";
				return 1;
			}
			std::vector<Host::FAppProblem> Problems;
			if (Host::CheckApps("", Problems, ErrorText)) // the database in use
			{
				SayProblems(Problems, Options); // it is open, so what is left are warnings and notes
			}
			LookAfterSecrets();
			Core::SayIfCapitalsAreAtoZOnly(Core::TheRuntime().OwningDatabase().Connections.LiveSchema());
			return 0;
		}

		// The certificate a Settings administrator gave on the Settings screen, kept in the database; none when there is
		// none, or this server cannot open its key (another key file than the server that kept it): said once.
		std::optional<Core::FCertificate> GivenOnScreen()
		{
			try
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				return Server::StoredCertificate(Strata::FEnv(Handle.get()));
			}
			catch (const FError& Problem)
			{
				static std::atomic<bool> bSaid{false};
				if (!bSaid.exchange(true))
				{
					std::cerr << "warning: the certificate given on the Settings screen is not used: " << Problem.what() << "\n";
				}
				return std::nullopt;
			}
		}

		void SayIfItEnds(const std::string& Certificate, const std::string& Which)
		{
			if (const int Days = Core::CertificateDaysLeft(Certificate); Days < Core::RenewDays)
			{
				std::cerr << "warning: the certificate " << Which << (Days < 0 ? " has ended: browsers refuse it" : " ends in " + std::to_string(Days) + " days") << "\n";
			}
		}

		// What a person has to know of a server that has just started.
		void SayWhatIsServed(const Server::FServerSettings& Options, int Port)
		{
			const std::string Place = Options.Address == "0.0.0.0" || Options.Address == "::" || !Options.Certificate.empty() ? Options.ShownName : Options.Address;
			const std::string Where = (Options.bEncrypt ? "https://" : "http://") + Place + ":" + std::to_string(Port);
			std::cout << "Strata is serving";
			for (const std::string& App : Host::Installed())
			{
				std::cout << " " << App;
			}
			std::cout << "\n  " << Where << "/api\n";
			if (!Options.Client.empty())
			{
				std::cout << "  " << Where << "/      the web client\n";
			}
			std::cout << "  passwords and tokens: " << Core::Crypto::LibraryVersion() << "\n";
			if (const std::string Old = Core::Crypto::OldLibraryWarning(Core::Crypto::LibraryVersion(), FDateValue::Today()); !Old.empty())
			{
				std::cerr << "warning: " << Old << "\n";
			}
			std::cout << (Options.IsLocal() ? "  only this computer can connect (--address 0.0.0.0 lets others in, encrypted)\n" : "  other computers can connect: under this computer's name or address, and those given with --name\n");
			if (const std::string Code = Core::Auth::FirstLoginCode(); !Code.empty())
			{ // here alone: whoever reads it is at this computer
				std::cout << "  the first login is admin with this code as the password: " << Code << "\n  a password is asked for at once, and nothing else can be done before; until then every start makes another code.\n"
						  << "  With several servers of this database, set the password with `strata passwd admin` instead: each has a code of its own\n";
			}
			if (Options.bPublicDemo)
			{
				std::cout << "  a public demo: whatever leads out of this database is switched off for everybody\n";
			}
			std::cout << "  files are kept in " << (Options.Bucket.Address.empty() ? Options.Files : "the bucket " + Options.Bucket.Bucket + " at " + Options.Bucket.Address) << ": a backup of the database needs a copy of them too\n";
			std::cout << "  press Ctrl+C to stop" << "\n"
					  << std::flush;
		}

		// The server of one database shows the certificate given on its Settings screen to who asks for a name that one is made
		// for, as the front door of many does (F25). Under every other name the server shows what it was started with, so
		// that an administrator of the database cannot shut out whoever runs the server.
		void ShowGivenOnScreen(Server::FServer& Server, Server::FServerSettings& Options)
		{
			const auto Given = []
			{
				std::vector<std::tuple<std::string, std::string, std::string>> Out;
				if (std::optional<Core::FCertificate> Found = GivenOnScreen())
				{
					Out.emplace_back("", std::move(Found->Certificate), std::move(Found->Key));
				}
				return Out;
			};
			for (const auto& [Database, Certificate, Key] : Given())
			{
				SayIfItEnds(Certificate, "given on the Settings screen");
				const std::vector<std::string> Names = Core::NamesOfCertificate(Certificate);
				Options.ShownName = Names.empty() ? Options.ShownName : Names.front();
			}
			Server.RenewDatabaseCertificatesFrom(Given, [](const std::string&) noexcept
			{ return std::string(); }); // every name opens the one database there is
			Server.RenewCertificate();
		}
	} // namespace

	bool EncryptServer(Server::FServer& Server, Server::FServerSettings& Options, std::string& ErrorText)
	{
		const bool bOwn = Options.Certificate.empty();
		const auto Look = [bOwn, Extra = Options.Names, Certificate = Options.Certificate, Key = Options.Key]
		{
			std::vector<std::string> Names = Core::NamesOfThisComputer();
			Names.insert(Names.end(), Extra.begin(), Extra.end());
			return bOwn ? Core::OwnCertificate(Core::OwnCertificateFolder(), Names) : Core::ReadCertificate(Certificate, Key);
		};
		const Core::FCertificate Pair = Look();
		if (!Server.Encrypt(Pair.Certificate, Pair.Key, ErrorText))
		{
			return false;
		}
		if (Core::IsOwnCertificate(Pair.Certificate))
		{
			std::cout << "Connections are encrypted with Strata's own certificate. A browser asks once whether to trust it;\n"
						 "compare what it shows with this fingerprint (SHA-256) first:\n  "
					  << Core::CertificateFingerprint(Pair.Certificate) << "\n";
		}
		else
		{
			const std::vector<std::string> Names = Core::NamesOfCertificate(Pair.Certificate);
			Options.ShownName = Names.empty() ? Options.ShownName : Names.front();
			SayIfItEnds(Pair.Certificate, "in " + Options.Certificate);
		}
		Server.RenewCertificateFrom([Find = Look]
		{
			const Core::FCertificate Found = Find();
			return std::pair(Found.Certificate, Found.Key);
		});
		if (Options.DatabaseFilter.empty())
		{
			ShowGivenOnScreen(Server, Options);
		}
		return true;
	}

	void WaitForStop(Server::FServer& Server)
	{
		StopAtSignal(SIGINT);
		StopAtSignal(SIGTERM);
#ifdef _WIN32
		if (SetConsoleCtrlHandler(OnWindowClosed, TRUE) == 0)
		{ // untested: no system refuses it
			std::cerr << "warning: the server will not hear that its window is closed, and will not end in good order then\n";
		}
#endif
		// It ends before this function does, so the server is there as long as it is told anything. Told more than once: a
		// server that does not run yet does not hear the first.
		const std::jthread Telling([&Server](const std::stop_token& Over)
		{
			while (!Over.stop_requested())
			{
				if (GStopAsked)
				{
					Server.RequestStop();
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(100)); // untested: without it this thread only spins
			}
		});
		Server.Wait();
	}

	namespace
	{
		// A server behind a front door reads the door's secret from its input, then how much memory it may hold whenever that
		// changes, and stops when its input is closed: the door is gone.
		bool StandBehindDoor(Server::FServer& Server, std::string& Secret)
		{
			if (!std::getline(std::cin, Secret) || Secret.empty())
			{
				std::cerr << Server::BehindFrontDoor << " is for the front door of many databases, which starts this itself\n";
				return false;
			}
			Server.StandBehind(Secret);
			std::thread([]
			{
				for (std::string Line; std::getline(std::cin, Line);)
				{
					if (const std::optional<int> Megabytes = Databases::MemoryIn(Line))
					{
						Core::ChangeWholeMemory(NumberAs<size_t>(*Megabytes) * 1024 * 1024);
					}
				}
				GStopAsked = true;
			}).detach();
			return true;
		}

		// The database is known now: its files are kept apart from those of others in the same folder. False when they cannot be.
		bool KeepsFilesApart(const Server::FServerSettings& Options)
		{
			try
			{
				Core::SetFileStore(Options.Bucket.Address.empty() ? Core::OpenDatabaseFiles(Options.Files) : Server::OpenDatabaseBucket(Options.Bucket, Options.Files));
				return true;
			}
			catch (const std::exception& Problem)
			{                                                                                  // untested: a folder that cannot be written to
				std::cerr << "the place for files cannot be used: " << Problem.what() << "\n"; // untested: as above
				return false;                                                                  // untested: as above
			}
		}

		// Writes into the database that is open what the manager said of it. Throws when it cannot be.
		void WriteWhatWasSaid(const Server::FJson& Said)
		{
			const Host::FEnvPtr Handle = Host::NewEnv();
			const Strata::FEnv Env(Handle.get());
			if (Said.value("silent", false))
			{ // a copy of a silent copy stays one, whatever is said
				Env.SetSetting("database_silent", true);
			}
			if (!Said.contains("login"))
			{ // a copy or a restore: its people are those it had, and what waited in the other is not done a second time
				// review: this comes after the copy was opened and its apps upgraded: that nothing is sent or run before, and what a stop just before leaves
				Strata::Cast<FIrJob>(Env["ir.job"]).SettleCopy();
				Env.Commit();
				return;
			}
			const std::string Login = Said.value("login", "");
			if (Core::Trimmed(Login).empty())
			{ // the manager refuses it before; here so that no new database is left with an administrator nobody chose
				throw FError("the first administrator needs a login");
			}
			Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"login", Login}}));
			Env.Commit();
			std::string ErrorText;
			if (!Core::Auth::SetPassword(Login, Said.value("password", ""), ErrorText))
			{
				throw FError(ErrorText);
			}
		}
	} // namespace

	int PrepareDatabase(const FArguments& Args)
	{
		std::vector<std::string> Left;
		Server::FServerSettings Options = ReadSettings(Args, Left);
		TakeAppsFolder(Left, Options);
		if (!Left.empty() || Options.AppsFolders.empty() || !Options.Storage.starts_with("postgres"))
		{
			return Usage();
		}
		if (!MayLoadApps(Options))
		{
			return 1;
		}
		MountAll(Options);
		if (!HasKeyFolder(Options))
		{
			return 1;
		}
		const FOwnFolders Folders(Options);
		if (OpenToServe(Options) != 0 || !KeepsFilesApart(Options))
		{
			return 1;
		}
		std::string Line;
		std::string ErrorText;
		std::getline(std::cin, Line);
		WriteWhatWasSaid(Server::ParseBody(Line));
		return Host::Close(ErrorText) ? 0 : 1;
	}

	namespace
	{
		// What the notice of it says.
		std::string SaidOfCrash(const Crashes::FCrashReport& Ended)
		{
			const std::string When = Strata::FDatetimeValue{}.AddSeconds(static_cast<double>(std::max<int64_t>(Ended.When, 0))).ToString() + " UTC";
			const std::string File = "report-" + Ended.Id + ".json";
			if (Ended.Type == Crashes::EndedSilently)
			{
				return FLocText::Format(NSLOCTEXT("Server", "NoticeEndedSilently", "The Strata that began at {0} ended without being able to say why. It was ended from outside, the computer went down, or its memory was broken so badly that the system ended it at once. The report is kept as {1} in the crashes folder of the files."), When, File);
			}
			return FLocText::Format(NSLOCTEXT("Server", "NoticeCrashed", "Strata ended unexpectedly at {0}: {1}. {2} The report is kept as {3} in the crashes folder of the files."), When, Core::PlainText(Ended.Type, Core::EReader::Page), Core::PlainText(Ended.Message, Core::EReader::Page), File);
		}
	} // namespace

	std::vector<Crashes::FCrashReport> CatchCrashes(const Server::FServerSettings& Options)
	{
		std::vector<Crashes::FCrashReport> Out;
		if (Options.Files.empty())
		{
			Crashes::CatchCrashesIntoLog(std::string("strata@") + Core::StrataVersion);
			return Out;
		}
		const std::filesystem::path Folder = Core::PathFrom(Options.Files);
		Out = Crashes::TakeEndedCrashes(Folder);
		Crashes::CatchCrashesInto(Folder, std::string("strata@") + Core::StrataVersion);
		for (const Crashes::FCrashReport& Ended : Out)
		{
			std::cerr << "strata: a server that kept its files here ended before with " << Core::PlainText(Ended.Type, Core::EReader::Log) << ": the report is report-" << Ended.Id << ".json in " << Core::Utf8Of(Folder / "crashes") << "\n";
		}
		return Out;
	}

	namespace
	{
		// Answers requests and runs jobs on the database that is open. Gives what the command ends with.
		// Says where this server tells others how it goes: the other servers of its database, and the monitor hub.
		void SayWhoIsTold(const Server::FServerSettings& Options, bool bThroughRedis)
		{
			if (bThroughRedis)
			{
				std::cout << "The servers of this database tell each other through Redis at " << Network::ReadRedisAddress(Options.Redis.Address).Host << "\n";
			}
			if (Options.Monitor.IsOn())
			{
				std::cout << "Reports go to the monitor hub at " << Server::SplitMonitorAddress(Options.Monitor.Address).Origin << " every second\n";
			}
		}

		// That everything stands: to the front door in its own words, to a person in ours.
		void SayItAnswers(const Server::FServerSettings& Options, const std::string& DoorSecret, int Port)
		{
			if (Options.bBehind)
			{
				if (!Core::Auth::FirstLoginCode().empty())
				{ // the code itself is not said: what this server prints is in the log of all databases
					std::cout << "the administrator has no password yet, and nobody can log in as admin: `strata passwd admin -d " << Options.DatabaseName << "` sets one\n";
				}
				std::cout << Databases::ReadyLineFor(DoorSecret, Port) << "\n"
						  << std::flush;
			}
			else if (!Options.bAnswers)
			{
				std::cout << "Strata runs background jobs, " << Options.Jobs << " at the same time, and answers nobody\n  press Ctrl+C to stop" << "\n"
						  << std::flush;
			}
			else
			{
				SayWhatIsServed(Options, Port);
			}
		}

		// What the servers of the open database seal with what they tell each other through Redis (563).
		std::string KeyBetweenServers()
		{
			const Host::FEnvPtr Handle = Host::NewEnv();
			// access: a secret of the database for host code alone, which no model reaches; it stays in this process. A copy of the
			// database holds the same one, and is told apart by its fingerprint.
			Core::IStore& Store = RequirePointed(Core::Owner(Handle.get())).Store();
			return Core::Crypto::SealBytes(Store.KeptSecret("between servers"), Store.Fingerprint());
		}

		int AnswerUntilStopped(Server::FServerSettings& Options)
		{
			std::string ErrorText;
			Server::FServer Server;
			Server.TrustProxies(Options.TrustedProxies);
			if (!Options.Client.empty() && !Server.ServeClient(Options.Client, ErrorText))
			{
				std::cerr << ErrorText << "\n";
				return 1;
			}
			std::string DoorSecret;
			if (Options.bBehind && !StandBehindDoor(Server, DoorSecret))
			{
				return 1;
			}
			Server::FChallengeServer Challenges; // goes before the server: it only answers the certificate authority
			if (Options.bAnswers && Options.Acme.IsOn())
			{
				if (!Challenges.Start(Options.Address, Options.Acme, Options.Port, ErrorText))
				{
					std::cerr << ErrorText << "\n";
					return 1;
				}
				Server.AskForCertificatesWith([Place = Options.Acme]
				{ return Server::RenewByAcme(Place); });
				std::cout << "Certificates for " << Options.Acme.Names.front() << (Options.Acme.Names.size() > 1 ? " and other names" : "") << " are asked for at " << Options.Acme.Directory << ", which checks on port " << Challenges.Port() << "\n";
			}
			if (Options.bAnswers && ((Options.bEncrypt && !EncryptServer(Server, Options, ErrorText)) || !Server.Start(Options.Address, Options.Port, ErrorText)))
			{
				std::cerr << ErrorText << "\n";
				return 1;
			}
			Server.StartJobs(Options.Jobs);
			const Server::FCrashSender Crashed(Options.Sentry, Core::PathFrom(Options.Files));
			// The front door sends no report: each database's server does, as <name>.<database>.
			const Server::FMonitorSender Reports(Server::WithDatabase(Options.Monitor, Options.bBehind ? Options.DatabaseName : ""), Options.Files, Server::ReadMonitorFacts);
			const std::unique_ptr<Server::FRedisBridge> Others = Server::BridgeThroughRedis(Options.Redis, Options.DatabaseName.empty() ? "strata" : Options.DatabaseName, Options.Redis.IsOn() ? KeyBetweenServers() : "");
			SayWhoIsTold(Options, Others != nullptr);
			SayItAnswers(Options, DoorSecret, Server.Port());
			WaitForStop(Server);
			std::cout << "stopped\n";
			return 0;
		}

		// What a public demo may not leave open, before anything is loaded.
		std::vector<std::string> LeftOpenAtStart(const Server::FServerSettings& Options)
		{
			std::vector<std::string> Out = Server::LeftOpenBySettings(Options);
			if (const std::string List = AllowedListOf(Options); !FileSystem::is_regular_file(Core::PathFrom(List)))
			{
				Out.push_back("there is no list of the libraries this server may load: " + List + " is missing. `strata apps allow` writes it.");
			}
			return Out;
		}

		// What a request, a background job and all of them together may take of this computer and of PostgreSQL.
		void LimitWork(const Server::FServerSettings& Options) noexcept
		{
			Server::LimitRequestTime(Options.RequestSeconds);
			Core::Jobs::LimitWork(std::chrono::seconds(Options.JobSeconds));
			Core::GMemoryLimit = static_cast<size_t>(Options.MemoryMb) * 1024 * 1024;
			Core::LimitWholeMemory(static_cast<size_t>(Options.AllMemoryMb) * 1024 * 1024);
			Core::GWholeRequestSeconds = Options.WholeRequestSeconds;
			Core::GBatchSeconds = Options.BatchSeconds;
			Core::GMostConnections = Options.MostConnections;
		}

		// Mounts the apps and opens the database, with every crash caught from before the first code of an app runs. Crashes of earlier
		// starts become notices. Gives 0, or what the command ends with.
		// review: on Windows whoever closes the console window, logs off or shuts the computer down ends the server from outside (only
		// Ctrl+C is heard, WaitForStop), so that the next start tells of an end without a word
		int MountAndOpen(const Server::FServerSettings& Options)
		{
			const std::vector<Crashes::FCrashReport> Ended = CatchCrashes(Options);
			MountAll(Options);
			if (const int Wrong = OpenToServe(Options))
			{
				return Wrong; // there is nowhere for a notice: what ended before is in the log, and in the crashes folder
			}
			if (!Options.ReadHosts.empty())
			{
				Core::TheRuntime().OwningDatabase().Connections.ReadFrom([Text = Server::ReadingConnectionOf(Options)]
				{ return Core::MakePostgresReader(Text, ""); });
			}
			for (const Crashes::FCrashReport& One : Ended)
			{
				Host::NoteForOperator("server", One.Id, SaidOfCrash(One));
			}
			return 0;
		}
	} // namespace

	int Serve(const FArguments& Args)
	{
		std::vector<std::string> Left;
		Server::FServerSettings Options = ReadSettings(Args, Left);
		TakeAppsFolder(Left, Options);
		if (!Left.empty() || Options.AppsFolders.empty())
		{
			return Usage();
		}
		if (Options.bPublicDemo && !MayBePublicDemo(LeftOpenAtStart(Options)))
		{
			return 1;
		}
		Core::GPublicDemo = Options.bPublicDemo; // untested: a demo starts only where the program is not for the tests' own account to change
		Server::LimitDemoDisk(Options.DemoDiskMb);
		Core::SetRoomForFiles(static_cast<uint64_t>(Options.MostFilesMb) << 20U, static_cast<uint64_t>(Options.FreeDiskMb) << 20U); // the front door's too: backups are sent to it
		if (!MayStart(Options))                                                                                                     // each server behind a front door too: it reads the settings anew when it is started
		{
			return 1;
		}
		if (!Options.DatabaseFilter.empty())
		{
			return ServeMany(Args, Options);
		}
		if (!Options.Storage.starts_with("postgres"))
		{ // what people save is in PostgreSQL or nowhere: there is no way to serve without it (the owner, 2026-12-17)
			std::cerr << "no PostgreSQL database is named: say which with db_name in strata.conf, or -d <name>\n";
			return 1;
		}
		if (!Options.bBehind)
		{ // the front door has said it
			WarnOfUnsafeSettings(Options);
		}
		LimitWork(Options);
		if (!HasKeyFolder(Options))
		{
			return 1;
		}
		const FOwnFolders Folders(Options);
		if (const int Wrong = MountAndOpen(Options))
		{
			return Wrong;
		}
		if (Options.bPublicDemo && !MayBePublicDemo(Server::LeftOpenInDatabase(Options)))
		{
			return 1;
		}
		if (std::string Connection, Schema; !Options.bBehind && !Options.bPublicDemo && Core::ParsePostgres(Options.Storage, Connection, Schema))
		{
			std::ignore = MayServeAs(Options, Connection); // it says so and goes on: only a public demo ends, and that was asked above
		}
		if (!KeepsFilesApart(Options))
		{
			return 1; // untested: a folder that cannot be written to
		}
		return AnswerUntilStopped(Options);
	}

} // namespace Strata::Commands
