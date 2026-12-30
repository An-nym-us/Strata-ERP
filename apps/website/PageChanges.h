// What an assistant may change on a page of the website: a closed list of changes, each something a person does with one hand
// in the editor. It names what it changes instead of sending a page, so that nothing is lost without anybody noticing. An
// answer comes from outside and may obey a sentence somebody hid in a page: so it can do no more than this list, and is
// refused whole where one change is not of it.
//
//   add_section   "after", "section"                                    set_section  "section", "set"
//   move_section  "section", "after"                                    remove_section  "section"
//   add_piece     "section", "piece"                                    set_piece  "piece", "set"
//   move_piece    "piece", "section", "col", "span", "row", "rows"      remove_piece  "piece"
//
// What is told of a page is in PageTold.h. Nothing here asks for an answer: it is given one.
#pragma once

#include "BroughtKinds.h"

#include <studio/Documents.h>
#include <studio/FieldKinds.h>

#include <cstddef>
#include <functional>
#include <set>
#include <string>
#include <string_view>

namespace Website
{
	inline constexpr size_t LongestAnswer = size_t{256} * 1024;     // bytes
	inline constexpr size_t MostChanges = 60, MostNewSections = 12; // of one answer

	// Does this with every letter of a text, one after the other.
	template <class FWork>
	void ForEachLetter(std::string_view Text, const FWork& Work)
	{
		while (!Text.empty())
		{
			const std::string_view Letter = Studio::FirstCharacters(Text, 1);
			Work(Letter);
			Text.remove_prefix(Letter.size());
		}
	}

	// A text without the letters that hide: those nobody sees, and those that turn the direction of writing, so that what people
	// read is not what stands there. On a page that is written from the right the latter are needed, and stay.
	std::string WithoutHidden(std::string_view Text, bool bFromTheRight);

	// Where an answer may lead to and what it may show: what it was told of, and nothing else (OfferedOn in PageTold.h).
	struct FOffered
	{
		std::set<std::string, std::less<>> Links;
		std::set<std::string, std::less<>> Pictures; // of those people added, as pages name them; every drawing is offered
		bool bFromTheRight = false;                  // whether the page is written so
	};

	// The kinds of pieces an assistant may make, with what each can say, and what it may say of any piece and of a section; from
	// the tables pages are checked by, so that a new kind is told of by being there.
	Studio::FDocument PiecesToTell();

	// A page with the changes of an answer, {"changes": [{"do": ...}, ...]}, made in their order. Refuses the first that is not of
	// the list or is about something that is not there (FMissingError), and a page that could not be kept (RequireContent). What
	// it says then is for the assistant to read, not for people.
	Studio::FDocument WithChanges(Studio::FDocument Page, const Studio::FDocument& Answer, const FOffered& Offered, const FBroughtKinds& Kinds);
} // namespace Website
