// The server's settings: what a strata.conf may look like, and which of the command line, the environment and the file counts.
#include "Harness.h"
#include "OutgoingRule.h"
#include "basics/Text.h"
#include "server/BucketRequest.h"
#include "server/MonitorReport.h"
#include "server/RedisBridge.h"

#include "Strata/Sdk.h"
#include "basics/ComputerMemory.h"
#include "basics/ConfigFile.h"
#include "server/ServerSettings.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresReach.h"
#include "worlds/OwnWord.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <limits>
#include <map>
#include <string>
#include <tuple>
#include <vector>

using namespace Strata;

namespace
{
	// A folder of its own with a settings file in it, and an environment that holds only what a test puts there.
	struct FSettingsWorld
	{
		std::filesystem::path Folder = std::filesystem::temp_directory_path() / ("strata-settings-" + std::to_string(std::filesystem::hash_value(std::filesystem::current_path())) + "-" +
		                                                                         std::to_string(std::bit_cast<uintptr_t>(this)));
		std::map<std::string, std::string> Environment{};
		std::vector<std::string> Left{}, Warnings{};

		explicit FSettingsWorld(const std::string& Text = "") noexcept(false)
		{
			std::filesystem::create_directories(Folder);
			if (!Text.empty())
			{
				Write("strata.conf", Text);
			}
		}
		~FSettingsWorld()
		{
			DropFolder(Folder);
		}
		FSettingsWorld(const FSettingsWorld&) = delete;
		FSettingsWorld& operator=(const FSettingsWorld&) = delete;
		FSettingsWorld(FSettingsWorld&&) = delete;
		FSettingsWorld& operator=(FSettingsWorld&&) = delete;

		std::string Write(const std::string& Name, const std::string& Text) const
		{
			std::ofstream(Folder / Name, std::ios::binary) << Text;
			return (Folder / Name).string();
		}
		// A path in the folder, as the settings give it.
		[[nodiscard]] std::string At(const std::string& Path) const
		{
			return Core::Utf8Of((Folder / Path).lexically_normal());
		}
		Server::FServerSettings Read(const std::vector<std::string>& Words = {})
		{
			Left.clear();
			Warnings.clear();
			return Server::ReadServerSettings(Words, Folder.string(), [this](const char* Name)
			{ const auto Found = Environment.find(Name); return Found == Environment.end() ? std::string() : Found->second; }, Left, Warnings);
		}
	};

	// The entries as one text, to compare.
	std::string Told(const std::string& Text)
	{
		std::string Out;
		for (const Core::FConfigEntry& Entry : Core::ReadConfigText(Text))
		{
			Out += std::to_string(Entry.Line) + " " + Entry.Name + "=" + Entry.Value + "|";
		}
		return Out;
	}

	void FileTests()
	{
		Run("settings: a file is read as Odoo reads its own", []
		{
			CHECK_EQ(Told("\xEF\xBB\xBF# first\r\n; second\r\n\r\n[options]\r\nDB_Name = demo\r\ndb_user:me\r\ndb_password = a=b # c;d\r\nempty =\r\n"),
			         std::string("5 db_name=demo|6 db_user=me|7 db_password=a=b # c;d|8 empty=|"));
			CHECK_EQ(Told(""), std::string());
			CHECK_EQ(Told("[other]\nx = 1\n  y\nnot even this\n[options]\nx = 2"), std::string("6 x=2|"));
			CHECK_EQ(Told("[options]\nlist = a,\n  b,\n\tc\nnext = 1"), std::string("2 list=a,b,c|5 next=1|"));
		});
		Run("settings: a line that cannot be meant is named", []
		{
			CHECK_ERROR("line 1: [options] is missing", Told("db_name = demo"));
			CHECK_ERROR("line 2: it has to be", Told("[options]\ndemo"));
			CHECK_ERROR("line 2: it has to be", Told("[options]\n= demo"));
			CHECK_ERROR("line 4: a is given already, in line 2", Told("[options]\na = 1\nb = 2\nA = 3"));
			CHECK_ERROR("line 2: it starts with a space", Told("[options]\n b = 2"));
			CHECK_ERROR("line 3: it starts with a space", Told("[options]\na = 1\n b = 2"));
			CHECK_ERROR("line 1: it starts with a space", Told(" a = 1,\n[options]"));
			CHECK_ERROR("line 1: [options] is missing", Told("[options\na = 1"));
			CHECK_ERROR("line 1: [options] is missing", Told("options]\na = 1"));
		});
	}

