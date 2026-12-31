// Writing of every look (FBlock, FSentence): cut into strips from side to side, each as deep as a line of writing or a picture, which
// are then put on the pages, one column of them or several beside each other. A page ends between two strips, never within one.
#pragma once

#include "documents/Document.h"
#include "documents/Pages.h"

#include <functional>
#include <memory>
#include <vector>

namespace Strata::Documents
{

	// How large a picture is drawn: its own shape, within what the block says and the room there is.
	struct FPlaced
	{
		double Width = 0, Height = 0;
	};
	FPlaced PlacedIn(const FBlock& Block, double Width, double Height) noexcept;

	// Words of one look on a line.
	struct FPiece
	{
		double FromLeft = 0, Width = 0;
		std::string Text{};
		FTextStyle Style{};
		bool bUnderlined = false;
		std::optional<FColor> Ground{};
	};
	struct FStrip
	{
		double Deep = 0;
		double Needs = 0;    // room there has to be below it on the page
		bool bGap = false;   // nothing but white, which no page begins with
		bool bStays = false; // on the page of what follows it, as a heading does
		std::vector<FPiece> Pieces{};
		std::optional<FColor> Ground{};
		std::shared_ptr<const FNote> Note{};
		const FBlock* Drawn = nullptr; // the block itself, of what is no words
		FPlaced Placed{};
	};
	using FStrips = std::vector<FStrip>;

	// Works out what each strip that stays with the next one needs below it. `After`: what follows them all needs to begin on a page;
	// `Highest`: how much a page holds, and what is deeper together is not kept so.
	void KeepTogether(FStrips& Strips, double Highest, double After);

	// The lines a sentence takes in this width, `FromLeft` from the column's own left.
	struct FLineRoom
	{
		double FromLeft = 0, Width = 0;
	};
	void AddSentence(IPaper& Paper, const FSentence& Sentence, const FTextStyle& Plain, const FLineRoom& Room, FStrips& Out);

	// What stands for a number that has no room in a line so wide: "###", or as many of them as fit. A part of it would read as another.
	std::string MarksWithin(IPaper& Paper, const FTextStyle& Style, double Width);

	// A column of strips, and where it stands on the page.
	struct FStripColumn
	{
		double FromLeft = 0, Width = 0;
		FStrips Strips{};
	};
	// Draws columns beside each other, on as many pages as it takes. `Together`: columns no deeper than this are not cut where a new page
	// holds them whole. `Behind` is asked to draw what is behind them on each page, before them: from there on, so deep.
	void DrawStrips(IPaper& Paper, FPages& Pages, const std::vector<FStripColumn>& Columns, double Together, const std::function<void(double, double)>& Behind);

	// How much room columns need to begin on a page.
	double HeadOfColumns(const std::vector<FStripColumn>& Columns) noexcept;

	// The writing of `Part` in strips, which hold on to its blocks. `After`: the room what follows it needs, for a heading at its end.
	std::vector<FStripColumn> ColumnsOfBlocks(IPaper& Paper, const FPages& Pages, const FPart& Part, double After);
	// Whether a part ends in a heading, which is to stay with the part after it.
	bool EndsInHeading(const FPart& Part) noexcept;

} // namespace Strata::Documents
