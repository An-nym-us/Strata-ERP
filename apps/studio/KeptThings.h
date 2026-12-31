// What Studio keeps from people on a screen stays kept from them while apps come, change and go. A change names a part without a
// name, or the second of a name, by its number, which is another part's as soon as an app puts something before it. So a version remembers every thing that
// stood on its screen and whom Studio kept it from. Where an app's change leaves something of that wrong, the changes that go by a
// number alone are left out, and each thing is kept where it stands now. What is new is kept too while something kept is missing,
// as it may be that; but not where only a group or a tab is missing that had a name, and each thing that was in it is there. What an
// app puts into a kept part later is remembered as well, and stays kept wherever it goes then, until it is gone from the screen while
// all that was kept is there. A part that says nothing is found by what was in it, and what is new beside that is kept like it, also
// where something open came there too; in doubt it is kept in each place that may be the part. Nothing is looked for: what was open stays open, and all else is hidden. Of a printed document a part
// may also be printed only when its record is so: such a condition goes along with its part.
// A button is known by the fields it is in and by what it runs (its type and name, a menu or a wizard of the client's where it has
// none), one of Studio's own by its lasting name: its words, colour, picture, conditions and place may change. Only where several
// run the same is it asked which is which: those alike in all go by their order while there are as many, then each by its lasting
// name, then by the part it stands in, what it gives along, its words or its conditions, where that was said of one alone, is said of
// one alone now and nothing else speaks for another; and where one of each is left, those two are the same. Of the rest, one that
// came or went among them, nobody can say which it is: all of them are kept as each of them was, and it is told. What was said of a
// button goes along with it; where it may be one of several, only when it is shown is said, of each of them. A button an administrator
// moved is found by the same rule before it is moved, on the screen as the changes before that leave it; in doubt none is, and it is told.
// review: while nothing is missing, what is new is open: an app may show again in it what is kept (a field read through another, a
// total in a heading), as it may on a screen that nobody arranged. Keeping a part from somebody is no right on what is in it.
#pragma once

#include "Documents.h"

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace Studio
{
	// The XML of a screen with these changes and with the roles each part asks for (Base::WholeView). Throws where one has no place.
	using FLook = std::function<std::string(const FDocument& Changes)>;

	// Has what a change is about ask for a role, in place of the change or before it: on the screen that shows where it stands.
	FDocument Marking(const FDocument& Change, const std::string& Role);

	// The changes, where what keeps a column of lines to roles, and has one of these names, says which lines it is of ("lines", Changes.h):
	// an arrangement from before gives its number among all fields of its name.
	FDocument WithLines(const FLook& Look, const FDocument& Changes, const std::set<std::string>& Names);

	// Whether any of these changes keeps something from people that it names by its number.
	bool AnyKeptByNumber(const FDocument& Changes);

	// What is to be remembered of a screen with these changes: {"open": {key of what nobody is kept from: how often it is there}, "kept": {key: for each
	// time it is there, the lists of roles it is kept to}, "gone": {key: lists}, what `Before` (the same of the version these take
	// the place of, null for none) kept and is not there now, and what was taken off by its number, "worded": {a change of words by
	// a number, or a move of a button: [the key of what it is on, the lists that is kept to, and of a frame how many of its kind stand in it round the first
	// thing that has a key]}, the last of which older versions do not say, "parts": [{"key", "tag", "nth", "lists", "holds": {key of a
	// thing in it: [how many of the part's kind stand between the two, how many round the part]}}], each part that is kept itself and
	// says nothing, or only its name, and those of its kind that are not kept, which older versions do not say either, "buttons": {what
	// it runs: {key: what told it apart (FTelling in KeptReading.h)}}, of all that are there or gone}. Null where nothing is kept, and
	// nothing said that has to find its part again.
	// WithThingsKept adds "since": {key: lists}, what an app put into a kept part after that; once it went again it may be "gone" too.
	FDocument ThingsOn(const FLook& Look, const FDocument& Changes, const FDocument& Before);

	// Of a list of changes those that have a place on the screen; null where that takes too long to tell.
	using FThoseInPlace = std::function<FDocument(const FDocument& Changes)>;

	struct FFoundMoves
	{
		FDocument Changes = FDocument::array();
		FDocument Lost = FDocument::array(); // moves of a button that is not there now, or that may be one of several
	};

	// The changes, where each move of a button is of the one it was made for, which has another number once an app put one that runs the
	// same before it. `Things`: what is remembered of the version (ThingsOn); a move an older version does not remember stays as it is.
	FFoundMoves WithMovesFound(const FLook& Look, const FDocument& Changes, const FDocument& Things, const FThoseInPlace& HavePlace);

	struct FSafeChanges
	{
		FDocument Changes = FDocument::array();
		std::vector<std::string> Unsure;     // what is kept because it is new, in words
		FDocument Lost = FDocument::array(); // those left out: they have no place, or their part has another number now
		FDocument Things;                    // what is to be remembered from now on
	};

	// What a version of a view of this kind (LayerOf in Changes.h) is to become now.
	struct FStanding
	{
		std::string Kind;
		FDocument Changes = FDocument::array(); // all of which have a place
		FDocument Lost = FDocument::array();    // those that have none now
		FDocument Things;                       // what is remembered of it (ThingsOn)
		bool bAll = false;                      // none was left out before
		bool bSettled = false;                  // nobody is in the middle of changing it: what came "since" and went again is forgotten
	};

	// The changes so that they keep all that is remembered.
	FSafeChanges WithThingsKept(const FLook& Look, const FStanding& Standing);
} // namespace Studio
