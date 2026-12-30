// Doing: the stock the lines done move out of the quants at their source and into those at their destination, what is
// left of each move for later (a backorder), and a transfer's validation.
#include "StockApproval.h"
#include "StockChain.h"
#include "StockEngineParts.h"
#include "StockLoose.h"
#include "StockLots.h"
#include "StockSteps.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"
#include "stock/StockPackageParts.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockEngine
{
	FRecordset ValidationReach(const FRecordset& Moves)
	{
		// untested: only which row is waited for first changes, for a cancel of what is left that goes on two moves down
		// the chain (WithThoseAfter)
		// The same for the steps after a move these take back, which are asked for less.
		const FRecordset Changed = Moves.Sudo() | Moves.Sudo().Mapped("origin_returned_move_id");
		return WithWhatTheyRead(Moves | ShortOfWhatComes(Moves, Moves.Browse(std::vector<st_id>{}))) | WithWhatTheyRead(Moves.Sudo().Mapped("move_dest_ids")) | WithThoseAfter(Changed);
	}
} // namespace StockEngine

FRecordset StockEngine::AnotherLike(const FRecordset& Transfer, FVals Values)
{
	for (const std::string_view Field : {"picking_type_id", "location_id", "location_dest_id", "partner_id", "origin", "origin_model", "origin_id", "company_id", "scheduled_date", "move_type", "owner_id", "return_id", "priority"})
	{
		Values.Set(Field, Transfer.Get(Field));
	}
	Values.Set("user_id", FValue());
	return Base::Create(Transfer.Env()["stock.picking"], Values);
}

namespace
{
	// When what the line takes came in: as old as the quant it is taken from; what comes from outside comes in now.
	// speed: one search for each line
	int64_t CameInWith(const FRecordset& Line)
	{
		const FRecordset Quant = CountsStock(Line, "location_id") ? Base::Search(Line.Env().Sudo()["stock.quant"], KeyDomain(KeyOfLine(Line, false)).Limit(1)) : Line.Env().Sudo()["stock.quant"];
		const FValue Date = Quant.IsEmpty() ? FValue() : Quant.Get("in_date");
		return Date.IsNull() ? Now().Micros : Date.AsDatetime().Micros;
	}

	// The stock the lines move: out of the quants at their source and into those at their destination (where stock is
	// kept), and what they held back let go of.
	FQuantChanges Movement(const FRecordset& Lines)
	{
		FQuantChanges Changes = HeldBy(Lines, -1);
		for (const FRecordset&& Line : Lines.Sudo())
		{
			const double Quantity = Line.Get("quantity_product_uom").AsFloat();
			for (const bool bDestination : {false, true})
			{
				if (CountsStock(Line, bDestination ? "location_dest_id" : "location_id"))
				{
					FQuantChange& Change = Changes[KeyOfLine(Line, bDestination)];
					Change.Quantity += bDestination ? Quantity : -Quantity;
					const int64_t CameIn = bDestination ? CameInWith(Line) : Change.CameIn;
					Change.CameIn = (Change.CameIn != 0) ? std::min(Change.CameIn, CameIn) : CameIn;
				}
			}
		}
		return Changes;
	}

	// Stock taken below zero at a place that does not allow it refuses the whole step, naming the products the user may
	// read (NameForUser).
	void RefuseBelowZero(const FEnv& Env, const FRecordset& Quants, const FQuantChanges& Changes)
	{
		std::string Short;
		for (const FRecordset&& Quant : Quants)
		{
			// Only a quant stock was taken from: one below zero before, at a place that allowed it then, may still be.
			// untested (< as <=): stock is taken or not, a change of nothing is not one
			const bool bTaken = Changes.at(KeyOfQuant(Quant)).Quantity < 0;
			// untested (< as <=): no quant is exactly half a step below zero
			if (bTaken && Quant.Get("quantity").AsFloat() < -QuantityStep / 2 && !Quant.Related("location_id").Get("allow_negative").AsBool())
			{
				Short += (Short.empty() ? "" : ", ") + NameForUser(Env, Quant.Related("product_id"));
			}
		}
		if (!Short.empty())
		{
			throw FError(FLocText::Format(LOCTEXT("BelowZero", "There is not enough stock of {0} to move. Count what is there, or allow stock below zero at that place."), Short));
		}
	}

