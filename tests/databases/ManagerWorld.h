// What the tests of the database manager share: folders of their own, and a front door with a manager on the tests' PostgreSQL.
#pragma once

#include "basics/Crypto.h"
#include "databases/DatabaseManager.h"
#include "databases/DatabaseNames.h"
#include "databases/DatabasesWorld.h"
#include "databases/FrontDoor.h"
#include "storage/PostgresDatabases.h"

#include <miniz.h>

#include <fstream>
#include <iterator>

namespace FileSystem = std::filesystem;
inline const std::string Master = "twelve letters and more";

inline std::string TextOf(const FileSystem::path& File)
{
	std::ifstream In(File, std::ios::binary);
	return {std::istreambuf_iterator<char>(In), {}};
}
inline void WriteText(const FileSystem::path& File, const std::string& Text)
{
	FileSystem::create_directories(File.parent_path());
	std::ofstream(File, std::ios::binary) << Text;
}

// A zip with these files in it.
inline void WriteZip(const FileSystem::path& To, const std::vector<std::pair<std::string, std::string>>& Files)
{
	mz_zip_archive Zip{};
	CHECK(mz_zip_writer_init_heap(&Zip, 0, 0) == MZ_TRUE);
	for (const auto& [Name, Text] : Files)
	{
		CHECK(mz_zip_writer_add_mem(&Zip, Name.c_str(), Text.data(), Text.size(), MZ_BEST_SPEED) == MZ_TRUE);
	}
	void* Data = nullptr;
	size_t Size = 0;
	CHECK(mz_zip_writer_finalize_heap_archive(&Zip, &Data, &Size) == MZ_TRUE);
	WriteText(To, {static_cast<const char*>(Data), Size});
	mz_free(Data);
	mz_zip_writer_end(&Zip);
}

// A folder of a test's own, gone after it.
struct FOwnFolder
{
	FileSystem::path Path;
	explicit FOwnFolder(const std::string& Name)
		: Path(OwnTempPath(Name))
	{
		FileSystem::create_directories(Path);
	}
	~FOwnFolder()
	{
		std::error_code Ignored;
		FileSystem::remove_all(Path, Ignored);
	}
	FOwnFolder(const FOwnFolder&) = delete;
	FOwnFolder& operator=(const FOwnFolder&) = delete;
};

// A PostgreSQL user who may make databases and nothing more (or a superuser), a front door with a manager, and everything gone
// afterwards.
struct FManagedWorld
{
	std::string Before = NameOnServer("");
	std::string User = Before + "owner";
	FOwnFolder Own{"managed"};
	bool bNoneWanted = false;
	Strata::Databases::FWorkSetup Work; // how the manager works
	std::shared_ptr<Strata::Databases::FDatabaseServers> Servers;
	std::shared_ptr<Strata::Databases::FDatabaseManager> Manager;
	Strata::Server::FServer Door;
	Strata::Server::FHeaders Pass;

	explicit FManagedWorld(bool bSuperuser = false);
	~FManagedWorld();
	FManagedWorld(const FManagedWorld&) = delete;
	FManagedWorld& operator=(const FManagedWorld&) = delete;

	// What connects as that user, to the database every PostgreSQL server has.
	std::string AsUser() const;
	// Every database the user has, and those of them with a name an address can open.
	FStrings AllOfUser() const;
	FStrings Names() const;

	Strata::Server::FReply Send(const std::string& Host, const std::string& Method, const std::string& Path, const std::string& Body, Strata::Server::FHeaders Who, const std::string& Kind = "application/json");
	FJsonDoc Ask(const std::string& Host, const std::string& Method, const std::string& Path, const FJsonDoc& Body = nullptr);
	// Asks for a piece of work and waits for its end; gives what it came to, or why it was not begun.
	FJsonDoc Do(const std::string& What, FJsonDoc Body);
	// Who logged in there.
	Strata::Server::FHeaders Enter(const std::string& Company, const std::string& Login, const std::string& Password);
};
