// Stock that lies in a package while packages are switched off (settings). Nobody is shown the package then, so its goods
// count as lying loose at their place, wherever stock is looked for or shown: this file says so for all of them.
//   A quantity of goods is told by product, place, lot and owner alone (AsShown): a count has one line for it, a pick
//   round one stop.
//   What is done takes the goods from wherever they lie there (SettlePackages): from where its line says first, then
//   loose, then out of the packages.
// Nothing is unpacked by the switch itself: packages switched on again are as they were, but for what was taken out.
#pragma once

#include "StockPackageParts.h"

namespace StockEngine
{
	// The key as people are shown it: without its package while packages are off (`bPackages`: UsesPackages, asked once).
	constexpr FQuantKey AsShown(const FQuantKey& Key, bool bPackages) noexcept
	{
		return {.Product = Key.Product, .Location = Key.Location, .Lot = Key.Lot, .Package = bPackages ? Key.Package : 0, .Owner = Key.Owner};
	}
	// Keeps the packages stock moves in for lines about to be done, before the quants (the order at the top of
	// StockEngine.cpp), and settles what nobody can say of them while they are off: a line short of stock is given what
	// lies in other packages there, split where that takes several; a package not taken whole is left behind
	// (OpenPackagesTakenInPart). Gives the lines that are done now. `Doing`: the moves; `Lines`: those of their lines to do.
	Strata::FRecordset SettlePackages(const Strata::FRecordset& Doing, const Strata::FRecordset& Lines);
	// Refuses to switch packages on or off while something is being counted: the count's lines were made of stock as it was
	// shown at its start, and would stand for other goods.
	void RequireNothingCounted(const Strata::FEnv& Where);
} // namespace StockEngine
