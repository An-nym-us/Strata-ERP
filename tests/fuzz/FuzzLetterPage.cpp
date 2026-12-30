// Fuzz target: a letter's page of HTML read as words (TextOfHtml). What comes out is text: shown as a page again it holds no
// tag that was not written as words.
#include "Fuzz.h"
#include "Strata/Sdk.h"

#include <string>

#include <mail/wire/Mime.h>

STRATA_FUZZ_TARGET(LetterPage)
{
	using namespace Strata;
	const std::string Text = Mail::Wire::TextOfHtml(Input);
	const std::string Page = Mail::Wire::HtmlOfText(Text);
	Fuzz::Expect(!Strata::HasPart(Page, "<script") && !Strata::HasPart(Page, "<img"), "a letter's words became tags");
}
