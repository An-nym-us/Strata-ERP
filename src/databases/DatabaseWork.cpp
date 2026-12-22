// Making, copying, backing up, bringing back and removing databases (DatabaseWork.h).
#include "databases/DatabaseWork.h"

#include "basics/ChildProcess.h"
#include "basics/Crypto.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "databases/DatabaseNames.h"
#include "records/Files.h"
#include "server/BucketStore.h"
#include "server/ServerReply.h"
#include "storage/PostgresDatabases.h"
#include "Strata/Sdk.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <iostream>
#include <optional>

namespace Strata::Databases
{

	namespace
	{
		namespace FileSystem = std::filesystem;
		using Server::ConnectionOf;

		// How the name of a database begins that is not ready: a space is in no name an address opens.
		constexpr std::string_view Unready = "making ";

		constexpr size_t MadeUpBytes = 8;

		std::string MadeUpName()
		{
			return std::string(Unready) + Core::Crypto::Hex(Core::Crypto::RandomBytes(MadeUpBytes));
		}

		// Whether a text is `Size` digits of Crypto::Hex, small letters and all.
		bool IsHexOf(std::string_view Text, size_t Size)
		{
			return Text.size() == Size && std::ranges::all_of(Text, [](unsigned char Letter)
			{ return std::isxdigit(Letter) && !std::isupper(Letter); });
		}

		// Whether a database is one MadeUpName named, and none other that begins the same: anyone who may make databases as
		// Strata's PostgreSQL user can make "making /../../x", whose files would be a folder outside the file store.
		bool IsMadeUpName(std::string_view Name)
		{
			return Name.starts_with(Unready) && IsHexOf(Name.substr(Unready.size()), MadeUpBytes * 2);
		}

		// A folder for one piece of work, gone with it.
		struct FPassing
		{
			FileSystem::path Folder;

			explicit FPassing(const Server::FServerSettings& Options)
				: Folder(PassingFolder(Options) / Core::PathFrom(MadeUpName()))
			{
				Core::MakePrivateFolder(Folder); // records of everybody pass here; it makes the folders above it too
			}
			~FPassing()
			{
				std::error_code Ignored;
				FileSystem::remove_all(Folder, Ignored);
			}
			FPassing(const FPassing&) = delete;
			FPassing& operator=(const FPassing&) = delete;
		};

		// When something in a folder, or the file, was last changed: a backup under way writes into it all the time.
		FileSystem::file_time_type LastChanged(const FileSystem::path& Path)
		{
			std::error_code Problem;
			FileSystem::file_time_type Last = FileSystem::last_write_time(Path, Problem);
			for (FileSystem::recursive_directory_iterator Below(Path, Problem), End; !Problem && Below != End; Below.increment(Problem))
			{
				Last = std::max(Last, Below->last_write_time(Problem));
			}
			return Last;
		}

		// review: the passing folder may be shared by several servers, and a backup or a restore of another may be under way in
		// it without the databases lock: only what Strata named and nothing changed in for a day is taken away (S41)
		void SweepPassing(const Server::FServerSettings& Options)
		{
			const FileSystem::file_time_type Before = FileSystem::file_time_type::clock::now() - std::chrono::hours(24);
			std::error_code Problem;
			for (FileSystem::directory_iterator Entry(PassingFolder(Options), Problem), End; !Problem && Entry != End; Entry.increment(Problem))
			{
				const std::string Name = Core::Utf8Of(Entry->path().filename());
				const bool bStrata = IsMadeUpName(Name) || IsHexOf(Name, 32); // a work's folder, or a backup or an upload
				if (bStrata && LastChanged(Entry->path()) < Before)
				{
					std::error_code Ignored; // one still open stays until the next time
					FileSystem::remove_all(Entry->path(), Ignored);
				}
			}
		}

