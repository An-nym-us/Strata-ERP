// The server's settings: one table says for each where it may be given and what it means; the command line, the settings file,
// the list of options and the file to begin with are all read from it.
#include "server/ServerSettings.h"
#include "crashes/CrashReport.h"

#include "basics/ConfigFile.h"
#include "basics/Text.h"
#include "basics/Values.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <regex>

namespace Strata::Server
{

	namespace
	{
		using FTextMember = std::string& (*)(FServerSettings&);
		using FListMember = std::vector<std::string>& (*)(FServerSettings&);
		using FNumberMember = int& (*)(FServerSettings&);
		using FChoiceMember = bool& (*)(FServerSettings&);

		// The settings' own place for one of them.
		template <auto Member>
		auto& PlaceOf(FServerSettings& Settings)
		{
			return Settings.*Member;
		}

		// A member of one part of the settings (the bucket, where certificates are asked for, the monitor hub, Sentry).
		template <auto Part, auto Member>
		auto& PartOf(FServerSettings& Settings)
		{
			return (Settings.*Part).*Member;
		}

		// Where a setting's value goes: one of the four is set.
		struct FTarget
		{
			FTextMember Text = nullptr;
			FListMember List = nullptr;
			FNumberMember Number = nullptr;
			FChoiceMember Choice = nullptr;

			FTarget(FTextMember To) : Text(To)
			{
			}
			FTarget(FListMember To) : List(To)
			{
			}
			FTarget(FNumberMember To) : Number(To)
			{
			}
			FTarget(FChoiceMember To) : Choice(To)
			{
			}
		};

		struct FSetting
		{
			const char* Name;     // in the file; empty: only on the command line
			const char* Options;  // on the command line, a space between them; empty: only in the file
			const char* Variable; // the environment variable that counts before the file; empty: none
			FTarget To;           // where its value goes
			const char* About;    // what it is for
			const char* Example;  // in the file to begin with
			bool bPath = false;   // a file or folder: in the file it is meant from the folder the file is in
			int Least = 0, Most = 0;
		};

