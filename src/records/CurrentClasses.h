// Work that met classes the database is not worked with any more is done once more with the ones it is: the requests of the
// server, its background jobs, and what a program asks the host for, by one rule.
#pragma once

#include <functional>

namespace Strata::Core
{

	// Takes up what another server changed, or throws what whoever asked is told. Called with nothing of the work held.
	using FClassesFollower = std::function<void()>;

	// Does `Work`, which makes its own environments, at most `Tries` times. Where it met other classes and nothing of it was
	// saved, `Follow` takes those up and it is done again from its start. Where something was saved it is not: that throws
	// SavedInPart. Still others at the last try: OtherClassesWords(). Work inside other whole work is only done: whoever has
	// all of it does that again.
	// review: that the work was left as a whole before `Follow` is called, so that it holds neither the gate, nor a turn, nor a share of the classes
	void DoWithCurrentClasses(const std::function<void()>& Work, const FClassesFollower& Follow, int Tries);

	// The same for what a program asks the host for (Strata/Host.h): followed, and tried once more.
	void AskWithCurrentClasses(const std::function<void()>& Work);
	// How a program's own threads follow while a server answers requests in it: behind the gate. None: Host::FollowStoredApps alone.
	void SetClassesFollower(FClassesFollower Follower);

} // namespace Strata::Core
