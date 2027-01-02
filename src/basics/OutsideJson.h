// JSON text from outside (a request, a cell of a sheet) read in a time that grows with its length and no more.
#pragma once

#include <json.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace Strata::Core
{
	// The kind of JSON that keeps keys in order looks each new key up among those before it, so an object of very many keys
	// took the square of their number to read. This reads into the kind that sorts its keys, then moves them over as they are:
	// keys come out sorted, and of a key given twice the last is kept. Deeper than DeepestJson, or not JSON: discarded, or,
	// with bThrow, nlohmann's parse_error, which says where.
	nlohmann::ordered_json ReadOutsideJson(std::string_view Text, bool bThrow = false);

	// The most memory that takes at one moment, told from the text's signs before it is read: never less than is taken, for a
	// body of ordinary records about a third more.
	//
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
	// WorkMeasureTests.cpp holds each of these against what is really taken.
	// review: whether these numbers are never too low, for any text, compiler or later release of the library: a memory limit rests on it
	constexpr size_t TakenByReading(std::string_view Text) noexcept
	{
		constexpr size_t OfComma = 58;
		constexpr size_t OfList = 72;
		constexpr size_t OfObject = 128;
		constexpr size_t OfName = 52;
		constexpr size_t OfQuote = 25;
		constexpr size_t Short = 15;
		constexpr size_t OfLongText = 40;
		constexpr size_t MoreOfOne = 4;
		constexpr size_t OfWay = 8192;
		size_t Taken = 0;
		size_t Longest = 0;
		size_t Begins = 0;
		size_t At = 0;
		const auto Ends = [&]() noexcept
		{
			if (const size_t Length = At - Begins; Length > Short)
			{
				Taken += OfLongText + Length;
				Longest = (std::max)(Longest, Length); // in brackets: windows.h has a macro of this name
			}
			Begins = At + 1;
		};
		for (const char Letter : Text)
		{
			switch (Letter)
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
					Ends();
					break;
				default:
					break;
			}
			++At;
		}
		Ends();
		return OfWay + Taken + (MoreOfOne * Longest);
	}

	// The whole number a value is, when an int64_t holds it (Strata::WholeNumberIn).
	std::optional<int64_t> WholeNumberIn(const nlohmann::ordered_json& Value);

	// A list Strata keeps as JSON in a text field, of whole numbers or of texts; of nothing kept an empty one. None when the text is
	// no such list: a restore, an import or another program can leave any text in the database, and get() throws at it.
	template <typename T>
	std::optional<std::vector<T>> KeptList(std::string_view Text)
	{
		std::optional<std::vector<T>> Out(std::in_place);
		if (Text.empty())
		{
			return Out;
		}
		const nlohmann::ordered_json Read = ReadOutsideJson(Text);
		const bool bList = Read.is_array() && std::ranges::all_of(Read, [](const nlohmann::ordered_json& One)
		{
			if constexpr (std::is_same_v<T, std::string>)
			{
				return One.is_string();
			}
			else
			{
				return WholeNumberIn(One).has_value();
			}
		});
		if (bList)
		{
			*Out = Read.get<std::vector<T>>();
		}
		else
		{
			Out.reset();
		}
		return Out;
	}
} // namespace Strata::Core