		// The names are Odoo's where Odoo has the setting, and so are the variables (PostgreSQL's own).
		const FSetting Settings[] = {
			{"addons_path", "--addons-path", "", &PlaceOf<&FServerSettings::AppsFolders>, "the folders with the apps, a comma between them", "apps", true},
			{"db_host", "--db_host", "PGHOST", &PlaceOf<&FServerSettings::DatabaseHost>, "the computer PostgreSQL runs on", "localhost"},
			{"db_port", "--db_port", "PGPORT", &PlaceOf<&FServerSettings::DatabasePort>, "the port PostgreSQL answers on", "5432", false, 1, 65535},
			{"db_user", "-r --db_user", "PGUSER", &PlaceOf<&FServerSettings::DatabaseUser>, "the PostgreSQL user", "strata"},
			{"db_password", "", "PGPASSWORD", &PlaceOf<&FServerSettings::DatabasePassword>, "that user's password. Keep this file to yourself once it is in here", ""},
			{"db_name", "-d --database", "", &PlaceOf<&FServerSettings::DatabaseName>, "the database that keeps the records", "strata"},
			{"dbfilter", "--db-filter", "", &PlaceOf<&FServerSettings::DatabaseFilter>,
		     "many databases in place of db_name, each under web addresses of its own: %d is the first part of the address (acme.example.com opens acme), %h all of it", "%d"},
			{"list_db", "--no-database-list", "", &PlaceOf<&FServerSettings::bDatabaseManager>,
		     "no: there is no database manager. With dbfilter it is at /#/databases of an address that opens no database, and makes, copies, backs up, brings back and removes databases", "True"},
			{"admin_passwd", "", "", &PlaceOf<&FServerSettings::MasterPassword>, "the master password of the database manager, sealed: `strata master-password` asks for one and writes it here. Without it the manager does nothing", ""},
			{"db_manager_everywhere", "", "", &PlaceOf<&FServerSettings::bManagerEverywhere>, "the database manager answers other computers too, and not this one alone", "False"},
			{"pg_path", "--pg_path", "", &PlaceOf<&FServerSettings::PostgresPrograms>, "the folder with PostgreSQL's pg_dump and pg_restore, which backups need, when the system does not find them by itself", "", true},
			{"db_sslmode", "--db_sslmode", "PGSSLMODE", &PlaceOf<&FServerSettings::DatabaseEncryption>,
		     "how the connection to PostgreSQL is encrypted: disable, allow, prefer, require, verify-ca or verify-full", "prefer"},
			{"", "--db", "STRATA_DATABASE", &PlaceOf<&FServerSettings::Storage>, "the same in one text, for example postgres:dbname=mydb", ""},
			{"data_dir", "-D --data-dir", "", &PlaceOf<&FServerSettings::DataFolder>, "where the files people add are kept, in filestore/<database>. A backup needs them too", "data", true},
			{"files_dir", "--files", "", &PlaceOf<&FServerSettings::Files>, "another folder for those files. Several servers of one database share one", "", true},
			{"s3_endpoint", "--s3-endpoint", "", &PartOf<&FServerSettings::Bucket, &FBucketPlace::Address>,
		     "the address of an S3 store, to keep those files there instead: for several servers that share no folder. Files already in the folder are brought over", ""},
			{"s3_region", "--s3-region", "AWS_REGION", &PartOf<&FServerSettings::Bucket, &FBucketPlace::Region>, "the store's region, as its provider calls it", "us-east-1"},
			{"s3_bucket", "--s3-bucket", "", &PartOf<&FServerSettings::Bucket, &FBucketPlace::Bucket>, "the bucket in it, made beforehand and closed to the public. Several databases can share one", ""},
			{"s3_access_key", "", "AWS_ACCESS_KEY_ID", &PartOf<&FServerSettings::Bucket, &FBucketPlace::AccessKey>, "the name of the key that may read, write, list and delete in the bucket, and nothing else", ""},
			{"s3_secret_key", "", "AWS_SECRET_ACCESS_KEY", &PartOf<&FServerSettings::Bucket, &FBucketPlace::SecretKey>, "that key's secret. Keep this file to yourself once it is in here", ""},
			{"s3_certificates", "", "", &PartOf<&FServerSettings::Bucket, &FBucketPlace::Certificates>, "a PEM file with who signed the store's certificate, when it is your own", "", true},
			{"secrets_dir", "--secrets", "", &PlaceOf<&FServerSettings::Secrets>,
		     "where the key is kept that seals the passwords of mailboxes: this user's own data unless said. A backup needs it too, and several servers of one database need the same", "", true},
			{"http_interface", "--http-interface --address", "", &PlaceOf<&FServerSettings::Address>,
		     "127.0.0.1: only this computer connects. 0.0.0.0 or one address of this computer: others may too, always encrypted", "127.0.0.1"},
			{"http_port", "-p --http-port --port", "", &PlaceOf<&FServerSettings::Port>, "the port people connect to", "8700", false, 1, 65535},
			{"http_enable", "--no-http --only-jobs", "", &PlaceOf<&FServerSettings::bAnswers>, "no: it only runs background jobs, beside another server of the same database", "True"},
			{"https", "--https", "", &PlaceOf<&FServerSettings::bEncrypt>, "encrypt connections from this computer as well", "False"},
			{"certificate", "--certificate", "", &PlaceOf<&FServerSettings::Certificate>, "the certificate connections are encrypted with, instead of Strata's own", "", true},
			{"certificate_key", "--key", "", &PlaceOf<&FServerSettings::Key>, "the key that certificate was made for", "", true},
			{"server_names", "--name", "", &PlaceOf<&FServerSettings::Names>, "other names people reach the server under, for its own certificate", ""},
			{"proxy_from", "--proxy-from", "", &PlaceOf<&FServerSettings::TrustedProxies>,
		     "the addresses of the proxies or tunnels in front of this server (127.0.0.1 for one on this computer): only from them is X-Forwarded-For believed, so that logins are recorded and slowed by the visitor's own address", ""},
			{"acme_directory", "--acme-directory", "", &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::Directory>,
		     "a certificate authority's ACME directory, to have certificates given out and renewed by themselves: https://acme-v02.api.letsencrypt.org/directory is Let's Encrypt's", ""},
			{"acme_names", "--acme-names", "", &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::Names>, "the names of the internet the certificate is for, a comma between them: each reaches this server from outside, on port 80 too", ""},
			{"acme_email", "--acme-email", "", &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::Email>, "whom the certificate authority tells when something is wrong with the certificates; may stay empty", ""},
			{"acme_agree_terms", "", "", &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::AgreedTerms>, "the address of the certificate authority's terms, once read: agrees to them. When they change, Strata says so and asks for none until this is changed too", ""},
			{"acme_http_port", "--acme-http-port", "", &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::ChallengePort>, "where the certificate authority asks whether this server answers under its names (plain HTTP): 80 unless something in front passes it on from there", "80", false, 1, 65535},
			{"acme_ca_file", "", "", &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::TrustedFile>, "a PEM file with who signed the certificate authority's own certificate, for an authority of your own; empty: the system's", "", true},
			{"monitor_url", "--monitor-url", "", &PartOf<&FServerSettings::Monitor, &FMonitorPlace::Address>, "where the monitor hub beside Strata takes this server's reports (monitor/README.md): https://, or http:// to this computer", ""},
			{"monitor_key", "", "", &PartOf<&FServerSettings::Monitor, &FMonitorPlace::Key>, "this server's report key, the one in its [server:<name>] key_file of the hub", ""},
			{"monitor_name", "", "", &PartOf<&FServerSettings::Monitor, &FMonitorPlace::Name>, "what the monitor hub calls this server; empty: the computer's name", ""},
			{"monitor_ca_file", "", "", &PartOf<&FServerSettings::Monitor, &FMonitorPlace::TrustedFile>, "a PEM file with who signed the monitor hub's certificate, for one of your own; empty: the system's", "", true},
			{"sentry_dsn", "", "", &PartOf<&FServerSettings::Sentry, &FSentrySetting::Address>, "where crash reports go, as Sentry gives it (https://<key>@<host>/<project>), its own servers or one of yours; empty: nowhere. What leaves is in the README", ""},
			{"sentry_ca_file", "", "", &PartOf<&FServerSettings::Sentry, &FSentrySetting::TrustedFile>, "a PEM file with who signed that server's certificate, for one of your own; empty: the system's", "", true},
			{"redis_url", "--redis", "", &PartOf<&FServerSettings::Redis, &FRedisSetting::Address>,
		     "a Redis the servers of this database share, so they tell each other at once of changes and new jobs: redis://localhost:6379/0, or rediss:// to encrypt, as it has to be to another computer. Optional: without it they learn of them from the database, a little later", ""},
			{"redis_user", "", "", &PartOf<&FServerSettings::Redis, &FRedisSetting::User>, "the name Redis knows Strata by, when it has users (ACL)", ""},
			{"redis_password", "", "REDISCLI_AUTH", &PartOf<&FServerSettings::Redis, &FRedisSetting::Password>, "its password. Keep this file to yourself once it is in here", ""},
			{"redis_ca_file", "", "", &PartOf<&FServerSettings::Redis, &FRedisSetting::TrustedFile>, "a PEM file with who signed Redis's certificate, for one of your own; empty: the system's", "", true},
			{"client_dir", "--client", "", &PlaceOf<&FServerSettings::Client>, "the folder with the built web client", "client/dist", true},
			{"max_cron_threads", "--max-cron-threads --jobs", "", &PlaceOf<&FServerSettings::Jobs>, "how many background jobs run at the same time, 0 for none here", "2", false, 0, 64},
			{"limit_time_real", "--limit-time-real", "", &PlaceOf<&FServerSettings::RequestSeconds>, "how many seconds a request may keep the database working on one statement, 0 for no limit; background jobs have none", "120", false, 0, 86400},
			{"limit_memory_mb", "--limit-memory-mb", "STRATA_MEMORY_MB", &PlaceOf<&FServerSettings::MemoryMb>, "how many MB of records one request may hold, 0 for no limit", "0", false, 0, 1 << 20},
			{"", "-i --init --install", "", &PlaceOf<&FServerSettings::Install>, "install these apps first, a comma between them", ""},
			{"", "-u --update --upgrade", "", &PlaceOf<&FServerSettings::Upgrade>, "load these apps' data files again", ""},
		};

