// strata serve with dbfilter: many databases behind one front door, each with a server of its own (src/databases).
#include "commands/Commands.h"

#include "basics/ChildProcess.h"
#include "databases/DatabaseNames.h"
#include "databases/FrontDoor.h"
#include "server/ServerCertificate.h"
#include "storage/PostgresDatabases.h"
#include "Strata/Sdk.h"

#include <chrono>
#include <condition_variable>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace Strata::Commands
{

	namespace
	{

		// Which databases there are for Strata: those of the settings' PostgreSQL user that Strata keeps records in.
		class FDatabaseFinder
		{
		public:
			explicit FDatabaseFinder(const Server::FServerSettings& InOptions)
				: Options(InOptions)
			{
			}
			std::vector<std::string> Find()
			{
				const std::lock_guard Lock(Mutex);
				std::vector<std::string> Out;
				for (const Core::FKeptDatabase& One : Core::ListDatabases(Server::ConnectionOf(Options, "postgres")))
				{
					// untested: no test starts the program's own front door, which reads PostgreSQL's list
					if (!One.bHalfRemoved && Databases::WhyNoName(One.Name).empty() && Databases::CanBeOpened(Options.DatabaseFilter, One.Name) && IsStrata(One))
					{
						Out.push_back(One.Name);
					}
				}
				return Out;
			}

		private:
			// A database is looked into until it is known to be Strata's: one that is not may become so.
			bool IsStrata(const Core::FKeptDatabase& One)
			{
				bool& bKnown = Known[One.Number];
				try
				{
					bKnown = bKnown || Core::IsStrataDatabase(Server::ConnectionOf(Options, One.Name));
				}
				catch (const FError&) // untested: one that is being removed at this moment
				{
				}
				return bKnown;
			}

			const Server::FServerSettings Options;
			std::mutex Mutex;
			std::map<int64_t, bool> Known;
		};

		// Looks every few seconds which databases there are, until it is asked to stop, so that each has its server, for its
		// scheduled jobs as well.
		void Watch(const std::stop_token& Asked, Databases::FDatabaseServers& Servers)
		{
			std::mutex Mutex;
			std::condition_variable_any Woken;
			std::unique_lock Lock(Mutex);
			while (!Woken.wait_for(Lock, Asked, std::chrono::seconds(5), [&]
			{ return Asked.stop_requested(); }))
			{
				try
				{
					Servers.Refresh();
				}
				catch (const std::exception& Problem)
				{                                                                                         // untested: PostgreSQL is away for a moment
					std::cerr << "the databases could not be looked through: " << Problem.what() << "\n"; // untested: as above
				}
			}
		}

		void SayWhatIsServed(const Server::FServerSettings& Options, const std::vector<std::string>& Names, int Port)
		{
			std::cout << "Strata is serving " << Names.size() << (Names.size() == 1 ? " database" : " databases") << " on port " << Port << (Options.bEncrypt ? ", encrypted" : ", to this computer only")
					  << ". The address says which: " << Options.DatabaseFilter << " in strata.conf's dbfilter (%d is the first part of the address)\n";
			for (const std::string& Name : Names)
			{
				std::cout << "  " << Name << "\n";
			}
			if (Options.bDatabaseManager)
			{
				std::cout << "  databases are made, copied, backed up and removed at " << (Options.bEncrypt ? "https" : "http") << "://localhost:" << Port << "/#/databases"
						  << (Options.MasterPassword.empty() ? ", once `strata master-password` has set a master password\n" : ", with the master password\n");
			}
			std::cout << "  press Ctrl+C to stop" << std::endl;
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

	} // namespace

	int ServeMany(const FArguments& Args, Server::FServerSettings& Options)
	{
		const auto Finder = std::make_shared<FDatabaseFinder>(Options);
		const auto WordsFor = [Args](const char* Command, const std::string& Database)
		{
			FArguments Words{Command};
			Words.insert(Words.end(), Args.begin(), Args.end());
			Words.insert(Words.end(), {"--database", Database});
			return Words;
		};
		Databases::FServersSetup Setup;
		Setup.Program = Core::OwnProgram();
		Setup.Words = [WordsFor](const std::string& Database)
		{
			FArguments Words = WordsFor("serve", Database);
			Words.emplace_back(Server::BehindFrontDoor);
			return Words;
		};
		const auto Servers = std::make_shared<Databases::FDatabaseServers>(std::move(Setup), [Finder]
		{ return Finder->Find(); });
		const auto Manager = std::make_shared<Databases::FDatabaseManager>(Databases::FWorkSetup{Options, Core::OwnProgram(), [WordsFor](const std::string& Database)
		{ return WordsFor("prepare-database", Database); }},
		                                                                   Servers);
		std::string ErrorText;
		Server::FServer Server;
		Server.TrustProxies(Options.TrustedProxies);
		Server.AnswerWith(Databases::AnswersOfDatabases(Options.DatabaseFilter, Servers, Manager));
		try
		{
			Servers->Refresh();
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
		const std::jthread Watching([Servers](const std::stop_token& Asked)
		{ Watch(Asked, *Servers); });
		SayWhatIsServed(Options, Servers->Names(), Server.Port());
		WaitForStop(Server);
		std::cout << "stopped\n";
		return 0;
	}

} // namespace Strata::Commands
