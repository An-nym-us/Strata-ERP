// What is done with whole databases: made, copied, backed up, brought back, removed. A new one has a name no address opens
// until it is ready, so that nobody ever gets into half of one; what was left half made is cleared away.
#pragma once

#include "databases/DatabaseFiles.h"
#include "databases/DatabaseServers.h"
#include "databases/DatabasesTurn.h"
#include "server/ServerSettings.h"
#include "storage/PostgresDatabases.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace Strata::Databases
{

	struct FWorkSetup
	{
		Server::FServerSettings Options{}; // how PostgreSQL is reached, and where files are kept
		std::filesystem::path Program{};   // strata itself
		// The words it makes a database ready with (src/commands/PrepareDatabase.cpp).
		std::function<std::vector<std::string>(const std::string& Database)> Words{};
		// How long a database is removed or named again and again while PostgreSQL keeps it for somebody still in it (386).
		std::chrono::seconds RemovalPatience{120};
		// How long a turn to change databases lasts unless its server renews it (DatabasesTurn.h).
		std::chrono::seconds TurnLease{60};
		// How many bytes a restored database may have beside a hundred times those of its backup, as it was sent.
		int64_t MostRestored = int64_t{1024} * 1024 * 1024;
		// How much of the disk stays free while a backup is brought back.
		double Share = KeptFree;
		// How long a restore may go on without the database growing: an index over a very big table takes long, too.
		std::chrono::seconds LongestStill = std::chrono::hours(2);
		// Waits before a guess at the master password is looked at.
		std::function<void(std::chrono::milliseconds Long)> WaitOut = [](std::chrono::milliseconds Long)
		{ std::this_thread::sleep_for(Long); };
		// Told each time a step was refused because somebody is in the database, or has one of its files open, before it is
		// tried again: the log.
		std::function<void(const std::string& Why)> WhenBusy = [](const std::string& Why)
		{ std::cerr << "strata: " << Why << "\n"; };
		// Writes down who did what in the manager, a line each time: the log.
		std::function<void(const std::string& Line)> WriteDown = [](const std::string& Line)
		{ std::cerr << "strata: " + Line + "\n"; };
		// For the tests: runs right after a new database was named, inside the turn; what it throws is taken as an answer
		// that was lost on the way.
		std::function<void()> AfterNamed = {};
		// Gives a folder of files another name; the tests refuse here as Windows does while another program has one of them open.
		std::function<void(const std::filesystem::path& From, const std::filesystem::path& To)> MoveFolder = [](const std::filesystem::path& From, const std::filesystem::path& To)
		{ std::filesystem::rename(From, To); };
	};

	// Where the files of a database are: one folder of the file store, or an error for a name that would be another.
	std::filesystem::path FilesOf(const Server::FServerSettings& Options, const std::string& Database);
	// Where backups are put until they were fetched, and what is being put together or taken apart.
	std::filesystem::path PassingFolder(const Server::FServerSettings& Options);
	// Makes a folder of the manager's, for this account alone. When this account cannot write there, the log says whose it is
	// and what to do, and whoever asked is told that alone.
	void MakeWorkFolder(const std::filesystem::path& Folder);
	// The files of a database that is gone get a name of the manager's making, which no database has: should they not all be
	// deleted now, a later piece of work does it. Gives the folder they are in then, the same when one of them is held open.
	std::filesystem::path PutFilesAside(const Server::FServerSettings& Options, const std::string& Database);
	// Why no new database may be called this; empty: one may.
	std::string WhyNotNew(const Server::FServerSettings& Options, const std::string& Name);

	// A folder for one piece of work in the passing folder, gone with it, and not swept away by another server before.
	struct FPassingFolder
	{
		std::filesystem::path Folder;

		explicit FPassingFolder(const Server::FServerSettings& Options);
		~FPassingFolder();
		FPassingFolder(const FPassingFolder&) = delete;
		FPassingFolder& operator=(const FPassingFolder&) = delete;
		FPassingFolder(FPassingFolder&&) = delete;
		FPassingFolder& operator=(FPassingFolder&&) = delete;

	private:
		std::jthread Renewing{}; // stopped after the folder is gone, which it does not make anew
	};

	// One piece of work, done while its server has the turn to change databases. Each of its methods does all of it before it
	// comes back, and throws, saying why, when it could not: then everything is as it was before.
	class FDatabaseWork
	{
	public:
		FDatabaseWork(const FWorkSetup& InSetup, FDatabaseServers& InServers, FDatabasesTurn& InTurn)
			: Setup(InSetup), Servers(InServers), Turn(InTurn), Tell(InTurn.Teller())
		{
		}
		FDatabaseWork(const FDatabaseWork&) = delete;
		FDatabaseWork& operator=(const FDatabaseWork&) = delete;
		FDatabaseWork(FDatabaseWork&&) = delete;
		FDatabaseWork& operator=(FDatabaseWork&&) = delete;
		~FDatabaseWork() = default;

		// A new one with nothing in it but its administrator.
		void Create(const std::string& Name, const std::string& Login, const std::string& Password) const;
		// Nobody works in `Source` while its records are copied. `bSilent`: the copy sends nothing to anybody.
		void Copy(const std::string& Source, const std::string& Name, bool bSilent) const;
		// People go on working meanwhile. `Keep` keeps the backup, which is in this file until it comes back.
		void Backup(const std::string& Source, bool bFiles, const std::function<void(const std::filesystem::path&)>& Keep) const;
		// `Bring` brings the backup to this file, once it is known that it may be brought back. `bCopy`: the one it was made of
		// lives on somewhere.
		void Restore(const std::function<void(const std::filesystem::path&)>& Bring, const std::string& Name, bool bCopy, bool bSilent) const;
		// For good, with its files. Those in a bucket that another database still reads are kept, and that is said.
		void Remove(const std::string& Name) const;

	private:
		class FHalfMade;
		[[nodiscard]] std::string Server() const; // the connection that is to no Strata
		void ClearLeftovers() const;
		void ShutOutRestoreUser(const std::vector<Core::FKeptDatabase>& Left) const;
		// Whose a database is that was never ready: made by this very work, left by one that was cut off, or one of those whose
		// removal was cut off as well, which cannot be asked where its files in a bucket are.
		enum class EUnready : uint8_t
		{
			OfThisWork,
			Left,
			HalfRemoved
		};
		// It goes, with the files this work brought for it, and those in a bucket that were its alone; what is kept is said in the log.
		void RemoveUnready(const std::string& Name, int64_t Number, std::chrono::seconds Patience, EUnready Whose) const;
		// Refuses a name a new database may not have, asked again now that the turn is this server's.
		void RefuseTaken(const std::string& Name) const;
		// Does `Act` with the turn held (FDatabasesTurn::WhileHeld), again each second for `Patience` while it throws
		// Core::FDatabaseBusy, and while the work may go on.
		void AskWhileBusy(std::chrono::seconds Patience, const std::function<void()>& Act) const;
		// Removes the database numbered `Number` (PostgreSQL's oid), asking again while PostgreSQL keeps it for somebody who is
		// still in it, for `Patience` at the most. `Then` (its files go) follows while the turn is held as it was for the
		// removal. Refuses when the database of the name is another by now, which it leaves as it is, with its files.
		void RemoveWhenLeft(const std::string& Name, int64_t Number, std::chrono::seconds Patience, const std::function<void()>& Then) const;
		// Opens the new database once and writes into it what is said. `Telling` is told now and then, and ends it by throwing.
		void Prepare(const std::string& Database, const std::string& Said, const FTellProgress& Telling) const;
		// Runs a program of PostgreSQL's as `Options` reach it. `Watch` is asked now and then, and ends it by throwing: without
		// one, only work that is to stop does. With no `Database` it connects to none.
		void RunPostgres(const std::string& Program, const Server::FServerSettings& Options, const std::string& Database, const std::vector<std::string>& Words, const std::function<void()>& Watch = {}) const;
		void RefuseWithoutRestoreUser() const;
		// `Most`: how many bytes the database may have by then. `Telling`: as for Prepare().
		void BringRecords(const std::string& Database, int64_t Number, const std::filesystem::path& Records, int64_t Most, const FTellProgress& Telling) const;

		const FWorkSetup& Setup;
		FDatabaseServers& Servers;
		FDatabasesTurn& Turn;
		const FTellProgress Tell;
	};

} // namespace Strata::Databases
