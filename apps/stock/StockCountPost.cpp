// What a count changes: how much of it differs and what that is worth, whether its counter may post it alone, and the
// adjustment moves that make stock what was counted.
#include "StockApproval.h"
#include "StockCompany.h"
#include "StockCountParts.h"
#include "StockDocumentParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockCount.h"
#include "stock/StockEngineParts.h"
#include "stock/StockMoves.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;
using namespace StockCounting;

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	FUnitValue UnitValueOf(const FRecordset& Product)
	{
		// access: only an administrator reads the value set for counts; whoever sees a difference sees what it is worth
		const FRecordset Own = Product.Sudo();
		const FValue Set = Own.Get("count_value");
		// 0 vouches for nothing: a form left empty may send it, and it would let any quantity through.
		if (!Set.IsNull() && Set.AsFloat() > 0)
		{
			return {.Value = Set.AsFloat(), .bVouchedFor = true};
		}
		return {.Value = Own.Get("list_price").AsFloat(), .bVouchedFor = false};
	}
} // namespace Stock

namespace
{
	FDomain Differing()
	{
		return Counted(true) && FDomain{{.Field = "stock_difference", .OperatorCode = ST_NE, .Value = 0.0}};
	}
	bool IsMissing(const FRecordset& Line)
	{
		return Line.Get("stock_difference").AsFloat() < 0;
	}

	// One adjustment for each line, picked and with its lot, package and owner: what is missing goes to the company's
	// loss place, what is too much comes from there. In the order of the lines.
	FRecordset MakeAdjustments(const FRecordset& Count, const FRecordset& Lines)
	{
		const FEnv System = Count.Env();
		const FValue Company = Count.Get("company_id");
		const FValue Losses = FValue::Ref(Stock::LossPlaceOf(Count.Related("company_id")).Id());
		std::vector<FVals> Moves;
		std::vector<FVals> MoveLines;
		for (const FRecordset&& Line : Lines)
		{
			const bool bMissing = IsMissing(Line);
			const FValue Place = Line.Get("location_id");
			const FValue Quantity = FValue(std::abs(Line.Get("stock_difference").AsFloat()));
			Moves.push_back(System.Vals({{"product_id", Line.Get("product_id")}, {"uom_id", FValue::Ref(Line.Related("product_id").Related("uom_id").Id())}, {"product_uom_qty", Quantity}, {"location_id", bMissing ? Place : Losses}, {"location_dest_id", bMissing ? Losses : Place}, {"company_id", Company}, {"date", FValue(Now())}, {"origin", Count.Get("name")}, {"reference", Count.Get("name")}, {"origin_model", "stock.count"}, {"origin_id", FValue(Count.Id())}}));
		}
		const FRecordset Made = System["stock.move"].CreateMany(Moves);
		for (uint32_t At = 0; At < Lines.Num(); ++At)
		{
			const FRecordset Line = Lines[At];
			const FRecordset Move = Made[At];
			MoveLines.push_back(System.Vals({{"move_id", FValue::Ref(Move.Id())}, {"company_id", Company}, {"product_id", Move.Get("product_id")}, {"uom_id", Move.Get("uom_id")}, {"quantity", Move.Get("product_uom_qty")}, {"location_id", Move.Get("location_id")}, {"location_dest_id", Move.Get("location_dest_id")}, {"lot_id", Line.Get("lot_id")}, {IsMissing(Line) ? "package_id" : "result_package_id", Line.Get("package_id")}, {"owner_id", Line.Get("owner_id")}, {"reference", Count.Get("name")}, {"picked", true}}));
		}
		System["stock.move.line"].CreateMany(MoveLines);
		return Made;
	}

	// How much each move holds back, of the open lines meeting the conditions.
	std::map<st_id, double> HoldsOf(const FEnv& System, const FDomain& Which)
	{
		std::map<st_id, double> Holds;
		for (const std::vector<FValue>& Row : System["stock.move.line"].ReadGroup(Which && Stock::OpenMoves() && FDomain{{.Field = "quantity_held", .OperatorCode = ST_GT, .Value = 0.0}}, {"move_id"}, {"quantity_held:sum"}))
		{
			Holds[Row.at(0).AsInt()] = Row.at(1).AsFloat();
		}
		return Holds;
	}

