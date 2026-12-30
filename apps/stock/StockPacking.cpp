// Moving, filling and emptying packages: a transfer that moves packages whole, goods put into a new package, packages put
// into another, and unpacking. Each step writes lines, moves or the nesting as the user, asked for each; where the packages
// are follows in StockPackage.cpp.
#include "StockBatch.h"
#include "StockPackageParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockEngineParts.h"
#include "stock/StockLots.h"
#include "stock/StockPackages.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

// ---- lines that take all of a package ----

namespace
{
	// Which packages one transfer's lines take all of: for each, all it holds and all that those inside it hold, to one place.
	class FTakenWhole
	{
		const FPackageTrees& Trees;
		std::map<st_id, FQuantChanges> Held{};     // what each package holds, by the keys of its quants
		FQuantChanges Taken{};                     // what the lines take, by the same keys
		std::map<st_id, std::set<st_id>> Places{}; // where the lines take it, with those inside
		std::map<st_id, bool> Whole{};             // nothing is left in it, nor in those inside

		void LookInto(st_id Package)
		{
			bool bWhole = true;
			if (const auto Own = Held.find(Package); Own != Held.end())
			{
				bWhole = std::ranges::all_of(Own->second, [&](const auto& Quant)
				{ const auto Found = Taken.find(Quant.first); return Found != Taken.end() && Found->second.Quantity >= Quant.second.Quantity - (QuantityStep / 2); });
			}
			std::set<st_id>& To = Places[Package];
			for (const st_id Inside : Trees.Nodes.at(Package).Children)
			{
				bWhole = bWhole && Whole.at(Inside);
				To.insert(Places.at(Inside).begin(), Places.at(Inside).end());
			}
			Whole[Package] = bWhole && To.size() <= 1;
		}

	public:
		FTakenWhole(const FPackageTrees& Read, const FRecordset& Quants, const FRecordset& Lines)
			: Trees(Read)
		{
			for (const FRecordset&& Quant : Quants)
			{
				const FQuantKey Key = KeyOfQuant(Quant);
				Held[Key.Package][Key].Quantity += Quant.Get("quantity").AsFloat();
			}
			for (const FRecordset&& Line : Lines)
			{
				const FQuantKey Key = KeyOfLine(Line, false);
				Taken[Key].Quantity += Line.Get("quantity_product_uom").AsFloat();
				Places[Key.Package].insert(IdIn(Line, "location_dest_id"));
			}
			for (const st_id Downward : std::views::reverse(Trees.Downwards))
			{
				LookInto(Downward);
			}
		}
		FTakenWhole(const FTakenWhole&) = delete;
		FTakenWhole& operator=(const FTakenWhole&) = delete;
		FTakenWhole(FTakenWhole&&) = delete;
		FTakenWhole& operator=(FTakenWhole&&) = delete;
		~FTakenWhole() = default;
		[[nodiscard]] bool IsWhole(st_id Package) const
		{
			return Whole.at(Package);
		}
		// Those that go along: a disposable one taken whole, and whatever is in it; a reusable one is emptied, unless the one
		// around it goes.
		[[nodiscard]] std::set<st_id> GoingAlong() const
		{
			std::set<st_id> Going;
			for (const st_id Package : Trees.Downwards)
			{
				const FPackageNode& Node = Trees.Nodes.at(Package);
				if (Whole.at(Package) && !Places.at(Package).empty() && (!Node.bReusable || Going.contains(Node.Parent)))
				{
					Going.insert(Package);
				}
			}
			return Going;
		}
	};