	void DatabaseTests()
	{
		Run("settings: the file's db_ settings make the connection, whatever letters the password has", []
		{
			FSettingsWorld World("[options]\ndb_host = there\ndb_port = 5433\ndb_user = me\ndb_password = it's a \\ b\ndb_name = demo\ndb_sslmode = require\n");
			CHECK_EQ(World.Read().Storage, std::string("postgres:host='there' port='5433' user='me' password='it\\'s a \\\\ b' dbname='demo' sslmode='require'"));
			World.Write("strata.conf", "[options]\ndb_host = False\ndb_port = False\ndb_password = None\ndb_name = demo\n");
			CHECK_EQ(World.Read().Storage, std::string("postgres:dbname='demo'"));
		});
		Run("settings: where a PostgreSQL is, is read as libpq reads it, and what cannot be told is not here", []
		{
			const auto IsHere = [](const char* Settings)
			{ return Core::ReachOfPostgres(Settings).bHere; };
			for (const char* Here : {"", "dbname=x", "host=localhost", "host=LocalHost", "host=127.0.0.1", "host=127.1.2.255", "host=127.0.0.0", "host=::1", "host=/var/run/postgresql", "host=@strata", "host='127.0.0.1,localhost'", "host=localhost,", "host=''", "host=localhost hostaddr=''", "host=db.example.com hostaddr=127.0.0.1", "host=db,localhost hostaddr=127.0.0.1,", "postgresql://me@localhost:5433/x", "postgresql:///x", "postgres://[::1]/x"})
			{
				CHECK(IsHere(Here));
			}
			for (const char* Away : {"host=db", "host=10.0.0.5", "host=127.example.com", "host=localhost.example.com", "host=localhost,db", "host=db,localhost", "host='localhost, localhost'", "host=localhost.", "host=127.1", "host=127.0.0.256", "host=127.0.0.1.2", "host=127.0.0.01", "host=127.0.0.-1", "host=127.0..1", "host=127.0.0.x", "host=126.0.0.1", "host=::ffff:127.0.0.1", "host=localhost,db hostaddr=127.0.0.1,", "hostaddr=,10.0.0.5", "host=localhost hostaddr=10.0.0.5", "hostaddr=127.0.0.1,10.0.0.5", "host=db hostaddr=''", "service=erp", "host=localhost service=erp", "host=localhost service=''", "postgresql://me@db.example.com/x", "postgresql://localhost/x?host=db", "postgresql://localhost,db/x"})
			{
				CHECK(!IsHere(Away));
			}
			CHECK_EQ(Core::EncryptionToAdd("host=db"), std::string("verify-full"));
			CHECK(Core::EncryptionToAdd("host=db sslmode=disable").empty() && Core::EncryptionToAdd("host=localhost").empty());
			CHECK_EQ(Core::ReachOfPostgres("host=db sslmode=require").Encryption, std::string("require"));
			CHECK_EQ(Core::ReachOfPostgres("postgresql://db/x?sslmode=verify-ca").Encryption, std::string("verify-ca"));
			CHECK_EQ(Core::ReachOfPostgres("host=db").Encryption, std::string());
			for (const char* Wrong : {"password=hidden and more", "postgresql://hidden:hidden@[/x", "hidden"})
			{
				try
				{
					Core::ReachOfPostgres(Wrong);
					CHECK(false);
				}
				catch (const FError& Said)
				{
					CHECK(Has(Said.what(), "cannot be read") && !Has(Said.what(), "hidden"));
				}
			}
		});
		Run("settings: a word written empty is not filled from the environment, as libpq does not either (908)", []
		{
			const FOwnWord Address("PGHOSTADDR", "127.0.0.1");
			const FOwnWord Host("PGHOST", "db.example.com");
			CHECK(Core::ReachOfPostgres("host=db").bHere && Core::ReachOfPostgres("dbname=x").bHere); // the variable's word: libpq connects there
			CHECK(!Core::ReachOfPostgres("host=db hostaddr=''").bHere);
			CHECK(!Core::ReachOfPostgres("hostaddr=''").bHere);
			CHECK(Core::ReachOfPostgres("host='' hostaddr=''").bHere);
			CHECK_EQ(Core::EncryptionToAdd("host=db hostaddr=''"), std::string("verify-full"));
		});
		Run("settings: a connection that nobody says anything of is checked all the same, whatever program opens it", []
		{
			if (!OnPostgres())
			{
				Skip("connections are PostgreSQL's");
				return;
			}
			const std::string Local = "host=127.0.0.1";
			const size_t At = Program().Postgres.find(Local);
			if (At == std::string::npos)
			{
				Skip("the tests' PostgreSQL is not at 127.0.0.1", "a PostgreSQL at 127.0.0.1");
				return;
			}
			// The same computer by a name that does not say so. The tests' PostgreSQL encrypts nothing.
			const std::string Elsewhere = std::string(Program().Postgres).replace(At, Local.size(), "host=localhost.");
			CHECK_ERROR("could not connect", std::ignore = Core::FPostgresConnection{Elsewhere}); // why stands in the log; that it is there shows the next line
			Core::FPostgresConnection const Chosen(Elsewhere + " sslmode=disable");
			Core::FPostgresConnection const Here(Program().Postgres);
		});
		Run("settings: PostgreSQL on another computer is connected to encrypted and checked, unless the settings file says less", []
		{
			FSettingsWorld World("[options]\ndb_host = db.example.com\ndb_name = demo\n");
			CHECK_EQ(World.Read().Storage, std::string("postgres:host='db.example.com' dbname='demo' sslmode='verify-full'"));
			CHECK_EQ(World.Read({"--db_sslmode", "verify-full"}).DatabaseEncryption, std::string("verify-full"));
			CHECK_EQ(World.Read({"--db_sslrootcert", "/etc/ca.pem"}).Storage, std::string("postgres:host='db.example.com' dbname='demo' sslmode='verify-full' sslrootcert='/etc/ca.pem'"));
			CHECK(!World.Read().bUncheckedDatabase && World.Read({"--db_host", "localhost"}).DatabaseEncryption.empty());
			for (const std::string Less : {"disable", "allow", "prefer", "require", "verify-ca"})
			{ // a word or a variable a server is started with is no place for the choice
				CHECK_ERROR("db_sslmode = " + Less, World.Read({"--db_sslmode", Less}));
				World.Environment = {{"PGSSLMODE", Less}};
				CHECK_ERROR("db_sslmode = " + Less, World.Read());
				World.Environment.clear();
				CHECK_EQ(World.Read({"--db_host", "127.0.0.1", "--db_sslmode", Less}).DatabaseEncryption, Less); // here it is as it was
			}
			World.Write("strata.conf", "[options]\ndb_host = db.example.com\ndb_name = demo\ndb_sslmode = require\n");
			CHECK(World.Read().bUncheckedDatabase && World.Read().DatabaseEncryption == "require");
			CHECK_ERROR("db_sslmode = prefer", World.Read({"--db_sslmode", "prefer"})); // the file's word is for its own choice alone
			CHECK(!World.Read({"--db_sslmode", "verify-full"}).bUncheckedDatabase && !World.Read({"--db_host", "localhost"}).bUncheckedDatabase);
			// Many databases, and the server of one of them.
			World.Write("strata.conf", "[options]\ndb_host = db.example.com\ndbfilter = %d\n");
			CHECK_EQ(World.Read().DatabaseEncryption, std::string("verify-full"));
			CHECK_EQ(World.Read({"-d", "books", "--behind-front-door"}).DatabaseEncryption, std::string("verify-full"));
		});
		Run("settings: a database named in one text is held to the same", []
		{
			FSettingsWorld World;
			const auto Storage = [&](const std::string& Text)
			{ return World.Read({"--db", Text}).Storage; };
			for (const char* Kept : {"memory", "postgres:dbname=x", "postgres[own]:host=127.0.0.1 dbname=x sslmode=disable", "postgresql://localhost/x", "postgres:host=db dbname=x sslmode=verify-full"})
			{
				CHECK_EQ(Storage(Kept), std::string(Kept));
			}
			CHECK_EQ(Storage("postgres[own]:host=db dbname=x"), std::string("postgres[own]:host=db dbname=x sslmode=verify-full"));
			CHECK_EQ(Storage("postgresql://db/x"), std::string("postgresql://db/x?sslmode=verify-full"));
			CHECK_EQ(Storage("postgres://db/x?application_name=a"), std::string("postgres://db/x?application_name=a&sslmode=verify-full"));
			CHECK(World.Warnings.empty());
			// A question mark may be a letter of the password, and the last one of an address (909).
			CHECK_EQ(Storage("postgresql://me:a?b@db/x"), std::string("postgresql://me:a?b@db/x?sslmode=verify-full"));
			CHECK_EQ(Storage("postgresql://me:a?b@db/x?application_name=a"), std::string("postgresql://me:a?b@db/x?application_name=a&sslmode=verify-full"));
			CHECK_EQ(Storage("postgresql://db/x?"), std::string("postgresql://db/x?sslmode=verify-full"));
			CHECK_EQ(Storage("postgres:host=db password=a?b"), std::string("postgres:host=db password=a?b sslmode=verify-full"));
			for (const char* Telling : {"postgres[own]:dbname=x password=hush-hush", "postgresql://me:hush-hush@localhost/x"})
			{ // the programs of a computer are listed with their words (476)
				Storage(Telling);
				CHECK(World.Warnings.size() == 1 && Has(World.Warnings.at(0), "--db says a password") && !Has(World.Warnings.at(0), "hush-hush"));
			}
			CHECK_ERROR("db_sslmode = require", Storage("postgres:host=db dbname=x sslmode=require"));
			CHECK_ERROR("db_sslmode = prefer", World.Read({"--db", "postgres:host=db dbname=x", "--db_sslmode", "prefer"}));
			World.Write("strata.conf", "[options]\ndb_sslmode = require\n");
			CHECK_EQ(Storage("postgres:host=db dbname=x"), std::string("postgres:host=db dbname=x sslmode=require"));
			CHECK(World.Read({"--db", "postgres:host=db dbname=x sslmode=require"}).bUncheckedDatabase);
			// Beside one named by itself the text does not count, whichever of the two is elsewhere.
			World.Write("strata.conf", "[options]\n");
			World.Environment = {{"STRATA_DATABASE", "postgres:host=db dbname=x sslmode=disable"}};
			CHECK_EQ(World.Read({"-d", "other"}).Storage, std::string("postgres:dbname='other'"));
			World.Environment = {{"STRATA_DATABASE", "postgres:dbname=x"}};
			CHECK_ERROR("db_sslmode = require", World.Read({"-d", "other", "--db_host", "db", "--db_sslmode", "require"}));
		});
		Run("settings: the databases that are only read from are reached as the main one is, and held to the same", []
		{
			FSettingsWorld World("[options]\ndb_port = 5433\ndb_user = me\ndb_password = it's\ndb_name = demo\n");
			CHECK(World.Read().ReadHosts.empty());
			const std::string Main = World.Read().Storage;
			const auto Reading = [&](const std::string& Hosts, std::vector<std::string> Words = {})
			{
				Words.insert(Words.end(), {"--db_read_hosts", Hosts});
				return World.Read(Words);
			};
			const std::string Rest = " port='5433' user='me' password='it\\'s' dbname='demo' hostaddr=''";
			CHECK_EQ(Server::ReadingConnectionOf(Reading("localhost")), "host='localhost'" + Rest);
			CHECK_EQ(Server::ReadingConnectionOf(Reading(" 127.0.0.1 ,, 127.0.0.2,")), "host='127.0.0.1,127.0.0.2'" + Rest);
			CHECK(Reading("localhost").Storage == Main && Reading(" , ").ReadHosts.empty());
			// On another computer: encrypted and checked, and less only by the file's word, whichever of the list it is.
			for (const char* Hosts : {"db2", "localhost,db2", "db2,localhost"})
			{
				const Server::FServerSettings Found = Reading(Hosts);
				CHECK(!Found.bUncheckedDatabase && Found.Storage == Main);
				CHECK_EQ(Core::EncryptionToAdd(Server::ReadingConnectionOf(Found)), std::string("verify-full"));
				CHECK_ERROR("db_sslmode = require", Reading(Hosts, {"--db_sslmode", "require"}));
				World.Environment = {{"PGSSLMODE", "disable"}};
				CHECK_ERROR("db_sslmode = disable", Reading(Hosts));
				World.Environment.clear();
			}
			CHECK_EQ(Reading("localhost", {"--db_sslmode", "require"}).DatabaseEncryption, std::string("require"));
			{ // the variable is the main one's address: it makes no other computer this one
				const FOwnWord Address("PGHOSTADDR", "127.0.0.1");
				CHECK_ERROR("db_sslmode = require", Reading("db2", {"--db_sslmode", "require"}));
			}
			CHECK(Has(Server::ReadingConnectionOf(Reading("db2", {"--db_host", "db1"})), "host='db2'") && Has(Server::ReadingConnectionOf(Reading("db2", {"--db_host", "db1"})), "sslmode='verify-full'"));
			World.Write("strata.conf", "[options]\ndb_name = demo\ndb_sslmode = require\ndb_read_hosts = db2,\n  db3\n");
			CHECK(World.Read().bUncheckedDatabase && World.Read().ReadHosts == FStrings({"db2", "db3"}));
			CHECK(Has(Server::ReadingConnectionOf(World.Read()), "sslmode='require'"));
			CHECK(World.Read({"--db_host", "db1"}).bUncheckedDatabase);
			CHECK_ERROR("db_sslmode = prefer", World.Read({"--db_sslmode", "prefer"}));
			CHECK_ERROR("db_read_hosts goes with db_host and db_name", World.Read({"--db", "postgres:dbname=x"}));
			CHECK_EQ(World.Read({"--db", "memory"}).Storage, std::string("memory")); // where there is no other to read from
			// Many databases, and the server of one of them.
			World.Write("strata.conf", "[options]\ndb_read_hosts = db2\ndbfilter = %d\n");
			CHECK_EQ(World.Read().ReadHosts.size(), size_t{1});
			CHECK(Has(Server::ReadingConnectionOf(World.Read({"-d", "books", "--behind-front-door"})), "host='db2' dbname='books'"));
		});
		Run("settings: the command line counts before the environment, and that before the file", []
		{
			FSettingsWorld World("[options]\ndb_user = file\ndb_name = demo\n");
			World.Environment = {{"PGUSER", "environment"}, {"PGPASSWORD", "secret"}};
			CHECK_EQ(World.Read().Storage, std::string("postgres:user='environment' password='secret' dbname='demo'"));
			CHECK_EQ(World.Read({"-r", "typed", "-d", "other"}).Storage, std::string("postgres:user='typed' password='secret' dbname='other'"));
			World.Environment["STRATA_DATABASE"] = "postgres:dbname=whole";
			CHECK_EQ(World.Read().Storage, std::string("postgres:dbname=whole"));
			CHECK_EQ(World.Read({"-d", "other"}).Storage, std::string("postgres:user='environment' password='secret' dbname='other'"));
			CHECK_EQ(World.Read({"--db", "memory"}).Storage, std::string("memory"));
			CHECK_EQ(World.Read({"--address", "127.0.0.1"}).Storage, std::string("postgres:dbname=whole")); // another setting leaves the database alone
		});
		Run("settings: whom a backup is brought back as is read from the file alone, its password with it, and is nobody unless said (513)", []
		{
			FSettingsWorld World("[options]\ndbfilter = %d\ndb_user = strata\n");
			CHECK(World.Read().RestoreUser.empty() && World.Read().RestorePassword.empty());
			World.Write("strata.conf", "[options]\ndbfilter = %d\ndb_user = strata\ndb_restore_user = strata_restore\ndb_restore_password = secret\n");
			const Server::FServerSettings Read = World.Read();
			CHECK(Read.RestoreUser == "strata_restore" && Read.RestorePassword == "secret" && Read.DatabaseUser == "strata" && World.Warnings.empty());
		});
		Run("settings: a server is not started in memory when the file forgot the database's name", []
		{
			FSettingsWorld World("[options]\ndb_password = secret\n");
			CHECK_ERROR("db_name is missing", World.Read());
			CHECK_EQ(World.Read({"-d", "demo"}).Storage, std::string("postgres:password='secret' dbname='demo'"));
			CHECK_EQ(World.Read({"--db", "memory"}).Storage, std::string("memory"));
			World.Write("strata.conf", "[options]\nhttp_port = 8800\n");
			World.Environment["PGUSER"] = "me"; // for other programs: it asks for no database
			CHECK_EQ(World.Read().Storage, std::string());
		});
	}

