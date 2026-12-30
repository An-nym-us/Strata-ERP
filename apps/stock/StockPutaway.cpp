// Which shelf goods go to: the putaway rules of the place they arrive at, and the room there is on each shelf.
//
// Goods on their way to a shelf count as if they lay there. A shelf with a limit is chosen first by what is read, then its
// name is kept to the end of the transaction and what lies there is read again: of two people who choose it at once, the
// second counts what the first is bringing. The names are kept last, after the quants (the order at the top of
// StockEngine.cpp).
// access: rules, categories and what lies on a shelf are read as the system: the company's configuration, whoever moves
// the goods. The lines are the user's (RequirePlacesSeen, asked by the step), and only places of the move's company or of
// every company are chosen (ShelvesOf).
#include "StockPutaway.h"
#include "StockEngineParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockEngine
{
	namespace
	{
		// Goods that go to one shelf together: a line, or all lines of one package.
		struct FGoods
		{
			std::vector<st_id> Lines{};
			std::map<st_id, double> Quantities{}; // by product, in its own unit
			st_id Package = 0, PackageType = 0;   // the outermost package, when they are in one
			st_id Company = 0, Arrive = 0;        // where the move ends
		};
		// What lies on a shelf or is on its way there.
		struct FShelfContent
		{
			std::map<st_id, double> Quantities{};        // by product
			std::map<st_id, std::set<st_id>> Packages{}; // the outermost ones, by type
		};
		using FGroupedRows = std::vector<std::vector<FValue>>;

		FRecordset OutermostOf(const FRecordset& Package)
		{
			FRecordset Outer = Package;
			for (FRecordset Above = Package; !Above.IsEmpty(); Above = Above.Related("parent_package_id"))
			{
				Outer = Above;
			}
			return Outer;
		}

		// Chooses shelves for the goods of one step, as the system.
		class FShelfChooser
		{
		public:
			// `Waiting` are the lines whose shelf is still to be chosen: they count nowhere yet.
			FShelfChooser(const FEnv& InSystem, const std::vector<st_id>& InWaiting)
				: System(InSystem), Waiting(InWaiting)
			{
			}
			FShelfChooser(const FShelfChooser&) = delete;
			FShelfChooser& operator=(const FShelfChooser&) = delete;
			FShelfChooser(FShelfChooser&&) = delete;
			FShelfChooser& operator=(FShelfChooser&&) = delete;
			~FShelfChooser() = default;
			// The shelf for the goods, or none when no rule leads to one with room.
			st_id Choose(const FGoods& Goods);

		private:
			const FEnv System;
			const std::vector<st_id> Waiting;
			std::map<st_id, FShelfContent> Contents{}; // by shelf, as last read, with what this step put there
			std::set<st_id> Kept{};                    // the shelves with a limit this step chose or tried
			std::map<st_id, FRecordset> RulesOfPlace{};

			[[nodiscard]] int FitOf(const FRecordset& Rule, const FGoods& Goods) const;
			[[nodiscard]] int CategoryFit(st_id Wanted, const FGoods& Goods) const;
			std::vector<FRecordset> RulesFor(const FGoods& Goods);
			[[nodiscard]] st_id LastUsedUnder(const FRecordset& Rule, const FGoods& Goods, const FDomain& Under) const;
			std::vector<st_id> ShelvesOf(const FRecordset& Rule, const FGoods& Goods);
			void ReadContents(const std::vector<st_id>& Shelves);
			void AddQuantities(const FGroupedRows& Rows);
			void AddPackages(const FGroupedRows& Rows);
			[[nodiscard]] FRecordset CategoryOf(st_id Shelf) const;
			[[nodiscard]] double WeightOf(const std::map<st_id, double>& Quantities) const;
			bool HoldsSome(st_id Shelf, const FGoods& Goods);
			bool HasRoom(st_id Shelf, const FGoods& Goods);
			[[nodiscard]] static bool FitsCapacities(const FRecordset& Category, const FShelfContent& There, const FGoods& Goods);
			bool MayLieThere(st_id Shelf, const FGoods& Goods);
		};

		// 2 when the goods are all of the category, 1 when it is above theirs, -1 when they are of others or of several.
		int FShelfChooser::CategoryFit(st_id Wanted, const FGoods& Goods) const
		{
			std::set<st_id> Categories;
			for (const auto& [Product, Quantity] : Goods.Quantities)
			{
				Categories.insert(IdIn(System["product.product"].Browse({Product}), "categ_id"));
			}
			if (Categories.size() != 1)
			{
				return -1;
			}
			if (*Categories.begin() == Wanted)
			{
				return 2;
			}
			for (FRecordset Above = System["product.category"].Browse({*Categories.begin()}); !Above.IsEmpty(); Above = Above.Related("parent_id"))
			{
				if (Above.Id() == Wanted)
				{
					return 1;
				}
			}
			return -1;
		}
		// How particular a rule is about the goods, more for each that counts more; -1 when it is not about them.
		// As Odoo: package type before product, product before category, the category itself before one above it.
		int FShelfChooser::FitOf(const FRecordset& Rule, const FGoods& Goods) const
		{
			const FRecordset Types = Rule.Related("package_type_ids");
			const st_id Product = IdIn(Rule, "product_id");
			const st_id Category = IdIn(Rule, "category_id");
			const bool bOtherType = !Types.IsEmpty() && ((Goods.PackageType == 0) || !Types.Contains(Goods.PackageType));
			if (bOtherType || ((Product != 0) && !Goods.Quantities.contains(Product)))
			{
				return -1;
			}
			const int OfCategory = (Category != 0) ? CategoryFit(Category, Goods) : 0;
			return OfCategory < 0 ? -1 : (Types.IsEmpty() ? 0 : 8) + ((Product != 0) ? 4 : 0) + OfCategory;
		}
		// The rules of the place the goods arrive at that are about them, the most particular first, then by their order.
		std::vector<FRecordset> FShelfChooser::RulesFor(const FGoods& Goods)
		{
			const auto [Found, bNew] = RulesOfPlace.try_emplace(Goods.Arrive, System["stock.putaway.rule"]);
			if (bNew)
			{
				Found->second = Base::Search(System["stock.putaway.rule"], FDomain{{.Field = "location_in_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Goods.Arrive)}});
			}
			std::vector<std::pair<int, FRecordset>> Fitting;
			for (const FRecordset&& Rule : Found->second)
			{
				const st_id Company = IdIn(Rule, "company_id");
				const int Fit = (Company == 0) || Company == Goods.Company ? FitOf(Rule, Goods) : -1;
				if (Fit >= 0)
				{
					Fitting.emplace_back(Fit, Rule);
				}
			}
			std::ranges::stable_sort(Fitting, [](const auto& Left, const auto& Right) noexcept
			{ return Left.first > Right.first; });
			std::vector<FRecordset> Rules;
			Rules.reserve(Fitting.size());
			for (const auto& [Fit, Rule] : Fitting)
			{
				Rules.push_back(Rule);
			}
			return Rules;
		}

		// Where one of the products was put last under the rule's place, by a move that is done; before the first, the
		// rule's place itself.
		st_id FShelfChooser::LastUsedUnder(const FRecordset& Rule, const FGoods& Goods, const FDomain& Under) const
		{
			std::vector<st_id> Products;
			Products.reserve(Goods.Quantities.size());
			for (const auto& [Product, Quantity] : Goods.Quantities)
			{
				Products.push_back(Product);
			}
			FDomain Done{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}, {.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Products)}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Goods.Company)}, {.Field = "location_dest_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Base::Search(System["stock.location"], Under))}};
			if (const FRecordset Types = Rule.Related("package_type_ids"); !Types.IsEmpty())
			{
				Done = Done && FDomain{{.Field = "result_package_id.package_type_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Types)}};
			}
			const FRecordset Last = Base::Search(System["stock.move.line"], Done.OrderBy("date desc, id desc").Limit(1));
			return Last.IsEmpty() ? IdIn(Rule, "location_out_id") : IdIn(Last, "location_dest_id");
		}
		// The shelves a rule leads to, in the order they are tried. Only places in use that keep stock, under the place
		// the goods arrive at, of their company or of every company, however the tree changed since the rule was written.
		std::vector<st_id> FShelfChooser::ShelvesOf(const FRecordset& Rule, const FGoods& Goods)
		{
			const FDomain Under = FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Goods.Arrive)}, {.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = Rule.Get("location_out_id")}, {.Field = "usage", .OperatorCode = ST_EQ, .Value = "internal"}} && (FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Goods.Company)}});
			const std::string_view Which = Rule.Get("sublocation").AsStr();
			std::vector<st_id> Shelves;
			if (Which != "closest_location")
			{
				const st_id Named = Which == "last_used" ? LastUsedUnder(Rule, Goods, Under) : IdIn(Rule, "location_out_id");
				Shelves = Base::Search(System["stock.location"], Under && FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Named)}}).Ids();
				return Shelves;
			}
			Shelves = Base::Search(System["stock.location"], (Under && FDomain{{.Field = "storage_category_id", .OperatorCode = ST_EQ, .Value = Rule.Get("storage_category_id")}}).OrderBy("complete_name, id")).Ids();
			ReadContents(Shelves);
			std::ranges::stable_sort(Shelves, {}, [&](st_id Shelf) // those that hold some first
			{ return !HoldsSome(Shelf, Goods); });
			return Shelves;
		}

		// Reads what lies on the shelves not read yet and what is on its way there. First what is on its way, then what lies
		// there: goods that arrive between the two are counted twice, never not at all.
		// speed: a query for all shelves of a rule, once in a step; page by page if a warehouse has tens of thousands of one kind
		void FShelfChooser::ReadContents(const std::vector<st_id>& Shelves)
		{
			std::vector<st_id> Unread;
			for (const st_id Shelf : Shelves)
			{
				if (Contents.try_emplace(Shelf).second)
				{
					Unread.push_back(Shelf);
				}
			}
			if (Unread.empty())
			{
				return;
			}
			const FRecordset Lines = System["stock.move.line"];
			const FRecordset Quants = System["stock.quant"];
			const FDomain Coming = FDomain{{.Field = "location_dest_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Unread)}, {.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(Waiting)}} && Stock::OpenMoves();
			AddQuantities(Lines.ReadGroup(Coming, {"location_dest_id", "product_id"}, {"quantity_product_uom:sum"}));
			AddPackages(Lines.ReadGroup(Coming && FDomain{{.Field = "result_package_id", .OperatorCode = ST_NE, .Value = FValue()}}, {"location_dest_id", "result_package_id"}, {"__count"}));
			const FDomain Lying{{.Field = "location_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Unread)}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}};
			AddQuantities(Quants.ReadGroup(Lying, {"location_id", "product_id"}, {"quantity:sum"}));
			AddPackages(Quants.ReadGroup(Lying && FDomain{{.Field = "package_id", .OperatorCode = ST_NE, .Value = FValue()}}, {"location_id", "package_id"}, {"__count"}));
		}
		void FShelfChooser::AddQuantities(const FGroupedRows& Rows)
		{
			for (const std::vector<FValue>& Row : Rows)
			{
				if (Row.at(2).AsFloat() >= QuantityStep / 2) // a line of nothing brings nothing
				{
					Contents[Row.at(0).AsInt()].Quantities[Row.at(1).AsInt()] += Row.at(2).AsFloat();
				}
			}
		}
		void FShelfChooser::AddPackages(const FGroupedRows& Rows)
		{
			for (const std::vector<FValue>& Row : Rows)
			{
				const FRecordset Outer = OutermostOf(System["stock.package"].Browse({Row.at(1).AsInt()}));
				Contents[Row.at(0).AsInt()].Packages[IdIn(Outer, "package_type_id")].insert(Outer.Id());
			}
		}

		FRecordset FShelfChooser::CategoryOf(st_id Shelf) const
		{
			return System["stock.location"].Browse({Shelf}).Related("storage_category_id");
		}
		double FShelfChooser::WeightOf(const std::map<st_id, double>& Quantities) const
		{
			double Weight = 0;
			for (const auto& [Product, Quantity] : Quantities)
			{
				Weight += Quantity * System["product.product"].Browse({Product}).Get("weight").AsFloat();
			}
			return Weight;
		}
		// Whether the shelf has some of the same already: a package of the type, or one of the products.
		bool FShelfChooser::HoldsSome(st_id Shelf, const FGoods& Goods)
		{
			const FShelfContent& There = Contents[Shelf];
			if (Goods.PackageType != 0)
			{
				return There.Packages.contains(Goods.PackageType);
			}
			return std::ranges::any_of(Goods.Quantities, [&](const auto& One)
			{ return There.Quantities.contains(One.first); });
		}
		// Whether the number of packages of the goods' type, or else the quantity of each product, stays within what the
		// category allows. What it does not name has no limit.
		bool FShelfChooser::FitsCapacities(const FRecordset& Category, const FShelfContent& There, const FGoods& Goods)
		{
			for (const FRecordset&& Capacity : Category.Related("capacity_ids"))
			{
				const double Most = Capacity.Get("quantity").AsFloat();
				const st_id Product = IdIn(Capacity, "product_id");
				const st_id Type = IdIn(Capacity, "package_type_id");
				double After = 0; // of what this capacity is about, once the goods are there
				if (Goods.PackageType != 0)
				{
					const auto Found = There.Packages.find(Type);
					if (Type == Goods.PackageType)
					{
						After = Found == There.Packages.end() ? 1 : static_cast<double>(Found->second.size()) + 1;
					}
				}
				else if (const auto Brought = Goods.Quantities.find(Product); Brought != Goods.Quantities.end())
				{
					const auto Lies = There.Quantities.find(Product);
					After = Brought->second + (Lies == There.Quantities.end() ? 0 : Lies->second);
				}
				if (After > Most + (QuantityStep / 2))
				{
					return false;
				}
			}
			return true;
		}
		// Whether the goods may be put beside what is there: by what may lie together, by weight, and by capacity.
		// review: a package's own weight is not counted, as in Odoo; a greatest weight of zero, which lets nothing in there,
		// is no limit here, as for package types
		bool FShelfChooser::HasRoom(st_id Shelf, const FGoods& Goods)
		{
			const FRecordset Category = CategoryOf(Shelf);
			if (Category.IsEmpty())
			{
				return true;
			}
			ReadContents({Shelf});
			const FShelfContent& There = Contents[Shelf];
			const std::string_view Mixing = Category.Get("allow_new_product").AsStr();
			const bool bOthers = Goods.Quantities.size() > 1 || std::ranges::any_of(There.Quantities, [&](const auto& One)
			{ return !Goods.Quantities.contains(One.first); });
			if ((Mixing == "empty" && !There.Quantities.empty()) || (Mixing == "same" && bOthers))
			{
				return false;
			}
			const double Bears = Category.Get("max_weight").AsFloat();
			const bool bTooHeavy = !IsAboutZero(Bears) && WeightOf(There.Quantities) + WeightOf(Goods.Quantities) > Bears + (QuantityStep / 2);
			return !bTooHeavy && FitsCapacities(Category, There, Goods);
		}
		// Whether there is room, asked again once the shelf is kept: somebody may have chosen it since it was read.
		// review: shelves are kept as they are chosen, not in id order: of two who choose several at once and wait for each
		// other, PostgreSQL refuses one, whose request is run again
		bool FShelfChooser::MayLieThere(st_id Shelf, const FGoods& Goods)
		{
			if (!HasRoom(Shelf, Goods))
			{
				return false;
			}
			if (CategoryOf(Shelf).IsEmpty() || !Kept.insert(Shelf).second) // nobody else chooses one kept already
			{
				return true;
			}
			System.LockKey("stock.location room:" + std::to_string(Shelf));
			Contents.erase(Shelf);
			return HasRoom(Shelf, Goods);
		}

		st_id FShelfChooser::Choose(const FGoods& Goods)
		{
			for (const FRecordset& Rule : RulesFor(Goods))
			{
				for (const st_id Shelf : ShelvesOf(Rule, Goods))
				{
					if (!MayLieThere(Shelf, Goods))
					{
						continue;
					}
					FShelfContent& There = Contents[Shelf]; // for the goods chosen for after these
					for (const auto& [Product, Quantity] : Goods.Quantities)
					{
						There.Quantities[Product] += Quantity;
					}
					if (Goods.Package != 0)
					{
						There.Packages[Goods.PackageType].insert(Goods.Package);
					}
					return Shelf;
				}
			}
			return 0;
		}

		// The lines still to be put away, those of one package together: open, holding something, not picked, and still at
		// the place a line of their move starts with.
		std::deque<FGoods> GoodsOf(const FRecordset& Moves)
		{
			std::deque<FGoods> All;
			std::map<std::pair<st_id, st_id>, size_t> OfPackage; // by package and where its move ends
			for (const FRecordset&& Move : Moves)
			{
				const st_id Arrive = IdIn(Move, "location_dest_id");
				const st_id Starts = PlaceToPutInto(Move).AsInt();
				for (const FRecordset&& Line : Move.Sudo().Related("move_line_ids"))
				{
					if (IdIn(Line, "location_dest_id") != Starts || Line.Get("picked").AsBool() || IsAboutZero(Line.Get("quantity").AsFloat()))
					{
						continue;
					}
					const FRecordset Package = OutermostOf(Line.Related("result_package_id"));
					const st_id Together = Package.IsEmpty() ? -Line.Id() : Package.Id(); // a line in no package goes on its own
					const auto [Found, bNew] = OfPackage.try_emplace({Together, Arrive}, All.size());
					if (bNew)
					{
						FGoods& New = All.emplace_back();
						New.Package = Package.Id();
						New.PackageType = Package.IsEmpty() ? 0 : IdIn(Package, "package_type_id");
						New.Company = IdIn(Move, "company_id");
						New.Arrive = Arrive;
					}
					FGoods& Goods = All.at(Found->second);
					Goods.Lines.push_back(Line.Id());
					Goods.Quantities[IdIn(Line, "product_id")] += Line.Get("quantity_product_uom").AsFloat();
				}
			}
			return All;
		}
		// Where other open lines already take the package: the rest of it goes there too, room or not. Zero when none does.
		st_id ShelfOfPackage(const FEnv& System, const FGoods& Goods)
		{
			if (Goods.Package == 0)
			{
				return 0;
			}
			FDomain Others = FDomain{{.Field = "result_package_id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Goods.Package)}, {.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(Goods.Lines)}} && Stock::OpenMoves();
			const FRecordset Other = Base::Search(System["stock.move.line"], Others.Limit(1));
			return Other.IsEmpty() ? 0 : IdIn(Other, "location_dest_id");
		}
	} // namespace

	FValue PlaceToPutInto(const FRecordset& Move)
	{
		const FRecordset To = Move.Related("location_dest_id");
		if (To.Get("usage").AsStr() != "view")
		{
			return FValue::Ref(To.Id());
		}
		const FRecordset Under = Base::Search(Move.Env()["stock.location"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(To.Id())}, {.Field = "usage", .OperatorCode = ST_EQ, .Value = "internal"}}.Limit(1));
		return FValue::Ref(Under.IsEmpty() ? To.Id() : Under.Id());
	}

	void PutLinesAway(const FRecordset& Moves)
	{
		const FEnv System = Moves.Env().Sudo();
		// Most places have no rules: nothing is read of their lines then.
		const FRecordset WithRules = Base::Search(System["stock.putaway.rule"], FDomain{{.Field = "location_in_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Moves.Sudo().Mapped("location_dest_id"))}}).Mapped("location_in_id");
		if (WithRules.IsEmpty())
		{
			return;
		}
		const std::deque<FGoods> All = GoodsOf(Moves.Filtered([&](const FRecordset& Move)
		{ return WithRules.Contains(IdIn(Move, "location_dest_id")); }));
		std::vector<st_id> Waiting;
		for (const FGoods& Goods : All)
		{
			Waiting.insert(Waiting.end(), Goods.Lines.begin(), Goods.Lines.end());
		}
		FShelfChooser Chooser(System, Waiting);
		std::map<st_id, std::vector<st_id>> LinesTo; // by shelf
		for (const FGoods& Goods : All)
		{
			const st_id Taken = ShelfOfPackage(System, Goods);
			const st_id Shelf = (Taken != 0) ? Taken : Chooser.Choose(Goods);
			if (Shelf != 0)
			{
				LinesTo[Shelf].insert(LinesTo[Shelf].end(), Goods.Lines.begin(), Goods.Lines.end());
			}
		}
		for (const auto& [Shelf, Lines] : LinesTo)
		{
			Base::Write(Moves.Env()["stock.move.line"].Browse(Lines), Moves.Env().Vals({{"location_dest_id", FValue::Ref(Shelf)}}));
		}
	}
} // namespace StockEngine

// ---- what rules, categories and capacities are given ----

namespace
{
	using FLinks = std::pair<std::string_view, std::string_view>;
	constexpr auto CategoryLinks = std::to_array<FLinks>({{"company_id", "res.company"}, {"capacity_ids", "stock.storage.category.capacity"}});
	constexpr auto CapacityLinks = std::to_array<FLinks>({{"storage_category_id", "stock.storage.category"}, {"product_id", "product.product"}, {"package_type_id", "stock.package.type"}});
	constexpr auto PutawayLinks = std::to_array<FLinks>({{"location_in_id", "stock.location"}, {"location_out_id", "stock.location"}, {"product_id", "product.product"}, {"category_id", "product.category"}, {"package_type_ids", "stock.package.type"}, {"storage_category_id", "stock.storage.category"}, {"company_id", "res.company"}});
	constexpr auto PlaceCategoryLinks = std::to_array<FLinks>({{"storage_category_id", "stock.storage.category"}, {"putaway_rule_ids", "stock.putaway.rule"}});

	// Whether a record of `Company` (none: of every company) may name one of `Other`: one of every company is anybody's.
	constexpr bool MayName(st_id Company, st_id Other) noexcept
	{
		return Other == 0 || Other == Company;
	}
} // namespace

FRecordset FStockStorageCategory::AskLinksOnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, CategoryLinks);
	return Super(Vals);
}
bool FStockStorageCategory::AskLinksOnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, CategoryLinks);
	bool bDone = false;
	Env().Atomic([&] // a refusal after the write takes it back
	{
		bDone = Super(Vals);
		const st_id Company = Vals.Has("company_id") ? Vals.Get("company_id").AsInt() : 0;
		for (const char* Model : {"stock.location", "stock.putaway.rule"})
		{
			FDomain Others = FDomain{{.Field = "storage_category_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}} && (FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_NE, .Value = FValue::Ref(Company)}});
			if (Company && !Base::Search(Env().Sudo()[Model], Others.WithArchived().Limit(1)).IsEmpty())
			{
				throw FError(LOCTEXT("CategoryUsedElsewhere", "This storage category is used outside that company: leave it to every company, or make another one."));
			}
		}
	});
	return bDone;
}
FRecordset FStockStorageCapacity::AskLinksOnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, CapacityLinks);
	return Super(Vals);
}
bool FStockStorageCapacity::AskLinksOnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, CapacityLinks);
	return Super(Vals);
}
FRecordset FStockPutawayRule::AskLinksOnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, PutawayLinks);
	return Super(Vals);
}
bool FStockPutawayRule::AskLinksOnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, PutawayLinks);
	return Super(Vals);
}

