// Fuzz target: dates and times written as text (FDateValue::Parse, FDatetimeValue::Parse).
// What is taken must be written back the way Odoo writes it and read again as the same moment.
#include "Fuzz.h"
#include "Strata/Sdk.h"

using namespace Strata;

STRATA_FUZZ_TARGET(Dates)
{
	FDateValue Day;
	FDateValue DayAgain;
	if (FDateValue::Parse(Input, Day))
	{
		Fuzz::Expect(FDateValue::Parse(Day.ToString(), DayAgain) && DayAgain == Day, "a date does not read back as itself");
	}
	FDatetimeValue Moment;
	FDatetimeValue MomentAgain;
	if (FDatetimeValue::Parse(Input, Moment))
	{
		Fuzz::Expect(FDatetimeValue::Parse(Moment.ToString(), MomentAgain) && MomentAgain == Moment, "a date and time does not read back as itself");
	}
}
