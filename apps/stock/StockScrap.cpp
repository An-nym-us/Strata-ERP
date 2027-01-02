// Scrapping goods: what a scrap starts with, what it may name, and the done move that takes the goods out of stock.
#include "StockScrap.h"
#include "StockCompany.h"
#include "StockDocumentParts.h"
#include "StockSteps.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockEngineParts.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr auto ScrapLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"company_id", "res.company"}, {"product_id", "product.product"}, {"lot_id", "stock.lot"}, {"package_id", "stock.package"}, {"owner_id", "res.partner"}, {"location_id", "stock.location"}, {"scrap_location_id", "stock.location"}, {"picking_id", "stock.picking"}});

	// Where goods are scrapped from: where the transfer they were found in keeps them (what is done lies where it went),
	// else the stock of the company's first warehouse. None when the user sees neither.
	FValue PlaceToScrapFrom(const FEnv& Env, const FRecordset& Transfer, const FRecordset& Company)
	{
		if (!Transfer.IsEmpty())
		{
			const FRecordset Place = Transfer.Related(StateOf(Transfer) == "done" ? "location_dest_id" : "location_id").Seen();
			if (!Place.IsEmpty() && KeepsStock(Place))
			{
				return FValue::Ref(Place.Id());
			}
		}
		const FRecordset Warehouse = Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}}.Limit(1));
		return Warehouse.IsEmpty() ? FValue() : Warehouse.Get("lot_stock_id");
	}
	// The transfer a new scrap is told of, as far as the user may see it.
	FRecordset TransferNamed(const FEnv& Env, const FValue& Named)
	{
		const FRecordset Transfers = Env["stock.picking"];
		return Named.IsNull() ? Transfers.Browse(std::vector<st_id>{}) : Transfers.Browse({Named.AsInt()}).Seen();
	}

	// What a scrap made without it gets: the transfer's company and name, the product's unit, the places.
	void FillScrap(const FEnv& Env, FVals& Vals)
	{
		const auto Lacks = [&Vals](std::string_view Field)
		{ return !Vals.Has(Field); };
		const FRecordset Transfer = TransferNamed(Env, Vals.Has("picking_id") ? Vals.Get("picking_id") : Env.Context("default_picking_id"));
		if (Lacks("company_id"))
		{
			Vals.Set("company_id", Transfer.IsEmpty() ? FValue::Ref(Env.Company().Id()) : Transfer.Get("company_id"));
		}
		if (Lacks("origin") && !Transfer.IsEmpty())
		{
			Vals.Set("origin", Transfer.Get("name"));
		}
		if (Lacks("uom_id") && Vals.Has("product_id") && !Vals.Get("product_id").IsNull())
		{
			Vals.Set("uom_id", Env["product.product"].Browse({Vals.Get("product_id").AsInt()}).Get("uom_id"));
		}
		const FRecordset Company = Env["res.company"].Browse({Vals.Get("company_id").AsInt()});
		if (Lacks("location_id"))
		{
			Vals.Set("location_id", PlaceToScrapFrom(Env, Transfer, Company));
		}
		if (Lacks("scrap_location_id"))
		{
			Vals.Set("scrap_location_id", FValue::Ref(Stock::ScrapPlaceOf(Company).Id()));
		}
	}

	// The number, the state, the move and the date are the validation's, whoever asks.
	void RefuseWhatValidationSets(const FEnv& Env, const FVals& Vals)
	{
		for (const std::string_view Field : {"name", "state", "move_id", "date_done"})
		{
			if (Vals.Has(Field) && !Env.IsSudo())
			{
				throw FError(LOCTEXT("ScrapSetByValidation", "The number, status, move and date of a scrap are set when it is validated."));
			}
		}
	}
	void RefuseDoneScraps(const FRecordset& Scraps, const FLocText& Words)
	{
		if (!Scraps.Sudo().Filtered([](const FRecordset& Scrap)
		{ return StateOf(Scrap) == "done"; })
		         .IsEmpty())
		{
			throw FError(Words);
		}
	}
	constexpr FLocText DoneScrapStays = LOCTEXT("DoneScrapStays", "A scrap that is done is not changed or deleted: its goods have left the stock.");

	void RequireScrappable(const FRecordset& Scrap)
	{
		if (IsAboutZero(RoundTo(InProductUnit(Scrap, Scrap.Get("scrap_qty").AsFloat()), QuantityStep)))
		{
			throw FError(LOCTEXT("NothingToScrap", "You can only scrap a quantity above zero."));
		}
		if (!KeepsStock(Scrap.Related("location_id")) || Scrap.Related("scrap_location_id").Get("usage").AsStr() != "inventory")
		{
			throw FError(LOCTEXT("ScrapPlaces", "Goods are scrapped from a place that keeps stock, to a location of type \"Inventory Loss\"."));
		}
	}
	// The goods the document takes out of stock.
	FGoodsMoved GoodsOf(const FRecordset& Scrap)
	{
		FGoodsMoved Goods;
		Goods.From = KeyOfQuant(Scrap);
		Goods.To = IdIn(Scrap, "scrap_location_id");
		Goods.Unit = IdIn(Scrap, "uom_id");
		Goods.Company = IdIn(Scrap, "company_id");
		Goods.Quantity = Scrap.Get("scrap_qty").AsFloat();
		Goods.Reference = Scrap.Get("name").AsStr();
		Goods.Origin = Scrap.Get("origin").AsStr();
		Goods.OriginModel = "stock.scrap";
		Goods.OriginId = Scrap.Id();
		return Goods;
	}
} // namespace

