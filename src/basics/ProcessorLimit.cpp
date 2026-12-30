// The limit on a thread's processor time (ProcessorLimit.h), measured as Windows says it and as Linux does.
#include "basics/ProcessorLimit.h"

#include <Strata/Sdk.h>

#include <chrono>
#include <cstdint>
#ifdef _WIN32
#	include "basics/WindowsNames.h"
#else
#	include <time.h>
#endif

namespace Strata::Core
{
	namespace
	{
		thread_local FProcessorLimit* GLimit = nullptr;

		// The processor time this thread has had, its own work and the system's for it.
		std::chrono::milliseconds TimeOfThread() noexcept
		{
#ifdef _WIN32
			FILETIME Made{};
			FILETIME Ended{};
			FILETIME Kernel{};
			FILETIME User{};
			GetThreadTimes(GetCurrentThread(), &Made, &Ended, &Kernel, &User);
			const auto Ticks = [](const FILETIME& Time) noexcept // of 100 nanoseconds
			{ return NumberCutTo<int64_t>((NumberCutTo<uint64_t>(Time.dwHighDateTime) << 32U) | Time.dwLowDateTime); };
			return std::chrono::milliseconds((Ticks(Kernel) + Ticks(User)) / 10000);
#else
			timespec Time{};
			clock_gettime(CLOCK_THREAD_CPUTIME_ID, &Time);
			return std::chrono::milliseconds(NumberCutTo<int64_t>(Time.tv_sec) * 1000 + Time.tv_nsec / 1000000);
#endif
		}
	} // namespace

	FProcessorLimit::FProcessorLimit(std::chrono::milliseconds Most) noexcept
		: Until(Most.count() > 0 ? TimeOfThread() + Most : std::chrono::milliseconds(0))
	{
		GLimit = this;
	}

	FProcessorLimit::~FProcessorLimit()
	{
		GLimit = nullptr;
	}

	void FProcessorLimit::Check()
	{
		if ((GLimit != nullptr) && GLimit->Until.count() > 0 && TimeOfThread() > GLimit->Until) // untested (> as >=): to the millisecond, either way is a limit
		{
			GLimit->bReached = true;
			throw FError("This took more of the computer's time than one background job may use, and was stopped. Whoever runs the server says how much that is (limit_time_cpu_cron).");
		}
	}

} // namespace Strata::Core
