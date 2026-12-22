// strata serve: opens the database with its apps, and answers requests and runs background jobs until it is stopped.
#include "commands/Commands.h"

#include "basics/Crypto.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "databases/DatabaseServers.h"
#include "login/Passwords.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "server/AcmeRenewal.h"
#include "storage/PostgresDatabases.h"
#include "server/MonitorReport.h"
#include "server/RedisBridge.h"
#include "server/CrashSending.h"
#include "crashes/CrashCatcher.h"
#include "server/BucketStore.h"
#include "server/Certificate.h"
#include "server/ServerCertificate.h"
#include "server/ServerInput.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <format>
#include <csignal>
#include <iostream>
#include <string>
#include <thread>

namespace Strata::Commands
{

	namespace
	{

		std::atomic<Server::FServer*> GServer{nullptr};
		void OnStopSignal(int) noexcept
		{
			if (Server::FServer* const Server = GServer)
			{
				Server->RequestStop();
			}
		}

		// A database whose server was set up without a language knows capitals of A to Z only: searches that ignore them miss
		// the rest, without a word (problem 384). Said, never refused.
		void SayIfCapitalsAreAtoZOnly(const std::string& Storage)
		{
			try
			{
				if (!Core::KnowsUnicodeCapitals(Storage))
				{
					std::cerr << "warning: this database knows capitals of A to Z only, so searches that ignore capitals miss letters such as "
								 "\u00c9 and \u00dc; make it with a language, or on PostgreSQL 17 and later with LOCALE_PROVIDER builtin "
								 "BUILTIN_LOCALE 'C.UTF-8'\n";
				}
			}
			catch (const FError&) // untested: it was opened a moment ago
			{
			}
		}

		// Opens the database, and installs and upgrades what was asked for. Gives 0, or what the command ends with.
		int OpenToServe(const Server::FServerSettings& Options)
		{
			std::string ErrorText;
			const std::string Folder = Options.AppsFolders.empty() ? "" : Options.AppsFolders.front();
			// The storage settings may hold a password: they are never printed.
			if (!Host::Open(Options.Storage, ErrorText))
			{
				std::vector<Host::FAppProblem> Problems;
				std::string Why;
				if (Host::CheckApps(Options.Storage, Problems, Why) && !SayProblems(Problems, Folder))
				{
					std::cerr << "THE SERVER DOES NOT START.\n";
					return 1;
				}
				std::cerr << "could not open the database: " << ErrorText << "\n";
				return 1;
			}
			if (!Options.Install.empty() && !Host::Install(Options.Install, ErrorText))
			{
				std::cerr << "install failed: " << ErrorText << "\n";
				return 1;
			}
			if (!Options.Upgrade.empty() && !Host::Upgrade(Options.Upgrade, ErrorText))
			{
				std::cerr << "upgrade failed: " << ErrorText << "\n";
				return 1;
			}
			std::vector<Host::FAppProblem> Problems;
			if (Host::CheckApps("", Problems, ErrorText)) // the database in use
			{
				SayProblems(Problems, Folder); // it is open, so what is left are warnings and notes
			}
			SayIfCapitalsAreAtoZOnly(Options.Storage);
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
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const Strata::FEnv Env(Handle.get());
				if (Env.Ref("base.user_admin").Get("must_change_password").AsBool())
				{
					std::cout << "  the first login is admin with the password admin" << (Options.IsLocal() ? "" : ", on this computer only") << "; a new password is asked for at once\n";
				}
			}
			std::cout << "  files are kept in " << (Options.Bucket.Address.empty() ? Options.Files : "the bucket " + Options.Bucket.Bucket + " at " + Options.Bucket.Address) << ": a backup of the database needs a copy of them too\n";
			std::cout << "  press Ctrl+C to stop" << std::endl;
		}

