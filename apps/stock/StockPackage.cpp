// Where packages are, what they hold and what they weigh. Nobody types a package's place: it is worked out here from the
// stock in it and in the packages inside it, each time a move is done or a package is put into another. The packages of a
// step are kept in id order, whole trees at a time, after its moves and before its quants, and written in sets.
#include "StockPackageParts.h"
#include "StockSeen.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_sequence.h"
#include "stock/StockEngineParts.h"
#include "stock/StockPackages.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	using FPlacesOf = std::map<st_id, std::set<st_id>>;

	st_id IdOf(const FValue& Link) noexcept
	{
		return Link.IsNull() ? 0 : Link.AsInt();
	}
	// Set while the places that follow from the stock are written: that write is not a person's nesting.
	thread_local bool GWritingPlaces = false;
	struct FWritingPlaces
	{
		FWritingPlaces() noexcept
		{
			GWritingPlaces = true;
		}
		~FWritingPlaces()
		{
			GWritingPlaces = false;
		}
		FWritingPlaces(const FWritingPlaces&) = delete;
		FWritingPlaces& operator=(const FWritingPlaces&) = delete;
		FWritingPlaces(FWritingPlaces&&) = delete;
		FWritingPlaces& operator=(FWritingPlaces&&) = delete;
	};
} // namespace

// ---- the trees ----

FPackageTrees::FPackageTrees(const FRecordset& Packages, ENesting Nesting)
{
	for (const FRecordset&& Package : Packages.Sudo())
	{
		FPackageNode& Node = Nodes[Package.Id()];
		const st_id Coming = Nesting == ENesting::Planned ? IdIn(Package, "package_dest_id") : 0;
		Node.Parent = Coming != 0 ? Coming : IdIn(Package, "parent_package_id");
		Node.Place = IdIn(Package, "location_id");
		Node.Company = IdIn(Package, "company_id");
		Node.bReusable = ValueIn(Package.Related("package_type_id"), "package_use").AsStr() == "reusable";
	}
	for (auto& [Id, Node] : Nodes)
	{
		const auto Parent = Nodes.find(Node.Parent);
		if (Parent == Nodes.end())
		{
			Downwards.push_back(Id); // at the top of what was given
		}
		else
		{
			Parent->second.Children.push_back(Id);
		}
	}
	for (size_t At = 0; At < Downwards.size(); ++At) // grows as it goes: those inside come after
	{
		const std::vector<st_id>& Inside = Nodes[Downwards.at(At)].Children;
		Downwards.insert(Downwards.end(), Inside.begin(), Inside.end());
	}
}

std::vector<st_id> FPackageTrees::Upwards(st_id Package) const
{
	std::vector<st_id> Way;
	for (auto At = Nodes.find(Package); At != Nodes.end(); At = Nodes.find(At->second.Parent))
	{
		Way.push_back(At->first);
	}
	return Way;
}

std::vector<st_id> FPackageTrees::Under(const std::vector<st_id>& Packages) const
{
	std::vector<st_id> Below;
	std::set<st_id> Within(Packages.begin(), Packages.end());
	for (const st_id Package : Downwards)
	{
		if (Within.contains(Package) || Within.contains(Nodes.at(Package).Parent))
		{
			Within.insert(Package);
			Below.push_back(Package);
		}
	}
	return Below;
}

size_t FPackageTrees::DepthOf(st_id Package) const
{
	return Upwards(Package).size();
}

namespace
{
	// The trees these stand in now.
	FRecordset TreesStanding(const FRecordset& Packages)
	{
		const FRecordset All = Packages.Sudo().Env()["stock.package"];
		// access: read as the system: a tree is kept and followed whole, and the user was asked for the packages they named
		const FRecordset Tops = Base::Search(All, FDomain{{.Field = "id", .OperatorCode = ST_PARENT_OF, .Value = FValue::Ids(Packages)}, {.Field = "parent_package_id", .OperatorCode = ST_EQ, .Value = FValue()}});
		return Base::Search(All, FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ids(Tops)}});
	}
} // namespace

