// The connections to storage that requests take turns with: one each while they work, kept open in between.
#include "records/Connections.h"
#include "Strata/Sdk.h"
#include "basics/FairTurns.h"
#include "basics/KeptToTheEnd.h"
#include "basics/WithoutThrowing.h"
#include "live/ChangeLog.h"
#include "records/ClassesAlone.h"
#include "storage/Store.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <ratio>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{
	constinit std::atomic<int> GTurnPatienceMs{60000};
	constinit std::atomic<int> GMostConnections{64};
	constinit std::atomic<int> GReadersRestMs{10000};

	namespace
	{
		constexpr size_t MostTakeTimes = 4096; // more in 10 seconds are taken, not timed
		// How many turns each thread took that are not given back, by a number no other thread ever has: a turn may outlive the
		// thread that took it, and be given back by another.
		class FHeldByThread
		{
		public:
			FHeldByThread() = default;
			FHeldByThread(const FHeldByThread&) = delete;
			FHeldByThread(FHeldByThread&&) = delete;
			FHeldByThread& operator=(const FHeldByThread&) = delete;
			FHeldByThread& operator=(FHeldByThread&&) = delete;
			~FHeldByThread() = delete; // kept to the program's end
			// How many it held before this one.
			int Add(uint64_t Thread)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				return Held[Thread]++;
			}
			void Take(uint64_t Thread)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				const auto Found = Held.find(Thread);
				if (Found != Held.end() && --Found->second == 0) // untested (always so): only a turn that was added is given back
				{
					Held.erase(Found);
				}
			}
			size_t Threads()
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				return Held.size();
			}

		private:
			std::mutex Mutex{};
			std::unordered_map<uint64_t, int> Held{};
		};
		FHeldByThread& HeldByThread()
		{
			static TKeptToTheEnd<FHeldByThread> const Held;
			return *Held; // numbers
		}
		// One turn of a thread fewer. Where that fails the thread counts as having one for good, and is never kept waiting.
		void TakeFromThread(uint64_t Thread) noexcept
		{
			WithoutThrowing("a thread still counts as having a turn at the connections", [Thread]
			{ HeldByThread().Take(Thread); });
		}
		uint64_t ThisThread() noexcept
		{
			static constinit std::atomic<uint64_t> Threads{0};
			static constinit thread_local uint64_t Number = 0;
			Number = (Number != 0U) ? Number : ++Threads;
			return Number;
		}
		// A thread counted before it has its turn: the count is taken back when no turn comes, by an exception as well.
		struct FCountedHere
		{
			uint64_t Thread;
			bool bCounted = false;

			explicit FCountedHere(uint64_t InThread) noexcept
				: Thread(InThread)
			{
			}
			~FCountedHere()
			{
				if (bCounted)
				{
					TakeFromThread(Thread);
				}
			}
			FCountedHere(const FCountedHere&) = delete;
			FCountedHere(FCountedHere&&) = delete;
			FCountedHere& operator=(const FCountedHere&) = delete;
			FCountedHere& operator=(FCountedHere&&) = delete;
		};
		std::atomic<int> MostOnOneThread{0};
		thread_local bool bWithoutHurry = false; // FWithoutHurry
		constexpr int64_t TheServer = 0;         // holds every turn at a connection: they are not counted by person
	} // namespace

	size_t ThreadsWithTurns()
	{
		return HeldByThread().Threads();
	}

	int MostTurnsOnOneThreadSince() noexcept
	{
		return MostOnOneThread.exchange(0);
	}

	FConnectionTurn::FConnectionTurn(FConnectionTurn&& Other) noexcept
		: Of(std::exchange(Other.Of, nullptr)), TakenBy(Other.TakenBy)
	{
	}

	FConnectionTurn& FConnectionTurn::operator=(FConnectionTurn&& Other) noexcept
	{
		const FConnectionTurn Before = std::move(*this); // left at the end
		Of = std::exchange(Other.Of, nullptr);
		TakenBy = Other.TakenBy;
		return *this;
	}

	FConnectionTurn::~FConnectionTurn()
	{
		Leave();
	}

	void FConnectionTurn::Leave() noexcept
	{
		if (FConnections* Leaving = std::exchange(Of, nullptr))
		{
			TakeFromThread(TakenBy);
			Leaving->Turns.Leave(TheServer);
		}
	}

	FWithoutHurry::FWithoutHurry() noexcept
		: bBefore(std::exchange(bWithoutHurry, true))
	{
	}

	FWithoutHurry::~FWithoutHurry()
	{
		bWithoutHurry = bBefore;
	}

	FTurnRules FConnections::TurnRules() noexcept
	{
		const int Most = GMostConnections.load();
		return {.Most = Most > 0 ? Most : FTurnRules::NoBound};
	}

	FConnectionTurn FConnections::TakeTurn(bool bBeyondLimit)
	{
		constexpr std::chrono::milliseconds AMoment{100};
		const std::chrono::milliseconds Patience = bWithoutHurry ? std::chrono::hours(24) : std::chrono::milliseconds(GTurnPatienceMs.load());
		FCountedHere Here{ThisThread()};
		const int Now = HeldByThread().Add(Here.Thread) + 1;
		Here.bCounted = true;
		if (Now > 1 || bBeyondLimit)
		{
			Turns.TakeAnyway(TheServer);
		}
		else if (Turns.Take(TheServer, ConnectReader ? std::min(Patience, AMoment) : Patience) != ECame::Mine)
		{
			throw FError(NoTurnCame);
		}
		Here.bCounted = false; // from here on the turn itself takes it back
		for (int Most = MostOnOneThread.load(); Now > Most && !MostOnOneThread.compare_exchange_weak(Most, Now);)
		{
		}
		FConnectionTurn Turn;
		Turn.Of = this;
		Turn.TakenBy = Here.Thread;
		return Turn;
	}

	int FConnections::TurnsHeld()
	{
		return Turns.Held();
	}

	int FConnections::WaitingForTurn()
	{
		return Turns.Waiting();
	}

	std::unique_ptr<IStore> FConnections::Take(uint64_t& TablesThen)
	{
		const auto Began = std::chrono::steady_clock::now();
		const auto Timed = [&](std::unique_ptr<IStore> Connection)
		{
			const float Took = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - Began).count();
			std::scoped_lock<std::mutex> const Lock(Mutex);
			if (TakeTimes.size() < MostTakeTimes)
			{
				TakeTimes.push_back(Took);
			}
			return Connection;
		};
		std::shared_ptr<IStore> OpenedFrom;
		{
			std::unique_lock<std::mutex> Lock(Mutex);
			TablesThen = TablesGone; // untested: without it every connection taken after tables went is let go when it comes back, which is only slower
			if (!Idle.empty())
			{
				std::unique_ptr<IStore> Connection = std::move(Idle.back().Connection);
				Idle.pop_back();
				Lock.unlock();
				return Timed(std::move(Connection));
			}
			OpenedFrom = SchemaStore; // kept while the new one opens, should LiveSchema() put another in its place meanwhile
		}
		return Timed(ConnectReader ? OpenReader() : OpenedFrom->Connect());
	}

	// One that does not answer is found out after a while, which not every request is to wait for.
	std::unique_ptr<IStore> FConnections::OpenReader()
	{
		try
		{
			return ConnectReader();
		}
		catch (...)
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			RestUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(GReadersRestMs.load());
			throw;
		}
	}

	void FConnections::ReadFrom(FConnect InConnect)
	{
		Readers = std::make_unique<FConnections>(std::move(InConnect));
		Live::Changes().KeepSavers();
	}

	bool FConnections::HasReaders()
	{
		if (!Readers)
		{
			return false;
		}
		const std::scoped_lock<std::mutex> Lock(Readers->Mutex);
		return std::chrono::steady_clock::now() >= Readers->RestUntil;
	}

	size_t FConnections::WaitingNow()
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		return Idle.size();
	}

	std::vector<float> FConnections::TakeTimesSince()
	{
		std::vector<float> Times;
		std::scoped_lock<std::mutex> const Lock(Mutex);
		Times.swap(TakeTimes);
		return Times;
	}

	IStore& FConnections::Schema()
	{
		FClassesAlone::RefuseAnother(true);
		std::scoped_lock<std::mutex> const Lock(Mutex);
		return *SchemaStore;
	}

	IStore& FConnections::LiveSchema()
	{
		IStore& Now = Schema();
		if (Now.Alive()) // untested (never so): a new connection every time would only take longer
		{
			return Now;
		}
		std::shared_ptr<IStore> const Again = Now.Connect();
		if (Readers)
		{
			Readers->NoteTablesGone();
		}
		std::scoped_lock<std::mutex> const Lock(Mutex);
		SchemaStore = Again;
		Idle.clear();
		return *Again;
	}

	// Connections kept waiting. Opening one takes PostgreSQL longer than most requests, so there are as many as a busy moment
	// uses, and those nobody needed for a while are closed, the few a quiet server goes on with apart.
	static constexpr size_t KeptIdle = 64, KeptQuiet = 8;
	static constexpr std::chrono::seconds KeptFor{60};

	void FConnections::Begin(std::unique_ptr<IStore>& Connection, uint64_t& TablesThen, EClassesShare Share)
	{
		const bool bBeside = Share == EClassesShare::Beside;
		FClassesAlone::RefuseAnother(bBeside);
		BeginOnOneThatLives(Connection, TablesThen, [bBeside](IStore& On)
		{ bBeside ? On.BeginBeside() : On.Begin(); });
	}

	bool FConnections::BeginWithClassesAlone(std::unique_ptr<IStore>& Connection, uint64_t& TablesThen, std::chrono::milliseconds AtMost)
	{
		const auto Until = std::chrono::steady_clock::now() + AtMost;
		bool bGot = false;
		BeginOnOneThatLives(Connection, TablesThen, [&bGot, Until](IStore& On)
		{ bGot = On.BeginWithClassesAlone(std::chrono::duration_cast<std::chrono::milliseconds>(Until - std::chrono::steady_clock::now())); });
		return bGot;
	}

	// A connection that waited may have been dropped by the server meanwhile (a restart) with no word
	// of it. Nothing has been asked of it yet, so the next one is taken, and at last a new one: the
	// request goes on as if nothing had happened (the owner, 2026-12-12). One that answers is not at fault.
	void FConnections::BeginOnOneThatLives(std::unique_ptr<IStore>& Connection, uint64_t& TablesThen, const std::function<void(IStore&)>& Start)
	{
		for (size_t Tries = 0;; ++Tries)
		{
			try
			{
				Start(*Connection);
				return;
			}
			catch (...)
			{
				if (Tries > KeptIdle || Connection->Alive()) // untested: a server that answers and still refuses to begin, or one that keeps dropping new connections
				{
					throw; // untested: as above
				}
			}
			if (ConnectReader) // untested (always so; never so): the others that wait would be found gone one after the other, which a silent computer makes long
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Idle.clear(); // untested: as above
			}
			Connection = Take(TablesThen);
		}
	}

	void FConnections::NoteTablesGone()
	{
		if (Readers)
		{
			Readers->NoteTablesGone();
		}
		const std::scoped_lock<std::mutex> Lock(Mutex);
		++TablesGone;
		Idle.clear();
	}

	void FConnections::GiveBack(std::unique_ptr<IStore> Connection, uint64_t TablesThen)
	{
		if (!Connection || !Connection->Reusable())
		{
			return;
		}
		const auto Now = std::chrono::steady_clock::now();
		std::vector<FIdle> Closed; // closed after the lock is let go: that takes a moment each
		std::scoped_lock<std::mutex> const Lock(Mutex);
		if (TablesThen != TablesGone) // untested (always so): no connection would wait for the next environment then, which is only slower
		{
			return; // it remembers tables as they were
		}
		if (Idle.size() < KeptIdle) // untested: more of them only cost PostgreSQL memory
		{
			Idle.emplace_back(std::move(Connection), Now);
		}
		if (Idle.size() > KeptQuiet && Now - Idle.front().Since > KeptFor) // untested: as above
		{
			Closed.push_back(std::move(Idle.front()));
			Idle.erase(Idle.begin());
		}
	}

} // namespace Strata::Core