	// Goods picked for another transfer are not let go of by the engine: a step that takes them, a scrap, a correction or a
	// count as much as a delivery, waits until whoever picked them put that right, rather than leave more held back than
	// there is. Not at a place that allows stock below zero, where more may leave than is there. Names what the person may
	// read alone, even where the step runs as the system.
	void RefusePickedAway(const FEnv& Env, const FRecordset& Quants)
	{
		for (const FRecordset&& Quant : Quants.Sudo())
		{
			const double Over = Quant.Get("reserved_quantity").AsFloat() - std::max(Quant.Get("quantity").AsFloat(), 0.0);
			if (Over < QuantityStep / 2 || Quant.Related("location_id").Get("allow_negative").AsBool()) // untested (< as <=): no quant is over by exactly half a step
			{
				continue;
			}
			const FRecordset Holder = Base::Search(Quant.Env()["stock.move.line"], KeyDomain(KeyOfQuant(Quant)) && Stock::OpenMoves() && FDomain{{.Field = "picked", .OperatorCode = ST_EQ, .Value = true}, {.Field = "quantity_held", .OperatorCode = ST_GT, .Value = 0.0}}.Limit(1));
			if (Holder.IsEmpty())
			{
				continue; // untested: only a quant written by hand holds back more than its lines do
			}
			const FEnv UserEnv = Env.Sudo(false);
			const FRecordset Move = Holder.Related("move_id");
			const FRecordset Transfer = Holder.Related("picking_id");
			throw FError(FLocText::Format(LOCTEXT("PickedAway", "{0} at {1} cannot be taken: it is picked already for {2}. Validate that first, or take back what it picked."), NameForUser(UserEnv, Quant.Related("product_id")), NameForUser(UserEnv, Quant.Related("location_id")), NameForUser(UserEnv, Transfer.IsEmpty() ? Move : Transfer)));
		}
	}

	// Moves the stock of the lines done and lets go of what the moves' other lines held. The quants all of it changes are
	// taken first, by id, then changed. A quant stock was taken from, left holding back more than it has, lets others'
	// lines go, as Odoo's _free_reservation does for the place a line takes from (never where it puts): gives what
	// FreeOverReserved does.
	FRecordset MoveStock(const FEnv& Env, const FRecordset& Doing, const FRecordset& DoneLines)
	{
		const FRecordset Dropped = Doing.Mapped("move_line_ids") - DoneLines;
		const FQuantChanges Changes = Movement(DoneLines);
		FQuantChanges Every = HeldBy(Dropped, -1);
		AddChanges(Every, Changes);
		TakeQuantsInIdOrder(Env, Every);
		Base::Unlink(Dropped); // what they held is let go of
		const FRecordset Quants = ApplyToQuants(Env, Changes);
		Base::Write(DoneLines, Env.Vals({{"quantity_held", FValue(0.0)}})); // what they held was let go of with the stock
		RefuseBelowZero(Env, Quants, Changes);
		const FQuantChanges TakenFrom = HeldBy(DoneLines, 1);
		const FRecordset Lessened = Quants.Filtered([&](const FRecordset& Quant)
		{ return TakenFrom.contains(KeyOfQuant(Quant)); });
		const FRecordset BroughtWhatIsGone = FreeOverReserved(Env, Lessened, DoneLines);
		RefusePickedAway(Env, Lessened);
		return BroughtWhatIsGone;
	}

	// The transfer what is left of `Transfer` goes to: one for each transfer and step, made the first time it is asked for.
	st_id BackorderOf(const FRecordset& Transfer, std::map<st_id, st_id>& Made)
	{
		if (Transfer.IsEmpty())
		{
			return 0;
		}
		st_id& Backorder = Made[Transfer.Id()];
		if (Backorder == 0)
		{
			Backorder = AnotherLike(Transfer, Transfer.Env().Vals({{"backorder_id", FValue::Ref(Transfer.Id())}})).Id();
		}
		return Backorder;
	}

