// Where a lot came from and went: from each done line to those that brought what it took, and to those that took what it
// brought.
#include "StockEngineParts.h"
#include "StockLots.h"
#include "StockSeen.h"
#include "Strata/Base.h"

#include <cstdint>
#include <vector>

using namespace Strata;
using namespace StockEngine;

namespace
{
	// How many lines one step shows, the nearest in time first.
	constexpr uint32_t MostLines = 200;

	// As Odoo's traceability: the done lines of the moves before (after) the line's own in its chain, of the same product
	// and lot; without such a chain, those of the lot that ended where this one starts (started where it ended), before
	// (after) it. Only through places that keep stock: what a vendor sends and what another vendor sent are not one stock.
	// Read as the user: a line they may not read is not there.
	FRecordset LinesBeside(const FRecordset& Line, bool bBefore)
	{
		const FRecordset Lines = Line.Env()["stock.move.line"];
		FRecordset Found = Lines.Browse(std::vector<st_id>{});
		if (StateOf(Line) != "done" || !CountsStock(Line, bBefore ? "location_id" : "location_dest_id"))
		{
			return Found;
		}
		const FDomain Same{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = Line.Get("product_id")}, {.Field = "lot_id", .OperatorCode = ST_EQ, .Value = Line.Get("lot_id")}, {.Field = "id", .OperatorCode = ST_NE, .Value = FValue::Ref(Line.Id())}};
		const std::string_view Order = bBefore ? "date desc, id desc" : "date, id";
		const FDomain InItsChain{{.Field = bBefore ? "move_id.move_dest_ids" : "move_id.move_orig_ids", .OperatorCode = ST_EQ, .Value = Line.Get("move_id")}};
		Found = Base::Search(Lines, (AmongFound(Lines, Same && InItsChain) && InItsChain).OrderBy(Order).Limit(MostLines));
		if (!Found.IsEmpty() || Line.Get("lot_id").IsNull()) // stock without a number is not told apart
		{
			return Found;
		}
		const FDomain Beside = bBefore ? FDomain{{.Field = "location_dest_id", .OperatorCode = ST_EQ, .Value = Line.Get("location_id")}, {.Field = "date", .OperatorCode = ST_LE, .Value = Line.Get("date")}}
		                               : FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = Line.Get("location_dest_id")}, {.Field = "date", .OperatorCode = ST_GE, .Value = Line.Get("date")}};
		Found = Base::Search(Lines, AmongFound(Lines, Same && Beside).OrderBy(Order).Limit(MostLines));
		return Found;
	}
} // namespace

FRecordset Stock::LinesBefore(const FRecordset& Line)
{
	return LinesBeside(Line, true);
}

FRecordset Stock::LinesAfter(const FRecordset& Line)
{
	return LinesBeside(Line, false);
}

void FLotLine::ComputeTrace_Implementation()
{
	for (const FLotLine& Line : *this)
	{
		Line.Set("came_from_line_ids", FValue::Ids(Stock::LinesBefore(Line)));
		Line.Set("went_to_line_ids", FValue::Ids(Stock::LinesAfter(Line)));
	}
}