		// The options that take no value and say no.
		bool IsNo(const std::string& Option)
		{
			return Option == "--no-http" || Option == "--only-jobs" || Option == "--no-database-list";
		}

		// Takes the values of the settings, from wherever they come.
		class FSettingsReader
		{
		public:
			FServerSettings Found;

			// The folder a path in the settings file is meant from; empty: as it stands.
			void SetFolder(const std::filesystem::path& Of)
			{
				Folder = Of;
			}
			// `Said` names the setting as whoever gave it wrote it.
			void Take(const FSetting& Setting, const std::string& Said, const std::string& Value)
			{
				if (Setting.To.Text)
				{
					TakeText(Setting.To.Text, Setting.bPath ? Placed(Value) : Value);
				}
				else if (Setting.To.List)
				{
					TakeList(Setting.To.List, Value, Setting.bPath);
				}
				else if (Setting.To.Number)
				{
					const std::optional<int64_t> Read = Core::WholeNumber(Value);
					if (!Read || *Read < Setting.Least || *Read > Setting.Most)
					{
						throw FError(Said + " takes a number from " + std::to_string(Setting.Least) + " to " + std::to_string(Setting.Most));
					}
					Setting.To.Number(Found) = static_cast<int>(*Read);
				}
				else
				{
					Setting.To.Choice(Found) = YesOrNo(Said, Value);
				}
			}

