// Moves of the same goods in one transfer become one when they are confirmed, as in Odoo: 3, 5 and 1 of a product are one
// move of 9.
#include "StockEngineParts.h"
#include "StockSteps.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

namespace
{
	int64_t MicrosIn(const FRecordset& Move, std::string_view Field)
	{
		const FValue Day = Move.Get(Field);
		return Day.IsNull() ? 0 : Day.AsDatetime().Micros;
	}

	// The documents the moves came from, each once, as Odoo names them on the one that stays.
	std::string OriginsOf(const FRecordset& Moves)
	{
		std::vector<std::string> Named;
		std::string All;
		for (const FRecordset&& Move : Moves)
		{
			const std::string Origin(Move.Get("origin").AsStr());
			if (!Origin.empty() && std::ranges::find(Named, Origin) == Named.end())
			{
				Named.push_back(Origin);
				All += All.empty() ? Origin : "/" + Origin;
			}
		}
		return All;
	}

	// Makes one move of these, which are alike: the first takes the demand, the lines and the links of the others, and those
	// are deleted. Planned for the first of them, or for the last where the transfer goes all at once.
	void MakeOneOf(const FRecordset& Alike)
	{
		const FEnv Env = Alike.Env();
		const FRecordset Kept = Alike[0];
		const FRecordset Others = Alike - Kept;
		const bool bAllAtOnce = Kept.Related("picking_id").Get("move_type").AsStr() == "one";
		double Demand = 0;
		FRecordset Planned = Kept;
		bool bUrgent = false;
		for (const FRecordset&& Move : Alike)
		{
			Demand += Move.Get("product_uom_qty").AsFloat();
			bUrgent = bUrgent || Move.Get("priority").AsStr() == "1";
			const int64_t Day = MicrosIn(Move, "date");
			const int64_t Before = MicrosIn(Planned, "date");
			const bool bMoved = bAllAtOnce ? Day > Before : Day < Before;
			Planned = bMoved ? Move : Planned;
		}
		const std::string Origins = OriginsOf(Alike);
		// With its state: what it holds is told once its lines are all there (FollowChangedLines).
		Base::Write(Kept, Env.Vals({{"product_uom_qty", FValue(RoundTo(Demand, QuantityStep))}, {"date", Planned.Get("date")}, {"priority", bUrgent ? "1" : "0"}, {"origin", FValue(std::string_view(Origins))}, {"state", Kept.Get("state")}}));
		const FRecordset Before = Alike.Mapped("move_orig_ids");
		const FRecordset After = Alike.Mapped("move_dest_ids");
		if (!Before.IsEmpty() || !After.IsEmpty())
		{
			Base::Write(Kept, Env.Vals({{"move_orig_ids", FValue::Ids(Before)}, {"move_dest_ids", FValue::Ids(After)}, {"state", Kept.Get("state")}}));
		}
		{
			const FFollowingLater Later;
			Base::Write(Others.Mapped("move_line_ids"), Env.Vals({{"move_id", FValue::Ref(Kept.Id())}}));
		}
		Base::Write(Others, Env.Vals({{"state", "cancel"}})); // not by a cancel: what they asked for is still asked for
		Base::Unlink(Others);
		FollowChangedLines(Kept);
	}
} // namespace

std::string FStepsMove::AlikeKey_Implementation()
{
	EnsureOne();
	std::string Key;
	for (const std::string_view Link : {"company_id", "product_id", "uom_id", "location_id", "location_dest_id", "location_final_id", "picking_type_id", "restrict_partner_id", "partner_id", "origin_returned_move_id", "corrected_move_id", "origin_id"})
	{
		Key += std::format("{},", IdIn(*this, Link));
	}
	for (const std::string_view Switch : {"propagate_cancel", "follows_origin", "to_refund"})
	{
		Key += Get(Switch).AsBool() ? "1," : "0,";
	}
	// One that waits for others and one that takes from the stock stay two: the first takes only what those bring it.
	Key += std::format("{},{},{},", Related("move_orig_ids").IsEmpty(), Get("price_unit").AsFloat(), MicrosIn(*this, "date_deadline"));
	const std::vector<st_id> Asked = Related("restrict_lot_ids").Ids();
	for (const st_id Lot : std::set<st_id>(Asked.begin(), Asked.end())) // whatever order they were chosen in
	{
		Key += std::format("{};", Lot);
	}
	for (const std::string_view Text : {"procure_method", "origin_model", "description_picking"})
	{
		Key += std::format(",{}", Get(Text).AsStr());
	}
	return Key;
}

void StockEngine::JoinAlike(const FRecordset& Transfers)
{
	// access: the transfer's own moves, whose change every caller asked of the user before (RequireMayChangeTransfers)
	const FRecordset System = Transfers.Sudo();
	std::map<std::string, std::vector<st_id>> Groups;
	const FRecordset Moves = System.Mapped("move_ids").Filtered([](const FRecordset& Move)
	{ return StateOf(Move) != "draft" && !IsFinished(Move); });
	if (Moves.Num() < 2)
	{
		return;
	}
	LockTransfersThenMoves(WithThoseAfter(WithWhatTheyRead(Moves)));
	for (const FRecordset&& Move : Unfinished(Moves).Sorted([](const FRecordset& One)
	{ return std::pair(One.Get("sequence").AsInt(), One.Id()); }))
	{
		Groups[std::format("{}|{}", IdIn(Move, "picking_id"), Cast<FStepsMove>(Move).AlikeKey())].push_back(Move.Id());
	}
	for (const auto& [Key, Ids] : Groups)
	{
		if (Ids.size() > 1)
		{
			MakeOneOf(Moves.Browse(Ids));
		}
	}
	FollowMoves(System);
}
