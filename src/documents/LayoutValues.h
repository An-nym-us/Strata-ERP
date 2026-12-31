// What the attributes of a printed layout may say (docs/DOCUMENTS.md): whole numbers within bounds, colours of six digits, and words of
// closed lists. Anything else is refused in words that name the attribute and what it takes.
#pragma once

#include "documents/Document.h"

#include <pugixml.hpp>

#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

namespace Strata::Documents
{

	inline constexpr double PointsPerMillimetre = 72 / 25.4;

	[[noreturn]] void RefuseValue(const pugi::xml_node& Node, const char* Name, std::string_view Takes);

	// Nothing where the element has no attribute of that name.
	std::optional<int64_t> NumberWithin(const pugi::xml_node& Node, const char* Name, int64_t Least, int64_t Most);
	std::optional<FColor> ColorSaid(const pugi::xml_node& Node, const char* Name);
	EAlign AlignSaid(const pugi::xml_node& Node); // on the left where nothing is said
	double SizeSaid(const pugi::xml_node& Node);  // in points; 0 where nothing is said

	// "4x12": two whole numbers from `Least` to their most.
	std::optional<std::pair<uint32_t, uint32_t>> PairIn(std::string_view Said, uint32_t Least, uint32_t MostFirst, uint32_t MostSecond) noexcept;

	// What a layout says of its paper.
	FSheet SheetOf(const pugi::xml_node& Root);
	// The width and height a sheet has, in millimetres, on a company's paper of that size.
	std::pair<double, double> SizeOfSheet(const FSheet& Sheet, const std::pair<double, double>& Paper) noexcept;

} // namespace Strata::Documents
