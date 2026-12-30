// The files of a database, outside of it: brought beside a copy, and put into a backup and taken out again. A backup is a zip
// with three things in it: manifest.json, which says what it is of; records.dump, as PostgreSQL's pg_dump writes it; and, with
// files, filestore/ as it is in data_dir.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace Strata::Databases
{

	// Told how far a long piece of work is (of `Of` bytes, 0 while that is not known). It throws when the work is to stop.
	using FTellProgress = std::function<void(uint64_t Done, uint64_t Of)>;

	// Gives a file a second name; false on a disk whose files have one name each.
	using FLinkFile = std::function<bool(const std::filesystem::path& File, const std::filesystem::path& Name)>;
	bool LinkFile(const std::filesystem::path& File, const std::filesystem::path& Name) noexcept;
	// Brings every file below `From` that is not below `To` yet there too, and again one that has grown since: somebody was
	// still adding it. A file is never changed once it is whole, so the two share it where the disk can do that (`Link`), and it
	// takes neither time nor room.
	void BringFiles(const std::filesystem::path& From, const std::filesystem::path& To, const FTellProgress& Tell, const FLinkFile& Link = LinkFile);
	// Everything below a folder, and the folder itself, is on the disk under its name; throws when it is not.
	void FoldersToDisk(const std::filesystem::path& Folder);

	// How much of a disk is left free by what a backup brings: with a full one PostgreSQL stops, and every database with it.
	inline constexpr double KeptFree = 0.05;
	// Throws unless the disk of `Folder`, which is there, has room for `Wanted` bytes more and that share of it stays free.
	void RefuseWithoutRoom(const std::filesystem::path& Folder, uint64_t Wanted, double Share);

	struct FBackupOf
	{
		std::string Database, Made; // its name, and when
		std::filesystem::path Dump;
		std::filesystem::path Files; // empty: without them
	};
	void WriteBackup(const std::filesystem::path& To, const FBackupOf& What, const FTellProgress& Tell);

	// Takes a backup apart: the records to the file `Dump`, files below `Files`. `bCopy`: the one it was made of may live on, so the
	// files keep the mark that says whose they were, and the new database takes an id of its own. Throws, saying what is wrong, when
	// it is no backup of Strata's or there is no room for it with the share `Share` of the disk left free.
	void ReadBackup(const std::filesystem::path& From, const std::filesystem::path& Dump, const std::filesystem::path& Files, bool bCopy, const FTellProgress& Tell, double Share = KeptFree);

	// Whether a name within filestore/ is one a database's files have: anything else in a backup would be a path somebody made up.
	bool IsFilePlace(const std::string& Name);

	// The line of a PostgreSQL password file (pgpass) that gives `Password` to any server, port, database and login, its `:`
	// and `\` written as that file wants them. Through a file the password's bytes reach pg_dump as they are; through the
	// environment Windows gives them in the alphabet of the computer's country (339). Throws for a line break, which no such
	// line can hold.
	std::string PasswordFileLine(const std::string& Password);

} // namespace Strata::Databases