		// A database's files in the bucket, as read before it goes: the name they are under, what its mark there says when the
		// name is the database's own, and another database that still reads them (empty: none does).
		struct FBucketName
		{
			std::string Own, Mark, ReadBy;
		};

		// Whether a database still reads files under the name `Own`: it is its own still (a copy that was not opened yet), or a
		// name of before whose files it has not all brought over.
		bool StillReads(const Core::FFilesPlace& Other, const std::string& Own, const std::string& Bucket)
		{
			const std::vector<std::string> Before = Core::Split(Other.Before, ',');
			return Other.Own == Own || (std::ranges::find(Before, Own) != Before.end() && Other.Home != Server::BucketHomeName(Bucket, Other.Own));
		}

		// What of a database is in the bucket; nothing without a bucket, or when it never had a name there.
		// speed: a connection to each database of the server, whenever one is removed
		std::optional<FBucketName> BucketNameOf(const Server::FServerSettings& Options, const std::string& Name)
		{
			const std::optional<Core::FFilesPlace> Place = Options.Bucket.Address.empty() ? std::nullopt : Core::ReadFilesPlace(ConnectionOf(Options, Name));
			if (!Place || !Core::IsDatabaseId(Place->Own))
			{
				return std::nullopt;
			}
			FBucketName Out{Place->Own, Place->Fingerprint, ""};
			for (const Core::FKeptDatabase& Other : Core::ListDatabases(ConnectionOf(Options, "postgres")))
			{
				// One half removed reads nothing any more, and cannot be opened.
				const std::optional<Core::FFilesPlace> Theirs = Other.Name == Name || Other.bHalfRemoved ? std::nullopt : Core::ReadFilesPlace(ConnectionOf(Options, Other.Name));
				if (Theirs && StillReads(*Theirs, Out.Own, Options.Bucket.Bucket))
				{
					Out.ReadBy = Other.Name;
					// untested: without it, only more databases are read
					break;
				}
			}
			return Out;
		}

		// Deletes a removed database's files in the bucket, after it went; says what is left of them.
		// review: only under a name it marked itself, and none that another database of this server still reads; a copy on
		// another PostgreSQL server that shares the bucket, or a backup without files brought back later, is not seen
		std::string RemoveBucketName(const Server::FServerSettings& Options, const std::optional<FBucketName>& Name)
		{
			if (!Name)
			{
				return "";
			}
			const std::string Where = Name->Own + "/ in the bucket " + Options.Bucket.Bucket;
			try
			{
				const Server::FBucket Bucket(Options.Bucket);
				if (!Server::IsNameMarkedBy(Bucket, Name->Own, Name->Mark))
				{
					return ""; // another database's: none of this one's files are there
				}
				if (!Name->ReadBy.empty())
				{
					return "its files are kept under " + Where + ", as the database " + Name->ReadBy + " still reads them: they can be deleted there by hand once its daily clean-up has brought them over";
				}
				Server::DeleteDatabaseName(Bucket, Name->Own);
				return "";
			}
			catch (const std::exception& Problem)
			{
				return "not all of its files: what is under " + Where + " can be deleted by hand (" + Problem.what() + ")";
			}
		}
	} // namespace

	FileSystem::path FilesOf(const Server::FServerSettings& Options, const std::string& Database)
	{
		// One folder of the file store, whatever the name: no other folder, and none that Windows makes the same as another's
		// by dropping a dot or a space at the end ("acme." is "acme" there).
		const bool bOneFolder = !Database.empty() && Database != "." && Database != ".." && Database.find_first_of("/\\:") == std::string::npos && !Database.ends_with('.') && !Database.ends_with(' ');
		if (!bOneFolder)
		{
			throw FError("'" + Database + "' cannot name a folder of the file store");
		}
		return Core::PathFrom(Options.DataFolder) / "filestore" / Core::PathFrom(Database);
	}

	FileSystem::path PassingFolder(const Server::FServerSettings& Options)
	{
		return Core::PathFrom(Options.DataFolder) / "passing";
	}