		private:
			std::filesystem::path Folder;

			std::string Placed(const std::string& Path) const
			{
				return Core::Utf8Of((Folder / Core::PathFrom(Path)).lexically_normal()); // a whole path stays as it is
			}
			// A database named in one text takes the place of one named by db_name; the other way round, Complete makes the text anew.
			void TakeText(FTextMember Text, const std::string& Value)
			{
				std::string& Place = Text(Found);
				Place = Value;
				if (&Place == &Found.Storage)
				{
					Found.DatabaseName.clear();
				}
			}
			void TakeList(FListMember List, const std::string& Value, bool bPath)
			{
				std::vector<std::string>& Place = List(Found);
				Place.clear();
				for (size_t At = 0; At <= Value.size();)
				{
					const size_t End = std::min(Value.find(',', At), Value.size());
					if (const std::string One(Core::Trimmed(std::string_view(Value).substr(At, End - At))); !One.empty())
					{
						Place.push_back(bPath ? Placed(One) : One);
					}
					At = End + 1;
				}
			}
			static bool YesOrNo(const std::string& Said, std::string Value)
			{
				std::ranges::transform(Value, Value.begin(), [](unsigned char Letter)
				{ return static_cast<char>(std::tolower(Letter)); });
				const bool bYes = Value == "true" || Value == "yes" || Value == "on" || Value == "1";
				if (!bYes && Value != "false" && Value != "no" && Value != "off" && Value != "0")
				{
					throw FError(Said + " takes True or False");
				}
				return bYes;
			}
		};

		// A file's setting left as Odoo writes one that is not set.
		bool IsUnset(const FSetting& Setting, const std::string& Value)
		{
			return Value.empty() || Value == "None" || (Value == "False" && !Setting.To.Choice);
		}

		void ReadFile(FSettingsReader& Reader, const std::filesystem::path& File, std::vector<std::string>& Warnings)
		{
			const std::string Named = Core::Utf8Of(File);
			std::ifstream In(File, std::ios::binary);
			if (!In)
			{
				throw FError("the settings file " + Named + " cannot be read");
			}
			const std::string Text{std::istreambuf_iterator<char>(In), std::istreambuf_iterator<char>()};
			Reader.Found.File = Named;
			Reader.SetFolder(std::filesystem::absolute(File).parent_path());
			try
			{
				for (const Core::FConfigEntry& Entry : Core::ReadConfigText(Text))
				{
					const std::string Where = "line " + std::to_string(Entry.Line) + ": " + Entry.Name;
					const auto Setting = std::ranges::find_if(Settings, [&Entry](const FSetting& One)
					{ return Entry.Name == One.Name; });
					if (Setting == std::end(Settings))
					{
						Warnings.push_back(Named + ", " + Where + " is no setting of Strata's, and left out");
					}
					else if (!IsUnset(*Setting, Entry.Value))
					{
						Reader.Take(*Setting, Where, Entry.Value);
					}
				}
			}
			catch (const FError& Wrong)
			{
				throw FError(Named + ", " + Wrong.what());
			}
			Reader.SetFolder({});
		}