		// Where files and the key of the secrets are kept, for as long as the server runs.
		struct FFilesFolder
		{
			explicit FFilesFolder(Server::FServerSettings& Options)
			{
				Options.Files = Options.Files.empty() ? "strata-files" : Options.Files;
				Core::SetFileStore(Core::OpenFolderStore(Options.Files));
				Core::SetSecretsFolder(Options.Secrets.empty() ? Core::OwnCertificateFolder() : Options.Secrets);
			}
			~FFilesFolder()
			{
				Core::SetFileStore(nullptr);
			}
			FFilesFolder(const FFilesFolder&) = delete;
			FFilesFolder& operator=(const FFilesFolder&) = delete;
		};

	} // namespace

	bool EncryptServer(Server::FServer& Server, Server::FServerSettings& Options, std::string& ErrorText)
	{
		const bool bOwn = Options.Certificate.empty();
		const auto Look = [bOne = Options.DatabaseFilter.empty(), bOwn, Extra = Options.Names, Certificate = Options.Certificate, Key = Options.Key]
		{
			if (std::optional<Core::FCertificate> Given = bOne ? GivenOnScreen() : std::nullopt)
			{
				return *Given;
			}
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
			if (const int Days = Core::CertificateDaysLeft(Pair.Certificate); Days < Core::RenewDays)
			{
				std::cerr << "warning: the certificate " << (Options.Certificate.empty() ? std::string("given on the Settings screen") : "in " + Options.Certificate) << (Days < 0 ? " has ended: browsers refuse it" : " ends in " + std::to_string(Days) + " days") << "\n";
			}
		}
		Server.RenewCertificateFrom([Look]
		{
			const Core::FCertificate Found = Look();
			return std::pair(Found.Certificate, Found.Key);
		});
		return true;
	}

	void WaitForStop(Server::FServer& Server)
	{
		GServer = &Server;
		std::signal(SIGINT, OnStopSignal);
		std::signal(SIGTERM, OnStopSignal);
		Server.Wait();
		GServer = nullptr;
	}

	// A server behind a front door reads the door's secret from its input, and stops when that is closed: the door is gone.
	static bool StandBehindDoor(Server::FServer& Server, std::string& Secret)
	{
		if (!std::getline(std::cin, Secret) || Secret.empty())
		{
			std::cerr << Server::BehindFrontDoor << " is for the front door of many databases, which starts this itself\n";
			return false;
		}
		Server.StandBehind(Secret);
		std::thread([]
		{
			std::string Ignored;
			while (std::getline(std::cin, Ignored))
			{
			}
			for (;;)
			{ // it may not run yet
				OnStopSignal(0);
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			}
		}).detach();
		return true;
	}

	// Whether the key of the secrets has a folder to be kept in. Without one it would go with the process, and with it every
	// password kept in the database (282); records in memory go with the process anyway.
	static bool HasKeyFolder(const Server::FServerSettings& Options)
	{
		if (Options.Secrets.empty() && Core::OwnCertificateFolder().empty())
		{ // untested: only a server with a database and no home folder comes here, and the tests start none such
			std::cerr << "there is no folder for the key of the secrets, as there is no home folder: name one with --secrets <folder> or secrets_dir in strata.conf\n";
			return false;
		}
		return true;
	}

	// The database is known now: its files are kept apart from those of others in the same folder. False when they cannot be.
	static bool KeepsFilesApart(const Server::FServerSettings& Options)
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
	static void WriteWhatWasSaid(const Server::FJson& Said)
	{
		const Host::FEnvPtr Handle = Host::NewEnv();
		const Strata::FEnv Env(Handle.get());
		if (Said.value("silent", false))
		{ // a copy of a silent copy stays one, whatever is said
			Env.SetSetting("database_silent", true);
		}
		if (!Said.contains("login"))
		{ // a copy or a restore: its people are those it had
			Env.Commit();
			return;
		}
		const std::string Login = Said.value("login", "");
		if (Core::Trimmed(Login).empty())
		{ // untested: the manager refuses it before (ManagerTests); here so that no new database keeps admin/admin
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

	int PrepareDatabase(const FArguments& Args)
	{
		std::vector<std::string> Left;
		Server::FServerSettings Options = ReadSettings(Args, Left);
		TakeAppsFolder(Left, Options);
		if (!Left.empty() || Options.AppsFolders.empty() || !Options.Storage.starts_with("postgres"))
		{
			return Usage();
		}
		MountAll(Options);
		if (!HasKeyFolder(Options))
		{
			return 1;
		}
		const FFilesFolder Files(Options);
		if (OpenToServe(Options) != 0 || !KeepsFilesApart(Options))
		{
			return 1;
		}
		std::string Line, ErrorText;
		std::getline(std::cin, Line);
		WriteWhatWasSaid(Server::ParseBody(Line));
		return Host::Close(ErrorText) ? 0 : 1;
	}

	// Crashes of earlier starts become notices for whoever runs the server, and go where sentry_dsn says; from now on a crash
	// of this start is caught too. None where nothing is kept on this computer's disk.
	static std::unique_ptr<Server::FCrashSender> CatchCrashes(const Server::FServerSettings& Options)
	{
		if (Options.Files.empty())
		{
			return nullptr;
		}
		const std::filesystem::path Folder = Core::PathFrom(Options.Files);
		for (const Crashes::FCrashReport& Ended : Crashes::TakeEndedCrashes(Folder))
		{
			const std::string When = std::format("{:%F %T} UTC", std::chrono::sys_seconds(std::chrono::seconds(Ended.When)));
			Host::NoteForOperator("crash", Ended.Id, FLocText::Format(NSLOCTEXT("Server", "NoticeCrashed", "Strata ended unexpectedly at {0}: {1}. {2} The report is kept as {3} in the crashes folder of the files."), When, Ended.Type, Ended.Message, "report-" + Ended.Id + ".json"));
		}
		Crashes::CatchCrashesInto(Folder, STRATA_RELEASE);
		return std::make_unique<Server::FCrashSender>(Options.Sentry, Folder);
	}

	// Answers requests and runs jobs on the database that is open. Gives what the command ends with.
	// Says where this server tells others how it goes: the other servers of its database, and the monitor hub.
	static void SayWhoIsTold(const Server::FServerSettings& Options, bool bThroughRedis)
	{
		if (bThroughRedis)
		{
			std::cout << "The servers of this database tell each other through Redis at " << Network::ReadRedisAddress(Options.Redis.Address).Host << "\n";
		}
		if (Options.Monitor.IsOn())
		{
			std::cout << "Reports go to the monitor hub at " << Server::SplitMonitorAddress(Options.Monitor.Address).Origin << " every 10 seconds\n";
		}
	}

	static int AnswerUntilStopped(Server::FServerSettings& Options)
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
		const std::unique_ptr<Server::FCrashSender> Crashed = CatchCrashes(Options);
		// The front door sends no report: each database's server does, as <name>.<database>.
		const Server::FMonitorSender Reports(Server::WithDatabase(Options.Monitor, Options.bBehind ? Options.DatabaseName : ""), Options.Files, Server::ReadMonitorFacts);
		const std::unique_ptr<Server::FRedisBridge> Others = Server::BridgeThroughRedis(Options.Redis, Options.DatabaseName.empty() ? "strata" : Options.DatabaseName);
		SayWhoIsTold(Options, Others != nullptr);
		if (Options.bBehind)
		{
			std::cout << Databases::ReadyLineFor(DoorSecret, Server.Port()) << std::endl;
		}
		else if (!Options.bAnswers)
		{
			std::cout << "Strata runs background jobs, " << Options.Jobs << " at the same time, and answers nobody\n  press Ctrl+C to stop" << std::endl;
		}
		else
		{
			SayWhatIsServed(Options, Server.Port());
		}
		WaitForStop(Server);
		Crashes::StopCatchingCrashes();
		std::cout << "stopped\n";
		return 0;
	}

	int Serve(const FArguments& Args)
	{
		std::vector<std::string> Left;
		Server::FServerSettings Options = ReadSettings(Args, Left);
		TakeAppsFolder(Left, Options);
		if (!Left.empty() || Options.AppsFolders.empty())
		{
			return Usage();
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
		Server::LimitRequestTime(Options.RequestSeconds);
		if (Options.MemoryMb)
		{
			Core::GMemoryLimit = static_cast<size_t>(Options.MemoryMb) * 1024 * 1024;
		}
		MountAll(Options);
		if (!HasKeyFolder(Options))
		{
			return 1;
		}
		const FFilesFolder Files(Options);
		if (const int Wrong = OpenToServe(Options))
		{
			return Wrong;
		}
		if (!KeepsFilesApart(Options))
		{
			return 1; // untested: a folder that cannot be written to
		}
		return AnswerUntilStopped(Options);
	}

} // namespace Strata::Commands
