// Finding what a person may see by its lot or package while those fields are kept from them (StockSeen.h).
#include "StockSeen.h"
#include "Strata/Base.h"

#include <initializer_list>
#include <string_view>
#include <vector>

using namespace Strata;

namespace StockEngine
{
	// speed: the numbers of all that is found go to the database once more; conditions that find much of it (all stock of a
	// place) are better asked as the person first, where they name no field that is kept
	FDomain AmongFound(const FRecordset& Of, const FDomain& Which)
	{
		// access: found as the system, but only as a condition for the person's own search, whose rights and record rules decide
		return FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Base::Search(Of.Sudo(), Which))}};
	}

	std::vector<std::vector<FValue>> TotalsOfSeen(const FRecordset& Seen, std::initializer_list<std::string_view> By, std::initializer_list<std::string_view> Sums)
	{
		// access: only of records a search with the person's rights has given
		return Seen.Sudo().ReadGroup(FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Seen)}}, By, Sums);
	}

	std::vector<std::vector<FValue>> TotalsAmong(const FRecordset& Of, const FDomain& Which, std::initializer_list<std::string_view> By, std::initializer_list<std::string_view> Sums)
	{
		// untested (never so): what the system asks for is all there anyway: one question in place of three
		return Of.Env().IsSudo() ? Of.ReadGroup(Which, By, Sums) : TotalsOfSeen(Base::Search(Of, AmongFound(Of, Which)), By, Sums);
	}
} // namespace StockEngine