	void PlaceTests()
	{
		Run("settings: the file is the one named, or the one beside the program", []
		{
			FSettingsWorld World;
			CHECK_EQ(World.Read().File, std::string());
			const std::string Named = World.Write("named.conf", "[options]\nhttp_port = 1\n");
			const std::string Other = World.Write("other.conf", "[options]\nhttp_port = 65535\n");
			World.Write("strata.conf", "[options]\nhttp_port = 3\n");
			CHECK_EQ(World.Read().Port, 3);
			World.Environment["STRATA_RC"] = Other;
			CHECK_EQ(World.Read().Port, 65535);
			CHECK_EQ(World.Read({"-c", Named}).Port, 1);
			CHECK_EQ(World.Read({"--config", Named}).File, World.At("named.conf"));
			CHECK_ERROR("cannot be read", World.Read({"-c", World.At("none.conf")}));
			CHECK_ERROR("-c needs a value", World.Read({"-c"}));
		});
		Run("settings: a folder in the file is meant from where the file is, a typed one from where one stands", []
		{
			FSettingsWorld World("[options]\naddons_path = apps, more/apps,\ndata_dir = data\ndb_name = demo\nclient_dir = ../client\n");
			const Server::FServerSettings Settings = World.Read();
			CHECK_EQ(Settings.AppsFolders.size(), size_t{2});
			CHECK_EQ(Settings.AppsFolders.at(0), World.At("apps"));
			CHECK_EQ(Settings.AppsFolders.at(1), World.At("more/apps"));
			CHECK_EQ(Settings.Client, World.At("../client"));
			CHECK_EQ(Settings.Files, World.At("data") + "/filestore/demo");
			CHECK_EQ(World.Read({"--addons-path", "here"}).AppsFolders.at(0), std::string("here"));
			CHECK_EQ(World.Read({"--db", "postgres:dbname=x"}).Files, World.At("data") + "/filestore");
			CHECK_EQ(World.Read({"--files", "there"}).Files, std::string("there"));
			World.Write("strata.conf", "[options]\ndb_name = demo\naddons_path = " + World.At("whole") + "\n");
			CHECK_EQ(World.Read().AppsFolders.at(0), World.At("whole"));
			CHECK_EQ(World.Read().Files, World.At("strata-files"));
			World.Write("strata.conf", "[options]\nhttp_port = 8800\n");
			CHECK_EQ(World.Read().Files, std::string()); // records in memory: their files go with them
			World.Write("strata.conf", "[options]\nhttp_port =\n");
			CHECK_EQ(World.Read().Port, 8700);
		});
		Run("settings: without a file, files are kept where the server starts", []
		{
			FSettingsWorld World;
			CHECK_EQ(World.Read({"--db", "postgres:dbname=x"}).Files, std::string());
		});
	}

