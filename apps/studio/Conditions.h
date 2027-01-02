// The rules of a filter somebody made, as the client's rule builder gives them and as Odoo writes them:
// [["state", "in", ["sale"]], "|", ["amount", ">", 5], ["partner_id", "any", [...]]]. They are data and stay data: a closed
// list of operators, plain names, and values written out here.
#pragma once

#include "Documents.h"

namespace Studio
{
	// The conditions as a view holds them. Anything but whole, plain conditions is refused.
	std::string ConditionsText(const FDocument& Conditions);

	// The same conditions as a search of the server's own, which passes on their values as values. Refused as above; which fields
	// there are, and what may be asked of each, the search says itself.
	Strata::FDomain ConditionsDomain(const FDocument& Conditions);

	// A text, a number, yes or no as the server's own code passes it on. It views the text of the document.
	Strata::FValue PlainValue(const FDocument& Value);

	// The conditions a part of a printed document has, as its view holds them: [('state', '=', 'sale')], none for an empty list.
	// Another reader reads them, so they are fewer: a field, one of = != < > <= >= and a value, five at the most, all of which hold.
	std::string PrintRulesText(const FDocument& Rules);

	// The fields they are about; one of linked records by the whole way there, as "partner_id.country_id". More than 200
	// conditions in all, or a way of more than 200 letters, is refused.
	std::vector<std::string> FieldsIn(const FDocument& Conditions);

	// Whether the engine keeps to the attribute `and_domain` of a field, the rules for what it offers beside the app's own. Not yet: so
	// nobody can make any, and the editor shows nothing of them (LIMITS_HOLD in LinkLimit.vue).
	inline constexpr bool bLimitsHold = false;
	// Refuses limits of links while they do not hold.
	void RequireHeld(bool bHold);

	// Names of fields, elements and roles are of these letters: nothing in one can end the quotes it is written in.
	inline bool IsPlainName(std::string_view Name)
	{
		return !Name.empty() && std::ranges::all_of(Name, [](char Letter) noexcept
		{ return (Letter >= 'a' && Letter <= 'z') || (Letter >= 'A' && Letter <= 'Z') || (Letter >= '0' && Letter <= '9') || Letter == '_' || Letter == '.' || Letter == '-'; });
	}
} // namespace Studio
