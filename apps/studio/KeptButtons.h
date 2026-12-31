// Which button of a screen is which of those that were remembered, where several run the same: the rule is told in KeptThings.h.
#pragma once

#include "KeptReading.h"

#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Studio
{
	// What told buttons apart when they were remembered: by what they run (FThing::Runs), and by the key each got then.
	using FKnownButtons = std::map<std::string, std::map<std::string, FTelling>>;

	// Buttons that run the same of which nobody can say which is which now: those that are there go by one key together.
	struct FDoubt
	{
		std::string Key{};
		std::set<std::string> Were{}; // the keys of those they may be
		size_t Are = 0;               // how many there are
		bool bLongGone = false;       // those they may be were gone before
	};

	// Gives each button of a screen its key: that of the one it is for sure of those that were `There`, or else of those that were gone
	// by then, and one of its own where it is new. `bDecided`: somebody says now whom each is for, so what is in doubt is new.
	std::vector<FDoubt> NameButtons(FThings& Things, const FKnownButtons& There, const FKnownButtons& Gone, bool bDecided);

	// What tells the buttons of a screen apart, by the keys they have.
	FKnownButtons ButtonsOn(const FThings& Things);
	// Those of them whose key is meant.
	FKnownButtons ButtonsWhere(const FKnownButtons& Buttons, const std::function<bool(const std::string& Key)>& IsMeant);
	// Adds those that are not among the first yet.
	void AddButtons(FKnownButtons& To, const FKnownButtons& More);
} // namespace Studio
