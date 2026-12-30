// Goods in packages taken as if they lay loose, while packages are switched off (StockLoose.h).
#include "StockLoose.h"
#include "StockLots.h"
#include "Strata/Base.h"
#include "stock/StockEngineParts.h"
#include "stock/StockPackageParts.h"

#include <algorithm>
#include <deque>
#include <map>
#include <set>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockEngine
{
	namespace
	{
		// One place to take goods from: a quant, loose or in a package.
		struct FSupply
		{
			FQuantKey Key;
			st_id Company = 0; // of the package; 0: none, or loose
			double Free = 0;   // what nobody else holds back
			double Left = 0;   // what is there at all, less what the step's other lines take
		};
		// What is taken for one line, by package.
		struct FShortLine
		{
			FRecordset Line{};
			FQuantKey Key{};
			double Missing = 0;
			std::map<st_id, double> Taken{};
		};

		// The lines that say more than they hold back at a place where stock is kept: only they can be short of it.
		FRecordset HoldingLess(const FRecordset& Lines)
		{
			return Lines.Sudo().Filtered([](const FRecordset& Line)
			{ return CountsStock(Line, "location_id") && Line.Get("quantity_held").AsFloat() < Line.Get("quantity_product_uom").AsFloat() - (QuantityStep / 2); });
		}
		// The stock of the lines' goods at their places, loose and in packages, the oldest first.
		FRecordset StockLike(const FRecordset& Lines)
		{
			std::set<FQuantKey> Goods;
			for (const FRecordset&& Line : Lines)
			{
				Goods.insert(AsShown(KeyOfLine(Line, false), false));
			}
			// access: the goods at places the lines' user was asked for (RequirePlacesSeen); no package is named to them
			const FDomain Among{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Lines.Mapped("product_id"))}, {.Field = "location_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Lines.Mapped("location_id"))}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}};
			return Base::Search(Lines.Env()["stock.quant"], FDomain(Among).OrderBy("in_date, id")).Filtered([&](const FRecordset& Quant)
			{ return Goods.contains(AsShown(KeyOfQuant(Quant), false)); });
		}
		// Keeps every quant the step takes from or puts into, with `Stock`, in one go: a second go would wait out of order.
		void KeepQuantsOf(const FRecordset& Doing, const FRecordset& Stock)
		{
			FQuantChanges Keys;
			for (const FRecordset&& Line : Doing.Sudo().Mapped("move_line_ids"))
			{
				for (const bool bDestination : {false, true})
				{
					if (CountsStock(Line, bDestination ? "location_dest_id" : "location_id"))
					{
						Keys[KeyOfLine(Line, bDestination)];
					}
				}
			}
			for (const FRecordset&& Quant : Stock)
			{
				Keys[KeyOfQuant(Quant)];
			}
			TakeQuantsInIdOrder(Doing.Env(), Keys);
		}

		std::vector<FSupply> SuppliesOf(const FRecordset& Stock, const FRecordset& Short, const FRecordset& Others)
		{
			const FQuantChanges Released = HeldBy(Short, 1);
			std::map<FQuantKey, double> Going;
			for (const FRecordset&& Line : Others.Sudo())
			{
				Going[KeyOfLine(Line, false)] += Line.Get("quantity_product_uom").AsFloat();
			}
			std::vector<FSupply> Supplies;
			for (const FRecordset&& Quant : Stock)
			{
				const FQuantKey Key = KeyOfQuant(Quant);
				const auto Own = Released.find(Key);
				const auto Gone = Going.find(Key);
				Supplies.push_back({.Key = Key, .Company = IdIn(Quant.Related("package_id"), "company_id"), .Free = FreeIn(Quant) + (Own == Released.end() ? 0.0 : Own->second.Reserved), .Left = Quant.Get("quantity").AsFloat() - (Gone == Going.end() ? 0.0 : Gone->second)});
			}
			// Loose goods before those in a package, each in the order given.
			std::ranges::stable_sort(Supplies, {}, [](const FSupply& One) noexcept
			{ return One.Key.Package != 0; });
			return Supplies;
		}

		// Whether a supply holds a line's goods and is not in another company's package.
		bool MayServe(const FSupply& From, const FShortLine& One, st_id Company) noexcept
		{
			return AsShown(From.Key, false) == AsShown(One.Key, false) && ((From.Company == 0) || From.Company == Company);
		}

		// Shares the supplies out: what nobody else holds back first, and of that each line's own first, so that no line takes
		// what another says it takes.
		void ShareOut(std::deque<FShortLine>& Lines, std::vector<FSupply>& Supplies)
		{
			const auto Take = [](FShortLine& One, FSupply& From, double Most)
			{
				const double Part = std::min(Most, One.Missing);
				if (Part >= QuantityStep / 2) // untested (>= as >): no part is exactly half a step
				{
					One.Taken[From.Key.Package] += Part;
					One.Missing -= Part;
					From.Free -= Part;
					From.Left -= Part;
				}
			};
			for (const bool bFree : {true, false})
			{
				for (const bool bOwn : {true, false})
				{
					for (FShortLine& One : Lines)
					{
						const st_id Company = IdIn(One.Line, "company_id");
						for (FSupply& From : Supplies)
						{
							if (MayServe(From, One, Company) && (From.Key == One.Key) == bOwn)
							{
								Take(One, From, bFree ? std::min(From.Free, From.Left) : From.Left);
							}
						}
					}
				}
			}
		}

		// Writes on the line what it takes from where it said, or the first of its parts, and makes a line for each other part.
		// Goods from elsewhere do not go along in the package the line was to move whole. Gives the new lines.
		FRecordset SplitByPackage(const FShortLine& One)
		{
			const FRecordset& Line = One.Line;
			std::map<st_id, double> Parts = One.Taken;
			if (One.Missing >= QuantityStep / 2 || Parts.empty())
			{
				Parts[One.Key.Package] += One.Missing; // not there: refused when the stock moves, or allowed below zero
			}
			FRecordset Made = Line.Browse(std::vector<st_id>{});
			if (Parts.size() == 1 && Parts.contains(One.Key.Package))
			{
				return Made;
			}
			const FValue Unit = FValue::Ref(IdIn(Line.Related("product_id"), "uom_id"));
			const FValue Picked = Line.Get("picked");
			const bool bAlong = (One.Key.Package != 0) && IdIn(Line, "result_package_id") == One.Key.Package;
			const FValue Into = Line.Get("result_package_id");
			const auto PartOf = [&](st_id Package, double Quantity)
			{ return Line.Env().Vals({{"package_id", LinkOrNone(Package)}, {"result_package_id", bAlong && Package != One.Key.Package ? FValue() : Into}, {"quantity", FValue(RoundTo(Quantity, QuantityStep))}, {"uom_id", Unit}, {"picked", Picked}, {"inspection_result", Line.Get("inspection_result")}}); };
			const auto First = Parts.contains(One.Key.Package) ? Parts.find(One.Key.Package) : Parts.begin();
			std::vector<FVals> Others;
			for (const auto& [Package, Quantity] : Parts)
			{
				if (Package != First->first)
				{
					Others.push_back(PartOf(Package, Quantity));
				}
			}
			Base::Write(Line, PartOf(First->first, First->second)); // lets go first of what the other parts are to hold
			for (const FVals& Other : Others)
			{
				Made = Made | Base::Copy(Line, Other);
			}
			return Made;
		}

		// review: the packages to keep are chosen before they are kept, as they come before the quants. Goods put into yet
		// another package in between are not found, and the step says that there is not enough; asked again, it finds them.
		// speed: all stock of the short lines' goods at their places is kept, however little is missing
		FRecordset TakeFromPackages(const FRecordset& Doing, const FRecordset& Lines, const FRecordset& Short, const FRecordset& Stock)
		{
			KeepQuantsOf(Doing, Stock);
			std::vector<FSupply> Supplies = SuppliesOf(Stock, Short, Lines.Sudo() - Short);
			std::deque<FShortLine> Asking;
			for (const FRecordset&& Line : Short)
			{
				FShortLine& One = Asking.emplace_back();
				One.Line = Line;
				One.Key = KeyOfLine(Line, false);
				One.Missing = Line.Get("quantity_product_uom").AsFloat();
			}
			ShareOut(Asking, Supplies);
			const FFollowingLater Later; // their moves are done next, and say then what they moved
			std::vector<st_id> All = Lines.Ids();
			for (const FShortLine& One : Asking)
			{
				// access: the lines were asked of the user by the validation; where their goods lie is said as the system
				const std::vector<st_id> Made = SplitByPackage(One).Ids();
				All.insert(All.end(), Made.begin(), Made.end());
			}
			return Lines.Browse(All);
		}
	} // namespace

	FRecordset SettlePackages(const FRecordset& Doing, const FRecordset& Lines)
	{
		FRecordset Settled = Lines;
		const FRecordset Named = PackagesOf(Doing.Mapped("move_line_ids"));
		if (UsesPackages(Doing.Env())) // the person sees the packages, and says what is taken out of them
		{
			LockPackageTrees(Named);
			return Settled;
		}
		const FRecordset Short = HoldingLess(Lines);
		const FRecordset Stock = StockLike(Short);
		const FRecordset Packages = Stock.Mapped("package_id");
		LockPackageTrees(Named | Packages);
		Settled = Packages.IsEmpty() ? Lines : TakeFromPackages(Doing, Lines, Short, Stock);
		OpenPackagesTakenInPart(Settled);
		return Settled;
	}

	// review: a count started by somebody else while the switch is being turned is not seen here
	void RequireNothingCounted(const FEnv& Where)
	{
		// access: the switch is one for every company, so a count of any of them keeps it as it is; none is named
		if (!Base::Search(Where.Sudo()["stock.count"], FDomain::In("state", {"in_progress", "to_approve"}).Limit(1)).IsEmpty())
		{
			throw FError(LOCTEXT("PackagesWhileCounting", "Packages cannot be switched on or off while stock is being counted: finish or cancel the open counts of every company first."));
		}
	}
} // namespace StockEngine

#undef LOCTEXT_NAMESPACE
