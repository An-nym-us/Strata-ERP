// Moving stock on the spot and saying how much there is (StockRelocate.h). Neither writes a quant: the first makes done
// moves by the engine's own steps, the second a count, which does.
#include "StockRelocate.h"
#include "StockCount.h"
#include "StockCountParts.h"
#include "StockDocumentParts.h"
#include "StockEngineParts.h"
#include "StockLoose.h"
#include "StockPackageParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"

#include <array>
#include <cmath>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr auto RelocationLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"quant_ids", "stock.quant"}, {"company_id", "res.company"}, {"dest_location_id", "stock.location"}, {"dest_package_id", "stock.package"}});
	constexpr auto QuantityLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"product_id", "product.product"}, {"location_id", "stock.location"}, {"lot_id", "stock.lot"}, {"package_id", "stock.package"}, {"owner_id", "res.partner"}});

	// Stock that can be moved: there is some of each, all at places of one company.
	void RequireMovable(const FRecordset& Quants)
	{
		const FRecordset Read = Quants.Sudo();
		const FRecordset Company = Read.Mapped("company_id");
		const bool bSound = !Read.IsEmpty() && Company.Num() == 1 && Read.Filtered([](const FRecordset& Quant)
		{ return Quant.Get("company_id").IsNull() || Quant.Get("quantity").AsFloat() < QuantityStep / 2 || !KeepsStock(Quant.Related("location_id")); })
		                                                                 .IsEmpty();
		if (!bSound)
		{
			throw FError(LOCTEXT("NotMovable", "Only stock that is there, at places of one company, can be moved to another place in one step."));
		}
	}

	// The packages some of the stock is in, but not all they hold, with what is in the packages inside them.
	// access: as the system: a package is opened whoever may see the rest of it; its name is told by NameForUser
	std::set<st_id> PackagesOpened(const FRecordset& Quants)
	{
		const FRecordset Packages = Quants.Sudo().Mapped("package_id");
		std::set<st_id> Opened;
		if (Packages.IsEmpty())
		{
			return Opened;
		}
		const FRecordset Left = Base::Search(Quants.Sudo(), FDomain{{.Field = "package_id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ids(Packages)}, {.Field = "quantity", .OperatorCode = ST_NE, .Value = 0.0}, {.Field = "id", .OperatorCode = ST_NOT_IN, .Value = FValue::Ids(Quants)}});
		for (const FRecordset&& Inside : Left.Mapped("package_id"))
		{
			for (FRecordset Around = Inside; !Around.IsEmpty(); Around = Around.Related("parent_package_id"))
			{
				Opened.insert(Around.Id());
			}
		}
		std::erase_if(Opened, [&](st_id Package)
		{ return !Packages.Contains(Package); });
		return Opened;
	}

	// Where it goes is a place of the company that keeps stock, and the package is empty or there already.
	void RequireDestination(const FRecordset& Question, const FRecordset& Quants)
	{
		const FRecordset Read = Question.Sudo();
		const FRecordset Place = Read.Related("dest_location_id");
		const FRecordset Package = Read.Related("dest_package_id");
		const st_id Company = Quants.Sudo().Mapped("company_id").Id();
		if (Place.IsEmpty() && Package.IsEmpty())
		{
			throw FError(LOCTEXT("SayWhereTo", "Say where it goes: to a place, into a package, or both."));
		}
		if (!Place.IsEmpty() && (Place.Get("usage").AsStr() != "internal" || IdIn(Place, "company_id") != Company))
		{
			throw FError(LOCTEXT("PlaceOfCompany", "Stock is moved this way between its own company's places alone."));
		}
		const FRecordset Places = Quants.Sudo().Mapped("location_id");
		if (Place.IsEmpty() && Places.Num() > 1)
		{
			throw FError(LOCTEXT("OnePlaceForPackage", "What lies at several places goes into one package only at one of them: say at which."));
		}
		const st_id There = Place.IsEmpty() ? Places.Id() : Place.Id();
		const bool bElsewhere = !Package.IsEmpty() && IdIn(Package, "location_id") != 0 && IdIn(Package, "location_id") != There;
		if (bElsewhere || (!Package.IsEmpty() && IdIn(Package, "company_id") != 0 && IdIn(Package, "company_id") != Company))
		{
			throw FError(FLocText::Format(LOCTEXT("RelocatePackageElsewhere", "Package \"{0}\" is not at that place: choose an empty one, or one that is there."), NameForUser(Question.Env(), Package)));
		}
	}

	// The goods of each quant on their way; those already where they are to go stay out.
	std::vector<FGoodsMoved> GoodsMoved(const FRecordset& Question, const FRecordset& Quants)
	{
		const FRecordset Read = Question.Sudo();
		const st_id Place = IdIn(Read, "dest_location_id");
		const st_id Package = IdIn(Read, "dest_package_id");
		const std::string Reason(Read.Get("message").AsStr());
		const std::set<st_id> Opened = PackagesOpened(Quants);
		std::vector<FGoodsMoved> Goods;
		for (const FRecordset&& Quant : Quants.Sudo())
		{
			const FQuantKey From = KeyOfQuant(Quant);
			const st_id Kept = Opened.contains(From.Package) ? 0 : From.Package;
			FGoodsMoved One{.From = From, .To = Place != 0 ? Place : From.Location, .ToPackage = Package != 0 ? Package : Kept, .Unit = IdIn(Quant.Related("product_id"), "uom_id"), .Company = IdIn(Quant, "company_id"), .Quantity = Quant.Get("quantity").AsFloat(), .Reference = Reason.empty() ? LOCTEXT("Relocated", "Quantity Relocated").ToString() : Reason};
			if (One.To != From.Location || One.ToPackage != From.Package)
			{
				Goods.push_back(std::move(One));
			}
		}
		return Goods;
	}
} // namespace

// ---- to another place ----

FRecordset FStockQuantRelocate::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, RelocationLinks);
	return Super(Vals);
}

