// What a move brought to a place and nobody took on yet: one reckoning, asked wherever goods are taken on, let go of, asked
// for, handed to a new step or proposed back to stock (StockBrought.cpp says what is counted).
#pragma once

#include "StockEngineParts.h"

#include <map>

namespace StockEngine
{
	// Whether a move takes goods back to where another brought them from: a return, or a correction downwards.
	bool IsReturn(const Strata::FRecordset& Move);
	// Whether a move was pushed on by a rule after what others bring: it asks for what they brought, and will.
	bool FollowsOrigin(const Strata::FRecordset& Move);
	// The moves, and the corrections that had them move more.
	Strata::FRecordset WithAdded(const Strata::FRecordset& Moves);

	// Of what `Origins` and the moves that bring for the same steps brought, how much of each quant none took yet: neither a
	// move after them nor a return. Below zero where goods beside it were taken by hand.
	std::map<FQuantKey, double> LeftOfBrought(const Strata::FRecordset& Origins);
	// The same as it is there for `Asking`, open moves after them: with what these hold themselves, no more than the quant
	// has, and without what others were promised. For no move at all: what is nobody's.
	std::map<FQuantKey, double> ThereFor(const Strata::FRecordset& Origins, const Strata::FRecordset& Asking);

	// The moves pushed on after `Origins` or after those that bring for the same steps, and how much they are to take on
	// from now on, by the rule of the step: what is there for them, and what is still to come.
	Strata::FRecordset FollowingAfter(const Strata::FRecordset& Origins);
	std::map<st_id, double> ToTakeOn(const Strata::FRecordset& Origins, const Strata::FRecordset& Asking);
	// Which of the steps pushed on after `Origins` each of the goods they brought is for, by the rule of the step: rules of
	// several shelves or packages may each take on their own. Goods that are missing here are no step's (StockRules.cpp).
	std::map<FQuantKey, st_id> StepsTakingOn(const Strata::FRecordset& Origins, const Strata::FRecordset& Steps, const std::map<FQuantKey, double>& Goods);
} // namespace StockEngine