	// The orders that hold back less than before, as goods they counted on are missing: named to whoever posts, and those
	// of the count's company alone, as everyone who reads the count reads this.
	std::string OrdersLeftShort(const FRecordset& Count, const std::map<st_id, double>& Before)
	{
		std::vector<st_id> Moves;
		Moves.reserve(Before.size());
		for (const auto& [Move, Held] : Before)
		{
			Moves.push_back(Move);
		}
		const FEnv System = Count.Env().Sudo();
		const std::map<st_id, double> After = HoldsOf(System, FDomain{{.Field = "move_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Moves)}});
		std::set<std::string> Names;
		for (const FRecordset&& Move : System["stock.move"].Browse(Moves).Exists())
		{
			const auto Now = After.find(Move.Id());
			const FRecordset Transfer = Move.Related("picking_id");
			const bool bShort = (Now == After.end() ? 0.0 : Now->second) < Before.at(Move.Id()) - (QuantityStep / 2);
			if (bShort && !Transfer.IsEmpty() && IdIn(Transfer, "company_id") == IdIn(Count.Sudo(), "company_id"))
			{
				Names.insert(std::string(Base::DisplayName(Transfer)));
			}
		}
		std::string List;
		for (const std::string& Name : Names)
		{
			List += (List.empty() ? "" : ", ") + Name;
		}
		return List.empty() ? List : FLocText::Format(LOCTEXT("OrdersLeftShort", "What was missing had been set aside for {0}: look at them again."), List);
	}

	// What came of each line counted, for its history and the reports: all but the move and the value with three writes.
	void WriteOutcomes(const FRecordset& Count, const FRecordset& Differed, const FRecordset& Moves)
	{
		const FValue Moment = FValue(Now());
		const auto Outcomes = std::to_array<std::pair<const char*, FDomain>>({{"right", FDomain{{.Field = "stock_difference", .OperatorCode = ST_EQ, .Value = 0.0}}}, {"missing", FDomain{{.Field = "stock_difference", .OperatorCode = ST_LT, .Value = 0.0}}}, {"found", FDomain{{.Field = "stock_difference", .OperatorCode = ST_GT, .Value = 0.0}}}});
		for (const auto& [Outcome, Which] : Outcomes)
		{
			Base::Write(LinesOf(Count, Counted(true) && Which), Count.Env().Vals({{"outcome", Outcome}, {"date_posted", Moment}}));
		}
		for (uint32_t At = 0; At < Differed.Num(); ++At)
		{
			const FRecordset Line = Differed[At];
			Base::Write(Line, Count.Env().Vals({{"move_id", FValue::Ref(Moves[At].Id())}, {"unit_value", FValue(Stock::UnitValueOf(Line.Related("product_id")).Value)}}));
		}
	}

	// The places a whole count was made of are counted: when, and when next. One that still has lines nobody counted, and
	// those of a count of a few products, stay due.
	void WritePlacesCounted(const FRecordset& Count)
	{
		if (Count.Get("kind").AsStr() == "spot" || !Count.Related("product_ids").IsEmpty() || !Count.Related("categ_ids").IsEmpty())
		{
			return;
		}
		const FRecordset Missed = LinesOf(Count, Counted(false)).Mapped("location_id");
		const FDateValue Today = FDateValue::Today();
		std::map<int64_t, std::vector<st_id>> ByFrequency;
		for (const FRecordset&& Place : Base::Search(Count.Env()["stock.location"], PlacesOf(Count)) - Missed)
		{
			ByFrequency[Place.Get("cyclic_inventory_frequency").AsInt()].push_back(Place.Id());
		}
		for (const auto& [Days, Places] : ByFrequency)
		{
			// access: a place's dates follow its count, whoever may post it
			Base::Write(Count.Env()["stock.location"].Browse(Places), Count.Env().Vals({{"last_inventory_date", Today}, {"next_inventory_date", Days > 0 ? FValue(Today + Days) : FValue()}}));
		}
	}

	// The document's own numbers, and who posted it.
	void WritePosted(const FRecordset& Count, bool bApproved)
	{
		const FRecordset Own = Count.Sudo();
		const int64_t All = LinesOf(Count, Counted(true)).Num();
		const int64_t Differed = LinesOf(Count, Differing()).Num();
		const FDifferences Differences = DifferencesOf(Own)[Count.Id()];
		const FValue Person = FValue::Ref(Count.Env().Uid());
		Base::Write(Own, Own.Env().Vals({{"date_posted", FValue(Now())}, {"posted_by_id", Person}, {"approved_by_id", bApproved ? Person : FValue()}, {"value_lost", FValue(Differences.Missing)}, {"value_found", FValue(Differences.Found)}, {"accuracy", FValue(100.0 * static_cast<double>(All - Differed) / static_cast<double>(All))}}));
	}
} // namespace

namespace StockCounting
{
	std::map<st_id, FDifferences> DifferencesOf(const FRecordset& Counts, const FDomain& Which)
	{
		// access: the system's totals, given on only to those who may know stock (MayKnowStock), or weighed by the server
		const FEnv System = Counts.Env().Sudo();
		std::map<st_id, FDifferences> Found;
		for (const bool bMissing : {true, false})
		{
			const FDomain Theirs = Which && Counted(true) && FDomain{{.Field = "count_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Counts)}, {.Field = "stock_difference", .OperatorCode = bMissing ? ST_LT : ST_GT, .Value = 0.0}};
			for (const std::vector<FValue>& Row : System["stock.count.line"].ReadGroup(Theirs, {"count_id", "product_id"}, {"stock_difference:sum", "__count"}))
			{
				const FRecordset Product = Counts.Env()["product.product"].Browse({Row.at(1).AsInt()}).Seen(); // speed: a question for each product
				const Stock::FUnitValue Unit = Product.IsEmpty() ? Stock::FUnitValue() : Stock::UnitValueOf(Product);
				FDifferences& Differences = Found[Row.at(0).AsInt()];
				(bMissing ? Differences.Missing : Differences.Found) += std::abs(Row.at(2).AsFloat()) * Unit.Value;
				Differences.Lines += Row.at(3).AsInt();
				Differences.bVouchedFor = Differences.bVouchedFor && Unit.bVouchedFor;
			}
		}
		return Found;
	}

	// review: products without a value or hidden from the counter, gains against losses, and one large difference split over several counts
	bool MayPostAlone(const FRecordset& Count)
	{
		if (!StockApproval::IsSwitchedOn(Count.Sudo().Related("company_id")))
		{
			return true; // whatever it is worth, and whatever moved meanwhile: nobody else looks at it
		}
		if (!LinesOf(Count, FDomain{{.Field = "changed_while_counted", .OperatorCode = ST_EQ, .Value = true}}.Limit(1)).IsEmpty())
		{
			return false;
		}
		const FDifferences Differences = DifferencesOf(Count)[Count.Id()];
		if (Differences.Lines == 0)
		{
			return true;
		}
		const FEnv System = Count.Env().Sudo();
		const auto Scope = System.WithCompany(Count.Sudo().Related("company_id"));
		// access: the server weighs it; who counts is told that an administrator looks at the count, not the limit
		const double Limit = System.Setting("count_approval_value").AsFloat();
		return Limit > 0 && Differences.bVouchedFor && Differences.Missing + Differences.Found <= Limit;
	}

	std::string Post(const FRecordset& Count, bool bApproved)
	{
		// access: the user may change the count, and post it alone (MayPostAlone) or approve it (RequireAdministrator)
		const FRecordset Own = Count.Sudo();
		const auto Scope = Own.Env().WithCompany(Own.Related("company_id"));
		const FRecordset Differed = LinesOf(Count, Differing());
		const FRecordset Missing = Differed.Filtered(&IsMissing);
		const std::map<st_id, double> Holds = HoldsOf(Own.Env(), FAmong(Missing).At("location_id"));
		FRecordset Moves = Own.Env()["stock.move"].Browse(std::vector<st_id>{});
		if (!Differed.IsEmpty())
		{
			Moves = MakeAdjustments(Own, Differed);
			Cast<FStockMove>(Moves).ActionDone(false);
		}
		WriteOutcomes(Own, Differed, Moves);
		WritePosted(Count, bApproved);
		WritePlacesCounted(Own);
		SetState(Count, "posted");
		HideOrShowStock(Count);
		std::string Short = OrdersLeftShort(Count, Holds);
		if (!Short.empty())
		{
			PostNote(Own, Short);
		}
		return Short;
	}
} // namespace StockCounting

#undef LOCTEXT_NAMESPACE