bool FStockQuantRelocate::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, RelocationLinks);
	return Super(Vals);
}

void FStockQuantRelocate::ComputeChosen_Implementation()
{
	for (const FStockQuantRelocate& Question : *this)
	{
		Question.ChosenIds = Question.Related("quant_ids");
	}
}

void FStockQuantRelocate::ComputeOpenedPackages_Implementation()
{
	for (const FStockQuantRelocate& Question : *this)
	{
		std::string Names;
		for (const st_id Package : PackagesOpened(Question.Related("quant_ids")))
		{
			Names += (Names.empty() ? "" : ", ") + NameForUser(Env(), Env().Sudo()["stock.package"].Browse({Package}));
		}
		Question.OpenedPackages = Names;
	}
}

void FStockQuantRelocate::Relocate_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	StockCounting::RequireAdministrator(Env());
	const FRecordset Quants = Env()["stock.quant"].Browse(Sudo().Related("quant_ids").Ids()); // all of them: one no longer seen is refused, not left out
	RequireSeen(Quants);
	RequireSeen(Env()["stock.location"].Browse(Sudo().Related("dest_location_id").Ids()));
	Env().Atomic([&]
	{
		RequireMovable(Quants);
		LockPackageTrees(Quants.Sudo().Mapped("package_id") | Sudo().Related("dest_package_id")); // before the quants, as everywhere (the order at the top of StockEngine.cpp)
		RequireDestination(*this, Quants);
		FQuantChanges Taken;
		for (const FRecordset&& Quant : Quants.Sudo())
		{
			Taken[KeyOfQuant(Quant)];
		}
		TakeQuantsInIdOrder(Env(), Taken);
		RequireMovable(Quants); // as much as there is now: some may have left while they were waited for
		const std::vector<FGoodsMoved> Goods = GoodsMoved(*this, Quants);
		if (!Goods.empty())
		{
			Cast<FStockMove>(MakeMovesOfGoods(Env(), Goods)).ActionDone(false);
		}
	});
}

