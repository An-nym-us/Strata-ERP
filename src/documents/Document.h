// A document before it is drawn: the words of a quotation, a delivery slip, an invoice, already read from the records and in
// the language of whoever gets it; and how the company wants its documents to look.
#pragma once

#include "documents/Paper.h"

#include <cstdint>

namespace Strata::Documents
{

	struct FFact
	{
		std::string Label, Value;
	};

	struct FColumn
	{
		std::string Label;
		bool bRight = false; // a number: its figures stand under each other
	};

	// One part of it, in the order the layout has them.
	struct FPart
	{
		enum class EKind : uint8_t
		{
			Facts,  // "Date: 14 December 2026", side by side
			Table,  // lines under headings
			Totals, // at the right end, the last one the sum of all
			Words   // a text, with a heading or none
		};
		EKind Kind = EKind::Words;
		std::string Heading{}, Text{};
		std::vector<FFact> Facts{}; // of Facts and Totals
		std::vector<FColumn> Columns{};
		std::vector<std::vector<std::string>> Rows{};
	};

	struct FDocument
	{
		std::string Title{}; // "Quotation S00012"
		std::vector<std::string> Addressee{};
		std::vector<FPart> Parts{};
	};

	// Whose documents they are, as printed on every page.
	struct FSender
	{
		std::string Name{}, Tagline{};
		std::vector<std::string> Lines{}; // the address, and how to reach them
		std::string Footer{};
		std::optional<FPicture> Logo{};
	};

	struct FLook
	{
		std::string Name = "light"; // "light", "boxed", "bold" or "striped"
		FColor Primary{.Red = 0.12F, .Green = 0.31F, .Blue = 0.47F}, Secondary{.Red = 0.42F, .Green = 0.47F, .Blue = 0.55F};
		ELetters Letters = ELetters::Sans;
	};

	// Draws one document on new pages of `Paper`. "Page 1 / 3" is written as `PageWords` says it: "Page {0} / {1}".
	void Draw(IPaper& Paper, const FDocument& Document, const FSender& Sender, const FLook& Look, const std::string& PageWords);

} // namespace Strata::Documents
