// Fuzz target: what another program or server says, made plain for a page and for the log (PlainText).
#include "Fuzz.h"

#include "Strata/Sdk.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"

#include <algorithm>
#include <cstddef>
#include <string>

STRATA_FUZZ_TARGET(OutsideText)
{
	using namespace Strata;
	if (Strata::HasPart(Input, "Qz7"))
	{
		return; // the two words below
	}
	const std::string_view Before = Input.substr(0, Input.size() / 2);
	const std::string_view After = Input.substr(Input.size() / 2);
	// A password and a path among whatever else is said: neither is in what comes out.
	const std::string Text = std::string(Before) + " password=Qz7hidden /srv/Qz7folder " + std::string(After);
	for (const Core::EReader Reader : {Core::EReader::Page, Core::EReader::Log})
	{
		for (const size_t Most : {size_t{0}, size_t{40}, Core::MostOutsideText})
		{
			const std::string Plain = Core::PlainText(Text, Reader, Most);
			Fuzz::Expect(Plain.size() <= Most, "a plain text is longer than asked for");
			Fuzz::Expect(Core::IsUtf8(Plain), "a plain text is not UTF-8");
			Fuzz::Expect(std::ranges::none_of(Plain, Ascii::IsControl), "a plain text has a control character");
			Fuzz::Expect(!Strata::HasPart(Plain, "Qz7hidden"), "a plain text says a password");
			Fuzz::Expect(Reader == Core::EReader::Log || !Strata::HasPart(Plain, "Qz7folder"), "a page says a path");
		}
	}
}
