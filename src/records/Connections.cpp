// The connections to storage that requests take turns with: one each while they work, kept open in between.
#include "records/Connections.h"

namespace Strata::Core
{

	namespace
	{
		constexpr size_t MostTakeTimes = 4096; // more in 10 seconds are taken, not timed
	}

	std::unique_ptr<IStore> FConnections::Take(uint64_t& TablesThen)
	{
		const auto Began = std::chrono::steady_clock::now();
		const auto Timed = [&](std::unique_ptr<IStore> Connection)
		{
			const float Took = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - Began).count();
			std::lock_guard Lock(Mutex);
			if (TakeTimes.size() < MostTakeTimes)
			{
				TakeTimes.push_back(Took);
			}
			return Connection;
		};
		{
			std::unique_lock Lock(Mutex);
			TablesThen = TablesGone; // untested: without it every connection taken after tables went is let go when it comes back, which is only slower
			if (!Idle.empty())
			{
				std::unique_ptr<IStore> Connection = std::move(Idle.back().Connection);
				Idle.pop_back();
				Lock.unlock();
				return Timed(std::move(Connection));
			}
		}
		return Timed(SchemaStore->Connect());
	}

	size_t FConnections::WaitingNow()
	{
		std::lock_guard Lock(Mutex);
		return Idle.size();
	}

	std::vector<float> FConnections::TakeTimesSince()
	{
		std::vector<float> Times;
		std::lock_guard Lock(Mutex);
		Times.swap(TakeTimes);
		return Times;
	}

	IStore& FConnections::LiveSchema()
	{
		if (!SchemaStore->Alive()) // untested (always so): a new connection every time would only take longer
		{
			SchemaStore = SchemaStore->Connect();
			std::lock_guard Lock(Mutex);
			Idle.clear();
		}
		return *SchemaStore;
	}

	// Connections kept waiting. Opening one takes PostgreSQL longer than most requests, so there are as many as a busy moment
	// uses, and those nobody needed for a while are closed, the few a quiet server goes on with apart.
	static constexpr size_t KeptIdle = 64, KeptQuiet = 8;
	static constexpr std::chrono::seconds KeptFor{60};

	// A connection that waited may have been dropped by the server meanwhile (a restart) with no word
	// of it. Nothing has been asked of it yet, so the next one is taken, and at last a new one: the
	// request goes on as if nothing had happened (the owner, 2026-12-12). One that answers is not at fault.
	void FConnections::Begin(std::unique_ptr<IStore>& Connection, uint64_t& TablesThen)
	{
		for (size_t Tries = 0;; ++Tries)
		{
			try
			{
				Connection->Begin();
				return;
			}
			catch (...)
			{
				if (Tries > KeptIdle || Connection->Alive()) // untested: a server that answers and still refuses to begin, or one that keeps dropping new connections
				{
					throw; // untested: as above
				}
			}
			Connection = Take(TablesThen);
		}
	}

	void FConnections::NoteTablesGone()
	{
		const std::lock_guard Lock(Mutex);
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
		std::lock_guard Lock(Mutex);
		if (TablesThen != TablesGone) // untested (always so): no connection would wait for the next environment then, which is only slower
		{
			return; // it remembers tables as they were
		}
		if (Idle.size() < KeptIdle) // untested: more of them only cost PostgreSQL memory
		{
			Idle.push_back({std::move(Connection), Now});
		}
		if (Idle.size() > KeptQuiet && Now - Idle.front().Since > KeptFor) // untested: as above
		{
			Closed.push_back(std::move(Idle.front()));
			Idle.erase(Idle.begin());
		}
	}

} // namespace Strata::Core
