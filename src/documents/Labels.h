// Labels: many small documents on one sheet, as rolls and sheets of stickers have them. A layout is one of labels when its <document>
// says how many stand on a page: labels="4x12", four beside and twelve below each other.
#pragma once

#include "documents/Document.h"

#include <pugixml.hpp>

#include <cstdint>
#include <optional>
#include <vector>

namespace Strata::Documents
{

	struct FLabelSheet
	{
		uint32_t Across = 1, Down = 1;
		// The paper's own size, in millimetres, where the layout names one (paper="57x32", a roll); else it is the company's.
		std::optional<std::pair<double, double>> Paper{};
	};

	// Nothing for a layout that is not one of labels; refused where what it says is no sheet.
	std::optional<FLabelSheet> LabelSheetOf(const pugi::xml_node& Root);

	// Each document on so many labels as it asks for (FDocument::Copies), one after the other, a new page whenever one is full.
	void DrawLabels(IPaper& Paper, const std::vector<FDocument>& Documents, const FLabelSheet& Sheet);

} // namespace Strata::Documents
