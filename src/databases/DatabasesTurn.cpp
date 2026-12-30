// The turn to change databases, held with a lease (DatabasesTurn.h).
#include "databases/DatabasesTurn.h"
#include "Strata/Sdk.h"
#include "databases/ManagerState.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresSql.h"

#include "basics/OutsideText.h"
#include "basics/Repeating.h"
#include "basics/Text.h"
#include "basics/WithoutThrowing.h"
#include "storage/PostgresConnection.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <libpq-fe.h>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace Strata::Databases
{
	const char* FTurnTaken::what() const noexcept
	{
		return FError::what();
	}

	namespace
	{
		using Core::FParams;
		using Core::FQueryResult;
		using Core::FSql;

		// How often how far a piece of work is gets written: the page asks about once a second.
		constexpr std::chrono::seconds ProgressWritten{1};
		constexpr const char* TurnLost = "another server took the turn to change databases: this one could not say it was still at work for longer than a turn lasts";

		// The parameters of the tests' clock, then these.
		FParams TimedWith(const FManagerState& State, std::initializer_list<std::string> More)
		{
			FParams Out = State.ParamsWithTestClock();
			for (const std::string& One : More)
			{
				Out.Push(One);
			}
			return Out;
		}
	} // namespace

	// access: the manager's own table, here and below; what reaches it was let in by a pass or the master password
	FWorkState ReadWork(FManagerState& State)
	{
		FWorkState Out;
		const FQueryResult Found = State.Connect()->RunPrepared(FSql("SELECT what, name, problem, done, total, going, owner IS NOT NULL AND lease_until >= ") + FSql(TimeNowSql) +
		                                                            FSql(", coalesce(backup, ''), under, stopping FROM strata_manager.work"),
		                                                        State.ParamsWithTestClock(), "reading the work under way");
		if (PQntuples(Found.get()) == 0) // untested (never so): only Strata's own user could empty the table
		{
			return Out;
		}
		const auto Text = [&](int Column)
		{ return std::string(PQgetvalue(Found.get(), 0, Column)); };
		const auto Number = [&](int Column)
		{ return static_cast<uint64_t>(Core::WholeNumber(Text(Column)).value_or(0)); };
		const bool bMarked = Text(5) == "t";
		const bool bHeld = Text(6) == "t";
		Out = FWorkState{.What = Text(0), .Name = Text(1), .Problem = Text(2), .Done = Number(3), .Of = Number(4), .bGoing = bMarked && bHeld, .Backup = Text(7), .Under = Text(8), .bToStop = Text(9) == "t"};
		if (bMarked && !bHeld)
		{ // its server died, or lost PostgreSQL for longer than a lease
			Out.Problem = "the server that did this stopped before it was done: what it left half made is cleared away by the next piece of work";
		}
		return Out;
	}

	// A removal is not stopped: once begun it cannot be taken back, and "nothing of it is left" would not be so of one that waits.
	bool StopWork(FManagerState& State, const std::string& Under)
	{
		const FQueryResult Asked = State.Connect()->RunPrepared(FSql("UPDATE strata_manager.work SET stopping = true WHERE under = $2 AND what <> 'remove' AND owner IS NOT NULL AND lease_until >= ") + FSql(TimeNowSql) + FSql(" RETURNING 1"),
		                                                        TimedWith(State, {Under}), "asking the work under way to stop");
		return PQntuples(Asked.get()) > 0;
	}

	// review: the turn is free once its lease is up, whoever had it: a server that cannot renew it for that long (PostgreSQL
	// away, a computer that stands still) may find another at work on the databases at the same moment, and stops at its next
	// Tell. It is never taken past a holder in WhileHeld(): the row strata_manager.held is locked then, and skipped here.
	FDatabasesTurn::FDatabasesTurn(FManagerState& InState, const std::string& What, const std::string& Name, std::chrono::seconds InLease, const std::string& Under)
		: State(InState), LeaseLength(InLease)
	{
		const FManagerState::FConnection Connection = State.Connect();
		const FQueryResult Taken = Connection->RunPrepared(FSql("WITH free AS MATERIALIZED (SELECT one FROM strata_manager.held FOR UPDATE SKIP LOCKED) "
		                                                        "UPDATE strata_manager.work SET owner = $2, lease_until = ") +
		                                                       TimeFromNowSql("$5") +
		                                                       FSql(", what = $3, name = $4, problem = '', done = 0, total = 0, going = true, backup = NULL, under = $6, stopping = false "
		                                                            "WHERE EXISTS (SELECT 1 FROM free) AND (owner IS NULL OR lease_until < ") +
		                                                       FSql(TimeNowSql) + FSql(") RETURNING 1"),
		                                                   TimedWith(State, {Owner, What, Name, std::to_string(LeaseLength.count()), Under}), "taking the turn to change databases");
		if (PQntuples(Taken.get()) == 0)
		{
			FParams Same;
			Same.Push(Under);
			const FQueryResult Holder = Connection->RunPrepared("SELECT name FROM strata_manager.work WHERE under = $1", Same, "asking whose turn it is");
			const std::string Held = (PQntuples(Holder.get()) != 0) ? PQgetvalue(Holder.get(), 0, 0) : "another database";
			throw FTurnTaken("one thing at a time: " + Held + " is being worked on, here or by another server: try again when that is done");
		}
		Renewing = std::jthread([this](const std::stop_token& Asked)
		{
			FManagerState::FConnection OwnConnection;
			Core::RepeatUntilStopped(Asked, TurnRenewed, [&]
			{ Renew(OwnConnection); });
		});
	}

	FDatabasesTurn::~FDatabasesTurn()
	{
		Core::WithoutThrowing("ending a piece of work", [this]
		{ Finish(Ended); });
	}

	void FDatabasesTurn::Renew(FManagerState::FConnection& Connection)
	{
		try
		{
			if (!Connection)
			{
				Connection = State.Connect();
			}
			const FQueryResult Renewed = Connection->RunPrepared(FSql("UPDATE strata_manager.work SET lease_until = ") + TimeFromNowSql("$3") + FSql(" WHERE owner = $2 RETURNING stopping"),
			                                                     TimedWith(State, {Owner, std::to_string(LeaseLength.count())}), "keeping the turn to change databases");
			if (PQntuples(Renewed.get()) == 0)
			{
				bLost = true;
			}
			else if (std::string_view(PQgetvalue(Renewed.get(), 0, 0)) == "t") // Tell() asks as well; this is for work that waits without telling
			{
				bUnwanted = true;
			}
		}
		catch (const std::exception& Problem)
		{ // untested: PostgreSQL away for a moment; it may be back before the lease is up
			Connection.reset();
			std::cerr << "strata: the turn to change databases could not be renewed: " << Core::ForLog(Problem) << "\n";
		}
	}

	void FDatabasesTurn::Tell(uint64_t InDone, uint64_t InOf)
	{
		if (bStopping)
		{
			throw FError("the server was stopped");
		}
		if (bLost)
		{
			throw FError(TurnLost);
		}
		Done = InDone;
		Of = InOf;
		if (std::chrono::steady_clock::now() - Written < ProgressWritten) // untested (< as <=): the very moment a second is up
		{
			return;
		}
		Written = std::chrono::steady_clock::now();
		FParams Params;
		for (const std::string& One : {Owner, std::to_string(InDone), std::to_string(InOf)})
		{
			Params.Push(One);
		}
		std::optional<bool> bStill;
		try
		{
			const FQueryResult Said = State.Connect()->RunPrepared("UPDATE strata_manager.work SET done = $2::bigint, total = $3::bigint WHERE owner = $1 RETURNING stopping", Params, "saying how far the work is");
			bStill = PQntuples(Said.get()) > 0;
			if (*bStill && std::string_view(PQgetvalue(Said.get(), 0, 0)) == "t")
			{
				bUnwanted = true;
			}
		}
		catch (const std::exception&) // untested: PostgreSQL away for a moment, when only how far the work is goes unsaid
		{
			Core::TellInLog("saying how far a piece of work is"); // untested: as above
		}
		if (bStill == false)
		{
			bLost = true;
			throw FError(TurnLost);
		}
		if (bUnwanted && !bToldSo.exchange(true))
		{
			throw FError("it was stopped, as somebody asked: nothing of it is left");
		}
	}

	bool FDatabasesTurn::MayGoOn() const noexcept
	{
		return !bStopping && !bLost && (!bUnwanted || bToldSo);
	}

	// review: the row strata_manager.held, locked until `Act` is done, keeps anybody from taking the turn meanwhile (they skip
	// it and are told to wait); the lease, in another row, is renewed as ever, so that every server sees the work go on. The
	// transaction writes nothing: when its end cannot be said, `Act` is done all the same, and the lock went with the connection.
	// A hosted PostgreSQL may end a transaction that stays open, and with it the lock: idle_in_transaction_session_timeout is
	// off for this one. A pooler's own limits cannot be set from here: one that ends it (PgBouncer's
	// idle_transaction_timeout) lets another server take the turn once the lease is up. When this computer goes away,
	// PostgreSQL ends the connection that changes a database before it ends this one (PrepareToChange).
	void FDatabasesTurn::WhileHeld(const std::function<void()>& Act)
	{
		const FManagerState::FConnection Connection = State.Connect();
		Connection->RunStatement("BEGIN; SET LOCAL idle_in_transaction_session_timeout = 0; SET LOCAL tcp_keepalives_idle = 30; SET LOCAL tcp_keepalives_interval = 10; "
		                         "SELECT 1 FROM strata_manager.held FOR UPDATE",
		                         "holding the turn to change databases");
		FParams Mine;
		Mine.Push(Owner);
		if (PQntuples(Connection->RunPrepared("SELECT 1 FROM strata_manager.work WHERE owner = $1", Mine, "holding the turn to change databases").get()) == 0)
		{
			bLost = true;
			throw FError(TurnLost); // the transaction goes with the connection
		}
		Act(); // a failure rolls back, as above
		try
		{
			Connection->RunStatement("COMMIT", "letting the turn go");
		}
		catch (const std::exception&) // untested: PostgreSQL went away at that moment
		{
			Core::TellInLog("letting the turn to change databases go"); // untested: as above
		}
	}

	void FDatabasesTurn::Stop() noexcept
	{
		bStopping = true;
	}

	void FDatabasesTurn::NoteBackup(const std::string& File)
	{
		FParams Params;
		Params.Push(Owner);
		Params.Push(File);
		(void)State.Connect()->RunPrepared("UPDATE strata_manager.work SET backup = $2 WHERE owner = $1", Params, "noting the backup made");
	}

	// Once more, as by the destructor after the work did, it finds the turn given back and changes nothing. The problem may
	// be what another program printed, and is read by whoever has a pass (463).
	void FDatabasesTurn::Finish(const std::string& Problem)
	{
		Renewing.request_stop(); // untested: renewals of a turn given back change nothing; this only spares them
		Ended = Core::PlainText(Problem, Core::EReader::Page);
		FParams Params;
		for (const std::string& One : {Owner, Ended, std::to_string(Done.load()), std::to_string(Of.load())})
		{
			Params.Push(One);
		}
		try
		{
			(void)State.Connect()->RunPrepared("UPDATE strata_manager.work SET going = false, problem = $2, done = $3::bigint, total = $4::bigint, owner = NULL, lease_until = NULL WHERE owner = $1", Params,
			                                   "ending a piece of work");
		}
		catch (const std::exception& Wrong)
		{ // untested: PostgreSQL away; the work is then seen to have ended once its lease is up
			std::cerr << "strata: the end of a piece of work could not be written: " << Core::ForLog(Wrong) << "; it ended " << (Ended.empty() ? "well" : "so: " + Ended) << "\n";
		}
	}

} // namespace Strata::Databases
