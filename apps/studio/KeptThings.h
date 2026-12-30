// What Studio keeps from people on a screen stays kept from them while apps come, change and go. A change names a part without a
// name, or the second of a name, by its number, which is another part's as soon as an app puts something before it. So a version remembers every thing that
// stood on its screen and whom Studio kept it from. Where an app's change leaves something of that wrong, the changes that go by a
// number alone are left out, and each thing is kept where it stands now. What is new is kept too while something kept is missing,
// as it may be that. Nothing is looked for: what was open stays open, and all else is hidden.
// review: while nothing is missing, what is new is open: an app may show again in it what is kept (a field read through another, a
// total in a heading), as it may on a screen that nobody arranged. Keeping a part from somebody is no right on what is in it.
#pragma once

#include "Documents.h"

#include <functional>
#include <string>
#include <vector>

namespace Studio
{
	// The XML of a screen with these changes and with the roles each part asks for (Base::WholeView). Throws where one has no place.
	using FLook = std::function<std::string(const FDocument& Changes)>;

	// Whether any of these changes keeps something from people that it names by its number.
	bool AnyKeptByNumber(const FDocument& Changes);

	// What is to be remembered of a screen with these changes: {"open": {key of what nobody is kept from: how often it is there}, "kept": {key: for each
	// time it is there, the lists of roles it is kept to}, "gone": {key: lists}, what `Before` (the same of the version these take
	// the place of, null for none) kept and is not there now, and what was taken off by its number, "worded": {a change of words by
	// a number: [the key of what it is on, the lists that is kept to]}}. Null where nothing is kept.
	FDocument ThingsOn(const FLook& Look, const FDocument& Changes, const FDocument& Before);

	struct FSafeChanges
	{
		FDocument Changes = FDocument::array();
		std::vector<std::string> Unsure; // what is kept because it is new, in words
		bool bWordsLost = false;         // some are left out, as their part has another number now
	};

	// These changes, all of which have a place, so that they keep all that is remembered in `Things`. `bAll`: none was left out before.
	FSafeChanges WithThingsKept(const FLook& Look, const FDocument& Changes, const FDocument& Things, bool bAll);
} // namespace Studio
