// Apps in a database: set up with their data files when they are installed, upgraded, and taken out again.
#pragma once

#include "models/Registry.h"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	class FAppsTurn;
	struct FColumnWork;
	struct FDatabase;
	struct FEnv;
	class FRegistry;

	// Brings what is stored in line with the apps in `Order`: an app that is new to
	// the database gets its data files loaded; one stored at an older version (or
	// named in `Upgrade` or `Again`) runs its migration steps, gets the stored computed fields that have no values
	// yet (or are worked out in another way than in `Before`) filled, and loads its data files again. The
	// apps in `Fresh` then run their install hooks, and with `bReady` every app its ready hooks.
	// One transaction: throws Strata::FError and changes nothing when any of it fails, or when the `Turn` it is done in was
	// lost meanwhile.
	struct FSync
	{
		std::set<std::string> Upgrade{}, Fresh{};
		// Apps set up again at the version the database has: their build is another (AppBuilds.h), or they inherit an app that
		// is brought up to date. As with an upgrade by hand, their fields are compared with the classes now loaded: nothing
		// tells what the build before had (F44).
		std::set<std::string> Again{};
		// Apps the database has no build noted of: this one is noted, and nothing else is done for them.
		std::set<std::string> BuildUnnoted{};
		const FRegistry* Before = nullptr;
		// Before is the classes now loaded: what an app's stored version is older than cannot be told from them, and is
		// found by which columns are empty in every record instead (F44).
		bool bBeforeIsNow = false;
		bool bReady = false;
	};
	// `Columns`: what making the classes left to do with columns, which is done here.
	void SyncApps(FDatabase& Database, const FAppsTurn& Turn, const std::vector<const FAppDef*>& Order, const FSync& What, const FColumnWork& Columns);
	// Runs the functions of this kind an app gave for its own set-up. What one says went wrong is thrown.
	void RunHooks(FEnv& Env, const FAppDef& App, uint32_t Kind);
	// One data file of `App`, loaded as installing the app loads it: XML (record, menuitem,
	// function, delete), or CSV when `File` ends in .csv (named after its model). Throws
	// Strata::FError naming the app and the file; what it wrote is in Env's transaction.
	void LoadDataFile(FEnv& Env, const std::string& App, const std::string& File, std::string_view Bytes);
	// The external ids ("app.id") an app's data files give records for, or delete, read from the files
	// without loading them. A file that is not well-formed gives none here; loading it says why.
	std::vector<std::string> DataIds(const FAppDef& App);
	// The external ids an app's data files take over from other apps (formerly="app.id").
	std::vector<std::string> FormerIds(const FAppDef& App);
	// After an app left: its data records in the models that stay go with it, and its record
	// rules, with the switches its code gave. In `Env`'s transaction, which the caller commits.
	void DropAppRecords(FEnv& Env, const FAppDef& App);
	// Deletes what an app that left keeps in the database, what its earlier versions left there too: `Env` works with the classes that stay, `With` has the app's too.
	void DeleteAppData(FEnv& Env, const FRegistry& With, const std::string& App);
} // namespace Strata::Core
