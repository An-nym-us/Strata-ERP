// What a piece of work really holds of the computer's memory, whoever asked for it: every `new` of its thread is counted
// (MemoryOperators.h), so that a place nobody thought of is bounded too. Beside it stands what code counts itself, before it
// is there or where it lasts longer than the work (FWorkMeasure, FEnv::CheckMemory, FMemoryShare).
#pragma once

#include "basics/AppMemory.h"
#include "basics/MemoryLimits.h"
#include "basics/MemoryOperators.h"

#include <Strata/Sdk.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

namespace Strata::Core
{

	// What work is told that holds more than one piece of it may.
	inline constexpr const char* TooMuchHeld = "this would take more memory than one piece of work may hold: ask for less at once, or raise the limit (limit_memory_mb)";

	using Counted::FMemoryRefused; // its words are TooMuchHeld or NoMemoryNow
	// Whether these are its words: from an app's library it comes back as a text.
	bool IsMemoryRefusal(std::string_view Words) noexcept;

	// Does the work; memory refused to it is said as any other refusal is.
	template <typename WorkType>
	auto SayingRefusals(const WorkType& Work)
	{
		try
		{
			return Work();
		}
		catch (const FMemoryRefused& Refusal)
		{
			throw FError(Refusal.what());
		}
	}

	// The account of one piece of work: it lives as long as a request, or a try of a background job, is worked on by its thread.
	// What the thread holds when it begins is not the work's, and what it leaves behind (in a cache, in its answer) is not
	// either once it has ended, so nothing adds up over many of them. One inside another has an account of its own, and what it
	// takes is on both.
	//
	// The work may hold twice GMemoryLimit, as records and answer may be that large each, and a little always. Past it a large
	// block is refused at once (FMemoryRefused), and all else at the next stop (Check): a small one asked for where nothing may
	// be thrown would end the whole server. Work that comes to no stop is refused small ones too, once it is far past (twice what
	// it may), and whoever deals with a refusal is given a little more. Of the memory of all work together (GWholeMemoryLimit) it
	// takes what nobody counted.
	class FHeldMemory
	{
	public:
		FHeldMemory() noexcept;
		~FHeldMemory();
		FHeldMemory(const FHeldMemory&) = delete;
		FHeldMemory(FHeldMemory&&) = delete;
		FHeldMemory& operator=(const FHeldMemory&) = delete;
		FHeldMemory& operator=(FHeldMemory&&) = delete;

		// Throws an FError when the thread's work holds more than it may. Asked wherever work goes to the database or adds to
		// its answer.
		static void Check();

		// Why the thread's work was refused memory, told once; null when it was not. For whoever hears from an app only that
		// it could not do what it was to do.
		static const char* TakeRefusal() noexcept;
		// The same, and it may still be taken.
		static const char* Refusal() noexcept;

		// How many bytes the thread's work holds; none outside of one, and in a program that does not count.
		static int64_t OfWork() noexcept;

		// How much any work may hold beside its limit, and how much of what it holds uncounted is not taken from everybody's:
		// a long answer begins in memory, and the caches of the server are filled by whoever needs them first.
		static constexpr int64_t AlwaysGiven = int64_t{16} * 1024 * 1024;
		static constexpr int64_t NotTold = int64_t{4} * 1024 * 1024;
		// So much is a large block, and as often the account is looked at.
		static constexpr int64_t Step = int64_t{1024} * 1024;
		// So often work far past its limit is given a Step more of small blocks, after a refusal, before it comes back within it.
		static constexpr int MostGrants = 16;

		// Asked before a block of so many bytes makes the thread hold `Held`: throws an FMemoryRefused when it is refused.
		void BeforeBlock(int64_t Held, int64_t Bytes);

	private:
		const char* WhyNoMore(int64_t Held) noexcept;
		[[nodiscard]] bool IsFarPast(int64_t Held) const noexcept;
		void GiveAfterRefusal() noexcept;
		void NoteWithin(int64_t Held) noexcept;
		void TellEverybody(int64_t Held) noexcept;

		FHeldMemory* const Around; // the thread's, until this one goes
		const int64_t Begin;       // what the thread held, and had counted itself
		const int64_t CountedAtBegin;
		const char* Refused = nullptr;
		int64_t SmallUpTo = std::numeric_limits<int64_t>::min(); // small blocks are given up to here however far past, as something was refused
		int Grants = 0;                                          // how often that was raised far past, since the work was within its limit
		FMemoryShare Share{};                                    // what nobody else counted
	};

	// What an app's library is handed that has a `new` of its own (basics/AppMemory.h).
	const Counted::FHostMemory* MemoryForApps() noexcept;

} // namespace Strata::Core
