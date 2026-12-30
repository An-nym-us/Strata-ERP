// What is picked on a round: the picker's lines, merged by place, product, lot and package in walking order, mirror the
// lines of the round's transfers, and what is said to be picked on one is written to those lines at once.
//
// The transfers' lines alone decide: a step reads them once their transfers and moves are kept. The picker's lines are
// written by FollowPickLines alone, once their batch is kept, so nothing is picked twice or lost between two people.
#include "StockBatch.h"
#include "StockEngineParts.h"
#include "StockLots.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockPackageParts.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// A stop of the walk: one product, lot and package at one place. While packages are off, the goods in them are of the
	// same stop as the loose ones (StockLoose.h).
	struct FStop
	{
		st_id Place = 0, Product = 0, Lot = 0, Package = 0;
		auto operator<=>(const FStop&) const = default;
	};
	FStop StopOf(const FRecordset& One)
	{
		return {.Place = IdIn(One, "location_id"), .Product = IdIn(One, "product_id"), .Lot = IdIn(One, "lot_id"), .Package = UsesPackages(One.Env()) ? IdIn(One, "package_id") : 0};
	}
	// How much, in the product's own unit, a transfer asks for at a stop, and how much of it was picked.
	struct FPart
	{
		double Asked = 0, Picked = 0;
	};
	using FParts = std::map<st_id, FPart>; // by transfer

	// The transfers' lines there is something on, done ones too.
	FDomain CountedLinesOf(const FRecordset& Transfers)
	{
		return FDomain{{.Field = "picking_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Transfers)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}};
	}
	FRecordset LinesOf(const FRecordset& Transfers, const FDomain& More)
	{
		return Base::Search(Transfers.Env().Sudo()["stock.move.line"], (CountedLinesOf(Transfers) && More).OrderBy("id"));
	}
	// The stops of those lines, added up by the database as they are in it now: what somebody else's pick left while this one
	// waited is in it, though none of the lines is kept.
	std::map<FStop, FParts> StopsOf(const FRecordset& Transfers, const FDomain& More = FDomain())
	{
		const bool bPackages = UsesPackages(Transfers.Env());
		std::map<FStop, FParts> Stops;
		for (const std::vector<FValue>& Row : Transfers.Env().Sudo()["stock.move.line"].ReadGroup(CountedLinesOf(Transfers) && More, {"location_id", "product_id", "lot_id", "package_id", "picking_id", "picked"}, {"quantity_product_uom:sum"}))
		{
			FPart& Part = Stops[FStop{.Place = Row.at(0).AsInt(), .Product = Row.at(1).AsInt(), .Lot = Row.at(2).AsInt(), .Package = bPackages ? Row.at(3).AsInt() : 0}][Row.at(4).AsInt()];
			const double Quantity = Row.at(6).AsFloat();
			Part.Asked += Quantity;
			Part.Picked += Row.at(5).AsBool() ? Quantity : 0;
		}
		return Stops;
	}
	FPart SumOf(const FParts& Parts) noexcept
	{
		FPart Sum;
		for (const auto& [Transfer, Part] : Parts)
		{
			Sum.Asked += Part.Asked;
			Sum.Picked += Part.Picked;
		}
		return Sum;
	}
	const char* PickStateOf(const FPart& Part) noexcept
	{
		if (IsAboutZero(Part.Picked))
		{
			return "to_pick";
		}
		return IsAboutZero(Part.Asked - Part.Picked) ? "picked" : "short";
	}

	// The slot of each transfer of a round.
	std::map<st_id, int64_t> SlotsOf(const FRecordset& Transfers)
	{
		std::map<st_id, int64_t> Slots;
		for (const FRecordset&& Transfer : Transfers)
		{
			Slots[Transfer.Id()] = Transfer.Get("batch_slot").AsInt();
		}
		return Slots;
	}
	// The transfers of these parts by their slots: the first slot is filled first.
	std::vector<st_id> InSlotOrder(const FParts& Parts, const std::map<st_id, int64_t>& Slots)
	{
		std::vector<st_id> Order;
		for (const auto& [Transfer, Part] : Parts)
		{
			Order.push_back(Transfer);
		}
		std::ranges::stable_sort(Order, [&](st_id Left, st_id Right)
		{ return std::pair(Slots.at(Left), Left) < std::pair(Slots.at(Right), Right); });
		return Order;
	}
	// "#1: 3, #4: 2.5"
	std::string SlotsText(const FParts& Parts, const std::map<st_id, int64_t>& Slots)
	{
		std::string Text;
		for (const st_id Transfer : InSlotOrder(Parts, Slots))
		{
			Text += std::format("{}#{}: {}", Text.empty() ? "" : ", ", Slots.at(Transfer), RoundTo(Parts.at(Transfer).Asked, QuantityStep));
		}
		return Text;
	}

	// ---- the picker's lines follow ----

	// The parts of one of the picker's lines, one for each transfer.
	void FollowSlots(const FRecordset& Row, const FParts& Parts, const std::map<st_id, int64_t>& Slots)
	{
		const FRecordset All = Base::Search(Row.Env()["stock.picking.batch.line.slot"], FDomain{{.Field = "line_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Row.Id())}});
		All.LockForChange(); // read again, as FollowPickLines does
		std::set<st_id> There;
		std::vector<st_id> Gone;
		for (const FRecordset&& One : All)
		{
			const auto Found = Parts.find(IdIn(One, "picking_id"));
			if (Found == Parts.end())
			{
				Gone.push_back(One.Id());
				continue;
			}
			There.insert(Found->first);
			WriteWhatDiffers(One, {{"slot", FValue(Slots.at(Found->first))}, {"quantity", FValue(Found->second.Asked)}, {"quantity_picked", FValue(Found->second.Picked)}});
		}
		Base::Unlink(All.Browse(Gone));
		std::vector<FVals> New;
		for (const auto& [Transfer, Part] : Parts)
		{
			if (!There.contains(Transfer))
			{
				New.push_back(Row.Env().Vals({{"line_id", FValue::Ref(Row.Id())}, {"company_id", Row.Get("company_id")}, {"picking_id", FValue::Ref(Transfer)}, {"slot", FValue(Slots.at(Transfer))}, {"quantity", FValue(Part.Asked)}, {"quantity_picked", FValue(Part.Picked)}}));
			}
		}
		if (!New.empty())
		{
			All.CreateMany(New);
		}
	}
	FRecordset NewRow(const FRecordset& Batch, const FStop& Stop, const FParts& Parts)
	{
		const FPart Sum = SumOf(Parts);
		return Base::Create(Batch.Env()["stock.picking.batch.line"], Batch.Env().Vals({{"batch_id", FValue::Ref(Batch.Id())}, {"company_id", Batch.Get("company_id")}, {"location_id", FValue::Ref(Stop.Place)}, {"product_id", FValue::Ref(Stop.Product)}, {"lot_id", LinkOrNone(Stop.Lot)}, {"package_id", LinkOrNone(Stop.Package)}, {"quantity", FValue(Sum.Asked)}}));
	}
	// Who picked and when stays with a line until nothing is picked on it.
	void FollowRow(const FRecordset& Row, const FParts& Parts, const std::map<st_id, int64_t>& Slots, bool bJustPicked)
	{
		const FPart Sum = SumOf(Parts);
		const FRecordset Place = Row.Related("location_id");
		const bool bOther = !IsAboutZero(Row.Get("quantity").AsFloat() - Sum.Asked);
		FValue By;
		FValue On;
		if (!IsAboutZero(Sum.Picked))
		{
			By = bJustPicked ? FValue::Ref(Row.Env().Uid()) : LinkOrNone(IdIn(Row, "picked_by"));
			On = bJustPicked ? FValue(Now()) : Row.Get("picked_on");
		}
		const std::string Name(Place.Get("complete_name").AsStr());
		const std::string Text = SlotsText(Parts, Slots);
		// Said to have changed until the picker says what they took: a button that says "all" would mean another number.
		const bool bChanged = !bJustPicked && (bOther || Row.Get("changed").AsBool());
		WriteWhatDiffers(Row, {{"walk_sequence", Place.Get("sequence")}, {"walk_name", FValue(Name)}, {"quantity", FValue(Sum.Asked)}, {"quantity_picked", FValue(Sum.Picked)}, {"slots", FValue(Text)}, {"changed", FValue(bChanged)}, {"pick_state", FValue(PickStateOf(Sum))}, {"picked_by", By}, {"picked_on", On}});
		FollowSlots(Row, Parts, Slots);
	}
} // namespace

namespace StockEngine
{
	// speed: every line of the round is read and compared each time one changes; only the stops touched, if rounds of
	// hundreds of lines show it
	void FollowPickLines(const FRecordset& Batch, const std::set<st_id>& Picked)
	{
		// access: as FollowNotes, which has kept the batch
		const FWritingBatches Writing;
		const FRecordset Transfers = TransfersOf(Batch);
		const FRecordset Rows = Base::Search(Batch.Env()["stock.picking.batch.line"], FDomain{{.Field = "batch_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Batch.Id())}});
		// The transfers' lines are only read: somebody who picks for another transfer keeps theirs, and waits for this batch.
		Rows.LockForChange();
		std::map<FStop, FParts> Stops = StopsOf(Transfers);
		const std::map<st_id, int64_t> Slots = SlotsOf(Transfers);
		const auto Count = NumberAs<int64_t>(Stops.size());
		const int64_t Done = std::ranges::count_if(Stops, [](const auto& One) noexcept
		{ return std::string_view(PickStateOf(SumOf(One.second))) == "picked"; });
		std::vector<st_id> Gone;
		for (const FRecordset&& Row : Rows)
		{
			const auto Found = Stops.find(StopOf(Row));
			if (Found == Stops.end())
			{
				Gone.push_back(Row.Id());
				continue;
			}
			FollowRow(Row, Found->second, Slots, Picked.contains(Row.Id()));
			Stops.erase(Found);
		}
		Base::Unlink(Rows.Browse(Gone));
		for (const auto& [Stop, Parts] : Stops)
		{
			FollowRow(NewRow(Batch, Stop, Parts), Parts, Slots, false);
		}
		WriteWhatDiffers(Batch, {{"line_count", FValue(Count)}, {"picked_count", FValue(Done)}});
	}
} // namespace StockEngine

// ---- picking ----

namespace
{
	// What the picker says of a stop: how much each transfer gets, worked out from how it stands once it is kept.
	using FShare = std::function<FParts(const FParts&, const std::map<st_id, int64_t>&)>;

	double UnitStep(const FRecordset& Product)
	{
		return std::max(QuantityStep, Product.Related("uom_id").Get("rounding").AsFloat());
	}
	// A quantity a person typed: a number of the product's unit, or all that is asked for.
	void RequireSensible(double Quantity, double Asked, const FRecordset& Product)
	{
		if (!std::isfinite(Quantity) || Quantity < 0)
		{
			throw FError(LOCTEXT("PickNegative", "The quantity picked is nothing or more."));
		}
		// What is asked for may itself be no whole number of units (a dozen of a kilogram): all of it can be picked.
		if (!IsAboutZero(Quantity - Asked) && !IsAboutZero(Quantity - RoundTo(Quantity, UnitStep(Product))))
		{
			throw FError(LOCTEXT("PickRounding", "This quantity is finer than the product's unit is counted in."));
		}
	}

	[[noreturn]] void RefusePickedMeanwhile(const FParts& Now)
	{
		throw FError(FLocText::Format(LOCTEXT("PickedMeanwhile", "This line changed while you were at it: {0} of {1} are picked now. Look at it again, then say what you took."), std::format("{}", RoundTo(SumOf(Now).Picked, QuantityStep)), std::format("{}", RoundTo(SumOf(Now).Asked, QuantityStep))));
	}

	// What a move's lines hold beyond what it asks for: more of it was picked.
	double HeldBeyondAsked(const FRecordset& Move)
	{
		double Held = 0;
		for (const FRecordset&& Line : Move.Related("move_line_ids"))
		{
			Held += Line.Get("quantity_product_uom").AsFloat();
		}
		return std::max(0.0, Held - Move.Get("product_qty").AsFloat());
	}
	void WriteTaken(const FRecordset& Line, double Quantity, bool bPicked)
	{
		const auto [Unit, Amount] = InMoveUnitIfExact(Line, Quantity);
		Base::Write(Line, Line.Env().Vals({{"quantity", FValue(Amount)}, {"uom_id", FValue::Ref(Unit)}, {"picked", FValue(bPicked)}}));
	}
	// Says that only `Take` of a line is picked: it becomes two, the part and the rest as it was. What the move holds beyond what it
	// asks for is not kept for later but let go of.
	void PickPart(const FRecordset& Line, double Holds, double Take)
	{
		const double Rest = std::max(0.0, Holds - Take - HeldBeyondAsked(Line.Related("move_id")));
		if (IsAboutZero(Take))
		{
			WriteTaken(Line, Rest, false);
			return;
		}
		WriteTaken(Line, Take, true);
		if (!IsAboutZero(Rest))
		{
			const auto [Unit, Amount] = InMoveUnitIfExact(Line, Rest);
			Base::Copy(Line, Line.Env().Vals({{"quantity", FValue(Amount)}, {"uom_id", FValue::Ref(Unit)}, {"picked", false}}));
		}
	}

	// Picks `Target` of the transfer's lines at the stop, those picked before first; what goes beyond them all is held on the
	// first as well. The lines are written as the user, each asking their right to it.
	void PickOnLines(const FRecordset& Lines, double Target)
	{
		std::vector<st_id> Order;
		for (const bool bPicked : {true, false})
		{
			for (const FRecordset&& Line : Lines)
			{
				if (Line.Get("picked").AsBool() == bPicked)
				{
					Order.push_back(Line.Id());
				}
			}
		}
		double Wanted = Target;
		for (const FRecordset&& Line : Lines.Browse(Order))
		{
			const double Holds = Line.Get("quantity_product_uom").AsFloat();
			const double Take = std::min(Holds, Wanted);
			Wanted -= Take;
			const bool bTaken = !IsAboutZero(Take);
			if (!IsAboutZero(Holds - Take) && (bTaken || !IsAboutZero(HeldBeyondAsked(Line.Related("move_id")))))
			{
				PickPart(Line, Holds, Take);
			}
			else if (Line.Get("picked").AsBool() != bTaken) // untested (always so): said again as it is, only a write more
			{
				Base::Write(Line, Line.Env().Vals({{"picked", FValue(bTaken)}}));
			}
		}
		if (!Order.empty() && !IsAboutZero(Wanted))
		{
			const FRecordset First = Lines.Browse({Order.front()});
			WriteTaken(First, First.Get("quantity_product_uom").AsFloat() + Wanted, true);
		}
	}

	// Which of the transfers' lines are at a stop.
	FDomain LinesAt(const FEnv& Env, const FStop& Stop)
	{
		const FDomain Goods{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Stop.Place)}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Stop.Product)}, {.Field = "lot_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Stop.Lot)}};
		return UsesPackages(Env) ? Goods && FDomain{{.Field = "package_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Stop.Package)}} : Goods;
	}

	// Picks at one of the picker's lines. `Shown` is what the picker was looking at: a stop somebody else picked at, or
	// whose transfers changed, since then is refused rather than written over.
	void PickAt(const FRecordset& Row, const std::function<bool(const FParts&)>& IsAsShown, const FShare& Share)
	{
		const FEnv UserEnv = Row.Env();
		const FRecordset SystemRow = Row.Sudo();
		const FRecordset Batch = SystemRow.Related("batch_id");
		const FRecordset Transfers = TransfersOf(Batch);
		RequireMayChange(UserEnv["stock.picking"].Browse(Transfers.Ids())); // the lines are written as the user below
		const FDomain Here = LinesAt(UserEnv, StopOf(SystemRow));
		const FRecordset Concerned = LinesOf(Transfers, Here);
		LockTransfersThenMoves(Concerned.Mapped("move_id"));
		// From here on what is read is what counts: whoever picks here, or finishes one of these transfers, waits.
		const FRecordset Lines = LinesOf(TransfersOf(Batch), Here);
		Lines.LockForChange(); // read again: they were looked at before the wait
		const FParts Now = Lines.IsEmpty() ? FParts{} : StopsOf(TransfersOf(Batch), Here).begin()->second;
		if (IdSet(Lines.Mapped("move_id")) != IdSet(Concerned.Mapped("move_id")) || !IsAsShown(Now))
		{
			RefusePickedMeanwhile(Now);
		}
		const FParts Wanted = Share(Now, SlotsOf(TransfersOf(Batch)));
		TakeQuantsInIdOrder(UserEnv, HeldBy(Lines, 1));
		for (const auto& [Transfer, Part] : Wanted)
		{
			if (IsAboutZero(Part.Picked - Now.at(Transfer).Picked))
			{
				continue;
			}
			const FRecordset One = Lines.Env()["stock.picking"].Browse({Transfer});
			if (!Stock::IsBeingPicked(One) || IsFinished(One))
			{
				throw FError(LOCTEXT("PickAfterRound", "This round is not under way, or the transfer is done: what was picked for it stays as it is."));
			}
			PickOnLines(UserEnv["stock.move.line"].Browse(Lines.Filtered([&](const FRecordset& Line)
			{ return IdIn(Line, "picking_id") == Transfer; }).Ids()),
			            Part.Picked);
		}
		NoteForBatches(UserEnv, {.Batches = IdSet(Batch), .Picked = IdSet(Row)});
	}

	// The first slots are filled first, so that the last go short; a finished transfer keeps what it had. More than is asked for
	// goes to the one transfer there is.
	FShare InSlots(double Total, const FRecordset& Transfers)
	{
		return [Total, Transfers](const FParts& Now, const std::map<st_id, int64_t>& Slots)
		{
			FParts Out = Now;
			double Left = Total;
			const auto Finished = [&](st_id Transfer)
			{ return IsFinished(Transfers.Browse({Transfer})); };
			for (const auto& [Transfer, Part] : Now)
			{
				Left -= Finished(Transfer) ? Part.Picked : 0;
			}
			if (Left < -QuantityStep / 2)
			{
				throw FError(LOCTEXT("PickBelowDone", "More than that went out already with transfers that are done."));
			}
			if (Left > QuantityStep / 2 && Now.size() == 1 && Finished(Now.begin()->first))
			{
				throw FError(LOCTEXT("PickMoreAfterDone", "The transfer is done: nothing more is picked for it."));
			}
			for (const st_id Transfer : InSlotOrder(Now, Slots))
			{
				if (!Finished(Transfer))
				{
					Out[Transfer].Picked = Now.size() == 1 ? Left : std::min(Now.at(Transfer).Asked, std::max(Left, 0.0));
					Left -= Out[Transfer].Picked;
				}
			}
			return Out;
		};
	}
	bool IsAmount(double One, double Other) noexcept
	{
		return IsAboutZero(One - Other);
	}
	// Whether the stop still stands as this line of the picker's says.
	std::function<bool(const FParts&)> AsOnRow(const FRecordset& Row)
	{
		const double Asked = Row.Get("quantity").AsFloat();
		const double Picked = Row.Get("quantity_picked").AsFloat();
		return [Asked, Picked](const FParts& Now) noexcept
		{ const FPart Sum = SumOf(Now); return IsAmount(Sum.Asked, Asked) && IsAmount(Sum.Picked, Picked); };
	}
	void PickOnRow(const FRecordset& Row, double Total)
	{
		const double Asked = Row.Get("quantity").AsFloat();
		RequireSensible(Total, Asked, Row.Sudo().Related("product_id"));
		if (Total > Asked + (QuantityStep / 2) && Row.Related("slot_ids").Num() > 1)
		{
			throw FError(FLocText::Format(LOCTEXT("PickMoreForWhom", "Only {0} are asked for here. To take more, say for which transfer: open the line and type it there."), std::format("{}", RoundTo(Asked, QuantityStep))));
		}
		PickAt(Row, AsOnRow(Row), InSlots(Total, Row.Env().Sudo()["stock.picking"]));
	}

	// The engine writes what follows the transfers; so may code running as the system, which the next change of a transfer's
	// line puts right again. No request comes here so: every other field is read-only to it.
	bool IsWrittenAsGiven(const FEnv& Where, const FVals& Vals)
	{
		return FWritingBatches::IsOn() || (Where.IsSudo() && !Vals.Has("quantity_picked"));
	}
	// Only what was picked is said by people; everything else on these lines follows the transfers.
	double PickedIn(const FVals& Vals)
	{
		if (!Vals.Has("quantity_picked"))
		{
			throw FError(LOCTEXT("PickOnly", "Of a batch's lines only the quantity picked is written: the rest follows the transfers."));
		}
		const FValue Given = Vals.Get("quantity_picked");
		return Given.IsNull() ? 0 : Given.AsFloat();
	}
} // namespace

void FStockPickingBatchLine::ComputePastDate_Implementation()
{
	for (const FStockPickingBatchLine& Row : *this)
	{
		// access: whoever reads a stop is told whether its lot is past a date, and nothing else of the lot
		Row.Set("past_date", PastDateOf(Row.Sudo().Related("lot_id")));
	}
}

bool FStockPickingBatchLine::PickOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (IsWrittenAsGiven(Env(), Vals))
	{
		return Super(Vals);
	}
	RequireSeen(*this);
	CheckAccess(EPerm::Write);
	const double Total = PickedIn(Vals);
	InBatchedStep(Env(), [&]
	{
		for (const FRecordset& Row : *this)
		{
			PickOnRow(Row, Total);
		}
	});
	return true;
}

bool FStockPickingBatchLineSlot::PickOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (IsWrittenAsGiven(Env(), Vals))
	{
		return Super(Vals);
	}
	RequireSeen(*this);
	CheckAccess(EPerm::Write);
	const double Taken = PickedIn(Vals);
	InBatchedStep(Env(), [&]
	{
		for (const FRecordset& One : *this)
		{
			const FRecordset Row = One.Related("line_id");
			const double Asked = One.Get("quantity").AsFloat();
			const double Picked = One.Get("quantity_picked").AsFloat();
			const st_id Transfer = IdIn(One, "picking_id");
			RequireSensible(Taken, Asked, Row.Sudo().Related("product_id"));
			PickAt(Row, [=](const FParts& Now)
			{
				const auto Found = Now.find(Transfer);
				return Found != Now.end() && IsAmount(Found->second.Asked, Asked) && IsAmount(Found->second.Picked, Picked);
			}, [=](const FParts& Now, const std::map<st_id, int64_t>&)
			{
				FParts Out = Now;
				Out[Transfer].Picked = Taken;
				return Out;
			});
		}
	});
	return true;
}

bool FStockPickingBatchLine::ActionPickAll_Implementation()
{
	RequireSeen(*this);
	CheckAccess(EPerm::Write);
	InBatchedStep(Env(), [&]
	{
		for (const FRecordset& Row : *this)
		{
			if (Row.Get("changed").AsBool())
			{
				throw FError(LOCTEXT("PickAllChanged", "The quantity asked for changed after the round started. Say how many you took."));
			}
			PickOnRow(Row, Row.Get("quantity").AsFloat());
		}
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FStockPickingBatchLine::ActionPickNone_Implementation()
{
	RequireSeen(*this);
	CheckAccess(EPerm::Write);
	InBatchedStep(Env(), [&]
	{
		for (const FRecordset& Row : *this)
		{
			PickOnRow(Row, 0);
		}
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

FVals FStockPickingBatchLine::ActionStopLines_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	const FRecordset Row = Sudo(); // access: only to find the lines, which the user then reads with their own rights
	const FRecordset Lines = LinesOf(TransfersOf(Row.Related("batch_id")), LinesAt(Env(), StopOf(Row)) && FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}});
	return Env().Vals({{"type", "ir.actions.act_window"}, {"id", FValue(Env().Ref("stock.action_picking_batch_stop_lines").Id())}, {"res_ids", FValue::Ids(Lines.Ids())}});
}

#undef LOCTEXT_NAMESPACE