	// What stock is in the packages, whoever may see it.
	FRecordset StockIn(const FRecordset& Packages)
	{
		return Base::Search(Packages.Env().Sudo()["stock.quant"], FDomain{{.Field = "package_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Packages)}, {.Field = "quantity", .OperatorCode = ST_GE, .Value = QuantityStep / 2}});
	}
} // namespace

namespace StockEngine
{
	bool UsesPackages(const FEnv& Env)
	{
		return Env.Sudo().Setting("group_tracking_lot").AsBool();
	}

	void OpenPackagesTakenInPart(const FRecordset& DoneLines)
	{
		if (UsesPackages(DoneLines.Env()))
		{
			return; // the person sees the package, and says what is taken out of it
		}
		// access: lines asked of the user by the validation; what their packages hold is read as the system
		const FRecordset Along = DoneLines.Sudo().Filtered([](const FRecordset& Line)
		{ return IdIn(Line, "package_id") && IdIn(Line, "package_id") == IdIn(Line, "result_package_id"); });
		if (Along.IsEmpty()) // untested: it only spares questions about no packages
		{
			return;
		}
		const FRecordset All = TreesOf(Along.Mapped("package_id"));
		const FPackageTrees Trees(All, ENesting::Now);
		const FTakenWhole Taken(Trees, StockIn(All), Along);
		const FRecordset Opened = Along.Filtered([&](const FRecordset& Line)
		{ return !Taken.IsWhole(IdIn(Line, "package_id")); });
		Base::Write(DoneLines.Browse(Opened.Ids()), DoneLines.Env().Vals({{"result_package_id", FValue()}}));
	}

	// The packages are read without keeping them: what is written here is only what a validation will do, and that decides
	// from packages it keeps (FollowPackages).
	// speed: one write for each package taken whole
	void KeepWholePackages(const FRecordset& Transfers)
	{
		// access: the lines of transfers the caller was asked for (RequirePlacesSeen); the packages and what they hold are read as
		// the system, so that one the user does not see all of is not taken for whole
		const FRecordset FromPackages = Base::Search(Transfers.Env().Sudo()["stock.move.line"], FDomain{{.Field = "picking_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Transfers)}, {.Field = "package_id", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}});
		const auto IsLoose = [](const FRecordset& Line)
		{ return !IdIn(Line, "result_package_id") && !Line.Get("picked").AsBool(); };
		if (FromPackages.Filtered(IsLoose).IsEmpty())
		{
			return;
		}
		const FRecordset All = TreesOf(FromPackages.Mapped("package_id"));
		const FPackageTrees Trees(All, ENesting::Now);
		const FRecordset Quants = StockIn(All);
		for (const FRecordset&& Transfer : Transfers)
		{
			const FRecordset Lines = FromPackages.Filtered([&](const FRecordset& Line)
			{ const st_id Into = IdIn(Line, "result_package_id"); return IdIn(Line, "picking_id") == Transfer.Id() && (!Into || Into == IdIn(Line, "package_id")); });
			std::map<st_id, std::vector<st_id>> Along;
			const std::set<st_id> Going = FTakenWhole(Trees, Quants, Lines).GoingAlong();
			for (const FRecordset&& Line : Lines.Filtered(IsLoose))
			{
				if (Going.contains(IdIn(Line, "package_id")))
				{
					Along[IdIn(Line, "package_id")].push_back(Line.Id());
				}
			}
			for (const auto& [Package, Ids] : Along)
			{
				Base::Write(Transfers.Env()["stock.move.line"].Browse(Ids), Transfers.Env().Vals({{"result_package_id", FValue::Ref(Package)}}));
			}
		}
	}
} // namespace StockEngine

// ---- packages a transfer moves whole ----

namespace
{
	constexpr auto WholeLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"package_ids", "stock.package"}});

	FRecordset PackagesInside(const FRecordset& Packages)
	{
		// access: the packages were asked of the user (RequireGivenSeen); what is in them goes with them
		return Base::Search(Packages.Sudo(), FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ids(Packages)}});
	}

	// Each package added holds something, at a place the transfer takes from.
	void RequireMovable(const FRecordset& Transfer, const FRecordset& Added, const FRecordset& Quants)
	{
		const FPackageTrees Trees(PackagesInside(Added), ENesting::Now);
		std::set<st_id> Holding;
		for (const st_id Within : Quants.Mapped("package_id").Ids())
		{
			for (const st_id Around : Trees.Upwards(Within))
			{
				Holding.insert(Around);
			}
		}
		const FRecordset From = Base::Search(Transfer.Env().Sudo()["stock.location"], FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = Transfer.Get("location_id")}});
		for (const FRecordset&& Package : Added)
		{
			if (!Holding.contains(Package.Id()))
			{
				throw FError(FLocText::Format(LOCTEXT("EmptyPackageAdded", "{0} holds no stock: there is nothing in it to move."), NameForUser(Transfer.Env(), Package)));
			}
			if (!From.Contains(IdIn(Package.Sudo(), "location_id")))
			{
				throw FError(FLocText::Format(LOCTEXT("PackageElsewhere", "{0} is not at a place this transfer takes from."), NameForUser(Transfer.Env(), Package)));
			}
		}
	}

	// The lines that move everything the quants say, each in its own package, all of one package added to one place.
	std::vector<FVals> LinesForAll(const FRecordset& Transfer, const FRecordset& Added, const FRecordset& Quants)
	{
		const FPackageTrees Trees(PackagesInside(Added), ENesting::Now);
		std::map<st_id, st_id> MoveOf;
		std::map<st_id, FValue> PlaceOf; // by the outermost package added
		std::vector<FVals> Lines;
		for (const FRecordset&& Quant : Quants)
		{
			st_id& Move = MoveOf[IdIn(Quant, "product_id")];
			if (Move == 0)
			{
				Move = MoveForProduct(Transfer, IdIn(Quant, "product_id"), 0).Id();
			}
			FVals Line = LineFor(Transfer.Env()["stock.move"].Browse({Move}), Quant, Quant.Get("quantity").AsFloat());
			const st_id Outermost = Trees.Upwards(IdIn(Quant, "package_id")).back();
			const FValue To = PlaceOf.try_emplace(Outermost, Line.Get("location_dest_id")).first->second;
			Line.Set("location_dest_id", To);
			Line.Set("result_package_id", Quant.Get("package_id"));
			Lines.push_back(Line);
		}
		return Lines;
	}

	// Odoo's "Add package": what the transfer took out of these packages so far is let go of, and lines are made for all they
	// hold. The transfer and its moves are kept by the caller.
	void AddPackages(const FRecordset& Transfer, const FRecordset& Added)
	{
		if (Added.IsEmpty())
		{
			return;
		}
		LockPackageTrees(Added);
		const FRecordset Inside = PackagesInside(Added);
		const FRecordset Quants = StockIn(Inside);
		RequireMovable(Transfer, Added, Quants);
		Base::Unlink(AllLinked(Transfer, "move_line_ids").Filtered([&](const FRecordset& Line)
		{ return Inside.Contains(IdIn(Line.Sudo(), "package_id")); }));
		const FRecordset Made = Transfer.Env()["stock.move.line"].CreateMany(LinesForAll(Transfer, Added, Quants));
		for (const FRecordset&& Line : Made.Sudo())
		{
			if (Line.Get("quantity_held").AsFloat() < Line.Get("quantity_product_uom").AsFloat() - (QuantityStep / 2))
			{
				throw FError(FLocText::Format(LOCTEXT("PackageHeldElsewhere", "Some of what is in {0} is held back for something else: let go of it there first."), NameForUser(Transfer.Env(), Line.Related("package_id"))));
			}
		}
	}

	// A package taken off a transfer: the lines that moved it, and those inside it, go.
	void DropPackages(const FRecordset& Transfer, const FRecordset& Dropped)
	{
		const FRecordset Inside = PackagesInside(Dropped);
		Base::Unlink(Unfinished(AllLinked(Transfer, "move_line_ids")).Filtered([&](const FRecordset& Line)
		{ const st_id From = IdIn(Line.Sudo(), "package_id"); return From && From == IdIn(Line.Sudo(), "result_package_id") && Inside.Contains(From); }));
	}
} // namespace

