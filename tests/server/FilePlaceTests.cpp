// Whose the bytes of files are, and who may delete them (src/records/FilePlace.h): copies of a database and of the whole
// PostgreSQL server, servers that stop halfway, and places that cannot be read. What holds in a folder holds in a bucket.
#include "worlds/FileWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "base/models/ir_attachment.h"
#include "basics/Values.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "server/BucketRequest.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendBucket.h"

#include "records/FilePlace.h"
#include "server/BucketStore.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <ios>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

using namespace Strata;

namespace
{
	struct FBegun
	{
		FBegun() noexcept(false)
		{
			Begin({});
		}
	};

	// A database with its files in a folder, or in a bucket.
	struct FPlaceWorld : FBegun
	{
		const bool bBucket;
		Pretend::FBucketHouse House{};
		const FKeptFiles Files{};
		const std::shared_ptr<const Server::FBucket> Bucket = std::make_shared<const Server::FBucket>(House.Place());
		const std::shared_ptr<Core::IPlaceNotes> Notes = bBucket ? Server::NotesInBucket(Bucket) : Core::NotesInFolder(Files.Folder.string());

		explicit FPlaceWorld(bool bInBucket)
			: bBucket(bInBucket)
		{
		}
		FPlaceWorld(const FPlaceWorld&) = delete;
		FPlaceWorld& operator=(const FPlaceWorld&) = delete;
		FPlaceWorld(FPlaceWorld&&) = delete;
		FPlaceWorld& operator=(FPlaceWorld&&) = delete;
		~FPlaceWorld() = default;
		// A server of the database starts, or looks again; gives the name of the place it uses.
		std::string Open() const
		{
			Core::SetFileStore(bBucket ? Server::OpenDatabaseBucket(House.Place(), Files.Folder.string()) : Core::OpenDatabaseFiles(Files.Folder.string()));
			return SettingOf("database.uuid");
		}
		std::shared_ptr<Core::IFileStore> StoreOf(const std::string& Place) const
		{
			return bBucket ? Server::OpenBucketStore(Bucket, Place, {}, nullptr) : Core::OpenFolderStore(Files.Folder.string(), Place);
		}
		// Whether a file's bytes are in a place itself, whoever asks for them elsewhere.
		bool Holds(const std::string& Place, const std::string& Key) const
		{
			try
			{
				return !StoreOf(Place)->Read(Key, 0, 100).empty();
			}
			catch (const FError&)
			{
				return false;
			}
		}
		std::string Mark(const std::string& Place) const
		{
			return Notes->Read(Place, "database").value_or("none");
		}
		// The mark of a copy of the whole server, which looks the same but for the word.
		void MarkByClone(const std::string& Place) const
		{
			const std::string Mine = Mark(Place);
			Notes->Write(Place, "database", Mine.substr(0, Mine.find('\n')) + "\na word of its own");
		}
	};
	void InBoth(const std::function<void(FPlaceWorld&)>& Body)
	{
		for (const bool bBucket : {false, true})
		{
			FPlaceWorld World(bBucket);
			Body(World);
		}
	}

