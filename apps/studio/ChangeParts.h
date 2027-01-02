// How a change to a screen becomes a piece of the inheriting view: what the changes of a screen (Changes.cpp) and those of a printed
// document (PaperChanges.cpp) are both written with. Whatever is not as Changes.h says is refused.
#pragma once

#include "Documents.h"

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace Studio
{
	template <size_t Count>
	bool IsAmong(const std::array<std::string_view, Count>& Known, std::string_view Asked)
	{
		return std::ranges::find(Known, Asked) != Known.end();
	}

	// The beginning of a change to what stands at a place, up to where its tag is closed. `bAnyKind`: also of an element nobody can
	// pick.
	std::string Opening(const FDocument& Place, std::string_view Position, bool bAnyKind = false);

	// Gives what stands at a place an attribute; an empty value takes it away.
	std::string SettingOf(const FDocument& Place, const std::string& Attribute, const std::string& Value);

	// Puts an element where a change says.
	std::string PuttingOf(const FDocument& Change, const std::string& Element);

	std::string MoveOf(const FDocument& Change);
	std::string RoleSettingOf(const FDocument& Change);

	// The number people change when they put rows in order by dragging them, and whether a change makes a column the grip for that.
	inline constexpr std::string_view OrderField = "sequence";
	bool IsGrip(const FDocument& Change);

	// What is so only at times, and the bar over the columns of a board (ScreenRules.cpp). Which fields there are, and what each can be
	// asked, RequireScreenRules says.
	std::string WhenOf(const FDocument& Change);
	std::string BarOf(const FDocument& Change);

	// A new filter of a search, other rules for one of an app, and what a link offers (Filters.cpp). Which fields there are RequireSearches
	// and RequireLimits say.
	std::string FilterOf(const FDocument& New);
	std::string RulesOf(const FDocument& Change);
	std::string LimitOf(const FDocument& Change);

	// One change of a printed document as a piece of the view (PaperChanges.cpp).
	std::string PaperChangeOf(const FDocument& Change);
} // namespace Studio
