// What the server starts with: taken from the command line, the environment and a settings file (strata.conf), whose names
// are those of Odoo's odoo.conf wherever Odoo has the setting.
#pragma once

#include "server/Acme.h"
#include "server/BucketRequest.h"
#include "server/CrashSending.h"
#include "server/MonitorReport.h"
#include "server/RedisBridge.h"

#include <functional>
#include <string>
#include <vector>

namespace Strata::Server
{

	struct FServerSettings
	{
		std::string File;                     // the settings file that was read; empty: none
		std::vector<std::string> AppsFolders; // where the apps' libraries are
		std::string Storage;                  // where records are kept, as Host::Open() takes it: never printed, it may hold a password
		std::string DatabaseHost, DatabaseUser, DatabasePassword, DatabaseName, DatabaseEncryption;
		std::string DatabaseFilter; // set: many databases, each under web addresses of its own (src/databases/DatabaseNames.h)
		int DatabasePort = 0;
		std::string MasterPassword;                          // of the database manager, as Crypto::HashPassword makes it; empty: the manager does nothing
		std::string PostgresPrograms;                        // the folder with pg_dump and pg_restore; empty: the system finds them
		bool bDatabaseManager = true;                        // only where there are many databases
		bool bManagerEverywhere = false;                     // for other computers too
		std::vector<std::string> TrustedProxies;             // may say who a request came from (proxy_from)
		std::string DataFolder, Files, Secrets;              // empty: see the settings' explanations
		FBucketPlace Bucket;                                 // where files are kept instead of a folder; none without an address
		Acme::FAcmePlace Acme;                               // where certificates are asked for by themselves; off without a directory
		FMonitorPlace Monitor;                               // the monitor hub beside Strata that is told how this server does; off without one
		FSentrySetting Sentry;                               // where crash reports are sent; nowhere without an address
		FRedisSetting Redis;                                 // the Redis this database's servers tell each other through; none without
		std::string Address = "127.0.0.1", Certificate, Key; // the last two: files, or empty for Strata's own
		std::string Client;
		std::string ShownName = "localhost"; // what to call this computer to whoever wants to connect
		std::vector<std::string> Install, Upgrade, Names;
		int Port = 8700;
		int Jobs = 2;             // how many background jobs run at the same time
		int MemoryMb = 0;         // 0: no limit
		int RequestSeconds = 120; // 0: no limit
		bool bEncrypt = false;
		bool bAnswers = true; // false: it only runs background jobs
		bool bBehind = false; // started by the front door of many databases, for one of them: it reads the secret from its input

		// Whether only this computer can connect.
		bool IsLocal() const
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

	// What connects to a database on the settings' PostgreSQL, as libpq takes it: never printed, it may hold a password.
	std::string ConnectionOf(const FServerSettings& Settings, const std::string& Database);
	// The word the front door starts a database's server with, after all others.
	inline constexpr const char* BehindFrontDoor = "--behind-front-door";

	// Every option of the command line with its explanation, a line or more each.
	std::string ExplainOptions();
	// A settings file to begin with: every setting, explained and commented out.
	std::string NewSettingsFile();

} // namespace Strata::Server
