// Sheets of labels: printed documents of which many stand on one sheet of paper (docs/DOCUMENTS.md, `labels`). How one may be divided,
// for arranging one that is there (PaperChanges.cpp, Paper.cpp) and for making a new one (OwnDocuments.cpp).
#pragma once

#include "Documents.h"

#include <string>
#include <string_view>

namespace Studio
{
	// Whether this says how many labels stand beside and below each other, "4x12", in the one way there is.
	bool AreLabels(std::string_view Value);

	// Whether this is the size of one sheet, "57x32", as small as a label on a roll can be. A letter needs more (IsLetterPaper).
	bool IsSheetSize(std::string_view Value);
	bool IsLetterPaper(std::string_view Value);

	// Whether a line has room on each of these labels. `Size`: of a roll, empty where the paper is the company's, which always has it.
	// Both as the two above take them.
	bool HasRoomForLine(std::string_view Labels, std::string_view Size);
	[[noreturn]] void RefuseSmallLabel();

	// What a new document says of its sheet, {"across", "down", "paper": [57, 32]}, as attributes of its outermost element; "paper" only for
	// a roll. Empty for an empty text: it is a letter then. Refuses what is no such sheet.
	std::string NewSheetOf(std::string_view Sheet);
} // namespace Studio