	std::string WhyNotNew(const Server::FServerSettings& Options, const std::string& Name)
	{
		if (const std::string Why = WhyNoName(Name); !Why.empty())
		{
			return Why;
		}
		if (!CanBeOpened(Options.DatabaseFilter, Name))
		{
			return "no web address would open a database of this name: dbfilter in strata.conf is " + Options.DatabaseFilter;
		}
		if (Core::IsDatabaseName(ConnectionOf(Options, "postgres"), Name))
		{
			return "there is a database called " + Name + " already";
		}
		if (FileSystem::exists(FilesOf(Options, Name)))
		{
			return "there are still files of an earlier database called " + Name + " on the server, in data_dir: move them away first";
		}
		return "";
	}

	// A database while it is made, with its files: gone again unless Finish() gave it its name.
	class FDatabaseWork::FHalfMade
	{
	public:
		explicit FHalfMade(const FDatabaseWork& InWork, const std::string& Source = "")
			: Work(InWork), Name(MadeUpName())
		{
			Core::MakeDatabase(Work.Server(), Name, Source);
		}
		~FHalfMade()
		{
			if (Name.empty()) // untested (always so): a finished one's made-up name is gone, which PostgreSQL would say
			{
				return;
			}
			try
			{
				Work.RemoveUnready(Name);
			}
			catch (const std::exception& Problem)
			{                                                                                                 // untested: the next piece of work clears it away
				std::cerr << "a database that is not ready could not be removed: " << Problem.what() << "\n"; // untested: as above
			}
		}
		FHalfMade(const FHalfMade&) = delete;
		FHalfMade& operator=(const FHalfMade&) = delete;

		const std::string& Called() const
		{
			return Name;
		}
		// The files come first: a database that is there has all of them.
		void Finish(const std::string& Final)
		{
			const FileSystem::path Old = FilesOf(Work.Setup.Options, Name), New = FilesOf(Work.Setup.Options, Final);
			const bool bFiles = FileSystem::exists(Old); // untested (always so): Prepare() leaves its mark in every new database
			if (bFiles)
			{
				FileSystem::rename(Old, New);
			}
			try
			{
				Core::RenameDatabase(Work.Server(), Name, Final);
			}
			catch (const FError&)
			{ // untested: another server gave the name meanwhile, which the lock keeps from happening
				if (bFiles)
				{
					FileSystem::rename(New, Old);
				}
				throw;
			}
			Name.clear(); // untested (always so): the made-up name is gone by now
			Work.Servers.Refresh();
		}

	private:
		const FDatabaseWork& Work;
		std::string Name; // empty once it is finished
	};

	std::string FDatabaseWork::Server() const
	{
		return ConnectionOf(Setup.Options, "postgres");
	}

	// What a server that was cut off in the middle of it left. Asked under the lock: nobody is working on any of them.
	void FDatabaseWork::ClearLeftovers() const
	{
		SweepPassing(Setup.Options);
		for (const Core::FKeptDatabase& One : Core::ListDatabases(Server()))
		{
			if (IsMadeUpName(One.Name)) // a name that only looks like one is somebody else's: left as it is
			{
				RemoveUnready(One.Name, One.bHalfRemoved);
			}
		}
	}

	void FDatabaseWork::RemoveUnready(const std::string& Name, bool bHalfRemoved) const
	{
		const std::optional<FBucketName> InBucket = bHalfRemoved ? std::nullopt : BucketNameOf(Setup.Options, Name);
		Core::RemoveDatabase(Server(), Name);
		FileSystem::remove_all(FilesOf(Setup.Options, Name));
		if (const std::string Kept = RemoveBucketName(Setup.Options, InBucket); !Kept.empty()) // untested: the log is for people to read
		{
			std::cerr << "strata: a database that was not ready is gone, but " << Kept << "\n";
		}
	}