FRecordset FPackagePicking::AddPackagesOnCreate_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made;
	if (!Vals.Has("package_ids"))
	{
		Made = Super(Vals);
		return Made;
	}
	TakeStartingLinks(*this, Vals, WholeLinks);
	Env().Atomic([&]
	{
		Made = Super(Vals);
		AddPackages(Made, AllLinked(Made, "package_ids"));
	});
	return Made;
}

bool FPackagePicking::AddPackagesOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (!Vals.Has("package_ids"))
	{
		return Super(Vals);
	}
	RequireGivenSeen(Env(), Vals, WholeLinks);
	RequireSeen(*this);
	bool bDone = false;
	Env().Atomic([&]
	{
		Sudo().LockForChange(); // those without moves too
		LockTransfersThenMoves(Sudo().Mapped("move_ids"));
		if (!Sudo().Filtered(&IsFinished).IsEmpty())
		{
			throw FError(LOCTEXT("FinishedTransferPackages", "Packages are not put on a done or cancelled transfer, nor taken off it: what was moved is corrected by a move back."));
		}
		std::map<st_id, FRecordset> Before;
		for (const FRecordset& Transfer : *this)
		{
			Before[Transfer.Id()] = AllLinked(Transfer, "package_ids");
		}
		bDone = Super(Vals);
		for (const FRecordset& Transfer : *this)
		{
			const FRecordset Now = AllLinked(Transfer, "package_ids");
			const FRecordset Was = Before.at(Transfer.Id());
			DropPackages(Transfer, Was - Now);
			AddPackages(Transfer, Now - Was);
		}
	});
	return bDone;
}

