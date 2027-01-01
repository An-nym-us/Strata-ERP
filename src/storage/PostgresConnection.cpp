// A connection to PostgreSQL (PostgresConnection.h): how it is opened, how it runs statements, and its errors.
// Nothing here speaks the database protocol itself; every statement goes through libpq.

#include "storage/PostgresConnection.h"
#include "Strata/Sdk.h"
#include "basics/HeldMemory.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "storage/OwnFunctions.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresReach.h"
#include "storage/PostgresSql.h"
#include "storage/Store.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <libpq-fe.h>
#include <memory>
#include <postgres_ext.h>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace Strata::Core
{

	const char* FNoConnection::what() const noexcept
	{
		return FError::what();
	}

	bool IsNoConnection(const FError& Problem) noexcept
	{
		return dynamic_cast<const FNoConnection*>(&Problem) != nullptr || std::string_view(Problem.what()) == NoConnection;
	}

	FConnectionLost::FConnectionLost()
		: FFault(ConnectionLost)
	{
	}

	const char* FConnectionLost::what() const noexcept
	{
		return FFault::what();
	}

	bool IsConnectionLost(const FError& Problem) noexcept
	{
		return std::string_view(Problem.what()) == ConnectionLost;
	}

	namespace
	{
		std::atomic<int64_t> ConnectionsOpen{0}; // each libpq connection from its making to its PQfinish

		// Connects with `Settings` (key=value pairs or a postgresql:// address), in UTF-8 whatever PGCLIENTENCODING the
		// computer has: in some encodings a byte of a letter is a quote or a backslash.
		PGconn* OpenInUtf8(const std::string& Settings, ESilence Silence)
		{
			// A server that is gone without a word is found out, at the connect and while a connection waits for an answer,
			// unless `Settings` say otherwise (537): what they hold comes after these, and is taken instead. What was sent is to be
			// acknowledged within half a minute (tcp_user_timeout), and who waits for an answer asks after five seconds whether the
			// other computer is there. However long a statement takes, a busy database is not cut by this: its computer still
			// acknowledges. The long silence is the one PostgreSQL bears on the connection that holds the turn to change databases
			// (WhileHeld in src/databases/DatabasesTurn.cpp).
			// review: the rows of a COPY are sent while PostgreSQL stores them. Where it reads none of them for over half a minute, as
			// it waits for somebody else's lock, Linux takes that for silence too (tcp_user_timeout), though the computer
			// acknowledges: nothing is kept then, and a form sends its save again.
			const bool bLong = Silence == ESilence::Long; // untested: no test takes the power or the network from a computer
			// review: whether every form of settings that leads to another computer is encrypted and checked: a host list, a service, the environment
			const std::string Encryption = EncryptionToAdd(Settings);
			const std::string Waited = EnvironmentValue("PGCONNECT_TIMEOUT");
			const std::string Patience = Waited.empty() ? "30" : Waited; // libpq's own word for it; untested: it shows only with a server that is slow to let anybody in
			const std::array<const char*, 10> Keywords{{"connect_timeout", "tcp_user_timeout", "keepalives", "keepalives_idle", "keepalives_interval", "keepalives_count", "dbname", "client_encoding", Encryption.empty() ? nullptr : "sslmode", nullptr}};
			// untested: as above
			const std::array<const char*, 10> Values{{Patience.c_str(), bLong ? "60000" : "30000", "1", bLong ? "30" : "5", bLong ? "10" : "3", "3", Settings.c_str(), "UTF8", Encryption.c_str(), nullptr}};
			PGconn* Made = PQconnectdbParams(Keywords.data(), Values.data(), 1);
			PQsetErrorVerbosity(Made, PQERRORS_TERSE);                // the log gets what went wrong, and not the values of the row it went wrong with (476)
			ConnectionsOpen += static_cast<int64_t>(Made != nullptr); // one that failed is held, and finished, all the same
			return Made;
		}

		// The storage's own tables, which no model reaches.
		void PrepareTables(FPostgresConnection& Connection)
		{
			const auto Make = [&Connection](FSqlView Table)
			{ Connection.RunStatement(Table, "preparing the database"); };
			Make("CREATE TABLE IF NOT EXISTS strata_app (name text PRIMARY KEY)");
			// The database's own secrets (IStore::KeptSecret): made by whichever server asks first.
			Make("CREATE TABLE IF NOT EXISTS strata_secret (name text PRIMARY KEY, value text NOT NULL)");
			// By a name a column had, the column that holds its values (RenamedColumns.h).
			Make("CREATE TABLE IF NOT EXISTS strata_moved_column (table_name text, from_column text, to_column text, PRIMARY KEY (table_name, from_column, to_column))");
			// The build each app was set up with (IStore::LoadAppBuilds).
			Make("CREATE TABLE IF NOT EXISTS strata_app_build (name text PRIMARY KEY, build text NOT NULL)");
			// The servers that work with the database, in the order they came (IStore::JoinServers).
			Make("CREATE TABLE IF NOT EXISTS strata_server (number bigint PRIMARY KEY, mark text NOT NULL UNIQUE, last_beat timestamptz NOT NULL)");
			// The wrong passwords of the last quarter of an hour (IStore::CountWrongPasswords). Not logged: no copy of the database
			// needs them, and after a crash of PostgreSQL's they are forgotten.
			Make("CREATE UNLOGGED TABLE IF NOT EXISTS strata_wrong_password (key text PRIMARY KEY, wrong double precision NOT NULL, at double precision NOT NULL)");
			// The places that keep the fields' values (IStore::LoadFieldNotes).
			Make("CREATE TABLE IF NOT EXISTS strata_field_note (table_name text, column_name text, app text NOT NULL, model text NOT NULL, field text NOT NULL, label text NOT NULL, "
			     "kind text NOT NULL, detail text NOT NULL, gone boolean NOT NULL, PRIMARY KEY (table_name, column_name))");
			// Where the triggers of a watched table write (FPostgresSchema::EnsureWatched).
			Make("CREATE TABLE IF NOT EXISTS strata_change (transaction bigint PRIMARY KEY)");
		}
	} // namespace

	int64_t PostgresConnectionsOpen() noexcept
	{
		return ConnectionsOpen;
	}

	void FPostgresConnection::NoteConnectionClosed() noexcept
	{
		--ConnectionsOpen;
	}

	FPostgresConnection::FPostgresConnection(const std::string& Settings, ESilence Silence)
		: Handle(OpenInUtf8(Settings, Silence))
	{
		if (PQstatus(Handle.get()) != CONNECTION_OK)
		{ // libpq's words name the host, the port, the user and the database: the log has them, nobody it is told to (463)
			std::cerr << "strata database: could not connect: " << Message() << "\n";
			throw FNoConnection(NoConnection);
		}
		// The locks of a computer that went away without a word stand until PostgreSQL notices, by default after hours: told to look
		// sooner, it lets them go within seconds, and a save that is sent again finds them free.
		// untested: no test takes the power or the network from a computer
		RunStatement("SET client_min_messages TO warning; SET application_name TO 'strata'; SET search_path TO pg_catalog; SET tcp_keepalives_idle = 5; SET tcp_keepalives_interval = 3; SET tcp_keepalives_count = 3", "preparing the connection");
	}

	FPostgresConnection::FPostgresConnection(const std::string& Settings, const std::string& Schema, bool bFirst, bool bReads)
		: FPostgresConnection(Settings, ESilence::Short)
	{
		bOnlyReads = bReads;
		RunStatement("RESET search_path", "preparing the connection");
		if (Schema.size() > 63 - std::string_view("strata:").size())
		{ // PostgreSQL cuts longer names short without a word, and two databases of Strata would then share one schema
			throw FError("the name of a database has " + std::to_string(63 - std::string_view("strata:").size()) + " bytes at the most");
		}
		// The schema also names the connection in pg_stat_activity: whoever looks after the server sees whose it is.
		// untested (always so): one without a schema of its own would only be named "strata:"
		if (!Schema.empty())
		{
			RunStatement("SET application_name TO " + QuotedName("strata:" + Schema), "selecting the schema");
		}
		if (bOnlyReads)
		{
			RunStatement("SET application_name TO " + QuotedName("strata-read:" + Schema), "preparing the connection");
		}
		if (bFirst)
		{
			// Servers that open one database at once prepare it in turn: two that replace one function at the same moment fail
			// ("tuple concurrently updated"), as do two that make one schema or table. A lock of the transaction, which holds
			// through a PgBouncer in transaction mode, for this schema alone; no time limit of the database cuts the wait short.
			RunStatement("BEGIN", "preparing the database");
			LiftTimeLimits();
			FParams Key;
			Key.Add(FVal::OfStr("strata: preparing the schema " + Schema));
			RunPrepared("SELECT pg_catalog.pg_advisory_xact_lock(pg_catalog.hashtextextended($1::text, 0))", Key, "waiting for another server to prepare its database");
		}
		if (!Schema.empty())
		{
			if (bFirst)
			{
				RunStatement("CREATE SCHEMA IF NOT EXISTS " + QuotedName(Schema), "creating the schema");
			}
			RunStatement("SET search_path TO " + QuotedName(Schema), "selecting the schema");
		}
		RefuseSchemasOthersMayWrite();
		if (bFirst)
		{
			PrepareTables(*this);
			PrepareFunctions();
			RunStatement("COMMIT", "preparing the database");
		}
		PrepareNoted();
	}

	// Statements name tables and functions without a schema, and PostgreSQL looks for them along the search path: where
	// anybody may create one, anybody could put a function there that is taken before PostgreSQL's own (CVE-2018-1058;
	// "public" on PostgreSQL 14 and older). Strata's own schemas are written by Strata alone; any other is refused.
	// review: only what everybody may do is asked, not what another named role may, nor who owns the schema: is it enough on a shared server
	void FPostgresConnection::RefuseSchemasOthersMayWrite()
	{
		const FQueryResult Open = RunPrepared("SELECT s FROM unnest(current_schemas(false)) AS s WHERE has_schema_privilege('public', s, 'CREATE')", FParams(), "checking who may write into the schema");
		if (PQntuples(Open.get()) > 0)
		{
			throw FError("anybody may create tables and functions in the schema \"" + std::string(PQgetvalue(Open.get(), 0, 0)) + "\", where Strata's statements look: give Strata a schema of its own, or take that right away (REVOKE CREATE ON SCHEMA ... FROM PUBLIC)");
		}
	}

	void FPostgresConnection::PrepareFunctions()
	{
		for (const FOwnFunction& One : OwnFunctions)
		{
			RunStatement("CREATE OR REPLACE FUNCTION " + One.Name + "() RETURNS trigger LANGUAGE plpgsql SET search_path FROM CURRENT AS $$ " + One.Body + " $$", "preparing the database");
		}
	}

	void FPostgresConnection::PrepareNoted()
	{
		RunStatement("PREPARE strata_noted AS SELECT transaction FROM strata_change ORDER BY transaction", "preparing the connection");
	}

	// What was noted is asked in the same message, so it takes no journey of its own. Every statement sees what was committed
	// before it, whatever the database is set to: one that waited for a lock goes by what the one waited for left, and with
	// what stood when the transaction began, two servers could each take themselves for the Dom (IStore::HoldFirstPlace).
	void FPostgresConnection::Begin()
	{
		const FQueryResult Result = bOnlyReads ? TryStatement("BEGIN ISOLATION LEVEL READ COMMITTED READ ONLY; EXECUTE strata_noted")
		                                       : TryStatement("BEGIN ISOLATION LEVEL READ COMMITTED; EXECUTE strata_noted");
		Check(Result.get(), "starting a transaction");
		Noted.clear();
		for (int Row = 0; Row < PQntuples(Result.get()); ++Row)
		{
			Noted += std::string(PQgetvalue(Result.get(), Row, 0)) + " ";
		}
	}

	// Those this PostgreSQL does not know (transaction_timeout is new in 17) are not in pg_settings.
	void FPostgresConnection::LiftTimeLimits()
	{
		RunPrepared("SELECT pg_catalog.set_config(name, '0', true) FROM pg_catalog.pg_settings WHERE name IN "
		            "('lock_timeout', 'statement_timeout', 'idle_in_transaction_session_timeout', 'transaction_timeout')",
		            FParams{}, "lifting the time limits");
	}

	void FPostgresConnection::Savepoint(const std::string& Name)
	{
		if (IsTransactionLost()) // it can only be rolled back any more, which is said at once
		{
			RunStatement("SAVEPOINT " + QuotedName(Name), "setting a savepoint");
		}
		Savepoints.Add(Name);
	}

	void FPostgresConnection::RollbackTo(const std::string& Name)
	{
		if (!Savepoints.GoBackTo(Name))
		{
			RunStatement("ROLLBACK TO SAVEPOINT " + QuotedName(Name), "going back to a savepoint");
		}
	}

	void FPostgresConnection::Release(const std::string& Name)
	{
		if (IsTransactionLost()) // a step that hid a refused statement does not end as if all were well
		{
			RunStatement("RELEASE SAVEPOINT " + QuotedName(Name), "ending a savepoint");
		}
		Savepoints.End(Name);
	}

	// speed: a journey of its own; libpq's pipeline mode could send them together with the statement they go in front of
	void FPostgresConnection::TellSavepoints()
	{
		const auto [Ended, Set] = Savepoints.Take();
		FSql Told(Ended ? "RELEASE SAVEPOINT " + QuotedName(*Ended) + "; " : FSql(""));
		for (const std::string& Name : Set)
		{
			Told += "SAVEPOINT " + QuotedName(Name) + "; ";
		}
		RunStatement(Told, "setting a savepoint");
	}

	void FPostgresConnection::RunStatement(FSqlView Sql, const char* Doing)
	{
		Check(TryStatement(Sql).get(), Doing);
	}

	bool FPostgresConnection::RunStatementUnless(FSqlView Sql, std::string_view SqlState, const char* Doing)
	{
		const FQueryResult Done = TryStatement(Sql);
		const char* const Said = Done ? PQresultErrorField(Done.get(), PG_DIAG_SQLSTATE) : nullptr;
		if ((Said != nullptr) && Said == SqlState)
		{
			return false;
		}
		Check(Done.get(), Doing);
		return true;
	}

	FQueryResult FPostgresConnection::RunPrepared(FSqlView Sql, const FParams& Params, const char* Doing, bool bBinary)
	{
		Params.RequireFewEnough();
		SendSavepoints();
		FQueryResult Result;
		if (Params.bPlanEachTime) // untested (always so): the same answer, only slower or faster
		{
			Result = CountedResult(PQexecParams(Handle.get(), std::string(Sql.Text()).c_str(), Params.Count(), nullptr, Params.Pointers().data(), Params.Length.data(), Params.Format.data(), static_cast<int>(bBinary)));
			Check(Result.get(), Doing);
			return Result;
		}
		const std::string& Name = PreparedName(Sql, Doing);
		Result = CountedResult(PQexecPrepared(Handle.get(), Name.c_str(), Params.Count(), Params.Pointers().data(), Params.Length.data(), Params.Format.data(), static_cast<int>(bBinary)));
		Check(Result.get(), Doing);
		return Result;
	}

	void FPostgresConnection::RunInPieces(FSqlView Sql, const FParams& Params, const char* Doing, const std::function<void(const PGresult*)>& Take, const FPieces& Pieces)
	{
		Params.RequireFewEnough();
		SendSavepoints();
		const bool bSent = Params.bPlanEachTime // untested (always so): the same answer, only slower or faster
		                       ? PQsendQueryParams(Handle.get(), std::string(Sql.Text()).c_str(), Params.Count(), nullptr, Params.Pointers().data(), Params.Length.data(), Params.Format.data(), static_cast<int>(Pieces.bBinary)) == 1
		                       : PQsendQueryPrepared(Handle.get(), PreparedName(Sql, Doing).c_str(), Params.Count(), Params.Pointers().data(), Params.Length.data(), Params.Format.data(), static_cast<int>(Pieces.bBinary)) == 1;
		if (bSent) // untested (always so): only when the connection breaks
		{
#ifdef LIBPQ_HAS_CHUNK_MODE
			PQsetChunkedRowsMode(Handle.get(), Pieces.Rows); // untested: the same lines, however many come at a time
#else
			PQsetSingleRowMode(Handle.get());
#endif
		}
		std::exception_ptr Stopped;
		FQueryResult Last;
		while (FQueryResult Piece = CountedResult(PQgetResult(Handle.get())))
		{
			const ExecStatusType Status = PQresultStatus(Piece.get());
#ifdef LIBPQ_HAS_CHUNK_MODE
			const bool bPiece = Status == PGRES_SINGLE_TUPLE || Status == PGRES_TUPLES_CHUNK;
#else
			const bool bPiece = Status == PGRES_SINGLE_TUPLE;
#endif
			if (!bPiece)
			{
				Last = std::move(Piece); // the end of the answer, or why there is none
				continue;
			}
			try
			{
				if (!Stopped)
				{
					FHeldMemory::Check();
					Take(Piece.get());
				}
			}
			catch (...)
			{
				Stopped = std::current_exception();
			}
		}
		if (Stopped)
		{
			std::rethrow_exception(Stopped);
		}
		Check(Last.get(), Doing);
	}

	void FPostgresConnection::ForgetPrepared()
	{
		RunStatement("DEALLOCATE ALL", "forgetting the statements prepared");
		Prepared.Clear();
		PrepareNoted();
	}

	// The name the server knows a statement by, which it is given here the first time.
	const std::string& FPostgresConnection::PreparedName(FSqlView Sql, const char* Doing)
	{
		const std::string Text(Sql.Text());
		if (const std::string* const Name = Prepared.Find(Text))
		{
			return *Name;
		}
		if (Prepared.IsFull()) // untested (never so): the server would only keep more and more of them in its memory
		{
			ForgetPrepared(); // untested: as above
		}
		// Noted first: were memory for that refused afterwards, the server would know a name that is given to the next one again.
		const std::string& Name = Prepared.Add(Text);
		const FQueryResult Made(PQprepare(Handle.get(), Name.c_str(), Text.c_str(), 0, nullptr));
		if (PQresultStatus(Made.get()) != PGRES_COMMAND_OK)
		{
			Prepared.Forget(Text);
		}
		Check(Made.get(), Doing);
		return Name;
	}

	void FPostgresConnection::CopyIn(FSqlView Sql, const std::string& Data, const char* Doing)
	{
		const FQueryResult Ready = TryStatement(Sql);
		if (PQresultStatus(Ready.get()) != PGRES_COPY_IN)
		{
			Check(Ready.get(), Doing);
		}
		constexpr size_t Piece = size_t{1} << 20U;
		const TListView<const char> Bytes = Detail::ListOf(Data.data(), Data.size());
		bool bSent = true;
		for (size_t At = 0; bSent && At < Bytes.size(); At += Piece)
		{
			const TListView<const char> Left = Bytes.subspan(At);
			bSent = PQputCopyData(Handle.get(), Left.data(), NumberAs<int>(std::min(Piece, Left.size()))) == 1;
		}
		bSent = PQputCopyEnd(Handle.get(), nullptr) == 1 && bSent; // untested: only when the connection breaks
		const FQueryResult Done(PQgetResult(Handle.get()));
		const FQueryResult Nothing(PQgetResult(Handle.get())); // the end of the answer: the connection is free again
		Check(bSent ? Done.get() : nullptr, Doing);            // untested (always so): only when the connection breaks, which its answer says as well
	}

	// review: whether a connection that broke is always found here. libpq gives no code where no answer came, and PostgreSQL one of
	// the class 57P0 as it ends a connection: it stops, it crashed, somebody ended it.
	bool FPostgresConnection::IsBroken(const char* SqlState) const noexcept
	{
		// untested (without): a connection that breaks shows more than one of them at once
		return SqlState == nullptr || PQstatus(Handle.get()) == CONNECTION_BAD || std::string_view(SqlState).starts_with("57P0");
	}

	void FPostgresConnection::Check(const PGresult* Result, const char* Doing) const
	{
		const ExecStatusType Status = (Result != nullptr) ? PQresultStatus(Result) : PGRES_FATAL_ERROR;
		if (Status == PGRES_COMMAND_OK || Status == PGRES_TUPLES_OK)
		{
			return;
		}
		std::cerr << "strata database: while " << Doing << ": " << Message() << "\n";
		const char* const SqlState = (Result != nullptr) ? PQresultErrorField(Result, PG_DIAG_SQLSTATE) : nullptr;
		if (IsBroken(SqlState))
		{
			throw FConnectionLost();
		}
		if (RefusalWords(SqlState).empty())
		{
			throw FFault(std::string("the database could not carry out ") + Doing);
		}
		const char* const Rule = PQresultErrorField(Result, PG_DIAG_CONSTRAINT_NAME);
		throw FStoreRefusal(SqlState, (Rule != nullptr) ? Rule : "");
	}

	std::string FPostgresConnection::SealedPassword(const std::string& User, const std::string& Password)
	{
		const std::unique_ptr<char, decltype(&PQfreemem)> Sealed(PQencryptPasswordConn(Handle.get(), Password.c_str(), User.c_str(), nullptr), &PQfreemem);
		if (!Sealed)
		{                                                                                    // untested: PostgreSQL away at that moment
			std::cerr << "strata database: while sealing a password: " << Message() << "\n"; // untested: as above
			throw FFault("a password could not be sealed for the database");                 // untested: as above
		}
		return Sealed.get();
	}

	std::function<void()> FPostgresConnection::Stopper() const
	{
		const std::shared_ptr<PGcancel> Cancel(PQgetCancel(Handle.get()), [](PGcancel* Made) noexcept
		{ PQfreeCancel(Made); });
		return [Cancel]() noexcept
		{
			std::array<char, 256> Why{};
			std::ignore = PQcancel(Cancel.get(), Why.data(), NumberCutTo<int>(Why.size())); // untested (never so): a stop that did not arrive leaves the statement to end by itself
		};
	}

	std::string FPostgresConnection::Message() const
	{
		return Handle ? PlainText(PQerrorMessage(Handle.get()), EReader::Log) : "out of memory";
	}

	FSql FPostgresConnection::QuotedName(const std::string& Name) const
	{
		return FSql::Name(Handle.get(), Name);
	}

	FSql FPostgresConnection::QuotedText(const std::string& Text) const
	{
		return FSql::Quoted(Handle.get(), Text);
	}

} // namespace Strata::Core
