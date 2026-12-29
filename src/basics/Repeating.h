// Something done again and again, at a pace, in a thread of its own until that is asked to stop.
#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stop_token>

namespace Strata::Core
{

	// Does `Each` every `Pace` until `Asked` says to stop, the first time after one `Pace`. A stop is heard at once, not only
	// when the pace has gone by.
	template <typename FEach>
	void RepeatUntilStopped(const std::stop_token& Asked, std::chrono::milliseconds Pace, const FEach& Each)
	{
		std::mutex Mutex;
		std::condition_variable_any Woken;
		std::unique_lock<std::mutex> Lock(Mutex);
		while (!Woken.wait_for(Lock, Asked, Pace, [&]() noexcept
		{ return Asked.stop_requested(); }))
		{
			Each();
		}
	}

} // namespace Strata::Core
