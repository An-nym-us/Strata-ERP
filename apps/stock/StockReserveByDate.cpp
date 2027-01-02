// When stock is held back for moves that wait for it, as Odoo's: by the daily job for those of a type that reserves "Before the
// scheduled date" whose day has come, and when goods arrive for those short of them.
#include "StockEngineParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

namespace
{
	constexpr size_t MovesInOneGo = 200;

	// The open moves that hold less than they ask for.
	FDomain ShortOfStock()
	{
		return FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "confirmed"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "partially_available"}};
	}

	// How many days before its scheduled date a move of this type has its turn, urgent ones apart. Kept within a hundred
	// years: a number typed wrong counts no further.
	int64_t DaysBefore(const FRecordset& Type, bool bUrgent)
	{
		return std::clamp<int64_t>(Type.Get(bUrgent ? "reservation_days_before_priority" : "reservation_days_before").AsInt(), 0, 36500);
	}

	// The open moves short of stock whose turn has come, of these types: any day for a type that reserves when they are
	// confirmed, and none by hand. Asked of the type as it is now, so that days
	// changed on it hold for every move there is.
	FDomain DueMoves(const FRecordset& Types)
	{
		FDomain Due{{.Field = "id", .OperatorCode = ST_EQ, .Value = int64_t{0}}}; // none
		for (const FRecordset&& Type : Types)
		{
			const FDomain Its{{.Field = "picking_type_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Type.Id())}};
			if (Type.Get("reservation_method").AsStr() == "at_confirm")
			{
				Due = Due || Its;
				continue;
			}
			for (const bool bUrgent : {false, true})
			{
				const FDatetimeValue Until = FDatetimeValue::Of(1970, 1, 1).AddDays(static_cast<double>((FDateValue::Today() + (DaysBefore(Type, bUrgent) + 1)).Days));
				Due = Due || (Its && FDomain{{.Field = "priority", .OperatorCode = ST_EQ, .Value = bUrgent ? "1" : "0"}, {.Field = "date", .OperatorCode = ST_LT, .Value = FValue(Until)}});
			}
		}
		return Due && ShortOfStock();
	}
	// The operation types whose moves reserve by themselves, archived ones too: their moves are open all the same.
	FRecordset TypesReserving(const FEnv& System)
	{
		const FContextScope WithArchived = System.WithContext({{"active_test", false}});
		return Base::Search(System["stock.picking.type"], FDomain{{.Field = "reservation_method", .OperatorCode = ST_NE, .Value = "manual"}});
	}
	// The open moves short of stock whose turn to reserve has come: of a type that reserves when they are confirmed, or of none,
	// or their day is here.
	FDomain ReservingNow(const FEnv& System)
	{
		const FDomain OfNone{{.Field = "picking_type_id", .OperatorCode = ST_EQ, .Value = FValue()}};
		return (OfNone && ShortOfStock()) || DueMoves(TypesReserving(System));
	}
	// How much of a product at a place, and on the shelves of it, nobody holds.
	double FreeAt(const FEnv& System, st_id Product, st_id Place)
	{
		double Free = 0;
		for (const std::vector<FValue>& Row : System["stock.quant"].ReadGroup(FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product)}, {.Field = "location_id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Place)}}, {"product_id"}, {"quantity:sum", "reserved_quantity:sum"}))
		{
			Free += Row.at(1).AsFloat() - Row.at(2).AsFloat();
		}
		return Free;
	}
	// Whether goods brought there are for whoever needs them: kept in stock, and not waiting for the order they came for.
	bool IsForAnybody(const FRecordset& Place)
	{
		return KeepsStock(Place) && !Place.Get("chain_only").AsBool();
	}
	using FProductAtPlace = std::pair<st_id, st_id>;
	// The moves that take a product, or one of these, from a place or one it is in, and wait for no move before them.
	FDomain TakenFrom(st_id Place, const FDomain& Products)
	{
		return Products && FDomain{{.Field = "location_id", .OperatorCode = ST_PARENT_OF, .Value = FValue::Ref(Place)}, {.Field = "procure_method", .OperatorCode = ST_EQ, .Value = "make_to_stock"}, {.Field = "move_orig_ids", .OperatorCode = ST_EQ, .Value = FValue()}};
	}
	// Those of what comes that any of the moves asked for with `Now` wait for: one question for each place, whatever the number
	// of products. Mostly nobody waits for anything.
	std::set<FProductAtPlace> WaitedFor(const FEnv& System, const std::map<FProductAtPlace, double>& Coming, const FDomain& Now)
	{
		std::map<st_id, std::vector<st_id>> ProductsAt;
		for (const auto& [Key, Quantity] : Coming)
		{
			ProductsAt[Key.second].push_back(Key.first);
		}
		std::set<FProductAtPlace> Waited;
		for (const auto& [Place, Products] : ProductsAt)
		{
			const FDomain AnyOfThem{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Products)}};
			for (const std::vector<FValue>& Row : System["stock.move"].ReadGroup(TakenFrom(Place, AnyOfThem) && Now, {"product_id"}, {"__count"}))
			{
				Waited.emplace(Row.front().AsInt(), Place);
			}
		}
		return Waited;
	}
} // namespace

