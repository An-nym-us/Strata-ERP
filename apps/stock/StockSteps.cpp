// What each step of a chain may do, asked when it is validated: a pick takes from the shelves, what waits for its order
// goes to that order alone, an inspection says of every line whether it is accepted, a package brought to the door is
// shipped whole. And what a step makes beside its own moves: rejected goods set apart and their return proposed, part of
// a move done while the rest goes on, a need answered by a rule.
#include "StockSteps.h"
#include "StockBrought.h"
#include "StockChain.h"
#include "StockPackageParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockEngineParts.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	std::string StepOf(const FRecordset& Move)
	{
		return std::string(StockEngine::ValueIn(Move.Sudo().Related("picking_type_id"), "step").AsStr());
	}
	[[noreturn]] void RefuseLateSearch()
	{
		throw FError(LOCTEXT("LateSearch", "Late transfers are searched by a date: before, on or after it."));
	}
	// The moment a search asks for; nothing when it asks for none.
	std::optional<int64_t> MomentAsked(const FValue& Wanted)
	{
		if (Wanted.IsNull())
		{
			return std::nullopt;
		}
		if (Wanted.Raw.type != ST_DATETIME)
		{ // a search for text, or among several
			RefuseLateSearch();
		}
		return Wanted.AsDatetime().Micros;
	}
	bool Compares(int64_t One, int64_t Comparison, int64_t Other)
	{
		switch (Comparison)
		{
			case ST_EQ:
				return One == Other;
			case ST_NE:
				return One != Other;
			case ST_LT:
				return One < Other;
			case ST_LE:
				return One <= Other;
			case ST_GT:
				return One > Other;
			case ST_GE:
				return One >= Other;
			default:
				RefuseLateSearch();
		}
	}
	bool IsRejected(const FRecordset& Line)
	{
		return Line.Get("inspection_result").AsStr() == "rejected";
	}
	double QuantityOf(const FRecordset& Lines)
	{
		double Quantity = 0;
		for (const FRecordset&& Line : Lines)
		{
			Quantity += Line.Get("quantity_product_uom").AsFloat();
		}
		return Quantity;
	}

	// Splits the lines off their move into one of their own, no draft any more: the move asks for so much less.
	FRecordset SplitLinesOff(const FRecordset& Move, const FRecordset& Lines, const FVals& Extra, bool bSameAfter)
	{
		const FEnv Env = Move.Env();
		const FRecordset Part = SplitOff(Move, QuantityOf(Lines), Extra, bSameAfter);
		Base::Write(Part, Env.Vals({{"state", "confirmed"}}));
		FVals Values = Env.Vals({{"move_id", FValue::Ref(Part.Id())}});
		if (Extra.Has("location_dest_id"))
		{
			Values.Set("location_dest_id", Extra.Get("location_dest_id"));
		}
		Base::Write(Lines, Values); // its hook has both moves and their transfer follow
		return Part;
	}

	// Refuses a line that takes goods from a place where they wait for their order, when they are not held for its move:
	// they are another order's. What is lost or found by a count, or scrapped, is so whoever it was for.
	void RequireOwnGoods(const FRecordset& Line)
	{
		const FRecordset Read = Line.Sudo();
		const bool bWaiting = Read.Related("location_id").Get("chain_only").AsBool() && Read.Related("location_dest_id").Get("usage").AsStr() != "inventory";
		if (bWaiting && Read.Get("quantity_held").AsFloat() < Read.Get("quantity_product_uom").AsFloat() - (QuantityStep / 2))
		{
			throw FError(FLocText::Format(LOCTEXT("GoodsOfAnotherOrder", "What lies at \"{0}\" waits for the order it was brought for, and so much of \"{1}\" was not brought for this one."), NameForUser(Line.Env(), Read.Related("location_id")), NameForUser(Line.Env(), Read.Related("product_id"))));
		}
	}
} // namespace