		// The words after a command that give a setting, with their values, and those that do not.
		struct FGivenOptions
		{
			struct FOne
			{
				const FSetting* Setting;
				std::string Option, Value;
			};
			std::vector<FOne> Given;
			std::string File;

			FGivenOptions(const std::vector<std::string>& Words, std::vector<std::string>& Left)
			{
				for (size_t At = 0; At < Words.size(); ++At)
				{
					const std::string& Word = Words[At];
					const bool bFile = Word == "-c" || Word == "--config";
					const FSetting* const Setting = SettingOf(Word);
					if (!bFile && !Setting)
					{
						Left.push_back(Word);
						continue;
					}
					if (Setting && Setting->To.Choice)
					{
						Given.push_back({Setting, Word, IsNo(Word) ? "False" : "True"});
						continue;
					}
					if (At + 1 == Words.size())
					{
						throw FError(Word + " needs a value after it");
					}
					if (bFile)
					{
						File = Words[++At];
						continue;
					}
					Given.push_back({Setting, Word, Words[++At]});
				}
			}

		private:
			static const FSetting* SettingOf(const std::string& Word)
			{
				for (const FSetting& Setting : Settings)
				{
					if (const std::vector<std::string> Names = Core::Split(Setting.Options, ' '); std::ranges::find(Names, Word) != Names.end())
					{
						return &Setting;
					}
				}
				return nullptr;
			}
		};

		// One value of PostgreSQL's connection text, in quotes so that it may hold anything.
		void AddPart(std::string& Text, const char* Name, const std::string& Value)
		{
			if (Value.empty())
			{
				return;
			}
			Text += std::string(Text.empty() ? "" : " ") + Name + "='";
			for (const char Letter : Value)
			{
				Text += Letter == '\'' || Letter == '\\' ? std::string("\\") + Letter : std::string(1, Letter);
			}
			Text += "'";
		}

		// A bucket is named in full, or not at all. The keys alone may be in the environment for something else.
		void CheckBucket(const FServerSettings& Found)
		{
			const FBucketPlace& Bucket = Found.Bucket;
			if (Bucket.Address.empty() && Bucket.Bucket.empty())
			{
				return;
			}
			if (Bucket.Address.empty() || Bucket.Bucket.empty() || Bucket.AccessKey.empty() || Bucket.SecretKey.empty())
			{
				throw FError("s3_endpoint, s3_bucket, s3_access_key and s3_secret_key go together: files are kept in a bucket, or in a folder");
			}
			if (const std::string Why = WhyNoBucketAddress(Bucket.Address) + WhyNoBucketName(Bucket.Bucket); !Why.empty())
			{
				throw FError(Why);
			}
			if (Found.Storage.empty())
			{
				throw FError("files are kept in a bucket only beside a database (db_name), which says whose they are");
			}
		}

		// Certificates are asked for under names of the internet, by a server that has one database and no certificate given.
		void CheckAcme(FServerSettings& Found)
		{
			Acme::FAcmePlace& Place = Found.Acme;
			if (!Place.IsOn())
			{
				return;
			}
			if (Acme::OriginOf(Place.Directory).empty())
			{
				throw FError("acme_directory has to be an https:// address");
			}
			if (!Found.Certificate.empty() || !Found.DatabaseFilter.empty())
			{
				throw FError("acme_directory asks for the certificate of one database (db_name): it goes neither with a certificate given nor with dbfilter");
			}
			if (Place.Names.empty())
			{
				throw FError("acme_names: the names of the internet the certificate is for");
			}
			static const std::regex Name(R"(([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z]([a-z0-9-]{0,61}[a-z0-9])?)");
			for (std::string& One : Place.Names)
			{
				One = Core::Lower(One);
				if (One.size() > 253 || !std::regex_match(One, Name) || One.ends_with(".localhost"))
				{
					throw FError("acme_names: '" + One + "' is not a name of the internet, which a certificate authority could reach");
				}
			}
			if (!Place.Email.empty() && (std::count(Place.Email.begin(), Place.Email.end(), '@') != 1 || Place.Email.find_first_of(" ,;:<>\"\r\n") != std::string::npos))
			{
				throw FError("acme_email: '" + Place.Email + "' is not an email address");
			}
		}

