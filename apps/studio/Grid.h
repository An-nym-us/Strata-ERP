// The grid of twelve columns the parts of an arrangement stand on: the pieces of a web page and the tiles of a dashboard. The
// editor's half of it, where a part lands and how the others make room, is editor/src/kit/grid.js.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string_view>
#include <vector>

namespace Studio
{
	inline constexpr int64_t Columns = 12, LastRow = 60, MostRows = 30; // MostRows: of one part

	// What every part says of itself, whatever it is.
	inline constexpr std::string_view PlaceKeys[] = {"id", "type", "col", "span", "row", "rows"};

	// Where a part stands: across the grid first, down it second.
	struct FGridPlace
	{
		std::array<int64_t, 2> From{{1, 1}}; // the first column and the first row, counted from 1
		std::array<int64_t, 2> Size{{1, 1}}; // how many of each
	};

	// Whether two parts have a column (`Along` 0) or a row (1) in common.
	inline bool ShareAlong(const FGridPlace& One, const FGridPlace& Other, size_t Along)
	{
		return One.From[Along] < Other.From[Along] + Other.Size[Along] && Other.From[Along] < One.From[Along] + One.Size[Along];
	}

	// Moves the parts to the beginning of the grid, along its columns (0) or its rows (1), as far as those before them let them.
	// No part goes further from the beginning than it was, so none lands on another. Whether one moved.
	inline bool SlideToStart(std::vector<FGridPlace>& Places, size_t Along)
	{
		std::vector<size_t> Order(Places.size());
		std::iota(Order.begin(), Order.end(), size_t{0});
		std::ranges::stable_sort(Order, {}, [&](size_t Nth) noexcept
		{ return Places[Nth].From[Along]; });
		bool bMoved = false;
		for (size_t Turn = 0; Turn < Order.size(); ++Turn)
		{
			FGridPlace& Place = Places[Order[Turn]];
			int64_t First = 1;
			for (size_t Before = 0; Before < Turn; ++Before)
			{
				const FGridPlace& Other = Places[Order[Before]];
				First = ShareAlong(Place, Other, 1 - Along) ? std::max(First, Other.From[Along] + Other.Size[Along]) : First;
			}
			bMoved = bMoved || First != Place.From[Along];
			Place.From[Along] = First;
		}
		return bMoved;
	}

	// Closes the holes that parts left which are not there for somebody: the others move up and to the beginning until none can go
	// further. Those that did not overlap before do not afterwards.
	inline void CloseUp(std::vector<FGridPlace>& Places)
	{
		for (bool bMoved = true; bMoved;)
		{
			const bool bUp = SlideToStart(Places, 1), bAcross = SlideToStart(Places, 0);
			bMoved = bUp || bAcross;
		}
	}
} // namespace Studio
