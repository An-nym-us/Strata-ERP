// How often the classes of a database may be changed by what apps write while the servers work (ClassesChange.h). Everybody
// waits meanwhile, at every server, so it is counted for the database as a whole and not by person: in a table of the store's own
// (IStore::NoteClassesTry).
#pragma once

#include <atomic>
#include <cstdint>

namespace Strata::Core
{
	struct IStore;

	// Tests set others.
	struct FClassesTryLimits
	{
		FClassesTryLimits() = default;
		FClassesTryLimits(const FClassesTryLimits&) = delete;
		FClassesTryLimits& operator=(const FClassesTryLimits&) = delete;
		FClassesTryLimits(FClassesTryLimits&&) = delete;
		FClassesTryLimits& operator=(FClassesTryLimits&&) = delete;
		~FClassesTryLimits() = default;

		std::atomic<int> Pause{5000};    // milliseconds from one try to the next
		std::atomic<int> MostInHour{60}; // tries, those that failed as well
	};
	FClassesTryLimits& ClassesTryLimits() noexcept;

	// How many seconds are to pass before the next try; 0: none.
	int64_t SecondsToNextTry(IStore& Store);

	// One try, noted once it has ended, however it did: in a transaction of its own, as the one of the change may be taken back.
	class FClassesTry
	{
	public:
		FClassesTry() = default;
		~FClassesTry();
		FClassesTry(const FClassesTry&) = delete;
		FClassesTry& operator=(const FClassesTry&) = delete;
		FClassesTry(FClassesTry&&) = delete;
		FClassesTry& operator=(FClassesTry&&) = delete;
		// Now, and not when this goes: while whoever tries next still waits for the turn. Where it cannot be noted the log says so.
		void Note() noexcept;

	private:
		bool bNoted = false;
	};
} // namespace Strata::Core