FValue FStockScrap::DefaultPlace_Implementation()
{
	return PlaceToScrapFrom(Env(), TransferNamed(Env(), Env().Context("default_picking_id")), Env().Company());
}
FValue FStockScrap::DefaultScrapPlace_Implementation()
{
	return FValue::Ref(Stock::ScrapPlaceOf(Env().Company()).Id());
}

void FStockScrap::OnchangeProduct_Implementation()
{
	for (const FStockScrap& Scrap : *this)
	{
		Scrap.UomId = Scrap.Mapped("product_id.uom_id");
		if (IdIn(Scrap.Related("lot_id"), "product_id") != IdIn(Scrap, "product_id"))
		{
			Scrap.LotId = FRecordset();
		}
	}
}

void FStockScrap::OnchangePicking_Implementation()
{
	for (const FStockScrap& Scrap : *this)
	{
		const FRecordset Transfer = Scrap.Related("picking_id").Seen();
		if (Transfer.IsEmpty())
		{
			continue;
		}
		Scrap.CompanyId = Transfer.Related("company_id");
		Scrap.Origin = Transfer.Get("name").AsStr();
		Scrap.LocationId = Env()["stock.location"].Browse({PlaceToScrapFrom(Env(), Transfer, Transfer.Related("company_id")).AsInt()});
	}
}

void FStockScrap::OnchangeCompany_Implementation()
{
	for (const FStockScrap& Scrap : *this)
	{
		const FRecordset Company = Scrap.Related("company_id");
		if (!Company.IsEmpty())
		{
			Scrap.ScrapLocationId = Stock::ScrapPlaceOf(Company);
			Scrap.LocationId = Env()["stock.location"].Browse({PlaceToScrapFrom(Env(), Scrap.Related("picking_id").Seen(), Company).AsInt()});
		}
	}
}

FRecordset FStockScrap::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	RefuseWhatValidationSets(Env(), Vals);
	TakeStartingLinks(*this, Vals, ScrapLinks);
	FillScrap(Env(), Vals);
	return Super(Vals);
}

bool FStockScrap::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RefuseWhatValidationSets(Env(), Vals);
	RequireGivenSeen(Env(), Vals, ScrapLinks);
	if (Env().IsSudo())
	{
		return Super(Vals);
	}
	RequireSeen(*this); // one not seen is answered as one not there, not as one done
	bool bDone = false;
	Env().Atomic([&]
	{
		Sudo().LockForChange(); // one validated meanwhile is not changed
		for (const std::string_view Field : {"origin", "company_id", "product_id", "uom_id", "scrap_qty", "lot_id", "package_id", "owner_id", "location_id", "scrap_location_id", "picking_id"})
		{
			if (Vals.Has(Field)) // the reasons, the chatter and the activities of a done one stay open
			{
				RefuseDoneScraps(*this, DoneScrapStays);
			}
		}
		bDone = Super(Vals);
	});
	return bDone;
}