	// What is left of a move, in the product's unit, as Odoo's _create_backorder works it out: what was done is compared
	// with the demand in the move's own unit at the quantities' precision, and what is short is taken to the product's
	// unit, rounded half up; nothing when that is less than a step.
	double RestOf(const FRecordset& Move, double Done)
	{
		const double Demand = Move.Get("product_uom_qty").AsFloat();
		const double DoneInMoveUnit = InProductUnit(Move, Done, true);
		if (RoundTo(DoneInMoveUnit, QuantityStep) >= RoundTo(Demand, QuantityStep))
		{
			return 0;
		}
		return RoundTo(InProductUnit(Move, Demand - DoneInMoveUnit), QuantityStep);
	}

	// What each move did not do is left for later: split off into a new move when part was done, the whole move when
	// nothing was. It goes to a backorder of its transfer, or stays to be cancelled when `bCancelRest`. Gives the moves
	// left for later.
	FRecordset SplitRest(const FRecordset& Moves, const std::map<st_id, double>& DoneOf, bool bCancelRest)
	{
		std::map<st_id, st_id> Backorders;
		std::vector<st_id> Later;
		for (const FRecordset&& Move : Moves)
		{
			const auto Found = DoneOf.find(Move.Id());
			const double Done = Found == DoneOf.end() ? 0 : Found->second;
			const double Rest = RestOf(Move, Done);
			if (IsAboutZero(Rest))
			{
				continue;
			}
			const st_id Backorder = bCancelRest ? 0 : BackorderOf(Move.Related("picking_id"), Backorders);
			FRecordset Left = Move;
			if (!IsAboutZero(Done))
			{
				const auto [Unit, Amount] = InMoveUnitIfExact(Move, Rest);
				// As Odoo's _prepare_move_split_vals: what a copy leaves out (StockMoves.h) and the rest keeps. The chain is
				// read and linked as the system: a move before or after it the user may not see is still its way on.
				const FRecordset OpenAfter = Unfinished(Move.Sudo().Related("move_dest_ids"));
				Left = Base::Copy(Move, Cast<FStepsMove>(Move).PartValues(Move.Env().Vals({{"uom_id", FValue::Ref(Unit)}, {"product_uom_qty", FValue(Amount)}, {"procure_method", Move.Get("procure_method")}, {"origin_returned_move_id", Move.Get("origin_returned_move_id")}, {"price_unit", Move.Get("price_unit")}, {"date_deadline", Move.Get("date_deadline")}, {"restrict_lot_ids", FValue::Ids(LotsStillAsked(Move))}})));
				Base::Write(Left.Sudo(), Move.Env().Vals({{"move_orig_ids", FValue::Ids(Move.Sudo().Related("move_orig_ids"))}, {"move_dest_ids", FValue::Ids(OpenAfter)}}));
			}
			if (Backorder != 0)
			{
				Base::Write(Left, Move.Env().Vals({{"picking_id", FValue::Ref(Backorder)}}));
			}
			Later.push_back(Left.Id());
		}
		return Moves.Browse(Later);
	}

	// The moves done: what they did becomes their demand, in their own unit when it goes there exactly, else in the
	// product's. Odoo keeps the move's unit and rounds the demand left in it (13 units of 2 dozens: 1.0833 dozens); here a
	// move's product quantity is worked out from its demand without rounding, and would read 12.9996 units, so the move
	// done is written in the product's unit, where it is exact.
	void WriteDone(const FRecordset& Finished, const std::map<st_id, double>& DoneOf)
	{
		const auto Doing = [&](double Quantity)
		{ return Finished.Env().Vals({{"state", "done"}, {"date", FValue(Now())}, {"picked", true}, {"quantity", FValue(Quantity)}}); };
		std::map<double, std::vector<st_id>> Whole; // the moves all of which was done, or more, by how much
		for (const FRecordset&& Move : Finished)
		{
			const auto Found = DoneOf.find(Move.Id()); // none for a move asked for less than a step of its product's unit
			const double Done = Found == DoneOf.end() ? 0 : Found->second;
			if (IsAboutZero(RestOf(Move, Done)))
			{
				Whole[InProductUnit(Move, Done, true)].push_back(Move.Id());
				continue;
			}
			const auto [Unit, Amount] = InMoveUnitIfExact(Move, Done);
			FVals Values = Doing(Amount); // part done: the demand is what was done, as the rest asks for the others
			Values.Set("uom_id", FValue::Ref(Unit));
			Values.Set("product_uom_qty", FValue(Amount));
			Base::Write(Move, Values);
		}
		for (const auto& [Quantity, Ids] : Whole) // as Odoo from 17 on, the demand stays as asked
		{
			Base::Write(Finished.Browse(Ids), Doing(Quantity));
		}
	}

