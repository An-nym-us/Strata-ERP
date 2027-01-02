// The text of the changes somebody makes to a screen on the screen itself: what may be written in it, and what is wrong with it told
// at the line. Whether the changes fit the view is asked when they are tried (OwnChanges.h).
#pragma once

#include <Strata/BaseModels.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	inline constexpr size_t LongestOwnText = 100'000; // characters; a view with all its changes may have ten times as many
	inline constexpr size_t MostFaultsTold = 50;

	// Something wrong with the changes. Line and column are counted from 1; a column of 0: the line is known, no more.
	struct FViewFault
	{
		int Line = 1, Column = 0;
		int64_t Change = -1; // which of the changes, the first being 0; -1: none in particular
		std::string Why{};
	};

	// What is wrong with a text whatever screen it is for: it cannot be read, is too much, is a whole view and no changes to
	// one, or has something in it no screen may hold: a script, a handler, a style, an address. In the language of the work.
	std::vector<FViewFault> FaultsOfText(std::string_view Text);
	// Whether there is any change in a text that can be read.
	bool HoldsChanges(std::string_view Text);
	// Refuses a view that is kept as somebody's own changes to a screen (IsOwnChanges) and is not made as those are.
	void CheckOwnView(const FRecordset& View);

} // namespace Strata::Core