namespace
{
	// Asks the rules that supply its place for as much as each document scrapped: a need where the goods were (StockSteps.h).
	// A place nothing supplies refuses the whole step, which says so.
	void ReplaceScrapped(const FRecordset& Scraps)
	{
		std::vector<FVals> Needs;
		for (const FRecordset&& Scrap : Scraps)
		{
			const FValue Place = Scrap.Get("location_id");
			Needs.push_back(Scrap.Env().Vals({{"product_id", Scrap.Get("product_id")}, {"product_uom_qty", Scrap.Get("scrap_qty")}, {"uom_id", Scrap.Get("uom_id")}, {"location_id", Place}, {"location_dest_id", Place}, {"company_id", Scrap.Get("company_id")}, {"date", FValue(Now())}, {"origin", Scrap.Get("name")}, {"origin_model", "stock.scrap"}, {"origin_id", FValue(Scrap.Id())}}));
		}
		if (!Needs.empty())
		{
			Scraps.Env()["stock.move"].CreateMany(Needs).Call(Stock::FulfilNeeds);
		}
	}
} // namespace

bool FStockScrap::RefuseUnlink_Implementation(FSuper Super)
{
	RequireSeen(*this);
	bool bDone = false;
	Env().Atomic([&]
	{
		Sudo().LockForChange();
		RefuseDoneScraps(*this, DoneScrapStays);
		bDone = Super();
	});
	return bDone;
}

// The document first, then the engine's own order: two who press the button at once scrap the goods once, the second
// being told that it is done. Stock below zero is refused by the engine, and nothing of the step stays.
FVals FScrapTransfer::ScrapGoods_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	RequireMayChange(*this); // as for validating what is written in the window
	const std::string Stands(Get("state").AsStr());
	if (Stands == "draft" || Stands == "cancel")
	{
		throw FError(LOCTEXT("ScrapNeedsGoods", "This transfer has no goods to scrap: it is a draft or was cancelled."));
	}
	return Env().Vals({{"type", "ir.actions.act_window"}, {"name", Env().Hold(LOCTEXT("ScrapWindow", "Scrap").ToString())}, {"res_model", "stock.scrap"}, {"view_mode", "form"}, {"target", "new"}, {"default_picking_id", FValue::Ref(Id())}});
}

FVals FStockScrap::ActionValidate_Implementation()
{
	RequireSeen(*this);
	CheckAccess(EPerm::Write);
	RequireMayChange(AllLinked(*this, "picking_id")); // the goods are its, and it is told of them
	Env().Atomic([&]
	{
		Sudo().LockForChange();
		RequireSeen(*this); // as they are now: one may have been given to another company meanwhile
		RefuseDoneScraps(*this, LOCTEXT("ScrapIsDone", "This was scrapped already."));
		std::vector<FGoodsMoved> Goods;
		for (const FRecordset& Scrap : *this)
		{
			RequireScrappable(Scrap);
			RequireLotOfProduct(Scrap);
			// access: the number is the system's to set; the user's right to change the document was asked above
			Base::Write(Scrap.Sudo(), Env().Vals({{"name", Stock::NextScrapNumber(Scrap.Related("company_id"))}}));
			Goods.push_back(GoodsOf(Scrap));
		}
		const FRecordset Moves = MakeMovesOfGoods(Env(), Goods);
		Cast<FStockMove>(Moves).ActionDone(false);
		for (uint32_t Index = 0; Index < Num(); ++Index)
		{
			const FRecordset Scrap = (*this)[Index];
			// access: as the number above
			Base::Write(Scrap.Sudo(), Env().Vals({{"state", "done"}, {"date_done", FValue(Now())}, {"move_id", FValue::Ref(Moves[Index].Id())}}));
			const FRecordset Transfer = Scrap.Related("picking_id");
			if (!Transfer.IsEmpty())
			{
				PostNote(Transfer, FLocText::Format(LOCTEXT("ScrapNote", "{0} scrapped: {1}"), std::string(Scrap.Related("product_id").Get("name").AsStr()), std::string(Scrap.Get("name").AsStr())));
			}
		}
		ReplaceScrapped(Filtered([](const FRecordset& Scrap)
		{ return Scrap.Get("should_replenish").AsBool(); }));
	});
	return Env().Vals({});
}

#undef LOCTEXT_NAMESPACE
