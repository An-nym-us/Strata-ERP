// Reserving: what a move holds back of the stock under its source, or of what the moves before it brought, and what open
// lines let go of when a quant holds back more than it has (Odoo's _free_reservation).
#include "StockBrought.h"
#include "StockEngineParts.h"
#include "StockLots.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

namespace StockEngine
{
	FValue OwnerFor(const FRecordset& Move)
	{
		const FValue Asked = Move.Get("restrict_partner_id");
		const FRecordset Transfer = Move.Related("picking_id");
		return Asked.IsNull() && !Transfer.IsEmpty() ? Transfer.Get("owner_id") : Asked;
	}

	namespace
	{
		bool AsksForLots(const FRecordset& Move)
		{
			return !Move.Sudo().Related("restrict_lot_ids").IsEmpty();
		}
		// Whose stock may be taken: the owner's asked for, else the company's own and that of consignment vendors (design
		// 3.5); goods another owner keeps here go only with a move that names them.
		FDomain OwnedBy(st_id Owner)
		{
			const FDomain Asked{{.Field = "owner_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Owner)}};
			return (Owner != 0) ? Asked : Asked || FDomain{{.Field = "owner_id.consignment_vendor", .OperatorCode = ST_EQ, .Value = true}};
		}
	} // namespace

	FStockAsked AskedBy(const FRecordset& Move)
	{
		const FValue Owner = OwnerFor(Move);
		const std::string Goes(Move.Sudo().Related("location_dest_id").Get("usage").AsStr());
		return {.Product = IdIn(Move, "product_id"), .Place = IdIn(Move, "location_id"), .Company = IdIn(Move, "company_id"), .Owner = Owner.IsNull() ? 0 : Owner.AsInt(), .Lots = Move.Sudo().Related("restrict_lot_ids").Ids(), .Date = Move.Get("date").AsDatetime().Micros, .bAnyAge = Goes == "supplier" || Goes == "inventory"};
	}
	// Of the product, in the places under the source, of the owners and lots it may take, of its company or of none. Not in
	// one under the source where goods wait for their order (chain_only); of such a place, a move that starts there takes what
	// is held for nobody. Stock to be gone by the day of the move is passed over, unless its lots are asked for or it may be of
	// any age.
	FRecordset PlacesToTakeFrom(const FEnv& Env, st_id Source)
	{
		const FValue Place = FValue::Ref(Source);
		return Base::Search(Env["stock.location"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = Place}} && (FDomain{{.Field = "chain_only", .OperatorCode = ST_EQ, .Value = false}} || FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Place}}));
	}
	FDomain MayTake(const FRecordset& Places, const FStockAsked& Asked)
	{
		return MayTake(Places, Asked, {Asked.Product});
	}
	FDomain MayTake(const FRecordset& Places, const FStockAsked& Asked, const std::vector<st_id>& Products)
	{
		FDomain const Here = FDomain{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Products)}, {.Field = "location_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Places)}} && OwnedBy(Asked.Owner) && (FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Asked.Company)}} || FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}});
		if (!Asked.Lots.empty())
		{
			return Here && FDomain{{.Field = "lot_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Asked.Lots)}};
		}
		const FDatetimeValue Day{std::max(Asked.Date, Now().Micros)};
		return Asked.bAnyAge ? Here : Here && (FDomain{{.Field = "removal_date", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "removal_date", .OperatorCode = ST_GT, .Value = FValue(Day)}});
	}

	namespace
	{
		// Those with something free as read now: one below zero has nothing to give.
		std::vector<st_id> FreeAmong(const std::vector<FRecordset>& Gathered)
		{
			std::vector<st_id> Free;
			for (const FRecordset& Quant : Gathered)
			{
				if (FreeIn(Quant) >= QuantityStep / 2) // untested: one with nothing free gives nothing
				{
					Free.push_back(Quant.Id());
				}
			}
			return Free;
		}

		// What stock is counted together: an owner's, and of a numbered product each lot by itself.
		using FCounted = std::pair<st_id, st_id>;
		FCounted CountedWith(const FRecordset& Quant, bool bNumbered)
		{
			return {IdIn(Quant, "owner_id"), bNumbered ? IdIn(Quant, "lot_id") : 0};
		}
		// Odoo's _get_available_quantity: every quant of an owner (of a lot, for a numbered product) counts, so stock below
		// zero or held beyond what is there lessens what is free elsewhere; a total below zero leaves nothing to take.
		std::map<FCounted, double> NettedFree(const std::vector<FRecordset>& Gathered, bool bNumbered)
		{
			std::map<FCounted, double> Free;
			for (const FRecordset& Quant : Gathered)
			{
				Free[CountedWith(Quant, bNumbered)] += FreeIn(Quant);
			}
			return Free;
		}

		// What one move takes while it reserves: how much it wants, what it holds so far, and the lines for it.
		struct FTaking
		{
			FTaking(const FRecordset& InMove, double InWanted)
				: Move(InMove), bNumbered(IsNumbered(InMove.Sudo().Related("product_id"))), bSerial(IsSerial(InMove.Sudo().Related("product_id"))), Wanted(bSerial ? std::floor(InWanted + (QuantityStep / 2)) : InWanted)
			{
			}
			FTaking(const FTaking&) = delete;
			FTaking& operator=(const FTaking&) = delete;
			FTaking(FTaking&&) = delete;
			FTaking& operator=(FTaking&&) = delete;
			~FTaking() = default;
			[[nodiscard]] bool IsShort() const noexcept
			{
				return Held < Wanted - (QuantityStep / 2); // untested (< as <=): nothing is held short by exactly half a step
			}
			void StartAgain() noexcept
			{
				Held = 0;
				Lines.clear();
			}
			// Holds back what the quant has free, at most `Most`, up to what is still wanted: a line for it, or of a serial
			// product a line for each whole piece, up to MostPieceLines. Gives what it held.
			double HoldFrom(const FRecordset& Quant, double Most)
			{
				const double Free = std::min({Wanted - Held, FreeIn(Quant), Most});
				const double Take = bSerial ? std::floor(Free + (QuantityStep / 2)) : Free;
				if (Take < QuantityStep / 2) // untested (< as <=): nothing is free by exactly half a step
				{
					return 0;
				}
				const bool bByPiece = bSerial && Take <= MostPieceLines;
				const int Count = bByPiece ? NumberCutTo<int>(Take) : 1; // what is taken of a serial product is a whole number
				for (int Made = 0; Made < Count; ++Made)
				{
					Lines.push_back(LineFor(Move, Quant, bByPiece ? 1 : Take));
				}
				Held += Take;
				return Take;
			}

			const FRecordset& Move;
			bool bNumbered, bSerial;
			double Wanted, Held = 0;
			std::vector<FVals> Lines{};
		};
	} // namespace

	FReservation::FReservation(const FEnv& InEnv)
		: Env(InEnv)
	{
	}
	void FReservation::Add(const std::vector<FVals>& Lines)
	{
		for (const FVals& Line : Lines)
		{
			Products.insert(Line.Get("product_id").AsInt());
			Waiting.push_back(Line);
		}
	}
	void FReservation::MakeLines()
	{
		if (!Waiting.empty()) // untested (always so): of none only the database is asked about nothing
		{
			MakeHeldLines(Env, std::exchange(Waiting, {}));
			Products.clear(); // untested: kept, the next lines are only made sooner
		}
	}
	void FReservation::MakeLinesOf(st_id Product)
	{
		if (Products.contains(Product) || Waiting.size() >= MostWaiting)
		{
			MakeLines();
		}
	}
	const FRecordset& FReservation::PlacesUnder(st_id Source)
	{
		auto Found = Places.find(Source);
		if (Found == Places.end())
		{
			Found = Places.emplace(Source, PlacesToTakeFrom(Env, Source)).first;
		}
		return Found->second;
	}

	namespace
	{
		// Of what may be taken at any age, what the move may: as MayTake says it to the database.
		std::vector<FRecordset> YoungEnough(const std::vector<FRecordset>& Quants, const FStockAsked& Asked)
		{
			const int64_t Day = std::max(Asked.Date, Now().Micros);
			std::vector<FRecordset> Young;
			for (const FRecordset& Quant : Quants)
			{
				const FValue Until = Quant.Get("removal_date");
				if (Asked.bAnyAge || Until.IsNull() || Until.AsDatetime().Micros > Day)
				{
					Young.push_back(Quant);
				}
			}
			return Young;
		}
		// The first of them the move will draw on, when that one alone has enough; 0 when it is not so simple.
		st_id FirstToDrawOn(const std::string& Method, const std::vector<FRecordset>& Found, double Wanted)
		{
			for (const FRecordset& Quant : InRemovalOrder(Method, Found, Wanted))
			{
				const double Free = FreeIn(Quant);
				if (Free < -QuantityStep / 2)
				{
					return 0; // stock below zero: they are all kept first, in the order of their ids (TakeFromStock)
				}
				if (Free >= QuantityStep / 2)
				{
					return Free > Wanted - (QuantityStep / 2) ? Quant.Id() : 0;
				}
			}
			return 0;
		}
	} // namespace

	// review: a quant kept ahead stays kept to the end of the transaction, also when an earlier move of the step leaves its move
	// nothing of it; others pass over it meanwhile, as over any that this step draws on
	void FReservation::LookAhead(const std::vector<std::pair<FRecordset, double>>& Wanting)
	{
		Ahead.clear();
		using FAlike = std::tuple<st_id, st_id, st_id, std::string>; // from where, of which company and owner, and the removal method
		std::map<FAlike, std::vector<std::tuple<FRecordset, double, FStockAsked>>> Alike;
		for (const auto& [Move, Wanted] : Wanting)
		{
			if (const FStockAsked Asked = AskedBy(Move); Asked.Lots.empty())
			{
				Alike[{Asked.Place, Asked.Company, Asked.Owner, RemovalMethodFor(Move)}].emplace_back(Move, Wanted, Asked);
			}
		}
		const FRecordset Quants = Env.Sudo()["stock.quant"];
		std::set<st_id> Firsts;
		for (const auto& [Kind, Moves] : Alike)
		{
			if (Moves.size() < 2)
			{
				continue; // it asks for itself
			}
			std::vector<st_id> Asking;
			for (const auto& Each : Moves)
			{
				Asking.push_back(std::get<2>(Each).Product);
			}
			FStockAsked Any = std::get<2>(Moves.front());
			Any.bAnyAge = true;
			std::map<st_id, std::vector<FRecordset>> OfProduct;
			for (const FRecordset&& Quant : Base::Search(Quants, MayTake(PlacesUnder(Any.Place), Any, Asking).OrderBy(StoredOrderOf(std::get<3>(Kind)))))
			{
				OfProduct[IdIn(Quant, "product_id")].push_back(Quant);
			}
			for (const auto& [Move, Wanted, Asked] : Moves)
			{
				const std::vector<FRecordset>& Found = Ahead[Move.Id()] = YoungEnough(OfProduct[Asked.Product], Asked);
				Firsts.insert(FirstToDrawOn(std::get<3>(Kind), Found, Wanted));
			}
		}
		Firsts.erase(0);
		if (!Firsts.empty())
		{
			const std::vector<st_id> Ids = Quants.TakeFree(FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(std::vector<st_id>(Firsts.begin(), Firsts.end()))}}).Ids();
			Kept.insert(Ids.begin(), Ids.end());
		}
	}
	const std::vector<FRecordset>* FReservation::FoundFor(st_id Move) const
	{
		const auto Found = Ahead.find(Move);
		return Found == Ahead.end() ? nullptr : &Found->second;
	}

	FVals LineFor(const FRecordset& Move, const FRecordset& Quant, double Quantity)
	{
		const bool bQuant = !Quant.IsEmpty();
		return Move.Env().Vals({{"move_id", FValue::Ref(Move.Id())}, {"picking_id", Move.Get("picking_id")}, {"company_id", Move.Get("company_id")}, {"product_id", Move.Get("product_id")}, {"uom_id", FValue::Ref(Move.Related("product_id").Related("uom_id").Id())}, {"quantity", FValue(Quantity)}, {"location_id", bQuant ? Quant.Get("location_id") : Move.Get("location_id")}, {"location_dest_id", PlaceToPutInto(Move)}, {"lot_id", bQuant ? Quant.Get("lot_id") : FValue()}, {"package_id", bQuant ? Quant.Get("package_id") : FValue()}, {"owner_id", bQuant ? Quant.Get("owner_id") : OwnerFor(Move)}, {"date", Move.Get("date")}, {"reference", Move.Get("reference")}});
	}

	namespace
	{
		// Thrown to undo the taking of quants nobody kept, when it fell short.
		struct FFellShort : std::exception
		{
		};
		// Takes quants nobody keeps at this moment, one at a time, in the order given, so that only those drawn on are kept
		// from others (design 2.3); one somebody keeps is passed over. When that falls short while others keep some, nothing
		// is taken and none is kept: the step is undone (PostgreSQL lets go of rows kept since a savepoint when it is
		// undone). Gives whether it was not short.
		// speed: a statement for each quant tried, but for those kept ahead (FReservation::LookAhead)
		bool TakeUnkept(FTaking& Taking, const FReservation& Reservation, const std::vector<st_id>& InOrder)
		{
			const FRecordset Quants = Taking.Move.Env().Sudo()["stock.quant"];
			// Mostly the first has enough: then nothing can fall short, and no step is begun that could be undone.
			if (!InOrder.empty() && FreeIn(Quants.Browse({InOrder.front()})) > Taking.Wanted - (QuantityStep / 2))
			{
				const FRecordset First = Reservation.IsKept(InOrder.front()) ? Quants.Browse({InOrder.front()}) : Quants.TakeFree(FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(InOrder.front())}}.Limit(1));
				if (!First.IsEmpty())
				{
					Taking.HoldFrom(First, Taking.Wanted);
				}
				if (!Taking.IsShort())
				{
					return true;
				}
				Taking.StartAgain(); // somebody keeps it, or took of it since it was read
			}
			try
			{
				Taking.Move.Env().Atomic([&]
				{
					bool bPassedOver = false;
					for (const st_id Id : InOrder)
					{
						if (!Taking.IsShort())
						{
							break;
						}
						const FRecordset Quant = Quants.TakeFree(FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Id)}}.Limit(1));
						bPassedOver = bPassedOver || Quant.IsEmpty();
						if (!Quant.IsEmpty())
						{
							Taking.HoldFrom(Quant, Taking.Wanted);
						}
					}
					if (bPassedOver && Taking.IsShort())
					{
						throw FFellShort(); // what is missing is somebody's at this moment
					}
				});
			}
			catch (const FFellShort&)
			{
				Taking.StartAgain();
				return false;
			}
			return true;
		}
	} // namespace

	// Still short of what nobody keeps, the move keeps nothing it took, then waits for every quant it may take from, in id
	// order, and takes what they have free once they are left: of two who reserve at once, both get what there is, and
	// neither waits holding a quant the other waits for.
	// speed: every quant of the product under the place is read; page by page if a product is kept in thousands of places
	double TakeFromStock(FReservation& Reservation, const FRecordset& Move, double Wanted)
	{
		if (!CountsProduct(Move.Sudo().Related("product_id")))
		{
			return 0; // it has no quants: there is nothing to hold back
		}
		const FRecordset Quants = Move.Env().Sudo()["stock.quant"];
		const std::vector<FRecordset>* const Found = Reservation.FoundFor(Move.Id());
		const std::vector<FRecordset> Gathered = Found != nullptr ? InRemovalOrder(RemovalMethodFor(Move), *Found, Wanted) : InRemovalOrder(Move, MayTake(Reservation.PlacesUnder(IdIn(Move, "location_id")), AskedBy(Move)), Wanted);
		const std::vector<st_id> Candidates = FreeAmong(Gathered);
		FTaking Taking(Move, Wanted);
		if (std::ranges::any_of(Gathered, [](const FRecordset& Quant)
		{ return FreeIn(Quant) < -QuantityStep / 2; }))
		{
			// Where a quant holds less than nothing free, what is free is the total of all: they are all kept first, in id
			// order, so that two who reserve at once read it one after the other.
			// review: whether one is below zero is read before the lock; a quant that goes below zero while this move
			// reserves is netted by the next reservation (Odoo nets without any lock).
			std::vector<st_id> All;
			All.reserve(Gathered.size());
			for (const FRecordset& Quant : Gathered)
			{
				All.push_back(Quant.Id());
			}
			Quants.Browse(All).LockForChange();
			std::map<FCounted, double> Free = NettedFree(Gathered, Taking.bNumbered);
			for (const FRecordset& Quant : Gathered)
			{
				double& Left = Free[CountedWith(Quant, Taking.bNumbered)];
				Left -= Taking.HoldFrom(Quant, Left);
			}
		}
		else if (!TakeUnkept(Taking, Reservation, Candidates))
		{
			// review: a step that reserves several moves keeps what the earlier ones took while a later one waits here; two
			// such at once can wait in a circle, which PostgreSQL ends by refusing one (the order at the top of
			// StockEngine.cpp)
			Quants.Browse(Candidates).LockForChange();
			for (const FRecordset& Quant : InRemovalOrder(Move, FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Candidates)}}, Wanted))
			{
				Taking.HoldFrom(Quant, Wanted);
			}
		}
		Reservation.Add(Taking.Lines);
		return Taking.Held;
	}

	// What comes from a vendor, a customer, a count or a production is all there: the lots the move asks for, a serial to a
	// line; else, where the operation names lots, a line for each piece of a serial product, to be given its number, up to
	// MostPieceLines; else one line.
	void TakeFromOutside(FReservation& Reservation, const FRecordset& Move, double Wanted)
	{
		const FRecordset None = Move.Env()["stock.quant"];
		const FRecordset Product = Move.Sudo().Related("product_id");
		const FRecordset Type = Move.Sudo().Related("picking_type_id");
		const bool bSerial = IsSerial(Product);
		const bool bNames = Type.IsEmpty() || Type.Get("use_create_lots").AsBool() || Type.Get("use_existing_lots").AsBool();
		const FRecordset Lots = Move.Sudo().Related("restrict_lot_ids") - Move.Sudo().Related("move_line_ids").Mapped("lot_id");
		std::vector<FVals> Lines;
		double Left = Wanted;
		for (const FRecordset&& Lot : Lots)
		{
			if (Left < QuantityStep / 2)
			{
				break;
			}
			const double Take = bSerial ? 1 : Left; // several lots of a product stored by lot: the first is given it all
			FVals Line = LineFor(Move, None, Take);
			Line.Set("lot_id", FValue::Ref(Lot.Id()));
			Lines.push_back(Line);
			Left -= Take;
		}
		if (!AsksForLots(Move))
		{
			const bool bByPiece = bSerial && bNames && Left <= MostPieceLines;
			// untested (> as >=): a whole number of pieces is not half a step beyond one
			while (bByPiece && Left > 1 + (QuantityStep / 2))
			{
				Lines.push_back(LineFor(Move, None, 1));
				Left -= 1;
			}
			Lines.push_back(LineFor(Move, None, Left));
		}
		Reservation.Add(Lines);
	}

	namespace
	{
		// What the moves before this one brought and none of those after them took or holds, this one with them, as Odoo's
		// _get_available_move_lines counts it, corrections and returns too. Kept by the step (WithWhatTheyRead), so two after
		// the same one read this one after the other. A step a push rule made leaves to the others what their rules take on.
		std::map<FQuantKey, double> BroughtFor(const FRecordset& Move)
		{
			const FRecordset Origins = Move.Sudo().Related("move_orig_ids");
			std::map<FQuantKey, double> Left = LeftOfBrought(Origins);
			if (FollowsOrigin(Move.Sudo()))
			{
				const FRecordset Steps = Unfinished(Origins.Mapped("move_dest_ids")).Filtered(&FollowsOrigin) | Move.Sudo();
				const std::map<FQuantKey, st_id> Whose = StepsTakingOn(Origins, Steps, Left);
				std::erase_if(Left, [&](const auto& Goods)
				{ const auto Found = Whose.find(Goods.first); return Found == Whose.end() || Found->second != IdIn(Move, "rule_id"); });
			}
			return Left;
		}
	} // namespace

	// As Odoo: a move after others takes only what they brought, as it arrives, part by part; never other stock, which may
	// be another order's. The quants it was brought to are waited for together, in id order, and read again as they are
	// left; brought where no stock is kept, nothing is found, as in Odoo's strict reservation.
	double TakeFromOrigins(FReservation& Reservation, const FRecordset& Move, double Wanted)
	{
		const FRecordset Quants = Move.Env().Sudo()["stock.quant"];
		const FRecordset Asked = Move.Sudo().Related("restrict_lot_ids");
		std::vector<std::pair<FRecordset, double>> BroughtTo; // in key order
		std::vector<st_id> Ids;
		for (const auto& [Key, Brought] : BroughtFor(Move))
		{
			if (!Asked.IsEmpty() && !Asked.Contains(Key.Lot))
			{
				continue;
			}
			const FRecordset Quant = Base::Search(Quants, KeyDomain(Key).Limit(1));
			BroughtTo.emplace_back(Quant, Brought);
			if (!Quant.IsEmpty())
			{
				Ids.push_back(Quant.Id());
			}
		}
		Quants.Browse(Ids).LockForChange();
		FTaking Taking(Move, Wanted);
		for (const auto& [Quant, Brought] : BroughtTo)
		{
			if (!Quant.IsEmpty())
			{
				Taking.HoldFrom(Quant, Brought);
			}
		}
		Reservation.Add(Taking.Lines);
		return Taking.Held;
	}

	// A product that is not counted has no quants: a move of it after others moves what those brought, whatever lot it says.
	void TakeUncounted(FReservation& Reservation, const FRecordset& Move, double Wanted)
	{
		double Brought = 0;
		for (const auto& [Key, Quantity] : BroughtFor(Move))
		{
			Brought += Quantity;
		}
		const double Take = Move.Sudo().Related("move_orig_ids").IsEmpty() ? Wanted : std::min(Wanted, Brought);
		if (Take >= QuantityStep / 2)
		{
			Reservation.Add({LineFor(Move, Move.Env()["stock.quant"], Take)});
		}
	}

	// What it holds back goes down by what is over, and what it says with it (its hook holds what is free).
	double LetGoOfPart(const FRecordset& Line, double Over)
	{
		const double Holds = Line.Get("quantity_held").AsFloat();
		const double Says = Line.Get("quantity_product_uom").AsFloat();
		if (Holds < Over + (QuantityStep / 2)) // untested (< as <=): no line holds exactly half a step more
		{
			Base::Unlink(Line);
		}
		else
		{
			Base::Write(Line, Line.Env().Vals({{"quantity", FValue(InProductUnit(Line, Says - Over, true))}}));
		}
		return std::min(Holds, Over);
	}

	namespace
	{
		// Odoo's order of letting go: the lines of the transfers being done first, then those planned the latest, the newest
		// first among equals.
		std::vector<FRecordset> InFreeingOrder(const FRecordset& Candidates, const FRecordset& Leave)
		{
			const std::vector<st_id> Own = Leave.Mapped("picking_id").Ids();
			std::vector<std::tuple<bool, int64_t, st_id, FRecordset>> Ranked;
			for (const FRecordset&& Line : Candidates)
			{
				const FRecordset Transfer = Line.Related("picking_id");
				const FValue Planned = Transfer.IsEmpty() ? Line.Related("move_id").Get("date") : Transfer.Get("scheduled_date");
				Ranked.emplace_back(std::ranges::find(Own, Transfer.Id()) == Own.end(), -Planned.AsDatetime().Micros, -Line.Id(), Line);
			}
			std::ranges::stable_sort(Ranked, [](const auto& Left, const auto& Right)
			{ return std::tie(std::get<0>(Left), std::get<1>(Left), std::get<2>(Left)) < std::tie(std::get<0>(Right), std::get<1>(Right), std::get<2>(Right)); });
			std::vector<FRecordset> Sorted;
			Sorted.reserve(Ranked.size());
			for (const auto& Each : Ranked)
			{
				Sorted.push_back(std::get<3>(Each));
			}
			return Sorted;
		}
		// Lets go of `Over` held by open lines not picked on the quant, in Odoo's order: the lines, or part of the last. Gives
		// the moves of the lines changed.
		FRecordset LetGoOf(const FRecordset& Quant, double Over, const FRecordset& Leave)
		{
			const FRecordset Lines = Quant.Env()["stock.move.line"];
			const FDomain Holding = KeyDomain(KeyOfQuant(Quant)) && FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}, {.Field = "quantity_held", .OperatorCode = ST_GT, .Value = 0.0}, {.Field = "picked", .OperatorCode = ST_EQ, .Value = false}, {.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(Leave)}};
			FRecordset Moves = Quant.Env()["stock.move"];
			for (const FRecordset& Line : InFreeingOrder(Base::Search(Lines, Holding), Leave))
			{
				if (Over < QuantityStep / 2) // enough was let go of
				{
					break;
				}
				Moves = Moves | Line.Related("move_id");
				Over -= LetGoOfPart(Line, Over);
			}
			return Moves;
		}
	} // namespace

	// review: the moves let go of are others', found only from the quants, so kept after them, against the order at the
	// top of StockEngine.cpp: their lines' hooks keep each one's transfer and move, then all they and their reservation
	// read is kept before they are written. Two meet thus: this step, holding a quant, waits for such a move's transfer
	// while a validation or reservation of that transfer, holding it, waits for the quant; PostgreSQL refuses one, which
	// is run again from the start.
	FRecordset FreeOverReserved(const FEnv& Env, const FRecordset& Quants, const FRecordset& Leave)
	{
		// The engine lets go of others' holds on stock that is no longer there, whoever they are: as the system.
		FRecordset Touched = Env.Sudo()["stock.move"];
		for (const FRecordset&& Quant : Quants.Sudo())
		{
			const double Over = Quant.Get("reserved_quantity").AsFloat() - std::max(Quant.Get("quantity").AsFloat(), 0.0);
			if (Over >= QuantityStep / 2)
			{
				Touched = Touched | LetGoOf(Quant, Over, Leave);
			}
		}
		const FRecordset Moves = Touched.Exists();
		const FRecordset Following = Moves.Filtered(&FollowsOrigin);
		// untested: only which row is waited for first changes, in a step already marked review: above
		LockTransfersThenMoves(WithWhatTheyRead(Moves) | WithThoseAfter(Following));
		// As Odoo, the moves let go of no longer wait for those before them, and reserve again what there is. Not one that
		// starts in a place of a chain (chain_only): it may take nothing else there. Nor one pushed on after what is brought:
		// it stays after it, and is asked for as much less as is gone once the step that took it is done (SettleChain).
		Base::Write((Moves - Following).Filtered([](const FRecordset& Move)
		{ return !Move.Related("location_id").Get("chain_only").AsBool(); }),
		            Env.Vals({{"procure_method", "make_to_stock"}, {"move_orig_ids", FValue::Ids(std::vector<st_id>{})}}));
		Cast<FStockMove>(Moves).ActionAssign();
		return Following.Mapped("move_orig_ids");
	}

	namespace
	{
		bool TakesFromStock(const FRecordset& Move)
		{
			return KeepsStock(Move.Related("location_id")) && CountsStock(Move, "location_id") && Move.Sudo().Related("move_orig_ids").IsEmpty();
		}
		void ReserveOne(FReservation& Reservation, const FRecordset& Move, double Missing)
		{
			Reservation.MakeLinesOf(IdIn(Move, "product_id")); // what an earlier move took of it is no longer free
			if (!KeepsStock(Move.Related("location_id")))      // a vendor, a customer, a count: what comes from there is all there
			{
				TakeFromOutside(Reservation, Move, Missing);
			}
			else if (!CountsStock(Move, "location_id"))
			{
				TakeUncounted(Reservation, Move, Missing);
			}
			else if (!Move.Sudo().Related("move_orig_ids").IsEmpty())
			{
				TakeFromOrigins(Reservation, Move, Missing);
			}
			else
			{
				TakeFromStock(Reservation, Move, Missing);
			}
		}
	} // namespace

	// Each of the moves, kept already, holds back what it misses, one after the other in their order.
	void ReserveEach(const FRecordset& Moves)
	{
		std::vector<std::pair<FRecordset, double>> Wanting;
		for (const FRecordset&& Move : Moves)
		{
			const double Missing = Move.Get("product_qty").AsFloat() - HeldForMove(Move);
			if (Missing >= QuantityStep / 2 && !LacksItsSupply(Move)) // untested (>= as >): nothing is missing by exactly half a step
			{
				Wanting.emplace_back(Move, Missing);
			}
		}
		FReservation Reservation(Moves.Env());
		for (size_t From = 0; From < Wanting.size(); ++From)
		{
			if (From % FReservation::MostWaiting == 0)
			{
				std::vector<std::pair<FRecordset, double>> Next;
				for (size_t Index = From; Index < std::min(Wanting.size(), From + FReservation::MostWaiting); ++Index)
				{
					if (TakesFromStock(Wanting.at(Index).first))
					{
						Next.push_back(Wanting.at(Index));
					}
				}
				Reservation.LookAhead(Next);
			}
			ReserveOne(Reservation, Wanting.at(From).first, Wanting.at(From).second);
		}
		Reservation.MakeLines();
	}
} // namespace StockEngine
