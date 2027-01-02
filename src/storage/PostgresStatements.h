// How a store's statements run: the rows held back go out before each, so that every statement sees them.
#pragma once

#include "storage/PostgresConnection.h"
#include "storage/PostgresHeldRows.h"

#include <string>

namespace Strata::Core
{

	class FStatements
	{
	public:
		FStatements(FPostgresConnection& InConnection, FHeldRows& InHeld) noexcept
			: Connection(InConnection), Held(InHeld)
		{
		}
		FStatements(const FStatements&) = delete;
		FStatements& operator=(const FStatements&) = delete;
		FStatements(FStatements&&) = delete;
		FStatements& operator=(FStatements&&) = delete;
		~FStatements() = default;

		// As the connection's own (FPostgresConnection).
		void RunStatement(FSqlView Sql, const char* Doing)
		{
			Held.Send();
			Connection.RunStatement(Sql, Doing);
		}
		FQueryResult RunPrepared(FSqlView Sql, const FParams& Params, const char* Doing, bool bBinary = false)
		{
			Held.Send();
			return Connection.RunPrepared(Sql, Params, Doing, bBinary);
		}

		void RunInPieces(FSqlView Sql, const FParams& Params, const char* Doing, const std::function<void(const PGresult*)>& Take, const FPieces& Pieces = {})
		{
			Held.Send();
			Connection.RunInPieces(Sql, Params, Doing, Take, Pieces);
		}

		// For a question that what is held back changes nothing for: about rows that are stored, or a counter.
		FQueryResult RunPreparedBesideHeld(FSqlView Sql, const FParams& Params, const char* Doing)
		{
			return Connection.RunPrepared(Sql, Params, Doing);
		}
		void RunBesideHeld(FSqlView Sql, const FParams& Params, const char* Doing, const std::function<void(const PGresult*)>& Take, const FPieces& Pieces)
		{
			Connection.RunInPieces(Sql, Params, Doing, Take, Pieces);
		}

		// For changes to tables and to the list of installed apps, in a transaction of their own, or as a part of the one that
		// is open, which whoever opened it ends.
		template <class F>
		void InTransaction(const F& Body)
		{
			if (!Connection.IsIdle())
			{
				GivingUpOnLocks(Body);
				Connection.LiftTimeLimits(); // untested: for what follows in it, should that wait ten seconds for a lock
				return;
			}
			RunStatement("BEGIN", "starting a transaction");
			try
			{
				GivingUpOnLocks(Body);
			}
			catch (...)
			{
				Connection.NoteTransactionEnds();
				Connection.TryStatement("ROLLBACK");
				throw;
			}
			RunStatement("COMMIT", "committing");
		}

		// For as long as the transaction lasts, whoever holds a table is waited for ten seconds and no longer. One that has the
		// classes alone waits for two, which was set as it began.
		void LimitWaitForTables(const char* Doing)
		{
			if (!Connection.HasClassesAlone())
			{
				RunStatement("SET LOCAL lock_timeout = '10s'", Doing);
			}
		}

	private:
		// A table that an open environment is working on cannot be changed; rather than wait for it for ever, the change gives
		// up after a while. No other time limit of the database ends it: filling a column of a large table takes as long as it takes.
		template <class F>
		void GivingUpOnLocks(const F& Body)
		{
			Connection.LiftTimeLimits();
			LimitWaitForTables("changing a table");
			try
			{
				Body();
			}
			catch (const FStoreRefusal& Refusal)
			{
				if (Refusal.Kind == "55P03") // the lock was waited for long enough
				{
					throw FError(std::string(Refusal.what()) + " (an open environment is using that table: commit or close it, then try again)");
				}
				throw;
			}
		}

		FPostgresConnection& Connection;
		FHeldRows& Held;
	};

} // namespace Strata::Core