		// Reports go to a monitor hub at a plain address, with a key it could have given, under a name it takes.
		void CheckMonitor(const FMonitorPlace& Place)
		{
			if (!Place.IsOn())
			{
				return;
			}
			if (SplitMonitorAddress(Place.Address).Origin.empty())
			{
				throw FError("monitor_url has to be an https:// address (http:// only to localhost, 127.0.0.1 or [::1]), without anything but a path");
			}
			static const std::regex Key("[\\x21-\\x7e]{32,512}"), Name("[A-Za-z0-9._-]{1,64}");
			if (!std::regex_match(Place.Key, Key))
			{
				throw FError("monitor_key: the key of this server's key_file at the monitor hub, at least 32 letters, digits or signs");
			}
			if (!Place.Name.empty() && !std::regex_match(Place.Name, Name))
			{
				throw FError("monitor_name: 1 to 64 letters, digits, dots, underscores or hyphens");
			}
		}

		// Crash reports go to a Sentry address that can be read, or nowhere.
		void CheckSentry(const FSentrySetting& Setting)
		{
			try
			{
				if (Setting.IsOn())
				{
					Crashes::ReadSentryAddress(Setting.Address);
				}
			}
			catch (const FError& Problem)
			{
				throw FError(std::string("sentry_dsn: ") + Problem.what());
			}
		}

		// Redis at an address that can be read, or none.
		void CheckRedis(const FRedisSetting& Setting)
		{
			try
			{
				if (Setting.IsOn())
				{
					Network::ReadRedisAddress(Setting.Address);
				}
			}
			catch (const std::invalid_argument& Problem)
			{
				throw FError(std::string("redis_url: ") + Problem.what());
			}
		}

		// The server of one of many databases: what people connect to is its front door's business.
		void StandBehind(FServerSettings& Found)
		{
			Found.Address = "127.0.0.1";
			Found.Port = 0;
			Found.bEncrypt = false;
			Found.Certificate = Found.Key = Found.Client = Found.DatabaseFilter = "";
			Found.Names.clear();
			Found.Acme = {};
			Found.Install.clear();
			Found.Upgrade.clear();
		}

		// Puts together what follows from the settings, and refuses what cannot go together.
		void Complete(FServerSettings& Found)
		{
			if (!Found.DatabaseFilter.empty())
			{ // also for the server of one of them, which is told the same: their folders are beside each other, each under its name
				if (!Found.Files.empty())
				{
					throw FError("dbfilter keeps each database's files in data_dir/filestore/<database>: files_dir cannot be given with it");
				}
				const std::filesystem::path SettingsFolder = Found.File.empty() ? std::filesystem::current_path() : std::filesystem::absolute(Core::PathFrom(Found.File)).parent_path();
				Found.DataFolder = Found.DataFolder.empty() ? Core::Utf8Of(SettingsFolder / "data") : Found.DataFolder;
			}
			if (Found.bBehind)
			{
				StandBehind(Found);
			}
			if (!Found.DatabaseName.empty())
			{
				Found.Storage = "postgres:" + ConnectionOf(Found, Found.DatabaseName);
				Found.DatabaseFilter.clear(); // one was named: it alone is served
			}
			if (!Found.DatabaseFilter.empty() && (!Found.Storage.empty() || !Found.Install.empty() || !Found.Upgrade.empty() || !Found.bAnswers))
			{
				throw FError("dbfilter serves many databases: --db, -i, -u and --only-jobs are for one, named with -d");
			}
			if (Found.Files.empty() && !Found.DataFolder.empty())
			{
				Found.Files = Found.DataFolder + "/filestore" + (Found.DatabaseName.empty() ? "" : "/" + Found.DatabaseName);
			}
			else if (Found.Files.empty() && !Found.File.empty() && !Found.Storage.empty())
			{ // beside the settings, wherever the server is started from
				Found.Files = Core::Utf8Of(std::filesystem::absolute(Core::PathFrom(Found.File)).parent_path() / "strata-files");
			}
			CheckBucket(Found);
			CheckAcme(Found);
			CheckMonitor(Found.Monitor);
			CheckSentry(Found.Sentry);
			CheckRedis(Found.Redis);
			if (Found.Certificate.empty() != Found.Key.empty())
			{
				throw FError("--certificate and --key (certificate and certificate_key in the settings file) go together: the certificate, and the key it was made for");
			}
			if (!Found.Certificate.empty() && !Found.Names.empty())
			{
				throw FError("--name (server_names) is for Strata's own certificate; the one given says itself what it is for");
			}
			// A certificate asked for is one to be used: until it comes, the server's own encrypts (F24).
			Found.bEncrypt = Found.bEncrypt || !Found.Certificate.empty() || !Found.IsLocal() || Found.Acme.IsOn();
		}
	} // namespace

