// The tables of a document: of records, and of the layout's own.
#pragma once

#include "documents/Pages.h"

namespace Strata::Documents
{

	// Draws the lines of `Part` under its headings, on as many pages as it takes; nothing where there are no lines.
	void DrawTable(IPaper& Paper, FPages& Pages, const FPart& Part);

	// Draws a table whose cells hold words of every look. A row of a few lines is not cut by the end of a page.
	void DrawGrid(IPaper& Paper, FPages& Pages, const FGrid& Grid);

	// How much room each needs to begin on a page.
	double HeadOfTable(IPaper& Paper, FPages& Pages, const FPart& Part);
	double HeadOfGrid(IPaper& Paper, const FPages& Pages, const FGrid& Grid);

} // namespace Strata::Documents
