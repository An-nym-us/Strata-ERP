// Fuzz target: a picture somebody put on the website, whose notes are taken out before it goes to visitors (PictureNotes.h).
#include "Fuzz.h"

#include "records/PictureNotes.h"

#include <string>
#include <string_view>

STRATA_FUZZ_TARGET(PictureNotes)
{
	constexpr size_t MostAdded = 60; // the notes of how it is turned, written anew
	const std::string Once = Strata::Core::WithoutNotes(Input);
	if (Once.size() > Input.size() + MostAdded)
	{
		Strata::Fuzz::Found("a picture without its notes is longer than with them");
	}
	if (Strata::Core::WithoutNotes(Once) != Once)
	{
		Strata::Fuzz::Found("a picture without notes had notes left to take out");
	}
}
