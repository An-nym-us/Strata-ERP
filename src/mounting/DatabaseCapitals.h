// Whether the database tells the capitals of accented letters, and who is told when it does not.
#pragma once

namespace Strata::Core
{
	struct IStore;

	// The key of the notice about it (ir.notice).
	inline constexpr const char* CapitalsNotice = "database capitals";

	// Asks `Store`, of the database that is open, whether it tells É from é. One that does not finds less than is there,
	// without a word (problems 384 and 748): the log says so at every start, and Settings, Notices once, not
	// again after somebody has seen to it. Nothing is refused, and nothing is thrown.
	void SayIfCapitalsAreAtoZOnly(Core::IStore& Store);
} // namespace Strata::Core
