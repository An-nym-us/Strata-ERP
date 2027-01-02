// The tries for having the classes of a database alone, and their limits (ClassesAlone.h).
#include "storage/ClassesAlone.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <thread>

namespace Strata::Core
{

	FClassesAloneLimits& ClassesAloneLimits() noexcept
	{
		static FClassesAloneLimits Limits;
		return Limits;
	}

	bool TryForClassesAlone(std::chrono::milliseconds AtMost, const std::function<bool(std::chrono::milliseconds)>& TryOnce)
	{
		using FClock = std::chrono::steady_clock;
		const FClassesAloneLimits& Limits = ClassesAloneLimits();
		const FClock::time_point Until = FClock::now() + AtMost;
		for (;;)
		{
			const auto Left = std::chrono::duration_cast<std::chrono::milliseconds>(Until - FClock::now());
			const std::chrono::milliseconds OneTry(Limits.OneTry.load());
			if (TryOnce(std::max(std::chrono::milliseconds(1), std::min(OneTry, Left)))) // 0 would be no limit
			{
				return true;
			}
			const std::chrono::milliseconds Pause(std::max(1, Limits.Pause.load()));
			if (FClock::now() + Pause >= Until)
			{
				return false;
			}
			std::this_thread::sleep_for(Pause);
		}
	}

} // namespace Strata::Core
