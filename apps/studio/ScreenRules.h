// What is on a screen, asked for or locked only sometimes, and the bar over the columns of a board: which rules the records of a
// screen can be asked. How they are written is in ScreenRules.cpp too (WhenOf and BarOf in ChangeParts.h).
#pragma once

#include "Documents.h"

namespace Studio
{
	// The records a change of what stands at a place is about: the lines, for a column.
	Strata::FRecordset RecordsAt(const Strata::FRecordset& Records, const FDocument& Place);

	// Refuses the first of these changes with a rule or a bar that the records cannot be asked: a field that is not there, one that has
	// no plain value, a value of another kind. What is said of a column is asked of the lines. No record is read. `Records`: any of the
	// screen's model, under Sudo; `Changes`: what LayerOf took.
	void RequireScreenRules(const Strata::FRecordset& Records, const FDocument& Changes);
} // namespace Studio