// ---- packing ----

namespace StockEngine
{
	FRecordset WithGoods(const FRecordset& Lines)
	{
		// untested (>= as >): no line holds exactly half a step
		return Lines.Filtered([](const FRecordset& Line)
		{ return Line.Get("quantity").AsFloat() >= QuantityStep / 2; });
	}
	bool IsUnpacked(const FRecordset& Line, bool bPackages)
	{
		// access: only whether the line is packed, for lines the caller asked the user for
		const st_id Into = IdIn(Line.Sudo(), "result_package_id");
		return Into == 0 || (!bPackages && Into == IdIn(Line.Sudo(), "package_id"));
	}
	FRecordset LeftToPack(const FRecordset& Lines)
	{
		const bool bPackages = UsesPackages(Lines.Env());
		return WithGoods(Unfinished(Lines)).Filtered([&](const FRecordset& Line)
		{ return IsUnpacked(Line, bPackages); });
	}
	FRecordset NewPackage(const FEnv& Env, st_id Company, st_id Type)
	{
		FVals Values = Env.Vals({{"company_id", FValue::Ref(Company)}});
		if (Type != 0)
		{
			Values.Set("package_type_id", FValue::Ref(Type));
		}
		return Base::Create(Env["stock.package"], Values);
	}
	std::string PutInto(const FRecordset& Package)
	{
		return FLocText::Format(LOCTEXT("PutInPackage", "Put in {0}."), std::string(Base::DisplayName(Package)));
	}
	void RequireOneDestination(const FRecordset& Lines)
	{
		if (AllLinked(Lines, "picking_id").Ids().size() > 1 || AllLinked(Lines, "location_dest_id").Ids().size() > 1)
		{
			throw FError(LOCTEXT("PackedToSeveral", "What goes into one package goes to one place, on one transfer."));
		}
	}
} // namespace StockEngine

namespace
{
	// These packages, and those around them in which nothing stays behind when they go.
	std::set<st_id> GoingAlong(const FRecordset& Into, const FRecordset& All, const FPackageTrees& Trees)
	{
		const FGoodsOf Goods = GoodsIn(All.Env(), All, false);
		std::set<st_id> Going;
		for (auto Package = Trees.Downwards.rbegin(); Package != Trees.Downwards.rend(); ++Package)
		{
			const std::vector<st_id>& Inside = Trees.Nodes.at(*Package).Children;
			const bool bAllInside = std::ranges::all_of(Inside, [&](st_id One)
			{ return Going.contains(One); });
			if (Into.Contains(*Package) || (!Goods.contains(*Package) && !Inside.empty() && bAllInside))
			{
				Going.insert(*Package);
			}
		}
		return Going;
	}
	// The packages the lines go into, each as far out as everything around it goes along with these lines.
	FRecordset OutermostGoing(const FRecordset& Lines)
	{
		const FRecordset Into = Lines.Sudo().Mapped("result_package_id");
		const FRecordset All = TreesOf(Into);
		const FPackageTrees Trees(All, ENesting::Planned);
		const std::set<st_id> Going = GoingAlong(Into, All, Trees);
		std::vector<st_id> Outermost;
		for (const st_id Package : Trees.Downwards)
		{
			if (Going.contains(Package) && !Going.contains(Trees.Nodes.at(Package).Parent))
			{
				Outermost.push_back(Package);
			}
		}
		return Lines.Env()["stock.package"].Browse(Outermost);
	}