namespace StockEngine
{
	void RequireStepRules(const FRecordset& Lines)
	{
		const bool bPackages = UsesPackages(Lines.Env());
		for (const FRecordset&& Line : Lines)
		{
			// The rules of a step are for its way on: a pick taken back starts where goods wait for their order.
			const bool bBack = IsReturn(Line.Sudo().Related("move_id"));
			const std::string Step = bBack ? std::string() : StepOf(Line.Related("move_id"));
			const bool bWaiting = Line.Sudo().Related("location_id").Get("chain_only").AsBool();
			if (Step == "pick" && bWaiting)
			{
				throw FError(FLocText::Format(LOCTEXT("PickFromShelves", "A pick takes goods off the shelves: what lies at \"{0}\" was picked already."), NameForUser(Line.Env(), Line.Sudo().Related("location_id"))));
			}
			RequireOwnGoods(Line);
			if (Step == "inspect" && Line.Get("inspection_result").IsNull())
			{
				throw FError(LOCTEXT("NotInspected", "Say of each line whether its goods are accepted or rejected."));
			}
			// access: a setting of the line's own operation type, for the refusal alone
			if (!bBack && ValueIn(Line.Sudo().Related("move_id").Related("picking_type_id"), "package_required").AsBool() && Line.Get("result_package_id").IsNull())
			{
				throw FError(FLocText::Format(LOCTEXT("NotPacked", "Put \"{0}\" into a package: everything leaves this step in one."), NameForUser(Line.Env(), Line.Sudo().Related("product_id"))));
			}
			// From the shelves, where a warehouse picks and ships in one step, a package may be opened; so may one nobody is shown.
			if (bPackages && Step == "ship" && bWaiting && !Line.Get("package_id").IsNull() && IdIn(Line, "result_package_id") != IdIn(Line, "package_id"))
			{
				throw FError(FLocText::Format(LOCTEXT("ShipWholePackages", "Package \"{0}\" is not opened at the door: ship it whole, or take it back to be packed again."), NameForUser(Line.Env(), Line.Sudo().Related("package_id"))));
			}
		}
	}

	FRecordset SplitRejected(const FRecordset& Moves, const FRecordset& Lines)
	{
		FRecordset Parts = Moves.Browse(std::vector<st_id>{});
		for (const FRecordset&& Move : Moves)
		{
			const FRecordset Rejected = Lines.Filtered([&](const FRecordset& Line)
			{ return IdIn(Line, "move_id") == Move.Id() && IsRejected(Line); });
			if (Rejected.IsEmpty() || StepOf(Move) != "inspect")
			{
				continue;
			}
			const FValue Place = Move.Sudo().Related("picking_type_id").Get("reject_location_id");
			if (Place.IsNull())
			{
				throw FError(LOCTEXT("NoRejectPlace", "The operation type does not say where rejected goods go: give it a reject location."));
			}
			// What was already set apart, on a validation refused later, stays its own move.
			Parts = Parts | SplitLinesOff(Move, Rejected, Move.Env().Vals({{"location_dest_id", Place}}), false);
		}
		return Parts;
	}

