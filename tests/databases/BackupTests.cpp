// Backups as files, the files beside a copy, and the settings file the master password is kept in.
#include "AccessRights.h"
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/ConfigFile.h"
#include "basics/Crypto.h"
#include "basics/OpenFile.h"
#include "basics/OwnAccount.h"
#include "basics/Text.h"
#include "databases/DatabaseFiles.h"
#include "databases/DatabaseManager.h"
#include "databases/ManagerWorld.h"
#include "worlds/FixedText.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <limits>
#include <miniz.h>
#include <system_error>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constexpr double AnyDisk = 0; // no share of the disk is left free: a test brings a few bytes, and is not refused where the disk is nearly full
	void SayNothing(uint64_t /*unused*/, uint64_t /*unused*/) noexcept
	{
	}

	void SettingTests()
	{
		Run("config: one setting is changed, and all else stays as it was written", []
		{
			const auto With = [](const char* Text)
			{ return Core::WithConfigValue(Text, "admin_passwd", "new"); };
			CHECK_EQ(With("[options]\ndb_name = a\nadmin_passwd = old\n; a word\nhttp_port = 1\n"), std::string("[options]\ndb_name = a\nadmin_passwd = new\n; a word\nhttp_port = 1\n"));
			CHECK_EQ(With("[options]\r\nAdmin_Passwd: old\r\nx = 1\r\n"), std::string("[options]\r\nadmin_passwd = new\r\nx = 1\r\n"));
			CHECK_EQ(With("# first\n[options]\n; admin_passwd =\nx = 1"), std::string("# first\n[options]\nadmin_passwd = new\n; admin_passwd =\nx = 1"));
			CHECK_EQ(With("[options]\nadmin_passwd = a,\n  b,\n  c\nx = 1\n"), std::string("[options]\nadmin_passwd = new\nx = 1\n"));
			CHECK_EQ(With("[options]\nadmin_passwd = a,\n\tb\nx = 1\n"), std::string("[options]\nadmin_passwd = new\nx = 1\n"));
			CHECK_EQ(With("[options]\nx = a,\n  b\nadmin_passwd = old\n"), std::string("[options]\nx = a,\n  b\nadmin_passwd = new\n")); // another's list stays
			CHECK_EQ(With("[options]\nx = 1\n[options]\ny = 2\n"), std::string("[options]\nadmin_passwd = new\nx = 1\n[options]\ny = 2\n"));
			CHECK_EQ(With("[other]\nadmin_passwd = old"), std::string("[other]\nadmin_passwd = old\n[options]\nadmin_passwd = new\n"));
			CHECK_EQ(With("[options]"), std::string("[options]\nadmin_passwd = new\n"));
			CHECK_EQ(With(""), std::string("[options]\nadmin_passwd = new\n"));
		});
		Run("databases: the master password is kept sealed in the settings file, and a short one is refused", []
		{
			const FOwnFolder Own("master");
			const FileSystem::path File = Own.Path / Core::PathFrom("café.conf");
			WriteText(File, "[options]\ndbfilter = %d\n");
			CHECK_ERROR("12 characters", Databases::KeepMasterPassword(Core::Utf8Of(File), "eleven chrs"));
			CHECK_ERROR("no settings file", Databases::KeepMasterPassword("", Master));
			CHECK_ERROR("cannot be read", Databases::KeepMasterPassword(Core::Utf8Of(Own.Path / "none.conf"), Master));
			CHECK_EQ(TextOf(File), std::string("[options]\ndbfilter = %d\n"));
			const std::string Sealed = Databases::KeepMasterPassword(Core::Utf8Of(File), "twelve chars");
			bool bReplace = false;
			CHECK(Core::Crypto::CheckPassword("twelve chars", Sealed, bReplace));
			CHECK_EQ(TextOf(File), "[options]\nadmin_passwd = " + Sealed + "\ndbfilter = %d\n");
			// Another account may use the file as before: a server that is not started by whoever types the password (893).
			CHECK(!Core::WhoCanChange(File).bOthers);
			OpenToAll(File);
			Databases::KeepMasterPassword(Core::Utf8Of(File), "twelve more chars");
			CHECK(Core::WhoCanChange(File).bOthers);
		});
	}

	constexpr FFixedText Id = "01234567-89ab-cdef-0123-456789abcdef";
	constexpr FFixedText FirstFile = "ab11111111111111111111111111111111111111111111111111111111111111", SecondFile = "cd22222222222222222222222222222222222222222222222222222222222222";

	// A number as a zip holds it, the lowest byte first.
	std::string AsBytes(uint64_t Number, size_t Count)
	{
		const auto Held = std::bit_cast<std::array<char, sizeof(Number)>>(Number); // as every computer Strata runs on holds it
		return std::string(Held.begin(), Held.end()).substr(0, Count);
	}

	// Where the list at the end of a zip speaks of one of its files.
	size_t ListedAt(const std::string& Zip, const std::string& Name)
	{
		constexpr size_t BeforeName = 46;
		const size_t At = Zip.rfind(Name) - BeforeName;
		CHECK_EQ(Zip.substr(At, 4), "PK\x01\x02");
		return At;
	}

	// The same zip, whose list says so many bytes of one of its files, and so many as they are packed, in numbers of 64 bits.
	std::string WithSizes(std::string Zip, const std::string& Name, uint64_t Size, uint64_t Packed)
	{
		const size_t At = ListedAt(Zip, Name);
		const size_t End = Zip.rfind("PK\x05\x06");
		const std::string More = AsBytes(1, 2) + AsBytes(16, 2) + AsBytes(Size, 8) + AsBytes(Packed, 8);
		const auto Length = NumberCutTo<unsigned char>(Zip.at(End + 12)) + (256U * NumberCutTo<unsigned char>(Zip.at(End + 13)));
		Zip.replace(End + 12, 4, AsBytes(Length + More.size(), 4)); // of the list
		Zip.replace(At + 20, 8, std::string(8, '\xFF'));            // the sizes are further on
		Zip.replace(At + 30, 2, AsBytes(More.size(), 2));
		return Zip.insert(At + 46 + Name.size(), More);
	}

	// Zips made to mislead whoever reads them (857).
	void MadeUpZipTests()
	{
		const std::string Good = R"({"strata_backup": 1})";
		Run("backup: a zip with a long remark at its end is read, and one that says other sizes than it holds is refused", [Manifest = std::string(Good)]
		{
			const FOwnFolder Own("backup_sizes");
			const FileSystem::path File = Own.Path / "b.zip";
			const FileSystem::path Records = Own.Path / "records";
			const auto Read = [&](const std::string& Zip)
			{
				WriteText(File, Zip);
				Databases::ReadBackup(File, Records, Own.Path / "files", true, SayNothing, AnyDisk);
			};
			const std::string Kept = "filestore/ab/" + FirstFile;
			WriteZip(File, {{"manifest.json", Manifest}, {"records.dump", "xyz"}, {Kept, "of a record"}});
			const std::string Whole = TextOf(File);
			Read(Whole.substr(0, Whole.size() - 2) + AsBytes(5000, 2) + std::string(5000, 'c'));
			CHECK_EQ(TextOf(Records), "xyz");
			std::string Longer = Whole; // kept as it is, not packed: both sizes have to be the same
			Longer.replace(ListedAt(Whole, "records.dump") + 24, 4, AsBytes(4, 4));
			CHECK_ERROR("not a zip", Read(Longer));
			Read(WithSizes(Whole, "records.dump", 3, 3));
			CHECK_ERROR("could not be taken out", Read(WithSizes(Whole, "records.dump", 3, 0))); // no byte of it
			CHECK_ERROR("could not be taken out", Read(WithSizes(Whole, "records.dump", 3, std::numeric_limits<uint64_t>::max() - 40)));
			CHECK_ERROR("could not be taken out", Read(WithSizes(Whole, "records.dump", 1, 3)));
			CHECK_EQ(TextOf(Records), "");                                      // not a byte more than the one there was room asked for
			constexpr uint64_t Huge = std::numeric_limits<uint64_t>::max() - 5; // with the other file's eleven bytes past the end of the numbers
			CHECK_ERROR("some of the disk has to stay free", Read(WithSizes(Whole, "records.dump", Huge, 3)));
		});
		Run("backup: what a damaged file copies from before its beginning is nothing, never what was in the server's memory", [Manifest = std::string(Good)]
		{
			const FOwnFolder Own("backup_window");
			mz_zip_archive Zip{};
			CHECK(mz_zip_writer_init_heap(&Zip, 0, 0) == MZ_TRUE);
			CHECK(mz_zip_writer_add_mem(&Zip, "manifest.json", Manifest.data(), Manifest.size(), MZ_BEST_SPEED) == MZ_TRUE);
			const std::string Three(3, '\0');
			const std::string Packed("\x03\x02\x00", 3); // packed: the byte before, three times, and the end
			constexpr mz_uint32 Sum = 0xFF41D912;        // the CRC-32 of three zero bytes
			CHECK(mz_zip_writer_add_mem_ex(&Zip, "records.dump", Packed.data(), Packed.size(), nullptr, 0, static_cast<mz_uint>(MZ_BEST_SPEED) | static_cast<mz_uint>(MZ_ZIP_FLAG_COMPRESSED_DATA), Three.size(), Sum) == MZ_TRUE);
			void* Data = nullptr;
			size_t Size = 0;
			CHECK(mz_zip_writer_finalize_heap_archive(&Zip, &Data, &Size) == MZ_TRUE);
			WriteText(Own.Path / "b.zip", {static_cast<const char*>(Data), Size});
			mz_free(Data);
			mz_zip_writer_end(&Zip);
			Databases::ReadBackup(Own.Path / "b.zip", Own.Path / "records", Own.Path / "files", true, SayNothing, AnyDisk);
			CHECK_EQ(TextOf(Own.Path / "records"), Three);
		});
	}

	// What is no backup, or not one this Strata reads.
	void RefusedTests()
	{
		Run("backup: nothing is brought back that would fill the disk: a share of it stays free", []
		{
			const FOwnFolder Own("backup_room");
			Databases::RefuseWithoutRoom(Own.Path, 0, 0);
			CHECK_ERROR("some of the disk has to stay free", Databases::RefuseWithoutRoom(Own.Path, 0, 1));
			CHECK_ERROR("some of the disk has to stay free", Databases::RefuseWithoutRoom(Own.Path, std::numeric_limits<uint64_t>::max(), 0));
		});
		Run("backup: files in a folder with a long path are brought, backed up and brought back like any other", []
		{
			const FOwnFolder Own("backup_long");
			const FileSystem::path Long = Core::OfAnyLength(LongFolderIn(Own.Path));
			const FileSystem::path File = FileSystem::path(FirstFile.substr(0, 2)) / FirstFile;
			WriteText(Long / "files" / File, "kept");
			Databases::BringFiles(Long / "files", Long / "linked", SayNothing);
			Databases::BringFiles(Long / "linked", Long / "copied", SayNothing, [](const FileSystem::path&, const FileSystem::path&) noexcept
			{ return false; }); // as between two disks
			CHECK(TextOf(Long / "linked" / File) == "kept" && TextOf(Long / "copied" / File) == "kept");
			WriteText(Own.Path / "records", "all");
			Databases::WriteBackup(Own.Path / "b.zip", {.Database = "acme", .Made = "today", .Dump = Own.Path / "records", .Files = Long / "copied"}, SayNothing);
			Databases::ReadBackup(Own.Path / "b.zip", Own.Path / "again", Long / "back", true, SayNothing, AnyDisk);
			CHECK_EQ(TextOf(Long / "back" / File), std::string("kept"));
			DropFolder(Long);
			CHECK(!FileSystem::exists(Long));
		});
		Run("backup: a link among a database's files is not followed: nothing from elsewhere on the computer gets into a backup or a copy", []
		{
			const FOwnFolder Own("backup_link");
			WriteText(Own.Path / "elsewhere", "a secret of the computer's");
			WriteText(Own.Path / "files" / FirstFile.substr(0, 2) / FirstFile, "kept");
			const FileSystem::path Link = Own.Path / "files" / SecondFile.substr(0, 2) / SecondFile;
			FileSystem::create_directories(Link.parent_path());
			std::error_code Refused;
			FileSystem::create_symlink(Own.Path / "elsewhere", Link, Refused);
			if (Refused)
			{
				Skip("this account may not make links", "an account that may make links");
				return;
			}
			Databases::BringFiles(Own.Path / "files", Own.Path / "copy", [](uint64_t, uint64_t) noexcept {});
			CHECK(TextOf(Own.Path / "copy" / FirstFile.substr(0, 2) / FirstFile) == "kept" && !FileSystem::exists(Own.Path / "copy" / SecondFile.substr(0, 2) / SecondFile));
		});
		Run("backup: what is none, or damaged, or of a later Strata, is refused with the reason", []
		{
			const FOwnFolder Own("backup_bad");
			const FileSystem::path File = Own.Path / "b.zip";
			const FileSystem::path Out = Own.Path / "out";
			FileSystem::create_directories(Out);
			const auto Read = [&]
			{ Databases::ReadBackup(File, Out / "records", Out / "files", true, SayNothing, AnyDisk); };
			const std::string Good = R"({"strata_backup": 1})";
			CHECK_ERROR("not a zip", Read()); // none at all
			WriteText(File, "this is a letter, not a backup");
			CHECK_ERROR("not a zip", Read());
			WriteText(File, "");
			CHECK_ERROR("not a zip", Read());
			WriteZip(File, {{"dump.sql", "select 1"}});
			CHECK_ERROR("no manifest.json", Read());
			WriteZip(File, {{"manifest.json", Good}});
			CHECK_ERROR("no records.dump", Read());
			for (const char* Bad : {"", "[]", "{}", R"({"strata_backup": "1"})", "{\"strata_backup\": "})
			{
				WriteZip(File, {{"manifest.json", Bad}, {"records.dump", "x"}});
				CHECK_ERROR("no backup of a Strata database", Read());
			}
			WriteZip(File, {{"manifest.json", R"({"strata_backup": 2})"}, {"records.dump", "x"}});
			CHECK_ERROR("later Strata", Read());
			WriteZip(File, {{"manifest.json", std::string(70'000, ' ') + Good}, {"records.dump", "x"}});
			CHECK_ERROR("manifest.json cannot be read", Read());
			CHECK(FileSystem::is_empty(Out));
			std::string Padded = R"({"strata_backup": 1, "x": ")";
			Padded += std::string((size_t{64} * 1024) - Padded.size() - 2, ' ') + "\"}"; // 64 KiB: still read
			WriteZip(File, {{"manifest.json", Padded}, {"records.dump", "x"}});
			Read();
			CHECK_EQ(TextOf(Out / "records"), std::string("x"));
			CHECK_ERROR("could not be taken out", Databases::ReadBackup(File, Out, Out / "files", true, SayNothing, AnyDisk)); // a folder is there
			FileSystem::remove(Out / "records");
			// One letter of the records changed on the way.
			WriteZip(File, {{"manifest.json", Good}, {"records.dump", std::string(5000, 'q')}});
			std::string Bytes = TextOf(File);
			char& Letter = Bytes.at(Bytes.find("records.dump") + 14);
			Letter = NumberCutTo<char>(NumberCutTo<unsigned char>(Letter) ^ 0x55U);
			WriteText(File, Bytes);
			CHECK_ERROR("damaged", Read());
		});
		Run("backup: no path somebody made up in one leads anywhere", []
		{
			const FOwnFolder Own("backup_paths");
			const FileSystem::path File = Own.Path / "b.zip";
			const FileSystem::path Out = Own.Path / "out";
			FileSystem::create_directories(Out);
			WriteZip(File, {{"manifest.json", R"({"strata_backup": 1})"}, {"records.dump", "x"}, {"filestore/../../evil", "e"}, {"../evil", "e"}, {"filestore/" + Id + "/../../../evil", "e"}, {"filestore/C:/evil", "e"}, {"evil", "e"}});
			Databases::ReadBackup(File, Out / "records", Out / "files", true, SayNothing, AnyDisk);
			CHECK(TextOf(Out / "records") == "x" && !FileSystem::exists(Out / "files"));
			CHECK(!FileSystem::exists(Own.Path / "evil") && !FileSystem::exists(Out / "evil"));
		});
	}

	void BackupTests()
	{
		Run("backup: where files have one name each, one that somebody was still adding is brought again, whole", []
		{
			const FOwnFolder Own("bring_copies");
			const FileSystem::path File = Own.Path / "a" / Id / "ab" / FirstFile;
			const FileSystem::path Brought = Own.Path / "b" / Id / "ab" / FirstFile;
			int Asked = 0;
			const Databases::FLinkFile NoLinks = [&](const FileSystem::path&, const FileSystem::path&) noexcept
			{
				++Asked;
				return false;
			};
			WriteText(File, "half");
			WriteText(Core::PathFrom(Core::Utf8Of(Brought) + ".new") / "x", "in the way"); // what another server copies there at the same moment is left alone
			Databases::BringFiles(Own.Path / "a", Own.Path / "b", SayNothing, NoLinks);
			CHECK_EQ(TextOf(Brought), std::string("half"));
			WriteText(File, "half and the rest");
			Databases::BringFiles(Own.Path / "a", Own.Path / "b", SayNothing, NoLinks);
			CHECK_EQ(TextOf(Brought), std::string("half and the rest"));
			CHECK(Asked == 2 && std::distance(FileSystem::directory_iterator(Brought.parent_path()), FileSystem::directory_iterator()) == 2); // the file, and the other's
			WriteText(Brought, "HALF AND THE REST");                                                                                          // as long: it is whole, and left alone
			Databases::BringFiles(Own.Path / "a", Own.Path / "b", SayNothing, NoLinks);
			CHECK_EQ(TextOf(Brought), std::string("HALF AND THE REST"));
		});
		Run("backup: a file that is shorter or longer than it was when the backup began is not taken for whole", []
		{
			const FOwnFolder Own("backup_short");
			const FileSystem::path Records = Own.Path / "records";
			const auto WriteWith = [&](const char* Meanwhile, const char* Before = "all of the records")
			{
				WriteText(Records, Before);
				Databases::WriteBackup(Own.Path / "a.zip", {.Database = "acme", .Made = "", .Dump = Records, .Files = {}}, [&](uint64_t, uint64_t)
				{ WriteText(Records, Meanwhile); });
			};
			WriteWith("ALL OF THE RECORDS");
			CHECK_ERROR("records.dump could not be read to its end (3 of 18 bytes)", WriteWith("all"));
			CHECK_ERROR("records.dump could not be read to its end (0 of 18 bytes)", WriteWith(""));
			CHECK_ERROR("could not be written", WriteWith("all of the records, and one more"));
			CHECK_ERROR("records.dump could not be read to its end (0 of 0 bytes)", WriteWith("a", ""));
			WriteWith("", "");
		});
		Run("backup: a file a copy has in two places goes in once, the larger one", []
		{
			const FOwnFolder Own("backup_twice");
			const std::string Other = "11111111-89ab-cdef-0123-456789abcdef";
			WriteText(Own.Path / "records", "r");
			WriteText(Own.Path / "files" / Id / "ab" / FirstFile, "whole");
			WriteText(Own.Path / "files" / Other / "ab" / FirstFile, "who");
			WriteText(Own.Path / "files" / Id / "cd" / SecondFile, "wh");
			WriteText(Own.Path / "files" / Other / "cd" / SecondFile, "whole too");
			WriteText(Own.Path / "files" / Id / "database", "its mark");
			WriteText(Own.Path / "files" / Other / "database", "another's");
			Databases::WriteBackup(Own.Path / "a.zip", {.Database = "acme", .Made = "", .Dump = Own.Path / "records", .Files = Own.Path / "files"}, SayNothing);
			Databases::ReadBackup(Own.Path / "a.zip", Own.Path / "again", Own.Path / "out", true, SayNothing, AnyDisk);
			const auto Out = [&](const std::string& Place, const std::string& Name)
			{ return FileSystem::exists(Own.Path / "out" / Place / Name.substr(0, 2) / Name) ? TextOf(Own.Path / "out" / Place / Name.substr(0, 2) / Name) : "none"; };
			CHECK(Out(Id, FirstFile) == "whole" && Out(Other, FirstFile) == "none" && Out(Id, SecondFile) == "none" && Out(Other, SecondFile) == "whole too");
			CHECK(TextOf(Own.Path / "out" / Id / "database") == "its mark" && TextOf(Own.Path / "out" / Other / "database") == "another's");
		});
		Run("backup: only a database's own files are files of one", []
		{
			for (const std::string& Good : FStrings{Id + "/database", Id + "/ab/" + FirstFile, "ab/" + FirstFile})
			{
				CHECK(Databases::IsFilePlace(Good));
			}
			for (const std::string& Bad : FStrings{"", "database", Id, Id + "/other", "cd/" + FirstFile, "/ab/" + FirstFile, "../ab/" + FirstFile, Id + "/../" + FirstFile, Id + "/ab/" + FirstFile + "/x", Id + "/ab/" + FirstFile + ".exe", Id + "\\ab\\" + FirstFile, "abc/abc" + std::string(61, '1'), Id + "/" + Id + "/ab/" + FirstFile, Id + "/ab/" + FirstFile + "/", Id + "//ab/" + FirstFile, " ab/" + FirstFile, "ab/" + FirstFile + " ", Id + "/ab /" + FirstFile})
			{
				CHECK(!Databases::IsFilePlace(Bad));
			}
		});
		Run("backup: the password reaches pg_dump through a file, as it is, with the signs that file gives a meaning written out", []
		{
			CHECK_EQ(Databases::PasswordFileLine("plain"), "*:*:*:*:plain\n");
			CHECK_EQ(Databases::PasswordFileLine("caf\xC3\xA9:x\\y*"), "*:*:*:*:caf\xC3\xA9\\:x\\\\y*\n"); // é stays two bytes of UTF-8
			CHECK_EQ(Databases::PasswordFileLine(""), "*:*:*:*:\n");
			CHECK_ERROR("line break", Databases::PasswordFileLine("one\ntwo"));
			CHECK_ERROR("line break", Databases::PasswordFileLine("one\rtwo"));
		});
		Run("backup: what goes in comes out, with the files and their mark for a copy, without the mark for one moved", []
		{
			const FOwnFolder Own("backup");
			const std::string Records = std::string("PGDMP\0\x01", 7) + std::string(300'000, 'r');
			WriteText(Own.Path / "records", Records);
			WriteText(Own.Path / "files" / Id / "database", "its mark");
			WriteText(Own.Path / "files" / Id / "ab" / FirstFile, "one file");
			WriteText(Own.Path / "files" / "cd" / SecondFile, ""); // of before each database had a folder
			WriteText(Own.Path / "files" / "notes.txt", "nobody's");
			FileSystem::create_directories(Own.Path / "files" / "ef" / ("ef" + std::string(62, '3'))); // a folder, named as a file is
			CHECK_ERROR("could not be written", Databases::WriteBackup(Own.Path / "none" / "a.zip", {"acme", "", Own.Path / "records", {}}, SayNothing));
			std::vector<uint64_t> Told;
			Databases::WriteBackup(Own.Path / "a.zip", {.Database = "acme", .Made = "2026-12-17 10:00:00", .Dump = Own.Path / "records", .Files = Own.Path / "files"}, [&](uint64_t Done, uint64_t Of)
			{ Told.push_back(Done); CHECK_EQ(Of, Records.size() + 16); });
			CHECK(Told.size() == 4 && Told.at(0) == 0 && Told.at(1) == Records.size() && Told.at(3) >= Records.size() + 8);
			for (const bool bCopy : {true, false})
			{
				const FileSystem::path Out = Own.Path / (bCopy ? "copy" : "moved");
				FileSystem::create_directories(Out);
				std::vector<std::pair<uint64_t, uint64_t>> Read;
				Databases::ReadBackup(Own.Path / "a.zip", Out / "records", Out / "files", bCopy, [&](uint64_t Done, uint64_t Of)
				{ Read.emplace_back(Done, Of); }, AnyDisk);
				CHECK(Read.size() == (bCopy ? 4U : 3U) && Read.at(0).first == 0 && Read.at(1).first == Records.size());
				CHECK(Read.at(0).second == Records.size() + (bCopy ? 16 : 8));
				CHECK(TextOf(Out / "records") == Records);
				CHECK_EQ(TextOf(Out / "files" / Id / "ab" / FirstFile), std::string("one file"));
				CHECK(FileSystem::exists(Out / "files" / "cd" / SecondFile) && !FileSystem::exists(Out / "files" / "notes.txt"));
				CHECK_EQ(FileSystem::exists(Out / "files" / Id / "database"), bCopy);
			}
			// Stopped in the middle of it.
			const Databases::FTellProgress Stop = Throwing(FError("enough"));
			CHECK_ERROR("enough", Databases::ReadBackup(Own.Path / "a.zip", Own.Path / "again", Own.Path / "again_files", true, Stop, AnyDisk));
			CHECK_ERROR("enough", Databases::BringFiles(Own.Path / "files", Own.Path / "brought", Stop));
		});
		Run("backup: files are brought beside a copy once, and each keeps its own", []
		{
			const FOwnFolder Own("bring");
			WriteText(Own.Path / "a" / Id / "ab" / FirstFile, "one");
			Databases::BringFiles(Own.Path / "a", Own.Path / "b", SayNothing);
			WriteText(Own.Path / "a" / Id / "cd" / SecondFile, "two");
			Databases::BringFiles(Own.Path / "a", Own.Path / "b", SayNothing);
			CHECK_EQ(TextOf(Own.Path / "b" / Id / "cd" / SecondFile), std::string("two"));
			FileSystem::remove_all(Own.Path / "a");
			CHECK_EQ(TextOf(Own.Path / "b" / Id / "ab" / FirstFile), std::string("one"));
			Databases::BringFiles(Own.Path / "none", Own.Path / "c", SayNothing);
			Databases::FoldersToDisk(Own.Path / "b");
			CHECK(!FileSystem::exists(Own.Path / "c"));
		});
	}

	void DatabasesBackupTestsEach()
	{
		SettingTests();
		BackupTests();
		RefusedTests();
		MadeUpZipTests();
	}
} // namespace

extern const FArea DatabasesBackupTests;
constinit const FArea DatabasesBackupTests("database_backups", {}, DatabasesBackupTestsEach);