FVals FRelocateQuant::AskWhereTo_Implementation()
{
	RequireSeen(*this);
	StockCounting::RequireAdministrator(Env());
	RequireMovable(*this);
	const st_id Question = Base::Create(Env()["stock.quant.relocate"], Env().Vals({{"quant_ids", FValue::Ids(*this)}, {"company_id", FValue::Ref(Sudo().Mapped("company_id").Id())}})).Id();
	return Env().Vals({{"type", "ir.actions.act_window"}, {"name", Env().Hold(LOCTEXT("RelocateTitle", "Move to Another Place").ToString())}, {"res_model", "stock.quant.relocate"}, {"view_mode", "form"}, {"target", "new"}, {"res_id", Question}});
}

// ---- how much there is ----

namespace
{
	// How much there is of the goods a question or a quant names, as its reader may see it and as a count would compare it.
	// `Lot`: the one its goods are of.
	double OnHandOf(const FRecordset& Named, st_id Lot)
	{
		const FRecordset Read = Named.Sudo(); // the package may be kept from the reader by a switch: it is only looked for
		const FQuantKey Goods = AsShown({.Product = IdIn(Read, "product_id"), .Location = IdIn(Read, "location_id"), .Lot = Lot, .Package = IdIn(Read, "package_id"), .Owner = IdIn(Read, "owner_id")}, UsesPackages(Named.Env()));
		const StockCounting::FOnHand Stock = StockCounting::OnHand(Named.Env(), FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Goods.Product)}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Goods.Location)}});
		const auto Found = Stock.find(Goods);
		return Found == Stock.end() ? 0.0 : Found->second;
	}
	// Whose count it is: the place's company, or the user's own for a place of none.
	FValue CompanyOfCount(const FRecordset& Question)
	{
		const FValue OfPlace = Question.Sudo().Related("location_id").Get("company_id");
		return OfPlace.IsNull() ? FValue::Ref(Question.Env().Company().Id()) : OfPlace;
	}
	// The lot a question names, by itself or by a number that is known already, as its count will take it; 0 for none and
	// for a new one.
	st_id LotNamed(const FRecordset& Question)
	{
		const FRecordset Read = Question.Sudo();
		const st_id Chosen = IdIn(Read, "lot_id");
		const FValue Number = Read.Get("lot_name");
		if (Chosen != 0 || Number.IsNull() || Number.AsStr().empty())
		{
			return Chosen;
		}
		return StockCounting::LotNumbered(Question.Env(), Number, Read.Get("product_id"), CompanyOfCount(Question)).Id();
	}
	// Whether the new quantity is one the person typed: it was before, or it is not the one they were shown. The form may
	// ask about other goods before it was told that a number was typed, so both are looked at.
	bool IsNumberTyped(const FRecordset& Question)
	{
		return Question.Get("quantity_typed").AsBool() || std::abs(Question.Get("new_quantity").AsFloat() - Question.Get("quantity").AsFloat()) >= QuantityStep / 2;
	}
	// The window that asks how much there is of a product, for whoever may make the count it becomes. It begins with what is on
	// hand (OnchangeGoods).
	FVals QuantityWindow(const FEnv& Env, const FValue& Product)
	{
		Env["stock.count"].CheckAccess(EPerm::Create);
		return Env.Vals({{"type", "ir.actions.act_window"}, {"name", Env.Hold(LOCTEXT("QuantityTitle", "Update Quantity").ToString())}, {"res_model", "stock.change.product.qty"}, {"view_mode", "form"}, {"target", "new"}, {"default_product_id", Product}});
	}
} // namespace

FValue FStockChangeQuantity::DefaultPlace_Implementation()
{
	const FRecordset Warehouse = Base::Search(Env()["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env().Company().Id())}}.Limit(1));
	return Warehouse.IsEmpty() ? FValue() : Warehouse.Get("lot_stock_id");
}

FRecordset FStockChangeQuantity::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, QuantityLinks);
	return Super(Vals);
}

