// One connection to PostgreSQL through libpq: opened and made ready, it runs statements, each on the server at once, and
// says what went wrong. It alone holds libpq's own handle. A store's statements go through FStatements (PostgresStatements.h).
#pragma once

#include "storage/PostgresQuery.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace Strata::Core
{

	// How many connections to PostgreSQL this program holds open now, any database's: what the monitor hub is told.
	int64_t PostgresConnectionsOpen();

	class FPostgresConnection
	{
	public:
		// `bFirst`: the connection that opens the database; it creates what Strata itself needs.
		FPostgresConnection(const std::string& Settings, const std::string& Schema, bool bFirst);

		// One that looks at the server from outside any Strata: nothing is made ready in the database it is connected to, and
		// nothing there can stand in for PostgreSQL's own.
		explicit FPostgresConnection(const std::string& Settings);

		// Begins a transaction, and asks in the same message what changes the database had noted until then.
		void Begin();
		// What Begin() was told: the numbers of the transactions that changed a watched table, as one text.
		const std::string& ChangesNoted() const
		{
			return Noted;
		}
		// The transaction that is open can only be rolled back any more.
		bool IsTransactionLost() const
		{
			return PQtransactionStatus(Handle.get()) == PQTRANS_INERROR;
		}
		// Still connected, and in no transaction.
		bool IsIdle() const
		{
			return PQstatus(Handle.get()) == CONNECTION_OK && PQtransactionStatus(Handle.get()) == PQTRANS_IDLE;
		}

		// `Doing` says in an error what was being done.
		void RunStatement(const FSql& Sql, const char* Doing);
		// The same, but false when PostgreSQL answers with `SqlState` (as "55006", in use by others): the caller decides.
		bool RunStatementUnless(const FSql& Sql, std::string_view SqlState, const char* Doing);
		// Each distinct statement is prepared once on the server and then reused. With `bBinary` the
		// answer comes in binary form, which ValueAt() and IdAt() read as well as text, and faster.
		FQueryResult RunPrepared(const FSql& Sql, const FParams& Params, const char* Doing, bool bBinary = false);
		// One that may fail: whether it did is for the caller to see in the answer, or not to care about.
		FQueryResult TryStatement(const FSql& Sql)
		{
			return FQueryResult(PQexec(Handle.get(), std::string(Sql.Text()).c_str()));
		}
		// Sends a COPY ... FROM STDIN and the data it loads.
		void CopyIn(const FSql& Sql, const std::string& Data, const char* Doing);

		// A table's or column's name, quoted by libpq: names come from app definitions.
		FSql QuotedName(const std::string& Name) const;
		// A text as a value within a statement, for where a parameter cannot go.
		FSql QuotedText(const std::string& Text) const;

	private:
		void RefuseSchemasOthersMayWrite();
		void PrepareNotes();
		void PrepareNoted();
		const std::string& PreparedName(const FSql& Sql, const char* Doing);
		// Throws unless the statement went well.
		void Check(const FQueryResult& Result, const char* Doing) const;
		// What libpq says went wrong.
		std::string Message() const;

		static void NoteConnectionClosed();
		struct FCloseConnection
		{
			void operator()(PGconn* Open) const
			{
				PQfinish(Open);
				NoteConnectionClosed();
			}
		};
		std::unique_ptr<PGconn, FCloseConnection> Handle;
		FPreparedStatements Prepared;
		std::string Noted;
	};

} // namespace Strata::Core