	// The lines the moves are done with: those picked, or every one when none is; none of nothing.
	FRecordset LinesToDo(const FRecordset& Doing)
	{
		// untested (>= as >): no line holds exactly half a step
		const FRecordset Lines = Doing.Mapped("move_line_ids").Filtered([](const FRecordset& Line)
		{ return Line.Get("quantity").AsFloat() >= QuantityStep / 2; });
		const FRecordset Picked = Lines.Filtered([](const FRecordset& Line)
		{ return Line.Get("picked").AsBool(); });
		return Picked.IsEmpty() ? Lines : Picked;
	}
	// Whether the open moves ask for something and no line is done.
	bool HasNothingToDo(const FRecordset& Open, const FRecordset& DoneLines)
	{
		const bool bAsked = !Open.Filtered([](const FRecordset& Move)
		{ return !IsAboutZero(Move.Get("product_qty").AsFloat()); })
		                         .IsEmpty();
		return DoneLines.IsEmpty() && bAsked;
	}
	// Refused when there is nothing to do (Odoo's _sanity_check).
	void RequireSomethingToDo(const FRecordset& Open, const FRecordset& DoneLines)
	{
		if (HasNothingToDo(Open, DoneLines))
		{
			throw FError(LOCTEXT("NothingToValidate", "There is nothing to validate: no quantity is held back or picked. Check the availability, or type the quantity that is really there on its line."));
		}
	}
	// Odoo's button_validate: a transfer none of whose lines is picked is done with all of them, its lines picked.
	void PickAllWhereNoneIs(const FRecordset& Transfers)
	{
		std::vector<st_id> Lines; // of all of them, written in one go
		for (const FRecordset&& Transfer : Transfers)
		{
			for (const FRecordset&& Line : LinesToDo(Unfinished(AllLinked(Transfer, "move_ids"))))
			{
				if (!Line.Get("picked").AsBool())
				{
					Lines.push_back(Line.Id());
				}
			}
		}
		Base::Write(Transfers.Env()["stock.move.line"].Browse(Lines), Transfers.Env().Vals({{"picked", true}}));
	}
	// The transfers' moves that are drafts, whoever may read them.
	FRecordset DraftMovesOf(const FRecordset& Transfers)
	{
		return AllLinked(Transfers, "move_ids").Filtered([](const FRecordset& Move)
		{ return StateOf(Move) == "draft"; });
	}
	// Whether what is not ready of the transfer is cancelled: its operation type says never, or leaves it to the user, who
	// chose so for all of the transfers (`cancel_backorder` in the context, as Odoo's) or for this one (Odoo's
	// `picking_ids_not_to_backorder`).
	bool MakesNoBackorder(const FRecordset& Transfer)
	{
		const std::string Makes(Transfer.Related("picking_type_id").Get("create_backorder").AsStr());
		if (Makes != "ask")
		{
			return Makes == "never";
		}
		const FValue Chosen = Transfer.Env().Context("picking_ids_not_to_backorder");
		bool bNot = Transfer.Env().Context("cancel_backorder").AsBool();
		for (uint32_t Index = 0; Index < Chosen.Count(); ++Index)
		{
			bNot = bNot || Chosen.IdAt(Index) == Transfer.Id();
		}
		return bNot;
	}
	// As Odoo's _action_done: a move after one done that starts neither where that one ended nor above it no longer waits
	// for it (BreakChainLink) and reserves as any move does, later; the others take what was brought. As the system, as
	// in Odoo: the moves after may be of a warehouse the user does not work in.
	void FollowOnAfter(const FRecordset& Finished)
	{
		FRecordset Next = Finished.Sudo().Browse(std::vector<st_id>{});
		for (const FRecordset&& Move : Finished.Sudo())
		{
			const FRecordset Brought = Move.Related("location_dest_id");
			for (const FRecordset&& After : Unfinished(Move.Related("move_dest_ids")))
			{
				const FRecordset From = After.Related("location_id");
				if (Stock::IsWithin(From, Brought) || Stock::IsWithin(Brought, From))
				{
					Next = Next | After;
					continue;
				}
				BreakChainLink(After, Move.Id());
			}
		}
		Cast<FStockMove>(Next).ActionAssign(); // those waiting or short take what these brought
	}