	void FDatabaseWork::Prepare(const std::string& Database, const std::string& Said) const
	{
		const Core::FProgramResult Result = Core::RunToEnd(Setup.Program, Setup.Words(Database), {}, Said, [this]
		{ Tell(0, 0); return true; }); // untested: telling only lets a stopped server end it sooner
		if (Result.Code != 0)
		{
			throw FError("the new database could not be opened: " + (Result.Lines.empty() ? "its server said nothing" : Result.Lines.back()));
		}
	}

	// review: pg_dump and pg_restore get the password in a file of the server's alone, gone when they end, never among their
	// words, which others can read, nor in their environment, where Windows changes its letters (339).
	void FDatabaseWork::RunPostgres(const std::string& Program, const std::string& Database, const std::vector<std::string>& Words) const
	{
		const Server::FServerSettings& Options = Setup.Options;
		Core::FEnvironment Environment = {{"PGDATABASE", Database}};
		const FPassing Secret(Options);
		if (!Options.DatabasePassword.empty())
		{ // untested: the test PostgreSQL lets its login in without a password; the line is tested by itself
			Core::WritePrivateFile(Secret.Folder / "pgpass", PasswordFileLine(Options.DatabasePassword));
			Environment["PGPASSFILE"] = Core::Utf8Of(Secret.Folder / "pgpass");
			Environment["PGPASSWORD"] = ""; // one this program was given would come first; libpq reads the file when it is empty
		}
		for (const auto& [Name, Value] : {std::pair<std::string, std::string>{"PGHOST", Options.DatabaseHost}, {"PGPORT", Options.DatabasePort ? std::to_string(Options.DatabasePort) : ""}, {"PGUSER", Options.DatabaseUser}, {"PGSSLMODE", Options.DatabaseEncryption}})
		{
			if (!Value.empty())
			{
				Environment[Name] = Value;
			}
		}
		const Core::FProgramResult Result = Core::RunToEnd(Core::FindProgram(Program, Options.PostgresPrograms), Words, Environment, "", [this]
		{ Tell(0, 0); return true; }); // untested: as in Prepare()
		if (Result.Code != 0)
		{
			std::string Why;
			for (const std::string& Line : Result.Lines)
			{
				Why += (Why.empty() ? "" : "\n") + Line;
			}
			throw FError(Program + " did not go well: " + Why.substr(0, 2000));
		}
	}

	void FDatabaseWork::Create(const std::string& Name, const std::string& Login, const std::string& Password) const
	{
		const Core::FDatabasesLock Lock(Server());
		ClearLeftovers();
		FHalfMade Made(*this);
		Prepare(Made.Called(), Server::FJson{{"login", Login}, {"password", Password}}.dump());
		Made.Finish(Name);
	}

	void FDatabaseWork::Copy(const std::string& Source, const std::string& Name, bool bSilent) const
	{
		const Core::FDatabasesLock Lock(Server());
		ClearLeftovers();
		// Most of the files while people still work; those added since, which are few, while they cannot.
		const FileSystem::path Files = FilesOf(Setup.Options, Source);
		const FPassing Passing(Setup.Options);
		BringFiles(Files, Passing.Folder, Tell); // untested: of these two, either brings every file when none is added between them
		std::unique_ptr<FHalfMade> Made;
		{
			const FDatabaseServers::FPause Pause(Servers, Source, "this database is being copied: try again in a few minutes");
			Made = std::make_unique<FHalfMade>(*this, Source);
			BringFiles(Files, Passing.Folder, Tell); // untested: as above
		}
		BringFiles(Passing.Folder, FilesOf(Setup.Options, Made->Called()), Tell);
		Prepare(Made->Called(), Server::FJson{{"silent", bSilent}}.dump());
		Made->Finish(Name);
	}

