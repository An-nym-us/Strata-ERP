// A screen read element by element: what each is known by whatever an app puts before it, and whom it is kept from (KeptThings.h).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <set>
#include <string>

namespace Studio
{
	using FLists = std::set<std::string>; // of roles, "sale.group_sale_manager,base.group_system": people need one of each

	// What tells buttons apart that run the same, in this order: a name that lasts, the part it stands in, what it gives along, its words
	// and its conditions. Each is empty where a button says nothing of it.
	using FTelling = std::array<std::string, 5>;
	inline constexpr size_t PartInTelling = 1; // the number of the part it stands in

	// One element of a screen.
	struct FThing
	{
		std::string Tag{}, Name{}; // as a change names it; without a name where only its number tells it
		int64_t Nth = 0;           // of those that are alike in both
		std::string Lines{};       // of a column of lines on a form, or a button there, the field that holds them
		int64_t NthInLines = 0;    // of such a one, among those of its name in the tables of that field
		std::string Key{};         // what it is known by, whatever comes before it; empty for one that says nothing
		std::string Runs{};        // of a button alone: what it does, and the fields it is in; its key comes of that (KeptButtons.h)
		FTelling Telling{};        // and what tells it from others that run the same
		std::string Words{};       // what a person is told it is
		size_t Holder = 0;         // the number of what it is in; the outermost is in itself
		size_t End = 0;            // the number after the last that is in it
		bool bHidden = false;      // from everybody, by the app
		bool bOnlyWords = false;   // a heading, a sentence: nothing of a record, and nothing to press
		FLists Lists{};            // asked by it and by all round it
	};
	using FThings = std::deque<FThing>; // each stays where it was made: moving a set may throw on Windows

	// The elements of a screen, given as XML, in the order they are written.
	FThings ReadThings(const std::string& Arch);
} // namespace Studio
