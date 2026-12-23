// The connections of a database: the one that changes tables, and those that requests take turns with, one each while they
// work, kept open in between.
#pragma once

#include "storage/Store.h"

#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

namespace Strata::Core
{

	class FConnections
	{
	public:
		explicit FConnections(std::unique_ptr<IStore> First)
			: SchemaStore(std::move(First))
		{
		}

		// The connection that changes tables and the list of installed apps.
		IStore& Schema()
		{
			return *SchemaStore;
		}
		// The same, opened again if the server dropped it since its last use; the connections that waited beside it are then
		// let go as well.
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

		// The connections waiting for an environment now.
		size_t WaitingNow();
		// How long each Take() since the last call took, in milliseconds (opening a new one is what takes long); they are
		// forgotten here.
		std::vector<float> TakeTimesSince();

	private:
		struct FIdle
		{
			std::unique_ptr<IStore> Connection;
			std::chrono::steady_clock::time_point Since;
		};
		std::unique_ptr<IStore> SchemaStore;
		std::mutex Mutex;
		std::vector<FIdle> Idle;      // those no environment is using at the moment, the one given back last at the end
		uint64_t TablesGone = 0;      // how often NoteTablesGone() was called
		std::vector<float> TakeTimes; // milliseconds, since TakeTimesSince() was called last; the first 4096 of them
	};

} // namespace Strata::Core
