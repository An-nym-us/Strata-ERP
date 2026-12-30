// What an assistant is told of a page of the website, so that it can say what to change (PageChanges.h). Everything that is
// sent is put together here, and it is only this:
//
//   the rules, the same for everybody; the kinds of pieces with what each can say, from the table of them (Pieces.cpp)
//   the page as the draft has it: its name, the language the website says it is written in, its sections and pieces with their words
//   names and addresses of published pages, 200 at most: those the page and the menu lead to, then by address
//   the names of our drawings and signs, and name and key of the pictures people added: 200 of those on the page at most, and the newest 200
//
// Of the pieces of other apps it says where they stand and what they are called in the code of their app, not what they hold:
// that may be the number of a record. So neither the links nor the pictures in them are told of, or offered. Never: records,
// messages, translations, what is not published or hidden from search engines, or who asks and in which language they read.
#pragma once

#include "PageChanges.h"

#include <Strata/Sdk.h>
#include <studio/Documents.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace Website
{
	inline constexpr size_t MostTold = 120000; // bytes of all that is told at once
	inline constexpr uint32_t MostPagesTold = 200, MostPicturesTold = 200;
	inline constexpr size_t LongestList = 30000; // bytes the pages take of that, and the pictures, however long their names are

	// {"rules": a text, "told": what there is}, of a page that holds this. `Part`: the id of the section or piece that is picked,
	// "" for none. Where all of the page would be too long, its section is told alone, and of the others that they are there. A
	// page that could not be kept as it is is refused, in words for people: every answer would be refused for it.
	std::string TellOfPage(const Strata::FRecordset& Page, const Studio::FDocument& Content, std::string_view Part);

	// Where changes of a page that holds this may lead to and what they may show: what was told of, what stands on the page
	// already (without the letters nobody sees, as it was told), and the web addresses in the wish of the person.
	FOffered OfferedOn(const Strata::FEnv& Env, const Studio::FDocument& Content, std::string_view Wish);
} // namespace Website