	void FDatabaseWork::Backup(const std::string& Source, bool bFiles, const FileSystem::path& To) const
	{
		if (bFiles && !Setup.Options.Bucket.Address.empty())
		{
			throw FError("the files are in the bucket " + Setup.Options.Bucket.Bucket + ", which is backed up by itself: make this backup without files");
		}
		// Taken as for a copy: no other server renames or removes the database while it is read (F26).
		const Core::FDatabasesLock Lock(Server());
		const FPassing Passing(Setup.Options);
		const FileSystem::path Files = FilesOf(Setup.Options, Source), Held = Passing.Folder / "files";
		if (bFiles)
		{                                  // before and after the records, so that none a record names is missing
			BringFiles(Files, Held, Tell); // untested: of these two, either brings every file when none is added between them
		}
		// Not which transactions changed something: those are numbers of this PostgreSQL server alone.
		RunPostgres("pg_dump", Source, {"--format=custom", "--no-owner", "--no-privileges", "--no-password", "--exclude-table-data=strata_change", "--file=" + Core::Utf8Of(Passing.Folder / "records")});
		if (bFiles)
		{
			BringFiles(Files, Held, Tell); // untested: as above
		}
		FBackupOf What{Source, FDatetimeValue::Now().ToString(), Passing.Folder / "records", {}};
		if (bFiles)
		{
			FileSystem::create_directories(Held); // there may be none
			What.Files = Held;
		}
		WriteBackup(To, What, Tell);
	}

	// review: what is in a backup runs as the PostgreSQL user of this Strata. A user that can start programs or reach files on
	// PostgreSQL's computer could be made to by it, so none may bring one back; that any other can still reach the databases
	// it owns is said on the screen.
	void FDatabaseWork::Restore(const FileSystem::path& From, const std::string& Name, bool bCopy, bool bSilent) const
	{
		if (Core::ReachesServerComputer(Server()))
		{
			throw FError("Strata uses a superuser of PostgreSQL, or a user that may make roles, start programs or read and write files on its computer, which a backup could make do anything there. Give it a user of its own in db_user (createuser --createdb), then bring the backup back");
		}
		const Core::FDatabasesLock Lock(Server());
		ClearLeftovers();
		const FPassing Passing(Setup.Options);
		FHalfMade Made(*this);
		ReadBackup(From, Passing.Folder / "records", FilesOf(Setup.Options, Made.Called()), bCopy, Tell);
		RunPostgres("pg_restore", Made.Called(), {"--exit-on-error", "--no-owner", "--no-privileges", "--no-password", "--dbname=" + Made.Called(), Core::Utf8Of(Passing.Folder / "records")});
		Prepare(Made.Called(), Server::FJson{{"silent", bSilent}}.dump());
		Made.Finish(Name);
	}

	void FDatabaseWork::Remove(const std::string& Name) const
	{
		const Core::FDatabasesLock Lock(Server());
		std::optional<FBucketName> InBucket;
		if (std::ranges::any_of(Core::ListDatabases(Server()), [&](const Core::FKeptDatabase& One)
		{ return One.Name == Name && One.bHalfRemoved; }))
		{ // its removal was cut off: no server has it, and where its files in a bucket are cannot be read any more
			Core::RemoveDatabase(Server(), Name);
		}
		else
		{
			FDatabaseServers::FPause Pause(Servers, Name, "this database is being removed");
			InBucket = BucketNameOf(Setup.Options, Name); // what is in the database, read before it goes
			Core::RemoveDatabase(Server(), Name);
			Pause.StayPaused();
			Servers.Refresh();
		}
		std::error_code Problem;
		FileSystem::remove_all(FilesOf(Setup.Options, Name), Problem);
		const std::string Kept = RemoveBucketName(Setup.Options, InBucket);
		if (Problem)
		{
			throw FError("the database is gone, but not all of its files: " + Core::Utf8Of(FilesOf(Setup.Options, Name)) + " can be deleted by hand"); // untested: a file another program holds open
		}
		if (!Kept.empty())
		{
			throw FError("the database is gone, but " + Kept);
		}
	}

} // namespace Strata::Databases