	std::map<st_id, double> DoneByMove(const FRecordset& Lines)
	{
		std::map<st_id, double> DoneOf;
		for (const FRecordset&& Line : Lines)
		{
			DoneOf[IdIn(Line, "move_id")] += Line.Get("quantity_product_uom").AsFloat();
		}
		return DoneOf;
	}
	// The open moves that these lines would not do in full, and how much they would do of each.
	std::vector<std::pair<st_id, double>> NotAllReady(const FRecordset& Open, const FRecordset& Lines)
	{
		const std::map<st_id, double> DoneOf = DoneByMove(Lines);
		std::vector<std::pair<st_id, double>> Short;
		for (const FRecordset&& Move : Open)
		{
			const auto Found = DoneOf.find(Move.Id());
			const double Done = Found == DoneOf.end() ? 0 : Found->second;
			if (!IsAboutZero(RestOf(Move, Done)))
			{
				Short.emplace_back(Move.Id(), Done);
			}
		}
		return Short;
	}
} // namespace

std::string_view StockEngine::AvailabilityOf(const FRecordset& Transfer)
{
	const FRecordset Open = Unfinished(Transfer.Related("move_ids"));
	const FRecordset Lines = LinesToDo(Open);
	if (Lines.IsEmpty())
	{
		return "none";
	}
	return NotAllReady(Open, Lines).empty() ? "full" : "partial";
}

std::vector<std::pair<st_id, double>> StockEngine::MovesNotAllReady(const FRecordset& Transfer)
{
	const FRecordset Open = Unfinished(Transfer.Related("move_ids"));
	const FRecordset Lines = LinesToDo(Open);
	return Lines.IsEmpty() ? std::vector<std::pair<st_id, double>>() : NotAllReady(Open, Lines);
}

FRecordset StockEngine::ExpiredLinesOf(const FRecordset& Transfer)
{
	return LinesToDo(Unfinished(Transfer.Related("move_ids"))).Filtered([](const FRecordset& Line)
	{
		const std::string Goes(ValueIn(Line.Sudo().Related("location_dest_id"), "usage").AsStr());
		return Line.Get("past_date").AsStr() == "expired" && Goes != "supplier" && Goes != "inventory";
	});
}

void StockEngine::PrepareToValidate(const FRecordset& Transfers)
{
	RequireMayChangeTransfers(Transfers);
	const FRecordset Moves = AllLinked(Transfers, "move_ids");
	RequirePlacesSeen(Moves);
	RequirePlacesSeen(AllLinked(Moves, "move_line_ids"));
	// The drafts' groups and the chains their confirmation will make are named first.
	PutInTransfers(DraftMovesOf(Transfers), ValidationReach(Transfers.Sudo().Mapped("move_ids")), Transfers.Env()["stock.move"]);
	// The drafts confirmed first, as each move's validation would: the lines they hold are what is done.
	Cast<FStockMove>(DraftMovesOf(Transfers)).ActionConfirm();
	// Each on its own, before they are done together; of several, those with nothing to do are named.
	const FRecordset Idle = Transfers.Filtered([](const FRecordset& Transfer)
	{ const FRecordset Open = Unfinished(AllLinked(Transfer, "move_ids")); return HasNothingToDo(Open, LinesToDo(Open)); });
	if (!Idle.IsEmpty() && Transfers.Num() > 1)
	{
		throw FError(FLocText::Format(LOCTEXT("NothingToValidateIn", "Nothing was validated, because no quantity is held back or picked in {0}. Leave those out, or reserve goods for them first."), NamesOf(Idle)));
	}
	RequireSomethingToDo(Unfinished(AllLinked(Idle, "move_ids")), Transfers.Env()["stock.move.line"]);
}

