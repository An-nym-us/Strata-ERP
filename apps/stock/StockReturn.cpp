// Making returns: the wizard's lines, the check of what was chosen against what is left, the goods found and held, and the
// transfers that take them back and send others in exchange.
#include "StockReturn.h"
#include "StockDocumentParts.h"
#include "StockLots.h"
#include "StockSeen.h"
#include "StockSteps.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockEngineParts.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr auto ReturnLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"picking_id", "stock.picking"}, {"location_id", "stock.location"}, {"new_picking_id", "stock.picking"}, {"exchange_picking_id", "stock.picking"}, {"line_ids", "stock.return.picking.line"}});
	constexpr auto ReturnLineLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"wizard_id", "stock.return.picking"}, {"move_id", "stock.move"}, {"lot_id", "stock.lot"}, {"package_id", "stock.package"}, {"owner_id", "res.partner"}});

	// The kind of operation that brings a transfer's goods back: its type's return type, else the type itself.
	FRecordset ReturnTypeOf(const FRecordset& Transfer)
	{
		const FRecordset Type = Transfer.Related("picking_type_id");
		const FRecordset Back = Type.Related("return_picking_type_id");
		return Back.IsEmpty() ? Type : Back;
	}
	// As Odoo: received back where the return type receives, else where the goods came from.
	FValue PlaceToReturnTo(const FRecordset& Transfer)
	{
		const FRecordset Type = ReturnTypeOf(Transfer);
		const FValue Receives = Type.Get("default_location_dest_id");
		return Type.Get("code").AsStr() == "incoming" && !Receives.IsNull() ? Receives : Transfer.Get("location_id");
	}

	// The lines a return starts with, each at nothing.
	std::vector<FVals> LinesToFillIn(const FRecordset& Wizard, const FRecordset& Transfer)
	{
		const FRecordset Moves = DoneMovesOf(Transfer);
		RequirePlacesSeen(Moves);
		const FStillReturnable Still(Moves);
		std::vector<FVals> Lines;
		for (const auto& [Key, Unused] : Still.Goods())
		{
			const double Quantity = Still.Of(Key);
			if (IsAboutZero(Quantity))
			{
				continue;
			}
			const auto [Unit, Amount] = InMoveUnitIfExact(Moves.Browse({Key.Move}), Quantity);
			Lines.push_back(Wizard.Env().Vals({{"wizard_id", FValue::Ref(Wizard.Id())}, {"move_id", FValue::Ref(Key.Move)}, {"lot_id", LinkOrNone(Key.Lot)}, {"package_id", LinkOrNone(Key.Package)}, {"owner_id", LinkOrNone(Key.Owner)}, {"uom_id", FValue::Ref(Unit)}, {"quantity_returnable", FValue(Amount)}, {"quantity", FValue(0.0)}}));
		}
		if (Lines.empty())
		{
			throw FError(LOCTEXT("NothingToReturn", "Nothing of this transfer can be returned any more: all of it went back already."));
		}
		return Lines;
	}

	// Goods somebody chose to return: how much of what a done move brought, in the product's unit.
	struct FChosenGoods
	{
		FBroughtKey Key;
		double Quantity = 0;
		bool bRefund = false;
	};
	// What the lines ask for, refused when it is more than is left: called once the moves are kept.
	std::vector<FChosenGoods> ChosenWithinWhatIsLeft(const FRecordset& Lines, const FRecordset& Moves)
	{
		FStillReturnable Still(Moves);
		std::vector<FChosenGoods> Chosen;
		for (const FRecordset&& Line : Lines)
		{
			const FBroughtKey Key{.Move = IdIn(Line, "move_id"), .Lot = IdIn(Line, "lot_id"), .Package = IdIn(Line, "package_id"), .Owner = IdIn(Line, "owner_id")};
			const double Quantity = RoundTo(InProductUnit(Line, Line.Get("quantity").AsFloat()), QuantityStep);
			const double Left = Still.Of(Key);
			if (Quantity > Left + (QuantityStep / 2)) // untested (> as >=): no quantity is over by exactly half a step
			{
				throw FError(FLocText::Format(LOCTEXT("ReturnTooMuch", "{0}: {1} {2} can still be returned, not {3}."), NamedWithLot(Line.Env(), Line), Left, std::string(Line.Related("product_id").Related("uom_id").Get("name").AsStr()), Quantity));
			}
			if (!IsAboutZero(Quantity))
			{
				Still.Take(Key, Quantity);
				Chosen.push_back({.Key = Key, .Quantity = Quantity, .bRefund = Line.Get("to_refund").AsBool()});
			}
		}
		if (Chosen.empty())
		{
			throw FError(LOCTEXT("NothingChosenToReturn", "Say how much of at least one product goes back."));
		}
		return Chosen;
	}

	// The free goods under the places the chosen ones were brought to, kept to this work from the start (by id, before any
	// is drawn on): exactly the lot and the owner chosen, from the package chosen first and then from any, as goods are
	// unpacked and moved about after they came.
	class FGoodsAtHand
	{
	public:
		FGoodsAtHand(const FRecordset& Moves, const std::vector<FChosenGoods>& Chosen)
			: Quants(Moves.Env()["stock.quant"].Browse(std::vector<st_id>{}))
		{
			for (const FChosenGoods& Goods : Chosen)
			{
				const FRecordset Move = Moves.Browse({Goods.Key.Move});
				if (CountsStock(Move, "location_dest_id"))
				{
					// Only stock the user sees is taken: found under their own rights.
					const FDomain There{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = Move.Get("product_id")}, {.Field = "location_id", .OperatorCode = ST_CHILD_OF, .Value = Move.Get("location_dest_id")}, {.Field = "owner_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Goods.Key.Owner)}};
					Quants = Quants | Base::Search(Quants, AmongFound(Quants, There && FDomain{{.Field = "lot_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Goods.Key.Lot)}}) && There);
				}
			}
			Quants.Sudo().LockForChange();
			for (const FRecordset&& Quant : Quants)
			{
				Free[Quant.Id()] = std::max(0.0, FreeIn(Quant));
			}
		}
		// The quants the goods are taken from and how much of each. Refused when there is not enough: a return holds what
		// was chosen, all of it.
		std::vector<std::pair<FRecordset, double>> Draw(const FRecordset& Move, const FChosenGoods& Goods)
		{
			std::vector<std::pair<FRecordset, double>> Drawn;
			double Missing = Goods.Quantity;
			const FRecordset Under = Base::Search(Move.Env()["stock.location"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = Move.Get("location_dest_id")}});
			for (const bool bInPackage : {true, false})
			{
				for (const FRecordset&& Quant : Quants)
				{
					const FQuantKey Key = KeyOfQuant(Quant);
					const double Part = std::min(Missing, Free[Quant.Id()]);
					if (Part < QuantityStep / 2 || Key.Product != IdIn(Move, "product_id") || Key.Lot != Goods.Key.Lot || Key.Owner != Goods.Key.Owner || !Under.Contains(Key.Location) || (Key.Package == Goods.Key.Package) != bInPackage)
					{
						continue;
					}
					Free[Quant.Id()] -= Part;
					Missing -= Part;
					Drawn.emplace_back(Quant, Part);
				}
			}
			if (!IsAboutZero(Missing))
			{
				throw FError(FLocText::Format(LOCTEXT("ReturnNotThere", "{0}: only {1} of {2} can be taken back now. The rest was moved on or scrapped, or is held for other transfers."), NameForUser(Move.Env(), Move.Related("product_id")), RoundTo(Goods.Quantity - Missing, QuantityStep), Goods.Quantity));
			}
			return Drawn;
		}

	private:
		FRecordset Quants;
		std::map<st_id, double> Free{};
	};

	// A transfer that takes goods of `Transfer` back, or sends others: of its document, contact and company.
	FRecordset MakeTransferLike(const FRecordset& Transfer, const FRecordset& Type, st_id From, st_id To, st_id ReturnOf, const std::string& Origin)
	{
		FVals Values = Transfer.Env().Vals({{"picking_type_id", FValue::Ref(Type.Id())}, {"location_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(To)}, {"return_id", LinkOrNone(ReturnOf)}, {"origin", Origin}, {"user_id", FValue()}, {"scheduled_date", FValue(Now())}});
		for (const std::string_view Field : {"origin_model", "origin_id", "partner_id", "company_id", "owner_id"})
		{
			Values.Set(Field, Transfer.Get(Field));
		}
		return Base::Create(Transfer.Env()["stock.picking"], Values);
	}
	// A copy of a done move in a new transfer, so that what other apps link to a move (its order's line) goes along. It
	// asks for what it is told, not for what others after the same move leave to it.
	FRecordset CopyInto(const FRecordset& Transfer, const FRecordset& Move, double Quantity, st_id From, st_id To, std::initializer_list<std::pair<std::string_view, FValue>> More)
	{
		const auto [Unit, Amount] = InMoveUnitIfExact(Move, Quantity);
		FVals Values = Move.Env().Vals({{"picking_id", FValue::Ref(Transfer.Id())}, {"picking_type_id", Transfer.Get("picking_type_id")}, {"warehouse_id", Transfer.Related("picking_type_id").Get("warehouse_id")}, {"reference", Transfer.Get("name")}, {"uom_id", FValue::Ref(Unit)}, {"product_uom_qty", FValue(Amount)}, {"location_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(To)}, {"location_final_id", FValue()}, {"rule_id", FValue()}, {"route_ids", FValue::Ids(std::vector<st_id>{})}, {"follows_origin", false}, {"date", FValue(Now())}});
		for (const auto& Another : More)
		{
			Values.Set(Another.first, Another.second);
		}
		return Base::Copy(Move, Values);
	}

	// The chosen goods of one return move: of one done move and owner, refunded or not, and of one lot. Serial numbers share
	// a move: a return of a hundred of them is one move, not a hundred. Lots do not, though one piece of each comes back: a
	// move that asks for several lots does not say how much of each.
	std::map<std::tuple<st_id, st_id, bool, st_id>, std::vector<FChosenGoods>> ByReturnMove(const std::vector<FChosenGoods>& Chosen, const FRecordset& Moves)
	{
		constexpr st_id AllSerials = -1;
		std::map<std::tuple<st_id, st_id, bool, st_id>, std::vector<FChosenGoods>> Groups;
		for (const FChosenGoods& Goods : Chosen)
		{
			const st_id Lot = (Goods.Key.Lot != 0) && IsSerial(Moves.Browse({Goods.Key.Move}).Sudo().Related("product_id")) ? AllSerials : Goods.Key.Lot;
			Groups[{Goods.Key.Move, Goods.Key.Owner, Goods.bRefund, Lot}].push_back(Goods);
		}
		return Groups;
	}

	// The lots and serial numbers among the chosen goods: the only ones their return move may hold when it reserves again.
	std::vector<st_id> LotsOf(const std::vector<FChosenGoods>& Chosen)
	{
		std::set<st_id> Lots;
		for (const FChosenGoods& Goods : Chosen)
		{
			if (Goods.Key.Lot != 0)
			{
				Lots.insert(Goods.Key.Lot);
			}
		}
		return {Lots.begin(), Lots.end()};
	}

	// The lines of a return move, holding exactly the goods chosen.
	void HoldChosen(const FRecordset& Move, const FRecordset& Returned, const std::vector<FChosenGoods>& Chosen, FGoodsAtHand& AtHand)
	{
		std::vector<FVals> Lines;
		for (const FChosenGoods& Goods : Chosen)
		{
			if (CountsStock(Returned, "location_dest_id"))
			{
				for (const auto& [Quant, Quantity] : AtHand.Draw(Returned, Goods))
				{
					Lines.push_back(LineFor(Move, Quant, Quantity));
				}
				continue;
			}
			FVals Line = LineFor(Move, Move.Env()["stock.quant"].Browse(std::vector<st_id>{}), Goods.Quantity); // from a customer, or not counted: all there
			Line.Set("lot_id", LinkOrNone(Goods.Key.Lot));
			Line.Set("package_id", LinkOrNone(Goods.Key.Package));
			Line.Set("owner_id", LinkOrNone(Goods.Key.Owner));
			Lines.push_back(Line);
		}
		Move.Env()["stock.move.line"].CreateMany(Lines);
	}

	// The transfer that takes the chosen goods back, confirmed and holding them.
	FRecordset MakeReturnTransfer(const FRecordset& Transfer, const FRecordset& Moves, const std::vector<FChosenGoods>& Chosen, st_id To)
	{
		const std::string Name(Transfer.Get("name").AsStr());
		FGoodsAtHand AtHand(Moves, Chosen);
		const FRecordset Made = MakeTransferLike(Transfer, ReturnTypeOf(Transfer), IdIn(Transfer, "location_dest_id"), To, Transfer.Id(), FLocText::Format(LOCTEXT("ReturnOf", "Return of {0}"), Name));
		for (const auto& [Group, Goods] : ByReturnMove(Chosen, Moves))
		{
			const auto& [MoveId, Owner, bRefund, Lot] = Group;
			const FRecordset Returned = Moves.Browse({MoveId});
			double Quantity = 0;
			for (const FChosenGoods& One : Goods)
			{
				Quantity += One.Quantity;
			}
			// Valued at what the goods cost when they moved; after the done move, so that reserving it again takes what that brought.
			const FRecordset Move = CopyInto(Made, Returned, Quantity, IdIn(Returned, "location_dest_id"), To, {{"origin_returned_move_id", FValue::Ref(MoveId)}, {"to_refund", FValue(bRefund)}, {"price_unit", Returned.Get("price_unit")}, {"restrict_partner_id", LinkOrNone(Owner)}, {"restrict_lot_ids", FValue::Ids(LotsOf(Goods))}, {"move_orig_ids", FValue::Ids({MoveId})}});
			HoldChosen(Move, Returned, Goods, AtHand);
		}
		Cast<FStockPicking>(Made).ActionConfirm();
		PostNote(Transfer, FLocText::Format(LOCTEXT("ReturnMade", "A return was made: {0}"), std::string(Made.Get("name").AsStr())));
		return Made;
	}

	bool IsDelivered(const FRecordset& Move)
	{
		return KeepsStock(Move.Related("location_id")) && Move.Related("location_dest_id").Get("usage").AsStr() == "customer";
	}
	// The goods of a delivery sent again: needed where they were delivered, so that the warehouse's own rules say from where
	// they come and by which steps, for the same document. Gives the transfer that hands them over.
	FRecordset FulfilExchange(const FRecordset& Transfer, const FRecordset& Moves, const std::map<st_id, double>& QuantityOf, const std::string& Origin)
	{
		const FEnv Env = Transfer.Env();
		const bool bOfDocument = !Transfer.Get("origin_model").IsNull(); // else of the transfer, not mixed with others of the contact
		FRecordset Needs = Moves.Browse(std::vector<st_id>{});
		for (const auto& [MoveId, Quantity] : QuantityOf)
		{
			const FRecordset Move = Moves.Browse({MoveId});
			const auto [Unit, Amount] = InMoveUnitIfExact(Move, Quantity);
			const FValue Customer = Move.Get("location_dest_id");
			const FValue None;
			Needs = Needs | Base::Copy(Move, Env.Vals({{"picking_id", None}, {"picking_type_id", None}, {"rule_id", None}, {"location_final_id", None}, {"location_id", Customer}, {"location_dest_id", Customer}, {"warehouse_id", Transfer.Related("picking_type_id").Get("warehouse_id")}, {"uom_id", FValue::Ref(Unit)}, {"product_uom_qty", FValue(Amount)}, {"date", FValue(Now())}, {"partner_id", Transfer.Get("partner_id")}, {"origin", Origin}, {"origin_model", bOfDocument ? Transfer.Get("origin_model") : FValue("stock.picking")}, {"origin_id", bOfDocument ? Transfer.Get("origin_id") : FValue(Transfer.Id())}, {"restrict_lot_ids", FValue::Ids(std::vector<st_id>{})}, {"follows_origin", false}, {"to_refund", false}}));
		}
		Needs.Call(Stock::FulfilNeeds);
		Cast<FStockMove>(Needs).ActionAssign();
		const FRecordset Made = Needs.Mapped("picking_id")[0];
		Base::Write(Needs, Env.Vals({{"reference", Made.Get("name")}}));
		return Made;
	}

	// The transfer that sends as much of the same products again: any stock that is free, whatever lots went the first time,
	// no return of anything. What was not delivered to a customer is moved again as it was, from where it goes back to.
	FRecordset MakeExchangeTransfer(const FRecordset& Transfer, const FRecordset& Moves, const std::vector<FChosenGoods>& Chosen, st_id From)
	{
		std::map<st_id, double> QuantityOf;
		for (const FChosenGoods& Goods : Chosen)
		{
			QuantityOf[Goods.Key.Move] += Goods.Quantity;
		}
		const std::string Origin = FLocText::Format(LOCTEXT("ExchangeOf", "Exchange for {0}"), std::string(Transfer.Get("name").AsStr()));
		FRecordset Made;
		if (Moves.Filtered(&IsDelivered).Num() == Moves.Num())
		{
			Made = FulfilExchange(Transfer, Moves, QuantityOf, Origin);
		}
		else
		{
			Made = MakeTransferLike(Transfer, Transfer.Related("picking_type_id"), From, IdIn(Transfer, "location_dest_id"), 0, Origin);
			for (const auto& [MoveId, Quantity] : QuantityOf)
			{
				const FRecordset Move = Moves.Browse({MoveId});
				CopyInto(Made, Move, Quantity, From, IdIn(Move, "location_dest_id"), {{"to_refund", FValue(false)}, {"restrict_lot_ids", FValue::Ids(std::vector<st_id>{})}});
			}
			Cast<FStockPicking>(Made).ActionAssign(); // confirms them first
		}
		PostNote(Transfer, FLocText::Format(LOCTEXT("ExchangeMade", "An exchange was made: {0}"), std::string(Made.Get("name").AsStr())));
		return Made;
	}

	// Two who return the same goods at once: the second waits at the done moves, then reads what the first left. The wizard
	// itself is kept before them, so that a button pressed twice makes one return.
	void MakeReturn(const FRecordset& Wizard, bool bExchange)
	{
		Wizard.EnsureOne();
		RequireMayChange(Wizard);
		Wizard.Env().Atomic([&]
		{
			Wizard.Sudo().LockForChange();
			if (!Wizard.Get("new_picking_id").IsNull())
			{
				throw FError(LOCTEXT("ReturnIsMade", "This return was made already."));
			}
			const FRecordset Transfer = AllLinked(Wizard, "picking_id");
			const FRecordset Lines = AllLinked(Wizard, "line_ids");
			const FRecordset Place = AllLinked(Wizard, "location_id");
			RequireMayChangeTransfers(Transfer);
			RequireSeen(Lines);
			RequireSeen(Place);
			RequireDoneTransfer(Transfer);
			const FRecordset Moves = AllLinked(Lines, "move_id");
			RequirePlacesSeen(Moves);
			if (!(Moves - DoneMovesOf(Transfer)).IsEmpty())
			{
				throw FError(LOCTEXT("ReturnOfOthers", "Only what this transfer moved can be returned here."));
			}
			KeepForReturn(Transfer, Moves);
			const std::vector<FChosenGoods> Chosen = ChosenWithinWhatIsLeft(Lines, Moves);
			const FRecordset Return = MakeReturnTransfer(Transfer, Moves, Chosen, Place.Id());
			const FRecordset Exchange = bExchange ? MakeExchangeTransfer(Transfer, Moves, Chosen, Place.Id()) : Return.Browse(std::vector<st_id>{});
			Base::Write(Wizard, Wizard.Env().Vals({{"new_picking_id", FValue::Ref(Return.Id())}, {"exchange_picking_id", Exchange.IsEmpty() ? FValue() : FValue::Ref(Exchange.Id())}}));
		});
	}
} // namespace

FRecordset FStockReturnPicking::FillOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, ReturnLinks);
	const FRecordset Transfer = DoneTransferGiven(Env(), Vals);
	FRecordset Made;
	if (Transfer.IsEmpty())
	{
		Made = Super(Vals);
		return Made;
	}
	if (!Vals.Has("location_id"))
	{
		Vals.Set("location_id", PlaceToReturnTo(Transfer));
	}
	Env().Atomic([&]
	{
		Made = Super(Vals);
		if (!Vals.Has("line_ids"))
		{
			Env()["stock.return.picking.line"].CreateMany(LinesToFillIn(Made, Transfer));
		}
	});
	return Made;
}

bool FStockReturnPicking::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, ReturnLinks);
	return Super(Vals);
}

void FStockReturnPicking::OnchangePicking_Implementation()
{
	for (const FStockReturnPicking& Return : *this)
	{
		const FRecordset Transfer = Return.Related("picking_id").Seen();
		if (!Transfer.IsEmpty() && StateOf(Transfer) == "done")
		{
			Return.Set("location_id", PlaceToReturnTo(Transfer));
		}
	}
}

FRecordset FStockReturnPickingLine::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, ReturnLineLinks);
	return Super(Vals);
}

bool FStockReturnPickingLine::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, ReturnLineLinks);
	return Super(Vals);
}

bool FStockReturnPicking::ActionReturnAll_Implementation()
{
	RequireMayChange(*this);
	RequireMayChangeTransfers(AllLinked(*this, "picking_id"));
	for (const FRecordset&& Line : Mapped("line_ids"))
	{
		Base::Write(Line, Env().Vals({{"quantity", Line.Get("quantity_returnable")}}));
	}
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FStockReturnPicking::ActionCreateReturns_Implementation()
{
	MakeReturn(*this, false);
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FStockReturnPicking::ActionCreateExchanges_Implementation()
{
	MakeReturn(*this, true);
	return true; // untested (return false): the screens read the record again whatever a button answers
}

#undef LOCTEXT_NAMESPACE
