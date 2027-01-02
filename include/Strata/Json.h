// JSON (`#include <json.hpp>`): nlohmann's library, which leaves its checks out of a finished program, with them left in. Asking a
// value for a name it does not have read stray memory, and asking a list for a place past its end did too or stopped the server;
// here it throws a nlohmann::json::exception, as asking a number for a name always did, and the request is refused. One thing stays
// the asker's to look at first: back() of an empty list. The host, every app and every test have their JSON from this one file, for
// the library is made of templates, and a program with two versions of one is broken.
#pragma once

#if defined(INCLUDE_NLOHMANN_JSON_HPP_) || defined(INCLUDE_NLOHMANN_JSON_FWD_HPP_) || defined(JSON_ASSERT)
#	error "nlohmann's own headers come before <json.hpp>, or JSON_ASSERT is set: its checks would be left out. Include <json.hpp> alone"
#endif

// All that the library includes of the standard library stands here, so that nothing but the library is between the push and the pop below.
#include <algorithm>
#include <any>
#include <array>
#include <cctype>
#include <cerrno>
#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <forward_list>
#include <functional>
#include <iomanip>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <valarray>
#include <vector>
#include <version>

namespace Strata::CheckedJson
{
	// Throws: a check of the library, or of a list below, does not hold.
	[[noreturn]] inline void RefuseMissing();

	// The items of a JSON list, which refuses a place it does not have.
	template <typename ItemType, typename... AllocatorTypes>
	class TItems : public std::vector<ItemType, AllocatorTypes...>
	{
		using FItems = std::vector<ItemType, AllocatorTypes...>;

		void RequirePlace(FItems::size_type Index) const
		{
			if (Index >= this->size())
			{
				RefuseMissing();
			}
		}

	public:
		using FItems::FItems;

		FItems::reference operator[](FItems::size_type Index)
		{
			RequirePlace(Index);
			return FItems::at(Index);
		}
		FItems::const_reference operator[](FItems::size_type Index) const
		{
			RequirePlace(Index);
			return FItems::at(Index);
		}
	};
} // namespace Strata::CheckedJson

// The library's checks. A few stand in functions that may not throw, where one that fails ends the program. They ask only what the
// library itself has seen to before: that a value still has its own memory, that the sums which write a finite number come out,
// that a byte of a text falls within the library's table. Nothing read from outside changes any of these.
// review: that list, at every new release of the library: a check in a function that may not throw must not hang on what was read
// speed: an answer of 40,000 records (6.5 MB) is made and written in 387 ms with the checks, in 349 without them
#define JSON_ASSERT(Holds) ((Holds) ? static_cast<void>(0) : ::Strata::CheckedJson::RefuseMissing())

// The library's own forward declarations (nlohmann/json_fwd.hpp), the same but for the list type, so that nlohmann::json and
// nlohmann::ordered_json themselves have the checked one and no author has to remember another name.
#define INCLUDE_NLOHMANN_JSON_FWD_HPP_
namespace nlohmann::inline json_abi_v3_12_0
{
	template <typename T = void, typename SFINAE = void>
	struct adl_serializer;

	template <template <typename, typename, typename...> class ObjectType = std::map,
	          template <typename, typename...> class ArrayType = Strata::CheckedJson::TItems,
	          class StringType = std::string, class BooleanType = bool,
	          class NumberIntegerType = std::int64_t, class NumberUnsignedType = std::uint64_t, class NumberFloatType = double,
	          template <typename> class AllocatorType = std::allocator,
	          template <typename, typename = void> class JSONSerializer = adl_serializer,
	          class BinaryType = std::vector<std::uint8_t>, class CustomBaseClass = void>
	class basic_json;

	template <typename RefStringType>
	class json_pointer;

	using json = basic_json<>;

	template <class, class, class, class>
	struct ordered_map;

	using ordered_json = basic_json<nlohmann::ordered_map>;
} // namespace nlohmann::inline json_abi_v3_12_0

// gcc says of the library's sums, and of the checks above within them, that it takes them never to run over: said and not stopping
// there alone (cmake/warnings-shown.txt).
#if defined(__GNUC__) && !defined(__clang__)
#	pragma GCC diagnostic push
#	pragma GCC diagnostic warning "-Wstrict-overflow"
#	pragma GCC diagnostic warning "-Wstrict-overflow=5" // as much is asked as everywhere: the line above alone would ask less from here on
#endif
#include <nlohmann/json.hpp>
#if defined(__GNUC__) && !defined(__clang__)
#	pragma GCC diagnostic pop
#endif

inline void Strata::CheckedJson::RefuseMissing()
{
	// The 403 is the library's number for a name that is not there.
	throw nlohmann::json::out_of_range::create(403, "asked for a name or a place that is not there", nullptr);
}

namespace Strata
{
	// Whether JSON text opens more than `Most` brackets inside each other, found in one pass without reading it. What copies, writes
	// out or walks through JSON calls itself once per level, so a text of a million brackets would run the program out of stack.
	inline bool IsJsonDeeperThan(std::string_view Text, int Most)
	{
		int Depth = 0;
		bool bText = false;
		for (size_t At = 0; At < Text.size(); ++At)
		{
			const char Character = Text.at(At);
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

	// JSON text as anybody may have sent it, or another program answered it, also inside a request's own: what is none, or goes
	// deeper than `Deepest`, comes out discarded (is_discarded()), and is no object and no list. How long it may be is the caller's to say.
	inline nlohmann::json ReadJson(std::string_view Text, int Deepest = 64)
	{
		// fuzzed: MailProviderAnswers (what a provider says), WebsitePage and StudioChanges (what a person writes)
		return IsJsonDeeperThan(Text, Deepest) ? nlohmann::json(nlohmann::json::value_t::discarded) : nlohmann::json::parse(Text, nullptr, false);
	}

	// The whole number a value is, when an int64_t holds it. nlohmann's own word for "whole" is also true of numbers from 2^63 on,
	// and its get() makes negative ones of them.
	template <typename TJson>
	std::optional<int64_t> WholeNumberIn(const TJson& Value) // since 19
	{
		if (!Value.is_number_integer() || (Value.is_number_unsigned() && !std::in_range<int64_t>(Value.template get<uint64_t>())))
		{
			return std::nullopt;
		}
		return Value.template get<int64_t>();
	}
} // namespace Strata