	st_id AddBytes(const std::string& Bytes)
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{
			Id = Base::AddFile(Env, "plan.txt", Bytes).Id();
			Env.Commit();
		});
		return Id;
	}
	void Delete(st_id File)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Unlink(Env["ir.attachment"].Browse({File}));
			Env.Commit();
		});
	}
	int64_t Going()
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env["ir.attachment.going"], FDomain()); });
		return Count;
	}
	std::string WhyNothingGoes()
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = Core::FileStore()->Place()->WhyNothingGoes(Core::Owner(Env.Raw())); });
		return Out;
	}

	Core::FPlaceClaim Claim()
	{
		return Core::FPlaceClaim::Read(SettingOf("database.files_claim"));
	}
	void GiveClaim(const Core::FPlaceClaim& Now)
	{
		GivePlaceRows({{"database.files_claim", Now.Text()}});
	}
	// Gives a folder another name. A program that looks through what was just written may hold it for a moment.
	void MoveFolder(const std::filesystem::path& From, const std::filesystem::path& To)
	{
		std::error_code Problem;
		for (int Left = 3000; Left > 0; --Left)
		{
			std::filesystem::rename(From, To, Problem);
			if (!Problem)
			{
				return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
		throw FError("the folder cannot be moved: " + Problem.message());
	}
	// PostgreSQL was started again since the last server of Strata looked.
	void RestartPostgres()
	{
		Core::FPlaceClaim Before = Claim();
		Before.Run = "an earlier run";
		GiveClaim(Before);
	}
	// The claim that is not certain stands for so long already.
	void WaitSince(std::chrono::seconds Long, const char* Key = "database.files_claim")
	{
		Core::FPlaceClaim Before = Core::FPlaceClaim::Read(SettingOf(Key));
		Before.Since = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch() - Long).count();
		GivePlaceRows({{Key, Before.Text()}});
	}

	void CloneTests()
	{
		Run("file places: a copy of the whole PostgreSQL server takes a place of its own, and deletes no file of the first", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const st_id Both = AddBytes("of both");
				const FPlaceRows Copied = PlaceRows(); // here somebody copies the whole server
				CHECK_EQ(World.Open(), First);
				const st_id Newer = AddBytes("newer");
				const std::string BothKey = KeyOf(Both);
				const std::string NewerKey = KeyOf(Newer);
				const FPlaceRows OfFirst = PlaceRows();

				GivePlaceRows(Copied); // from here on it is the copy, which knows nothing of the newer file
				RestartPostgres();     // it has one of its own
				AsSystem([&](FEnv& Env)
				{
					Core::Owner(Env.Raw())->Store().Remove("ir_attachment", {Newer});
					Env.Commit();
				});
				const std::string MarkOfFirst = World.Mark(First);
				const std::string Second = World.Open();
				CHECK(Second.size() == 36 && Second != First && SettingOf("database.files_before") == First);
				CHECK(World.Mark(First) == MarkOfFirst && World.Mark(Second) != MarkOfFirst);
				CHECK_EQ(Core::FileStore()->Read(BothKey, 0, 100), "of both");
				ClearDaily();
				Delete(Both);
				ClearDaily();
				CHECK(World.Holds(First, BothKey) && World.Holds(First, NewerKey));

				GivePlaceRows(OfFirst);
				CHECK_EQ(World.Open(), First);
				CHECK_EQ(Core::FileStore()->Read(NewerKey, 0, 100), "newer");
			});
		});
		Run("file places: after PostgreSQL was started again nothing goes for three hours, as a copy of it would look the same", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				CHECK(Claim().Since == 0 && WhyNothingGoes().empty()); // nobody else can have a place that was made just now
				const st_id File = AddBytes("old");
				const st_id Later = AddBytes("other");
				const std::string Key = KeyOf(File);
				const std::string LaterKey = KeyOf(Later);
				RestartPostgres();
				const std::string Before = World.Mark(First);
				CHECK(Has(WhyNothingGoes(), "three hours")); // before any server has looked, too
				CHECK_EQ(World.Open(), First);
				CHECK(World.Mark(First) != Before && Claim().Since > 0);
				Delete(File);
				CHECK(World.Holds(First, Key) && Going() == 1);
				WaitSince(std::chrono::seconds((3 * 3600) - 100));
				CHECK_EQ(World.Open(), First);
				ClearDaily();
				CHECK(World.Holds(First, Key) && Claim().Since > 0 && FileNotices().empty());
				AsSystem([](FEnv& Env)
				{
					const FRecordset All = Base::Search(Env["ir.attachment.going"], FDomain());
					Core::Owner(Env.Raw())->Store().Update("ir_attachment_going", All.Ids(), {{"create_date", Core::FVal::From(FValue(Now().AddSeconds(-2.0 * 86400)).Raw)}});
					Env.Commit();
				});
				ClearDaily();
				CHECK(FileNotices().size() == 1 && Has(FileNotices().at(0), "1 deleted files are still kept") && Has(FileNotices().at(0), "three hours"));
				WaitSince(std::chrono::seconds(3 * 3600));
				CHECK_EQ(World.Open(), First);
				CHECK(Claim().Since == 0 && WhyNothingGoes().empty());
				ClearDaily();
				CHECK(!World.Holds(First, Key) && World.Holds(First, LaterKey) && Going() == 0);
			});
		});
		Run("file places: the one that is certain takes its place back from a copy that marked it, and says so; until then nothing goes", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const st_id File = AddBytes("old");
				const std::string Key = KeyOf(File);
				World.MarkByClone(First);
				Delete(File);
				CHECK(World.Holds(First, Key) && Has(WhyNothingGoes(), "copy of the whole PostgreSQL server"));
				CHECK_EQ(World.Open(), First);
				CHECK(FileNotices().size() == 1 && Has(FileNotices().at(0), First));
				CHECK(!Has(World.Mark(First), "a word of its own") && Has(WhyNothingGoes(), "three hours"));
				ClearDaily();
				CHECK(World.Holds(First, Key));
				WaitSince(std::chrono::hours(3));
				CHECK_EQ(World.Open(), First);
				CHECK(WhyNothingGoes().empty());
				ClearDaily();
				CHECK(!World.Holds(First, Key));
				// The same after PostgreSQL was started again: which of the two it is cannot be told, and it goes aside.
				World.MarkByClone(First);
				RestartPostgres();
				const std::string Second = World.Open();
				CHECK(Second != First && Has(World.Mark(First), "a word of its own"));
			});
		});
		Run("file places: of a clone of a running computer and the first, both certain, neither deletes once they have met, and one goes aside", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const std::string Key = KeyOf(AddBytes("of both"));
				const FPlaceRows Cloned = PlaceRows(); // from here on there are two, under the same run of PostgreSQL
				CHECK_EQ(World.Open(), First);
				const FPlaceRows OfFirst = PlaceRows();
				GivePlaceRows(Cloned);
				CHECK_EQ(World.Open(), First);
				CHECK(Claim().Since > 0 && Has(WhyNothingGoes(), "three hours"));
				const FPlaceRows OfClone = PlaceRows();
				GivePlaceRows(OfFirst);
				CHECK(Has(WhyNothingGoes(), "marked by another database"));
				CHECK_EQ(World.Open(), First);
				CHECK(Claim().Since > 0);
				const FPlaceRows OfFirstThen = PlaceRows();
				GivePlaceRows(OfClone);
				const std::string Second = World.Open();
				CHECK(Second != First && Core::FileStore()->Read(Key, 0, 100) == "of both");
				GivePlaceRows(OfFirstThen);
				CHECK_EQ(World.Open(), First);
				WaitSince(std::chrono::hours(3));
				CHECK_EQ(World.Open(), First);
				CHECK(Has(WhyNothingGoes(), "reading-" + Second));
			});
		});
		Run("file places: a mark from before there were words is kept once, by whoever comes first", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const std::string Mark = World.Mark(First);
				const std::string Fingerprint = Mark.substr(0, Mark.find('\n'));
				World.Notes->Write(First, "database", Fingerprint);
				GiveClaim({});
				CHECK_EQ(World.Open(), First);
				CHECK(Claim().Since > 0 && World.Mark(First) == Fingerprint + "\n" + Claim().Word);
				GiveClaim({}); // the copy, which has the settings of before too
				CHECK(World.Open() != First);
			});
		});
	}

	void FolderOfBeforeTests()
	{
		constexpr const char* OfFolder = "database.files_folder_claim";
		Run("file places: a copy of the whole server given a bucket takes none of the first's files out of the folder they share", [=]
		{
			FPlaceWorld const World(true);
			const std::string Folder = World.Files.Folder.string();
			Core::SetFileStore(Core::OpenDatabaseFiles(Folder));
			const std::string First = SettingOf("database.uuid");
			const std::string Key = KeyOf(AddBytes("of the first"));
			const std::string OtherKey = KeyOf(AddBytes("of both"));
			const FPlaceRows Copied = PlaceRows(); // here somebody copies the whole server
			const auto InFolder = [&](const std::string& Of)
			{ return Core::OpenFolderStore(Folder, First)->SizeOf(Of).has_value(); };
			const std::string Mark = Core::NotesInFolder(Folder)->Read(First, "database").value_or("");
			RestartPostgres(); // the copy has one of its own
			CHECK_EQ(World.Open(), First);
			LookAfterFiles(); // before the first one has looked again
			CHECK(World.Holds(First, Key) && World.Holds(First, OtherKey) && InFolder(Key) && InFolder(OtherKey));
			CHECK(Core::NotesInFolder(Folder)->Read(First, "database") == Mark && SettingOf("database.files_home") == "bucket the-bucket");
			const FPlaceRows OfCopy = PlaceRows();

			GivePlaceRows(Copied);
			Core::SetFileStore(Core::OpenDatabaseFiles(Folder));
			CHECK(SettingOf("database.uuid") == First && FileNotices().empty()); // its mark is as it left it
			const FPlaceRows OfFirst = PlaceRows();

			GivePlaceRows(OfCopy);
			WaitSince(std::chrono::hours(3));
			WaitSince(std::chrono::hours(3), OfFolder);
			CHECK_EQ(World.Open(), First);
			LookAfterFiles();
			CHECK(WhyNothingGoes().empty() && InFolder(Key) && InFolder(OtherKey));
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["ir.attachment"], FDomain{{.Field = "store_key", .OperatorCode = ST_EQ, .Value = OtherKey}}));
				Env.Commit();
			});
			ClearDaily();
			CHECK(!World.Holds(First, OtherKey) && Going() == 0 && InFolder(OtherKey)); // the copy's own goes, and the first's stays

			GivePlaceRows(OfFirst);
			Core::SetFileStore(Core::OpenDatabaseFiles(Folder));
			CHECK(Core::FileStore()->Read(Key, 0, 100) == "of the first" && Core::FileStore()->Read(OtherKey, 0, 100) == "of both");
		});
		Run("file places: files brought from its own folder into a bucket go from there once it is certain whose the folder is", [=]
		{
			FPlaceWorld const World(true);
			const std::string Folder = World.Files.Folder.string();
			Core::SetFileStore(Core::OpenDatabaseFiles(Folder));
			const st_id Deleted = AddBytes("deleted later");
			const std::string First = SettingOf("database.uuid");
			const std::string Key = KeyOf(AddBytes("kept"));
			const std::string DeletedKey = KeyOf(Deleted);
			const auto Notes = Core::NotesInFolder(Folder);
			const auto InFolder = [&](const std::string& Of)
			{ return Core::OpenFolderStore(Folder, First)->SizeOf(Of).has_value(); };
			RestartPostgres();
			CHECK_EQ(World.Open(), First);
			LookAfterFiles();
			CHECK(World.Holds(First, Key) && InFolder(Key));
			WaitSince(std::chrono::hours(3)); // of the bucket it is certain
			CHECK_EQ(World.Open(), First);
			CHECK(Has(WhyNothingGoes(), "folder they were in before"));
			CHECK(FileNotices().empty()); // it is a matter of time only
			Delete(Deleted);
			CHECK(Going() == 1 && World.Holds(First, DeletedKey) && InFolder(DeletedKey));
			WaitSince(std::chrono::seconds((3 * 3600) - 100), OfFolder);
			LookAfterFiles();
			CHECK(InFolder(Key));
			WaitSince(std::chrono::hours(3), OfFolder);
			const std::string Before = Notes->Read(First, "database").value_or("");
			CHECK_EQ(World.Open(), First);
			const std::string Now = Notes->Read(First, "database").value_or("");
			CHECK(Now != Before && WhyNothingGoes().empty()); // it changes the word there, for whoever else looks
			Notes->Write(First, "reading-another", "no moment");
			CHECK(Has(WhyNothingGoes(), "folder they were in before"));
			LookAfterFiles();
			CHECK(InFolder(Key));
			Notes->Remove(First, "reading-another");
			ClearDaily();
			CHECK(Going() == 0 && !World.Holds(First, DeletedKey) && !InFolder(DeletedKey));
			LookAfterFiles();
			CHECK(!InFolder(Key) && World.Holds(First, Key) && Core::FileStore()->Read(Key, 0, 100) == "kept");
			CHECK(Notes->Read(First, "database") != Now); // and again every hour
		});
		Run("file places: files that stay for good in the folder of a database that was in a bucket before it had a claim there are told of once, when all are home", [=]
		{
			FPlaceWorld const World(true);
			const std::string Folder = World.Files.Folder.string();
			Core::SetFileStore(Core::OpenDatabaseFiles(Folder));
			const std::string First = SettingOf("database.uuid");
			const std::string Key = KeyOf(AddBytes("of before"));
			const st_id Lost = AddBytes("lost");
			const auto InFolder = Core::OpenFolderStore(Folder, First);
			InFolder->Remove(KeyOf(Lost));
			CHECK_EQ(World.Open(), First);
			GivePlaceRows({{OfFolder, ""}}); // as a version before left it
			LookAfterFiles();
			CHECK(World.Holds(First, Key) && FileNotices().size() == 1 && Has(FileNotices().at(0), "were not found")); // the folder is not to be deleted yet
			Delete(Lost);
			LookAfterFiles();
			LookAfterFiles();
			CHECK(InFolder->SizeOf(Key).has_value() && FileNotices().size() == 2);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Told = Base::Search(Env["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "files folder"}});
				CHECK(Told.Ids().size() == 1 && Told.Get("times").AsInt() == 1 && Has(std::string(Told.Get("name").AsStr()), First));
			});
		});
		Run("file places: nothing is told of the folder of before when no file is in it", [=]
		{
			FPlaceWorld const World(true);
			Core::SetFileStore(Core::OpenDatabaseFiles(World.Files.Folder.string()));
			CHECK_EQ(World.Open(), SettingOf("database.uuid"));
			GivePlaceRows({{OfFolder, ""}});
			LookAfterFiles();
			CHECK(FileNotices().empty() && SettingOf("database.files_home") == "bucket the-bucket");
		});
		Run("file places: a copy that takes a new name in a bucket has no claim to the folder of the old one", [=]
		{
			FPlaceWorld const World(true);
			const std::string Folder = World.Files.Folder.string();
			Core::SetFileStore(Core::OpenDatabaseFiles(Folder));
			const std::string First = SettingOf("database.uuid");
			const std::string Key = KeyOf(AddBytes("of the first"));
			World.Notes->Make(First, "database", "another database\nx");
			const std::string Second = World.Open();
			CHECK(Second != First && SettingOf(OfFolder).empty());
			HasHadItsPlace(std::chrono::hours(2));
			LookAfterFiles();
			CHECK(World.Holds(Second, Key) && Core::OpenFolderStore(Folder, First)->SizeOf(Key).has_value());
		});
		Run("file places: a copy says that it reads in a place of before that has no mark, as one brought back from a backup", []
		{
			FPlaceWorld const World(false);
			const std::string Earlier = std::format("{:036}", 1);
			const std::string Unmarked = std::format("{:036}", 2);
			CHECK(World.Notes->Make(Earlier, Core::CopiedNote, ""));
			std::filesystem::create_directories(World.Files.Folder / Unmarked);
			GivePlaceRows({{"database.files_before", Earlier + "," + Unmarked}});
			const std::string Own = World.Open();
			CHECK(World.Notes->NotesOf(Earlier, "reading-") == FStrings{"reading-" + Own} && World.Notes->NotesOf(Unmarked, "reading-").empty());
		});
	}

	void HalfwayTests()
	{
		Run("file places: a server that stops while it changes the word leaves a mark the database knows", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const std::string Mark = World.Mark(First);
				const std::string Fingerprint = Mark.substr(0, Mark.find('\n'));
				Core::FPlaceClaim Planned = Claim();
				Planned.Next = "planned";
				GiveClaim(Planned); // stopped before the mark was written
				CHECK(WhyNothingGoes().empty());
				CHECK_EQ(World.Open(), First);
				CHECK(Claim().Word == "planned" && Claim().Next.empty() && World.Mark(First) == Fingerprint + "\nplanned");
				Planned.Word = "planned";
				Planned.Next = "the-next";
				GiveClaim(Planned);
				World.Notes->Write(First, "database", Fingerprint + "\nthe-next"); // stopped after it
				CHECK(WhyNothingGoes().empty());
				CHECK_EQ(World.Open(), First);
				CHECK_EQ(Claim().Word, "the-next");
				World.Notes->Write(First, "database", ""); // stopped between making it and writing it
				CHECK(!WhyNothingGoes().empty());
				CHECK_EQ(World.Open(), First);
				CHECK(World.Mark(First) == Fingerprint + "\n" + Claim().Word && FileNotices().empty());
			});
		});
		Run("file places: one whose mark cannot be read is not taken for another database's: the start is refused", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const std::string Mark = World.Mark(First);
				const std::filesystem::path File = World.Files.Folder / First / "database";
				const st_id Lost = AddBytes("old");
				const std::string Key = KeyOf(Lost);
				if (World.bBucket)
				{
					World.House.RefusedMethod = "GET";
					World.House.Refuses = 403;
				}
				else
				{ // there, and no file that can be read
					std::filesystem::remove(File);
					std::filesystem::create_directory(File);
				}
				CHECK_ERROR("cannot be read", World.Open());
				CHECK(SettingOf("database.uuid") == First && SettingOf("database.files_before").empty());
				Delete(Lost); // the row goes; whose the bytes are cannot be told, so they stay
				CHECK_EQ(Going(), 1);
				World.House.Refuses = 0;
				if (!World.bBucket)
				{
					std::filesystem::remove(File);
					World.Notes->Write(First, "database", Mark);
				}
				CHECK(World.Holds(First, Key));
				CHECK_EQ(World.Open(), First);
			});
		});
		Run("file places: what a claim says comes back as it was written, and is empty where nothing was", []
		{
			const Core::FPlaceClaim Some = Core::FPlaceClaim::Read(Core::FPlaceClaim{.Word = "word", .Next = "", .Run = "run", .Since = 12, .Taken = 34}.Text());
			CHECK(Some.Word == "word" && Some.Next.empty() && Some.Run == "run" && Some.Since == 12 && Some.Taken == 34);
			CHECK(Some.Knows("word") && !Some.Knows("") && !Some.Knows("run"));
			const Core::FPlaceClaim None = Core::FPlaceClaim::Read("");
			CHECK(None.Word.empty() && None.Next.empty() && None.Run.empty() && None.Since == 0 && None.Taken == 0 && !None.Knows(""));
		});
	}

	void ReaderTests()
	{
		Run("file places: while a copy still reads files there none goes; one that has all there is lets go, though one is lost", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const st_id File = AddBytes("of both");
				const st_id Lost = AddBytes("lost");
				const std::string Key = KeyOf(File);
				const std::string LostKey = KeyOf(Lost);
				LookAfterFiles();
				const std::string Mark = World.Mark(First);
				const FPlaceRows OfFirst = PlaceRows();
				CHECK(!OfFirst.at("database.files_home").empty());
				const auto AsFirst = [&]
				{
					GivePlaceRows(OfFirst);
					World.Notes->Write(First, "database", Mark);
					CHECK_EQ(World.Open(), First);
				};
				const auto Readers = [&]
				{ return World.Notes->NotesOf(First, "reading-"); };
				World.StoreOf(First)->Remove(LostKey);
				World.Notes->Write(First, "database", "another database\nx"); // as a copy finds it
				const std::string Second = World.Open();
				CHECK(Second != First && Readers() == FStrings{"reading-" + Second});
				HasHadItsPlace(std::chrono::seconds((2 * 3600) - 100)); // another server of the copy may still add files to the first place
				LookAfterFiles();
				CHECK(!World.Holds(Second, Key) && Readers().size() == 1 && FileNotices().empty());
				const FPlaceRows OfSecond = PlaceRows();
				CHECK_EQ(OfSecond.at("database.files_home"), OfFirst.at("database.files_home")); // what it was told

				AsFirst();
				CHECK(Has(WhyNothingGoes(), "still reads files there") && Has(WhyNothingGoes(), Second));
				Delete(File);
				CHECK(World.Holds(First, Key) && Going() == 1);

				GivePlaceRows(OfSecond);
				CHECK_EQ(World.Open(), Second);
				HasHadItsPlace(std::chrono::hours(2));
				AsSystem([&](FEnv& Env) { // the copy still has the file: its row was there before, and is not one made to name deleted bytes
					Core::Owner(Env.Raw())->Store().Insert("ir_attachment", {{"name", Core::FVal::OfStr("plan.txt")}, {"store_key", Core::FVal::OfStr(Key)}, {"ready", Core::FVal::From(FValue(true).Raw)}});
					Env.Commit();
				});
				LookAfterFiles();
				CHECK(World.Holds(Second, Key) && Readers().empty()); // the lost one is not there, and holds nothing back
				CHECK(FileNotices().size() == 1 && Has(FileNotices().at(0), "1 files of the database were not found"));
				CHECK(!Has(SettingOf("database.files_home"), Second) && SettingOf("database.files_apart") == Second);
				CHECK_EQ(World.Open(), Second); // and it leaves no new note
				CHECK(Readers().empty());
				World.StoreOf(First)->Put(LostKey, 0, "found again");
				LookAfterFiles();
				CHECK(World.Holds(Second, LostKey) && Has(SettingOf("database.files_home"), Second) && Readers().empty());

				AsSystem([&](FEnv& Env) { // the first deleted it
					Core::Owner(Env.Raw())->Store().Remove("ir_attachment", Base::Search(Env["ir.attachment"], FDomain{{.Field = "store_key", .OperatorCode = ST_EQ, .Value = Key}}).Ids());
					Env.Commit();
				});
				AsFirst();
				CHECK(WhyNothingGoes().empty());
				ClearDaily();
				CHECK(!World.Holds(First, Key) && World.Holds(Second, Key));
			});
		});
		Run("file places: a file that is there but could not be brought keeps the note of the copy", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const std::string Key = KeyOf(AddBytes("hard to reach"));
				World.Notes->Write(First, "database", "another database\nx");
				const std::string Second = World.Open();
				HasHadItsPlace(std::chrono::hours(2));
				const std::filesystem::path File = World.Files.Folder / First / Key.substr(0, 2) / Key;
				if (World.bBucket)
				{
					World.House.CopyErrorsInside = 1000;
				}
				else
				{ // there, and no file that can be brought
					std::filesystem::remove(File);
					std::filesystem::create_directory(File);
				}
				LookAfterFiles();
				CHECK(!World.Holds(Second, Key) && World.Notes->NotesOf(First, "reading-").size() == 1);
				CHECK(SettingOf("database.files_apart").empty() && FileNotices().size() == 1);
			});
		});
		Run("file places: a copy whose shared folder is away, or stands empty, does not say that nothing is left there", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const std::string Key = KeyOf(AddBytes("on the share"));
				if (World.bBucket)
				{ // not yet brought from the folder to the bucket by the first
					World.StoreOf(First)->Remove(Key);
					Core::OpenFolderStore(World.Files.Folder.string(), First)->Put(Key, 0, "on the share");
				}
				World.Notes->Write(First, "database", "another database\nx");
				const std::string Second = World.Open();
				HasHadItsPlace(std::chrono::hours(2));
				const std::filesystem::path Shared = World.Files.Folder;
				const std::filesystem::path Away = Shared.string() + "-away";
				// The bucket has its places in it, so there an empty folder is not told from one that never held any.
				for (const bool bEmpty : World.bBucket ? std::vector<bool>{false} : std::vector<bool>{false, true})
				{
					Core::FFileRounds().LookAfterFiles([&, Step = 0](const std::function<void()>& Work) mutable
					{
						if (Step++ == 1) // the mark was looked at, and from here on the share is away
						{
							MoveFolder(Shared, Away);
							if (bEmpty)
							{
								std::filesystem::create_directories(Shared / Second);
							}
						}
						Work();
						return true;
					});
					std::filesystem::remove_all(Shared);
					MoveFolder(Away, Shared);
					CHECK_EQ(SettingOf("database.files_apart"), "");
					CHECK_EQ(World.Open(), Second);
					CHECK(!World.Holds(Second, Key) && World.Notes->NotesOf(First, "reading-") == FStrings{"reading-" + Second});
				}
				LookAfterFiles();
				CHECK(World.Holds(Second, Key) && World.Notes->NotesOf(First, "reading-").empty());
			});
		});
		Run("file places: a copy of a copy lets go of the place it can ask, though the one before that is gone and a file is lost", []
		{
			const FPlaceWorld World(false);
			const std::string First = World.Open();
			World.StoreOf(First)->Remove(KeyOf(AddBytes("lost")));
			World.Notes->Write(First, "database", "another database\nx");
			const std::string Second = World.Open();
			World.Notes->Write(Second, "database", "another database\nx");
			const std::string Third = World.Open();
			CHECK_EQ(SettingOf("database.files_before"), First + "," + Second);
			CHECK_EQ(World.Notes->NotesOf(Second, "reading-"), FStrings{"reading-" + Third});
			std::filesystem::remove_all(World.Files.Folder / First); // with its database
			HasHadItsPlace(std::chrono::hours(2));
			LookAfterFiles();
			CHECK_EQ(SettingOf("database.files_apart"), Third);
			CHECK(World.Notes->NotesOf(Second, "reading-").empty());
		});
		Run("file places: one that still lies where all files were at first, and could not be brought, keeps the note of the copy too", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const std::string Key = KeyOf(AddBytes("hard to reach"));
				World.StoreOf(First)->Remove(Key); // the first has not brought it to its own place yet
				World.Notes->Write(First, "database", "another database\nx");
				const std::string Second = World.Open();
				HasHadItsPlace(std::chrono::hours(2));
				const std::filesystem::path Shared = World.Files.Folder / Key.substr(0, 2) / Key;
				std::filesystem::create_directories(Shared); // there, and no file that can be brought
				LookAfterFiles();
				// Looked at on the disk: a store opened here would take what lies there for its own, and move it.
				CHECK(!std::filesystem::exists(World.Files.Folder / Second / Key.substr(0, 2) / Key) && World.Notes->NotesOf(First, "reading-").size() == 1);
				CHECK(SettingOf("database.files_apart").empty() && FileNotices().size() == 1);
				std::filesystem::remove(Shared);
				Core::OpenFolderStore(World.Files.Folder.string())->Put(Key, 0, "within reach");
				LookAfterFiles();
				CHECK(World.Holds(Second, Key) && World.Notes->NotesOf(First, "reading-").empty());
				CHECK(std::filesystem::exists(Shared)); // the first may still name it
			});
		});
		Run("file places: a server that stops before it has said whether all is home leaves the note of the copy", []
		{
			FPlaceWorld World(false);
			const std::string First = World.Open();
			const std::string Key = KeyOf(AddBytes("hard to reach"));
			World.Notes->Write(First, "database", "another database\nx");
			const std::string Second = World.Open();
			HasHadItsPlace(std::chrono::hours(2));
			const auto Readers = [&]
			{ return World.Notes->NotesOf(First, "reading-").size(); };
			// Goes through the files with a server that leaves out its steps from one on, that one only or all. Whether it left out any.
			const auto Stopped = [](int From, bool bAll)
			{
				bool bStopped = false;
				Core::FFileRounds().LookAfterFiles([&, Step = 0](const std::function<void()>& Work) mutable
				{
					const int This = Step++;
					if (This == From || (bAll && This > From))
					{
						bStopped = true;
						return false;
					}
					Work();
					return true;
				});
				return bStopped;
			};
			const std::filesystem::path File = World.Files.Folder / First / Key.substr(0, 2) / Key;
			std::filesystem::remove(File);
			std::filesystem::create_directory(File); // there, and no file that can be brought
			int Steps = 0;
			for (; Stopped(Steps, false); ++Steps)
			{
				CHECK(Readers() == 1 && !Has(SettingOf("database.files_home"), Second) && SettingOf("database.files_apart").empty());
			}
			CHECK(Steps > 4);
			std::filesystem::remove(File);
			World.StoreOf(First)->Put(Key, 0, "within reach");
			for (Steps = 0; Stopped(Steps, true); ++Steps)
			{
				CHECK((Readers() == 0) == Has(SettingOf("database.files_home"), Second));
			}
			CHECK(Readers() == 0 && Has(SettingOf("database.files_home"), Second));
		});
		Run("file places: of the places in a removed database's folder only those that were its alone may go", []
		{
			const FKeptFiles Files;
			const auto Notes = Core::NotesInFolder(Files.Folder.string());
			const auto Id = [](int Number)
			{ return std::format("{:036}", Number); };
			const Core::FPlaceOwner Owner{.Own = Id(1), .Fingerprint = "print", .Running = "run", .Claim = {.Word = "word", .Next = "", .Run = "run", .Since = 0, .Taken = 0}};
			const auto Why = [&](int Number)
			{ return Core::WhyPlaceStays(*Notes, Id(Number), Owner, {Id(2), Id(3)}); };
			const auto Put = [&](int Number, const std::string& Note, const std::string& Text)
			{ Notes->Write(Id(Number), Note, Text); };
			for (int Number = 1; Number <= 4; ++Number)
			{
				std::filesystem::create_directories(Files.Folder / Id(Number));
			}
			// From before there were marks: its own and those it used before, and nobody else's.
			CHECK(Why(1).empty() && Why(2).empty() && Has(Why(4), "nothing says"));
			CHECK(Has(Core::WhyPlaceStays(*Notes, Id(1), {}, {}), "nothing says")); // it cannot be asked any more
			Put(1, "database", "print\nword");
			CHECK(Why(1).empty());
			Put(1, "database", "print\nanother");
			CHECK(Has(Why(1), "marked by another database"));
			// A place of before is the first's, unless it was brought beside the copy.
			Put(2, "database", "print of the first\nword");
			CHECK(Has(Why(2), "nothing says"));
			Put(2, Core::CopiedNote, "");
			CHECK(Why(2).empty());
			Put(4, "database", "print\nword");
			Put(4, Core::CopiedNote, "");
			CHECK(Has(Why(4), "nothing says"));
			// Somebody else reads there; its own note says nothing.
			Put(2, "reading-" + Id(1), "no moment");
			CHECK(Why(2).empty());
			Put(2, "reading-" + Id(5), "no moment");
			CHECK(Has(Why(2), "reading-" + Id(5)));
			Put(3, "reading-" + Id(5), "no moment");
			CHECK(Has(Why(3), "reading-" + Id(5)));
		});
		Run("file places: what a server that stopped while it copied a file left goes after a day, and nothing else does", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::filesystem::path Folder = World.Files.Folder / World.Open() / "aa";
				const std::filesystem::path Another = World.Files.Folder / "another" / "aa";
				const std::string Half = std::string(16, 'a') + ".new";
				const std::string HalfOfBefore = std::string(64, 'b') + ".new";
				const std::string Key = std::string(64, 'c');
				const auto Write = [](const std::filesystem::path& File, int HoursAgo)
				{
					std::filesystem::create_directories(File.parent_path());
					std::ofstream(File, std::ios::binary) << "some of it";
					std::filesystem::last_write_time(File, std::filesystem::file_time_type::clock::now() - std::chrono::hours(HoursAgo));
				};
				const FStrings Stay{Key, std::string(16, 'a') + ".new.txt", std::string(15, 'a') + ".new", std::string(16, 'x') + ".new", std::string(16, 'a')};
				for (const std::string& Name : Stay)
				{
					Write(Folder / Name, 25);
				}
				Write(Folder / Half, 25);
				Write(Folder / HalfOfBefore, 25);
				Write(Folder / (std::string(16, 'd') + ".new"), 23); // it may be under way
				Write(Another / Half, 25);
				ClearDaily();
				CHECK(!std::filesystem::exists(Folder / Half) && !std::filesystem::exists(Folder / HalfOfBefore));
				CHECK(std::filesystem::exists(Folder / (std::string(16, 'd') + ".new")) && std::filesystem::exists(Another / Half));
				CHECK(std::ranges::all_of(Stay, [&](const std::string& Name)
				{ return std::filesystem::exists(Folder / Name); }));
			});
		});
		Run("file places: a copy that was not seen for a month holds nothing back, and one that is there says so again every hour", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string First = World.Open();
				const auto Days = [](int Ago)
				{ return std::to_string(Now().AddDays(-Ago).Micros / 1000000) + "\na copy\n"; };
				World.Notes->Write(First, "reading-1", Days(31));
				CHECK_EQ(WhyNothingGoes(), "");
				World.Notes->Write(First, "reading-2", Days(29));
				CHECK(Has(WhyNothingGoes(), "reading-2"));
				World.Notes->Write(First, "reading-2", "no moment");
				CHECK(Has(WhyNothingGoes(), "reading-2"));
				World.Notes->Remove(First, "reading-2");
				World.Notes->Write(First, "database", "another database\nx");
				const std::string Reader = "reading-" + World.Open();
				const std::string Old = Days(31);
				World.Notes->Write(First, Reader, Old);
				(void)World.Open();
				CHECK(World.Notes->Read(First, Reader).value_or(Old) != Old);
			});
		});
		Run("file places: whether files may go is asked anew before each lot of them", []
		{
			// A store in which a copy begins to read as soon as the first file goes.
			struct FWatchedStore : Core::IFileStore
			{
				FWatchedStore() = default;
				FWatchedStore(const FWatchedStore&) = delete;
				FWatchedStore& operator=(const FWatchedStore&) = delete;
				FWatchedStore(FWatchedStore&&) = delete;
				FWatchedStore& operator=(FWatchedStore&&) = delete;
				~FWatchedStore() override = default;
				std::function<void()> OnFirst{};
				int Removed = 0;
				void Put(const std::string& /*Key*/, uint64_t /*At*/, std::string_view /*Bytes*/) noexcept override
				{
				}
				[[nodiscard]] std::string Read(const std::string& /*Key*/, uint64_t /*At*/, size_t /*Most*/) const noexcept override
				{
					return {};
				}
				void Remove(const std::string& /*Key*/) override
				{
					if (++Removed == 1)
					{
						OnFirst();
					}
				}
			};
			FPlaceWorld World(false);
			const std::string First = World.Open();
			const auto Store = std::make_shared<FWatchedStore>();
			Store->StandIn(std::make_shared<const Core::FFilePlace>(World.Notes, First, std::vector<std::string>(), nullptr));
			Store->OnFirst = [&]
			{ World.Notes->Write(First, "reading-another", "now"); };
			Core::SetFileStore(Store);
			Core::FDatabase* Database = nullptr;
			AsSystem([&](FEnv& Env)
			{
				std::vector<FVals> Rows;
				Rows.reserve(201);
				for (int Index = 0; Index < 201; ++Index)
				{
					Rows.push_back(Env.Vals({{"store_key", std::format("{:064}", Index)}}));
				}
				Env["ir.attachment.going"].CreateMany(Rows);
				Env.Commit();
				Database = Core::Owner(Env.Raw())->OwningDatabase;
			});
			Core::RemoveNotedFiles(Database);
			CHECK(Store->Removed == 200 && Going() == 1);
		});
		Run("file places: whoever deletes a file waits for one lot of bytes at the most, and the clean-up takes all the rest (551)", []
		{
			InBoth([](FPlaceWorld& World)
			{
				(void)World.Open();
				const st_id File = AddBytes("one");
				AsSystem([&](FEnv& Env)
				{
					std::vector<FVals> Rows;
					Rows.reserve(401);
					for (int Index = 0; Index < 401; ++Index)
					{
						Rows.push_back(Env.Vals({{"store_key", std::format("{:064}", Index)}}));
					}
					Env["ir.attachment.going"].CreateMany(Rows);
					Env.Commit();
				});
				CHECK_EQ(Going(), int64_t{401});
				Delete(File);
				CHECK_EQ(Going(), int64_t{202}); // of 402
				ClearDaily();
				CHECK_EQ(Going(), int64_t{0});
			});
		});
		Run("file places: a place is a database's id and nothing else, so that no path is ever made of what a row says (467)", []
		{
			InBoth([](FPlaceWorld& World)
			{
				const std::string Outside = (World.Files.Folder.parent_path() / (World.Files.Folder.filename().string() + "-outside")).string();
				for (const std::string& Bad : {std::string(), std::string(".."), "../" + std::filesystem::path(Outside).filename().string(), Outside, std::string(36, '.'), std::string("0b8a3a52-0000-4000-8000-00000000/../")})
				{
					CHECK_ERROR("not the name of a database's files", World.Notes->Read(Bad, "database"));
					CHECK_ERROR("not the name of a database's files", World.Notes->Make(Bad, "database", "mine"));
					CHECK_ERROR("not the name of a database's files", World.Notes->Write(Bad, "database", "mine"));
					CHECK_ERROR("not the name of a database's files", World.Notes->Remove(Bad, "database"));
					CHECK_ERROR("not the name of a database's files", World.Notes->NotesOf(Bad, "reading-"));
				}
				CHECK_ERROR("not the name of a database's files", Core::OpenFolderStore(World.Files.Folder.string(), "../" + std::filesystem::path(Outside).filename().string()));
				CHECK(!std::filesystem::exists(Outside) && World.House.All().empty());
			});
		});
		Run("file places: in a store that takes no notice of \"only if it is not there\" a copy still takes a place of its own (533)", []
		{
			FPlaceWorld World(true);
			World.House.bIgnoresConditions = true;
			const std::string First = World.Open();
			const st_id File = AddBytes("the first's");
			const std::string Key = KeyOf(File);
			const std::string Mark = "another database\nx";
			CHECK(!World.Notes->Make(First, "database", "mine"));
			World.Notes->Write(First, "database", Mark); // as a copy finds it: it came with the records
			const std::string Second = World.Open();
			CHECK(Second != First && World.Mark(First) == Mark && World.Mark(Second) != "none");
			Delete(File);
			ClearDaily();
			CHECK(World.Holds(First, Key) && World.Mark(First) == Mark);
		});
		Run("file places: what a copy deletes goes from the folder the database manager brought for it too, and from no other", []
		{
			FPlaceWorld const World(false);
			const std::string First = World.Open();
			const st_id One = AddBytes("one");
			const st_id Two = AddBytes("two");
			const st_id Three = AddBytes("three");
			const std::string OneKey = KeyOf(One);
			const std::string TwoKey = KeyOf(Two);
			const std::string ThreeKey = KeyOf(Three);
			World.Notes->Write(First, "database", "another database\nx");
			CHECK(World.Open() != First);
			Delete(One); // it may be the other's
			CHECK(World.Holds(First, OneKey) && Going() == 0);
			CHECK(World.Notes->Make(First, Core::CopiedNote, "") && World.Notes->Make(First, "reading-another", ""));
			Delete(Two); // a copy of the whole server still reads there
			CHECK(World.Holds(First, TwoKey) && Going() == 0);
			World.Notes->Remove(First, "reading-another");
			Delete(Three);
			CHECK(!World.Holds(First, ThreeKey) && World.Holds(First, OneKey) && Going() == 0);
		});
		Run("file places: a server that stops while files are brought home says nothing of them, and goes on the next time", []
		{
			FPlaceWorld const World(true);
			Core::SetFileStore(Core::OpenDatabaseFiles(World.Files.Folder.string()));
			const std::string One = KeyOf(AddBytes("one"));
			const std::string Two = KeyOf(AddBytes("two"));
			const std::string Own = World.Open();
			for (int Steps = 0; Steps < 40 && SettingOf("database.files_home").empty(); ++Steps)
			{ // stopped after each of its steps, once
				Core::FFileRounds().LookAfterFiles([Left = Steps](const std::function<void()>& Work) mutable
				{
					if (Left-- == 0)
					{
						return false;
					}
					Work();
					return true;
				});
				CHECK(Core::FileStore()->Read(One, 0, 9) == "one" && Core::FileStore()->Read(Two, 0, 9) == "two");
			}
			CHECK_EQ(SettingOf("database.files_home"), "bucket the-bucket");
			CHECK(World.Holds(Own, One) && World.Holds(Own, Two));
		});
		Run("file places: of two servers with folders of their own, the files of both come into the bucket, and only then are they all home", []
		{
			FPlaceWorld World(true);
			const std::filesystem::path Other = World.Files.Folder.string() + "-other";
			std::filesystem::create_directories(Other);
			const auto Opened = [&](const std::filesystem::path& Folder)
			{ Core::SetFileStore(Server::OpenDatabaseBucket(World.House.Place(), Folder.string())); };
			Core::SetFileStore(Core::OpenDatabaseFiles(World.Files.Folder.string()));
			const std::string Here = KeyOf(AddBytes("on the first"));
			Opened(Other); // the second server is the first to look
			LookAfterFiles();
			CHECK(SettingOf("database.files_home").empty() && FileNotices().size() == 1);
			CHECK_ERROR("cannot be read", Core::FileStore()->Read(Here, 0, 100));
			Opened(World.Files.Folder);
			LookAfterFiles();
			CHECK_EQ(SettingOf("database.files_home"), "bucket the-bucket");
			Opened(Other);
			CHECK_EQ(Core::FileStore()->Read(Here, 0, 100), "on the first");
			std::filesystem::remove_all(Other);
		});
	}

	void ServerFilePlaceTestsEach()
	{
		CloneTests();
		FolderOfBeforeTests();
		HalfwayTests();
		ReaderTests();
	}
} // namespace

extern const FArea ServerFilePlaceTests;
constinit const FArea ServerFilePlaceTests("file places", {}, ServerFilePlaceTestsEach);
