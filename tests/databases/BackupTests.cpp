// Backups as files, the files beside a copy, and the settings file the master password is kept in.
#include "basics/ConfigFile.h"
#include "basics/Crypto.h"
#include "databases/DatabaseFiles.h"
#include "databases/DatabaseManager.h"
#include "databases/ManagerWorld.h"

#include <algorithm>

using namespace Strata;

namespace
{
	const Databases::FTellProgress SayNothing = [](uint64_t, uint64_t) {};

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
		});
	}

	const std::string Id = "01234567-89ab-cdef-0123-456789abcdef";
	const std::string Key = "ab" + std::string(62, '1'), Second = "cd" + std::string(62, '2');

	// What is no backup, or not one this Strata reads.
	void RefusedTests()
	{
		Run("backup: what is none, or damaged, or of a later Strata, is refused with the reason", []
		{
			const FOwnFolder Own("backup_bad");
			const FileSystem::path File = Own.Path / "b.zip", Out = Own.Path / "out";
			FileSystem::create_directories(Out);
			const auto Read = [&]
			{ Databases::ReadBackup(File, Out / "records", Out / "files", true, SayNothing); };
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
			Padded += std::string(size_t(64) * 1024 - Padded.size() - 2, ' ') + "\"}"; // 64 KiB: still read
			WriteZip(File, {{"manifest.json", Padded}, {"records.dump", "x"}});
			Read();
			CHECK_EQ(TextOf(Out / "records"), std::string("x"));
			CHECK_ERROR("could not be taken out", Databases::ReadBackup(File, Out, Out / "files", true, SayNothing)); // a folder is there
			FileSystem::remove(Out / "records");
			// One letter of the records changed on the way.
			WriteZip(File, {{"manifest.json", Good}, {"records.dump", std::string(5000, 'q')}});
			std::string Bytes = TextOf(File);
			Bytes[Bytes.find("records.dump") + 14] ^= 0x55;
			WriteText(File, Bytes);
			CHECK_ERROR("damaged", Read());
		});
		Run("backup: no path somebody made up in one leads anywhere", []
		{
			const FOwnFolder Own("backup_paths");
			const FileSystem::path File = Own.Path / "b.zip", Out = Own.Path / "out";
			FileSystem::create_directories(Out);
			WriteZip(File, {{"manifest.json", R"({"strata_backup": 1})"}, {"records.dump", "x"}, {"filestore/../../evil", "e"}, {"../evil", "e"}, {"filestore/" + Id + "/../../../evil", "e"}, {"filestore/C:/evil", "e"}, {"evil", "e"}});
			Databases::ReadBackup(File, Out / "records", Out / "files", true, SayNothing);
			CHECK(TextOf(Out / "records") == "x" && !FileSystem::exists(Out / "files"));
			CHECK(!FileSystem::exists(Own.Path / "evil") && !FileSystem::exists(Out / "evil"));
		});
	}

	void BackupTests()
	{
		Run("backup: only a database's own files are files of one", []
		{
			for (const std::string& Good : {Id + "/database", Id + "/ab/" + Key, "ab/" + Key})
			{
				CHECK(Databases::IsFilePlace(Good));
			}
			for (const std::string& Bad : {std::string(), std::string("database"), Id, Id + "/other", "cd/" + Key, "/ab/" + Key, "../ab/" + Key, Id + "/../" + Key, Id + "/ab/" + Key + "/x", Id + "/ab/" + Key + ".exe", Id + "\\ab\\" + Key, "abc/abc" + std::string(61, '1'), Id + "/" + Id + "/ab/" + Key, Id + "/ab/" + Key + "/", Id + "//ab/" + Key, " ab/" + Key, "ab/" + Key + " ", Id + "/ab /" + Key})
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
			WriteText(Own.Path / "files" / Id / "ab" / Key, "one file");
			WriteText(Own.Path / "files" / "cd" / Second, ""); // of before each database had a folder
			WriteText(Own.Path / "files" / "notes.txt", "nobody's");
			FileSystem::create_directories(Own.Path / "files" / "ef" / ("ef" + std::string(62, '3'))); // a folder, named as a file is
			CHECK_ERROR("could not be written", Databases::WriteBackup(Own.Path / "none" / "a.zip", {"acme", "", Own.Path / "records", {}}, SayNothing));
			std::vector<uint64_t> Told;
			Databases::WriteBackup(Own.Path / "a.zip", {"acme", "2026-12-17 10:00:00", Own.Path / "records", Own.Path / "files"}, [&](uint64_t Done, uint64_t Of)
			{ Told.push_back(Done); CHECK_EQ(Of, Records.size() + 16); });
			CHECK(Told.size() == 4 && Told[0] == 0 && Told[1] == Records.size() && Told[3] >= Records.size() + 8);
			for (const bool bCopy : {true, false})
			{
				const FileSystem::path Out = Own.Path / (bCopy ? "copy" : "moved");
				FileSystem::create_directories(Out);
				std::vector<std::pair<uint64_t, uint64_t>> Read;
				Databases::ReadBackup(Own.Path / "a.zip", Out / "records", Out / "files", bCopy, [&](uint64_t Done, uint64_t Of)
				{ Read.emplace_back(Done, Of); });
				CHECK(Read.size() == (bCopy ? 4u : 3u) && Read[0].first == 0 && Read[1].first == Records.size());
				CHECK(Read[0].second == Records.size() + (bCopy ? 16 : 8));
				CHECK(TextOf(Out / "records") == Records);
				CHECK_EQ(TextOf(Out / "files" / Id / "ab" / Key), std::string("one file"));
				CHECK(FileSystem::exists(Out / "files" / "cd" / Second) && !FileSystem::exists(Out / "files" / "notes.txt"));
				CHECK_EQ(FileSystem::exists(Out / "files" / Id / "database"), bCopy);
			}
			// Stopped in the middle of it.
			const Databases::FTellProgress Stop = [](uint64_t, uint64_t)
			{ throw FError("enough"); };
			CHECK_ERROR("enough", Databases::ReadBackup(Own.Path / "a.zip", Own.Path / "again", Own.Path / "again_files", true, Stop));
			CHECK_ERROR("enough", Databases::BringFiles(Own.Path / "files", Own.Path / "brought", Stop));
		});
		Run("backup: files are brought beside a copy once, and each keeps its own", []
		{
			const FOwnFolder Own("bring");
			WriteText(Own.Path / "a" / Id / "ab" / Key, "one");
			Databases::BringFiles(Own.Path / "a", Own.Path / "b", SayNothing);
			WriteText(Own.Path / "a" / Id / "cd" / Second, "two");
			Databases::BringFiles(Own.Path / "a", Own.Path / "b", SayNothing);
			CHECK_EQ(TextOf(Own.Path / "b" / Id / "cd" / Second), std::string("two"));
			FileSystem::remove_all(Own.Path / "a");
			CHECK_EQ(TextOf(Own.Path / "b" / Id / "ab" / Key), std::string("one"));
			Databases::BringFiles(Own.Path / "none", Own.Path / "c", SayNothing);
			CHECK(!FileSystem::exists(Own.Path / "c"));
		});
	}
} // namespace

static const FArea GArea("database_backups", {}, []
{
	SettingTests();
	BackupTests();
	RefusedTests();
});