// speed: a search for each product and place somebody waits for, by the index of open moves
FRecordset StockEngine::ShortOfWhatComes(const FRecordset& Moves, const FRecordset& Tried)
{
	const FRecordset Read = Moves.Sudo();
	const FRecordset Others = Read | Tried.Sudo();
	std::map<FProductAtPlace, double> Coming;
	for (const FRecordset&& Move : Read)
	{
		if (IsForAnybody(Move.Related("location_dest_id")))
		{
			Coming[{IdIn(Move, "product_id"), IdIn(Move, "location_dest_id")}] += std::max(Move.Get("product_qty").AsFloat(), HeldForMove(Move));
		}
	}
	FRecordset Short = Read.Browse(std::vector<st_id>{});
	if (Coming.empty())
	{
		return Short;
	}
	const FDomain Now = ReservingNow(Read.Env()) && FDomain{{.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(Others)}};
	const std::set<FProductAtPlace> Waited = WaitedFor(Read.Env(), Coming, Now);
	for (auto& [Key, Quantity] : Coming)
	{
		if (!Waited.contains(Key))
		{
			continue;
		}
		if (!Tried.IsEmpty())
		{
			Quantity = std::min(Quantity, FreeAt(Read.Env(), Key.first, Key.second));
		}
		if (Quantity < QuantityStep / 2)
		{
			continue;
		}
		const FDomain Theirs = TakenFrom(Key.second, FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Key.first)}});
		for (const FRecordset&& Move : Base::Search(Read, (Theirs && Now).OrderBy("priority desc, date, id").Limit(MovesInOneGo)))
		{
			if (Quantity < QuantityStep / 2)
			{
				break;
			}
			Short = Short | Move;
			Quantity -= std::max(Move.Get("product_qty").AsFloat() - HeldForMove(Move), 0.0);
		}
	}
	return Short;
}

void FStockMove::ComputeReservationDate_Implementation()
{
	for (const FStockMove& Move : *this)
	{
		// access: the reader of a move is told its day, and nothing else of an operation type they may not read
		const FRecordset Type = Move.Sudo().Related("picking_type_id");
		const bool bByDate = !IsFinished(Move) && !Move.Get("date").IsNull() && !Type.IsEmpty() && Type.Get("reservation_method").AsStr() == "by_date";
		Move.Set("reservation_date", bByDate ? FValue(Move.Get("date").AsDatetime().Date() - DaysBefore(Type, Move.Get("priority").AsStr() == "1")) : FValue());
	}
}

// The system's work, for every company: the urgent first, then the earliest. Several servers may run it at once: the name
// kept for the company has the second wait, and what the first reserved is not due any more.
void FStockMove::ReserveByDate_Implementation()
{
	const FEnv System = Env().Sudo();
	std::map<st_id, std::vector<st_id>> TypesOf; // by company
	for (const FRecordset&& Type : TypesReserving(System))
	{
		TypesOf[IdIn(Type, "company_id")].push_back(Type.Id());
	}
	for (const auto& [Company, Ids] : TypesOf)
	{
		const FRecordset Types = System["stock.picking.type"].Browse(Ids);
		const auto Scope = System.WithCompany(System["res.company"].Browse({Company}));
		const std::vector<st_id> Due = Base::Search(System["stock.move"], DueMoves(Types).OrderBy("priority desc, date, id")).Ids();
		for (size_t From = 0; From < Due.size(); From += MovesInOneGo)
		{
			const auto Rest = TListView<const st_id>(Due).subspan(From);
			const auto InThisGo = Rest.first(std::min(MovesInOneGo, Rest.size()));
			const std::vector<st_id> Some(InThisGo.begin(), InThisGo.end());
			System.LockKey("stock.move by date " + std::to_string(Company));
			// Asked again now that the name is ours: another server, or a person, may have been here.
			const FRecordset Moves = Base::Search(System["stock.move"], (DueMoves(Types) && FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Some)}}).OrderBy("priority desc, date, id"));
			Cast<FStockMove>(Moves).ActionAssign();
			// Saved and let go of: the next ones' transfers and moves are kept before any quant (the order at the top of StockEngine.cpp).
			System.Commit();
		}
	}
}
