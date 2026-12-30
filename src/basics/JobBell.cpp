// The bell between those who save background jobs and the threads that wait for one.
#include "basics/JobBell.h"
#include "basics/KeptToTheEnd.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>

namespace Strata::Core::JobBell
{

	namespace
	{
		constinit std::mutex GMutex;
		// Kept: a thread that waits for the bell may still hold it when the program ends.
		std::condition_variable& Rung() noexcept
		{
			static TKeptToTheEnd<std::condition_variable> const One;
			return *One;
		}
		uint64_t GRings = 0; // how often somebody called

		// None: there are no other servers, or nobody to tell them.
		std::function<void()>& Tells() noexcept
		{
			static TKeptToTheEnd<std::function<void()>> const Teller;
			return *Teller; // the server that gave it takes it back before it ends
		}
	} // namespace

	void Ring()
	{
		RingHere();
		std::function<void()> Tell;
		{
			const std::scoped_lock<std::mutex> Lock(GMutex);
			Tell = Tells();
		}
		if (Tell)
		{
			Tell();
		}
	}

	void TellOthersBy(std::function<void()> Teller)
	{
		const std::scoped_lock<std::mutex> Lock(GMutex);
		Tells() = std::move(Teller);
	}

	void RingHere()
	{
		{
			const std::scoped_lock<std::mutex> Lock(GMutex);
			++GRings;
		}
		Rung().notify_all();
	}

	void Wait(std::chrono::milliseconds Most)
	{
		thread_local uint64_t Heard = 0; // each thread hears every call for itself: the one that only listens must not take it from the others
		std::unique_lock<std::mutex> Lock(GMutex);
		Rung().wait_for(Lock, Most, []
		{ return GRings != Heard; });
		Heard = GRings;
	}

} // namespace Strata::Core::JobBell
