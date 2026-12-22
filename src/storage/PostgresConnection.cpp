// A connection to PostgreSQL (PostgresConnection.h): how it is opened, how it runs statements, and its errors.
// Nothing here speaks the database protocol itself; every statement goes through libpq.

#include "storage/PostgresConnection.h"

#include <algorithm>
#include <atomic>
#include <iostream>

namespace Strata::Core
{

	namespace
	{
		std::atomic<int64_t> ConnectionsOpen{0}; // each libpq connection from its making to its PQfinish

		// Connects with `Settings` (key=value pairs or a postgresql:// address), in UTF-8 whatever PGCLIENTENCODING the
		// computer has: in some encodings a byte of a letter is a quote or a backslash.
		PGconn* OpenInUtf8(const std::string& Settings)
		{
			const char* const Keywords[] = {"dbname", "client_encoding", nullptr};
			const char* const Values[] = {Settings.c_str(), "UTF8", nullptr};
			PGconn* Made = PQconnectdbParams(Keywords, Values, 1);
			ConnectionsOpen += Made != nullptr; // one that failed is held, and finished, all the same
			return Made;
		}
	} // namespace

	int64_t PostgresConnectionsOpen()
	{
		return ConnectionsOpen;
	}

	void FPostgresConnection::NoteConnectionClosed()
	{
		--ConnectionsOpen;
	}

	FPostgresConnection::FPostgresConnection(const std::string& Settings)
		: Handle(OpenInUtf8(Settings))
	{
		if (PQstatus(Handle.get()) != CONNECTION_OK)
		{
			throw FError("could not connect to PostgreSQL: " + Message());
		}
		RunStatement("SET client_min_messages TO warning; SET application_name TO 'strata'; SET search_path TO pg_catalog", "preparing the connection");
	}

	FPostgresConnection::FPostgresConnection(const std::string& Settings, const std::string& Schema, bool bFirst)
		: FPostgresConnection(Settings)
	{
		RunStatement("RESET search_path", "preparing the connection");
		if (Schema.size() > 63 - std::string_view("strata:").size())
		{ // PostgreSQL cuts longer names short without a word, and two databases of Strata would then share one schema
			throw FError("the name of a database has " + std::to_string(63 - std::string_view("strata:").size()) + " bytes at the most");
		}
		if (!Schema.empty())
		{
			if (bFirst)
			{
				RunStatement("CREATE SCHEMA IF NOT EXISTS " + QuotedName(Schema), "creating the schema");
			}
			// The schema also names the connection in pg_stat_activity: whoever looks after the server sees whose it is.
			RunStatement("SET search_path TO " + QuotedName(Schema) + "; SET application_name TO " + QuotedName("strata:" + Schema), "selecting the schema");
		}
		RefuseSchemasOthersMayWrite();
		if (bFirst)
		{
			RunStatement("CREATE TABLE IF NOT EXISTS strata_app (name text PRIMARY KEY)", "preparing the database");
			// The database's own secrets (IStore::KeptSecret): made by whichever server asks first.
			RunStatement("CREATE TABLE IF NOT EXISTS strata_secret (name text PRIMARY KEY, value text NOT NULL)", "preparing the database");
			// The columns a change of apps that was made lasting gave new names, while their old ones are still there (FMovedColumn).
			RunStatement("CREATE TABLE IF NOT EXISTS strata_moved_column (table_name text, from_column text, to_column text, PRIMARY KEY (table_name, from_column, to_column))", "preparing the database");
			PrepareNotes();
		}
		PrepareNoted();
	}

	// Statements name tables and functions without a schema, and PostgreSQL looks for them along the search path: where
	// anybody may create one, anybody could put a function there that is taken before PostgreSQL's own (CVE-2018-1058;
	// "public" on PostgreSQL 14 and older). Strata's own schemas are written by Strata alone; any other is refused.
	void FPostgresConnection::RefuseSchemasOthersMayWrite()
	{
		const FQueryResult Open = RunPrepared("SELECT s FROM unnest(current_schemas(false)) AS s WHERE has_schema_privilege('public', s, 'CREATE')", FParams(), "checking who may write into the schema");
		if (PQntuples(Open.get()) > 0)
		{
			throw FError("anybody may create tables and functions in the schema \"" + std::string(PQgetvalue(Open.get(), 0, 0)) + "\", where Strata's statements look: give Strata a schema of its own, or take that right away (REVOKE CREATE ON SCHEMA ... FROM PUBLIC)");
		}
	}

	// Where the triggers of a watched table write (FPostgresSchema::EnsureWatched).
	void FPostgresConnection::PrepareNotes()
	{
		RunStatement("CREATE TABLE IF NOT EXISTS strata_change (transaction bigint PRIMARY KEY)", "preparing the database");
		RunStatement("CREATE OR REPLACE FUNCTION strata_note_change() RETURNS trigger LANGUAGE plpgsql SET search_path FROM CURRENT AS $$ BEGIN "
		             "INSERT INTO strata_change VALUES (pg_current_xact_id()::text::bigint) ON CONFLICT DO NOTHING; "
		             "DELETE FROM strata_change WHERE transaction IN (SELECT transaction FROM strata_change WHERE transaction <> pg_current_xact_id()::text::bigint FOR UPDATE SKIP LOCKED); "
		             "RETURN NULL; END $$",
		             "preparing the database");
	}

