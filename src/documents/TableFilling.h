// Fills the tables of a printed layout: one of the records a field lists, and one of the layout's own.
#pragma once

#include "Strata/Sdk.h"
#include "documents/Document.h"
#include "documents/ValueWords.h"
#include "documents/WordsReading.h"

#include <pugixml.hpp>

#include <string>

namespace Strata::Documents
{

	// The label a <field> stands under: its own, or that of the field it ends at.
	std::string LabelOf(const pugi::xml_node& Node, const Core::FModelClass* Model);

	// <field name="line_ids"><list>…: without rows where there is nothing to print, or whoever prints may not see it.
	FPart ListedTable(const pugi::xml_node& Node, const FRecordset& Record, const FValueWords& Values);

	// <table>: its cells, as many in each row as the widest has; without rows where nothing is in it.
	FPart OwnTable(const pugi::xml_node& Node, const FRecordset& Record, const FWordsReading& Reading);

} // namespace Strata::Documents
