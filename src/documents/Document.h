// A document before it is drawn: the words of a quotation, a delivery slip, an invoice, already read from the records and in
// the language of whoever gets it; and how the company wants its documents to look.
#pragma once

#include "documents/Paper.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>

namespace Strata::Documents
{

	struct FFact
	{
		std::string Label, Value;
	};

	struct FColumn
	{
		std::string Label;
		bool bRight = false;         // a number: its figures stand under each other
		bool bBarcode = false;       // its texts as bars, each above its text
		double Share = 0;            // hundredths of the table's width; 0: what the others leave
		std::set<size_t> StandIns{}; // the rows whose text only says that there is nothing: no bars
	};

	enum class EAlign : uint8_t
	{
		Left,
		Middle,
		Right
	};

	// Words that look alike within a sentence.
	struct FRun
	{
		std::string Text{};
		bool bBold = false, bItalic = false, bUnderlined = false;
		bool bNumber = false;          // never broken: marks stand for one that has no room in a line
		double Size = 0;               // in points; 0: as the sentence
		std::optional<FColor> Color{}; // none: as the sentence
		std::optional<FColor> Ground{};
	};
	struct FSentence
	{
		std::vector<FRun> Runs{};
		EAlign Align = EAlign::Left;
		double Size = 0; // 0: as plain words are
		std::optional<FColor> Color{};
		std::optional<FColor> Ground{}; // behind it, from side to side
	};

	// How a note looks: its edge, and what is behind its words.
	struct FNote
	{
		FColor Edge{}, Ground{};
	};

	// One thing in a column of writing.
	struct FBlock
	{
		enum class EKind : uint8_t
		{
			Words,     // a paragraph, a heading, one point of a list
			Rule,      // a line from side to side
			Signature, // a line to sign on, its words below it
			Picture,
			Square // a text as a QR code
		};
		EKind Kind = EKind::Words;
		FSentence Words{};    // of a Square its text, for whoever cannot scan it
		uint32_t Heading = 0; // 1 to 3; 0: none
		uint32_t Deep = 0;    // in how many lists it stands
		std::string Mark{};   // the dot or the number before a point of a list
		std::optional<FColor> Color{};
		std::shared_ptr<const FNote> Note{}; // the note it stands in, the same one for all of its blocks
		std::shared_ptr<const FPicture> Picture{};
		double Width = 0, Height = 0; // the most it may take, in points; 0: as it comes
	};
	using FBlocks = std::vector<FBlock>;

	// A table of the layout's own.
	struct FCell
	{
		FSentence Words{};
		bool bHeading = false;
	};
	struct FGrid
	{
		std::vector<double> Shares{}; // of each column, as FColumn::Share
		std::vector<std::vector<FCell>> Rows{};
	};

	// A line of a table that is no record's: the name of a group, or sums.
	struct FBand
	{
		size_t Before = 0;                // the row it stands above; as many as there are rows: below the last
		std::string Heading{};            // from side to side
		std::vector<std::string> Cells{}; // or a text in each column
	};

	// One part of it, in the order the layout has them.
	struct FPart
	{
		enum class EKind : uint8_t
		{
			Facts,   // "Date: 14 December 2026", side by side
			Table,   // lines under headings
			Totals,  // at the right end, the last one the sum of all
			Words,   // a text, with a heading or none
			Barcode, // a text as bars (Barcode.h), itself below them
			Blocks,  // writing of every look, in one column or in several beside each other
			Grid,    // a table of the layout's own
			Break    // what follows begins a page
		};
		EKind Kind = EKind::Words;
		std::string Heading{}, Text{};
		std::vector<FFact> Facts{}; // of Facts and Totals
		std::vector<FColumn> Columns{};
		std::vector<std::vector<std::string>> Rows{};
		bool bLarge = false;           // of Words, on a label: larger than the rest, as a price is
		std::vector<FBand> Bands{};    // of a Table, in the order of their rows
		std::vector<FBlocks> Beside{}; // of Blocks: each column's
		FGrid Grid{};
	};

	// What a layout says of its paper. Sizes are in millimetres.
	struct FSheet
	{
		std::optional<std::pair<double, double>> Paper{};   // width and height; none: the company's
		std::optional<bool> bWide{};                        // lying on its long side, or standing; none: as the paper is
		std::optional<std::pair<double, double>> Margins{}; // beside, and above and below; none: by the size of the paper
		bool bBare = false;                                 // without the company's head and foot
	};

	struct FDocument
	{
		std::string Title{};   // "Quotation S00012"
		std::string Barcode{}; // drawn beside the title
		std::vector<std::string> Addressee{};
		std::vector<FPart> Parts{};
		uint32_t Copies = 1; // of a label
		FSheet Sheet{};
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