// The places are ones the user sees (PutawayLinks): the words name none of them.
void FStockPutawayRule::CheckPlaces_Implementation()
{
	const FEnv System = Env().Sudo();
	for (const FRecordset&& Rule : Sudo())
	{
		FDomain Under{{.Field = "id", .OperatorCode = ST_EQ, .Value = Rule.Get("location_out_id")}, {.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = Rule.Get("location_in_id")}};
		if (Base::Search(System["stock.location"], Under.WithArchived()).IsEmpty())
		{
			throw FError(LOCTEXT("PutawayOutside", "Goods are stored under the place they arrive in: choose that place or one in it."));
		}
		for (const std::string_view Field : {"location_in_id", "location_out_id", "storage_category_id"})
		{
			if (!MayName(StockEngine::IdIn(Rule, "company_id"), StockEngine::IdIn(Rule.Related(Field), "company_id")))
			{
				throw FError(LOCTEXT("PutawayCompany", "The places and the storage category of a putaway rule are of its own company, or of every company."));
			}
		}
	}
}

void FPutawayLocation::CheckStorageCategory_Implementation()
{
	for (const FRecordset&& Place : Sudo())
	{
		if (!MayName(StockEngine::IdIn(Place, "company_id"), StockEngine::IdIn(Place.Related("storage_category_id"), "company_id")))
		{
			throw FError(LOCTEXT("StorageCategoryCompany", "The storage category of a place is of the place's company, or of every company."));
		}
	}
}
FRecordset FPutawayLocation::AskCategoryOnCreate_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::TakeStartingLinks(*this, Vals, PlaceCategoryLinks);
	return Super(Vals);
}
bool FPutawayLocation::AskCategoryOnWrite_Implementation(FSuper Super, FVals Vals)
{
	StockEngine::RequireGivenSeen(Env(), Vals, PlaceCategoryLinks);
	return Super(Vals);
}

#undef LOCTEXT_NAMESPACE