	namespace
	{
		// The receipt from a vendor that brought a move's goods: the nearest of the moves before it that came from one.
		FRecordset ReceiptOf(const FRecordset& Move)
		{
			FRecordset All = Move;
			for (FRecordset Step = Move; !Step.IsEmpty();)
			{
				Step = Step.Mapped("move_orig_ids") - All;
				All = All | Step;
				const FRecordset Receipts = Step.Filtered([](const FRecordset& One)
				{ return StateOf(One) == "done" && One.Related("location_id").Get("usage").AsStr() == "supplier"; });
				if (!Receipts.IsEmpty())
				{
					return Receipts[0];
				}
			}
			return Move.Browse(std::vector<st_id>{});
		}
		// The return of rejected goods to who sent them, a draft for each receipt and place, for a person to confirm. Goods
		// that came from no vendor stay in quarantine until somebody decides.
		// access: made as the system, of the moves the user just validated
		void ProposeVendorReturns(const FRecordset& Finished)
		{
			std::map<std::pair<st_id, st_id>, std::vector<FProposedReturn>> Goods; // by the receipt's transfer, and the place
			for (const FRecordset&& Move : Finished.Sudo())
			{
				const st_id Place = IdIn(Move, "location_dest_id");
				if (StepOf(Move) != "inspect" || Place != IdIn(Move.Related("picking_type_id"), "reject_location_id"))
				{
					continue;
				}
				const FRecordset Receipt = ReceiptOf(Move);
				if (!Receipt.IsEmpty())
				{
					Goods[{IdIn(Receipt, "picking_id"), Place}].push_back({.Brought = Move, .Returned = Receipt, .Quantity = HeldForMove(Move)});
				}
			}
			for (const auto& [Key, Lines] : Goods)
			{
				const FRecordset Receipt = Lines.front().Returned;
				const FRecordset Type = Receipt.Related("picking_type_id");
				const FRecordset Back = Type.Related("return_picking_type_id");
				if (!Type.IsEmpty())
				{
					ProposeReturn(Back.IsEmpty() ? Type : Back, Key.second, IdIn(Receipt, "location_id"), Lines, Receipt.Env().Vals({{"partner_id", Receipt.Related("picking_id").IsEmpty() ? Receipt.Get("partner_id") : Receipt.Related("picking_id").Get("partner_id")}, {"return_id", LinkOrNone(Key.first)}}));
				}
			}
		}
	} // namespace
} // namespace StockEngine

void FStepsMove::AfterDone_Implementation(FSuper Super)
{
	RequireSeen(*this); // what each one's move brought is read as the system
	Super();
	ProposeVendorReturns(*this);
}

void FStepsMove::ActionFulfil_Implementation()
{
	RequirePlacesSeen(*this);
	Env().Atomic([&]
	{
		AnswerNeeds(Filtered([](const FRecordset& Move)
		{ return StateOf(Move) == "draft"; }));
		Cast<FStockMove>(*this).ActionConfirm();
	});
}

void FStepsMove::ActionDoPart_Implementation()
{
	RequirePlacesSeen(*this);
	RequirePlacesSeen(AllLinked(*this, "move_line_ids"));
	Env().Atomic([&]
	{
		Cast<FStockMove>(*this).ActionConfirm(); // the drafts among them
		LockTransfersThenMoves(WithThoseAfter(WithWhatTheyRead(*this)));
		FRecordset Doing = FRecordset::Browse({});
		for (const FRecordset&& Move : Unfinished(*this))
		{
			const FRecordset PickedLines = AllLinked(Move, "move_line_ids").Filtered([](const FRecordset& Line)
			{ return Line.Get("picked").AsBool() && !IsAboutZero(Line.Get("quantity").AsFloat()); });
			if (PickedLines.IsEmpty())
			{
				continue;
			}
			// All it was asked for, or more: there is no rest to stay open.
			const bool bAll = QuantityOf(PickedLines) > Move.Get("product_qty").AsFloat() - (QuantityStep / 2);
			Doing = Doing | (bAll ? Move : SplitLinesOff(Move, PickedLines, Env().Vals({}), true));
		}
		if (Doing.IsEmpty())
		{
			throw FError(LOCTEXT("NothingPicked", "Nothing was picked: say what is done of these moves first."));
		}
		Cast<FStockMove>(Doing).ActionDone(false);
	});
}

void FStepsMove::ActionGiveBackSurplus_Implementation()
{
	RequirePlacesSeen(*this);
	Env().Atomic([&]
	{
		LockTransfersThenMoves(WithWhatTheyRead(*this));
		ProposeSurplusOf(*this);
	});
}

// What comes before a move is of its own company, whose dates the user reads on the move: the move itself is asked of the
// user first (its state), so that a hidden one is answered as one that is not there.
void FStepsMove::ComputeDelayAlertDate_Implementation()
{
	for (const FStepsMove& Move : *this)
	{
		const FRecordset Read = Move.Sudo();
		FValue Latest;
		for (const FRecordset&& Before : IsFinished(Move) ? Read.Browse(std::vector<st_id>{}) : Unfinished(Read.Related("move_orig_ids")))
		{
			const int64_t Planned = Before.Get("date").AsDatetime().Micros;
			if (Planned > (Latest.IsNull() ? Read.Get("date") : Latest).AsDatetime().Micros)
			{
				Latest = Before.Get("date");
			}
		}
		Move.Set("delay_alert_date", Latest);
	}
}

