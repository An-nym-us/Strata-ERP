// What the database manager keeps in PostgreSQL (ManagerState.h).
#include "databases/ManagerState.h"
#include "Strata/Sdk.h"
#include "databases/DatabaseFiles.h"
#include "records/Files.h"
#include "server/BucketRequest.h"
#include "server/ServerSettings.h"
#include "storage/PostgresQuery.h"

#include "basics/Crypto.h"
#include "basics/OpenFile.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"
#include "databases/DatabaseWork.h"
#include "server/BucketStore.h"
#include "server/ServerReply.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresDatabases.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <libpq-fe.h>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace Strata::Databases
{

	namespace
	{
		using Core::FParams;
		using Core::FQueryResult;
		using Core::FSql;
		using Core::FSqlView;

		// Where the manager's files are in a bucket: no database's id looks so.
		constexpr const char* NameInBucket = "strata-database-manager";
		// What a restore says when the backup that was sent cannot be copied to where it is read.
		constexpr const char* SendAgain = "the backup that was sent could not be read here: send it again";

		// The columns that came after a table was first made, added where they are missing.
		// review: only there: PostgreSQL takes a whole table for itself even to find that a column to add is there already. A
		// server that starts while another holds the turn would wait for that one until lock_timeout, and the renewals of its
		// lease behind it (392)
		constexpr const char* ColumnsSince = "DO $since$ DECLARE missing record; BEGIN FOR missing IN SELECT * FROM (VALUES "
											 "('pass', 'under', 'text NOT NULL DEFAULT '''''), ('pass', 'last_day', 'timestamptz NOT NULL DEFAULT ''-infinity'''), "
											 "('backup_word', 'under', 'text NOT NULL DEFAULT '''''), ('backup_word', 'until', 'timestamptz NOT NULL DEFAULT ''-infinity'''), "
											 "('backup', 'under', 'text NOT NULL DEFAULT '''''), ('work', 'under', 'text NOT NULL DEFAULT '''''), ('work', 'stopping', 'boolean NOT NULL DEFAULT false')) "
											 "AS wanted (place, called, kind) WHERE NOT EXISTS (SELECT 1 FROM pg_catalog.pg_attribute "
											 "WHERE attrelid = ('strata_manager.' || place)::pg_catalog.regclass AND attname = called) "
											 "LOOP EXECUTE 'ALTER TABLE strata_manager.' || missing.place || ' ADD COLUMN ' || missing.called || ' ' || missing.kind; END LOOP; END $since$";

		// review: the manager's own tables, in a schema of its own, in a database RefuseOthers() found to be Strata's user's
		// alone; every name is written with its schema, and every connection to it, a pooler's too, looks in pg_catalog only.
		// Nobody else may connect, nor so hold the lock that keeps two servers from making them at once; one that took it
		// first holds up nobody for longer than lock_timeout.
		FSql TablesMade(const Core::FPostgresConnection& Connection, const std::string& Database)
		{
			const FSql Quoted = Connection.QuotedName(Database);
			return FSql("BEGIN; SET LOCAL lock_timeout = '30s'; SELECT pg_catalog.pg_advisory_xact_lock(pg_catalog.hashtextextended('strata database manager', 0)); REVOKE ALL ON DATABASE ") + Quoted +
			       FSql(" FROM PUBLIC; ALTER DATABASE ") + Quoted + FSql(" SET search_path TO pg_catalog; CREATE SCHEMA IF NOT EXISTS strata_manager; "
			                                                             "CREATE TABLE IF NOT EXISTS strata_manager.pass (key text PRIMARY KEY, until timestamptz NOT NULL); "
			                                                             "CREATE TABLE IF NOT EXISTS strata_manager.upload (file text PRIMARY KEY, size bigint NOT NULL, received bigint NOT NULL, until timestamptz NOT NULL); "
			                                                             "CREATE TABLE IF NOT EXISTS strata_manager.backup (file text PRIMARY KEY, name text NOT NULL, size bigint NOT NULL, ready boolean NOT NULL, until timestamptz NOT NULL); "
			                                                             "CREATE TABLE IF NOT EXISTS strata_manager.backup_word (key text PRIMARY KEY, file text NOT NULL REFERENCES strata_manager.backup ON DELETE CASCADE); "
			                                                             "CREATE TABLE IF NOT EXISTS strata_manager.work (one integer PRIMARY KEY CHECK (one = 1), owner text, lease_until timestamptz, what text NOT NULL, "
			                                                             "name text NOT NULL, problem text NOT NULL, done bigint NOT NULL, total bigint NOT NULL, going boolean NOT NULL, backup text); "
			                                                             "INSERT INTO strata_manager.work VALUES (1, NULL, NULL, '', '', '', 0, 0, false, NULL) ON CONFLICT DO NOTHING; "
			                                                             "CREATE TABLE IF NOT EXISTS strata_manager.held (one integer PRIMARY KEY CHECK (one = 1)); "
			                                                             "INSERT INTO strata_manager.held VALUES (1) ON CONFLICT DO NOTHING; "
			                                                             "DROP TABLE IF EXISTS strata_manager.guess; " // an earlier version's, before the count
			                                                             "CREATE TABLE IF NOT EXISTS strata_manager.guesses (who text PRIMARY KEY, failures integer NOT NULL, came timestamptz NOT NULL, starts timestamptz NOT NULL); ") +
			       FSql(ColumnsSince) + FSql("; COMMIT");
		}

		// What in the manager's database belongs to another user than Strata's, or runs as a trigger, by name. The triggers
		// PostgreSQL makes for a foreign key are its own.
		constexpr const char* OthersThings = "WITH me AS (SELECT oid FROM pg_catalog.pg_roles WHERE rolname = current_user), "
											 "mine AS (SELECT oid FROM pg_catalog.pg_namespace WHERE nspname = 'strata_manager') "
											 "SELECT 'the database itself' FROM pg_catalog.pg_database WHERE datname = pg_catalog.current_database() AND datdba <> (SELECT oid FROM me) "
											 "UNION ALL SELECT 'the schema strata_manager' FROM pg_catalog.pg_namespace WHERE oid = (SELECT oid FROM mine) AND nspowner <> (SELECT oid FROM me) "
											 "UNION ALL SELECT 'the table ' || relname FROM pg_catalog.pg_class WHERE relnamespace = (SELECT oid FROM mine) AND relowner <> (SELECT oid FROM me) "
											 "UNION ALL SELECT 'the trigger ' || t.tgname FROM pg_catalog.pg_trigger t JOIN pg_catalog.pg_class c ON c.oid = t.tgrelid "
											 "WHERE c.relnamespace = (SELECT oid FROM mine) AND NOT t.tgisinternal";

		// How long a failure to reach the manager's database is answered without asking PostgreSQL again.
		constexpr std::chrono::seconds FailureKept{5};

		uint64_t NumberIn(const PGresult& Found, int Row, int Column)
		{
			return NumberAs<uint64_t>(Core::WholeNumber(PQgetvalue(&Found, Row, Column)).value_or(0));
		}

		std::shared_ptr<Core::IFileStore> OpenFiles(const Server::FServerSettings& Options)
		{
			if (Options.Bucket.Address.empty())
			{
				const std::filesystem::path Folder = PassingFolder(Options) / "kept";
				MakeWorkFolder(Folder); // one that a server run as another account made is said, not found out in the middle of a backup
				return Core::OpenFolderStore(Core::Utf8Of(Folder));
			}
			return Server::OpenBucketStore(std::make_shared<const Server::FBucket>(Options.Bucket), NameInBucket, {}, nullptr);
		}

		// The files kept in the folder that nothing was written to since `Before`.
		std::vector<std::string> UntouchedSince(const std::filesystem::path& Folder, std::filesystem::file_time_type Before)
		{
			std::vector<std::string> Out;
			std::error_code Problem; // one that goes meanwhile ends the look: the next goes on
			for (std::filesystem::recursive_directory_iterator Below(Core::OfAnyLength(Folder), Problem), End; !Problem && Below != End; Below.increment(Problem))
			{
				std::error_code Gone;
				const std::filesystem::file_time_type Last = Below->last_write_time(Gone);
				const std::string Name = Core::Utf8Of(Below->path().filename());
				if (!Gone && Last < Before && Core::IsFileKey(Name) && Below->is_regular_file(Gone))
				{
					Out.push_back(Name);
				}
			}
			return Out;
		}
	} // namespace

	std::string ManagerDatabaseOf(const std::string& User)
	{
		return Core::Crypto::NameForDatabase("strata manager " + User);
	}

	FSql TimeFromNowSql(FSqlView Seconds)
	{
		return FSql(TimeNowSql) + FSql(" + pg_catalog.make_interval(secs => ") + Seconds + FSql("::int)");
	}

	struct FManagerState::FImpl
	{
		FImpl() = default;
		FImpl(const FImpl&) = delete;
		FImpl& operator=(const FImpl&) = delete;
		FImpl(FImpl&&) = delete;
		FImpl& operator=(FImpl&&) = delete;
		~FImpl() = default;

		Server::FServerSettings Options{};
		std::once_flag FilesOpened{};
		std::shared_ptr<Core::IFileStore> Files{}; // opened when first used: the console ends passes without them
		std::atomic<int64_t> MinutesAhead{0};
		std::mutex Making{};            // of the five below, and while a connection is made
		std::string User{}, Database{}; // PostgreSQL's user, as it names itself, and the manager's database
		bool bMade = false;             // its tables were made by this server
		std::string Failed{};           // why it could not be reached, last
		std::chrono::steady_clock::time_point FailedUntil{};
		std::mutex Keeping{}; // of the one below
		std::vector<std::unique_ptr<Core::FPostgresConnection>> Kept{};

		// One that was kept and still answers, if there is one; those that do not (PostgreSQL ended them) go.
		std::unique_ptr<Core::FPostgresConnection> TakeKept()
		{
			for (;;)
			{
				std::unique_ptr<Core::FPostgresConnection> Out;
				{
					const std::scoped_lock<std::mutex> Lock(Keeping);
					if (Kept.empty())
					{
						return Out; // none
					}
					Out = std::move(Kept.back());
					Kept.pop_back();
				}
				if (PQresultStatus(Out->TryStatement("SELECT 1").get()) == PGRES_TUPLES_OK)
				{
					return Out;
				}
			}
		}
		// One in a transaction or cut off is closed: what it began is rolled back.
		void Keep(std::unique_ptr<Core::FPostgresConnection> Done)
		{
			const std::scoped_lock<std::mutex> Lock(Keeping);
			if (Done->IsIdle() && Kept.size() < MostKeptConnections)
			{
				Kept.push_back(std::move(Done));
			}
		}

		std::string Server() const
		{
			return Server::ConnectionOf(Options, "postgres");
		}
		// Makes the manager's database unless it is there: any server may be the first to need it. Its name is the user's own,
		// capitals and all: users "Strata" and "strata" have one each. A user that may not make databases is told how to have
		// it made, as a statement for psql with every name quoted as PostgreSQL reads it.
		void MakeDatabase()
		{
			Core::FPostgresConnection Asking(Server());
			const FQueryResult Who = Asking.RunPrepared("SELECT current_user, rolcreatedb OR rolsuper FROM pg_catalog.pg_roles WHERE rolname = current_user", FParams(), "asking who the user is");
			User = PQgetvalue(Who.get(), 0, 0);
			Database = ManagerDatabaseOf(User);
			if (Core::NumberOfDatabase(Server(), Database)) // untested (always so): making it when it is there fails, and it is found there
			{
				return;
			}
			if (std::string_view(PQgetvalue(Who.get(), 0, 1)) != "t")
			{
				throw FError("the database manager keeps what it knows in a database of its own, which PostgreSQL's user " + User + " may not make: whoever runs PostgreSQL makes it once, in psql: " + std::string(MadeFor(Asking).Text()));
			}
			try
			{
				Core::MakeDatabase(Server(), Database);
			}
			catch (const FError&)
			{
				if (!Core::NumberOfDatabase(Server(), Database)) // untested: another server made it at the same moment
				{
					throw;
				}
			}
		}
		// Whether the manager's database is there; makes nothing.
		bool IsMadeAlready()
		{
			Core::FPostgresConnection Asking(Server());
			User = PQgetvalue(Asking.RunPrepared("SELECT current_user", FParams(), "asking who the user is").get(), 0, 0);
			Database = ManagerDatabaseOf(User);
			return Core::NumberOfDatabase(Server(), Database).has_value();
		}
		// The statement that makes the manager's database for Strata's user.
		FSql MadeFor(const Core::FPostgresConnection& Connection) const
		{
			return FSql("CREATE DATABASE ") + Connection.QuotedName(Database) + FSql(" OWNER ") + Connection.QuotedName(User) + FSql(" ENCODING 'UTF8' TEMPLATE template0;");
		}
		// review: refuses a database of the manager's that anything in it belongs to another user of PostgreSQL, who may have
		// made it first, or again after it was removed: passes of their own in its tables, or a trigger that does what they
		// want with Strata's rights. Asked on every new connection, before anything is written or read there; once the
		// database is Strata's user's, nobody else may make anything in it. Their names are written as JSON writes a text.
		void RefuseOthers(Core::FPostgresConnection& Connection) const
		{
			const FQueryResult Found = Connection.RunPrepared(FSql(OthersThings), FParams(), "looking at whose the manager's database is");
			if (PQntuples(Found.get()) != 0)
			{
				throw FError("the database manager's own database \"" + Database + "\" holds " + Server::FJson(PQgetvalue(Found.get(), 0, 0)).dump(-1, ' ', false, Server::FJson::error_handler_t::replace) +
				             " of another user of PostgreSQL: whoever runs PostgreSQL removes it and makes it again for Strata's user, at once, in psql: DROP DATABASE " + std::string(Connection.QuotedName(Database).Text()) +
				             "; " + std::string(MadeFor(Connection).Text()));
			}
		}
		// A new connection, checked. The database and its tables are made first by whichever server needs them first, and
		// again when somebody removed them.
		std::unique_ptr<Core::FPostgresConnection> ConnectChecked()
		{
			if (Database.empty() || !bMade)
			{
				MakeDatabase();
			}
			std::unique_ptr<Core::FPostgresConnection> Out;
			try
			{
				Out = std::make_unique<Core::FPostgresConnection>(Server::ConnectionOf(Options, Database));
			}
			catch (const FError&)
			{
				if (Core::NumberOfDatabase(Server(), Database)) // untested (never so): PostgreSQL went away between making it and connecting to it
				{
					throw;
				}
				bMade = false; // somebody removed it since
				MakeDatabase();
				Out = std::make_unique<Core::FPostgresConnection>(Server::ConnectionOf(Options, Database));
			}
			RefuseOthers(*Out);
			if (!bMade)
			{
				Out->RunStatement(TablesMade(*Out, Database), "preparing the database manager's own database");
				bMade = true;
			}
			return Out;
		}
		// review: why it could not be reached is said once in the log, and answered for a few seconds without asking again,
		// so that requests nobody let in cost PostgreSQL nothing while it is away or the database refused
		std::unique_ptr<Core::FPostgresConnection> ConnectNew()
		{
			const std::scoped_lock<std::mutex> Lock(Making);
			if (std::chrono::steady_clock::now() < FailedUntil)
			{
				throw Core::FNoConnection(Failed);
			}
			try
			{
				return ConnectChecked();
			}
			catch (const std::exception& Problem)
			{
				if (Failed != Problem.what())
				{
					std::cerr << "strata: the database manager cannot reach what it keeps in PostgreSQL: " << Core::ForLog(Problem) << "\n";
				}
				Failed = Problem.what();
				FailedUntil = std::chrono::steady_clock::now() + FailureKept;
				throw Core::FNoConnection(Failed);
			}
		}
	};

	FManagerState::FManagerState(const Server::FServerSettings& Options)
		: Impl(std::make_unique<FImpl>())
	{
		Impl->Options = Options;
	}

	FManagerState::~FManagerState() = default;

	void FManagerState::MoveClockForTests(std::chrono::minutes By) noexcept
	{
		Impl->MinutesAhead += By.count();
	}

	FManagerState::FConnection FManagerState::Connect()
	{
		const auto GiveBack = [Owner = Impl.get()](Core::FPostgresConnection* Done)
		{ Owner->Keep(std::unique_ptr<Core::FPostgresConnection>(Done)); };
		std::unique_ptr<Core::FPostgresConnection> Out = Impl->TakeKept();
		return {(Out ? std::move(Out) : Impl->ConnectNew()).release(), GiveBack};
	}

	FParams FManagerState::ParamsWithTestClock() const
	{
		FParams Out;
		Out.Push(std::to_string(Impl->MinutesAhead.load()));
		return Out;
	}

	// review: the folder of the files is made when they are first used, by the server, never by `strata master-password`,
	// which may run as root or as an administrator and would make it theirs alone
	std::shared_ptr<Core::IFileStore> FManagerState::Files() const
	{
		std::call_once(Impl->FilesOpened, [this]
		{ Impl->Files = OpenFiles(Impl->Options); });
		return Impl->Files;
	}

	// ---- passes ----

	// access: the manager's own tables, here and below. UsePass and UseWord are the checks themselves, which anybody
	// reaches; what reaches the others was let in by the master password or a pass
	void FManagerState::KeepPass(const std::string& Key, const std::string& Under)
	{
		FParams Params = ParamsWithTestClock();
		Params.Push(Key);
		Params.Push(std::to_string(MostPasses - 1));
		Params.Push(std::to_string(std::chrono::seconds(PassLasts).count()));
		Params.Push(Under);
		Params.Push(std::to_string(std::chrono::seconds(PassLastDay).count()));
		(void)Connect()->RunPrepared(FSql("WITH Kept AS (INSERT INTO strata_manager.pass (key, until, under, last_day) VALUES ($2, ") + TimeFromNowSql("$4") + FSql(", $5, ") + TimeFromNowSql("$6") + FSql(")) DELETE FROM strata_manager.pass WHERE key IN (SELECT key FROM strata_manager.pass ORDER BY until DESC OFFSET $3::int)"),
		                             Params, "keeping a pass");
	}

	bool FManagerState::UsePass(const std::string& Key, const std::string& Under)
	{
		FParams Params = ParamsWithTestClock();
		Params.Push(Key);
		Params.Push(std::to_string(std::chrono::seconds(PassLasts).count()));
		Params.Push(Under);
		const FQueryResult Found = Connect()->RunPrepared(FSql("UPDATE strata_manager.pass SET until = ") + TimeFromNowSql("$3") + FSql(" WHERE key = $2 AND under = $4 AND until >= ") + FSql(TimeNowSql) + FSql(" AND last_day >= ") +
		                                                      FSql(TimeNowSql) + FSql(" RETURNING 1"),
		                                                  Params, "asking for a pass"); // untested (always so, ">=" as ">"): the very moment it ends
		return PQntuples(Found.get()) > 0;
	}

	bool FManagerState::EndPassesIfKept()
	{
		{
			const std::scoped_lock<std::mutex> Lock(Impl->Making);
			if (!Impl->IsMadeAlready()) // there are no passes, and nothing is made for them
			{
				return false;
			}
		}
		EndPasses();
		return true;
	}

	void FManagerState::EndPasses()
	{
		Connect()->RunStatement("BEGIN; DELETE FROM strata_manager.pass; DELETE FROM strata_manager.backup_word; COMMIT", "ending the passes and the words they were given");
	}

	// ---- guesses at the master password ----

	// review: counted before it is checked, in one statement, so that guesses given to several servers at once count one
	// after the other wherever they are looked at. How long the next one waits doubles with each wrong one, to half a minute.
	// Those of one asker (`Who`) wait one behind the other, a minute at the most: about two guesses a minute, on however many
	// servers. Strangers together (`bStranger`) make each other wait too, but never one behind the other: however many there
	// are, whoever knows the password waits half a minute at the most. Guesses from several networks that come together so wait
	// side by side, and what bounds them is the places there are to wait in (Core::Auth::FWaitingPlaces: four for strangers),
	// which each server counts for itself: about eight guesses a minute on each server, from however many addresses. With
	// the twelve characters a master password has at the least (MinMasterPassword) that opens nothing. A count is forgotten
	// after a quarter of an hour without a guess. The rows are locked in one order, a stranger's own before that of all, so
	// that no two wait for each other.
	std::chrono::milliseconds FManagerState::CountGuess(const std::string& Who, bool bStranger)
	{
		const FConnection Connection = Connect();
		FParams Old = ParamsWithTestClock();
		Old.Push(std::to_string(-std::chrono::seconds(GuessesKept).count()));
		(void)Connection->RunPrepared(FSql("DELETE FROM strata_manager.guesses WHERE who IN (SELECT who FROM strata_manager.guesses WHERE came < ") + TimeFromNowSql("$2") + FSql(" FOR UPDATE SKIP LOCKED)"), Old, "forgetting old guesses");
		FParams Params = ParamsWithTestClock();
		Params.Push(Who);
		Params.Push(bStranger ? "true" : "false");
		Params.Push(std::to_string(std::chrono::seconds(GuessesKept).count()));
		const FQueryResult Counted = Connection->RunPrepared(FSql("INSERT INTO strata_manager.guesses AS g SELECT w.who, 1, t.now, t.now FROM (SELECT ") + FSql(TimeNowSql) +
		                                                         FSql(" AS now) t, (VALUES (1, $2::text), (2, CASE WHEN $3::boolean THEN 'strangers' END)) w (place, who) WHERE w.who IS NOT NULL ORDER BY w.place "
		                                                              "ON CONFLICT (who) DO UPDATE SET "
		                                                              "failures = CASE WHEN g.came < EXCLUDED.came - make_interval(secs => $4::int) THEN 1 ELSE g.failures + 1 END, came = EXCLUDED.came, "
		                                                              "starts = CASE WHEN g.failures = 0 OR g.came < EXCLUDED.came - make_interval(secs => $4::int) THEN EXCLUDED.came "
		                                                              "ELSE least(EXCLUDED.came + make_interval(secs => 60), greatest(EXCLUDED.came, CASE WHEN g.who = 'strangers' THEN g.came ELSE g.starts END "
		                                                              "+ make_interval(secs => least(power(2, least(g.failures - 1, 10)), 30)))) END "
		                                                              "RETURNING (extract(epoch FROM starts - came) * 1000)::bigint"),
		                                                     Params, "counting a guess at the master password");
		uint64_t Longest = 0;
		for (int Row = 0; Row < PQntuples(Counted.get()); ++Row)
		{
			Longest = std::max(Longest, NumberIn(*Counted, Row, 0));
		}
		return std::chrono::milliseconds(Longest);
	}

	void FManagerState::TakeBackGuess(const std::string& Who, bool bStranger)
	{
		FParams Params;
		Params.Push(Who);
		const FConnection Connection = Connect();
		(void)Connection->RunPrepared("DELETE FROM strata_manager.guesses WHERE who = $1", Params, "forgetting the guesses before a right one");
		if (bStranger)
		{
			Connection->RunStatement("UPDATE strata_manager.guesses SET failures = greatest(failures - 1, 0) WHERE who = 'strangers'", "taking back the count of a right guess");
		}
	}

	// ---- backups being sent ----

	bool FManagerState::BeginUpload(const std::string& File, uint64_t Size)
	{
		FParams Params = ParamsWithTestClock();
		Params.Push(File);
		Params.Push(std::to_string(Size));
		Params.Push(std::to_string(MostUploads));
		Params.Push(std::to_string(std::chrono::seconds(UploadLasts).count()));
		const FQueryResult Made = Connect()->RunPrepared(FSql("INSERT INTO strata_manager.upload SELECT $2, $3::bigint, 0, ") + TimeFromNowSql("$5") + FSql(" WHERE (SELECT count(*) FROM strata_manager.upload WHERE until >= ") + FSql(TimeNowSql) + FSql(") < $4::int RETURNING 1"),
		                                                 Params, "beginning a backup that is sent");
		return PQntuples(Made.get()) > 0;
	}

	// review: the row of the upload is locked while its piece is written, so that two servers given the same piece at once
	// write it one after the other and the second is refused; a piece goes where it begins, so one written twice is the same.
	uint64_t FManagerState::TakePiece(const std::string& File, const std::string& At, std::string_view Bytes)
	{
		const FConnection Connection = Connect();
		Connection->RunStatement("BEGIN", "taking a piece of a backup"); // untested: two servers given the same piece at the same moment
		FParams Params = ParamsWithTestClock();
		Params.Push(File);
		const FQueryResult Found = Connection->RunPrepared(FSql("SELECT size, received FROM strata_manager.upload WHERE file = $2 AND until >= ") + FSql(TimeNowSql) + FSql(" FOR UPDATE"), Params, "finding a backup being sent");
		if (PQntuples(Found.get()) == 0)
		{
			Server::RefuseRequest(404, UploadGone);
		}
		const uint64_t Size = NumberIn(*Found, 0, 0);
		const uint64_t Received = NumberIn(*Found, 0, 1);
		if (At != std::to_string(Received) || Bytes.size() > Size - Received)
		{
			Server::RefuseRequest(409, "the next piece begins at byte " + std::to_string(Received));
		}
		try
		{
			Files()->Put(File, Received, Bytes);
		}
		catch (const Core::FStoreFull&)
		{                                                                      // untested: a full disk
			Server::RefuseRequest(507, "there is no room left on the server"); // untested: as above
		}
		Params.Push(std::to_string(Received + Bytes.size()));
		Params.Push(std::to_string(std::chrono::seconds(UploadLasts).count()));
		(void)Connection->RunPrepared(FSql("UPDATE strata_manager.upload SET received = $3::bigint, until = ") + TimeFromNowSql("$4") + FSql(" WHERE file = $2"), Params, "noting a piece of a backup");
		Connection->RunStatement("COMMIT", "taking a piece of a backup");
		return Received + Bytes.size();
	}

	std::optional<uint64_t> FManagerState::SizeOfUpload(const std::string& File)
	{
		FParams Params = ParamsWithTestClock();
		Params.Push(File);
		const FQueryResult Found = Connect()->RunPrepared(FSql("SELECT size FROM strata_manager.upload WHERE file = $2 AND received = size AND until >= ") + FSql(TimeNowSql), Params, "finding a backup that was sent");
		return PQntuples(Found.get()) > 0 ? std::optional(NumberIn(*Found, 0, 0)) : std::nullopt;
	}

	void FManagerState::CopyUpload(const std::string& File, uint64_t Size, const std::filesystem::path& To, const FTellProgress& Tell)
	{
		FParams Params = ParamsWithTestClock();
		Params.Push(File);
		Params.Push(std::to_string(std::chrono::seconds(UploadLasts).count()));
		(void)Connect()->RunPrepared(FSql("UPDATE strata_manager.upload SET until = ") + TimeFromNowSql("$3") + FSql(" WHERE file = $2"), Params, "keeping a backup that was sent");
		const Core::FOpenFile Out = Core::OpenFile(To, "wb");
		for (uint64_t At = 0; At < Size;)
		{
			Tell(At, Size); // untested: the tests' backups are copied in one piece, before anybody could stop it
			const std::string Piece = Files()->Read(File, At, static_cast<size_t>(std::min<uint64_t>(Size - At, Core::FilePieceBytes)));
			// untested: a full disk, or a backup whose bytes went while it was kept
			if (Piece.empty() || !Out || !Core::WriteBytes(Out.get(), Piece))
			{
				throw FError(SendAgain); // untested: as above
			}
			At += Piece.size();
		}
		if (!Out) // untested: as above
		{
			throw FError(SendAgain); // untested: as above
		}
	}

	// ---- backups made ----

	std::string FManagerState::KeepBackup(const std::filesystem::path& From, const std::string& Name, const std::string& Under, const FTellProgress& Tell)
	{
		const std::string File = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
		const FConnection Connection = Connect();
		FParams Params = ParamsWithTestClock();
		Params.Push(File);
		Params.Push(Name);
		Params.Push(std::to_string(std::chrono::seconds(BackupLasts).count()));
		Params.Push(Under);
		// Kept for a while from each piece on: one that a server stopped in the middle of goes as one nobody fetched.
		const FSql Renew = FSql("INSERT INTO strata_manager.backup (file, name, size, ready, until, under) VALUES ($2, $3, 0, false, ") + TimeFromNowSql("$4") + FSql(", $5) ON CONFLICT (file) DO UPDATE SET until = EXCLUDED.until");
		const uint64_t Size = std::filesystem::file_size(From);
		const Core::FOpenFile In = Core::OpenFile(From, "rb");
		std::string Piece;
		for (uint64_t At = 0; At < Size; At += Piece.size())
		{
			(void)Connection->RunPrepared(Renew, Params, "keeping a backup");
			Tell(At, Size); // untested: as in CopyUpload()
			Piece.resize(Core::FilePieceBytes);
			Piece.resize(In ? Core::ReadBytes(In.get(), Piece).value_or(0) : 0);
			if (Piece.empty()) // untested: a backup that shrank while it was kept
			{
				throw FError("the backup could not be read again where it was made"); // untested: as above
			}
			Files()->Put(File, At, Piece);
		}
		Tell(Size, Size);
		FParams Whole = ParamsWithTestClock();
		Whole.Push(File);
		Whole.Push(std::to_string(Size));
		Whole.Push(std::to_string(std::chrono::seconds(BackupLasts).count()));
		(void)Connection->RunPrepared(FSql("UPDATE strata_manager.backup SET size = $3::bigint, ready = true, until = ") + TimeFromNowSql("$4") + FSql(" WHERE file = $2"), Whole, "keeping a backup");
		return File;
	}

	void FManagerState::GiveWord(const std::string& Key, const std::string& File, const std::string& Under)
	{
		FParams Params = ParamsWithTestClock();
		Params.Push(Key);
		Params.Push(File);
		Params.Push(Under);
		Params.Push(std::to_string(std::chrono::seconds(WordLasts).count()));
		(void)Connect()->RunPrepared(FSql("INSERT INTO strata_manager.backup_word (key, file, under, until) SELECT $2, file, $4, ") + TimeFromNowSql("$5") + FSql(" FROM strata_manager.backup WHERE file = $3 AND under = $4"), Params, "giving the word for a backup");
	}

	std::optional<FKeptBackup> FManagerState::UseWord(const std::string& Key, const std::string& Under)
	{
		FParams Params = ParamsWithTestClock();
		Params.Push(Key);
		Params.Push(Under);
		const FQueryResult Found = Connect()->RunPrepared(FSql("DELETE FROM strata_manager.backup_word w USING strata_manager.backup b WHERE b.file = w.file AND w.key = $2 AND w.under = $3 AND b.under = w.under AND w.until >= ") + FSql(TimeNowSql) +
		                                                      FSql(" AND b.ready AND b.until >= ") + FSql(TimeNowSql) + FSql(" RETURNING b.file, b.name, b.size"),
		                                                  Params, "finding a backup");
		return PQntuples(Found.get()) > 0 ? std::optional(FKeptBackup{.File = PQgetvalue(Found.get(), 0, 0), .Name = PQgetvalue(Found.get(), 0, 1), .Size = NumberIn(*Found, 0, 2)}) : std::nullopt;
	}

	void FManagerState::HoldBackup(const std::string& File)
	{
		FParams Params = ParamsWithTestClock();
		Params.Push(File);
		Params.Push(std::to_string(std::chrono::seconds(BackupLasts).count()));
		try
		{
			(void)Connect()->RunPrepared(FSql("UPDATE strata_manager.backup SET until = ") + TimeFromNowSql("$3") + FSql(" WHERE file = $2"), Params, "keeping a backup that is being fetched");
		}
		catch (const std::exception& Problem)
		{ // untested: PostgreSQL away for a moment; the download goes on, and this is asked again a minute later
			std::cerr << "strata: a backup that is being fetched could not be kept for longer: " << Core::ForLog(Problem) << "\n";
		}
	}

	void FManagerState::TakeAlong(const std::string& Old, const std::string& New)
	{
		FParams Params;
		Params.Push(Old);
		Params.Push(New);
		(void)Connect()->RunPrepared("WITH Work AS (UPDATE strata_manager.work SET under = $2 WHERE under = $1) UPDATE strata_manager.backup SET under = $2 WHERE under = $1", Params, "keeping the work and the backups under the new master password");
	}

	std::optional<FKeptBackup> FManagerState::BackupOf(const std::string& File, const std::string& Under)
	{
		FParams Params = ParamsWithTestClock();
		Params.Push(File);
		Params.Push(Under);
		const FQueryResult Found = Connect()->RunPrepared(FSql("SELECT name, size FROM strata_manager.backup WHERE file = $2 AND under = $3 AND ready AND until >= ") + FSql(TimeNowSql), Params, "finding a backup");
		return PQntuples(Found.get()) > 0 ? std::optional(FKeptBackup{.File = File, .Name = PQgetvalue(Found.get(), 0, 0), .Size = NumberIn(*Found, 0, 1)}) : std::nullopt;
	}

	void FManagerState::ForgetOld()
	{
		const FConnection Connection = Connect();
		const FQueryResult Ended = Connection->RunPrepared(FSql("WITH Passes AS (DELETE FROM strata_manager.pass WHERE until < ") + FSql(TimeNowSql) + FSql("), Words AS (DELETE FROM strata_manager.backup_word WHERE until < ") + FSql(TimeNowSql) +
		                                                       FSql(") SELECT file FROM strata_manager.upload WHERE until < ") +
		                                                       FSql(TimeNowSql) + FSql(" UNION ALL SELECT file FROM strata_manager.backup WHERE until < ") + FSql(TimeNowSql),
		                                                   ParamsWithTestClock(), "finding what nobody came back for");
		for (int Row = 0; Row < PQntuples(Ended.get()); ++Row)
		{
			FParams Params = ParamsWithTestClock();
			Params.Push(PQgetvalue(Ended.get(), Row, 0));
			try
			{
				// review: the bytes go before the row is asked again whether it is over: one that another server renews or writes to between the two
				Files()->Remove(Params.Texts.back());
			}
			catch (const std::exception&) // untested: one still being read stays for now (Windows)
			{
				continue; // untested: as above
			}
			(void)Connection->RunPrepared(FSql("WITH Upload AS (DELETE FROM strata_manager.upload WHERE file = $2 AND until < ") + FSql(TimeNowSql) +
			                                  FSql(") DELETE FROM strata_manager.backup WHERE file = $2 AND until < ") + FSql(TimeNowSql),
			                              Params, "letting go of what nobody came back for");
		}
		if (!Impl->Options.Bucket.Address.empty()) // untested (never so): there is then no such folder, and nothing is found in it
		{
			return;
		}
		// A server that shares PostgreSQL's user and has another data_dir ends what this one kept, and finds no file of it (453).
		// review: nothing is kept for longer than a day but by a download that goes on: a week without a row is nobody's
		const auto Before = std::filesystem::file_time_type::clock::now() + std::chrono::minutes(Impl->MinutesAhead) - std::chrono::hours(24 * 7);
		for (const std::string& File : UntouchedSince(PassingFolder(Impl->Options) / "kept", Before))
		{
			FParams Params;
			Params.Push(File);
			if (PQntuples(Connection->RunPrepared("SELECT 1 FROM strata_manager.upload WHERE file = $1 UNION ALL SELECT 1 FROM strata_manager.backup WHERE file = $1", Params, "asking whether a file is still kept").get()) == 0)
			{
				Files()->Remove(File);
			}
		}
	}

} // namespace Strata::Databases