// The steps after the stock moved: the rest is cancelled or goes to a backorder, reserved as its type says, and the moves that
// waited for these take what they brought, as in Odoo.
void FStockMove::ActionDone_Implementation(bool bCancelRest)
{
	RequirePlacesSeen(*this);
	Env().Atomic([&]
	{
		// The rest of a move without a transfer joins one when it is confirmed, after the quants: its group is taken now.
		PutInTransfers(Filtered([](const FRecordset& Move)
		{ return StateOf(Move) == "draft"; }),
		               ValidationReach(*this), Unfinished(*this));
		Cast<FStockMove>(*this).ActionConfirm();           // the drafts among them
		StockApproval::RequireApproval(Unfinished(*this)); // every move with an operation type is in a transfer now
		// Every line of the moves goes: those done move stock, the others let go of what they held.
		RequirePlacesSeen(AllLinked(*this, "move_line_ids"));
		const FRecordset Asked = Unfinished(*this);
		const FRecordset Open = Asked | SplitRejected(Asked, LinesToDo(Asked));
		const FRecordset Asking = LinesToDo(Open);
		const std::map<st_id, double> DoneOf = DoneByMove(Asking);
		// Asked for nothing and given nothing, a move is cancelled, as Odoo does when it validates.
		const FRecordset Empty = Open.Filtered([&](const FRecordset& Move)
		{ return IsAboutZero(Move.Get("product_qty").AsFloat()) && !DoneOf.contains(Move.Id()); });
		Cast<FStockMove>(Empty).ActionCancel();
		const FRecordset Doing = Open - Empty;
		RequireSomethingToDo(Doing, Asking);
		RequireMovesOfOneCompany(Doing);
		GiveLinesTheirLots(Asking);
		RequireOneCompany(Asking, {"picking_id", "move_id", "product_id", "package_id", "lot_id", "result_package_id", "owner_id", "location_id", "location_dest_id"});
		const FRecordset DoneLines = SettlePackages(Doing, Asking); // kept before the quants (the order at the top of StockEngine.cpp)
		RequireStepRules(DoneLines);
		const FRecordset BroughtWhatIsGone = MoveStock(Env(), Doing, DoneLines);
		RefuseSerialsTwice(DoneLines);
		NoteConsigned(DoneLines);
		const FRecordset Later = SplitRest(Doing, DoneOf, bCancelRest);
		const FRecordset Finished = Doing - Later;
		Base::Write(DoneLines, Env().Vals({{"picked", true}, {"date", FValue(Now())}})); // while their moves are open
		WriteDone(Finished, DoneOf);
		FollowPackages(DoneLines); // each package is where its contents went, or the step is refused
		if (bCancelRest)
		{
			Cast<FStockMove>(Later).ActionCancel();
		}
		FollowMoves((Finished | Later).Mapped("picking_id"));
		Cast<FStockMove>(Finished).AfterDone();  // untested: empty here, for the apps that follow a move's end
		Cast<FStockMove>(Later).ActionConfirm(); // cancelled ones stay so
		Cast<FStockMove>(Later.Filtered(&ReservesByItself)).ActionAssign();
		// Those pushed on after ask for what these brought and left. access: the company's own chain, changed as the system
		SettleChain(Sudo().Browse({}), Finished | BroughtWhatIsGone);
		const FRecordset Arrived = WithThoseGivenBack(Finished);
		TakeOnWhatIsLeft(Arrived);
		FollowOnAfter(Arrived);
		ProposeWhatNobodyTakes(Arrived);
		// review: one that came to wait since the reach was kept is kept only here, after the quants: against the order at the
		// top of StockEngine.cpp
		FRecordset Tried = Arrived.Browse(std::vector<st_id>{});
		for (FRecordset Next = ShortOfWhatComes(Arrived, Tried); !Next.IsEmpty(); Next = ShortOfWhatComes(Arrived, Tried))
		{
			Cast<FStockMove>(Next).ActionAssign();
			Tried = Tried | Next; // one that wants another lot or owner leaves the goods to those after it
		}
	});
}

