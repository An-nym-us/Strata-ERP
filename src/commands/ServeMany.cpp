// strata serve with dbfilter: many databases behind one front door, each with a server of its own (src/databases).
#include "commands/Commands.h"
#include "Strata/Server.h"
#include "databases/DatabaseManager.h"
#include "databases/DatabaseServers.h"
#include "databases/DatabaseWork.h"
#include "server/Certificate.h"
#include "server/ServerSettings.h"

#include "Strata/Sdk.h"
#include "basics/ChildProcess.h"
#include "basics/MemoryLimits.h"
#include "basics/Repeating.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "databases/DatabaseNames.h"
#include "databases/FrontDoor.h"
#include "server/CrashSending.h"
#include "server/ServerCertificate.h"
#include "storage/PostgresDatabases.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace Strata::Commands
{

	namespace
	{

		// Which databases there are for Strata: those of the settings' PostgreSQL user that Strata keeps records in.
		class FDatabaseFinder
		{
		public:
			explicit FDatabaseFinder(Server::FServerSettings InOptions) noexcept(std::is_nothrow_move_constructible_v<Server::FServerSettings>)
				: Options(std::move(InOptions))
			{
			}
			FDatabaseFinder(const FDatabaseFinder&) = delete;
			FDatabaseFinder& operator=(const FDatabaseFinder&) = delete;
			FDatabaseFinder(FDatabaseFinder&&) = delete;
			FDatabaseFinder& operator=(FDatabaseFinder&&) = delete;
			~FDatabaseFinder() = default;
			std::vector<std::string> Find()
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				std::vector<std::string> Out;
				for (const Core::FKeptDatabase& One : Core::ListDatabases(Server::ConnectionOf(Options, "postgres")))
				{
					// review: this choice against what the front door opens by address and what the manager lists: a database left out here is left out silently
					// untested: no test starts the program's own front door, which reads PostgreSQL's list
					if (!One.bHalfRemoved && Databases::WhyNoName(One.Name).empty() && Databases::CanBeOpened(Options.DatabaseFilter, One.Name) && IsStrata(One))
					{
						Out.push_back(One.Name);
					}
				}
				Count = Out.size(); // untested: as where it is asked for (LastCount)
				return Out;
			}
			// How many there were when they were last looked for.
			size_t LastCount() const noexcept
			{
				return Count;
			}

		private:
			// A database is looked into until it is known to be Strata's: one that is not may become so.
			bool IsStrata(const Core::FKeptDatabase& One)
			{
				bool& bKnown = Known[One.Number];
				try
				{
					bKnown = bKnown || Core::IsStrataDatabase(Server::ConnectionOf(Options, One.Name));
					return bKnown;
				}
				catch (const FError&) // untested: one that is being removed at this moment
				{
					return false; // untested: as above
				}
			}

			const Server::FServerSettings Options;
			std::mutex Mutex{};
			std::map<int64_t, bool> Known{};
			std::atomic<size_t> Count{0};
		};

		// Looks every few seconds which databases there are, until it is asked to stop, so that each has its server, for its
		// scheduled jobs as well.
		void Watch(const std::stop_token& Asked, Databases::FDatabaseServers& Servers)
		{
			Core::RepeatUntilStopped(Asked, std::chrono::seconds(5), [&]
			{
				try
				{
					Servers.Refresh();
				}
				catch (const std::exception& Problem)
				{                                                                                         // untested: PostgreSQL is away for a moment
					std::cerr << "the databases could not be looked through: " << Problem.what() << "\n"; // untested: as above
				}
			});
		}

		void SayWhatIsServed(const Server::FServerSettings& Options, const std::vector<std::string>& Names, int Port)
		{
			std::cout << "Strata is serving " << Names.size() << (Names.size() == 1 ? " database" : " databases") << " on port " << Port << (Options.bEncrypt ? ", encrypted" : ", to this computer only")
					  << ". The address says which: " << Options.DatabaseFilter << " in strata.conf's dbfilter (%d is the first part of the address)\n";
			for (const std::string& Name : Names)
			{
				std::cout << "  " << Name << "\n";
			}
			std::cout << "  press Ctrl+C to stop" << "\n"
					  << std::flush;
		}

		// Where the database manager is, for whoever runs this server: said here, and kept in a file for a server without a console.
		void SayWhereTheManagerIs(const Server::FServerSettings& Options, const Databases::FDatabaseManager& Manager, int Port)
		{
			const std::filesystem::path File = Core::PathFrom(Options.DataFolder) / "database-manager.txt";
			std::error_code Ignored;
			std::filesystem::remove(File, Ignored); // an earlier start's
			if (!Options.bDatabaseManager || Options.bPublicDemo)
			{
				return;
			}
			if (!Options.bManagerEverywhere && !Options.TrustedProxies.empty())
			{
				std::cout << "  the database manager answers nobody: with proxy_from no request counts as from this computer. db_manager_everywhere = True lets others use it" << "\n"
						  << std::flush;
				return;
			}
			const std::string Address = std::string(Options.bEncrypt ? "https" : "http") + "://localhost:" + std::to_string(Port) + "/#/databases" + (Options.bManagerEverywhere ? "" : "?key=" + Manager.Key());
			std::string Kept = ".\n  That address is for this start and this computer; it is in " + Core::Utf8Of(File) + " too, which only the account that runs this server may read";
			try
			{
				Core::MakePrivateFolder(File.parent_path());
				Core::WritePrivateFile(File, Address + "\n");
			}
			catch (const std::exception& Problem)
			{ // the databases are served all the same: only a server without a console then has nowhere to say it
				Kept = ".\n  That address is for this start and this computer. It could not be kept in " + Core::Utf8Of(File) + ": " + Problem.what();
			}
			std::cout << "  databases are made, copied, backed up and removed at " << Address << (Options.MasterPassword.empty() ? ", once `strata master-password` has set a master password" : ", with the master password")
					  << Kept << "\n"
					  << std::flush;
		}

		// The certificates given on the Settings screens of the databases behind the front door (F25), each with its database.
		std::vector<std::tuple<std::string, std::string, std::string>> GivenOnSettingsScreens(const Server::FServerSettings& Options, const std::vector<std::string>& Names)
		{
			std::vector<std::tuple<std::string, std::string, std::string>> Out;
			for (const std::string& Name : Names)
			{
				try
				{
					if (std::optional<Core::FCertificate> Found = Server::StoredCertificateIn(Server::ConnectionOf(Options, Name)))
					{
						Out.emplace_back(Name, std::move(Found->Certificate), std::move(Found->Key));
					}
				}
				catch (const FError& Problem) // untested: a database being removed at this moment, or a key sealed elsewhere
				{
					std::cerr << "warning: the certificate given on the Settings screen of " << Name << " is not used: " << Problem.what() << "\n";
				}
			}
			return Out;
		}

		// This program's own words again, for a command about one of the databases.
		FArguments WordsFor(const FArguments& Args, const char* Command, const std::string& Database)
		{
			FArguments Words{Command};
			Words.insert(Words.end(), Args.begin(), Args.end());
			Words.insert(Words.end(), {"--database", Database});
			return Words;
		}

		// How a server of one database is started.
		Databases::FServersSetup SetupOfServers(const FArguments& Args, const Server::FServerSettings& Options, const std::shared_ptr<FDatabaseFinder>& Finder)
		{
			Databases::FServersSetup Setup;
			Setup.Program = Core::OwnProgram();
			// review: each server is told its share of the memory as it starts, and those at work a new one whenever a database comes or
			// goes (ShareMemory). The program that makes a new database ready runs for a moment beside them and has no share.
			Setup.Words = [Given = FArguments(Args), Finder, AllMb = Options.AllMemoryMb](const std::string& Database)
			{
				FArguments Words = WordsFor(Given, "serve", Database);
				Words.insert(Words.end(), {"--limit-memory-all-mb", std::to_string(Server::ShareOfMemoryMb(AllMb, Finder->LastCount() + 1))}); // untested: how much another program may hold; the sharing out has its own test (ShareOfMemoryMb)
				Words.emplace_back(Server::BehindFrontDoor);
				return Words;
			};
			Setup.ShareMemory = [AllMb = Options.AllMemoryMb](size_t Databases)
			{
				const int Megabytes = Server::ShareOfMemoryMb(AllMb, Databases + 1); // untested: how much another program may hold, as above
				// Its own share, of the answers it passes on: a slow reader keeps one here long after the database's server is done.
				Core::ChangeWholeMemory(NumberAs<size_t>(Megabytes) * 1024 * 1024); // untested: as above
				if (Megabytes > 0 && Megabytes < Server::FewMemoryMb)               // untested: the log is for people to read
				{
					std::cerr << "warning: " << Databases << " databases share limit_memory_all_mb = " << AllMb << ", which is " << Megabytes << " MB for each: requests may be told to come again, and large ones never succeed. Raise it, or serve fewer databases here\n";
				}
				return Megabytes;
			};
			return Setup;
		}
	} // namespace

	int ServeMany(const FArguments& Args, Server::FServerSettings& Options)
	{
		WarnOfUnsafeSettings(Options);
		CatchCrashes(Options); // no database is this door's own: the log alone says what ended before
		if (Options.bDatabaseManager && Options.PostgresPrograms.empty())
		{
			std::cout << "The database manager makes no backups yet, and brings none back: name the folder of PostgreSQL's pg_dump and pg_restore, as a whole path, with pg_path in strata.conf\n";
		}
		const auto Finder = std::make_shared<FDatabaseFinder>(Options);
		const auto Servers = std::make_shared<Databases::FDatabaseServers>(SetupOfServers(Args, Options, Finder), [Finder]
		{ return Finder->Find(); });
		const auto Manager = std::make_shared<Databases::FDatabaseManager>(Databases::FWorkSetup{.Options = Options, .Program = Core::OwnProgram(), .Words = [Given = FArguments(Args)](const std::string& Database)
		{ return WordsFor(Given, "prepare-database", Database); }},
		                                                                   Servers);
		std::string ErrorText;
		Server::FServer Server;
		Server.TrustProxies(Options.TrustedProxies);
		Server.AnswerWith(Databases::AnswersOfDatabases(Options.DatabaseFilter, Servers, Manager));
		try
		{
			Core::LimitWholeMemory(NumberAs<size_t>(Options.AllMemoryMb) * 1024 * 1024); // untested: as for ShareMemory, which leaves it its share
			Servers->Refresh();
			if (!MayServeAs(Options, Server::ConnectionOf(Options, "postgres")))
			{
				return 1;
			}
		}
		catch (const FError& Problem)
		{
			std::cerr << Problem.what() << "\n";
			return 1;
		}
		Server.LookForCertificatesHourly(); // it runs no jobs, which would (F106)
		Server.RenewDatabaseCertificatesFrom([Servers, Options]
		{ return GivenOnSettingsScreens(Options, Servers->Names()); },
		                                     [Filter = Options.DatabaseFilter](const std::string& Name)
		{ return Databases::NameByAddress(Filter, Name); });
		if ((!Options.Client.empty() && !Server.ServeClient(Options.Client, ErrorText)) || (Options.bEncrypt && !EncryptServer(Server, Options, ErrorText)) || !Server.Start(Options.Address, Options.Port, ErrorText))
		{
			std::cerr << ErrorText << "\n";
			return 1;
		}
		const Server::FCrashSender Crashed(Options.Sentry, Core::PathFrom(Options.Files));
		const std::jthread Watching([Servers](const std::stop_token& Asked)
		{ Watch(Asked, *Servers); });
		SayWhatIsServed(Options, Servers->Names(), Server.Port());
		SayWhereTheManagerIs(Options, *Manager, Server.Port());
		WaitForStop(Server);
		std::cout << "stopped\n";
		return 0;
	}

} // namespace Strata::Commands
