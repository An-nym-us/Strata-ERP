// Counts that begin by themselves or from a list: a draft for each warehouse whose places are due, made by a scheduled
// action, and "Request a Count" on stock somebody chose.
#include "StockCountParts.h"
#include "Strata/Base.h"
#include "stock/StockCount.h"
#include "stock/StockEngineParts.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;
using namespace StockCounting;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// The places whose turn it is and that no open cycle count has already, by company and warehouse (0: of no warehouse).
	// A place of no company is in no company's count.
	std::map<std::pair<st_id, st_id>, std::vector<st_id>> DuePlaces(const FEnv& System, FDateValue Today)
	{
		const FRecordset Counting = Base::Search(System["stock.count"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "cycle"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "posted"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}).Mapped("location_ids");
		std::map<std::pair<st_id, st_id>, std::vector<st_id>> Due;
		for (const FRecordset&& Place : Base::Search(System["stock.location"], FDomain{{.Field = "usage", .OperatorCode = ST_EQ, .Value = "internal"}, {.Field = "next_inventory_date", .OperatorCode = ST_LE, .Value = Today}, {.Field = "company_id", .OperatorCode = ST_NE, .Value = FValue()}}))
		{
			if (!Counting.Contains(Place.Id()))
			{
				Due[{IdIn(Place, "company_id"), IdIn(Place, "warehouse_id")}].push_back(Place.Id());
			}
		}
		return Due;
	}
} // namespace

// The system's work, for every company. Several servers may run it at once: the name kept for the warehouse and day has
// the second wait, and then find the first one's count.
void FStockCount::MakeCycleCounts_Implementation()
{
	const FDateValue Today = FDateValue::Today();
	const FEnv System = Env().Sudo();
	std::vector<std::pair<st_id, st_id>> Turns;
	for (const auto& [Whose, Places] : DuePlaces(System, Today))
	{
		Turns.push_back(Whose);
	}
	for (const auto& Whose : Turns)
	{
		const auto [Company, Warehouse] = Whose;
		System.LockKey("stock.count cycle " + std::to_string(Company) + " " + std::to_string(Warehouse) + " " + std::to_string(Today.Days));
		FDomain Made{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Warehouse)}, {.Field = "cycle_date", .OperatorCode = ST_EQ, .Value = Today}};
		const std::vector<st_id> Places = DuePlaces(System, Today)[Whose]; // as they are now that the name is ours
		if (Places.empty() || !Base::Search(System["stock.count"], Made.Limit(1)).IsEmpty())
		{
			continue; // today's is made; a place that came due since is in tomorrow's
		}
		const auto Scope = System.WithCompany(System["res.company"].Browse({Company}));
		Base::Create(System["stock.count"], System.Vals({{"company_id", FValue::Ref(Company)}, {"warehouse_id", LinkOrNone(Warehouse)}, {"kind", "cycle"}, {"location_ids", FValue::Ids(Places)}, {"cycle_date", Today}, {"user_id", FValue()}}));
	}
}

// How often a place is counted sets when next: that long after it was counted last, today when that is past or it never
// was. A date given together with it stays.
void FStockCountPlace::PlanNextCount_Implementation()
{
	const FDateValue Today = FDateValue::Today();
	for (const FRecordset& Place : *this)
	{
		const int64_t Days = Place.Get("cyclic_inventory_frequency").AsInt();
		const FValue Next = Place.Get("next_inventory_date");
		const FValue Last = Place.Get("last_inventory_date");
		const FValue Before = Place.Before("next_inventory_date");
		const bool bGiven = !Next.IsNull() && (Before.IsNull() || Before.AsDate() != Next.AsDate());
		if (bGiven || Place.Before("cyclic_inventory_frequency").AsInt() == Days)
		{
			continue;
		}
		if (Days <= 0)
		{
			Place.Set("next_inventory_date", FValue());
		}
		else
		{
			const FDateValue Turn = Last.IsNull() ? Today : Last.AsDate() + Days;
			Place.Set("next_inventory_date", FValue(Turn < Today ? Today : Turn));
		}
	}
}

std::string FStockCountQuant::RequestCount_Implementation()
{
	RequireSeen(*this);
	std::map<std::pair<st_id, st_id>, std::vector<st_id>> Asked; // the quants, by company and warehouse
	for (const FRecordset& Quant : *this)
	{
		const FRecordset Place = Quant.Related("location_id");
		const st_id Company = IdIn(Quant, "company_id");
		Asked[{(Company != 0) ? Company : Env().Company().Id(), IdIn(Place, "warehouse_id")}].push_back(Quant.Id());
	}
	std::string Names;
	Env().Atomic([&]
	{
		for (const auto& [Whose, Quants] : Asked)
		{
			const FOnHand Stock = OnHand(Env(), FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Quants)}});
			const FRecordset Places = Env()["stock.quant"].Browse(Quants).Mapped("location_id");
			// The user's own right to make a count, in a company they work in, is asked here.
			const FRecordset Count = Base::Create(Env()["stock.count"], Env().Vals({{"company_id", FValue::Ref(Whose.first)}, {"warehouse_id", LinkOrNone(Whose.second)}, {"kind", "spot"}, {"location_ids", FValue::Ids(Places)}}));
			Begin(Count, Stock);
			Names += (Names.empty() ? "" : ", ") + std::string(Count.Get("name").AsStr());
		}
	});
	return FLocText::Format(LOCTEXT("CountRequested", "Ready to be counted: {0}."), Names);
}

#undef LOCTEXT_NAMESPACE