// Validates: what was not done goes to a backorder, unless the operation type never makes one; the transfers that make
// one together, then those that never do, as Odoo's (two steps at most, whatever their number). Every transfer, its moves
// and the moves after them are kept to this work first, in the order at the top of StockEngine.cpp, whatever order they
// were given in: two who validate the same transfers never wait in a circle.
bool FStockPicking::ButtonValidate_Implementation()
{
	Env().Atomic([&]
	{
		PrepareToValidate(*this);
		// The transfers' stock moves in one step for those that make backorders and one for those that never do, each
		// taking its quant keys in order: two requests validating the same transfers, in whatever order, take them alike.
		PickAllWhereNoneIs(*this);
		const FRecordset Never = FRecordset::Filtered(&MakesNoBackorder);
		Cast<FStockMove>(AllLinked(*this - Never, "move_ids")).ActionDone(false);
		Cast<FStockMove>(AllLinked(Never, "move_ids")).ActionDone(true);
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

namespace
{
	// Refuses when there is nothing to split: the lines say nothing, all there is, or more than was asked for.
	void RequireSomethingToSplit(const FRecordset& Moves, const std::map<st_id, double>& SaidOf)
	{
		if (SaidOf.empty())
		{
			throw FError(LOCTEXT("SplitNothingSaid", "There is nothing to split off: say on the lines how much stays on this transfer. The rest goes to a new one."));
		}
		bool bAnyMissing = false;
		for (const FRecordset&& Move : Moves)
		{
			const auto Said = SaidOf.find(Move.Id());
			const double Stays = Said == SaidOf.end() ? 0 : Said->second;
			if (Stays > Move.Get("product_qty").AsFloat() + (QuantityStep / 2)) // untested (> as >=): no quantity is over by exactly half a step
			{
				throw FError(FLocText::Format(LOCTEXT("SplitTooMuch", "{0}: more is on its lines than was asked for. Take the surplus off before the transfer is split."), NameForUser(Move.Env(), Move.Related("product_id"))));
			}
			bAnyMissing = bAnyMissing || !IsAboutZero(RestOf(Move, Stays));
		}
		if (!bAnyMissing)
		{
			throw FError(LOCTEXT("SplitAllReady", "There is nothing to split off: all that was asked for is ready. Lower the quantity of what is to go later."));
		}
	}
} // namespace

bool FStockPicking::ActionSplitTransfer_Implementation()
{
	EnsureOne();
	RequireMayChangeTransfers(*this);
	Env().Atomic([&]
	{
		const FRecordset Moves = AllLinked(*this, "move_ids");
		RequirePlacesSeen(Moves);
		LockTransfersThenMoves(WithWhatTheyRead(Moves));
		const FRecordset Open = Unfinished(Moves);
		if (Open.IsEmpty() || StateOf(*this) == "draft")
		{
			throw FError(LOCTEXT("SplitUnderWay", "Only a transfer that is confirmed and not done yet can be split."));
		}
		const std::map<st_id, double> SaidOf = DoneByMove(Open.Mapped("move_line_ids").Filtered([](const FRecordset& Line)
		{ return !IsAboutZero(Line.Get("quantity").AsFloat()); }));
		RequireSomethingToSplit(Open, SaidOf);
		std::map<st_id, st_id> Made;
		FRecordset Later = Open.Browse(std::vector<st_id>{});
		for (const FRecordset&& Move : Open)
		{
			const auto Said = SaidOf.find(Move.Id());
			const double Rest = RestOf(Move, Said == SaidOf.end() ? 0 : Said->second);
			if (IsAboutZero(Rest))
			{
				continue;
			}
			const FRecordset Left = Said == SaidOf.end() ? FRecordset(Move) : SplitOff(Move, Rest, Env().Vals({}), true);
			Base::Write(Left, Env().Vals({{"picking_id", FValue::Ref(BackorderOf(*this, Made))}}));
			Later = Later | Left;
		}
		Cast<FStockMove>(Later).ActionConfirm();
		FollowLines(Open | Later);
		FollowMoves((Open | Later).Mapped("picking_id"));
		Cast<FStockMove>(Later.Filtered(&ReservesByItself)).ActionAssign();
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

#undef LOCTEXT_NAMESPACE
