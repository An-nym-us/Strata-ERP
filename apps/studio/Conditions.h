// The rules of a filter somebody made, as the client's rule builder gives them and as Odoo writes them:
// [["state", "in", ["sale"]], "|", ["amount", ">", 5], ["partner_id", "any", [...]]]. They are data and stay data: a closed
// list of operators, plain names, and values written out here.
#pragma once

#include "Documents.h"

namespace Studio
{
	// The conditions as a view holds them. Anything but whole, plain conditions is refused.
	std::string ConditionsText(const FDocument& Conditions);

	// The fields they are about; one of linked records by the whole way there, as "partner_id.country_id". More than 200
	// conditions in all, or a way of more than 200 letters, is refused.
	std::vector<std::string> FieldsIn(const FDocument& Conditions);

	// Names of fields, elements and roles are of these letters: nothing in one can end the quotes it is written in.
	bool IsPlainName(std::string_view Name);
} // namespace Studio
