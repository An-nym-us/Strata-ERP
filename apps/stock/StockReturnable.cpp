// What of done moves can still be returned, by lot and package, and the rows kept while that is decided.
#include "StockReturn.h"
#include "Strata/Base.h"
#include "stock/StockEngineParts.h"

#include <algorithm>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockEngine
{
	FStillReturnable::FStillReturnable(const FRecordset& DoneMoves)
	{
		// access: the caller asked the user for these moves; what others returned of them only lessens a quantity
		const FRecordset Moves = DoneMoves.Sudo();
		for (const FRecordset&& Line : Moves.Mapped("move_line_ids"))
		{
			const double Done = Line.Get("quantity_product_uom").AsFloat();
			Left[{.Move = IdIn(Line, "move_id"), .Lot = IdIn(Line, "lot_id"), .Package = IdIn(Line, "result_package_id"), .Owner = IdIn(Line, "owner_id")}] += Done;
			LeftOfMove[IdIn(Line, "move_id")] += Done;
		}
		const FRecordset Returns = Base::Search(Moves.Env()["stock.move"], FDomain{{.Field = "origin_returned_move_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Moves)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}});
		for (const FRecordset&& Return : Returns)
		{
			const st_id Of = IdIn(Return, "origin_returned_move_id");
			double Said = 0;
			for (const FRecordset&& Line : Return.Related("move_line_ids"))
			{
				const double Quantity = Line.Get("quantity_product_uom").AsFloat();
				Take({.Move = Of, .Lot = IdIn(Line, "lot_id"), .Package = IdIn(Line, "package_id"), .Owner = IdIn(Line, "owner_id")}, Quantity);
				Said += Quantity;
			}
			if (StateOf(Return) != "done")
			{
				LeftOfMove[Of] -= std::max(0.0, Return.Get("product_qty").AsFloat() - Said);
			}
		}
		// A done return that was corrected: more came back than it said, or less, whose move goes the other way.
		for (const FRecordset&& Correction : Base::Search(Returns, FDomain{{.Field = "corrected_move_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Returns)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}}))
		{
			const st_id Of = IdIn(Correction.Related("corrected_move_id"), "origin_returned_move_id");
			const bool bLess = IdIn(Correction, "origin_returned_move_id") != 0;
			for (const FRecordset&& Line : Correction.Related("move_line_ids"))
			{
				const FBroughtKey Key{.Move = Of, .Lot = IdIn(Line, "lot_id"), .Package = IdIn(Line, bLess ? "result_package_id" : "package_id"), .Owner = IdIn(Line, "owner_id")};
				const double Quantity = Line.Get("quantity_product_uom").AsFloat();
				bLess ? GiveBack(Key, Quantity) : Take(Key, Quantity);
			}
		}
	}

	double FStillReturnable::Of(const FBroughtKey& Key) const
	{
		const auto Goods = Left.find(Key);
		const auto Move = LeftOfMove.find(Key.Move);
		return Goods == Left.end() || Move == LeftOfMove.end() ? 0 : std::max(0.0, RoundTo(std::min(Goods->second, Move->second), QuantityStep));
	}

	// Goods unpacked since, or packed in another package, come back all the same: they lessen the same lot and owner.
	void FStillReturnable::Take(const FBroughtKey& Key, double Quantity)
	{
		LeftOfMove[Key.Move] -= Quantity;
		const auto TakeFrom = [&Quantity](double& Amount)
		{
			const double Part = std::clamp(Amount, 0.0, Quantity);
			Amount -= Part;
			Quantity -= Part;
		};
		if (const auto Exact = Left.find(Key); Exact != Left.end())
		{
			TakeFrom(Exact->second);
		}
		for (auto& [Other, Amount] : Left)
		{
			if (Other.Move == Key.Move && Other.Lot == Key.Lot && Other.Owner == Key.Owner)
			{
				TakeFrom(Amount);
			}
		}
	}

	void FStillReturnable::GiveBack(const FBroughtKey& Key, double Quantity)
	{
		LeftOfMove[Key.Move] += Quantity;
		auto Goods = Left.find(Key);
		if (Goods == Left.end()) // packed otherwise since: the same lot and owner
		{
			Goods = std::ranges::find_if(Left, [&Key](const auto& One) noexcept
			{ return One.first.Move == Key.Move && One.first.Lot == Key.Lot && One.first.Owner == Key.Owner; });
		}
		if (Goods != Left.end())
		{
			Goods->second += Quantity;
		}
	}

	void KeepForReturn(const FRecordset& Transfer, const FRecordset& DoneMoves)
	{
		const FRecordset After = DoneMoves.Sudo().Mapped("move_dest_ids");
		const FRecordset Moves = DoneMoves.Sudo() | After | After.Mapped("move_orig_ids");
		(Transfer.Sudo() | Moves.Mapped("picking_id")).LockForChange();
		Moves.LockForChange();
	}

	FRecordset DoneMovesOf(const FRecordset& Transfer)
	{
		// access: whoever sees the transfer is asked for each of its moves by the step that uses them (RequirePlacesSeen)
		const FEnv System = Transfer.Env().Sudo();
		const FRecordset Moves = Base::Search(System["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}} && (FDomain{{.Field = "picking_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer.Id())}} || FDomain{{.Field = "correction_id.picking_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer.Id())}, {.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "origin_model", .OperatorCode = ST_NE, .Value = "stock.count"}})); // not those that keep stock as counted (StockCorrect.cpp)
		return Transfer.Env()["stock.move"].Browse(Moves.Ids());
	}

	void RequireDoneTransfer(const FRecordset& Transfer)
	{
		if (StateOf(Transfer) != "done")
		{
			throw FError(LOCTEXT("OnlyDoneTransfers", "Only a transfer that is done can be returned or corrected."));
		}
	}

	FRecordset DoneTransferGiven(const FEnv& Env, const FVals& Vals)
	{
		const FRecordset Transfers = Env["stock.picking"];
		const FValue Given = Vals.Has("picking_id") ? Vals.Get("picking_id") : Env.Context("default_picking_id");
		FRecordset Transfer = Transfers.Browse(std::vector<st_id>{});
		if (Given.IsNull())
		{
			return Transfer;
		}
		Transfer = Transfers.Browse({Given.AsInt()});
		RequireSeen(Transfer);
		if (Env.IsSudo() && StateOf(Transfer) != "done")
		{
			Transfer = Transfers.Browse(std::vector<st_id>{});
			return Transfer;
		}
		RequireDoneTransfer(Transfer);
		return Transfer;
	}
} // namespace StockEngine

#undef LOCTEXT_NAMESPACE
