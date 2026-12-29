// The names PostgreSQL keeps for an index or a rule: Odoo's own, and the tagged one that a clash with another table takes instead (327).
#pragma once

#include "basics/Crypto.h"

#include <string>

namespace Strata::Core
{

	// Odoo's name for the index of a column: <table>_<column>_idx, or _part_idx for any part of a text.
	inline std::string OdooIndexName(const std::string& Table, const std::string& Column, bool bAnyPart)
	{
		return Crypto::NameForDatabase(Table + "_" + Column + (bAnyPart ? "_part_idx" : "_idx"));
	}

	// Odoo's name for a rule of a table: <table>_<rule name>.
	inline std::string OdooRuleName(const std::string& Table, const std::string& RuleName)
	{
		return Crypto::NameForDatabase(Table + "_" + RuleName);
	}

	// The trigger that carries what is written to a column over to the one that takes its place.
	inline std::string CarryName(const std::string& Column)
	{
		return Crypto::NameForDatabase("strata_carry_" + Column);
	}

	// What tells an index's clash tag apart from another's: the table and the column, which a name cut short
	// may no longer tell apart.
	inline std::string IndexClashKey(const std::string& Table, const std::string& Column)
	{
		return Table + "." + Column;
	}

	// What tells a rule's clash tag apart from another's: the table and the name it was asked for.
	inline std::string RuleClashKey(const std::string& Table, const std::string& Base)
	{
		return Table + ".rule." + Base;
	}

	// The name to try for one whose Odoo name another table holds: `Base` for `Try` 0, then its readable start
	// with a short tag from the key, and with a further tag where that too is taken; never over 63 bytes.
	inline std::string ClashingName(const std::string& Base, const std::string& Key, int Try)
	{
		if (Try == 0)
		{
			return Base;
		}
		const std::string Further = Try == 1 ? std::string() : "." + std::to_string(Try - 1);
		constexpr size_t TagSize = 8;
		return Crypto::NameForDatabase(Base + "_" + Crypto::Sha256Hex(Key + Further).substr(0, TagSize));
	}

} // namespace Strata::Core