	void FPostgresConnection::PrepareNoted()
	{
		RunStatement("PREPARE strata_noted AS SELECT transaction FROM strata_change ORDER BY transaction", "preparing the connection");
	}

	// What was noted is asked in the same message, so it takes no journey of its own.
	void FPostgresConnection::Begin()
	{
		const FQueryResult Result = TryStatement("BEGIN; EXECUTE strata_noted");
		Check(Result, "starting a transaction");
		Noted.clear();
		for (int Row = 0; Row < PQntuples(Result.get()); ++Row)
		{
			Noted += std::string(PQgetvalue(Result.get(), Row, 0)) + " ";
		}
	}

	void FPostgresConnection::RunStatement(const FSql& Sql, const char* Doing)
	{
		Check(TryStatement(Sql), Doing);
	}

	bool FPostgresConnection::RunStatementUnless(const FSql& Sql, std::string_view SqlState, const char* Doing)
	{
		const FQueryResult Done = TryStatement(Sql);
		const char* const Said = Done ? PQresultErrorField(Done.get(), PG_DIAG_SQLSTATE) : nullptr;
		if (Said && Said == SqlState)
		{
			return false;
		}
		Check(Done, Doing);
		return true;
	}

	FQueryResult FPostgresConnection::RunPrepared(const FSql& Sql, const FParams& Params, const char* Doing, bool bBinary)
	{
		if (Params.bPlanEachTime) // untested (always so): the same answer, only slower or faster
		{
			FQueryResult Result(PQexecParams(Handle.get(), std::string(Sql.Text()).c_str(), Params.Count(), nullptr, Params.Pointer.data(), Params.Length.data(), Params.Format.data(), bBinary));
			Check(Result, Doing);
			return Result;
		}
		const std::string& Name = PreparedName(Sql, Doing);
		FQueryResult Result(PQexecPrepared(Handle.get(), Name.c_str(), Params.Count(), Params.Pointer.data(), Params.Length.data(), Params.Format.data(), bBinary));
		Check(Result, Doing);
		return Result;
	}

	// The name the server knows a statement by, which it is given here the first time.
	const std::string& FPostgresConnection::PreparedName(const FSql& Sql, const char* Doing)
	{
		if (const std::string* Name = Prepared.Find(std::string(Sql.Text())))
		{
			return *Name;
		}
		if (Prepared.IsFull()) // untested (never so): the server would only keep more and more of them in its memory
		{
			RunStatement("DEALLOCATE ALL", Doing);
			Prepared.Clear();
			PrepareNoted();
		}
		const FQueryResult Made(PQprepare(Handle.get(), Prepared.NextName().c_str(), std::string(Sql.Text()).c_str(), 0, nullptr));
		Check(Made, Doing);
		return Prepared.Add(std::string(Sql.Text()));
	}

	void FPostgresConnection::CopyIn(const FSql& Sql, const std::string& Data, const char* Doing)
	{
		const FQueryResult Ready = TryStatement(Sql);
		if (PQresultStatus(Ready.get()) != PGRES_COPY_IN)
		{
			Check(Ready, Doing);
		}
		constexpr size_t Piece = size_t(1) << 20;
		bool bSent = true;
		for (size_t At = 0; bSent && At < Data.size(); At += Piece)
		{
			bSent = PQputCopyData(Handle.get(), Data.data() + At, static_cast<int>(std::min(Piece, Data.size() - At))) == 1;
		}
		bSent = PQputCopyEnd(Handle.get(), nullptr) == 1 && bSent; // untested: only when the connection breaks
		const FQueryResult Done(PQgetResult(Handle.get()));
		const FQueryResult Nothing(PQgetResult(Handle.get())); // the end of the answer: the connection is free again
		if (!bSent)                                            // untested (never so): only when the connection breaks
		{
			throw FError(std::string("database error while ") + Doing + ": " + Message()); // untested: the connection broke
		}
		Check(Done, Doing);
	}

	void FPostgresConnection::Check(const FQueryResult& Result, const char* Doing) const
	{
		const ExecStatusType Status = Result ? PQresultStatus(Result.get()) : PGRES_FATAL_ERROR;
		if (Status == PGRES_COMMAND_OK || Status == PGRES_TUPLES_OK)
		{
			return;
		}
		std::cerr << "strata database: while " << Doing << ": " << Message() << "\n"; // untested: the log is for people to read
		const char* const SqlState = Result ? PQresultErrorField(Result.get(), PG_DIAG_SQLSTATE) : nullptr;
		if (!SqlState || RefusalWords(SqlState).empty())
		{
			throw FFault(std::string("the database could not carry out ") + Doing);
		}
		const char* const Rule = PQresultErrorField(Result.get(), PG_DIAG_CONSTRAINT_NAME);
		throw FStoreRefusal(SqlState, Rule ? Rule : "");
	}

	std::string FPostgresConnection::Message() const
	{
		std::string Message = Handle ? PQerrorMessage(Handle.get()) : "out of memory";
		while (!Message.empty() && (Message.back() == '\n' || Message.back() == '\r'))
		{
			Message.pop_back();
		}
		return Message;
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
