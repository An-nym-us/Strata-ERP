// What a server may not leave open to start as a public demo (PublicDemo.h). Each point says what to change.
#include "server/PublicDemo.h"
#include "server/ServerSettings.h"

#include "login/FirstLogin.h"
#include "storage/PostgresDatabases.h"
#include "storage/PostgresReach.h"

#include <string>
#include <vector>

namespace Strata::Server
{

	// review: the checklist of 473 as far as the settings can tell. Not asked: whether this program's own account may change the
	// program and the apps it runs, or is the computer's administrator (README.md tells whoever sets it up).
	std::vector<std::string> LeftOpenBySettings(const FServerSettings& Settings)
	{
		std::vector<std::string> Out;
		const auto Ask = [&](bool bOpen, const char* What)
		{
			if (bOpen)
			{
				Out.emplace_back(What);
			}
		};
		Ask(!Settings.DatabaseFilter.empty() && Settings.bDatabaseManager, "list_db = False is missing: with dbfilter there is a database manager, which makes, copies and removes databases.");
		Ask(Settings.bTrustAppsFolder, "apps_trust_folder is on: whatever lies in an apps folder is loaded and run. Take it out, and write the list of what may be with `strata apps allow`.");
		Ask(Settings.bAllowUnsafeStart || Settings.bFileAllowsUnsafeStart, "allow_unsafe_start is on: the server would start although its own account, or another that is no administrator's, could change the code it runs. Take it out.");
		Ask(Settings.bUncheckedDatabase, "db_sslmode is weaker than verify-full: PostgreSQL is on another computer, and whoever is between the two could read and change everything.");
		Ask(Settings.bAnswers && !Settings.bBehind && Settings.IsLocal() && Settings.TrustedProxies.empty(), "proxy_from is missing: only this computer connects, so strangers come through a proxy or tunnel. Name its address (127.0.0.1 for one on this computer), or all of them count as one visitor.");
		Ask(Settings.MemoryMb == 0, "limit_memory_mb = 0: one request could take all of the computer's memory.");
		Ask(Settings.AllMemoryMb == 0, "limit_memory_all_mb = 0: many requests at once could take all of the computer's memory.");
		Ask(Settings.WholeRequestSeconds == 0, "limit_time_request = 0: one request with many calls could keep a processor and PostgreSQL busy for hours.");
		Ask(Settings.RequestSeconds == 0, "limit_time_real = 0: one request could keep PostgreSQL busy for ever.");
		Ask(Settings.JobSeconds == 0, "limit_time_cpu_cron = 0: one background job could keep a processor busy for ever.");
		return Out;
	}

	std::vector<std::string> LeftOpenInDatabase(const FServerSettings& Settings)
	{
		std::vector<std::string> Out;
		std::string Connection;
		std::string Schema;
		Core::ParsePostgres(Settings.Storage, Connection, Schema);
		// access: none, PostgreSQL is asked what its user may do
		if (Core::ReachesServerComputer(Connection))
		{
			Out.emplace_back(PowerfulUser);
		}
		if (const std::string Ways = Core::WaysToOtherServers(Connection); !Ways.empty())
		{
			Out.emplace_back("PostgreSQL may connect to other servers or run programs from this database: " + Ways + ". Take that out; Strata uses none of it, and an extension is let through only where it is known to reach nothing outside.");
		}
		if (!Settings.bBehind && Core::ReachesOtherDatabases(Connection))
		{ // behind a front door the others are served as well, by servers of their own
			Out.emplace_back("the PostgreSQL user owns other databases, or may make, copy or read them. Give this one a user of its own, without CREATEDB, in db_user.");
		}
		if (!Core::Auth::FirstLoginCode().empty())
		{
			Out.emplace_back("the administrator has no password yet: set one with `strata passwd admin`.");
		}
		return Out;
	}

} // namespace Strata::Server
