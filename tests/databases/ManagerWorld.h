// What the tests of the database manager share: folders of their own, and a front door with a manager on the tests' PostgreSQL.
#pragma once

#include "basics/Crypto.h"
#include "basics/OpenFile.h"
#include "databases/DatabaseManager.h"
#include "databases/DatabaseNames.h"
#include "databases/DatabasesWorld.h"
#include "databases/FrontDoor.h"
#include "storage/PostgresDatabases.h"

#include <miniz.h>

#include <fstream>
#include <iterator>
#include <mutex>

namespace FileSystem = std::filesystem;
inline constexpr FFixedText Master = "twelve letters and more";

inline std::string TextOf(const FileSystem::path& File)
{
	std::ifstream In(File, std::ios::binary);
	return {std::istreambuf_iterator<char>(In), {}};
}
inline void WriteText(const FileSystem::path& File, const std::string& Text)
{
	const FileSystem::path Folder = Strata::Core::OfAnyLength(File.parent_path()); // a file's place may be past the 259 letters Windows opens
	FileSystem::create_directories(Folder);
	std::ofstream Out(Folder / File.filename(), std::ios::binary);
	Out << Text;
	Out.close();
	CHECK(!Out.fail());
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
		DropFolder(Path);
	}
	FOwnFolder(const FOwnFolder&) = delete;
	FOwnFolder& operator=(const FOwnFolder&) = delete;
	FOwnFolder(FOwnFolder&&) = delete;
	FOwnFolder& operator=(FOwnFolder&&) = delete;
};

// A PostgreSQL user who may make databases and nothing more (or a superuser), gone afterwards with all its databases.
struct FOwnUser
{
	std::string Before = NameOnServer("");
	std::string User = Before + "owner";
	std::string Restoring = Before + "restore"; // whom backups are brought back as

	explicit FOwnUser(bool bSuperuser = false) noexcept(false);
	~FOwnUser();
	FOwnUser(const FOwnUser&) = delete;
	FOwnUser& operator=(const FOwnUser&) = delete;
	FOwnUser(FOwnUser&&) = delete;
	FOwnUser& operator=(FOwnUser&&) = delete;

	// What connects as that user, or as `Whom`, to the database every PostgreSQL server has.
	[[nodiscard]] std::string AsUser(const std::string& Whom = "") const;
	// Settings that reach PostgreSQL as that user.
	void Into(Strata::Server::FServerSettings& Options) const;
	// Every database the user has but the manager's own.
	[[nodiscard]] FStrings AllOfUser() const;
};

// That, and a front door with a manager.
struct FManagedWorld : FOwnUser
{
	FOwnFolder Own{"managed"};
	bool bNoneWanted = false;
	mutable std::mutex Writing{};
	FStrings Written{};                   // what the manager wrote down of who did what
	Strata::Databases::FWorkSetup Work{}; // how the manager works
	std::shared_ptr<Strata::Databases::FDatabaseServers> Servers{};
	std::shared_ptr<Strata::Databases::FDatabaseManager> Manager{};
	Strata::Server::FServer Door{};
	Strata::Server::FHeaders Key{}, Pass{}; // what this computer's browser sends, and with the master password given as well

	explicit FManagedWorld(bool bSuperuser = false) noexcept(false);
	~FManagedWorld();
	FManagedWorld(const FManagedWorld&) = delete;
	FManagedWorld& operator=(const FManagedWorld&) = delete;
	FManagedWorld(FManagedWorld&&) = delete;
	FManagedWorld& operator=(FManagedWorld&&) = delete;

	// Those of the user's databases with a name an address can open.
	FStrings Names() const;

	Strata::Server::FReply Send(const std::string& Host, const std::string& Method, const std::string& Path, const std::string& Body, Strata::Server::FHeaders Who, const std::string& Kind = "application/json") const;
	FJsonDoc Ask(const std::string& Host, const std::string& Method, const std::string& Path, const FJsonDoc& Body = nullptr) const;
	// Asks for a piece of work and waits for its end; gives what it came to, or why it was not begun.
	FJsonDoc Do(const std::string& What, FJsonDoc Body) const;
	// The backup made last, as a browser fetches it with a word: a new one, or `Word`.
	Strata::Server::FReply Fetch(const std::string& Word = "") const;
	// Gives the master password, for a new pass.
	void EnterManager();
	// Whether the manager wrote down a line that says this of this computer.
	bool WroteDown(const std::string& Happened) const;
	// Who logged in there.
	Strata::Server::FHeaders Enter(const std::string& Company, const std::string& Login, const std::string& Password) const;
};
