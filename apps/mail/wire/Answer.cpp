// What somebody wrote in an answer, apart from the letters they answered, which mail programs put below it (Mime.h).
#include "Mime.h"
#include "Strata/Sdk.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Mail::Wire
{
	namespace
	{

		constexpr size_t MostLines = 200000; // each line of a text takes room here: of one with more, nothing is told apart

		std::string_view WithoutBlanks(std::string_view Text)
		{
			const size_t From = Text.find_first_not_of(" \t\r");
			return From == std::string_view::npos ? std::string_view() : Text.substr(From, Text.find_last_not_of(" \t\r") - From + 1);
		}

		std::vector<std::string_view> LinesOf(std::string_view Text)
		{
			std::vector<std::string_view> Out;
			for (size_t At = 0; At <= Text.size();)
			{
				const size_t End = std::min(Text.find('\n', At), Text.size());
				Out.push_back(Text.substr(At, End - At));
				At = End + 1;
			}
			return Out;
		}

		bool IsQuoted(std::string_view Line)
		{
			return WithoutBlanks(Line).starts_with('>');
		}

		// The line before one, without the blanks around it; empty where there is none.
		std::string_view LineBefore(const std::vector<std::string_view>& Lines, size_t At)
		{
			return At == 0 ? std::string_view() : WithoutBlanks(Lines.at(At - 1));
		}

		// "From: Bob <bob@example.com>", in whatever language: a word or two, a colon, and something.
		bool IsHeading(std::string_view Line)
		{
			const std::string_view Text = WithoutBlanks(Line);
			const size_t Colon = Text.find(':');
			return Colon > 1 && Colon < 24 && Colon + 1 < Text.size() && (Text.at(Colon + 1) == ' ' || Text.at(Colon + 1) == '\t' || Text.at(Colon + 1) == '*');
		}

		// The first line of the quoted lines a text ends with; its size when it ends with none.
		size_t QuoteAtEnd(const std::vector<std::string_view>& Lines)
		{
			size_t First = Lines.size();
			for (size_t At = Lines.size(); At > 0 && (IsQuoted(Lines.at(At - 1)) || WithoutBlanks(Lines.at(At - 1)).empty()); --At)
			{
				First = IsQuoted(Lines.at(At - 1)) ? At - 1 : First;
			}
			if (First == Lines.size())
			{
				return First;
			}
			// "On Monday Bob wrote:" stands above them, on one line or on two.
			size_t Above = First;
			while (Above > 0 && LineBefore(Lines, Above).empty())
			{
				--Above;
			}
			if (!LineBefore(Lines, Above).ends_with(':'))
			{
				return First;
			}
			--Above;
			const bool bDated = Lines.at(Above).find_first_of("0123456789") != std::string_view::npos; // without the day it goes on from the line before
			return bDated || Above == 0 ? Above : Above - 1;
		}

		// The first line of the headings Outlook puts above the letter it quotes whole: three or more, one with an address.
		size_t HeadingsAt(const std::vector<std::string_view>& Lines)
		{
			size_t Headings = 0; // that stand one below the other, up to this line
			bool bAddress = false;
			for (size_t At = 0; At < Lines.size(); ++At)
			{
				const bool bHeading = IsHeading(Lines.at(At));
				Headings = bHeading ? Headings + 1 : 0;
				bAddress = bHeading && (bAddress || Strata::HasPart(Lines.at(At), '@'));
				if (Headings >= 3 && bAddress)
				{
					return At + 1 - Headings;
				}
			}
			return Lines.size();
		}

		// A line drawn above what is quoted goes with it: "-----Original Message-----", "________".
		bool IsDrawn(std::string_view Line)
		{
			const std::string_view Text = WithoutBlanks(Line);
			return Text.starts_with("-----") || Text.starts_with("_____");
		}

	} // namespace

	FAnswerParts SplitAnswer(std::string_view Text)
	{
		if (std::cmp_greater_equal(std::ranges::count(Text, '\n'), MostLines))
		{
			return {.New = std::string(Text), .Earlier = {}};
		}
		const std::vector<std::string_view> Lines = LinesOf(Text);
		size_t From = std::min(QuoteAtEnd(Lines), HeadingsAt(Lines));
		while (From > 0 && From < Lines.size() && (IsDrawn(Lines.at(From - 1)) || WithoutBlanks(Lines.at(From - 1)).empty()))
		{
			--From;
		}
		if (From == Lines.size() || From == 0)
		{ // nothing is quoted, or everything is: a letter passed on without a word
			return {.New = std::string(Text), .Earlier = {}};
		}
		const auto Cut = Strata::NumberAs<size_t>(Lines.at(From).data() - Text.data());
		const auto Clean = [](std::string_view Part)
		{
			const size_t First = Part.find_first_not_of("\r\n");
			const size_t Last = Part.find_last_not_of(" \t\r\n");
			return First == std::string_view::npos || Last == std::string_view::npos ? std::string() : std::string(Part.substr(First, Last - First + 1));
		};
		return {.New = Clean(Text.substr(0, Cut)), .Earlier = Clean(Text.substr(Cut))};
	}

} // namespace Mail::Wire