	void ValueTests()
	{
		Run("settings: numbers, choices and lists are checked where they are given", []
		{
			FSettingsWorld World("[options]\nhttp_port = many\n");
			CHECK_ERROR("line 2: http_port takes a number from 1 to 65535", World.Read());
			World.Write("strata.conf", "[options]\nhttps = perhaps\n");
			CHECK_ERROR("line 2: https takes True or False", World.Read());
			World.Write("strata.conf", "[options]\nhttps = Yes\nhttp_enable = False\nserver_names = a , b,,c\nmax_cron_threads = 0\nlimit_memory_mb = 12\nhtp_port = 1\nlimit_time_real = 0\n");
			const Server::FServerSettings Settings = World.Read();
			CHECK(Settings.bEncrypt && !Settings.bAnswers && Settings.Jobs == 0 && Settings.MemoryMb == 12 && Settings.RequestSeconds == 0);
			CHECK(Settings.Names == std::vector<std::string>({"a", "b", "c"}));
			CHECK_EQ(World.Warnings.size(), size_t{1});
			CHECK(World.Warnings.size() == 1 && Strata::HasPart(World.Warnings.at(0), "line 7: htp_port is no setting"));
			for (const char* Port : {"0", "65536", "-1", "8700x", ""})
			{
				CHECK_ERROR("--port takes a number from 1 to 65535", World.Read({"--port", Port}));
			}
			CHECK_ERROR("--jobs takes a number from 0 to 64", World.Read({"--jobs", "65"}));
			CHECK_EQ(World.Read({"--jobs", "64"}).Jobs, 64);
			CHECK_EQ(FSettingsWorld().Read().RequestSeconds, 120);
			CHECK_EQ(FSettingsWorld().Read().BatchSeconds, 600);
			CHECK_EQ(FSettingsWorld("[options]\nlimit_time_batch = 0\n").Read().BatchSeconds, 0);
			CHECK_EQ(World.Read({"--limit-time-batch", "86400"}).BatchSeconds, 86400);
			CHECK_ERROR("--limit-time-batch takes a number from 0 to 86400", World.Read({"--limit-time-batch", "86401"}));
			CHECK_EQ(FSettingsWorld().Read().RestoreSeconds, 259200);
			CHECK_EQ(FSettingsWorld("[options]\nlimit_time_restore = 0\n").Read().RestoreSeconds, 0);
			CHECK_EQ(World.Read({"--limit-time-restore", "2592000"}).RestoreSeconds, 2592000);
			CHECK_ERROR("--limit-time-restore takes a number from 0 to 2592000", World.Read({"--limit-time-restore", "2592001"}));
			CHECK(!FSettingsWorld().Read().bPublicDemo && FSettingsWorld("[options]\npublic_demo = True\n").Read().bPublicDemo && World.Read({"--public-demo", "yes"}).bPublicDemo);
			CHECK_EQ(World.Read({"--limit-time-real", "86400"}).RequestSeconds, 86400);
			CHECK_ERROR("--limit-time-real takes a number from 0 to 86400", World.Read({"--limit-time-real", "86401"}));
			CHECK_EQ(FSettingsWorld().Read().MostConnections, 64);
			CHECK_EQ(World.Read({"--db_maxconn", "10000"}).MostConnections, 10000);
			CHECK_ERROR("--db_maxconn takes a number from 0 to 10000", World.Read({"--db_maxconn", "10001"}));
			// The proxies trusted to say who a request came from: none unless named, in the file or as an option (371).
			CHECK(Settings.TrustedProxies.empty());
			World.Write("strata.conf", "[options]\nproxy_from = 127.0.0.1 , 10.0.0.2\n");
			CHECK(World.Read().TrustedProxies == std::vector<std::string>({"127.0.0.1", "10.0.0.2"}));
			CHECK(World.Read({"--proxy-from", "::1"}).TrustedProxies == std::vector<std::string>({"::1"}));
		});
		Run("settings: memory is limited unless somebody writes that it is not", []
		{
			constexpr size_t Gigabyte = size_t{1} << 30U;
			CHECK_EQ(Server::UsualMemoryMb(64 * Gigabyte, 16), 2048); // half of it, for each of 16
			CHECK_EQ(Server::UsualMemoryMb(16 * Gigabyte, 17), 512);  // the least
			CHECK_EQ(Server::UsualMemoryMb(1 * Gigabyte, 10), 256);   // but never more than a quarter
			CHECK_EQ(Server::UsualMemoryMb(1, 10), 1);
			CHECK_EQ(Server::UsualMemoryMb(std::numeric_limits<size_t>::max(), 10), 1024 * 1024); // the system does not say
			FSettingsWorld World;
			CHECK(World.Read().MemoryMb > 0);
			CHECK(World.Read({"--jobs", "0"}).MemoryMb >= World.Read({"--jobs", "64"}).MemoryMb);
			CHECK_EQ(World.Read({"--limit-memory-mb", "0"}).MemoryMb, 0);
			World.Environment["STRATA_MEMORY_MB"] = " 512 ";
			CHECK_EQ(World.Read().MemoryMb, 512);
			World.Environment["STRATA_MEMORY_MB"] = "lots";
			CHECK_ERROR("STRATA_MEMORY_MB takes a number", World.Read());
		});
		Run("settings: all requests together have half of the memory, a request an hour, a public demo's two minutes, and its disk 2 GB, unless said", []
		{
			FSettingsWorld World;
			const Server::FServerSettings Usual = World.Read();
			const Server::FServerSettings Demo = World.Read({"--public-demo", "yes"});
			CHECK(Usual.AllMemoryMb > 0 && Usual.AllMemoryMb <= 1024 * 1024 && Usual.WholeRequestSeconds == 3600);
			const auto OfComputer = NumberAs<int64_t>(Core::MemoryOfComputer() >> 20U);
			CHECK(Usual.AllMemoryMb == std::min<int64_t>(OfComputer / 2, int64_t{1024} * 1024));
			CHECK(Demo.WholeRequestSeconds == 120 && Demo.DemoDiskMb == 2048);
			const Server::FServerSettings Said = World.Read({"--public-demo", "yes", "--limit-memory-all-mb", "0", "--limit-time-request", "0", "--demo-disk-mb", "1"});
			CHECK(Said.AllMemoryMb == 0 && Said.WholeRequestSeconds == 0 && Said.DemoDiskMb == 1);
			CHECK_ERROR("--demo-disk-mb takes a number from 1", World.Read({"--demo-disk-mb", "0"}));
			// Files have no limit of their own unless it is said, and leave half a gigabyte of the disk free (550).
			CHECK(Usual.MostFilesMb == 0 && Usual.FreeDiskMb == 512);
			const Server::FServerSettings Room = World.Read({"--files-most-mb", "2048", "--files-free-mb", "0"});
			CHECK(Room.MostFilesMb == 2048 && Room.FreeDiskMb == 0);
			// Shared by the front door and the servers of its databases; no limit stays none.
			CHECK_EQ(Server::ShareOfMemoryMb(8192, 4), 2048);
			CHECK_EQ(Server::ShareOfMemoryMb(8192, 1000), 8); // never more together than was said
			CHECK_EQ(Server::ShareOfMemoryMb(8192, 0), 8192);
			CHECK_EQ(Server::ShareOfMemoryMb(10, 4), 2);
			CHECK_EQ(Server::ShareOfMemoryMb(10, 11), 1); // 0 would be no limit
			CHECK_EQ(Server::ShareOfMemoryMb(0, 4), 0);
		});
		Run("settings: the command line's options, by their own names and Odoo's", []
		{
			FSettingsWorld World;
			const Server::FServerSettings Settings = World.Read({"apps", "-i", "sale,project", "--upgrade", "base", "-p", "8069", "--https", "--no-http", "--two-factor-off"});
			CHECK(Settings.Install == std::vector<std::string>({"sale", "project"}) && Settings.Upgrade == std::vector<std::string>({"base"}));
			CHECK(Settings.Port == 8069 && Settings.bEncrypt && !Settings.bAnswers);
			CHECK(World.Left == std::vector<std::string>({"apps", "--two-factor-off"}));
			CHECK(World.Read({"--http-port", "1", "--port", "2"}).Port == 2);
			CHECK(!World.Read({"--only-jobs"}).bAnswers);
			CHECK(World.Read({"--https"}).bEncrypt);
			for (const char* Yes : {"true", "YES", "On", "1"})
			{
				World.Write("strata.conf", std::string("[options]\nhttps = ") + Yes + "\n");
				CHECK(World.Read().bEncrypt);
			}
			for (const char* No : {"false", "No", "OFF", "0"})
			{
				World.Write("strata.conf", std::string("[options]\nhttp_enable = ") + No + "\n");
				CHECK(!World.Read().bAnswers);
			}
			const std::string Explained = Server::ExplainOptions();
			for (const char* Option : {"-c --config", "-d --database", "--http-interface --address", "(or PGHOST)", "--no-http --only-jobs "})
			{
				CHECK(Strata::HasPart(Explained, Option));
			}
			CHECK(!Strata::HasPart(Explained, "that user's password")); // others see what is typed after a command
			CHECK(Strata::HasPart(Explained, "--port <value>") && !Strata::HasPart(Explained, "--https <value>"));
		});
		Run("settings: others connect only encrypted, and a certificate comes with its key", []
		{
			FSettingsWorld World;
			CHECK(!World.Read().bEncrypt && World.Read().IsLocal());
			CHECK(!World.Read({"--address", "localhost"}).bEncrypt && !World.Read({"--address", "::1"}).bEncrypt);
			CHECK(World.Read({"--address", "0.0.0.0"}).bEncrypt);
			CHECK(World.Read({"--certificate", "a", "--key", "b"}).bEncrypt);
			CHECK_ERROR("go together", World.Read({"--certificate", "a"}));
			CHECK_ERROR("go together", World.Read({"--key", "a"}));
			CHECK_ERROR("Strata's own certificate", World.Read({"--certificate", "a", "--key", "b", "--name", "c"}));
			CHECK(World.Read({"--name", "c"}).Names == std::vector<std::string>({"c"}));
		});
		Run("settings: Redis is named by its address, with its name, password and signer beside it, and a wrong address is said", []
		{
			const Server::FRedisSetting Redis = FSettingsWorld("[options]\nredis_url = rediss://cache.example:6380/2\nredis_user = strata\nredis_password = pw\nredis_ca_file = ca.pem\n").Read().Redis;
			CHECK(Redis.IsOn() && Redis.Address == "rediss://cache.example:6380/2" && Redis.User == "strata" && Redis.Password == "pw");
			CHECK(Redis.TrustedFile.ends_with("ca.pem") && Redis.TrustedFile != "ca.pem");
			CHECK(!FSettingsWorld("[options]\n").Read().Redis.IsOn());
			CHECK_ERROR("redis_url: ", FSettingsWorld("[options]\nredis_url = redis://cache.example\n").Read());
			CHECK_ERROR("redis_url: ", FSettingsWorld("[options]\n").Read({"--redis", "http://localhost"}));
		});
		Run("settings: the mail servers inside that may be connected to are named in the file alone, and none are unless it does (460)", []
		{
			CHECK_EQ(Network::WriteOutgoingRule(Server::OutgoingRuleOf(FSettingsWorld("[options]\n").Read())), ";;3000;on");
			FSettingsWorld Named("[options]\nmail_inside_addresses = Mail.Inside.example, 10.0.0.5:2525, [fd00::25]\n");
			CHECK_EQ(Network::WriteOutgoingRule(Server::OutgoingRuleOf(Named.Read())), "[mail.inside.example],[10.0.0.5]:2525,[fd00::25];;3000;on");
			CHECK_ERROR("mail_inside_addresses: ", FSettingsWorld("[options]\nmail_inside_addresses = 10.0.0.5:*\n").Read());
			std::string Most = "a";
			for (size_t Nth = 1; Nth < Network::MostInsidePlaces; ++Nth)
			{
				Most += ",a";
			}
			CHECK_EQ(FSettingsWorld("[options]\nmail_inside_addresses = " + Most + "\n").Read().InsideMail.size(), Network::MostInsidePlaces);
			CHECK_ERROR("more places than 64", FSettingsWorld("[options]\nmail_inside_addresses = " + Most + ",a\n").Read());
			for (const char* const Option : {"--mail-inside-addresses", "--mail-refused-addresses", "--mail-connections"})
			{
				FSettingsWorld Typed("[options]\n");
				Typed.Read({Option, "127.0.0.1"});
				CHECK(Typed.Left.size() == 2); // it is no option
			}
			const auto RuleIn = [](const std::string& Line)
			{ return Network::WriteOutgoingRule(Server::OutgoingRuleOf(FSettingsWorld("[options]\n" + Line + "\n").Read())); };
			CHECK_EQ(RuleIn("mail_refused_addresses = 203.0.113.0/24, 2001:db8::7"), ";203.0.113.0/24,2001:db8::7/128;3000;on");
			CHECK_ERROR("mail_refused_addresses: ", RuleIn("mail_refused_addresses = mail.example"));
			std::string Networks = "10.0.0.1";
			for (size_t Nth = 1; Nth < Network::MostInsidePlaces; ++Nth)
			{
				Networks += ",10.0.0.1";
			}
			CHECK(!RuleIn("mail_refused_addresses = " + Networks).empty());
			CHECK_ERROR("mail_refused_addresses: ", RuleIn("mail_refused_addresses = " + Networks + ",10.0.0.1"));
			CHECK_EQ(RuleIn("mail_connections = False"), ";;3000;off");
			CHECK_EQ(RuleIn("mail_connections = True"), ";;3000;on");
			CHECK_EQ(RuleIn("mail_connections = True\npublic_demo = True"), ";;3000;off"); // no line opens a public demo (760)
		});
		Run("settings: a bucket for files is named in full or not at all, and only beside a database", []
		{
			const std::string Whole = "[options]\ndb_name = books\ns3_endpoint = https://store.example\ns3_bucket = files\ns3_access_key = who\ns3_secret_key = what\n";
			const Server::FBucketPlace Bucket = FSettingsWorld(Whole + "s3_certificates = who.pem\ns3_region = here\n").Read().Bucket;
			CHECK(Bucket.Address == "https://store.example" && Bucket.Bucket == "files" && Bucket.AccessKey == "who" && Bucket.SecretKey == "what" && Bucket.Region == "here");
			CHECK(Bucket.Certificates.ends_with("who.pem") && Bucket.Certificates != "who.pem");
			CHECK_EQ(FSettingsWorld(Whole).Read().Bucket.Region, "us-east-1");
			for (const char* Missing : {"s3_endpoint = https://store.example\n", "s3_bucket = files\n", "s3_access_key = who\n", "s3_secret_key = what\n"})
			{
				std::string Less = Whole;
				Less.erase(Less.find(Missing), std::string_view(Missing).size());
				CHECK_ERROR("go together", FSettingsWorld(Less).Read());
			}
			CHECK_ERROR("only beside a database", FSettingsWorld("[options]\n" + Whole.substr(Whole.find("s3_"))).Read());
			FSettingsWorld World(Whole);
			CHECK_ERROR("without encryption", World.Read({"--s3-endpoint", "http://store.example"}));
			CHECK_ERROR("small letters", World.Read({"--s3-bucket", "Files"}));
			FSettingsWorld Nothing;
			Nothing.Environment = {{"AWS_ACCESS_KEY_ID", "who"}, {"AWS_SECRET_ACCESS_KEY", "what"}, {"AWS_REGION", "there"}}; // there for something else
			CHECK(Nothing.Read().Bucket.Address.empty());
		});
		Run("settings: many databases keep their files beside each other, and have a manager unless it is switched off", []
		{
			FSettingsWorld World("[options]\ndbfilter = %d\n");
			const Server::FServerSettings Plain = World.Read();
			CHECK(Plain.bDatabaseManager && !Plain.bManagerEverywhere && Plain.MasterPassword.empty() && Plain.PostgresPrograms.empty());
			CHECK_EQ(Plain.DataFolder, World.At("data"));
			const Server::FServerSettings Behind = World.Read({"-d", "books", "--behind-front-door"});
			CHECK_EQ(Behind.DataFolder, World.At("data")); // the server of one of them finds the same place
			CHECK_EQ(Behind.Files, World.At("data") + "/filestore/books");
			CHECK_ERROR("files_dir cannot be given", World.Read({"--files", "a"}));
			World.Write("strata.conf", "[options]\ndbfilter = %d\ndata_dir = kept\nlist_db = False\nadmin_passwd = sealed\ndb_manager_everywhere = True\npg_path = programs\n");
			const Server::FServerSettings Given = World.Read();
			CHECK(!Given.bDatabaseManager && Given.bManagerEverywhere && Given.MasterPassword == "sealed");
			CHECK_EQ(Given.DataFolder, World.At("kept"));
			CHECK_EQ(Given.PostgresPrograms, World.At("programs"));
			World.Write("strata.conf", "[options]\ndbfilter = %d\n");
			CHECK(!World.Read({"--no-database-list"}).bDatabaseManager);
		});
		Run("settings: the list of the libraries a server may load is named, or every library is trusted, and never both", []
		{
			FSettingsWorld World("[options]\napps_allowed = my.list\nallow_unsafe_start = True\napps_read_once = True\n");
			const Server::FServerSettings Named = World.Read();
			CHECK(!Named.bTrustAppsFolder && Named.bFileAllowsUnsafeStart && !Named.bAllowUnsafeStart && Named.bReadAppsOnce);
			CHECK_EQ(Named.AllowedApps, World.At("my.list"));
			CHECK(World.Read({"--allow-unsafe-start"}).bAllowUnsafeStart); // typed, it is another word than the file's
			CHECK_ERROR("apps_trust_folder loads every library", World.Read({"--apps-trust-folder"}));
			World.Write("strata.conf", "[options]\napps_trust_folder = True\n");
			CHECK(World.Read().bTrustAppsFolder && World.Read().AllowedApps.empty());
			World.Environment = {{"STRATA_APPS_ALLOWED", "outside.list"}}; // what whoever starts it says is not undone by the file
			CHECK_ERROR("apps_trust_folder loads every library", World.Read());
			World.Write("strata.conf", "[options]\n");
			CHECK_EQ(World.Read().AllowedApps, "outside.list");
			const Server::FServerSettings Plain = FSettingsWorld("[options]\n").Read();
			CHECK(Plain.AllowedApps.empty() && !Plain.bTrustAppsFolder && !Plain.bAllowUnsafeStart && !Plain.bFileAllowsUnsafeStart && !Plain.bReadAppsOnce);
		});
		Run("settings: the file to begin with changes nothing until a line is used, and every line can be", []
		{
			const std::string New = Server::NewSettingsFile();
			FSettingsWorld World(New);
			CHECK(World.Read().Storage.empty() && World.Read().Port == 8700 && World.Warnings.empty());
			std::string Used;
			for (size_t At = 0; At < New.size();)
			{
				const size_t End = New.find('\n', At);
				const std::string Line = New.substr(At, End - At);
				Used += (Line.starts_with("# ") && Strata::HasPart(Line, " = ") ? Line.substr(2) : Line) + "\n";
				At = End + 1;
			}
			World.Write("strata.conf", Used);
			CHECK_EQ(World.Read().Storage, std::string("postgres:host='localhost' port='5432' user='strata' dbname='strata' sslmode='verify-full'"));
			CHECK_EQ(World.Warnings.size(), size_t{0});
		});
	}