namespace StockEngine
{
	FRecordset TreesOf(const FRecordset& Packages)
	{
		FRecordset All = Packages.Sudo().Env()["stock.package"];
		FRecordset Found = Packages.Sudo();
		while (!Found.IsEmpty())
		{
			const FRecordset Standing = TreesStanding(Found);
			All = All | Standing;
			// access: as above
			const FRecordset Coming = Base::Search(All.Browse({}), FDomain{{.Field = "package_dest_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Standing)}});
			Found = (Standing.Mapped("package_dest_id") | Coming) - All;
		}
		return All;
	}

	FRecordset LockPackageTrees(const FRecordset& Packages)
	{
		FRecordset Kept = TreesOf(Packages);
		// Somebody may put a package into one of these while they are waited for: read again until nothing is new. Once a
		// tree is kept nobody else puts anything into it, as they keep it first.
		for (;;)
		{
			Kept.LockForChange();
			const FRecordset Now = TreesOf(Packages);
			// untested: only a package nested in the moment between the two reads makes them differ
			if ((Now - Kept).IsEmpty())
			{
				return Now;
			}
			Kept = Kept | Now;
		}
	}

	FRecordset PackagesOf(const FRecordset& Lines)
	{
		const FRecordset All = Lines.Sudo();
		return All.Mapped("package_id") | All.Mapped("result_package_id") | All.Mapped("picking_id").Mapped("package_ids");
	}
} // namespace StockEngine

// ---- what they hold and weigh ----

namespace
{
	// What was sent away in the packages to places that keep no stock (a customer has them): what done lines brought there
	// in them, less what came back from there out of them.
	void AddSentAway(const FEnv& Env, const FRecordset& Packages, FGoodsOf& Goods)
	{
		std::map<st_id, st_id> PlaceOf;
		for (const FRecordset&& Package : Packages.Sudo())
		{
			const FRecordset Place = Package.Related("location_id");
			if (!Place.IsEmpty() && !KeepsStock(Place))
			{
				PlaceOf[Package.Id()] = Place.Id();
			}
		}
		if (PlaceOf.empty()) // untested: it only spares two questions about no packages
		{
			return;
		}
		std::vector<st_id> Away;
		Away.reserve(PlaceOf.size());
		for (const auto& [Package, Place] : PlaceOf)
		{
			Away.push_back(Package);
		}
		const auto Count = [&](std::string_view PackageField, std::string_view PlaceField, double Sign)
		{
			const FDomain Done{{.Field = PackageField, .OperatorCode = ST_IN, .Value = FValue::Ids(Away)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}};
			for (const std::vector<FValue>& Row : TotalsAmong(Env["stock.move.line"], Done, {PackageField, PlaceField, "product_id"}, {"quantity_product_uom:sum"}))
			{
				if (PlaceOf.at(IdOf(Row.at(0))) == IdOf(Row.at(1)))
				{
					Goods[IdOf(Row.at(0))][IdOf(Row.at(2))] += Sign * Row.at(3).AsFloat();
				}
			}
		};
		Count("result_package_id", "location_dest_id", 1);
		Count("package_id", "location_id", -1);
	}

	// What open lines are to put into the packages, beside what is in them.
	void AddPlanned(const FEnv& Env, const FRecordset& Packages, FGoodsOf& Goods)
	{
		const FDomain Coming{{.Field = "result_package_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Packages)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}};
		for (const std::vector<FValue>& Row : TotalsAmong(Env["stock.move.line"], Coming, {"result_package_id", "package_id", "product_id"}, {"quantity_product_uom:sum"}))
		{
			if (IdOf(Row.at(0)) != IdOf(Row.at(1))) // a line moving the package along puts nothing more in
			{
				Goods[IdOf(Row.at(0))][IdOf(Row.at(2))] += Row.at(3).AsFloat();
			}
		}
	}

	// What each package weighs with everything in it: worked out from the innermost outwards.
	std::map<st_id, double> WeightsOf(const FRecordset& Packages, const FPackageTrees& Trees, const FGoodsOf& Goods)
	{
		const FRecordset Products = Packages.Env().Sudo()["product.product"];
		std::map<st_id, double> Weights;
		for (auto At = Trees.Downwards.rbegin(); At != Trees.Downwards.rend(); ++At)
		{
			double& Weight = Weights[*At];
			Weight = ValueIn(Packages.Sudo().Browse({*At}).Related("package_type_id"), "base_weight").AsFloat();
			if (const auto Held = Goods.find(*At); Held != Goods.end())
			{
				for (const auto& [Product, Quantity] : Held->second)
				{
					Weight += std::max(Quantity, 0.0) * Products.Browse({Product}).Get("weight").AsFloat();
				}
			}
			for (const st_id Inside : Trees.Nodes.at(*At).Children)
			{
				Weight += Weights[Inside];
			}
		}
		return Weights;
	}
} // namespace

namespace StockEngine
{
	FGoodsOf GoodsIn(const FEnv& Env, const FRecordset& Packages, bool bPlanned)
	{
		FGoodsOf Goods;
		if (Packages.IsEmpty()) // untested: it only spares questions about no packages
		{
			return Goods;
		}
		const FDomain InThem{{.Field = "package_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Packages)}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}};
		for (const std::vector<FValue>& Row : TotalsAmong(Env["stock.quant"], InThem, {"package_id", "product_id"}, {"quantity:sum"}))
		{
			Goods[IdOf(Row.at(0))][IdOf(Row.at(1))] += Row.at(2).AsFloat();
		}
		AddSentAway(Env, Packages, Goods);
		if (bPlanned)
		{
			AddPlanned(Env, Packages, Goods);
		}
		return Goods;
	}

	void RequireLightEnough(const FRecordset& Packages, bool bPlanned)
	{
		const FRecordset All = TreesOf(Packages);
		const FRecordset Limited = All.Mapped("package_type_id").Filtered([](const FRecordset& Type)
		{ return Type.Get("max_weight").AsFloat() > 0; });
		if (Limited.IsEmpty()) // untested: it only spares weighing what may weigh anything
		{
			return;
		}
		const FPackageTrees Trees(All, bPlanned ? ENesting::Planned : ENesting::Now);
		const std::map<st_id, double> Weights = WeightsOf(All, Trees, GoodsIn(All.Env(), All, bPlanned));
		for (const FRecordset&& Package : Packages)
		{
			for (const st_id Around : Trees.Upwards(Package.Id()))
			{
				const FRecordset Type = All.Browse({Around}).Related("package_type_id");
				const double Greatest = ValueIn(Type, "max_weight").AsFloat();
				// untested (> as >=): no weight is exactly half a step over
				if (Greatest > 0 && Weights.at(Around) > Greatest + (QuantityStep / 2))
				{
					throw FError(FLocText::Format(LOCTEXT("PackageTooHeavy", "{0} would weigh {1}, and a package of type {2} may weigh {3}. Take something out, or use another package."), NameForUser(Packages.Env(), All.Browse({Around})), RoundTo(Weights.at(Around), QuantityStep), NameForUser(Packages.Env(), Type), Greatest));
				}
			}
		}
	}
} // namespace StockEngine

// ---- where they are ----

namespace
{
	// Works out where the packages of some trees are after a step: each where its own goods are, else where the packages in it
	// are; an empty one where the one around it is. A package that moved by itself leaves the one it was in; one left behind
	// by the package around it refuses the step.
	class FPackagesFollow
	{
		const FEnv UserEnv;
		const FRecordset All;
		const FPackageTrees Trees;
		const FPlacesOf Goods;                 // where the goods directly in each package are now
		const std::map<st_id, st_id> By;       // whose lines moved them, for places of no company
		const std::set<st_id> Whole;           // those a transfer moves whole: nothing leaves them
		std::map<st_id, st_id> At{}, Sender{}; // where each one's contents are, and which company's lines moved them; none when empty
		std::vector<st_id> Leaving{};

		[[noreturn]] void RefuseTwoPlaces(st_id Package) const
		{
			throw FError(FLocText::Format(LOCTEXT("PackageInTwoPlaces", "The contents of {0} would be in two places. Take what moves out of the package, or move the whole package."), NameForUser(UserEnv, All.Browse({Package}))));
		}
		// Where the packages inside are, for one with no goods of its own: it stays while something in it stayed, and goes along
		// when all went to one place. A reusable one goes along only when it is moved whole by name: emptied, it is used again.
		[[nodiscard]] st_id FromThoseInside(st_id Package, const FPackageNode& Node) const
		{
			std::set<st_id> Places;
			for (const st_id Inside : Node.Children)
			{
				Places.insert(At.at(Inside));
			}
			Places.erase(0);
			if (Places.contains(Node.Place))
			{
				return Node.Place;
			}
			const bool bGoesAlong = !Node.bReusable || (Node.Place == 0) || Whole.contains(Package);
			return Places.size() == 1 && bGoesAlong ? *Places.begin() : 0;
		}
		void SettleOne(st_id Package)
		{
			const FPackageNode& Node = Trees.Nodes.at(Package);
			const auto Own = Goods.find(Package);
			if (Own != Goods.end() && Own->second.size() > 1)
			{
				RefuseTwoPlaces(Package);
			}
			const st_id Here = Own != Goods.end() ? *Own->second.begin() : FromThoseInside(Package, Node);
			At[Package] = Here;
			const auto Mover = By.find(Package);
			Sender[Package] = Mover != By.end() ? Mover->second : 0;
			for (const st_id Inside : Node.Children)
			{
				const st_id There = At.at(Inside);
				if ((There != 0) && There != Here)
				{
					if (There == Trees.Nodes.at(Inside).Place || Whole.contains(Package))
					{
						RefuseTwoPlaces(Package); // it stayed where it was while this one went, or this one was to go whole
					}
					Leaving.push_back(Inside);
				}
				else if (Sender[Package] == 0)
				{
					Sender[Package] = Sender.at(Inside);
				}
			}
		}
		// The company of a package at a place: the place's where stock is kept (none at one every company shares: whoever it goes
		// to has to see it); elsewhere, at a customer, whose lines sent it there; nowhere, the one it had.
		// review: a package at a transit place all companies share is, as the stock in it, everybody's to see
		[[nodiscard]] st_id CompanyOf(st_id Package, st_id Place) const
		{
			const FPackageNode& Node = Trees.Nodes.at(Package);
			if ((Place == 0) || Place == Node.Place)
			{
				return Node.Company;
			}
			const FRecordset There = UserEnv.Sudo()["stock.location"].Browse({Place});
			if (KeepsStock(There))
			{
				return IdIn(There, "company_id");
			}
			return Sender.at(Package) != 0 ? Sender.at(Package) : Node.Company;
		}
		// Those now empty that were not: what the scale said of them is over.
		void ForgetWeights() const
		{
			const FRecordset Emptied = All.Filtered([&](const FRecordset& Package)
			{ return !At.at(Package.Id()) && Package.Get("shipping_weight").AsBool(); });
			Base::Write(Emptied, Emptied.Env().Vals({{"shipping_weight", FValue(0.0)}}));
		}

	public:
		FPackagesFollow(const FEnv& Asked, const FRecordset& Kept, FPlacesOf GoodsNow, std::map<st_id, st_id> Senders, std::set<st_id> MovedWhole)
			: UserEnv(Asked), All(Kept.Sudo()), Trees(All, ENesting::Now), Goods(std::move(GoodsNow)), By(std::move(Senders)), Whole(std::move(MovedWhole))
		{
		}
		FPackagesFollow(const FPackagesFollow&) = delete;
		FPackagesFollow& operator=(const FPackagesFollow&) = delete;
		FPackagesFollow(FPackagesFollow&&) = delete;
		FPackagesFollow& operator=(FPackagesFollow&&) = delete;
		~FPackagesFollow() = default;
		// Writes what changed: one statement for each place and company packages went to, whatever their number.
		void Write()
		{
			for (const st_id Downward : std::views::reverse(Trees.Downwards))
			{
				SettleOne(Downward);
			}
			const FRecordset Left = All.Browse(Leaving);
			std::map<st_id, st_id> Places;
			std::map<std::pair<st_id, st_id>, std::vector<st_id>> Changed;
			for (const st_id Package : Trees.Downwards)
			{
				const FPackageNode& Node = Trees.Nodes.at(Package);
				const st_id Around = Left.Contains(Package) ? 0 : Node.Parent;
				st_id Place = At.at(Package);
				if (Place == 0 && Around != 0)
				{
					Place = Places.at(Around);
				}
				Places[Package] = Place;
				const st_id Company = CompanyOf(Package, Place);
				if (Place != Node.Place || Company != Node.Company)
				{
					Changed[{Place, Company}].push_back(Package);
				}
			}
			// access: a package's place, company and leaving follow the stock moved: whether the user may move that was asked of the
			// moves, lines and places (RequirePlacesSeen) or of the packages nested (NestOnWrite)
			const FWritingPlaces Writing;
			Base::Write(Left, All.Env().Vals({{"parent_package_id", FValue()}}));
			for (const auto& [To, Packages] : Changed)
			{
				Base::Write(All.Browse(Packages), All.Env().Vals({{"location_id", LinkOrNone(To.first)}, {"company_id", LinkOrNone(To.second)}}));
			}
			ForgetWeights();
		}
	};

	// Where the goods directly in the packages are: the stock kept of them; else, sent to a place that keeps none, there.
	FPlacesOf PlacesOfGoods(const FRecordset& Packages, const FRecordset& DoneLines)
	{
		FPlacesOf Places;
		const FEnv System = Packages.Sudo().Env();
		// Less than nothing of a product, where a place allows it, is not in the package: it was taken before it was counted in.
		const FDomain InThem{{.Field = "package_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Packages)}, {.Field = "quantity", .OperatorCode = ST_GE, .Value = QuantityStep / 2}};
		for (const std::vector<FValue>& Row : System["stock.quant"].ReadGroup(InThem, {"package_id", "location_id"}, {"__count"}))
		{
			Places[IdOf(Row.at(0))].insert(IdOf(Row.at(1)));
		}
		for (const FRecordset&& Line : DoneLines.Sudo())
		{
			const FRecordset To = Line.Related("location_dest_id");
			if (const st_id Into = IdIn(Line, "result_package_id"); (Into != 0) && !KeepsStock(To))
			{
				Places[Into].insert(To.Id());
			}
		}
		// Those at a customer since an earlier step, with something still in them.
		// review: what comes back to stock out of such a package in part takes the package along: what the customer keeps of it is
		// not followed, as no stock is kept there
		FGoodsOf Away;
		AddSentAway(System, Packages, Away);
		for (const FRecordset&& Package : Packages.Sudo())
		{
			const auto Held = Away.find(Package.Id());
			const bool bHolds = Held != Away.end() && std::ranges::any_of(Held->second, [](const auto& Of) noexcept
			{ return Of.second > QuantityStep / 2; });
			if (bHolds && !Places.contains(Package.Id()))
			{
				Places[Package.Id()].insert(IdIn(Package, "location_id"));
			}
		}
		return Places;
	}

	// The packages whose contents, with those of the packages inside them, are at more than one place now.
	std::set<st_id> SpreadOut(const FPlacesOf& Goods, const FPackageTrees& Trees)
	{
		FPlacesOf Places;
		for (const auto& [Within, There] : Goods)
		{
			for (const st_id Around : Trees.Upwards(Within))
			{
				Places[Around].insert(There.begin(), There.end());
			}
		}
		std::set<st_id> Out;
		for (const auto& [Package, There] : Places)
		{
			if (There.size() > 1)
			{
				Out.insert(Package);
			}
		}
		return Out;
	}
	// Whether a package named to go whole may be opened, rather than refuse what leaves something in it: at the end of a pick
	// round, where the picker says only what was taken (`open_packages`, StockBatch.cpp), and while nobody sees packages.
	bool MayOpenNamed(const FEnv& Env)
	{
		return Env.Context("open_packages").AsBool() || !UsesPackages(Env);
	}

	// The transfers' packages moved whole. Those nothing of which moved, and those opened, are named no more: a transfer done
	// names what went with it.
	std::set<st_id> MovedWhole(const FRecordset& DoneLines, const FPackageTrees& Trees, const std::set<st_id>& Opened)
	{
		std::set<st_id> Named;
		for (const FRecordset&& Transfer : DoneLines.Sudo().Mapped("picking_id"))
		{
			const FRecordset Whole = Transfer.Related("package_ids");
			if (Whole.IsEmpty())
			{
				continue;
			}
			std::set<st_id> Went;
			for (const FRecordset&& Line : DoneLines.Sudo())
			{
				if (IdIn(Line, "picking_id") == Transfer.Id() && IdIn(Line, "package_id") == IdIn(Line, "result_package_id"))
				{
					const std::vector<st_id> Way = Trees.Upwards(IdIn(Line, "result_package_id"));
					Went.insert(Way.begin(), Way.end());
				}
			}
			const FRecordset Stayed = Whole.Filtered([&](const FRecordset& Package)
			{ return !Went.contains(Package.Id()) || Opened.contains(Package.Id()); });
			if (!Stayed.IsEmpty())
			{
				Base::Write(Transfer, Transfer.Env().Vals({{"package_ids", FValue::Ids(Whole - Stayed)}}));
			}
			const std::vector<st_id> Kept = (Whole - Stayed).Ids();
			Named.insert(Kept.begin(), Kept.end());
		}
		return Named;
	}

	// The packages that were to go into another one stand in it now that these lines are done, as far as nothing of them stayed
	// behind. Those of lines still open go on being meant for it.
	void NestWhatWent(const FRecordset& DoneLines, const FRecordset& All, const FPlacesOf& Goods)
	{
		const FRecordset Planned = All.Filtered([](const FRecordset& Package)
		{ return IdIn(Package, "package_dest_id") != 0; });
		if (Planned.IsEmpty())
		{
			return;
		}
		const FPackageTrees Trees(All, ENesting::Planned);
		std::set<st_id> Went;
		for (const st_id Into : DoneLines.Sudo().Mapped("result_package_id").Ids())
		{
			const std::vector<st_id> Way = Trees.Upwards(Into);
			Went.insert(Way.begin(), Way.end());
		}
		const std::set<st_id> Opened = SpreadOut(Goods, FPackageTrees(All, ENesting::Now));
		// access: whoever moved the goods was asked for the packages when they were packed (NestWhenDone)
		const FWritingPlaces Writing;
		for (const FRecordset&& Package : Planned)
		{
			if (Went.contains(Package.Id()) && !Opened.contains(Package.Id()))
			{
				Base::Write(Package, Package.Env().Vals({{"parent_package_id", Package.Get("package_dest_id")}, {"package_dest_id", FValue()}}));
			}
		}
	}
	void RequireNotTooDeep(const FPackageTrees& Trees)
	{
		for (const st_id Package : Trees.Downwards)
		{
			if (Trees.DepthOf(Package) > Stock::DeepestNesting)
			{
				throw FError(FLocText::Format(LOCTEXT("PackagesTooDeep", "Packages stand in each other {0} deep at most."), Stock::DeepestNesting));
			}
		}
	}
	// Whether any package at all is to be put into another one: it spares a step without such packages reading trees.
	bool IsAnyNestingPlanned(const FEnv& Env)
	{
		// access: only whether there is one
		return !Base::Search(Env.Sudo()["stock.package"], FDomain{{.Field = "package_dest_id", .OperatorCode = ST_NE, .Value = FValue()}}.Limit(1)).IsEmpty();
	}
} // namespace

namespace StockEngine
{
	void NestWhenDone(const FRecordset& Inner, const FRecordset& Outer)
	{
		LockPackageTrees(Inner | Outer);
		// access: the caller asked the user for the lines and the packages
		Base::Write(Inner.Sudo(), Inner.Sudo().Env().Vals({{"package_dest_id", FValue::Ref(Outer.Id())}}));
		RequireNotTooDeep(FPackageTrees(TreesOf(Outer), ENesting::Planned));
		RequireOneCompany(Inner, {"package_dest_id"});
		RequireLightEnough(Outer, true);
	}

	void KeepPlannedNesting(const FRecordset& Lines)
	{
		if (IsAnyNestingPlanned(Lines.Env()))
		{
			LockPackageTrees(Lines.Sudo().Mapped("result_package_id"));
		}
	}

	void ForgetPlannedNesting(const FRecordset& Packages)
	{
		if (Packages.IsEmpty() || !IsAnyNestingPlanned(Packages.Env()))
		{
			return;
		}
		const FRecordset All = LockPackageTrees(Packages);
		const FPackageTrees Trees(All, ENesting::Planned);
		std::set<st_id> Coming;
		// access: whether anybody's open line still goes into one of them
		for (const st_id Into : Base::Search(All.Env()["stock.move.line"], FDomain{{.Field = "result_package_id", .OperatorCode = ST_IN, .Value = FValue::Ids(All)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}).Mapped("result_package_id").Ids())
		{
			const std::vector<st_id> Way = Trees.Upwards(Into);
			Coming.insert(Way.begin(), Way.end());
		}
		const FRecordset Left = All.Filtered([&](const FRecordset& Package)
		{ return IdIn(Package, "package_dest_id") != 0 && !Coming.contains(Package.Id()); });
		Base::Write(Left, Left.Env().Vals({{"package_dest_id", FValue()}}));
	}

	void FollowPackages(const FRecordset& DoneLines)
	{
		const FRecordset Packages = PackagesOf(DoneLines);
		if (Packages.IsEmpty())
		{
			return;
		}
		const FRecordset All = TreesOf(Packages);
		std::map<st_id, st_id> Senders;
		std::vector<st_id> Filled;
		for (const FRecordset&& Line : DoneLines.Sudo())
		{
			if (const st_id Into = IdIn(Line, "result_package_id"))
			{
				Senders[Into] = IdIn(Line, "company_id");
				if (Into != IdIn(Line, "package_id"))
				{
					Filled.push_back(Into);
				}
			}
		}
		FPlacesOf Goods = PlacesOfGoods(All, DoneLines);
		NestWhatWent(DoneLines, All, Goods);
		const FPackageTrees Trees(All, ENesting::Now);
		std::set<st_id> Whole = MovedWhole(DoneLines, Trees, MayOpenNamed(DoneLines.Env()) ? SpreadOut(Goods, Trees) : std::set<st_id>{});
		FPackagesFollow(DoneLines.Env(), All, std::move(Goods), std::move(Senders), std::move(Whole)).Write();
		RequireLightEnough(DoneLines.Env()["stock.package"].Browse(Filled), false);
	}

	void FollowNesting(const FEnv& UserEnv, const FRecordset& Kept)
	{
		FPackagesFollow(UserEnv, Kept, PlacesOfGoods(Kept, UserEnv["stock.move.line"]), {}, {}).Write();
	}
} // namespace StockEngine

// ---- the records ----

namespace
{
	constexpr auto TypeLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"company_id", "res.company"}, {"route_ids", "stock.route"}});
	constexpr auto PackageLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"package_type_id", "stock.package.type"}, {"parent_package_id", "stock.package"}, {"child_package_ids", "stock.package"}, {"company_id", "res.company"}});

	// A person says neither where a package is nor, once it is made, whose: both follow from what it holds. The system may
	// (stock brought in from elsewhere).
	void RefuseTypedPlace(const FEnv& Env, const FVals& Vals, bool bMade)
	{
		const bool bPlace = Vals.Has("location_id") && (bMade || !Vals.Get("location_id").IsNull());
		if (!Env.IsSudo() && (bPlace || (bMade && Vals.Has("company_id"))))
		{
			throw FError(LOCTEXT("PackagePlaceTyped", "Where a package is, and whose, follows from what is in it: move it with a transfer."));
		}
	}
	// The package the values put a package into, as the system; none when they say none.
	FRecordset AroundIn(const FEnv& Env, const FVals& Vals)
	{
		const st_id Around = Vals.Has("parent_package_id") ? IdOf(Vals.Get("parent_package_id")) : 0;
		return Env.Sudo()["stock.package"].Browse((Around != 0) ? std::vector<st_id>{Around} : std::vector<st_id>{});
	}
	bool SaysWhatItIs(const FVals& Vals)
	{
		return Vals.Has("parent_package_id") || Vals.Has("package_type_id");
	}
	// After packages were put into others, taken out of them or given a type, their trees kept: they fit each other.
	void SettleNesting(const FRecordset& Packages, const FRecordset& Kept)
	{
		const FRecordset All = Kept | TreesOf(Packages);
		RequireNotTooDeep(FPackageTrees(All, ENesting::Now));
		FollowNesting(Packages.Env(), All);
		RequireOneCompany(Packages, {"parent_package_id", "package_type_id"});
		RequireLightEnough(Packages, true);
	}
} // namespace

FRecordset FStockPackageType::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, TypeLinks);
	return Super(Vals);
}

bool FStockPackageType::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, TypeLinks);
	const st_id Company = Vals.Has("company_id") ? IdOf(Vals.Get("company_id")) : 0;
	const FRecordset Changed = FRecordset::Filtered([&](const FRecordset& Type)
	{ return Company && IdIn(Type, "company_id") != Company; });
	// access: asked as the system so that packages of another company count: the refusal names none
	if (!Changed.IsEmpty() && !Base::Search(Env().Sudo()["stock.package"], FDomain{{.Field = "package_type_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Changed)}}.Limit(1)).IsEmpty())
	{
		throw FError(LOCTEXT("PackageTypeCompany", "The company of a package type stays once packages are of it. Archive the type and make another for that company."));
	}
	return Super(Vals);
}

FRecordset FStockPackage::NumberOnCreate_Implementation(FSuper Super, FVals Vals)
{
	RefuseTypedPlace(Env(), Vals, false);
	TakeStartingLinks(*this, Vals, PackageLinks);
	if (!Vals.Has("name") || Vals.Get("name").IsNull() || Vals.Get("name").AsStr().empty() || Vals.Get("name").AsStr() == "/")
	{
		// The numbering is the app's: users of Inventory do not read sequences.
		Vals.Set("name", FValue(std::string_view(FIrSequence::Next(Env().Sudo(), "stock.package"))));
	}
	if (!Env().IsSudo() && Vals.Has("company_id") && Vals.Get("company_id").IsNull())
	{
		Vals.Set("company_id", FValue::Ref(Env().Company().Id())); // an empty package of no company would be everybody's
	}
	FRecordset Made;
	if (!SaysWhatItIs(Vals))
	{
		Made = Super(Vals);
		return Made;
	}
	Env().Atomic([&]
	{
		const FRecordset Kept = LockPackageTrees(AroundIn(Env(), Vals));
		Made = Super(Vals);
		SettleNesting(Made, Kept);
	});
	return Made;
}

// Packages are put into others and given types here, asked for each one the user names; places, companies and what leaves a
// package follow from the stock (FPackagesFollow).
bool FStockPackage::NestOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (GWritingPlaces)
	{
		return Super(Vals);
	}
	RefuseTypedPlace(Env(), Vals, true);
	RequireGivenSeen(Env(), Vals, PackageLinks);
	if (!SaysWhatItIs(Vals))
	{
		return Super(Vals);
	}
	RequireSeen(*this);
	bool bDone = false;
	Env().Atomic([&]
	{
		const FRecordset Kept = LockPackageTrees(Sudo() | AroundIn(Env(), Vals));
		bDone = Super(Vals);
		SettleNesting(*this, Kept);
	});
	return bDone;
}

// A package at a place the user may not see is not theirs to delete: its place would lose it. One that holds stock or
// packages, or that a line names, is kept by the database.
bool FStockPackage::CheckOnUnlink_Implementation(FSuper Super)
{
	RequireSeen(*this);
	RequireSeen(AllLinked(*this, "location_id"));
	return Super();
}

void FStockPackage::ComputeContained_Implementation()
{
	const FRecordset Below = Base::Search(Env()["stock.package"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ids(*this)}});
	const FPackageTrees Trees(Below, ENesting::Now);
	std::map<st_id, std::vector<st_id>> Quants;
	const FRecordset Stock = Env()["stock.quant"];
	for (const FRecordset&& Quant : Base::Search(Stock, AmongFound(Stock, FDomain{{.Field = "package_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Below)}})))
	{
		for (const st_id Around : Trees.Upwards(IdIn(Quant, "package_id")))
		{
			Quants[Around].push_back(Quant.Id());
		}
	}
	for (const FStockPackage& Package : *this)
	{
		Package.Set("contained_quant_ids", FValue::Ids(Quants[Package.Id()]));
	}
}

void FStockPackage::ComputeContents_Implementation()
{
	// access: the trees are read as the system; only what the user sees of them is counted
	const FRecordset Below = Env()["stock.package"].Browse(FPackageTrees(TreesOf(*this), ENesting::Planned).Under(Ids())).Seen();
	const FPackageTrees Trees(Below, ENesting::Planned);
	const FGoodsOf Goods = GoodsIn(Env(), Below, true);
	const std::map<st_id, double> Weights = WeightsOf(Below, Trees, Goods);
	std::map<st_id, std::map<st_id, double>> Together; // of each package, with those inside it
	for (const auto& [Within, Held] : Goods)
	{
		for (const st_id Around : Trees.Upwards(Within))
		{
			for (const auto& [Product, Quantity] : Held)
			{
				Together[Around][Product] += Quantity;
			}
		}
	}
	for (const FStockPackage& Package : *this)
	{
		std::string Words;
		for (const auto& [Product, Quantity] : Together[Package.Id()])
		{
			const FRecordset Seen = Env()["product.product"].Browse({Product}).Seen();
			if (!Seen.IsEmpty() && Quantity > QuantityStep / 2)
			{
				Words += (Words.empty() ? "" : ", ") + FLocText::Format(LOCTEXT("ContentPiece", "{0} {1}"), RoundTo(Quantity, QuantityStep), std::string(Base::DisplayName(Seen)));
			}
		}
		Package.ContentDescription = Words;
		const auto Weighed = Weights.find(Package.Id()); // none for a package that is being filled in and not saved
		Package.Weight = Weighed == Weights.end() ? 0.0 : Weighed->second;
	}
}

#undef LOCTEXT_NAMESPACE
