// What the server starts with: taken from the command line, the environment and a settings file (strata.conf), whose names
// are those of Odoo's odoo.conf wherever Odoo has the setting.
#pragma once

#include "server/Acme.h"
#include "server/BucketRequest.h"
#include "server/CrashSending.h"
#include "server/MonitorReport.h"
#include "server/RedisBridge.h"
#include "wire/OutgoingRule.h"

#include <functional>
#include <string>
#include <vector>

namespace Strata::Server
{

	struct FServerSettings
	{
		std::string File{};                     // the settings file that was read; empty: none
		std::vector<std::string> AppsFolders{}; // where the apps' libraries are
		std::string Storage{};                  // where records are kept, as Host::Open() takes it: never printed, it may hold a password
		std::string DatabaseHost{}, DatabaseUser{}, DatabasePassword{}, DatabaseName{}, DatabaseEncryption{}, DatabaseSigner{};
		std::vector<std::string> ReadHosts{};                    // the computers with a database that is only read from (db_read_hosts)
		std::string DatabaseFilter{};                            // set: many databases, each under web addresses of its own (src/databases/DatabaseNames.h)
		std::string MasterPassword{};                            // of the database manager, as Crypto::HashPassword makes it; empty: the manager does nothing
		std::string RestoreUser{}, RestorePassword{};            // whom a backup is brought back as in PostgreSQL; without one, none is
		std::string PostgresPrograms{};                          // the folder with pg_dump and pg_restore; empty: there are no backups
		std::vector<std::string> TrustedProxies{};               // may say who a request came from (proxy_from)
		std::string DataFolder{}, Files{}, Secrets{};            // empty: see the settings' explanations
		FBucketPlace Bucket{};                                   // where files are kept instead of a folder; none without an address
		Acme::FAcmePlace Acme{};                                 // where certificates are asked for by themselves; off without a directory
		FMonitorPlace Monitor{};                                 // the monitor hub beside Strata that is told how this server does; off without one
		FSentrySetting Sentry{};                                 // where crash reports are sent; nowhere without an address
		FRedisSetting Redis{};                                   // the Redis this database's servers tell each other through; none without
		std::string Address = "127.0.0.1", Certificate{}, Key{}; // the last two: files, or empty for Strata's own
		std::string Client{};
		std::string ShownName = "localhost"; // what to call this computer to whoever wants to connect
		std::vector<std::string> Install{}, Upgrade{}, Names{};
		int Port = 8700;
		int Jobs = 2;                 // how many background jobs run at the same time
		int MemoryMb = -1;            // 0: no limit; never less once the settings are read (UsualMemoryMb)
		int AllMemoryMb = -1;         // of all requests and jobs of this server together; 0: no limit; never less once the settings are read
		int RequestSeconds = 120;     // 0: no limit
		int WholeRequestSeconds = -1; // a whole request, all its calls together; 0: no limit; never less once the settings are read
		int BatchSeconds = 600;       // an all-or-nothing batch (/api/rpc/atomic); 0: no limit of its own
		int DemoDiskMb = 2048;        // what a public demo's database and files may take of the disk
		int MostFilesMb = 0;          // what the files of one database may have together; 0: no limit
		int FreeDiskMb = 512;         // what files always leave free of the disk their folder is on
		int JobSeconds = 3600;        // of the processor; 0: no limit
		int RestoreSeconds = 259200;  // bringing a backup back, in all; 0: no limit
		int MostConnections = 64;     // requests that work with the database at once; 0: no bound
		int DatabasePort = 0;
		bool bUncheckedDatabase = false; // PostgreSQL is on another computer, and the settings file asks for less than verify-full
		bool bDatabaseManager = true;    // only where there are many databases
		bool bManagerEverywhere = false; // for other computers too
		bool bEncrypt = false;
		bool bPublicDemo = false;     // strangers are given its administrator's login (src/access/PublicDemo.h)
		bool bAnswers = true;         // false: it only runs background jobs
		bool bBehind = false;         // started by the front door of many databases, for one of them: it reads the secret from its input
		bool bMailConnections = true; // false: nothing that people name in the mail settings is connected to
		// What it loads, too: every library of the apps folders all the same, a start although an ordinary account could change
		// what it runs, and list and folders read at the start alone.
		bool bTrustAppsFolder = false, bAllowUnsafeStart = false, bReadAppsOnce = false;
		// allow_unsafe_start as the file says it and nobody typed: it counts only where no other account could have written it there.
		bool bFileAllowsUnsafeStart = false;
		// The mail servers inside this computer or its network that the mail settings may name; none: only servers outside
		// are connected to. Only the settings file says so, never the command line or the database (ROADMAP 460).
		std::vector<std::string> InsideMail{};
		// Addresses and networks that count as inside though this computer cannot tell. The file's word alone, too.
		std::vector<std::string> RefusedMail{};
		// The list of the libraries the server may load (465); "": apps.allowed beside the settings file.
		std::string AllowedApps{};

		// Whether only this computer can connect.
		[[nodiscard]] bool IsLocal() const noexcept
		{
			return Address == "127.0.0.1" || Address == "localhost" || Address == "::1";
		}
	};

	// The settings that the words after a command, the environment and the settings file give: the first of these that says
	// something about a setting counts. The file is the one after -c, or the one STRATA_RC names, or strata.conf in
	// `ProgramFolder`. Words that belong to no setting are put in `Left`, names in the file that Strata does not know in
	// `Warnings`. Throws when something cannot be meant.
	FServerSettings ReadServerSettings(const std::vector<std::string>& Words, const std::string& ProgramFolder, const std::function<std::string(const char*)>& Environment,
	                                   std::vector<std::string>& Left, std::vector<std::string>& Warnings);

	// The MB of records one request may hold where nobody says: half of the computer's memory, shared among as many as are
	// worked on at once. Never less than 512, which every import and screen was tried with, but on a small computer a quarter
	// of what it has.
	int UsualMemoryMb(size_t BytesOfComputer, size_t AtOnce);
	// A server that may hold fewer MB than this refuses much of what it is asked.
	inline constexpr int FewMemoryMb = 64;
	// The MB that each of so many programs gets that share `AllMb`, the front door and the servers of its databases: together
	// never more than that. 0 stays no limit.
	int ShareOfMemoryMb(int AllMb, size_t Programs) noexcept;

	// What connects to a database on the settings' PostgreSQL, as libpq takes it: never printed, it may hold a password.
	std::string ConnectionOf(const FServerSettings& To, const std::string& Database);
	// The same for the databases that are only read from, all of them in one text; only where there are any (ReadHosts).
	std::string ReadingConnectionOf(const FServerSettings& To);
	// The word the front door starts a database's server with, after all others.
	inline constexpr const char* BehindFrontDoor = "--behind-front-door";

	// Where the server may connect when a person names the address, as these settings say (wire/OutgoingRule.h): the
	// places inside that mail_inside_addresses names, none of mail_refused_addresses, nothing at all without
	// mail_connections (off in a public demo, whatever it says), and no refusal sooner than a few seconds after the attempt began.
	Network::FOutgoingRule OutgoingRuleOf(const FServerSettings& Given);

	// Every option of the command line with its explanation, a line or more each.
	std::string ExplainOptions();
	// What is promised of every setting (docs/STABILITY.md), a line for each thing: its name, what it takes and between which
	// numbers, what it is unless said, and the other ways to give it.
	std::vector<std::string> SettingsPromised();
	// A settings file to begin with: every setting, explained and commented out.
	std::string NewSettingsFile();

} // namespace Strata::Server