bool FStockChangeQuantity::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, QuantityLinks);
	return Super(Vals);
}

void FStockChangeQuantity::OnchangeGoods_Implementation()
{
	for (const FStockChangeQuantity& Question : *this)
	{
		const bool bTyped = IsNumberTyped(Question);
		const double There = OnHandOf(Question, LotNamed(Question));
		Question.OnHand = There;
		Question.IsTyped = bTyped;
		if (!bTyped)
		{
			Question.NewQuantity = There;
		}
	}
}

void FStockChangeQuantity::OnchangeNumber_Implementation()
{
	for (const FStockChangeQuantity& Question : *this)
	{
		Question.IsTyped = IsNumberTyped(Question);
	}
}

namespace
{
	// Refuses when stock is not what the person saw as they gave their number: they counted something else. `Line` is the
	// count's, which holds what its difference is taken from; what moves after it was written changes nothing about that.
	void RequireStoodStill(const FRecordset& Question, const FRecordset& Line)
	{
		const double Shown = Question.Sudo().Get("quantity").AsFloat();
		const double There = Line.Sudo().Get("stock_when_counted").AsFloat();
		if (std::abs(Shown - There) >= QuantityStep / 2)
		{
			throw FError(FLocText::Format(LOCTEXT("MovedMeanwhile", "Stock was moved while you were at it: {0} were on hand when you gave your number, and {1} are now. Close this window, look again and say how much there is."), Shown, There));
		}
	}
} // namespace

std::string FStockChangeQuantity::ChangeQuantity_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	const FRecordset Read = Sudo();
	const FRecordset Place = Read.Related("location_id");
	RequireSeen(Env()["stock.location"].Browse({Place.Id()}));
	const FValue Company = CompanyOfCount(*this);
	std::string Said;
	Env().Atomic([&]
	{
		// The user's own right to count, in that company, is asked here, and of the line everything a count asks.
		const FRecordset Count = Base::Create(Env()["stock.count"], Env().Vals({{"company_id", Company}, {"warehouse_id", Place.Get("warehouse_id")}, {"kind", "spot"}, {"location_ids", FValue::Ids({Place.Id()})}, {"product_ids", FValue::Ids({IdIn(Read, "product_id")})}}));
		StockCounting::Begin(Count, {});
		FVals Line = Env().Vals({{"count_id", FValue::Ref(Count.Id())}, {"location_id", FValue::Ref(Place.Id())}, {"qty_counted", Read.Get("new_quantity")}});
		for (const std::string_view Field : {"product_id", "lot_id", "lot_name", "package_id", "owner_id"})
		{
			if (!Read.Get(Field).IsNull())
			{
				Line.Set(Field, Read.Get(Field));
			}
		}
		RequireStoodStill(*this, Base::Create(Env()["stock.count.line"], Line));
		Said = Cast<FStockCount>(Count).Finish();
		if (Count.Get("state").AsStr() == "to_approve" && Env().HasGroup(StockCounting::Administrator)) // they would only approve what they just said
		{
			Said = Cast<FStockCount>(Count).Approve();
		}
	});
	return Said;
}

FVals FRelocateQuant::AskHowMuch_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	const FRecordset Read = Sudo(); // the window leaves out what is kept from the user
	FVals Window = QuantityWindow(Env(), Read.Get("product_id"));
	for (const auto& Known : std::to_array<std::pair<std::string_view, std::string_view>>({{"default_location_id", "location_id"}, {"default_lot_id", "lot_id"}, {"default_package_id", "package_id"}, {"default_owner_id", "owner_id"}}))
	{
		Window.Set(Known.first, Read.Get(Known.second));
	}
	return Window;
}

FVals FQuantityOfProduct::AskHowMuch_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	return QuantityWindow(Env(), FValue::Ref(Id()));
}

#undef LOCTEXT_NAMESPACE