	void AcmeTests()
	{
		Run("settings: certificates are asked for under names of the internet, by a server of one database that was given none", []
		{
			const std::string Base = "[options]\ndb_name = demo\nacme_directory = https://acme.example.org/directory\n";
			FSettingsWorld World(Base + "acme_names = ERP.example.com, shop.example.co.uk\nacme_email = it@example.com\nacme_agree_terms = https://acme.example.org/terms\n");
			const Server::FServerSettings Read = World.Read();
			CHECK(Read.Acme.IsOn() && Read.bEncrypt && Read.IsLocal()); // encrypted even on this computer alone: the certificate is to be used (F24)
			CHECK(!FSettingsWorld("[options]\ndb_name = demo\n").Read().bEncrypt);
			CHECK_EQ(Read.Acme.Names, (FStrings{"erp.example.com", "shop.example.co.uk"}));
			CHECK_EQ(Read.Acme.ChallengePort, 80);
			CHECK_EQ(Read.Acme.AgreedTerms, std::string("https://acme.example.org/terms"));
			CHECK_EQ(World.Read({"--acme-http-port", "8080"}).Acme.ChallengePort, 8080);
			CHECK(!FSettingsWorld("[options]\ndb_name = demo\nacme_names = erp.example.com\n").Read().Acme.IsOn()); // no directory: off
			for (const std::string Name : {"localhost", "erp.localhost", "10.0.0.5", "erp", "-erp.example.com", "erp..example.com", "erp.example.com.", "erp_1.example.com", "erp.123"})
			{
				World.Write("strata.conf", std::string(Base).append("acme_names = ").append(Name).append("\n"));
				CHECK_ERROR("is not a name of the internet", World.Read());
			}
			World.Write("strata.conf", Base);
			CHECK_ERROR("acme_names: the names of the internet", World.Read());
			World.Write("strata.conf", "[options]\ndb_name = demo\nacme_directory = http://acme.example.org/directory\nacme_names = erp.example.com\n");
			CHECK_ERROR("has to be an https:// address", World.Read());
			World.Write("strata.conf", Base + "acme_names = erp.example.com\nacme_email = it at example.com\n");
			CHECK_ERROR("is not an email address", World.Read());
			for (const std::string Email : {"it@example.com, me@example.com", "it@@example.com", "i t@example.com"})
			{
				World.Write("strata.conf", std::string(Base).append("acme_names = erp.example.com\nacme_email = ").append(Email).append("\n"));
				CHECK_ERROR("is not an email address", World.Read());
			}
			const std::string Label(63, 'a');
			World.Write("strata.conf", Base + "acme_names = " + Label + "." + Label + "." + Label + "." + std::string(61, 'a') + "\n");
			CHECK(World.Read().Acme.IsOn()); // 253 letters, the longest a name of the internet has
			World.Write("strata.conf", Base + "acme_names = " + Label + "." + Label + "." + Label + "." + std::string(62, 'a') + "\n");
			CHECK_ERROR("is not a name of the internet", World.Read());
			World.Write("strata.conf", Base + "acme_names = erp.example.com\ncertificate = c.pem\ncertificate_key = k.pem\n");
			CHECK_ERROR("goes neither with a certificate given nor with dbfilter", World.Read());
			World.Write("strata.conf", "[options]\ndbfilter = %d\nacme_directory = https://acme.example.org/directory\nacme_names = erp.example.com\n");
			CHECK_ERROR("goes neither with a certificate given nor with dbfilter", World.Read());
			World.Write("strata.conf", Base + "acme_names = erp.example.com\n");
			CHECK(World.Read().Acme.Email.empty()); // nobody to tell is allowed
			const Server::FServerSettings Behind = World.Read({"--behind-front-door"});
			CHECK(!Behind.Acme.IsOn() && !Behind.bEncrypt); // the front door asks for the one of all of them, and encrypts
		});
		Run("settings: crash reports go to the Sentry address given, encrypted, and nowhere without one", []
		{
			FSettingsWorld World("[options]\ndb_name = demo\nsentry_dsn = https://abc123@o1.ingest.sentry.io/42\n");
			CHECK(World.Read().Sentry.IsOn());
			CHECK(!FSettingsWorld("[options]\ndb_name = demo\n").Read().Sentry.IsOn());
			World.Write("strata.conf", "[options]\ndb_name = demo\nsentry_dsn = http://abc123@sentry.example.com/42\n");
			CHECK_ERROR("sentry_dsn: http is allowed only for localhost", World.Read());
		});
		Run("settings: reports go to a monitor hub at a plain address, encrypted unless it is this computer, with a key it gave", []
		{
			const std::string Key = "monitor_key = " + std::string(32, 'k') + "\n";
			FSettingsWorld World("[options]\ndb_name = demo\nmonitor_url = https://Monitor.example.com:8790/report\n" + Key + "monitor_name = erp-1\n");
			const Server::FServerSettings Read = World.Read();
			CHECK(Read.Monitor.IsOn());
			CHECK_EQ(Read.Monitor.Name, std::string("erp-1"));
			CHECK_EQ(Server::SplitMonitorAddress(Read.Monitor.Address).Origin, std::string("https://monitor.example.com:8790"));
			CHECK(!FSettingsWorld("[options]\ndb_name = demo\n" + Key).Read().Monitor.IsOn()); // no address: off
			for (const std::string Address : {"http://localhost:8790/report", "http://127.0.0.1/report", "http://[::1]:8790/report"})
			{
				World.Write("strata.conf", std::string("[options]\nmonitor_url = ").append(Address).append("\n").append(Key));
				CHECK(World.Read().Monitor.IsOn());
			}
			for (const std::string Address : {"http://monitor.example.com/report", "http://127.0.0.2/report", "ftp://monitor.example.com/", "https://user@monitor.example.com/", "https://monitor.example.com/report?key=1", "https://monitor.example.com/re port", "monitor.example.com"})
			{
				World.Write("strata.conf", std::string("[options]\nmonitor_url = ").append(Address).append("\n").append(Key));
				CHECK_ERROR("monitor_url has to be an https:// address", World.Read());
			}
			for (const std::string& Wrong : FStrings{"", "monitor_key = " + std::string(31, 'k') + "\n", "monitor_key = " + std::string(20, 'k') + " " + std::string(20, 'k') + "\n"})
			{
				World.Write("strata.conf", "[options]\nmonitor_url = https://monitor.example.com/report\n" + Wrong);
				CHECK_ERROR("monitor_key: the key of this server's key_file", World.Read());
			}
			World.Write("strata.conf", "[options]\nmonitor_url = https://monitor.example.com/report\n" + Key + "monitor_name = erp 1\n");
			CHECK_ERROR("monitor_name: 1 to 64 letters", World.Read());
		});
	}

	void ServerSettingsTestsEach()
	{
		FileTests();
		DatabaseTests();
		PlaceTests();
		ValueTests();
		AcmeTests();
	}
} // namespace

extern const FArea ServerSettingsTests;
constinit const FArea ServerSettingsTests("settings file", {}, ServerSettingsTestsEach);
