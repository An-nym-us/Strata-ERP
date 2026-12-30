// Word between a server that changed its database's apps and the other servers of that database.
#include "basics/AppsChanged.h"
#include "basics/KeptToTheEnd.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <utility>

namespace Strata::Core::AppsChanged
{

	namespace
	{
		constinit std::mutex GMutex;
		std::atomic<bool> bGHeard = false;

		// None: there are no other servers, or nobody to tell them.
		std::function<void()>& Tells() noexcept
		{
			static TKeptToTheEnd<std::function<void()>> const Teller;
			return *Teller; // the server that gave it takes it back before it ends
		}
	} // namespace

	void Tell()
	{
		std::function<void()> Teller;
		{
			const std::scoped_lock<std::mutex> Lock(GMutex);
			Teller = Tells();
		}
		if (Teller)
		{
			Teller();
		}
	}

	void TellOthersBy(std::function<void()> Teller)
	{
		const std::scoped_lock<std::mutex> Lock(GMutex);
		Tells() = std::move(Teller);
	}

	void HeardFromAnother() noexcept
	{
		bGHeard = true;
	}

	bool TakeHeard() noexcept
	{
		return bGHeard.exchange(false);
	}

} // namespace Strata::Core::AppsChanged
