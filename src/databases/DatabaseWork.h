// What is done with whole databases: made, copied, backed up, brought back, removed. A new one has a name no address opens
// until it is ready, so that nobody ever gets into half of one; what was left half made is cleared away.
#pragma once

#include "databases/DatabaseFiles.h"
#include "databases/DatabaseServers.h"
#include "server/ServerSettings.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Strata::Databases
{

	struct FWorkSetup
	{
		Server::FServerSettings Options; // how PostgreSQL is reached, and where files are kept
		std::filesystem::path Program;   // strata itself
		// The words it makes a database ready with (src/commands/PrepareDatabase.cpp).
		std::function<std::vector<std::string>(const std::string& Database)> Words;
	};

	// Where the files of a database are: one folder of the file store, or an error for a name that would be another.
	std::filesystem::path FilesOf(const Server::FServerSettings& Options, const std::string& Database);
	// Where backups are put until they were fetched, and what is being put together or taken apart.
	std::filesystem::path PassingFolder(const Server::FServerSettings& Options);
	// Why no new database may be called this; empty: one may.
	std::string WhyNotNew(const Server::FServerSettings& Options, const std::string& Name);

	// One piece of work. Each of its methods does all of it before it comes back, and throws, saying why, when it could not: then
	// everything is as it was before.
	class FDatabaseWork
	{
	public:
		FDatabaseWork(const FWorkSetup& InSetup, FDatabaseServers& InServers, FTellProgress InTell)
			: Setup(InSetup), Servers(InServers), Tell(std::move(InTell))
		{
		}

		// A new one with nothing in it but its administrator.
		void Create(const std::string& Name, const std::string& Login, const std::string& Password) const;
		// Nobody works in `Source` while its records are copied. `bSilent`: the copy sends nothing to anybody.
		void Copy(const std::string& Source, const std::string& Name, bool bSilent) const;
		// People go on working meanwhile.
		void Backup(const std::string& Source, bool bFiles, const std::filesystem::path& To) const;
		// `bCopy`: the one it was made of lives on somewhere.
		void Restore(const std::filesystem::path& From, const std::string& Name, bool bCopy, bool bSilent) const;
		// For good, with its files. Those in a bucket that another database still reads are kept, and that is said.
		void Remove(const std::string& Name) const;

	private:
		class FHalfMade;
		std::string Server() const; // the connection that is to no Strata
		void ClearLeftovers() const;
		// A database that was never ready goes, with its files; what is kept of them is said in the log. One half removed (its
		// removal was cut off) cannot be asked where its files in a bucket are.
		void RemoveUnready(const std::string& Name, bool bHalfRemoved = false) const;
		// Opens the new database once and writes into it what is said.
		void Prepare(const std::string& Database, const std::string& Said) const;
		void RunPostgres(const std::string& Program, const std::string& Database, const std::vector<std::string>& Words) const;

		const FWorkSetup& Setup;
		FDatabaseServers& Servers;
		const FTellProgress Tell;
	};

} // namespace Strata::Databases
