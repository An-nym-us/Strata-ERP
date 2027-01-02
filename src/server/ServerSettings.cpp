// The server's settings: one table says for each where it may be given and what it means; the command line, the settings file,
// the list of options and the file to begin with are all read from it.
#include <Strata/TextPatterns.h>

#include "server/ServerSettings.h"
#include "crashes/CrashReport.h"
#include "server/Acme.h"
#include "server/BucketRequest.h"
#include "server/CrashSending.h"
#include "server/MonitorReport.h"
#include "server/RedisBridge.h"
#include "wire/OutgoingRule.h"
#include "wire/RedisTalk.h"

#include "basics/ComputerMemory.h"
#include "basics/ConfigFile.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "basics/Version.h"
#include "storage/PostgresReach.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <iterator>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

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
		auto& PlaceOf(FServerSettings& Settings) noexcept
		{
			return Settings.*Member;
		}

		// A member of one part of the settings (the bucket, where certificates are asked for, the monitor hub, Sentry).
		template <auto Part, auto Member>
		auto& PartOf(FServerSettings& Settings) noexcept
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

			constexpr FTarget() = default;
			constexpr FTarget(FTextMember To) noexcept : Text(To)
			{
			}
			constexpr FTarget(FListMember To) noexcept : List(To)
			{
			}
			constexpr FTarget(FNumberMember To) noexcept : Number(To)
			{
			}
			constexpr FTarget(FChoiceMember To) noexcept : Choice(To)
			{
			}
		};

		struct FSetting
		{
			const char* Name{};     // in the file; empty: only on the command line
			const char* Options{};  // on the command line, a space between them; empty: only in the file
			const char* Variable{}; // the environment variable that counts before the file; empty: none
			FTarget To{};           // where its value goes
			const char* About{};    // what it is for
			const char* Example{};  // in the file to begin with
			bool bPath = false;     // a file or folder: in the file it is meant from the folder the file is in
			int Least = 0, Most = 0;
		};

		constexpr int MostMegabytes = 1024 * 1024; // the most memory a setting takes, said in them

		// The names are Odoo's where Odoo has the setting, and so are the variables (PostgreSQL's own).
		constexpr auto Settings = std::to_array<FSetting>({
			{.Name = "addons_path", .Options = "--addons-path", .Variable = "", .To = &PlaceOf<&FServerSettings::AppsFolders>, .About = "the folders with the apps, a comma between them", .Example = "apps", .bPath = true},
			{.Name = "db_host", .Options = "--db_host", .Variable = "PGHOST", .To = &PlaceOf<&FServerSettings::DatabaseHost>, .About = "the computer PostgreSQL runs on", .Example = "localhost"},
			{.Name = "db_read_hosts", .Options = "--db_read_hosts", .Variable = "", .To = &PlaceOf<&FServerSettings::ReadHosts>, .About = "other computers where PostgreSQL itself keeps the same database, only to be read from, a comma between them: what only reads is asked of one of them, and of db_host when none answers. Port, user, password, database and encryption are db_host's. Empty: everything is asked of db_host", .Example = ""},
			{.Name = "db_port", .Options = "--db_port", .Variable = "PGPORT", .To = &PlaceOf<&FServerSettings::DatabasePort>, .About = "the port PostgreSQL answers on", .Example = "5432", .bPath = false, .Least = 1, .Most = 65535},
			{.Name = "db_user", .Options = "-r --db_user", .Variable = "PGUSER", .To = &PlaceOf<&FServerSettings::DatabaseUser>, .About = "the PostgreSQL user", .Example = "strata"},
			{.Name = "db_password", .Options = "", .Variable = "PGPASSWORD", .To = &PlaceOf<&FServerSettings::DatabasePassword>, .About = "that user's password. Keep this file to yourself once it is in here", .Example = ""},
			{.Name = "db_name", .Options = "-d --database", .Variable = "", .To = &PlaceOf<&FServerSettings::DatabaseName>, .About = "the database that keeps the records", .Example = "strata"},
			{.Name = "dbfilter", .Options = "--db-filter", .Variable = "", .To = &PlaceOf<&FServerSettings::DatabaseFilter>, .About = "many databases in place of db_name, each under web addresses of its own: %d is the first part of the address (acme.example.com opens acme), %h all of it", .Example = "%d"},
			{.Name = "list_db", .Options = "--no-database-list", .Variable = "", .To = &PlaceOf<&FServerSettings::bDatabaseManager>, .About = "no: there is no database manager. With dbfilter it is at /#/databases of an address that opens no database, and makes, copies, backs up, brings back and removes databases", .Example = "True"},
			{.Name = "admin_passwd", .Options = "", .Variable = "", .To = &PlaceOf<&FServerSettings::MasterPassword>, .About = "the master password of the database manager, sealed: `strata master-password` asks for one and writes it here. Without it the manager does nothing", .Example = ""},
			{.Name = "db_manager_everywhere", .Options = "", .Variable = "", .To = &PlaceOf<&FServerSettings::bManagerEverywhere>, .About = "the database manager answers other computers too, and not this one alone", .Example = "False"},
			{.Name = "db_restore_user", .Options = "", .Variable = "", .To = &PlaceOf<&FServerSettings::RestoreUser>, .About = "the PostgreSQL user a backup is brought back as, one for that alone: create role strata_restore login password '...'; grant strata_restore to strata; Without it the database manager brings no backup back", .Example = ""},
			{.Name = "db_restore_password", .Options = "", .Variable = "", .To = &PlaceOf<&FServerSettings::RestorePassword>, .About = "that user's password. Keep this file to yourself once it is in here", .Example = ""},
			{.Name = "pg_path", .Options = "--pg_path", .Variable = "", .To = &PlaceOf<&FServerSettings::PostgresPrograms>, .About = "the folder with PostgreSQL's pg_dump and pg_restore, which backups need, as a whole path: they are started from there and nowhere else", .Example = "", .bPath = true},
			{.Name = "db_sslmode", .Options = "--db_sslmode", .Variable = "PGSSLMODE", .To = &PlaceOf<&FServerSettings::DatabaseEncryption>, .About = "how the connection to PostgreSQL is encrypted: disable, allow, prefer, require, verify-ca or verify-full. To another computer it is verify-full unless this file says less, which every start warns of: then others on the way can read and change everything", .Example = "verify-full"},
			{.Name = "db_sslrootcert", .Options = "--db_sslrootcert", .Variable = "PGSSLROOTCERT", .To = &PlaceOf<&FServerSettings::DatabaseSigner>, .About = "the whole path of a PEM file with who signed PostgreSQL's certificate, or system for the authorities this computer trusts; empty: root.crt, where PostgreSQL's own programs look for it", .Example = ""},
			{.Name = "", .Options = "--db", .Variable = "STRATA_DATABASE", .To = &PlaceOf<&FServerSettings::Storage>, .About = "the same in one text, for example postgres:dbname=mydb", .Example = ""},
			{.Name = "data_dir", .Options = "-D --data-dir", .Variable = "", .To = &PlaceOf<&FServerSettings::DataFolder>, .About = "where the files people add are kept, in filestore/<database>. A backup needs them too", .Example = "data", .bPath = true},
			{.Name = "files_dir", .Options = "--files", .Variable = "", .To = &PlaceOf<&FServerSettings::Files>, .About = "another folder for those files. Several servers of one database share one", .Example = "", .bPath = true},
			{.Name = "files_most_mb", .Options = "--files-most-mb", .Variable = "", .To = &PlaceOf<&FServerSettings::MostFilesMb>, .About = "how many MB the files of one database may have together, saved on records or not yet; a picture's small copy counts as 400 KB. Past it no file is added until others are deleted. 0: as many as there is room for", .Example = "0", .bPath = false, .Least = 0, .Most = 1024 * MostMegabytes},
			{.Name = "files_free_mb", .Options = "--files-free-mb", .Variable = "", .To = &PlaceOf<&FServerSettings::FreeDiskMb>, .About = "how many MB files always leave free of the disk their folder is on, for the other databases, the backups and PostgreSQL: where there is less no file is added, and everything else goes on. 0: files may fill it", .Example = "512", .bPath = false, .Least = 0, .Most = 1024 * MostMegabytes},
			{.Name = "s3_endpoint", .Options = "--s3-endpoint", .Variable = "", .To = &PartOf<&FServerSettings::Bucket, &FBucketPlace::Address>, .About = "the address of an S3 store, to keep those files there instead: for several servers that share no folder. Files already in the folder are brought over", .Example = ""},
			{.Name = "s3_region", .Options = "--s3-region", .Variable = "AWS_REGION", .To = &PartOf<&FServerSettings::Bucket, &FBucketPlace::Region>, .About = "the store's region, as its provider calls it", .Example = "us-east-1"},
			{.Name = "s3_bucket", .Options = "--s3-bucket", .Variable = "", .To = &PartOf<&FServerSettings::Bucket, &FBucketPlace::Bucket>, .About = "the bucket in it, made beforehand and closed to the public. Several databases can share one", .Example = ""},
			{.Name = "s3_access_key", .Options = "", .Variable = "AWS_ACCESS_KEY_ID", .To = &PartOf<&FServerSettings::Bucket, &FBucketPlace::AccessKey>, .About = "the name of the key that may read, write, list and delete in the bucket, and nothing else", .Example = ""},
			{.Name = "s3_secret_key", .Options = "", .Variable = "AWS_SECRET_ACCESS_KEY", .To = &PartOf<&FServerSettings::Bucket, &FBucketPlace::SecretKey>, .About = "that key's secret. Keep this file to yourself once it is in here", .Example = ""},
			{.Name = "s3_certificates", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Bucket, &FBucketPlace::Certificates>, .About = "a PEM file with who signed the store's certificate, when it is your own", .Example = "", .bPath = true},
			{.Name = "secrets_dir", .Options = "--secrets", .Variable = "", .To = &PlaceOf<&FServerSettings::Secrets>, .About = "where the key is kept that seals the passwords of mailboxes: this user's own data unless said. A backup needs it too, and several servers of one database need the same", .Example = "", .bPath = true},
			{.Name = "http_interface", .Options = "--http-interface --address", .Variable = "", .To = &PlaceOf<&FServerSettings::Address>, .About = "127.0.0.1: only this computer connects. 0.0.0.0 or one address of this computer: others may too, always encrypted", .Example = "127.0.0.1"},
			{.Name = "http_port", .Options = "-p --http-port --port", .Variable = "", .To = &PlaceOf<&FServerSettings::Port>, .About = "the port people connect to", .Example = "8700", .bPath = false, .Least = 1, .Most = 65535},
			{.Name = "http_enable", .Options = "--no-http --only-jobs", .Variable = "", .To = &PlaceOf<&FServerSettings::bAnswers>, .About = "no: it only runs background jobs, beside another server of the same database", .Example = "True"},
			{.Name = "https", .Options = "--https", .Variable = "", .To = &PlaceOf<&FServerSettings::bEncrypt>, .About = "encrypt connections from this computer as well", .Example = "False"},
			{.Name = "public_demo", .Options = "--public-demo", .Variable = "", .To = &PlaceOf<&FServerSettings::bPublicDemo>, .About = "strangers are let in, as administrators too: whatever leads out of the one database is switched off for everybody, and the server does not start while something of it is left open (README.md, A public demo)", .Example = "False"},
			{.Name = "certificate", .Options = "--certificate", .Variable = "", .To = &PlaceOf<&FServerSettings::Certificate>, .About = "the certificate connections are encrypted with, instead of Strata's own", .Example = "", .bPath = true},
			{.Name = "certificate_key", .Options = "--key", .Variable = "", .To = &PlaceOf<&FServerSettings::Key>, .About = "the key that certificate was made for", .Example = "", .bPath = true},
			{.Name = "server_names", .Options = "--name", .Variable = "", .To = &PlaceOf<&FServerSettings::Names>, .About = "other names people reach the server under, for its own certificate", .Example = ""},
			{.Name = "proxy_from", .Options = "--proxy-from", .Variable = "", .To = &PlaceOf<&FServerSettings::TrustedProxies>, .About = "the addresses of the proxies or tunnels in front of this server (127.0.0.1 for one on this computer): only from them is X-Forwarded-For believed, so that logins are recorded and slowed by the visitor's own address", .Example = ""},
			{.Name = "acme_directory", .Options = "--acme-directory", .Variable = "", .To = &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::Directory>, .About = "a certificate authority's ACME directory, to have certificates given out and renewed by themselves: https://acme-v02.api.letsencrypt.org/directory is Let's Encrypt's", .Example = ""},
			{.Name = "acme_names", .Options = "--acme-names", .Variable = "", .To = &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::Names>, .About = "the names of the internet the certificate is for, a comma between them: each reaches this server from outside, on port 80 too", .Example = ""},
			{.Name = "acme_email", .Options = "--acme-email", .Variable = "", .To = &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::Email>, .About = "whom the certificate authority tells when something is wrong with the certificates; may stay empty", .Example = ""},
			{.Name = "acme_agree_terms", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::AgreedTerms>, .About = "the address of the certificate authority's terms, once read: agrees to them. When they change, Strata says so and asks for none until this is changed too", .Example = ""},
			{.Name = "acme_http_port", .Options = "--acme-http-port", .Variable = "", .To = &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::ChallengePort>, .About = "where the certificate authority asks whether this server answers under its names (plain HTTP): 80 unless something in front passes it on from there", .Example = "80", .bPath = false, .Least = 1, .Most = 65535},
			{.Name = "acme_ca_file", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Acme, &Acme::FAcmePlace::TrustedFile>, .About = "a PEM file with who signed the certificate authority's own certificate, for an authority of your own; empty: the system's", .Example = "", .bPath = true},
			{.Name = "monitor_url", .Options = "--monitor-url", .Variable = "", .To = &PartOf<&FServerSettings::Monitor, &FMonitorPlace::Address>, .About = "where the monitor hub beside Strata takes this server's reports (monitor/README.md): https://, or http:// to this computer", .Example = ""},
			{.Name = "monitor_key", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Monitor, &FMonitorPlace::Key>, .About = "this server's report key, the one in its [server:<name>] key_file of the hub", .Example = ""},
			{.Name = "monitor_name", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Monitor, &FMonitorPlace::Name>, .About = "what the monitor hub calls this server; empty: the computer's name", .Example = ""},
			{.Name = "monitor_ca_file", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Monitor, &FMonitorPlace::TrustedFile>, .About = "a PEM file with who signed the monitor hub's certificate, for one of your own; empty: the system's", .Example = "", .bPath = true},
			{.Name = "sentry_dsn", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Sentry, &FSentrySetting::Address>, .About = "where crash reports go, as Sentry gives it (https://<key>@<host>/<project>), its own servers or one of yours; empty: nowhere. What leaves is in the README", .Example = ""},
			{.Name = "sentry_ca_file", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Sentry, &FSentrySetting::TrustedFile>, .About = "a PEM file with who signed that server's certificate, for one of your own; empty: the system's", .Example = "", .bPath = true},
			{.Name = "redis_url", .Options = "--redis", .Variable = "", .To = &PartOf<&FServerSettings::Redis, &FRedisSetting::Address>, .About = "a Redis the servers of this database share, so they tell each other at once of changes and new jobs: redis://localhost:6379/0, or rediss:// to encrypt, as it has to be to another computer. Optional: without it they learn of them from the database, a little later", .Example = ""},
			{.Name = "redis_user", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Redis, &FRedisSetting::User>, .About = "the name Redis knows Strata by, when it has users (ACL)", .Example = ""},
			{.Name = "redis_password", .Options = "", .Variable = "REDISCLI_AUTH", .To = &PartOf<&FServerSettings::Redis, &FRedisSetting::Password>, .About = "its password. Keep this file to yourself once it is in here", .Example = ""},
			{.Name = "redis_ca_file", .Options = "", .Variable = "", .To = &PartOf<&FServerSettings::Redis, &FRedisSetting::TrustedFile>, .About = "a PEM file with who signed Redis's certificate, for one of your own; empty: the system's", .Example = "", .bPath = true},
			{.Name = "client_dir", .Options = "--client", .Variable = "", .To = &PlaceOf<&FServerSettings::Client>, .About = "the folder with the built web client", .Example = "client/dist", .bPath = true},
			{.Name = "max_cron_threads", .Options = "--max-cron-threads --jobs", .Variable = "", .To = &PlaceOf<&FServerSettings::Jobs>, .About = "how many background jobs run at the same time, 0 for none here", .Example = "2", .bPath = false, .Least = 0, .Most = 64},
			{.Name = "limit_time_real", .Options = "--limit-time-real", .Variable = "", .To = &PlaceOf<&FServerSettings::RequestSeconds>, .About = "how many seconds a request may keep the database working on one statement, 0 for no limit", .Example = "120", .bPath = false, .Least = 0, .Most = 86400},
			{.Name = "db_maxconn", .Options = "--db_maxconn", .Variable = "", .To = &PlaceOf<&FServerSettings::MostConnections>, .About = "how many requests of this server work with PostgreSQL at once; the others wait their turn. PostgreSQL's max_connections has to have room for this many of every server, and some more. 0 for no bound", .Example = "64", .bPath = false, .Least = 0, .Most = 10000},
			{.Name = "limit_time_cpu_cron", .Options = "--limit-time-cpu-cron", .Variable = "", .To = &PlaceOf<&FServerSettings::JobSeconds>, .About = "how many seconds of the processor's time one background job may use, and how long the database may work on one statement of it, 0 for no limit", .Example = "3600", .bPath = false, .Least = 0, .Most = 86400},
			{.Name = "limit_memory_mb", .Options = "--limit-memory-mb", .Variable = "STRATA_MEMORY_MB", .To = &PlaceOf<&FServerSettings::MemoryMb>, .About = "how many MB of records one request may hold, or one background job. Unless said, half of the computer's memory is shared among as many as run at once, 512 at the least. 0: no limit, which every start warns of", .Example = "1024", .bPath = false, .Least = 0, .Most = MostMegabytes},
			{.Name = "limit_memory_all_mb", .Options = "--limit-memory-all-mb", .Variable = "", .To = &PlaceOf<&FServerSettings::AllMemoryMb>, .About = "how many MB all requests and background jobs of this server may hold together; past it a request is asked to come again in a moment. Unless said, half of the computer's memory. With dbfilter it is shared among the databases. 0: no limit", .Example = "8192", .bPath = false, .Least = 0, .Most = MostMegabytes},
			{.Name = "limit_time_request", .Options = "--limit-time-request", .Variable = "", .To = &PlaceOf<&FServerSettings::WholeRequestSeconds>, .About = "how many seconds a whole request may take, all the calls it brings together, 0 for no limit. Unless said, an hour, and 120 in a public demo. Installing and upgrading apps takes as long as it does", .Example = "3600", .bPath = false, .Least = 0, .Most = 86400},
			{.Name = "limit_time_batch", .Options = "--limit-time-batch", .Variable = "", .To = &PlaceOf<&FServerSettings::BatchSeconds>, .About = "how many seconds an all-or-nothing batch (/api/rpc/atomic) may take, all its calls together: the records it changed wait for its end. 0 for no limit but limit_time_request", .Example = "600", .bPath = false, .Least = 0, .Most = 86400},
			{.Name = "limit_time_restore", .Options = "--limit-time-restore", .Variable = "", .To = &PlaceOf<&FServerSettings::RestoreSeconds>, .About = "how many seconds the database manager may take to bring one backup back, in all; past that it is given up, and nothing of it is left. Unless said, three days; a backup of many hundred gigabytes may need more. 0: no limit", .Example = "259200", .bPath = false, .Least = 0, .Most = 2592000},
			{.Name = "demo_disk_mb", .Options = "--demo-disk-mb", .Variable = "", .To = &PlaceOf<&FServerSettings::DemoDiskMb>, .About = "how many MB the database and files of a public demo may take: past it nothing new is written until the demo is put back to its beginning, and files made for visitors (exports, prints) take a quarter of it at the most", .Example = "2048", .bPath = false, .Least = 1, .Most = MostMegabytes},
			{.Name = "", .Options = "-i --init --install", .Variable = "", .To = &PlaceOf<&FServerSettings::Install>, .About = "install these apps first, a comma between them", .Example = ""},
			{.Name = "", .Options = "-u --update --upgrade", .Variable = "", .To = &PlaceOf<&FServerSettings::Upgrade>, .About = "load these apps' data files again", .Example = ""},
			{.Name = "mail_connections", .Options = "", .Variable = "", .To = &PlaceOf<&FServerSettings::bMailConnections>, .About = "no: Strata connects to nothing that people name in the mail settings, inside or outside: it sends and fetches no mail and asks no provider for permissions. For a server strangers may log in to as administrators, such as a demonstration", .Example = "True"},
			{.Name = "mail_inside_addresses", .Options = "", .Variable = "", .To = &PlaceOf<&FServerSettings::InsideMail>, .About = "mail servers inside this computer or its network that the mail settings may name, a comma between them: a name or an address, with :port for another port than mail's usual ones (mail.inside.example, 10.0.0.5:2525). Empty: Strata connects to no address inside, whatever an administrator writes into the mail settings", .Example = ""},
			{.Name = "mail_refused_addresses", .Options = "", .Variable = "", .To = &PlaceOf<&FServerSettings::RefusedMail>, .About = "further addresses and networks that count as inside, a comma between them, for those this computer cannot tell by itself: the public address of its router or its Docker host, a network of the company elsewhere (203.0.113.5, 198.51.100.0/24, 2001:db8:1::/48). mail_inside_addresses can still name one place in them", .Example = ""},
			// What the server loads (465).
			{.Name = "apps_allowed", .Options = "--apps-allowed", .Variable = "STRATA_APPS_ALLOWED", .To = &PlaceOf<&FServerSettings::AllowedApps>, .About = "the list of the app libraries this server may load, each with its SHA-256: `strata apps allow` writes it, apps.allowed beside this file unless said. Only whoever runs the computer should be able to change it", .Example = "apps.allowed", .bPath = true},
			{.Name = "apps_trust_folder", .Options = "--apps-trust-folder", .Variable = "", .To = &PlaceOf<&FServerSettings::bTrustAppsFolder>, .About = "yes: every library in the apps folders is loaded, listed or not, as a developer's own computer needs it. Whoever can put a file there then runs code in the server, so it needs allow_unsafe_start too", .Example = "False"},
			{.Name = "allow_unsafe_start", .Options = "--allow-unsafe-start", .Variable = "", .To = &PlaceOf<&FServerSettings::bAllowUnsafeStart>, .About = "yes: it starts although its own account, or another ordinary one, can change the program, the apps folders, the list, the web client or this file, or although it has an administrator's rights: for a computer that only you use. Said in this file, it counts while no other account can change the file. No: it says what is wrong and does not start", .Example = "False"},
			{.Name = "apps_read_once", .Options = "--apps-read-once", .Variable = "", .To = &PlaceOf<&FServerSettings::bReadAppsOnce>, .About = "yes: the apps folders and the list are read when the server starts, and only then: for a server strangers use. No: a new version put beside a running server is found within half a minute", .Example = "False"},
		});

		// The options that take no value and say no.
		bool IsNo(const std::string& Option) noexcept
		{
			return Option == "--no-http" || Option == "--only-jobs" || Option == "--no-database-list";
		}

		// What a setting is called: as the file has it, or the first word for it on the command line.
		std::string NameOfSetting(const FSetting& Setting)
		{
			return *Setting.Name != 0 ? Setting.Name : Core::Split(Setting.Options, ' ').front();
		}

		// Takes the values of the settings, from wherever they come.
		class FSettingsReader
		{
		public:
			FServerSettings Found{};
			std::set<std::string> Deprecated{}; // what is said of the settings given that a later version no longer has

			// The folder a path in the settings file is meant from; empty: as it stands.
			void SetFolder(const std::filesystem::path& Of)
			{
				Folder = Of;
			}
			// `Said` names the setting as whoever gave it wrote it.
			void Take(const FSetting& Setting, const std::string& Said, const std::string& Value)
			{
				if (std::string Text = Core::DeprecationOf("option", NameOfSetting(Setting)); !Text.empty())
				{
					Deprecated.insert(std::move(Text));
				}
				if (Setting.To.Text != nullptr)
				{
					TakeText(Setting.To.Text(Found), Setting.bPath ? Placed(Value) : Value);
				}
				else if (Setting.To.List != nullptr)
				{
					TakeList(Setting.To.List(Found), Value, Setting.bPath);
				}
				else if (Setting.To.Number != nullptr)
				{
					const std::optional<int64_t> Read = Core::WholeNumber(Core::Trimmed(Value)); // as MemoryLimits.cpp takes the variable they share
					if (!Read || *Read < Setting.Least || *Read > Setting.Most)
					{
						throw FError(Said + " takes a number from " + std::to_string(Setting.Least) + " to " + std::to_string(Setting.Most));
					}
					Setting.To.Number(Found) = NumberAs<int>(*Read);
				}
				else
				{
					Setting.To.Choice(Found) = YesOrNo(Said, Value);
				}
			}

		private:
			std::filesystem::path Folder{};

			[[nodiscard]] std::string Placed(const std::string& Path) const
			{
				return Core::Utf8Of((Folder / Core::PathFrom(Path)).lexically_normal()); // a whole path stays as it is
			}
			// A database named in one text takes the place of one named by db_name; the other way round, Complete makes the text anew.
			void TakeText(std::string& Place, const std::string& Value)
			{
				Place = Value;
				if (&Place == &Found.Storage)
				{
					Found.DatabaseName.clear();
				}
			}
			void TakeList(std::vector<std::string>& Place, const std::string& Value, bool bPath) const
			{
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
			static bool YesOrNo(const std::string& Said, std::string_view Given)
			{
				const std::string Value = Core::Lower(Given);
				const bool bYes = Value == "true" || Value == "yes" || Value == "on" || Value == "1";
				if (!bYes && Value != "false" && Value != "no" && Value != "off" && Value != "0")
				{
					throw FError(Said + " takes True or False");
				}
				return bYes;
			}
		};

		// A file's setting left as Odoo writes one that is not set.
		bool IsUnset(const FSetting& Setting, const std::string& Value) noexcept
		{
			return Value.empty() || Value == "None" || (Value == "False" && (Setting.To.Choice == nullptr));
		}

		// The setting of this name in a file; none, when it is no setting of Strata's.
		const FSetting* SettingNamed(std::string_view Name) noexcept
		{
			for (const FSetting& One : Settings)
			{
				if (Name == One.Name)
				{
					return &One;
				}
			}
			return nullptr;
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
					const FSetting* const Setting = SettingNamed(Entry.Name);
					if (Setting == nullptr)
					{
						Warnings.push_back(std::string(Named).append(", ").append(Where).append(" is no setting of Strata's, and left out"));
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
			std::vector<FOne> Given{};
			std::string File{};

			FGivenOptions(const std::vector<std::string>& Words, std::vector<std::string>& Left)
			{
				for (size_t At = 0; At < Words.size(); ++At)
				{
					const std::string& Word = Words.at(At);
					const bool bFile = Word == "-c" || Word == "--config";
					const FSetting* const Setting = SettingOf(Word);
					if (!bFile && (Setting == nullptr))
					{
						Left.push_back(Word);
						continue;
					}
					if ((Setting != nullptr) && (Setting->To.Choice != nullptr))
					{
						Given.push_back({.Setting = Setting, .Option = Word, .Value = IsNo(Word) ? "False" : "True"});
						continue;
					}
					if (At + 1 == Words.size())
					{
						throw FError(Word + " needs a value after it");
					}
					if (bFile)
					{
						File = Words.at(++At);
						continue;
					}
					++At;
					Given.push_back({.Setting = Setting, .Option = Word, .Value = Words.at(At)});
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

		// How the connection to another computer is encrypted where the settings say `Said`, which may be nothing. Less than
		// verify-full is the owner's to choose, in the settings file (`InFile`: the db_sslmode there), where no variable or word
		// a program was started with can take their place (516).
		std::string EncryptionElsewhere(FServerSettings& Found, const std::string& Said, const std::string& InFile)
		{
			const std::string Checked = "verify-full";
			const std::string Encryption = Said.empty() ? Checked : Said;
			if (Encryption != Checked && Encryption != InFile)
			{
				throw FError("PostgreSQL is on another computer: the connection has to be encrypted and its certificate checked (db_sslmode = verify-full). Less than that is taken only from the settings file: db_sslmode = " + Encryption);
			}
			Found.bUncheckedDatabase = Found.bUncheckedDatabase || Encryption != Checked;
			return Encryption;
		}

		// The databases that are only read from are held to the same. Where db_host is this computer and says nothing of
		// encryption, each connection to another one is checked in full by itself (EncryptionToAdd).
		void CheckReadingReach(FServerSettings& Found, const std::string& InFile, bool bOneText)
		{
			if (Found.ReadHosts.empty())
			{
				return;
			}
			if (bOneText)
			{
				throw FError("db_read_hosts goes with db_host and db_name: a database named in one text (--db) has no others to read from");
			}
			if (!Core::ReachOfPostgres(ReadingConnectionOf(Found)).bHere)
			{
				std::ignore = EncryptionElsewhere(Found, Found.DatabaseEncryption, InFile);
			}
		}

		// What passes between this server and PostgreSQL is everything there is: to another computer it goes encrypted, and to
		// that computer alone.
		// review: the only place this is decided; pg_dump and pg_restore are given the same mode and signer (FDatabaseWork).
		void CheckDatabaseReach(FServerSettings& Found, const std::string& InFile)
		{
			std::string Connecting = ConnectionOf(Found, Found.DatabaseName);
			std::string Schema;
			const bool bOneText = Found.DatabaseName.empty() && Core::ParsePostgres(Found.Storage, Connecting, Schema);
			if (const Core::FPostgresReach Reach = Core::ReachOfPostgres(Connecting); !Reach.bHere)
			{
				Found.DatabaseEncryption = EncryptionElsewhere(Found, Reach.Encryption.empty() ? Found.DatabaseEncryption : Reach.Encryption, InFile);
				if (bOneText && Reach.Encryption.empty())
				{
					Found.Storage += Core::EncryptionPart(Connecting, Found.DatabaseEncryption);
				}
			}
			CheckReadingReach(Found, InFile, bOneText);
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
			const std::regex Name(R"(([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z]([a-z0-9-]{0,61}[a-z0-9])?)");
			for (std::string& One : Place.Names)
			{
				One = Core::Lower(One);
				if (One.size() > 253 || !std::regex_match(One, Name) || One.ends_with(".localhost"))
				{
					throw FError("acme_names: '" + One + "' is not a name of the internet, which a certificate authority could reach");
				}
			}
			if (!Place.Email.empty() && (std::ranges::count(Place.Email, '@') != 1 || Place.Email.find_first_of(" ,;:<>\"\r\n") != std::string::npos))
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
			const std::regex Key("[\\x21-\\x7e]{32,512}");
			const std::regex Name("[A-Za-z0-9._-]{1,64}");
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

		// Places that can be read, or none.
		void CheckInsideMail(const FServerSettings& Found)
		{
			try
			{
				static_cast<void>(OutgoingRuleOf(Found));
			}
			catch (const std::invalid_argument& Problem)
			{
				throw FError(Problem.what());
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

		// The limits nobody named, as they suit this computer and what the server is for.
		void CompleteLimits(FServerSettings& Found)
		{
			if (Found.MemoryMb < 0)
			{ // as many threads answer as httplib starts
				Found.MemoryMb = UsualMemoryMb(Core::MemoryOfComputer(), std::max(8U, std::thread::hardware_concurrency()) + static_cast<size_t>(Found.Jobs));
			}
			if (Found.AllMemoryMb < 0)
			{
				Found.AllMemoryMb = static_cast<int>(std::clamp<size_t>(Core::MemoryOfComputer() >> 21U, 1, MostMegabytes)); // half of it
			}
			if (Found.WholeRequestSeconds < 0)
			{
				Found.WholeRequestSeconds = Found.bPublicDemo ? 120 : 3600; // as long as a job may use the processor, and a front door waits
			}
		}

		// Puts together what follows from the settings, and refuses what cannot go together.
		void Complete(FServerSettings& Found, const std::string& EncryptionInFile)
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
			CheckDatabaseReach(Found, EncryptionInFile);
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
			if (Found.bTrustAppsFolder && !Found.AllowedApps.empty())
			{ // so that a list named where only the operator can is not made nothing by a word in a file others can write
				throw FError("apps_trust_folder loads every library there is: it does not go with a list of the allowed ones (apps_allowed)");
			}
			CheckBucket(Found);
			CheckAcme(Found);
			CheckMonitor(Found.Monitor);
			CheckSentry(Found.Sentry);
			CheckRedis(Found.Redis);
			CheckInsideMail(Found);
			if (Found.Certificate.empty() != Found.Key.empty())
			{
				throw FError("--certificate and --key (certificate and certificate_key in the settings file) go together: the certificate, and the key it was made for");
			}
			if (!Found.Certificate.empty() && !Found.Names.empty())
			{
				throw FError("--name (server_names) is for Strata's own certificate; the one given says itself what it is for");
			}
			CompleteLimits(Found);
			// A certificate asked for is one to be used: until it comes, the server's own encrypts (F24).
			Found.bEncrypt = Found.bEncrypt || !Found.Certificate.empty() || !Found.IsLocal() || Found.Acme.IsOn();
		}
	} // namespace

	int UsualMemoryMb(size_t BytesOfComputer, size_t AtOnce)
	{
		const size_t Megabytes = BytesOfComputer >> 20U;
		const size_t Share = std::clamp<size_t>(Megabytes / 2 / AtOnce, 512, MostMegabytes);
		return NumberAs<int>(std::clamp<size_t>(Megabytes / 4, 1, Share));
	}

	// review: a share is a megabyte at the least, as 0 would be no limit: only with more programs than megabytes is that more
	// together than was said
	int ShareOfMemoryMb(int AllMb, size_t Programs) noexcept
	{
		return AllMb == 0 ? 0 : std::max(1, NumberCutTo<int>(NumberCutTo<size_t>(AllMb) / std::max<size_t>(Programs, 1)));
	}

	std::string ConnectionOf(const FServerSettings& To, const std::string& Database)
	{
		std::string Text;
		AddPart(Text, "host", To.DatabaseHost);
		AddPart(Text, "port", (To.DatabasePort != 0) ? std::to_string(To.DatabasePort) : "");
		AddPart(Text, "user", To.DatabaseUser);
		AddPart(Text, "password", To.DatabasePassword);
		AddPart(Text, "dbname", Database);
		AddPart(Text, "sslmode", To.DatabaseEncryption);
		AddPart(Text, "sslrootcert", To.DatabaseSigner);
		return Text;
	}

	std::string ReadingConnectionOf(const FServerSettings& To)
	{
		FServerSettings Reading = To;
		Reading.DatabaseHost.clear();
		for (const std::string& Host : To.ReadHosts)
		{
			Reading.DatabaseHost += (Reading.DatabaseHost.empty() ? "" : ",") + Host;
		}
		return ConnectionOf(Reading, To.DatabaseName) + " hostaddr=''"; // one in the environment (PGHOSTADDR) is the main one's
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
		const std::string EncryptionInFile = Reader.Found.DatabaseEncryption;
		Reader.Found.bFileAllowsUnsafeStart = std::exchange(Reader.Found.bAllowUnsafeStart, false);
		const bool bHalf = !(Reader.Found.DatabaseHost + Reader.Found.DatabaseUser + Reader.Found.DatabasePassword).empty() && Reader.Found.DatabaseFilter.empty();
		for (const FSetting& Setting : Settings)
		{
			if (const std::string Value = ((*Setting.Variable) != 0) ? Environment(Setting.Variable) : ""; !Value.empty())
			{
				Reader.Take(Setting, Setting.Variable, Value);
			}
		}
		for (const FGivenOptions::FOne& One : Options.Given)
		{
			Reader.Take(*One.Setting, One.Option, One.Value);
			if (One.Option == "--db" && Core::HoldsPassword(One.Value))
			{
				Warnings.emplace_back("--db says a password: whoever lists the programs of this computer reads it there. Write it as db_password into strata.conf, which only the server's account may read, or into the variable PGPASSWORD");
			}
		}
		Warnings.insert(Warnings.end(), Reader.Deprecated.begin(), Reader.Deprecated.end());
		if (bHalf && Reader.Found.Storage.empty() && Reader.Found.DatabaseName.empty())
		{ // said here, where the name of the file is known
			throw FError(Reader.Found.File + " says how to reach PostgreSQL and not which database: db_name is missing");
		}
		Reader.Found.bBehind = bBehind;
		Complete(Reader.Found, EncryptionInFile);
		return std::move(Reader.Found);
	}

	Network::FOutgoingRule OutgoingRuleOf(const FServerSettings& Given)
	{
		Network::FOutgoingRule Rule;
		// Reads one of the two lists, and says of which it is what cannot be read.
		const auto Take = [](const char* Setting, const std::vector<std::string>& Texts, const auto& TakeOne)
		{
			try
			{
				if (Texts.size() > Network::MostInsidePlaces)
				{
					throw std::invalid_argument("more places than " + std::to_string(Network::MostInsidePlaces));
				}
				std::ranges::for_each(Texts, TakeOne);
			}
			catch (const std::invalid_argument& Problem)
			{
				throw std::invalid_argument(std::string(Setting) + ": " + Problem.what());
			}
		};
		Take("mail_inside_addresses", Given.InsideMail, [&Rule](const std::string& Place)
		{ Rule.Inside.push_back(Network::ReadInsidePlace(Place)); });
		Take("mail_refused_addresses", Given.RefusedMail, [&Rule](const std::string& Text)
		{ Rule.Refused.push_back(Network::ReadNetwork(Text)); });
		Rule.bConnections = Given.bMailConnections && !Given.bPublicDemo; // a second lock: a public demo sends and fetches nothing anyway
		Rule.SoonestRefusal = std::chrono::seconds(3);
		return Rule;
	}

	std::string ExplainOptions()
	{
		std::string Text = "      -c --config <file>                 a settings file, as Odoo's odoo.conf: strata.conf beside the program unless said\n"
						   "                                         (or STRATA_RC names it). `strata config <file>` writes one to begin with\n";
		for (const FSetting& Setting : Settings)
		{
			if ((*Setting.Options) != 0)
			{
				std::string Line = std::string("      ") + Setting.Options;
				Line += (Setting.To.Choice != nullptr) ? "" : " <value>";
				Line.resize(std::max<size_t>(Line.size() + 1, 41), ' ');
				Text += Line + Setting.About + (((*Setting.Variable) != 0) ? std::string(" (or ") + Setting.Variable + ")" : "") + "\n";
			}
		}
		return Text;
	}

	namespace
	{
		// What a setting takes, in words.
		const char* KindTakenBy(const FTarget& To) noexcept
		{
			if (To.Number != nullptr)
			{
				return "a number";
			}
			if (To.Choice != nullptr)
			{
				return "yes or no";
			}
			return (To.List != nullptr) ? "a list" : "a text";
		}
	} // namespace

	std::vector<std::string> SettingsPromised()
	{
		std::vector<std::string> Out;
		FServerSettings Unsaid;
		for (const FSetting& Setting : Settings)
		{
			const std::string Name = "option " + NameOfSetting(Setting);
			const FTarget& To = Setting.To;
			Out.push_back(Name + " takes " + KindTakenBy(To));
			if (To.Number != nullptr)
			{
				Out.push_back(Name + " from " + std::to_string(Setting.Least));
				Out.push_back(Name + " to " + std::to_string(Setting.Most));
				Out.push_back(Name + " unless said " + std::to_string(To.Number(Unsaid)));
			}
			else if (To.Choice != nullptr)
			{
				Out.push_back(Name + " unless said " + (To.Choice(Unsaid) ? "yes" : "no"));
			}
			else if (To.Text != nullptr && !To.Text(Unsaid).empty())
			{
				Out.push_back(Name + " unless said " + To.Text(Unsaid));
			}
			for (const std::string& Word : Core::Split(Setting.Options, ' '))
			{
				Out.push_back(std::string(Name).append(" typed as ").append(Word));
			}
			if (*Setting.Variable != 0)
			{
				Out.push_back(Name + " from the variable " + Setting.Variable);
			}
		}
		return Out;
	}

	std::string NewSettingsFile()
	{
		std::string Text = "# The settings of a Strata server. Take the # off a line to use it. What the command line or the environment says counts first.\n"
						   "[options]\n";
		for (const FSetting& Setting : Settings)
		{
			if ((*Setting.Name) != 0)
			{
				Text += std::string("\n# ") + Setting.About + "\n# " + Setting.Name + " = " + Setting.Example + "\n";
			}
		}
		return Text;
	}

} // namespace Strata::Server