void FStepsPicking::ComputeDelayAlertDate_Implementation()
{
	for (const FStepsPicking& Transfer : *this)
	{
		FValue Latest;
		for (const FRecordset&& Move : Transfer.Sudo().Related("move_ids"))
		{
			const FValue Alert = Move.Get("delay_alert_date");
			if (!Alert.IsNull() && (Latest.IsNull() || Alert.AsDatetime().Micros > Latest.AsDatetime().Micros))
			{
				Latest = Alert;
			}
		}
		Transfer.Set("delay_alert_date", Latest);
	}
}

// Only a move that waits for one still under way can be late: those are read, never the finished ones, which pile up.
FValue FStepsPicking::SearchDelayAlertDate_Implementation(int64_t Comparison, FValue Wanted)
{
	const std::optional<int64_t> Moment = MomentAsked(Wanted);
	const FDomain Open{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}};
	const FRecordset Waiting = Base::Search(Env()["stock.move"], Open && FDomain::SomeLinked("move_orig_ids", Open));
	std::vector<st_id> Late;
	for (const FRecordset&& Transfer : Waiting.Mapped("picking_id")) // none when nothing waits
	{
		const FValue Alert = Transfer.Get("delay_alert_date");
		if (!Alert.IsNull() && (!Moment || Compares(Alert.AsDatetime().Micros, Comparison, *Moment)))
		{
			Late.push_back(Transfer.Id());
		}
	}
	const FDomain Found{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Late)}};
	return Env().Hold(!Moment && Comparison == ST_EQ ? FDomain::Not(Found) : Found);
}

namespace
{
	// The transfers that take on what these brought, those the user may see.
	FRecordset NextOf(const FRecordset& Transfers)
	{
		// access: only which they are is read as the system; the search leaves out what is not the user's to see
		const FRecordset Next = Transfers.Sudo().Mapped("move_ids").Mapped("move_dest_ids").Mapped("picking_id") - Transfers.Sudo();
		return Next.IsEmpty() ? Transfers.Browse(std::vector<st_id>{}) : Base::Search(Transfers.Browse(std::vector<st_id>{}), FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Next)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}.OrderBy("id"));
	}
} // namespace

void FStepsPicking::ComputeShowNextPickings_Implementation()
{
	for (const FStepsPicking& Transfer : *this)
	{
		Transfer.ShowNextPickings = !NextOf(Transfer).IsEmpty();
	}
}

FVals FStepsPicking::ActionNextTransfer_Implementation()
{
	RequireSeen(*this);
	const FRecordset Next = NextOf(*this);
	if (Next.IsEmpty())
	{
		throw FError(LOCTEXT("NoNextTransfer", "Nothing takes on what this transfer brings yet: its next step is made when it is done."));
	}
	FVals Opened = Env().Vals({{"type", "ir.actions.act_window"}, {"name", Env().Hold(LOCTEXT("NextTransfers", "Next Transfers").ToString())}, {"res_model", "stock.picking"}, {"view_mode", "list,form"}});
	if (Next.Num() == 1)
	{
		Opened.Set("view_mode", "form");
		Opened.Set("res_id", Next.Id());
		return Opened;
	}
	Opened.Set("res_ids", FValue::Ids(Next));
	return Opened;
}

bool FStepsPicking::ActionAcceptAll_Implementation()
{
	RequireMayChangeTransfers(*this);
	const FRecordset Lines = AllLinked(Unfinished(AllLinked(*this, "move_ids")), "move_line_ids");
	Base::Write(Lines.Filtered([](const FRecordset& Line)
	{ return Line.Get("inspection_result").IsNull(); }),
	            Env().Vals({{"inspection_result", "accepted"}}));
	return true; // untested (return false): the screens read the record again whatever a button answers
}

#undef LOCTEXT_NAMESPACE
