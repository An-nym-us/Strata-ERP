// Fuzz target: a sequence's prefix or suffix as an administrator writes it ("S%(y)s/%(month)s/"), filled in for now
// (Detail::SequenceText, 314). Whatever is written, it gives a text or refuses with what a sequence may say.
#include "Fuzz.h"

#include <string>

#include <base/models/ir_sequence.h>

STRATA_FUZZ_TARGET(Sequence)
{
	const std::string Text = Strata::Detail::SequenceText(Input);
	Strata::Fuzz::Expect(Text.size() <= (Input.size() * 2) + 16, "a filled-in prefix grows more than its parts can");
}
