// The order stock goes out in: whose stock comes first, and the removal strategy of a move's product and place.
#include "StockEngineParts.h"
#include "StockLots.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

namespace StockEngine
{
	namespace
	{
		// The method of the strategy the record names, or nothing.
		std::string MethodNamedBy(const FRecordset& One)
		{
			const FRecordset Strategy = One.Related("removal_strategy_id");
			return Strategy.IsEmpty() ? std::string() : std::string(Strategy.Get("method").AsStr());
		}
	} // namespace

	// As Odoo's _get_removal_strategy: the one of the product's own category (not of those above it), else of the
	// place taken from or the nearest above it that has one, else first in, first out. Read as the system: the same
	// order for everyone, whoever may read the places above.
	std::string RemovalMethodFor(const FRecordset& Move)
	{
		const FRecordset System = Move.Sudo();
		std::string Method = MethodNamedBy(System.Related("product_id").Related("categ_id"));
		for (FRecordset Place = System.Related("location_id"); Method.empty() && !Place.IsEmpty(); Place = Place.Related("location_id"))
		{
			Method = MethodNamedBy(Place);
		}
		return Method.empty() ? "fifo" : Method;
	}
	// The database's order for a method; quants without a removal date come after those with one.
	std::string_view StoredOrderOf(const std::string& Method) noexcept
	{
		if (Method == "lifo")
		{
			return "in_date desc, id desc";
		}
		return Method == "fefo" ? "removal_date, in_date, id" : "in_date, id";
	}

	namespace
	{

		// What each package has free of what may be taken, the fullest first; packages alike by id.
		std::vector<std::pair<double, st_id>> FullestPackages(const std::vector<FRecordset>& Quants)
		{
			std::map<st_id, double> FreeOf;
			for (const FRecordset& Quant : Quants)
			{
				if (const st_id Package = IdIn(Quant, "package_id"))
				{
					FreeOf[Package] += std::max(FreeIn(Quant), 0.0);
				}
			}
			std::vector<std::pair<double, st_id>> Fullest;
			Fullest.reserve(FreeOf.size());
			for (const auto& [Package, Free] : FreeOf)
			{
				Fullest.emplace_back(-Free, Package);
			}
			std::ranges::stable_sort(Fullest);
			for (auto& Each : Fullest)
			{
				Each.first = -Each.first;
			}
			return Fullest;
		}
		// The place of each package in the order: the fullest first until they hold enough, which opens the fewest; the last
		// of those is changed for the one that holds the least beyond what is still needed. The rest follow, the fullest
		// first, for when somebody else keeps one of these. Loose stock (package 0) stands before a package that would be opened
		// for a part of it, when there is enough of it for that part; else it comes last.
		// review: Odoo searches every mix of packages and counts a loose piece as a package, so it may find one that comes out even
		std::map<st_id, size_t> PackagesToOpen(const std::vector<FRecordset>& Quants, double Wanted)
		{
			std::vector<std::pair<double, st_id>> Packages = FullestPackages(Quants);
			double FreeUnpacked = 0;
			for (const FRecordset& Quant : Quants)
			{
				FreeUnpacked += IdIn(Quant, "package_id") == 0 ? std::max(FreeIn(Quant), 0.0) : 0;
			}
			double Needed = Wanted;
			for (size_t Index = 0; Index < Packages.size() && Needed >= QuantityStep / 2; ++Index)
			{
				if (Packages.at(Index).first >= Needed - (QuantityStep / 2))
				{
					size_t Least = Index;
					while (Least + 1 < Packages.size() && Packages.at(Least + 1).first >= Needed - (QuantityStep / 2))
					{
						++Least;
					}
					const auto First = std::next(Packages.begin(), NumberAs<std::ptrdiff_t>(Index));
					const auto Chosen = std::next(Packages.begin(), NumberAs<std::ptrdiff_t>(Least));
					if (Chosen->first >= Needed + (QuantityStep / 2) && FreeUnpacked >= Needed - (QuantityStep / 2))
					{
						Packages.emplace(First, Needed, st_id{0});
						break;
					}
					std::rotate(First, Chosen, std::next(Chosen));
				}
				Needed -= Packages.at(Index).first;
			}
			std::map<st_id, size_t> PlaceOf;
			for (const auto& [Free, Package] : Packages)
			{
				PlaceOf.emplace(Package, PlaceOf.size());
			}
			PlaceOf.emplace(0, PlaceOf.size()); // where it has no place yet
			return PlaceOf;
		}
	} // namespace

	// The database gives them by date and id; what it does not keep beside a quant (the name of its place, how full its
	// package is) and whose stock goes first is sorted here, equals staying in the order they came.
	std::vector<FRecordset> InRemovalOrder(const FRecordset& Move, const FDomain& Which, double Wanted)
	{
		const std::string Method = RemovalMethodFor(Move);
		std::vector<FRecordset> Quants;
		for (const FRecordset&& Quant : Base::Search(Move.Env().Sudo()["stock.quant"], FDomain(Which).OrderBy(StoredOrderOf(Method))))
		{
			Quants.push_back(Quant);
		}
		return InRemovalOrder(Method, Quants, Wanted);
	}
	std::vector<FRecordset> InRemovalOrder(const std::string& Method, const std::vector<FRecordset>& Quants, double Wanted)
	{
		const std::map<st_id, size_t> PackageOrder = Method == "least_packages" ? PackagesToOpen(Quants, Wanted) : std::map<st_id, size_t>{};
		const auto KeyOf = [&](const FRecordset& Quant)
		{
			const auto Package = PackageOrder.find(IdIn(Quant, "package_id"));
			const bool bClosest = Method == "closest";
			// As Odoo's "closest": by the places' full names.
			return std::make_tuple(IdIn(Quant, "owner_id") != 0, IdIn(Quant, "lot_id") == 0, Package == PackageOrder.end() ? PackageOrder.size() : Package->second,
			                       bClosest ? std::string(Quant.Related("location_id").Get("complete_name").AsStr()) : std::string(), bClosest ? IdIn(Quant, "location_id") : 0);
		};
		std::vector<std::pair<decltype(KeyOf(FRecordset())), size_t>> Keyed;
		Keyed.reserve(Quants.size());
		for (size_t Index = 0; Index < Quants.size(); ++Index)
		{
			Keyed.emplace_back(KeyOf(Quants.at(Index)), Index);
		}
		std::ranges::stable_sort(Keyed);
		std::vector<FRecordset> Ordered;
		Ordered.reserve(Keyed.size());
		for (const auto& [Key, Index] : Keyed)
		{
			Ordered.push_back(Quants.at(Index));
		}
		return Ordered;
	}

	void OfferRemovalStrategies(const FEnv& Where)
	{
		// access: the strategies are the app's own, and follow the switches of the whole system
		const FEnv System = Where.Sudo();
		for (const auto& Offered : {std::pair<std::string_view, std::string_view>("fefo", "group_stock_production_lot"), {"least_packages", "group_tracking_lot"}})
		{
			const bool bOn = System.Setting(Offered.second).AsBool();
			const FRecordset Unlike = Base::Search(System["product.removal"], FDomain{{.Field = "method", .OperatorCode = ST_EQ, .Value = FValue(Offered.first)}, {.Field = "active", .OperatorCode = ST_EQ, .Value = !bOn}}.WithArchived());
			Base::Write(Unlike, System.Vals({{"active", bOn}}));
		}
	}
} // namespace StockEngine

FRecordset FProductRemoval::OfferOnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FRecordset Made = Super(Vals);
	StockEngine::OfferRemovalStrategies(Env());
	return Made;
}
