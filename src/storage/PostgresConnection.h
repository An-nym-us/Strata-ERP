// One connection to PostgreSQL through libpq: opened and made ready, it runs statements, each on the server at once, and
// says what went wrong. It alone holds libpq's own handle. A store's statements go through FStatements (PostgresStatements.h).
#pragma once

#include "storage/PostgresQuery.h"
#include "storage/PostgresSavepoints.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace Strata::Core
{

	// PostgreSQL could not be reached; what libpq said is in the log alone. Answered as the server being unable to, not as
	// a wrong request.
	struct FNoConnection : FError
	{
		FNoConnection() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	// How many connections to PostgreSQL this program holds open now, any database's: what the monitor hub is told.
	int64_t PostgresConnectionsOpen() noexcept;

	class FPostgresConnection
	{
	public:
		// `bFirst`: the connection that opens the database; it creates what Strata itself needs. `bReads`: one to a database that
		// is only read from; it refuses every change, whatever PostgreSQL would let it do there, waits no longer than a second for
		// what others hold, and is done with once an answer took too long (GiveUpReadingAfter): the main one can be asked instead.
		FPostgresConnection(const std::string& Settings, const std::string& Schema, bool bFirst, bool bReads = false);

		// One that looks at the server from outside any Strata: nothing is made ready in the database it is connected to, and
		// nothing there can stand in for PostgreSQL's own.
		explicit FPostgresConnection(const std::string& Settings, bool bReads = false);
		FPostgresConnection(const FPostgresConnection&) = delete;
		FPostgresConnection& operator=(const FPostgresConnection&) = delete;
		FPostgresConnection(FPostgresConnection&&) = delete;
		FPostgresConnection& operator=(FPostgresConnection&&) = delete;
		~FPostgresConnection() = default;

		// Begins a transaction, and asks in the same message what changes the database had noted until then.
		void Begin();
		// What Begin() was told: the numbers of the transactions that changed a watched table, as one text.
		[[nodiscard]] const std::string& ChangesNoted() const noexcept
		{
			return Noted;
		}
		// The same asked now, within the transaction.
		std::string ChangesNotedNow();
		// The transaction that is open can only be rolled back any more.
		[[nodiscard]] bool IsTransactionLost() const noexcept
		{
			return PQtransactionStatus(Handle.get()) == PQTRANS_INERROR;
		}
		// Still connected, and in no transaction.
		[[nodiscard]] bool IsIdle() const noexcept
		{
			return PQstatus(Handle.get()) == CONNECTION_OK && PQtransactionStatus(Handle.get()) == PQTRANS_IDLE; // one that was silent for too long still has an answer coming
		}

		// Until the transaction that is open ends, no time limit set for the server, the database or the user ends it, a
		// statement of it or one of its waits (IStore::LiftTimeLimits).
		void LiftTimeLimits();

		// `Doing` says in an error what was being done.
		void RunStatement(FSqlView Sql, const char* Doing);
		// The same, but false when PostgreSQL answers with `SqlState` (as "55006", in use by others): the caller decides.
		bool RunStatementUnless(FSqlView Sql, std::string_view SqlState, const char* Doing);
		// Each distinct statement is prepared once on the server and then reused. With `bBinary` the
		// answer comes in binary form, which ValueAt() and IdAt() read as well as text, and faster.
		FQueryResult RunPrepared(FSqlView Sql, const FParams& Params, const char* Doing, bool bBinary = false);
		// Every statement is prepared anew from here on: one that answered in a column's former type is refused by the server.
		void ForgetPrepared();
		// Something that stops the statement under way on this connection when called, from any thread, also once the
		// connection is gone; what was asked then fails.
		[[nodiscard]] std::function<void()> Stopper() const;
		// The same for an answer that may be long: `Take` is given its rows a piece at a time, and may throw to say it wants no
		// more of them, as does the memory the work may hold (FHeldMemory::Check). The rest is then passed over as it comes, so
		// the transaction goes on.
		// speed: PostgreSQL still sends that rest, until the time a request has is over; stopping it would end the transaction.
		void RunInPieces(FSqlView Sql, const FParams& Params, const char* Doing, const std::function<void(const PGresult*)>& Take, const FPieces& Pieces = {});
		// One that may fail: whether it did is for the caller to see in the answer, or not to care about.
		FQueryResult TryStatement(FSqlView Sql)
		{
			SendSavepoints();
			return WholeAnswer(PQsendQuery(Handle.get(), std::string(Sql.Text()).c_str()));
		}
		// Savepoints inside the transaction that is open. PostgreSQL hears of one with the first statement after it.
		void Savepoint(const std::string& Name);
		void RollbackTo(const std::string& Name);
		void Release(const std::string& Name);
		// The transaction ends, and every savepoint with it.
		void ForgetSavepoints() noexcept
		{
			Savepoints.Forget();
		}
		// Sends a COPY ... FROM STDIN and the data it loads.
		void CopyIn(FSqlView Sql, const std::string& Data, const char* Doing);

		// A table's or column's name, quoted by libpq: names come from app definitions.
		[[nodiscard]] FSql QuotedName(const std::string& Name) const;
		// A text as a value within a statement, for where a parameter cannot go.
		[[nodiscard]] FSql QuotedText(const std::string& Text) const;
		// A password as PostgreSQL keeps it, sealed here by libpq as the server wants it: the statement that sets it, which
		// PostgreSQL may write into its log, does not hold the password itself.
		std::string SealedPassword(const std::string& User, const std::string& Password);

	private:
		void RefuseSchemasOthersMayWrite();
		void PrepareFunctions();
		void PrepareNoted();
		// Before anything else is sent.
		void SendSavepoints()
		{
			if (!Savepoints.IsEmpty())
			{
				TellSavepoints();
			}
		}
		void TellSavepoints();
		// The next part of the answer to what was sent; null after the last, and from one that was silent for too long.
		FQueryResult NextAnswer();
		// The last part, once all of them came: what libpq's PQexec gives. Null when it did not come, or nothing was sent (`Sent` 0).
		FQueryResult WholeAnswer(int Sent);
		// Sends a statement and its values; 1 when it went out.
		int SendWithParams(FSqlView Sql, const FParams& Params, const char* Doing, bool bBinary);
		const std::string& PreparedName(FSqlView Sql, const char* Doing);
		// Throws unless the statement went well.
		void Check(const PGresult* Result, const char* Doing) const;
		// What libpq says went wrong, on one line, for the log.
		[[nodiscard]] std::string Message() const;

		static void NoteConnectionClosed() noexcept;
		struct FCloseConnection
		{
			void operator()(PGconn* Open) const noexcept
			{
				PQfinish(Open);
				NoteConnectionClosed();
			}
		};
		std::unique_ptr<PGconn, FCloseConnection> Handle;
		const bool bOnlyReads;
		bool bTooSilent = false; // an answer took too long: nothing is asked or waited for here any more
		FPreparedStatements Prepared{};
		std::string Noted{};
		FWaitingSavepoints Savepoints{};
	};

} // namespace Strata::Core
