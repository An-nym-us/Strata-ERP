// Word between a server that changed its database's apps and the other servers of that database.
#include "basics/AppsChanged.h"

#include <atomic>
#include <mutex>

namespace Strata::Core::AppsChanged
{

	namespace
	{
		std::mutex GMutex;
		std::function<void()> GTeller; // none: there are no other servers, or nobody to tell them
		std::atomic<bool> bGHeard = false;
	} // namespace

	void Tell()
	{
		std::function<void()> Teller;
		{
			const std::lock_guard Lock(GMutex);
			Teller = GTeller;
		}
		if (Teller)
		{
			Teller();
		}
	}

	void TellOthersBy(std::function<void()> Teller)
	{
		const std::lock_guard Lock(GMutex);
		GTeller = std::move(Teller);
	}

	void HeardFromAnother()
	{
		bGHeard = true;
	}

	bool TakeHeard()
	{
		return bGHeard.exchange(false);
	}

} // namespace Strata::Core::AppsChanged
