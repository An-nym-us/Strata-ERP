// Fuzz target: a letter as a stranger's mail server hands it over (Mail::Wire::Parse), and what is shown of it. Reading
// never refuses a letter: whatever it is, the mailbox goes on to the next. Its words must be UTF-8, which the database asks for,
// and no more than what is kept of a letter's text; of what is cut nothing is lost.
#include "Fuzz.h"

#include <cstddef>

#include <json.hpp>

#include <mail/wire/Mime.h>

STRATA_FUZZ_TARGET(Letter)
{
	using namespace Strata;
	const Mail::Wire::FLetter Letter = Mail::Wire::Parse(Input);
	const Mail::Wire::FAnswerParts Parts = Mail::Wire::SplitAnswer(Letter.Text);
	Fuzz::Expect(Parts.New.size() + Parts.Earlier.size() <= Letter.Text.size() + 2, "an answer says more than its letter");
	for (const std::string& Text : {Letter.Subject, Letter.Text, Letter.Html, Letter.From.Name, Letter.MessageId, Parts.New, Parts.Earlier})
	{
		try
		{
			nlohmann::json(Text).dump();
		}
		catch (const nlohmann::json::exception&)
		{
			Fuzz::Found("a letter's words are not UTF-8");
		}
	}
	constexpr size_t Most = 100;
	const Mail::Wire::FLetter Short = Mail::Wire::Parse(Input, Most);
	Fuzz::Expect(Short.Text.size() <= Most && Short.Html.size() <= Most, "more is kept of a letter than was asked for");
	if (Short.bCut || Short.bNotText)
	{ // the copy whoever reads the record gets says all the letter says, and names no letter
		Fuzz::Expect(!Short.Files.empty() && Short.Files.back().Name == Mail::Wire::WholeLetterName, "what is not shown of a letter is lost");
		const Mail::Wire::FLetter Copy = Mail::Wire::Parse(Short.Files.back().Bytes);
		Fuzz::Expect(Copy.Text == Letter.Text && Copy.Html == Letter.Html && Copy.Subject == Letter.Subject && Copy.From.Address == Letter.From.Address, "the copy of a letter says something else than the letter");
		Fuzz::Expect(Copy.MessageId.empty() && Copy.References.empty() && Copy.To.empty() && Copy.CopiesTo.empty(), "the copy of a letter names letters, or whom it went to");
	}
	Fuzz::Expect(Short.bCut || Short.Text == Letter.Text, "a letter is cut and does not say so");
	for (const Mail::Wire::FEnclosed& File : Letter.Files)
	{
		Fuzz::Expect(File.Bytes.size() <= Input.size(), "a file is bigger than the letter it came in");
	}
}
