// Word between a server that changed its database's apps and the other servers of that database, which then take the change
// up (Host::FollowStoredApps). Neither side knows the other; the database stays the truth, and this only makes them look sooner.
#pragma once

#include <functional>

namespace Strata::Core::AppsChanged
{

	// This server changed the apps: the others are told, when somebody was given to tell them.
	void Tell();
	// Who tells the other servers (through Redis). It must not wait for anything.
	void TellOthersBy(std::function<void()> Teller);
	// Another server says it changed the apps.
	void HeardFromAnother() noexcept;
	// Whether another server said so since the last call.
	bool TakeHeard() noexcept;

} // namespace Strata::Core::AppsChanged
