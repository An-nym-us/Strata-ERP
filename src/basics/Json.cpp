// The one place the host core reads JSON text: checking what a Json field is given, and how deep JSON text goes.
#include "basics/OutsideJson.h"
#include "basics/ReadInOrder.h"
#include "basics/Values.h"

#include <json.hpp>

#include <algorithm>
#include <string>

namespace Strata::Core
{

	bool NestedDeeperThan(std::string_view Json, int Most)
	{
		int Depth = 0;
		bool bText = false;
		for (size_t At = 0; At < Json.size(); ++At)
		{
			const char Character = Json[At];
			if (bText)
			{
				At += Character == '\\' ? 1 : 0;
				bText = Character != '"';
			}
			else if (Character == '"')
			{
				bText = true;
			}
			else if (Character == '[' || Character == '{')
			{
				if (++Depth > Most)
				{
					return true;
				}
			}
			else if (Character == ']' || Character == '}')
			{
				--Depth;
			}
		}
		return false;
	}

	bool NormalizeJson(const std::string& In, std::string& Out)
	{
		if (NestedDeeperThan(In, DeepestJson))
		{ // nlohmann reads deep text without trouble, but writes it out by calling itself once per level
			return false;
		}
		// fuzzed: Json
		const nlohmann::json Parsed = nlohmann::json::parse(In, nullptr, false);
		if (Parsed.is_discarded())
		{
			return false;
		}
		Out = Parsed.dump();
		return true;
	}

	// What stands behind each sign, in bytes, at its worst. `Heap`: a block of 16, 32, 48 ... with 8 of the allocator's own in it.
	// - ',' a place in a list, 16: while the list grows old and new are both there, 2.5 places for each value on Windows, 3 on
	//   Linux; read whole it has room to spare, 2, and the list it is moved to its 1 beside it. 48.
	// - '[' the list itself and its first block, 32 and 32. 64.
	// - '{' an object without a name, with the node all of it hangs on, 32 and 96 on Windows, 64 on Linux. 128.
	// - ':' a node of 88 with name and value, 96, and 48 where it is moved to. 144, with the ',' before it and the two quotes.
	// - '"' of two: a text, 32, on the heap by itself. 48 for both.
	// - A text longer than Short has its letters on the heap too, up to 32 more than it has letters.
	// - The one text being read: 2 as it was sent and, while its copy grows, 1 and 2 more on Linux; 4 on Windows. 5, one of
	//   them as a long text already.
	// - While a value is moved over, all it stands in is there in both kinds, up to DeepestJson lists or objects of a few values:
	//   OfWay, once. Larger ones have it in what their values count.
	// BodyMemoryTests.cpp holds each of these against what is really taken.
	size_t TakenByReading(std::string_view Text)
	{
		constexpr size_t OfComma = 58, OfList = 72, OfObject = 128, OfName = 52, OfQuote = 25;
		constexpr size_t Short = 15, OfLongText = 40, MoreOfOne = 4, OfWay = 8192;
		size_t Taken = 0, Longest = 0, Begins = 0;
		const auto Ends = [&](size_t At)
		{
			if (const size_t Length = At - Begins; Length > Short)
			{
				Taken += OfLongText + Length;
				Longest = std::max(Longest, Length);
			}
			Begins = At + 1;
		};
		for (size_t At = 0; At < Text.size(); ++At)
		{
			switch (Text[At])
			{
				case ',':
					Taken += OfComma;
					break;
				case ':':
					Taken += OfName;
					break;
				case '[':
					Taken += OfList;
					break;
				case '{':
					Taken += OfObject;
					break;
				case '"':
					Taken += OfQuote;
					Ends(At);
					break;
				default:
					break;
			}
		}
		Ends(Text.size());
		return OfWay + Taken + MoreOfOne * Longest;
	}

	nlohmann::ordered_json ReadOutsideJson(std::string_view Text, bool bThrow)
	{
		if (NestedDeeperThan(Text, DeepestJson))
		{
			if (bThrow)
			{
				throw nlohmann::ordered_json::parse_error::create(101, Text.size(), "nested deeper than " + std::to_string(DeepestJson), nullptr);
			}
			return nlohmann::ordered_json(nlohmann::ordered_json::value_t::discarded);
		}
		// fuzzed: Request, Routes, Session (every request body)
		return ReadInOrder<nlohmann::json, nlohmann::ordered_json>(Text, bThrow);
	}

} // namespace Strata::Core
