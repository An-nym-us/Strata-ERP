// One connection to PostgreSQL through libpq: opened and made ready, it runs statements, each on the server at once, and
// says what went wrong. It alone holds libpq's own handle. A store's statements go through FStatements (PostgresStatements.h).
#pragma once

#include "storage/PostgresQuery.h"
#include "storage/PostgresSavepoints.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <initializer_list>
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
	// What is said where a connection could not be made.
	inline constexpr const char* NoConnection = "could not connect to PostgreSQL: the server's log says why";
	// Whether it is that PostgreSQL could not be reached. An error that comes through a method of a model has its words left and no
	// longer its type.
	bool IsNoConnection(const FError& Problem) noexcept;

	// What is said where a connection broke while it was in use.
	inline constexpr const char* ConnectionLost = "the connection to the database was lost: whether this was done is not known";
	// A connection broke while it was in use, maybe with a COMMIT that was carried out; what libpq said is in the log alone. Not
	// answered as FNoConnection is, after which nothing was done: a program that asked again would do it twice.
	struct FConnectionLost : FFault
	{
		FConnectionLost();
		[[nodiscard]] const char* what() const noexcept override;
	};
	// Whether it is that: by its words, which are always the same and are left where the type is not (IsNoConnection).
	bool IsConnectionLost(const FError& Problem) noexcept;

	// How long the computer PostgreSQL runs on may be silent before a connection to it is taken for broken. `Short` is for what
	// people wait for; `Long` for what makes, copies, restores and removes whole databases, which a short silence is not to end.
	enum class ESilence : uint8_t
	{
		Short,
		Long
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
		explicit FPostgresConnection(const std::string& Settings, ESilence Silence = ESilence::Long, bool bReads = false);
		FPostgresConnection(const FPostgresConnection&) = delete;
		FPostgresConnection& operator=(const FPostgresConnection&) = delete;
		FPostgresConnection(FPostgresConnection&&) = delete;
		FPostgresConnection& operator=(FPostgresConnection&&) = delete;
		~FPostgresConnection() = default;

		// Begins a transaction that nobody changes the classes under, and asks in the same message what changes the database had
		// noted until then and which classes it is worked with.
		void Begin();
		// Begins one that is told neither and holds nobody off who would change the classes.
		void BeginBeside();
		// As IStore has it: the first lock of the transaction is the one that Begin() shares, taken alone.
		bool BeginWithClassesAlone(std::chrono::milliseconds AtMost);
		// The transaction that is open has the classes to itself: its time limits are set, and nothing lifts them.
		[[nodiscard]] bool HasClassesAlone() const noexcept
		{
			return bClassesAlone;
		}
		[[nodiscard]] int64_t ClassesNumber() const noexcept
		{
			return Classes;
		}
		// What Begin() was told: the numbers of the transactions that changed a watched table, as one text.
		[[nodiscard]] const std::string& ChangesNoted() const noexcept
		{
			return Noted;
		}
		// The transaction that is open can only be rolled back any more.
		[[nodiscard]] bool IsTransactionLost() const noexcept
		{
			return PQtransactionStatus(Handle.get()) == PQTRANS_INERROR;
		}
		// Still connected, in no transaction, and nothing was stopped on it: a stop that comes late would meet the next statement. One that
		// was silent for too long still has an answer coming.
		[[nodiscard]] bool IsIdle() const noexcept
		{
			return !bStopped && PQstatus(Handle.get()) == CONNECTION_OK && PQtransactionStatus(Handle.get()) == PQTRANS_IDLE;
		}

		// Until the transaction that is open ends, no time limit set for the server, the database or the user ends it, a
		// statement of it or one of its waits (IStore::LiftTimeLimits). Nothing happens in one that has the classes alone, for which
		// everybody waits.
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
		// The transaction ends, and with it every savepoint and what it had to itself.
		void NoteTransactionEnds() noexcept
		{
			Savepoints.Forget();
			bClassesAlone = false;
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
		void PrepareTables(); // those that belong to no model
		void AddColumnOfLater(const std::string& Table, const std::string& Column);
		void PrepareFunctions();
		FQueryResult BeginAsking(std::initializer_list<const char*> First, FSqlView Question);
		FQueryResult LastOfPipeline();
		bool TryClassesAlone(std::chrono::milliseconds LongestWait);
		// The classes and the changes a transaction is told of as it begins; without any it ends again, and this throws.
		void NoteWhatIsTold(const PGresult* Told);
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
		// Waits until more of the answer is there. Stops the statement when whoever asked for it has left meanwhile (1049), and gives
		// up on a database that is only read from once it was silent for too long (GiveUpReadingAfter).
		void WaitForAnswer();
		// Tells the server that nobody waits for the statement under way any more. One that hangs is not waited for longer than a second.
		void StopStatement();
		// Throws unless the statement went well; without a result it did not.
		void Check(const PGresult* Result, const char* Doing) const;
		// Whether a statement failed as the connection broke, by the code PostgreSQL gave for it, null when it gave none.
		[[nodiscard]] bool IsBroken(const char* SqlState) const noexcept;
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
		int64_t Classes = 0;   // 0: this transaction was not told
		bool bStopped = false; // a statement was stopped for want of anybody waiting for it
		bool bClassesAlone = false;
		FWaitingSavepoints Savepoints{};
	};

} // namespace Strata::Core
