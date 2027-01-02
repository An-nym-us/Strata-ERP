// Strata/Host.h
//
// What a program embedding the Strata runtime uses: mount apps, install them
// on the database, open environments, and inspect the result.
#pragma once

#include "Abi.h" // IWYU pragma: export

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Host
{

	struct FEnvDeleter
	{
		void operator()(st_env* Env) const noexcept;
	};
	using FEnvPtr = std::unique_ptr<st_env, FEnvDeleter>;

	struct FAppInfo
	{
		std::string Name, Version, Summary, Path;
		std::vector<std::string> Depends;
		// Each dependency as the library gives it: "contacts 1.2 @1.4:<interface>" is contacts 1.2 or
		// newer, below 2.0, and the build saw contacts 1.4 with headers whose fingerprint is <interface>.
		std::vector<std::string> Needs;
		std::vector<std::string> After; // set up after these apps when they are installed too
		std::string Interface;          // the fingerprint of this app's own headers, from its build
		std::string Newer;              // a newer version whose library is there: it takes over when the app is upgraded; or ""
		std::string State;              // in the open database: "installed", "off" (switched off) or "uninstalled"
	};

	// A library that is in the folder and was not mounted.
	struct FRefused
	{
		std::string Name; // its file name without extension, which the build makes the app's name
		std::string Why;
		bool bWeak = false;     // only for the protections it was built without: RunWeak() takes it all the same
		bool bUnlisted = false; // the list of what may be loaded does not have it, or there is no list
	};

	// Something wrong between the mounted apps, their libraries and the database.
	struct FAppProblem
	{
		enum class EKind : std::uint8_t
		{
			Error,   // refused: the database is not opened (the server does not start), the app is not installed
			Warning, // it runs, but its library was built against other code than what is mounted now
			Note     // a choice the admin made, said so it is not forgotten
		};
		using enum EKind;
		EKind Kind = Error;
		std::string App{}; // the app it is about
		std::string Text{};
	};

	struct FFieldInfo
	{
		bool bFound = false;
		std::string Type{}, Label{}, DefaultValue{}, Selection{}, Apps{}, Comodel{}, Relation{};
		std::string Column1{}, Column2{}; // many2many: the relation table's columns for this model's record and for the linked one
		std::string Depends{};            // for a computed field: what it is worked out from, comma separated
		bool bRequired = false, bReadonly = false, bInherited = false, bComputed = false, bStored = false;
	};

	// The program's work with Strata, from here to the end of the block it is made in: made first in main(), so that all it
	// works with ends there, by an early return or an exception as well, while the rest of the program still stands. One at
	// a time, and nothing below works without one. Throws when STRATA_MEMORY_MB is not a whole number of megabytes.
	class FProgramRun
	{
	public:
		FProgramRun() noexcept(false);
		~FProgramRun();
		FProgramRun(const FProgramRun&) = delete;
		FProgramRun& operator=(const FProgramRun&) = delete;
		FProgramRun(FProgramRun&&) = delete;
		FProgramRun& operator=(FProgramRun&&) = delete;

	private:
		struct FImpl;
		std::unique_ptr<FImpl> Impl;
	};

	const st_host_api* Api();

	// Mounting. A library is accepted only if it has the entry symbol and passes
	// the version and layout handshake.
	bool LoadApp(const std::string& Path, std::string& ErrorText);
	std::vector<std::string> MountDir(const std::string& FolderPath, std::vector<std::string>& Errors);
	// Looks through the folders given to MountDir() again, while the program runs: for new libraries,
	// and for newer versions of the apps there are. A new version is a file of its own beside the old
	// one ("sale-1.3.dll"), since a library that runs cannot be written over; of several versions the
	// newest is mounted. That of an installed app waits until the app is upgraded. Gives what was found.
	std::vector<std::string> LookAgain(std::vector<std::string>& Errors);
	// From now on a library is loaded only when the list in this file names it with the SHA-256 of its bytes (`strata apps
	// allow` writes one; it is read again whenever a library is). An empty name: every library of the folders given is
	// loaded, as a test or a developer's own computer has it, and as it is before the first call.
	void LoadOnlyListed(const std::string& ListFile);
	// From now on that list and the folders are read no more, until the next start: LookAgain() finds nothing, and what is written
	// to the list counts for nothing. For a server strangers use.
	void ReadAppsNoMore();
	bool LooksForNewApps();
	bool RegisterStatic(st_entry_fn Entry, std::string& ErrorText);
	std::vector<FAppInfo> Apps();
	std::vector<FRefused> Refused();
	// Mounts a library that was refused because it was built without protections, and keeps that
	// choice in the open database, for this app and for what it lacks today.
	bool RunWeak(const std::string& Name, std::string& ErrorText);

	// The database. A running program has exactly one, with one set of installed
	// apps. Open() says where its records are kept:
	//   "postgres:host=... dbname=... user=..."   libpq connection settings
	//   "postgres://user@host/dbname"             or a libpq connection address
	//   "postgres[schema]:..."                    keep everything in one schema
	// Opening restores the apps that were installed last time, after the checks
	// below (CheckApps); with an error among them it is refused. Nothing works
	// before a database is open. (Tests, and commands that only look at apps, open
	// "memory": nothing of that is kept, and no server takes it.)
	bool Open(const std::string& Storage, std::string& ErrorText);
	bool Close(std::string& ErrorText); // refused while environments are open
	bool Install(const std::vector<std::string>& Names, std::string& ErrorText);
	// Takes an app away with all it keeps: its tables, the columns it added to other apps' tables, and the
	// records its files brought. There is no way back but a backup. It is all done or, when something fails, nothing.
	bool Uninstall(const std::string& App, std::string& ErrorText);
	// What Uninstall would delete, each with how many: the records of the app's own models, the values of the fields it
	// added to models that stay (Model is then "<model>.<field>"), and the files and messages about its records. Changes nothing.
	struct FDeletedRecords
	{
		std::string Model, Description;
		int64_t Count = 0;
	};
	bool WhatUninstallDeletes(const std::string& App, std::vector<FDeletedRecords>& Deleted, std::string& ErrorText);
	// What earlier versions of an app kept and the version set up now has no field or model for: the values of a field, or, with
	// `Field` "", the records of a model. It stays until DeleteKept is asked, or the app is uninstalled; a version that has the
	// field again finds it.
	struct FKeptData
	{
		std::string App, Model, Field, Description;
		int64_t Count = 0; // of the records, or links, that hold something
	};
	bool WhatIsKept(const std::string& App, std::vector<FKeptData>& Kept, std::string& ErrorText);
	std::set<std::string> AppsThatKeepData();
	// Deletes for good what this app's earlier versions left of a field, or of a model (`Field` ""). There is no way back but a
	// backup. Refused for what an installed app has now.
	bool DeleteKept(const std::string& App, const std::string& Model, const std::string& Field, std::string& ErrorText);
	// Loads the data files of installed apps again, and runs the migration steps
	// of any whose stored version is older than the one mounted. Every installed app that
	// inherits one of them (depends on it, straight or through another app; all of them do on
	// base) is taken along, after it. A newer library that waits (LookAgain) takes over first.
	// When one fails, all stay as they were. Opening the database does this by itself for
	// every app whose version or build changed.
	bool Upgrade(const std::vector<std::string>& Names, std::string& ErrorText);
	// Takes up a change of apps that another server of the same database made: installed, taken away, switched off or
	// upgraded. Nothing when there is none, no database is open, or a server is changing them at this moment (the next call
	// finds what it did). Refused when this server does not have the library of an app at the version and build the database
	// was set up with: the classes stay as they were.
	bool FollowStoredApps(std::string& ErrorText);
	// App dependencies. Opening a database refuses, listing every problem, when an installed
	// app's library is missing, could not be mounted (built for another interface), is older
	// than the database, needs what is not there, or was built against another major version
	// of an app it depends on. A library built against other code of the same major version
	// starts with warnings until the admin chooses, per app, to rebuild it, run it anyway or
	// switch it off (`strata apps check`). Switching an app off keeps out what it was built
	// against, not its library: that must still be there, current and not older than the database.
	//
	// CheckApps lists those problems: for the open database when Storage is "" (refused
	// when none is), else for the database in Storage, which must not be open. False only
	// when the database could not be read.
	bool CheckApps(const std::string& Storage, std::vector<FAppProblem>& Out, std::string& ErrorText);
	// The same problems for every mounted app, as if all were installed, and every library
	// that was refused (an Error: installed, it would keep a database shut). No database is read.
	std::vector<FAppProblem> CheckMountedApps();
	// The admin's choice for an installed app, kept in the database (which must not be open):
	//   "off"         it and the apps that need it are kept out the next time the database opens; their records stay
	//   "on"          back in, with the apps it needs
	//   "run anyway"  its present mismatch is accepted; a different one later warns again. Refused for a real break.
	// `Changed` gets the apps whose choice changed.
	bool ChooseForApp(const std::string& Storage, const std::string& App, const std::string& Choice, std::vector<std::string>& Changed, std::string& ErrorText);
	// Where the order of the open database's apps was decided only by their names, neither app
	// depending on the other nor naming it in "after": two apps that override the same method or
	// field, subscribe to the same event, give the same record in their data files, or change the
	// same view at the same priority (applied in the order the changes were made: by name, or by
	// which app was installed first).
	std::vector<std::string> NameDecided();
	// Runs the scheduled jobs (ir.cron) that are due, each in a transaction of its
	// own, and says how many ran. A job that fails is undone and noted on its
	// record; what went wrong is added to Err. The server calls this every minute.
	int RunDueJobs(std::string& ErrorText);
	// A text in a language: the translation the mounted apps give for (namespace,
	// key) if its source is still `Source`, or else `Source`.
	std::string Translate(const std::string& Lang, const std::string& Namespace, const std::string& Key, const std::string& Source);
	// A picture a mounted app ships ("sale", "static/icon.svg"), as a data: address a page can show. Empty when
	// it ships none of that name, or one that is neither .svg nor .png. "static/icon.svg,#1d7a5f" is the .svg with that colour
	// in place of currentColor; what is no colour (IsPictureColor) changes nothing, and a .png has its own.
	std::string Picture(const std::string& App, const std::string& Name);
	// Whether a text is a colour a picture can be given: # and six hex digits.
	bool IsPictureColor(std::string_view Text) noexcept;
	std::vector<std::string> Languages(); // those the mounted apps have texts for
	// The texts the models of an installed app show people, for a translator:
	// field labels and help, selection choices, model descriptions.
	struct FTextInfo
	{
		std::string Namespace, Key, Source;
	};
	std::vector<FTextInfo> ModelTexts(const std::string& App);
	std::vector<std::string> Installed();
	// An environment of the system: every check is skipped (the command line, installs, scheduled jobs).
	FEnvPtr NewEnv();
	// An environment working for the user with this res.users id: rights and record rules apply
	// to it, as they will to a logged-in request. Throws for ids below 2: id 1 is the system,
	// which never logs in (use NewEnv), and 0 is no one.
	FEnvPtr NewEnvAs(st_id Uid);

	// Introspection.
	std::vector<std::string> InheritanceOrder(const std::string& Model);
	// Deletes the records of transient models (wizards) made more than this many
	// seconds ago, as Odoo's vacuum does. Returns how many went.
	int64_t Vacuum(int64_t OlderThanSeconds = 3600);
	// Writes down a notice for whoever runs the server (ir.notice, Base::NoteForOperator), as the system, in a transaction of
	// its own. Never throws: what cannot be written down is only in the log.
	void NoteForOperator(std::string_view Kind, std::string_view Key, std::string_view Text);
	// The most memory one environment may hold for the records it has read, in
	// megabytes; 0 is no limit. Work that goes over is stopped with an error that
	// says to go a batch at a time. Starts from the environment variable STRATA_MEMORY_MB.
	void SetMemoryLimit(size_t Megabytes) noexcept;
	std::vector<std::string> Chain(const std::string& Model, const std::string& Method);
	FFieldInfo Field(const std::string& Model, const std::string& Name);
	std::string Describe();

} // namespace Strata::Host