	// Puts what these lines move into a new package: their goods, those in no package yet; when each is in one, the packages.
	std::string PackLines(const FRecordset& Given)
	{
		RequirePlacesSeen(Given);
		RequireMayChange(Given);
		std::string Answer;
		Given.Env().Atomic([&]
		{
			LockTransfersThenMoves(Given.Mapped("move_id"));
			const FRecordset Lines = WithGoods(Unfinished(Given));
			if (Lines.IsEmpty())
			{
				throw FError(LOCTEXT("NothingToPack", "There is nothing to pack: no quantity is held back or picked."));
			}
			RequireOneDestination(Lines);
			const FRecordset Unpacked = LeftToPack(Lines);
			// access: whoever may write these lines may pack them, also where only the operation asks for packages and their switch
			// is off; the company is the lines' own
			const FRecordset Package = NewPackage(Given.Env().Sudo(), IdIn(Lines.Browse({Lines.Ids().front()}).Sudo(), "company_id"));
			if (!Unpacked.IsEmpty())
			{
				Base::Write(Unpacked, Unpacked.Env().Vals({{"result_package_id", FValue::Ref(Package.Id())}}));
			}
			else
			{
				const FRecordset Going = OutermostGoing(Lines);
				RequireSeen(Going);
				NestWhenDone(Going, Package); // as Odoo: they stand in it once the transfer is done
			}
			Answer = PutInto(Package);
		});
		return Answer;
	}
} // namespace

