// How much memory the work of this server may hold: one piece of it, and all of it together.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace Strata::Core
{

	extern std::atomic<size_t> GMemoryLimit;      // bytes of records one request or background job may hold, and as much again for its answer (FHeldMemory: both together, whoever asked for them); 0: no limit
	extern std::atomic<size_t> GWholeMemoryLimit; // bytes everything this program works on may hold together; 0: no limit
	// Takes the limit STRATA_MEMORY_MB sets: a whole number of megabytes, 0 for none. Anything else is refused; not set, all stays.
	void TakeMemoryLimitGiven();
	// Sets GWholeMemoryLimit as a server does: from then on it is also looked at what the program really holds, whatever holds it.
	void LimitWholeMemory(size_t Bytes) noexcept;
	// Another limit for a server at work, whose own size stays what it was found to be when it was first limited.
	void ChangeWholeMemory(size_t Bytes) noexcept;

	// What one holder (an environment, a request's answer, an answer on its way out) has of the memory all of them share.
	class FMemoryShare
	{
	public:
		FMemoryShare() = default;
		~FMemoryShare();
		FMemoryShare(const FMemoryShare&) = delete;
		FMemoryShare& operator=(const FMemoryShare&) = delete;
		FMemoryShare(FMemoryShare&&) = delete;
		FMemoryShare& operator=(FMemoryShare&&) = delete;

		// It holds this many bytes from now on. More than before is refused (NoMemoryNow) when all together would then hold
		// more than they may, or the program really holds too much (LimitWholeMemory): it is
		// counted as it was, and whoever asked is to let go of its work.
		void Hold(size_t Bytes);
		// The same without a refusal, for what is there already and small.
		void Keep(size_t Bytes) noexcept;

		// What it holds, what all of them hold at this moment, and what those of this thread took less what they let go of.
		[[nodiscard]] size_t Bytes() const noexcept
		{
			return Held;
		}
		static size_t AllHeld() noexcept;
		static int64_t OfThread() noexcept;
		// Whether that is all they may.
		static bool IsFull() noexcept;
		// Whether the program may take so many bytes more by what it really holds (LimitWholeMemory), whoever counted them. Asks for no
		// memory itself, and waits for none of our locks: `new` asks it.
		static bool IsThereRoom(size_t More) noexcept;

	private:
		size_t Held = 0;
	};

	// Hands freed memory back to the system once shares let go of enough of it. Called where work has ended and all of it is gone:
	// after an answer and after a background job, never with a lock held.
	void GiveFreedBack() noexcept;

	// What work is told that would need more than the server has left at this moment: the same work may do a moment later.
	inline constexpr const char* NoMemoryNow = "the server is holding as much as it may for everybody together: try again in a moment";

} // namespace Strata::Core
