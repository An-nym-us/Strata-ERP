// How much of the processor's time one piece of work may use before it is stopped.
#pragma once

#include <chrono>

namespace Strata::Core
{

	// For as long as one of these lives, the work of its thread may use so much processor time from here on, whatever the clock
	// says meanwhile. Nothing can stop a thread from outside without harm, so the work is asked wherever it goes to the
	// database (FEnv::Store) and when it says how far it is: what does neither is not stopped. One at a time on a thread.
	class FProcessorLimit
	{
	public:
		// None at all, or no time: no limit.
		explicit FProcessorLimit(std::chrono::milliseconds Most) noexcept;
		~FProcessorLimit();
		FProcessorLimit(const FProcessorLimit&) = delete;
		FProcessorLimit& operator=(const FProcessorLimit&) = delete;
		FProcessorLimit(FProcessorLimit&&) = delete;
		FProcessorLimit& operator=(FProcessorLimit&&) = delete;

		// Throws once the thread's work has used up what it may, and again each time it is asked: work that goes on
		// regardless gets no further.
		static void Check();
		// Whether the work was stopped by it.
		[[nodiscard]] bool WasReached() const noexcept
		{
			return bReached;
		}

	private:
		const std::chrono::milliseconds Until; // of the thread's processor time; 0: no limit
		bool bReached = false;
	};

} // namespace Strata::Core