	std::string ConnectionOf(const FServerSettings& To, const std::string& Database)
	{
		std::string Text;
		AddPart(Text, "host", To.DatabaseHost);
		AddPart(Text, "port", To.DatabasePort ? std::to_string(To.DatabasePort) : "");
		AddPart(Text, "user", To.DatabaseUser);
		AddPart(Text, "password", To.DatabasePassword);
		AddPart(Text, "dbname", Database);
		AddPart(Text, "sslmode", To.DatabaseEncryption);
		return Text;
	}

	FServerSettings ReadServerSettings(const std::vector<std::string>& Words, const std::string& ProgramFolder, const std::function<std::string(const char*)>& Environment,
	                                   std::vector<std::string>& Left, std::vector<std::string>& Warnings)
	{
		std::vector<std::string> Meant = Words;
		const bool bBehind = !Meant.empty() && Meant.back() == BehindFrontDoor;
		if (bBehind)
		{
			Meant.pop_back();
		}
		const FGivenOptions Options(Meant, Left);
		FSettingsReader Reader;
		const std::string Named = Options.File.empty() ? Environment("STRATA_RC") : Options.File;
		const std::filesystem::path Usual = Core::PathFrom(ProgramFolder) / "strata.conf";
		if (!Named.empty())
		{
			ReadFile(Reader, Core::PathFrom(Named), Warnings);
		}
		else if (std::error_code Ignored; std::filesystem::exists(Usual, Ignored))
		{
			ReadFile(Reader, Usual, Warnings);
		}
		const bool bHalf = !(Reader.Found.DatabaseHost + Reader.Found.DatabaseUser + Reader.Found.DatabasePassword).empty() && Reader.Found.DatabaseFilter.empty();
		for (const FSetting& Setting : Settings)
		{
			if (const std::string Value = *Setting.Variable ? Environment(Setting.Variable) : ""; !Value.empty())
			{
				Reader.Take(Setting, Setting.Variable, Value);
			}
		}
		for (const FGivenOptions::FOne& One : Options.Given)
		{
			Reader.Take(*One.Setting, One.Option, One.Value);
		}
		if (bHalf && Reader.Found.Storage.empty() && Reader.Found.DatabaseName.empty())
		{ // said here, where the name of the file is known
			throw FError(Reader.Found.File + " says how to reach PostgreSQL and not which database: db_name is missing");
		}
		Reader.Found.bBehind = bBehind;
		Complete(Reader.Found);
		return std::move(Reader.Found);
	}

	std::string ExplainOptions()
	{
		std::string Text = "      -c --config <file>                 a settings file, as Odoo's odoo.conf: strata.conf beside the program unless said\n"
						   "                                         (or STRATA_RC names it). `strata config <file>` writes one to begin with\n";
		for (const FSetting& Setting : Settings)
		{
			if (*Setting.Options)
			{
				std::string Line = std::string("      ") + Setting.Options;
				Line += Setting.To.Choice ? "" : " <value>";
				Line.resize(std::max<size_t>(Line.size() + 1, 41), ' ');
				Text += Line + Setting.About + (*Setting.Variable ? std::string(" (or ") + Setting.Variable + ")" : "") + "\n";
			}
		}
		return Text;
	}

	std::string NewSettingsFile()
	{
		std::string Text = "# The settings of a Strata server. Take the # off a line to use it. What the command line or the environment says counts first.\n"
						   "[options]\n";
		for (const FSetting& Setting : Settings)
		{
			if (*Setting.Name)
			{
				Text += std::string("\n# ") + Setting.About + "\n# " + Setting.Name + " = " + Setting.Example + "\n";
			}
		}
		return Text;
	}

} // namespace Strata::Server
