// The connections of a database: the one that changes tables, and those that requests take turns with, one each while they
// work, kept open in between.
#pragma once

#include "basics/FairTurns.h"
#include "storage/Store.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

namespace Strata::Core
{

	// How many environments of one server may work with the database at once (db_maxconn, as Odoo calls it); the others
	// wait for one of them to end. 0: no bound.
	extern std::atomic<int> GMostConnections;
	// How long a request waits for its turn before it is told NoTurnCame, in milliseconds.
	extern std::atomic<int> GTurnPatienceMs;
	// What a request that waited in vain for its turn is told, word for word: the server answers it with 503.
	inline constexpr const char* NoTurnCame = "the server is busy: no connection to the database came free in time, try again in a moment";

	class FConnections;

	// One environment's turn among the connections of its server: taken before its first connection, held until its
	// transaction ends. An environment opened while the same thread already holds a turn takes one without waiting:
	// waiting there, every thread could hold one turn and wait for a second, and none would ever come (392).
	// review: that no thread holding a turn waits for another thread that still has to take one.
	class FConnectionTurn
	{
	public:
		FConnectionTurn() = default;
		FConnectionTurn(FConnectionTurn&& Other) noexcept;
		FConnectionTurn& operator=(FConnectionTurn&& Other) noexcept;
		FConnectionTurn(const FConnectionTurn&) = delete;
		FConnectionTurn& operator=(const FConnectionTurn&) = delete;
		~FConnectionTurn();
		// Gives the turn up now.
		void Leave() noexcept;

	private:
		friend class FConnections;
		FConnections* Of = nullptr;
		uint64_t TakenBy = 0; // the number of the thread that took it, which may end before the turn
	};

	// While one of these lives, the thread that made it waits for a turn however long it takes: for work that is nobody's
	// request (background jobs, looking after the files), which would fail for good where a request may come again. The
	// thread is as it was afterwards, for it may be lent (std::async) and do something else next.
	class FWithoutHurry
	{
	public:
		FWithoutHurry() noexcept;
		~FWithoutHurry();
		FWithoutHurry(const FWithoutHurry&) = delete;
		FWithoutHurry(FWithoutHurry&&) = delete;
		FWithoutHurry& operator=(const FWithoutHurry&) = delete;
		FWithoutHurry& operator=(FWithoutHurry&&) = delete;

	private:
		const bool bBefore;
	};

	// How many turns the calling thread holds at most at one moment since the last call; for tests, which want one
	// request to need one connection at a time.
	int MostTurnsOnOneThreadSince() noexcept;
	// How many threads have turns now, those included that ended since; for tests.
	size_t ThreadsWithTurns();

	class FConnections
	{
	public:
		explicit FConnections(std::unique_ptr<IStore> First)
			: SchemaStore(std::move(First)), Turns(&FConnections::TurnRules)
		{
		}
		FConnections(const FConnections&) = delete;
		FConnections& operator=(const FConnections&) = delete;
		FConnections(FConnections&&) = delete;
		FConnections& operator=(FConnections&&) = delete;
		~FConnections() = default;

		// The connection that changes tables and the list of installed apps. Whoever uses it holds the runtime's lock alone,
		// as LiveSchema() may put another in its place.
		IStore& Schema();
		// The same, opened again if the server dropped it since its last use; the connections that waited beside it are then
		// let go as well. One that requests open new connections from meanwhile lives until they are opened (512).
		IStore& LiveSchema();

		// A connection for one environment: one that waits, or a new one. `TablesThen` gets how often tables had gone by
		// then, which GiveBack() asks for.
		std::unique_ptr<IStore> Take(uint64_t& TablesThen);
		// Starts a transaction on `Connection`, or on another one if the server dropped that one while it waited.
		void Begin(std::unique_ptr<IStore>& Connection, uint64_t& TablesThen);
		// The connection waits for the next environment, unless tables have gone since it was taken.
		void GiveBack(std::unique_ptr<IStore> Connection, uint64_t TablesThen);
		// Tables or columns went, and may come back as others. A connection remembers the kinds of the columns it has seen
		// and how it answers the statements it knows: those that wait are let go, and those at work are when they come back.
		void NoteTablesGone();

		// The calling environment's turn: at once while fewer than GMostConnections hold one, or while this thread holds
		// one already; else when one comes free, in the order they were asked for, or throws NoTurnCame after GTurnPatienceMs.
		FConnectionTurn TakeTurn();
		// How many turns are held now, and how many are waited for.
		int TurnsHeld();
		int WaitingForTurn();

		// The connections waiting for an environment now.
		size_t WaitingNow();
		// How long each Take() since the last call took, in milliseconds (opening a new one is what takes long); they are
		// forgotten here.
		std::vector<float> TakeTimesSince();

	private:
		struct FIdle
		{
			FIdle(std::unique_ptr<IStore> InConnection, std::chrono::steady_clock::time_point InSince) noexcept
				: Connection(std::move(InConnection)), Since(InSince)
			{
			}
			FIdle(const FIdle&) = delete;
			FIdle& operator=(const FIdle&) = delete;
			FIdle(FIdle&&) = default;
			FIdle& operator=(FIdle&&) = default;
			~FIdle() = default;

			std::unique_ptr<IStore> Connection;
			std::chrono::steady_clock::time_point Since;
		};
		std::shared_ptr<IStore> SchemaStore; // under Mutex: Take() keeps the one it opens a connection from
		std::mutex Mutex{};
		std::vector<FIdle> Idle{};      // those no environment is using at the moment, the one given back last at the end
		uint64_t TablesGone = 0;        // how often NoteTablesGone() was called
		std::vector<float> TakeTimes{}; // milliseconds, since TakeTimesSince() was called last; the first 4096 of them
		FFairTurns Turns;               // each held by an FConnectionTurn
		static FTurnRules TurnRules() noexcept;
		friend class FConnectionTurn;
	};

} // namespace Strata::Core
