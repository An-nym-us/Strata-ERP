// The one place the host core reads JSON text: checking what a Json field is given, and how deep JSON text goes.
#include "basics/OutsideJson.h"
#include "basics/ReadInOrder.h"
#include "basics/Values.h"

#include <json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Core
{

	bool NestedDeeperThan(std::string_view Json, int Most)
	{
		return IsJsonDeeperThan(Json, Most);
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

	nlohmann::ordered_json ReadOutsideJson(std::string_view Text, bool bThrow)
	{
		if (NestedDeeperThan(Text, DeepestJson))
		{
			if (bThrow)
			{
				throw nlohmann::ordered_json::parse_error::create(101, Text.size(), "nested deeper than " + std::to_string(DeepestJson), nullptr);
			}
			return nlohmann::ordered_json::value_t::discarded;
		}
		// fuzzed: Request, Routes, Session (every request body)
		return ReadInOrder<nlohmann::json, nlohmann::ordered_json>(Text, bThrow);
	}

	std::optional<int64_t> WholeNumberIn(const nlohmann::ordered_json& Value)
	{
		if (!Value.is_number_integer() || (Value.is_number_unsigned() && !std::in_range<int64_t>(Value.get<uint64_t>())))
		{
			return std::nullopt;
		}
		return Value.get<int64_t>();
	}

} // namespace Strata::Core