FRecordset StockEngine::PackagesOn(const FRecordset& Transfer)
{
	// access: which packages these are; who is shown them asks which of them the person sees
	const FRecordset Lines = Base::Search(Transfer.Env().Sudo()["stock.move.line"], FDomain{{.Field = "picking_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Transfer)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}});
	const FRecordset Into = Lines.Mapped("result_package_id") | Transfer.Sudo().Mapped("package_ids");
	const FRecordset All = TreesOf(Into);
	const std::set<st_id> Going = GoingAlong(Into, All, FPackageTrees(All, ENesting::Planned));
	return All.Filtered([&](const FRecordset& Package)
	{ return Going.contains(Package.Id()); });
}

std::string FPackagePicking::PutInPack_Implementation()
{
	RequireMayChangeTransfers(*this);
	EnsureOne();
	const FRecordset Lines = AllLinked(*this, "move_line_ids");
	RequirePlacesSeen(Lines); // before what is picked of them is read
	const FRecordset Picked = Lines.Filtered([](const FRecordset& Line)
	{ return Line.Get("picked").AsBool(); });
	return PackLines(Picked.IsEmpty() ? Lines : Picked);
}

std::string FPackageMoveLine::PutInPack_Implementation()
{
	return PackLines(*this);
}

namespace
{
	// What two lines of a move say alike when they are of the same goods, in the same state of the work.
	constexpr auto SaidOfGoods = std::to_array<std::string_view>({"move_id", "picking_id", "product_id", "location_id", "location_dest_id", "lot_id", "lot_name", "package_id", "result_package_id", "owner_id", "uom_id", "picked", "inspection_result", "expiration_date"});

	// Goods taken out of a package join the line of the same goods that is in none: a line of which a part was packed is one
	// line again. Pieces with serial numbers keep a line each. The moves follow once, when their lines say as much as before
	// again: short in between, one would take its transfer along, and a batch would hear of a change that is none.
	void JoinLoose(const FRecordset& Lines)
	{
		TakeQuantsInIdOrder(Lines.Env(), HeldBy(Lines, 1)); // of all of them, and so of those they join, before the first lets go
		FRecordset Joined = Lines.Browse(std::vector<st_id>{});
		{
			const FFollowingLater Later;
			for (const FRecordset&& Line : Lines)
			{
				if (IsSerial(Line.Sudo().Related("product_id")))
				{
					continue;
				}
				FDomain Alike{{.Field = "id", .OperatorCode = ST_NE, .Value = FValue::Ref(Line.Id())}};
				for (const std::string_view Field : SaidOfGoods)
				{
					Alike = Alike && FDomain{{.Field = Field, .OperatorCode = ST_EQ, .Value = Line.Sudo().Get(Field)}};
				}
				// access: a line of the same move and goods as one the user was asked for, who then writes it in their own name
				const FRecordset Other = Line.Browse(Base::Search(Line.Sudo(), Alike.Limit(1)).Ids());
				if (!Other.IsEmpty())
				{
					const double Together = Other.Get("quantity").AsFloat() + Line.Get("quantity").AsFloat();
					Base::Unlink(Line); // lets go first of what the other is to hold
					Base::Write(Other, Other.Env().Vals({{"quantity", FValue(Together)}}));
					Joined = Joined | Other;
				}
			}
		}
		FollowChangedLines(AllLinked(Joined.Exists(), "move_id")); // one joined may have joined another itself
	}
} // namespace

std::string FPackageMoveLine::TakeOutOfPack_Implementation()
{
	RequirePlacesSeen(*this);
	RequireMayChange(*this);
	InBatchedStep(Env(), [&]
	{
		LockTransfersThenMoves(AllLinked(*this, "move_id"));
		Base::Write(*this, Env().Vals({{"result_package_id", FValue()}}));
		JoinLoose(*this);
	});
	return LOCTEXT("TakenOutOfPackage", "These go into no package now.").ToString();
}

// Each is at the same place, or empty; the new one is there then (FollowNesting).
std::string FStockPackage::PutInPack_Implementation()
{
	RequireMayChange(*this);
	std::string Answer;
	Env().Atomic([&]
	{
		const std::vector<st_id> Companies = Sudo().Mapped("company_id").Ids();
		const FRecordset Package = NewPackage(Env(), Companies.empty() ? Env().Company().Id() : Companies.front());
		Base::Write(*this, Env().Vals({{"parent_package_id", FValue::Ref(Package.Id())}}));
		Answer = PutInto(Package);
	});
	return Answer;
}

// ---- unpacking ----

namespace
{
	// A move for each quant, from its place to the same place, its line out of the package.
	FRecordset MovesOutOf(const FRecordset& Package, const FRecordset& Quants)
	{
		const FEnv Env = Package.Env();
		const std::string Reference = FLocText::Format(LOCTEXT("UnpackedReference", "Unpacked {0}"), std::string(Base::DisplayName(Package)));
		std::vector<FVals> Moves;
		std::vector<FVals> Lines;
		for (const FRecordset&& Quant : Quants)
		{
			const st_id Company = IdIn(Quant, "company_id");
			Moves.push_back(Env.Vals({{"reference", std::string_view(Reference)}, {"company_id", FValue::Ref((Company != 0) ? Company : Env.Company().Id())}, {"product_id", Quant.Get("product_id")}, {"uom_id", FValue::Ref(IdIn(Quant.Related("product_id"), "uom_id"))}, {"product_uom_qty", Quant.Get("quantity")}, {"location_id", Quant.Get("location_id")}, {"location_dest_id", Quant.Get("location_id")}, {"date", FValue(Now())}}));
		}
		const FRecordset Made = Env["stock.move"].CreateMany(Moves);
		const std::vector<st_id> Ids = Made.Ids();
		size_t At = 0;
		for (const FRecordset&& Quant : Quants)
		{
			FVals Line = LineFor(Made.Browse({Ids.at(At)}), Quant, Quant.Get("quantity").AsFloat());
			++At;
			Line.Set("location_dest_id", Quant.Get("location_id")); // nothing is put away: it stays where it is
			Line.Set("picked", true);
			Lines.push_back(Line);
		}
		Env["stock.move.line"].CreateMany(Lines);
		return Made;
	}
} // namespace

// Odoo's unpack. What others hold back of it is let go of and held again of the same stock, now in no package.
bool FStockPackage::Unpack_Implementation()
{
	RequireMayChange(*this);
	RequireSeen(AllLinked(*this, "location_id"));
	Env().Atomic([&]
	{
		const FRecordset Kept = LockPackageTrees(*this);
		if (!Sudo().Filtered([](const FRecordset& Package)
		{ const FRecordset Place = Package.Related("location_id"); return !Place.IsEmpty() && !KeepsStock(Place); }).IsEmpty())
		{
			throw FError(LOCTEXT("UnpackAway", "A package that was sent away is not unpacked here: receive it back first."));
		}
		const FRecordset Inside = Kept.Filtered([&](const FRecordset& Package)
		{ return Contains(IdIn(Package, "parent_package_id")); });
		Base::Write(Env()["stock.package"].Browse(Inside.Ids()), Env().Vals({{"parent_package_id", FValue()}}));
		FRecordset Moves = Env()["stock.move"];
		for (const FRecordset& Package : *this)
		{
			const FRecordset Quants = Base::Search(Env().Sudo()["stock.quant"], FDomain{{.Field = "package_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Package.Id())}, {.Field = "quantity", .OperatorCode = ST_GE, .Value = QuantityStep / 2}});
			Moves = Moves | MovesOutOf(Package, Quants);
		}
		if (!Moves.IsEmpty())
		{
			Cast<FStockMove>(Moves).ActionDone(false);
		}
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

#undef LOCTEXT_NAMESPACE
