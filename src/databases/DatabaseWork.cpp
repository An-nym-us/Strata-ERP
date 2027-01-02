// Making, copying, backing up, bringing back and removing databases (DatabaseWork.h).
#include "Strata/Sdk.h"
#include "databases/DatabaseFiles.h"
#include "databases/DatabaseWork.h"
#include "databases/DatabasesTurn.h"
#include "records/FilePlace.h"
#include "server/BucketRequest.h"
#include "server/ServerSettings.h"

#include "basics/ChildProcess.h"
#include "basics/Crypto.h"
#include "basics/OpenFile.h"
#include "basics/OutsideText.h"
#include "basics/Repeating.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "basics/WithoutThrowing.h"
#include "databases/DatabaseNames.h"
#include "records/Files.h"
#include "server/BucketStore.h"
#include "server/ServerReply.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresDatabases.h"
#include "storage/PostgresRestoring.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <vector>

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

		// Whether a database is one MadeUpName named, and none other that begins the same: anyone who may make databases as
		// Strata's PostgreSQL user can make "making /../../x", whose files would be a folder outside the file store.
		bool IsMadeUpName(std::string_view Name)
		{
			return Name.starts_with(Unready) && Core::Crypto::IsHexOf(Name.substr(Unready.size()), MadeUpBytes * 2);
		}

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

		// Takes away what is in a folder and is Strata's to take, as `IsOurs` says of its name.
		// review: the folder may be shared by several servers, and the work of another may be under way in it: only what
		// Strata named and nothing changed in for a day goes (S41); what is worked in is kept from that by KeepUnswept
		void SweepFolder(const FileSystem::path& Folder, const std::function<bool(const std::string& Name)>& IsOurs)
		{
			const FileSystem::file_time_type Before = FileSystem::file_time_type::clock::now() - std::chrono::hours(24);
			std::error_code Problem;
			for (FileSystem::directory_iterator Entry(Core::OfAnyLength(Folder), Problem), End; !Problem && Entry != End; Entry.increment(Problem))
			{
				if (IsOurs(Core::Utf8Of(Entry->path().filename())) && LastChanged(Entry->path()) < Before)
				{
					std::error_code Ignored; // one still open stays until the next time
					FileSystem::remove_all(Entry->path(), Ignored);
				}
			}
		}

		// Says every few seconds that a folder is still worked in, for as long as the thread lives: PostgreSQL may be at one
		// table for more than a day, in which nothing in the folder changes, and a server on a copy of the whole PostgreSQL
		// server, which cannot see this one's turn, would sweep it away (SweepFolder).
		std::jthread KeepUnswept(const FileSystem::path& Folder)
		{
			return std::jthread([Place = FileSystem::path(Folder)](const std::stop_token& Asked)
			{
				Core::RepeatUntilStopped(Asked, TurnRenewed, [&]() noexcept
				{
					std::error_code Ignored; // there is none yet, or it has its last name by now
					FileSystem::last_write_time(Place, FileSystem::file_time_type::clock::now(), Ignored);
				});
			});
		}

		// Where the files of a database are, as read before it goes: its claim to their place, the places it read before, and
		// another database that still reads them in the bucket (empty: none does).
		struct FGoingFiles
		{
			Core::FPlaceOwner Owner{};
			std::vector<std::string> Before{};
			std::string ReadBy{};
		};

		// What PostgreSQL's database `Name` says of where its files are; nothing for one it lets nobody in (left half removed,
		// or closed to this user), which is said in the log.
		std::optional<Core::FFilesPlace> PlaceIfReadable(const Server::FServerSettings& Options, const std::string& Name, bool& bRead)
		{
			try
			{
				bRead = true;
				return Core::ReadFilesPlace(ConnectionOf(Options, Name));
			}
			catch (const FError& Problem)
			{
				bRead = false;
				std::cerr << "strata: where the files of the database " << Name << " are could not be read: " << Core::ForLog(Problem) << "\n";
				return std::nullopt;
			}
		}

		// Whether a database still reads files under the name `Own`: it is its own still (a copy that was not opened yet), or a
		// name of before whose files it has not all brought over.
		bool StillReads(const Core::FFilesPlace& Other, const std::string& Own, const std::string& Bucket)
		{
			const std::vector<std::string> Before = Core::Split(Other.Before, ',');
			return Other.Own == Own || (std::ranges::find(Before, Own) != Before.end() && Other.Home != Server::BucketHomeName(Bucket, Other.Own) && Other.Apart != Other.Own);
		}

		// What a database says of its files; nothing when it never had a place for them.
		// speed: with a bucket, a connection to each database of the server, whenever one is removed
		// review: a database that cannot be read is removed all the same, with its files kept (an owner without a name); another
		// that cannot be read is taken to read them still
		std::optional<FGoingFiles> GoingFilesOf(const Server::FServerSettings& Options, const std::string& Name)
		{
			bool bRead = true;
			const std::optional<Core::FFilesPlace> Place = PlaceIfReadable(Options, Name, bRead);
			if (!bRead)
			{
				return FGoingFiles{};
			}
			if (!Place || !Core::IsDatabaseId(Place->Own))
			{
				return std::nullopt;
			}
			FGoingFiles Out{.Owner = {.Own = Place->Own, .Fingerprint = Place->Fingerprint, .Running = Place->Running, .Claim = Core::FPlaceClaim::Read(Place->Claim)}, .Before = Core::Split(Place->Before, ','), .ReadBy = ""};
			std::erase_if(Out.Before, [](const std::string& One) noexcept
			{ return !Core::IsDatabaseId(One); });
			for (const Core::FKeptDatabase& Other : Options.Bucket.Address.empty() ? std::vector<Core::FKeptDatabase>() : Core::ListDatabases(ConnectionOf(Options, "postgres")))
			{
				// One half removed reads nothing any more, and cannot be opened.
				const std::optional<Core::FFilesPlace> Theirs = Other.Name == Name || Other.bHalfRemoved ? std::nullopt : PlaceIfReadable(Options, Other.Name, bRead);
				if (!bRead || (Theirs && StillReads(*Theirs, Out.Owner.Own, Options.Bucket.Bucket)))
				{
					Out.ReadBy = Other.Name;
					// untested: without it, only more databases are read
					break;
				}
			}
			return Out;
		}

		// Deletes a removed database's files in the bucket, after it went; says what is left of them.
		// review: only under a name that is its own beyond doubt (Core::WhyFilesStay), and none that another database still reads.
		// Of those that never opened (a copy just made) only the databases of this PostgreSQL user are seen; one that was opened
		// has left its note. A backup without files that is brought back later finds none of them.
		std::string RemoveBucketName(const Server::FServerSettings& Options, const std::optional<FGoingFiles>& Files)
		{
			if (!Files || Options.Bucket.Address.empty())
			{
				return "";
			}
			if (Files->Owner.Own.empty())
			{
				return "its files in the bucket " + Options.Bucket.Bucket + ", if it had any, are kept: under which name nobody knows, as it could not be read";
			}
			const std::string Where = Files->Owner.Own + "/ in the bucket " + Options.Bucket.Bucket;
			try
			{
				const auto Bucket = std::make_shared<const Server::FBucket>(Options.Bucket);
				const auto Notes = Server::NotesInBucket(Bucket);
				if (!Core::IsMarkedLike(*Notes, Files->Owner))
				{
					return ""; // another database's: none of this one's files are there
				}
				const std::string Why = Files->ReadBy.empty() ? Core::WhyFilesStay(*Notes, Files->Owner) : "the database " + Files->ReadBy + " still reads them until its server has brought them over";
				if (!Why.empty())
				{
					return "its files are kept under " + Where + ": " + Why + ". Delete them there by hand once nobody needs them";
				}
				Server::DeleteDatabaseName(*Bucket, Files->Owner.Own);
				Core::ForgetReader(*Notes, Files->Owner.Own, Files->Before);
				return "";
			}
			catch (const std::exception& Problem)
			{
				return "not all of its files: what is under " + Where + " can be deleted by hand (" + Problem.what() + ")";
			}
		}

		// Says in the folders of before that came beside a database just made that their files are its alone: when it deletes a
		// file, it goes there too (records/FilePlace.h).
		void SayCopied(const Server::FServerSettings& Options, const std::string& Name)
		{
			const std::optional<Core::FFilesPlace> Place = Core::ReadFilesPlace(ConnectionOf(Options, Name));
			const FileSystem::path Folder = FilesOf(Options, Name);
			for (const std::string& One : Core::Split(Place ? Place->Before : "", ','))
			{
				if (Core::IsDatabaseId(One) && FileSystem::exists(Folder / One))
				{
					std::ignore = Core::NotesInFolder(Core::Utf8Of(Folder))->Make(One, Core::CopiedNote, "the files here were brought beside a copy of their database, and are the copy's alone\n");
				}
			}
		}

		// Whether any file of a record is below a folder, and not only marks and empty folders.
		bool HoldsFiles(const FileSystem::path& Folder)
		{
			std::error_code None;
			return FileSystem::is_directory(Folder, None) && std::ranges::any_of(FileSystem::recursive_directory_iterator(Folder), [](const FileSystem::directory_entry& One)
			{ return Core::IsFileKey(Core::Utf8Of(One.path().filename())); });
		}

		// Deletes the places in a removed database's folder that were its alone, and the folder once nothing of another's is in
		// it; says what is left. None: it was half removed, and cannot be asked any more what is its own.
		// review: a copy of the whole PostgreSQL server started with the same data_dir has its places in the same folder. Any that
		// is not this database's beyond doubt stays (Core::WhyPlaceStays), and with it what lies in the folder itself from before
		// there were places. Only with a bucket the own place goes without that question when no file is in it: a mark may be left
		// there, and a new database is to have the name.
		std::string RemovePlaces(const Server::FServerSettings& Options, const std::string& Name, const std::optional<FGoingFiles>& Files)
		{
			std::string Kept;
			const FileSystem::path Folder = FilesOf(Options, Name);
			const FGoingFiles Of = Files.value_or(FGoingFiles());
			if (!FileSystem::exists(Folder))
			{
				return Kept;
			}
			const auto Notes = Core::NotesInFolder(Core::Utf8Of(Folder));
			std::vector<FileSystem::path> Going;
			for (const FileSystem::directory_entry& One : FileSystem::directory_iterator(Folder))
			{
				const std::string Place = Core::Utf8Of(One.path().filename());
				if (!Core::IsDatabaseId(Place))
				{
					continue;
				}
				const bool bOnlyMarked = Place == Of.Owner.Own && !Options.Bucket.Address.empty() && !HoldsFiles(One.path());
				const std::string Why = bOnlyMarked ? "" : Core::WhyPlaceStays(*Notes, Place, Of.Owner, Of.Before);
				if (Why.empty())
				{
					Going.push_back(One.path());
				}
				else
				{
					Kept.append(Kept.empty() ? "under " : "; under ").append(Place).append(", ").append(Why);
				}
			}
			if (Kept.empty() && Files && Of.Owner.Own.empty() && HoldsFiles(Folder))
			{ // in the folder itself, from before there were places
				Kept = "whether another reads them nobody knows, as the database could not be read";
			}
			// review: only a folder of which nothing stays gets a made-up name first: under that, what stays would be swept away a day later
			for (const FileSystem::path& One : Kept.empty() ? std::vector{PutFilesAside(Options, Name)} : Going)
			{
				FileSystem::remove_all(One);
			}
			if (Files && !FileSystem::exists(Folder / Of.Owner.Own))
			{
				Core::ForgetReader(*Notes, Of.Owner.Own, Of.Before); // it reads none of those that stay any more
			}
			return Kept;
		}

		// Deletes a removed database's files, in the bucket and in its folder; says what is left of them.
		// review: those that stay do so under the database's own name: under a made-up one they would be swept away a day later
		std::string RemoveFiles(const Server::FServerSettings& Options, const std::string& Name, const std::optional<FGoingFiles>& Files)
		{
			const std::string InBucket = RemoveBucketName(Options, Files);
			// Where data_dir is on this computer is not for whoever asked (463).
			const std::string Where = "filestore/" + Name + " in data_dir";
			if (!InBucket.empty() && HoldsFiles(FilesOf(Options, Name)))
			{ // some were not brought into the bucket yet
				return InBucket + ". Others are in " + Where + ": move them away before a database of this name is made again";
			}
			std::string InFolder;
			try
			{
				const std::string Kept = RemovePlaces(Options, Name, Files);
				InFolder = Kept.empty() ? "" : "files are kept in " + Where + ": " + Kept + ". Delete them there by hand once nobody needs them";
			}
			catch (const std::exception& Problem) // untested: a file another program holds open, or a mark that cannot be read, which MarkTests has
			{
				InFolder = "not all of its files: what is in " + Where + " can be deleted by hand once nobody needs it";                             // untested: as above
				std::cerr << "strata: the files of the removed database " << Name << " could not all be deleted: " << Core::ForLog(Problem) << "\n"; // untested: as above
			}
			return InBucket + (InBucket.empty() || InFolder.empty() ? "" : "; and ") + InFolder;
		}

		// Said when it cannot be told whether the database was named: neither it nor its files are touched then.
		struct FUnsettled : FError
		{
			FUnsettled() = delete; // it says what is wrong
			using FError::FError;
		};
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
		return Core::OfAnyLength(Core::PathFrom(Options.DataFolder) / "filestore" / Core::PathFrom(Database));
	}

	FileSystem::path PassingFolder(const Server::FServerSettings& Options)
	{
		return Core::PathFrom(Options.DataFolder) / "passing";
	}

	void MakeWorkFolder(const FileSystem::path& Folder)
	{
		std::string Why;
		try
		{
			Core::MakePrivateFolder(Folder); // it makes the folders above it too
			Why = Core::WhyNotWritable(Folder);
		}
		catch (const std::exception& Problem)
		{
			Why = Problem.what();
			for (FileSystem::path Above = Folder.parent_path(); Above.has_relative_path(); Above = Above.parent_path())
			{ // the first that is there says whose it is
				if (std::error_code Ignored; FileSystem::exists(Above, Ignored))
				{
					Why += "; " + Core::WhyNotWritable(Above);
					break;
				}
			}
		}
		if (!Why.empty())
		{
			std::cerr << "strata: the database manager cannot write where it keeps backups: " << Why << "\n";
			throw FError("the server cannot write where it keeps backups, in data_dir: its log says which folder, whose it is and what to do");
		}
	}

	FileSystem::path PutFilesAside(const Server::FServerSettings& Options, const std::string& Database)
	{
		const FileSystem::path From = FilesOf(Options, Database);
		const FileSystem::path To = FilesOf(Options, MadeUpName());
		std::error_code Problem;
		FileSystem::rename(From, To, Problem); // on Windows not while one of them is open
		return Problem ? From : To;
	}

	FPassingFolder::FPassingFolder(const Server::FServerSettings& Options)
		: Folder(PassingFolder(Options) / Core::PathFrom(MadeUpName()))
	{
		MakeWorkFolder(Folder); // records of everybody pass here
		Renewing = KeepUnswept(Folder);
	}

	FPassingFolder::~FPassingFolder()
	{
		Core::WithoutThrowing("clearing away a folder of the database manager", [this]
		{ FileSystem::remove_all(Core::OfAnyLength(Folder)); });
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

	// A database while it is made, with its files. What fills it, and giving it its name, is done in Fill(): when that fails,
	// the database goes before the failure is told (386), so that whoever is told finds nothing of it. The failure is told as it
	// came: one of the system's own names folders of this computer, and is not for whoever asked (463).
	class FDatabaseWork::FHalfMade
	{
	public:
		explicit FHalfMade(const FDatabaseWork& InWork, const std::string& Source = "")
			: Work(InWork), Name(MadeUpName()), Renewing(KeepUnswept(FilesOf(InWork.Setup.Options, Name)))
		{
			// review: with a source, somebody may come back into it just before the copy begins, as another server that serves it
			// does: asked again, as a removal is
			Work.AskWhileBusy(Work.Setup.RemovalPatience, [&]
			{ Number = Core::MakeDatabase(Work.Server(), Name, Source); });
		}
		FHalfMade(const FHalfMade&) = delete;
		FHalfMade& operator=(const FHalfMade&) = delete;
		FHalfMade(FHalfMade&&) = delete;
		FHalfMade& operator=(FHalfMade&&) = delete;
		~FHalfMade() = default;
		int64_t Numbered() const noexcept
		{
			return Number;
		}

		const std::string& Called() const noexcept
		{
			return Name;
		}
		// All files there are were brought into its folder: from now on it is not named without any.
		void FilesCame()
		{
			bHasFiles = HoldsFiles(FilesOf(Work.Setup.Options, Name));
		}
		void Fill(const std::function<void()>& Body) const
		{
			try
			{
				Body();
			}
			catch (const FUnsettled&)
			{ // untested: as in Finish
				throw;
			}
			catch (const std::exception& Problem)
			{
				try
				{
					Work.RemoveUnready(Name, Number, Work.Setup.RemovalPatience, EUnready::OfThisWork);
				}
				catch (const std::exception& Left)
				{                                                                                                                                                                                              // untested: one PostgreSQL keeps longer than the patience, which no test can bring about at the right moment
					std::cerr << "strata: after \"" << Core::ForLog(Problem) << "\", the database " << Name << " could not be removed; the next piece of work clears it away: " << Core::ForLog(Left) << "\n"; // untested: as above
				}
				throw;
			}
		}
		// The files come first: a database that is there has all of them. Named with the turn held, and asked again while
		// PostgreSQL refuses or cannot be reached; what a naming whose answer was lost did is settled by the database's number.
		void Finish(const std::string& Final) const
		{
			try
			{
				Fill([&]
				{ GiveName(Final); });
			}
			catch (const FUnsettled& Unknown)
			{ // untested: PostgreSQL away for longer than the patience, just after a naming was asked
				throw FError(Unknown.what());
			}
			try
			{
				Work.Servers.Refresh();
			}
			catch (const std::exception& Problem) // untested: PostgreSQL away a moment after the naming
			{
				std::cerr << "strata: the database " << Final << " is ready; this server sees it at its next look: " << Core::ForLog(Problem) << "\n";
			}
		}

	private:
		// review: each round first asks PostgreSQL what the database is called now, by its number, and puts its files under
		// that name; only then is it named, files first. A refusal, a file another program has open, a lost connection or a lost
		// answer is settled at the next round, for the patience; while it cannot be told, nothing moves, and nothing is removed
		// (FUnsettled).
		void GiveName(const std::string& Final) const
		{
			if (const FileSystem::path Made = FilesOf(Work.Setup.Options, Name); FileSystem::exists(Made)) // untested (always so): Prepare() leaves its mark in every new database
			{
				FoldersToDisk(Made); // before the name: a power cut leaves no database without its files
			}
			const auto Until = std::chrono::steady_clock::now() + Work.Setup.RemovalPatience;
			for (;; std::this_thread::sleep_for(std::chrono::seconds(1)))
			{
				const std::string Now = NameNow(Final, Until);
				if (FilesUnder(Now, Final) && Now == Final)
				{
					return;
				}
				try
				{
					Work.Turn.WhileHeld([&]
					{
						if (!FilesUnder(Final, Final))
						{
							throw FError("the files of the new database could not be moved to its name: another program on the server has one of them open, and its log says more. Try it again");
						}
						Core::RenameDatabase(Work.Server(), Name, Final, Number);
						if (Work.Setup.AfterNamed)
						{
							Work.Setup.AfterNamed();
						}
					});
					return;
				}
				catch (const FError& Problem)
				{
					if (const auto* Busy = dynamic_cast<const Core::FDatabaseBusy*>(&Problem))
					{
						Work.Setup.WhenBusy(Busy->what());
					}
					if (std::chrono::steady_clock::now() >= Until || !Work.Turn.MayGoOn()) // untested (>= as >): the very moment the patience is spent
					{
						if (HasNameAfterAll(Final, Until))
						{
							return;
						}
						throw;
					}
				}
			}
		}
		// The naming is given up: a last look says whether the database has its name all the same, the answer alone being lost,
		// and settles where the files belong. When they cannot leave the folder of the name the database did not get, they are
		// deleted there, or no database could have that name any more (WhyNotNew).
		// review: only files this work moved there, and not once there is a database of that name: it may have added its own
		bool HasNameAfterAll(const std::string& Final, std::chrono::steady_clock::time_point Until) const
		{
			const std::string Now = NameNow(Final, Until);
			if (FilesUnder(Now, Final))
			{
				return Now == Final;
			}
			if (Now == Final) // untested: a naming PostgreSQL finished only after it was asked what the database is called
			{
				throw FUnsettled("the database " + Final + " was made, but its files could not be moved to its name: they are in filestore/" + Name + " in data_dir. Give that folder the name of the database"); // untested: as above
			}
			if (!bUnderFinal) // untested (never so): the one move left to make was that back
			{
				return false; // untested: as above
			}
			const FileSystem::path Named = FilesOf(Work.Setup.Options, Final);
			const bool bTaken = Core::IsDatabaseName(Work.Server(), Final);
			std::error_code Left;
			if (!bTaken)
			{
				FileSystem::remove_all(Named, Left);
			}
			if (bTaken || Left) // untested: the log is for people to read
			{
				std::cerr << "strata: files brought for the database " << Final << ", which was not made, are still in " << Core::Utf8Of(Named) << ": they can be deleted by hand\n";
			}
			return false;
		}
		[[nodiscard]] FUnsettled NotSettled(const std::string& Final) const
		{
			FUnsettled Said("PostgreSQL could not be reached to say whether the database " + Final + " was named: it and its files (under " + Name + " or " + Final + ") are left as they are");
			return Said;
		}
		// What the database is called now, by its number: this work's name for it or `Final`, asked until PostgreSQL
		// answers, for the patience.
		std::string NameNow(const std::string& Final, std::chrono::steady_clock::time_point Until) const
		{
			for (;; std::this_thread::sleep_for(std::chrono::seconds(1)))
			{
				std::optional<std::optional<std::string>> Asked;
				try
				{
					Asked = Core::NameOfDatabase(Work.Server(), Number);
				}
				catch (const FError&)
				{
					if (std::chrono::steady_clock::now() >= Until) // untested (>= as >): the very moment the patience is spent
					{
						throw NotSettled(Final);
					}
					continue;
				}
				if (!*Asked || (**Asked != Name && **Asked != Final)) // untested: only another user of PostgreSQL could remove or name it, and only a superuser
				{
					throw FError("the database this work made was removed or named otherwise meanwhile, by somebody else: its files are left under " + (bUnderFinal ? Final : Name));
				}
				return **Asked;
			}
		}
		// Puts the files under the folder of the name the database has: they go with it. Refused when that would leave the
		// database without the files brought for it, or beside those of another: whoever else uses data_dir (a copy of the whole
		// server) deleted the ones, or made the others, since this work began. False while the system does not let them be moved
		// or looked at, as Windows does not while another program, a virus scanner say, has one open: the log says why.
		bool FilesUnder(const std::string& Called, const std::string& Final) const
		{
			try
			{
				MoveFilesUnder(Called, Final);
				return true;
			}
			catch (const FileSystem::filesystem_error& Problem)
			{
				Work.Setup.WhenBusy("the files of the database " + Final + " cannot be moved now: " + Core::ForLog(Problem));
				return false;
			}
		}
		void MoveFilesUnder(const std::string& Called, const std::string& Final) const
		{
			const FileSystem::path Made = FilesOf(Work.Setup.Options, Name);
			const FileSystem::path Named = FilesOf(Work.Setup.Options, Final);
			const FileSystem::path& From = Called == Final ? Made : Named;
			const FileSystem::path& To = Called == Final ? Named : Made;
			if (FileSystem::exists(From))
			{
				if (FileSystem::exists(To))
				{
					throw FError("there are files of another database called " + Final + " on the server by now, in data_dir: move them away first");
				}
				Work.Setup.MoveFolder(From, To);
				bUnderFinal = Called == Final;
				std::ignore = Core::NamedOnDisk(To.parent_path());
			}
			if (bHasFiles && !HoldsFiles(To))
			{
				throw FError("the files brought for the database " + Final + " are not in data_dir any more: somebody deleted them meanwhile, so it was not made. Try it again");
			}
		}

		const FDatabaseWork& Work;
		const std::string Name;
		int64_t Number = 0;
		bool bHasFiles = false;           // files were brought for it into data_dir
		mutable bool bUnderFinal = false; // this work moved its files to the folder of the name it is to get
		std::jthread Renewing;            // last: it stops before the others go
	};

	std::string FDatabaseWork::Server() const
	{
		return ConnectionOf(Setup.Options, "postgres");
	}

	// What a server that was cut off in the middle of it left. Asked with the turn: nobody is working on any of them.
	void FDatabaseWork::ClearLeftovers() const
	{
		SweepFolder(PassingFolder(Setup.Options), [](const std::string& Name)
		{ return IsMadeUpName(Name) || Core::Crypto::IsHexOf(Name, 32); }); // a work's folder, or a backup or an upload
		// The files of a database that was never ready, and went without them.
		SweepFolder(Core::PathFrom(Setup.Options.DataFolder) / "filestore", [this](const std::string& Name)
		{ return IsMadeUpName(Name) && !Core::IsDatabaseName(Server(), Name); });
		std::vector<Core::FKeptDatabase> Left = Core::ListDatabases(Server());
		std::erase_if(Left, [](const Core::FKeptDatabase& One)
		{ return !IsMadeUpName(One.Name); }); // a name that only looks like one is somebody else's: left as it is
		ShutOutRestoreUser(Left);
		for (const Core::FKeptDatabase& One : Left)
		{
			try
			{
				RemoveUnready(One.Name, One.Number, std::chrono::seconds(0), One.bHalfRemoved ? EUnready::HalfRemoved : EUnready::Left);
			}
			catch (const FError& Problem) // one somebody is still in waits for the next piece of work
			{
				std::cerr << "strata: a database that was not ready stays until the next piece of work: " << Core::ForLog(Problem) << "\n";
			}
		}
	}

	// A restore may have been cut off, or could not send its user away in the end: that user has the password the backup gave
	// it, and may still be at work in what it left (`Left`).
	// review: with nothing left of a restore, only a user that is there for restores alone (WhyNotRestoreAs) is sent away: the
	// settings may name somebody else's
	void FDatabaseWork::ShutOutRestoreUser(const std::vector<Core::FKeptDatabase>& Left) const
	{
		const std::string& User = Setup.Options.RestoreUser;
		std::vector<std::string> Open;
		for (const Core::FKeptDatabase& One : Left)
		{
			if (!One.bHalfRemoved)
			{
				Open.push_back(One.Name);
			}
		}
		try
		{
			if (!User.empty() && (!Open.empty() || Core::WhyNotRestoreAs(Server(), User).empty()))
			{
				Core::EndRestore(Server(), Open, User, Setup.Options.RestorePassword);
			}
		}
		catch (const std::exception& Problem)
		{ // untested: no such user, say, which the next restore tells of
			std::cerr << "strata: the user of an earlier restore could not be shut out: " << Core::ForLog(Problem) << "\n";
		}
	}

	// review: a copy of the whole PostgreSQL server made in the middle of a restore has the same unready database, and may be
	// started with the same data_dir, where the first server is still bringing its files. Nothing there says so yet: a place is
	// only marked once the database is opened. So of one that another work left only the database goes at once, and its folder
	// when nothing in it changed for a day (SweepFolder): the first has long given it its name by then.
	void FDatabaseWork::RemoveUnready(const std::string& Name, int64_t Number, std::chrono::seconds Patience, EUnready Whose) const
	{
		const std::optional<FGoingFiles> Files = Whose == EUnready::HalfRemoved ? std::nullopt : GoingFilesOf(Setup.Options, Name);
		std::string Kept;
		std::error_code Left;
		RemoveWhenLeft(Name, Number, Patience, [&]
		{
			if (Whose == EUnready::OfThisWork)
			{
				FileSystem::remove_all(FilesOf(Setup.Options, Name), Left); // of a made-up name already
			}
			Kept = RemoveBucketName(Setup.Options, Files);
		});
		if (Left || !Kept.empty()) // untested: the log is for people to read
		{
			std::cerr << "strata: a database that was not ready is gone, but " << (Left ? "not all of its files: " + Core::Utf8Of(FilesOf(Setup.Options, Name)) + " can be deleted by hand. " : "") << Kept << "\n";
		}
	}

	void FDatabaseWork::RefuseTaken(const std::string& Name) const
	{
		if (const std::string Why = WhyNotNew(Setup.Options, Name); !Why.empty())
		{
			throw FError(Why);
		}
	}

	// review: whatever PostgreSQL refuses while somebody is in the database is asked again, each try with the turn held, so
	// that a server that stood still past its lease finds the turn another's and does nothing (386, 480)
	void FDatabaseWork::AskWhileBusy(std::chrono::seconds Patience, const std::function<void()>& Act) const
	{
		const auto Until = std::chrono::steady_clock::now() + Patience;
		for (;; std::this_thread::sleep_for(std::chrono::seconds(1)))
		{
			try
			{
				Turn.WhileHeld(Act);
				return;
			}
			catch (const Core::FDatabaseBusy& Busy)
			{
				Setup.WhenBusy(Busy.what());
				if (std::chrono::steady_clock::now() >= Until || !Turn.MayGoOn()) // untested (>= as >): the very moment the patience is spent
				{
					throw;
				}
			}
		}
	}

	// review: PostgreSQL refuses to remove a database while somebody is in it. It ends the connections it may, and waits five
	// seconds for them to go; a busy computer needs longer, and an autovacuum worker in a database it filled is no connection the
	// user of Strata may end (386, 404). Each try first makes sure, while the turn is held, that the database of that name is
	// still the one asked for: one made since under the name is left, and so is the one asked for under another name.
	void FDatabaseWork::RemoveWhenLeft(const std::string& Name, int64_t Number, std::chrono::seconds Patience, const std::function<void()>& Then) const
	{
		bool bOurs = false;
		AskWhileBusy(Patience, [&]
		{
			bOurs = Core::RemoveDatabase(Server(), Name, Number, std::chrono::seconds(0));
			if (bOurs)
			{
				Then();
			}
		});
		if (!bOurs)
		{
			throw FError("the database " + Name + " is not the one this work was for any more: another of that name was made meanwhile, or it has another name. It is left as it is, with its files");
		}
	}

	namespace
	{
		void LogLines(const std::string& Program, const std::vector<std::string>& Lines)
		{
			for (const std::string& Line : Lines)
			{
				std::cerr << "strata " << Program << ": " << Core::PlainText(Line, Core::EReader::Log) << "\n";
			}
		}
		// Of what the new database's server said, what it means for people: any other line may name a folder, a user or a host
		// and stays in the log.
		std::string WhyNotPrepared(const std::vector<std::string>& Lines)
		{
			for (const auto& Line : std::views::reverse(Lines))
			{
				for (const std::string_view Said : {"error: ", "could not open the database: "})
				{
					if (Line.starts_with(Said))
					{
						return Line.substr(Said.size());
					}
				}
			}
			return "the server's log says why";
		}
	} // namespace

	void FDatabaseWork::Prepare(const std::string& Database, const std::string& Said, const FTellProgress& Telling) const
	{
		const Core::FProgramResult Result = Core::RunToEnd(Setup.Program, Setup.Words(Database), {}, Said, [&]
		{ Telling(0, 0); return true; }); // untested: telling only lets a stopped server end it sooner
		if (Result.Code != 0)
		{
			LogLines(Core::Utf8Of(Setup.Program.filename()), Result.Lines);
			throw FError("the new database could not be opened: " + WhyNotPrepared(Result.Lines));
		}
		SayCopied(Setup.Options, Database);
	}

	// pg_dump and pg_restore get the password in a file of the server's alone, gone when they end, never among their
	// words, which others can read, nor in their environment, where Windows changes its letters (339).
	void FDatabaseWork::RunPostgres(const std::string& Program, const Server::FServerSettings& Options, const std::string& Database, const std::vector<std::string>& Words, const std::function<void()>& Watch) const
	{
		std::vector<std::string> All = Words;
		if (!Database.empty())
		{ // said, it counts before a variable or a service (516)
			Server::FServerSettings Told = Options;
			Told.DatabasePassword.clear();
			All.insert(All.begin(), "--dbname=" + Server::ConnectionOf(Told, Database));
		}
		Core::FEnvironment Environment;
		const FPassingFolder Secret(Options);
		if (!Options.DatabasePassword.empty())
		{ // untested: the test PostgreSQL lets its login in without a password; the line is tested by itself
			// review: who may read the folder from the first moment on, and that the password goes on every way out, after a crash too
			Core::WritePrivateFile(Secret.Folder / "pgpass", PasswordFileLine(Options.DatabasePassword));
			Environment["PGPASSFILE"] = Core::Utf8Of(Secret.Folder / "pgpass");
		}
		Environment["PGPASSWORD"] = ""; // one this program was given would come first; libpq reads the file when it is empty
		const Core::FProgramResult Result = Core::RunPostgresProgram(Program, Options.PostgresPrograms, All, Environment, [&]
		{
			Watch ? Watch() : Tell(0, 0); // untested (Tell): as in Prepare()
			return true;
		});
		if (Result.Code != 0)
		{ // what they say names the server, the user and the database: the log has it, the holder of a pass a sentence (463)
			LogLines(Program, Result.Lines);
			throw FError(Program + " did not go well: the server's log says why");
		}
	}

	void FDatabaseWork::Create(const std::string& Name, const std::string& Login, const std::string& Password) const
	{
		RefuseTaken(Name);
		ClearLeftovers();
		const FHalfMade Made(*this);
		Made.Fill([&]
		{ Prepare(Made.Called(), Server::FJson{{"login", Login}, {"password", Password}}.dump(), Tell); });
		Made.Finish(Name);
	}

	void FDatabaseWork::Copy(const std::string& Source, const std::string& Name, bool bSilent) const
	{
		RefuseTaken(Name);
		ClearLeftovers();
		// Most of the files while people still work; those added since, which are few, while they cannot.
		const FileSystem::path Files = FilesOf(Setup.Options, Source);
		const FPassingFolder Passing(Setup.Options);
		BringFiles(Files, Core::OfAnyLength(Passing.Folder), Tell); // untested: of these two, either brings every file when none is added between them
		std::optional<FHalfMade> Made;
		std::exception_ptr Failed; // while the source was shut, which is cleared away after it is open again
		const auto OpenOnce = [&]
		{
			FHalfMade& New = Made.value();
			BringFiles(Core::OfAnyLength(Passing.Folder), FilesOf(Setup.Options, New.Called()), Tell);
			New.FilesCame();
			Prepare(New.Called(), Server::FJson{{"silent", bSilent}}.dump(), Tell);
		};
		// In a bucket the copy reads the files of its source at first: it says so there before anybody can delete one.
		const bool bReadsThere = !Setup.Options.Bucket.Address.empty();
		{
			const FDatabaseServers::FPause Pause(Servers, Source, "this database is being copied: try again in a few minutes");
			Made.emplace(*this, Source);
			try
			{
				BringFiles(Files, Core::OfAnyLength(Passing.Folder), Tell); // untested: as above
				if (bReadsThere)                                            // untested (never so): a file deleted within the moment after
				{
					OpenOnce();
				}
			}
			catch (const std::exception&) // untested: a file of the source that cannot be read in the few seconds it is shut
			{
				Failed = std::current_exception(); // untested: as above
			}
		}
		const FHalfMade& New = Made.value();
		New.Fill([&]
		{
			if (Failed) // untested (never so): as above
			{
				std::rethrow_exception(Failed); // untested: as above
			}
			if (!bReadsThere) // untested (always so): opened a second time, to the same end
			{
				OpenOnce();
			}
		});
		New.Finish(Name);
	}

	// Done with the turn, as a copy is: no other server renames or removes the database while it is read (F26).
	void FDatabaseWork::Backup(const std::string& Source, bool bFiles, const std::function<void(const FileSystem::path&)>& Keep) const
	{
		if (bFiles && !Setup.Options.Bucket.Address.empty())
		{
			throw FError("the files are in the bucket " + Setup.Options.Bucket.Bucket + ", which is backed up by itself: make this backup without files");
		}
		const FPassingFolder Passing(Setup.Options);
		const FileSystem::path Files = FilesOf(Setup.Options, Source);
		const FileSystem::path Held = Core::OfAnyLength(Passing.Folder / "files");
		if (bFiles)
		{                                  // before and after the records, so that none a record names is missing
			BringFiles(Files, Held, Tell); // untested: of these two, either brings every file when none is added between them
		}
		// Not which transactions changed something: those are numbers of this PostgreSQL server alone. Nor which servers work with it now.
		// Nor the wrong passwords of a moment ago and when the classes were tried to be changed, whose tables are made when the database is opened: a restore takes none that is not logged.
		RunPostgres("pg_dump", Setup.Options, Source, {"--format=custom", "--no-owner", "--no-privileges", "--no-password", "--exclude-table-data=strata_change", "--exclude-table-data=strata_classes", "--exclude-table-data=strata_server", "--exclude-table=strata_wrong_password", "--exclude-table=strata_classes_try", "--file=" + Core::Utf8Of(Passing.Folder / "records")});
		if (bFiles)
		{
			BringFiles(Files, Held, Tell); // untested: as above
		}
		FBackupOf What{.Database = Source, .Made = FDatetimeValue::Now().ToString(), .Dump = Passing.Folder / "records", .Files = {}};
		if (bFiles)
		{
			FileSystem::create_directories(Held); // there may be none
			What.Files = Held;
		}
		WriteBackup(Passing.Folder / "backup.zip", What, Tell);
		Keep(Passing.Folder / "backup.zip");
	}

	// The user a backup is carried out as in PostgreSQL, looked at before each: it says why there is none, and how to make one.
	// No name of PostgreSQL's users is said to who asked (the log has it).
	void FDatabaseWork::RefuseWithoutRestoreUser() const
	{
		const std::string& User = Setup.Options.RestoreUser;
		const std::string Why = User.empty() ? "none is set" : Core::WhyNotRestoreAs(Server(), User);
		if (!Why.empty())
		{
			std::cerr << "strata: no backup is brought back as the PostgreSQL user \"" << User << "\": " << Why << "\n";
			// Nothing may stand in quotes behind the word password: Core::PlainText hides that, and then it is no SQL to copy.
			throw FError("a backup is SQL that PostgreSQL carries out, so it is brought back as a PostgreSQL user that owns nothing (db_restore_user in strata.conf): " + Why +
			             ". Whoever runs PostgreSQL makes one in psql, CREATE ROLE strata_restore LOGIN; GRANT strata_restore TO the user in db_user; ALTER ROLE strata_restore SET temp_file_limit = '50GB' (what it may take of the disk while it works); ALTER ROLE strata_restore SET log_min_messages = 'fatal' (so that no backup can fill PostgreSQL's own log); then gives it a password there (psql's own command for that asks for one: the word password with a backslash before it); then db_restore_user and db_restore_password say so in strata.conf, and the server is started again");
		}
		if (Core::MayFillServerLog(Server(), User)) // untested: the log is for people to read
		{
			std::cerr << "strata: the PostgreSQL user \"" << User << "\", as which backups are brought back, may write in PostgreSQL's own log, and so may what is in a backup, without end. A superuser of PostgreSQL ends that: ALTER ROLE <that user> SET log_min_messages = 'fatal'\n";
		}
	}

	namespace
	{
		// What is in a backup and is to be carried out, as pg_restore lists it, in a file for it to read.
		// review: the comments on an extension or a schema are left out, as only their owner may write them; the list is
		// pg_restore's, and nothing worse than a line too few comes of one written to mislead
		void WriteWanted(const FileSystem::path& List, const FileSystem::path& Wanted)
		{
			std::ifstream In(List, std::ios::binary);
			std::ofstream Out(Wanted, std::ios::binary);
			for (std::string Line; std::getline(In, Line);)
			{
				if (!Strata::HasPart(Line, " COMMENT - EXTENSION ") && !Strata::HasPart(Line, " COMMENT - SCHEMA "))
				{
					Out << Line << "\n";
				}
			}
		}

		// Looks at what a restore costs while it goes on, and throws when that is too much.
		// review: the room it may take is reckoned from the backup as it was sent, since padding shrinks a thousand times in a
		// zip. What PostgreSQL writes beside the database while it works (temporary files) its size does not show: the free
		// room of the disk does, when PostgreSQL's disk is this one; else temp_file_limit of the user bounds it alone
		// review: what PostgreSQL writes in its own log for the user of the restore only a superuser can bound (MayFillServerLog),
		// and its write-ahead log grows without end only where archiving or a replication slot keeps it. One that grows by a
		// little now and then goes on until limit_time_restore is over (Restore), or somebody stops it (StopWork)
		class FRestoreWatch
		{
		public:
			FRestoreWatch(const FWorkSetup& InSetup, const std::string& Database, int64_t Number, int64_t InMost)
				: Setup(InSetup), Most(InMost), Looking(ConnectionOf(InSetup.Options, "postgres")), Made{{.Name = Database, .Number = Number}}
			{
			}
			FRestoreWatch(const FRestoreWatch&) = delete;
			FRestoreWatch& operator=(const FRestoreWatch&) = delete;
			FRestoreWatch(FRestoreWatch&&) = delete;
			FRestoreWatch& operator=(FRestoreWatch&&) = delete;
			~FRestoreWatch() = default;
			void Look()
			{
				Core::AddSizes(Looking, Made);
				Looked = std::chrono::steady_clock::now();
				if (Made.front().Size > Most)
				{
					throw FError("what is in this backup takes more than a hundred times its own room: it was not brought back");
				}
				RefuseWithoutRoom(PassingFolder(Setup.Options), 0, Setup.Share); // untested: a disk that fills while a backup is brought back; ReadBackup() asks the same
				if (Made.front().Size != Before)
				{
					Before = Made.front().Size;
					Grew = Looked;
				}
				if (Looked - Grew > Setup.LongestStill)
				{
					throw FError("nothing more of this backup arrived for " + std::to_string(std::chrono::duration_cast<std::chrono::minutes>(Setup.LongestStill).count()) + " minutes: it was not brought back");
				}
			}
			void LookNowAndThen()
			{
				if (std::chrono::steady_clock::now() - Looked >= std::chrono::seconds(1)) // untested: only how often it is asked
				{
					Look();
				}
			}

		private:
			const FWorkSetup& Setup;
			const int64_t Most;
			Core::FPostgresConnection Looking;
			std::vector<Core::FKeptDatabase> Made;
			int64_t Before = -1; // its size when it was seen to have grown last
			std::chrono::steady_clock::time_point Looked = std::chrono::steady_clock::now(), Grew = Looked;
		};
	} // namespace

	// Carries out the records of a backup (`Records`) in the new database, as the user made for that, and takes over what
	// it left.
	// review: however it ends, that user is shut out of the database and has its password again before anything else is done;
	// what it left is looked through only once PostgreSQL itself says that nobody is in the database
	void FDatabaseWork::BringRecords(const std::string& Database, int64_t Number, const FileSystem::path& Records, int64_t Most, const FTellProgress& Telling) const
	{
		Server::FServerSettings As = Setup.Options;
		As.DatabaseUser = As.RestoreUser;
		As.DatabasePassword = As.RestorePassword;
		const std::string There = ConnectionOf(Setup.Options, Database);
		const FileSystem::path List = Records.parent_path() / "list";
		const FileSystem::path Wanted = Records.parent_path() / "wanted";
		RunPostgres("pg_restore", As, "", {"--list", "--file=" + Core::Utf8Of(List), Core::Utf8Of(Records)});
		WriteWanted(List, Wanted);
		std::exception_ptr Failed;
		try
		{
			Core::LetRestore(There, As.RestoreUser, As.RestorePassword);
			FRestoreWatch Watch(Setup, Database, Number, Most);
			RunPostgres("pg_restore", As, Database, {"--exit-on-error", "--no-owner", "--no-privileges", "--no-password", "--use-list=" + Core::Utf8Of(Wanted), Core::Utf8Of(Records)}, [&]
			{
				try
				{
					Telling(0, 0);
					Watch.LookNowAndThen();
				}
				catch (const std::exception&)
				{                                                         // what PostgreSQL is doing for it stops now, not when pg_restore is gone
					Core::EndConnectionsOfUser(Server(), As.RestoreUser); // untested: else it stops ten seconds later, with EndRestore()
					throw;
				}
			});
			Watch.Look(); // what came since the last look
		}
		catch (const std::exception&)
		{
			Failed = std::current_exception();
		}
		try
		{
			Core::EndRestore(Server(), {Database}, As.RestoreUser, As.RestorePassword);
		}
		catch (const std::exception& Problem)
		{ // untested: PostgreSQL away; the next piece of work begins with the same (ShutOutRestoreUser)
			if (!Failed)
			{
				throw;
			}
			std::cerr << "strata: the user of a restore could not be shut out: " << Core::ForLog(Problem) << "\n";
		}
		if (Failed)
		{
			std::rethrow_exception(Failed);
		}
		AskWhileBusy(Setup.RemovalPatience, [&]
		{ Core::RefuseWhileUsed(Server(), Database); });
		Core::TakeRestored(There, As.RestoreUser);
	}

	// review: what is in a backup runs as the PostgreSQL user of the restore, and nothing of it before TakeRestored() looked
	// through it as Strata's own. Strata's user may still not be one that can start programs or reach files on PostgreSQL's
	// computer: should something have got past that look, it ends at the databases this user owns.
	void FDatabaseWork::Restore(const std::function<void(const FileSystem::path&)>& Bring, const std::string& Name, bool bCopy, bool bSilent) const
	{
		if (Core::ReachesServerComputer(Server()))
		{
			throw FError("Strata uses a superuser of PostgreSQL, or a user that may make roles or replicate, or that has one of PostgreSQL's own roles (pg_...), with which a backup could start programs, read and write files on its computer or connect from there to anywhere. Give it a user of its own in db_user (createuser --createdb), then bring the backup back");
		}
		RefuseTaken(Name);
		ClearLeftovers();
		RefuseWithoutRestoreUser(); // after the leftovers, in which that user may still own something
		const FPassingFolder Passing(Setup.Options);
		// However slowly it goes, it ends: nobody can change another database meanwhile.
		const FTellProgress Timed = [&, Began = std::chrono::steady_clock::now()](uint64_t Done, uint64_t Of)
		{
			Tell(Done, Of);
			const int Longest = Setup.Options.RestoreSeconds;
			if (Longest > 0 && std::chrono::steady_clock::now() - Began > std::chrono::seconds(Longest))
			{
				throw FError("this backup could not be brought back within " + std::to_string(Longest) + " seconds, the longest a restore may take on this server (limit_time_restore in strata.conf): it was not brought back");
			}
		};
		Bring(Passing.Folder / "backup.zip");
		FHalfMade Made(*this);
		Made.Fill([&]
		{
			ReadBackup(Passing.Folder / "backup.zip", Passing.Folder / "records", FilesOf(Setup.Options, Made.Called()), bCopy, Timed, Setup.Share); // untested (Timed as Tell): one that takes longer is refused by the records as well
			Made.FilesCame();
			BringRecords(Made.Called(), Made.Numbered(), Passing.Folder / "records", Setup.MostRestored + (100 * NumberAs<int64_t>(FileSystem::file_size(Passing.Folder / "backup.zip"))), Timed);
			Prepare(Made.Called(), Server::FJson{{"silent", bSilent}}.dump(), Timed); // untested (Timed as Tell): a restored database that takes longer to open than its records to come
		});
		Made.Finish(Name);
	}

	// review: only one of its own PostgreSQL user's databases (ListDatabases), and the one asked for by its number: WhileHeld
	// finds the turn held since without a break
	void FDatabaseWork::Remove(const std::string& Name) const
	{
		const std::vector<Core::FKeptDatabase> All = Core::ListDatabases(Server());
		const auto Meant = std::ranges::find(All, Name, &Core::FKeptDatabase::Name);
		if (Meant == All.end())
		{
			throw FError("there is no database called " + Name);
		}
		std::string Kept;
		{
			// One whose removal was cut off no server has, and where its files in a bucket are cannot be read any more.
			std::optional<FDatabaseServers::FPause> Pause;
			std::optional<FGoingFiles> Files;
			if (!Meant->bHalfRemoved)
			{
				Pause.emplace(Servers, Name, "this database is being removed");
				Files = GoingFilesOf(Setup.Options, Name); // what is in the database, read before it goes
			}
			RemoveWhenLeft(Name, Meant->Number, Setup.RemovalPatience, [&]
			{
				Kept = RemoveFiles(Setup.Options, Name, Files); // before anybody can make another of the name
			});
			if (Pause)
			{
				Pause->StayPaused();
			}
			Servers.Refresh();
		}
		if (!Kept.empty())
		{
			throw FError("the database is gone, but " + Kept);
		}
	}

} // namespace Strata::Databases
