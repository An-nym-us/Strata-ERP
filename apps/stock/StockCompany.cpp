// Each company's warehouse, its places for what is lost and scrapped, and its numbering of scraps: made, found and
// deleted with it.
#include "StockCompany.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <array>
#include <string>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// A place of a company: the field that holds it and its name.
	struct FCompanyPlace
	{
		const char* Field;
		const char* Name;
	};
	constexpr std::array<FCompanyPlace, 2> CompanyPlaces{{{.Field = "inventory_loss_location_id", .Name = "Inventory adjustment"}, {.Field = "scrap_location_id", .Name = "Scrap"}}};

	constexpr const char* ScrapNumbering = "stock.scrap"; // the code of each company's sequence of scraps

	// The numberings of these companies' scraps, archived ones too.
	FRecordset ScrapSequencesOf(const FRecordset& Companies)
	{
		return Base::Search(Companies.Env().Sudo()["ir.sequence"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = ScrapNumbering}, {.Field = "company_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Companies)}}.WithArchived());
	}

	// The company's first warehouse, of its name and with the short name a person's would get: without one a receipt has no
	// operation type to be of. None is made where there is one, archived too: somebody chose to work without it.
	void MakeFirstWarehouse(const FEnv& System, const FRecordset& Company)
	{
		const FValue Own = FValue::Ref(Company.Id());
		if (Base::Search(System["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Own}}.WithArchived().Limit(1)).IsEmpty())
		{
			const FContextScope InIt = System.WithCompany(Company); // whose short names are asked for the next one
			Base::Create(System["stock.warehouse"], System.Vals({{"name", Company.Get("name")}, {"company_id", Own}, {"active", true}}));
		}
	}

	// access: the system makes them, as the app's own: whoever made the company was allowed to (asked by its create).
	void MakeWhatIsMissing(const FRecordset& Companies)
	{
		const FEnv System = Companies.Env().Sudo();
		for (const FRecordset&& Company : Companies.Sudo())
		{
			const FValue Own = FValue::Ref(Company.Id());
			FVals Links = System.Vals({});
			for (const FCompanyPlace& Place : CompanyPlaces)
			{
				if (Company.Get(Place.Field).IsNull())
				{
					Links.Set(Place.Field, FValue::Ref(Base::Create(System["stock.location"], System.Vals({{"name", Place.Name}, {"usage", "inventory"}, {"company_id", Own}, {"location_id", FValue::Ref(System.Ref("stock.stock_location_locations_virtual").Id())}})).Id()));
				}
			}
			Base::Write(Company, Links);
			if (ScrapSequencesOf(Company).IsEmpty())
			{
				Base::Create(System["ir.sequence"], System.Vals({{"name", std::string(Company.Get("name").AsStr()) + " Scrap"}, {"code", ScrapNumbering}, {"prefix", "SP/"}, {"padding", 5}, {"company_id", Own}}));
			}
			MakeFirstWarehouse(System, Company);
		}
	}

	// What of these companies would be everybody's without them, and is no part of a warehouse: it is not deleted unasked.
	// A model whose company may be none is named here or deleted below: the test "nothing of a deleted company" asks each.
	void RefuseWhileTheyKeepGoods(const FEnv& System, const FValue& Companies)
	{
		for (const char* Model : {"product.product", "stock.quant", "stock.lot", "stock.package", "stock.package.type", "stock.storage.category"})
		{
			if (!Base::Search(System[Model], FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Companies}}.WithArchived().Limit(1)).IsEmpty())
			{
				throw FError(LOCTEXT("CompanyKeepsGoods", "A company with products, stock, lots, packages, package types or storage categories of its own is archived, not deleted: without it they would be everybody's."));
			}
		}
	}

	// Deletes the warehouses of these companies with all that was made for them, and every place of theirs. Where goods ever
	// moved, the transfers and the stock refuse it, and all of it stays.
	// review: whatever of a company links to its places, operation types or routes with less than a refusal.
	void DeleteWhatIsOf(const FRecordset& Companies)
	{
		const FEnv System = Companies.Env().Sudo();
		const FContextScope Archived = System.WithContext({{"active_test", false}});
		const FValue These = FValue::Ids(Companies); // kept by the environment while the searches run
		RefuseWhileTheyKeepGoods(System, These);
		const auto Of = [&](const char* Model)
		{ return Base::Search(System[Model], FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = These}}); };
		const FRecordset Warehouses = Of("stock.warehouse");
		const FRecordset Types = Of("stock.picking.type");
		const FRecordset Places = Of("stock.location");
		// The numbers of their operations too, but not of an operation that counts with somebody else's.
		const FRecordset Numberings = Base::Search(System["ir.sequence"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Types.Mapped("sequence_id"))}, {.Field = "company_id", .OperatorCode = ST_IN, .Value = These}}) | ScrapSequencesOf(Companies);
		// What links to a place is let go first: neither can be deleted while the other names it.
		FVals NoPlaces = System.Vals({{"internal_transit_location_id", FValue()}});
		FVals NoLinks = System.Vals({});
		for (const FCompanyPlace& Place : CompanyPlaces)
		{
			NoPlaces.Set(Place.Field, FValue());
		}
		for (const char* Link : {"view_location_id", "lot_stock_id", "wh_input_stock_loc_id", "wh_qc_stock_loc_id", "wh_output_stock_loc_id", "wh_pack_stock_loc_id", "wh_reject_stock_loc_id"})
		{
			NoLinks.Set(Link, FValue());
		}
		Base::Write(Companies, NoPlaces);
		Base::Write(Warehouses, NoLinks);
		Base::Unlink(Of("stock.putaway.rule"));
		Base::Unlink(Of("stock.rule"));
		Base::Unlink(Of("stock.route"));
		Base::Unlink(Types);
		Base::Unlink(Places);
		Base::Unlink(Warehouses);
		Base::Unlink(Numberings);
	}

	// access: which place a company uses is no secret from who works for it: every loss and scrap of theirs names it.
	FRecordset OwnOrShared(const FRecordset& Company, const char* Field)
	{
		const FRecordset Own = Company.Sudo().Related(Field);
		return Company.Env()["stock.location"].Browse({Own.IsEmpty() ? Company.Env().Sudo().Ref("stock.stock_location_inventory").Id() : Own.Id()});
	}
} // namespace

FRecordset Stock::LossPlaceOf(const FRecordset& Company)
{
	return OwnOrShared(Company, "inventory_loss_location_id");
}
FRecordset Stock::ScrapPlaceOf(const FRecordset& Company)
{
	return OwnOrShared(Company, "scrap_location_id");
}
std::string Stock::NextScrapNumber(const FRecordset& Company)
{
	// access: the number of a scrap whose document the user was asked for; the sequence itself is not shown.
	const FRecordset Numbering = ScrapSequencesOf(Company);
	if (Numbering.IsEmpty())
	{
		throw FError(LOCTEXT("NoScrapNumbering", "The numbering of scraps was deleted for this company: an administrator makes a sequence with the code \"stock.scrap\" again."));
	}
	return Cast<FIrSequence>(Numbering[0]).NextById();
}

void FStockCompany::CheckStockPlaces_Implementation()
{
	for (const FRecordset&& Company : Sudo())
	{
		for (const FCompanyPlace& Field : CompanyPlaces)
		{
			const FRecordset Place = Company.Related(Field.Field);
			if (Place.IsEmpty())
			{
				continue;
			}
			const FRecordset Owner = Place.Related("company_id");
			if (Place.Get("usage").AsStr() != "inventory" || (!Owner.IsEmpty() && Owner.Id() != Company.Id()))
			{
				throw FError(LOCTEXT("CompanyPlaceKind", "What a company loses or scraps goes to a location of type \"Inventory Loss\", of that company or of none."));
			}
		}
	}
}

FRecordset FStockCompany::MakePlacesOnCreate_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made;
	Env().Atomic([&]
	{
		Made = Super(Vals);
		MakeWhatIsMissing(Made);
	});
	return Made;
}

bool FStockCompany::DeletePlacesOnUnlink_Implementation(FSuper Super)
{
	bool bDone = false;
	Env().Atomic([&]
	{
		// access: the user's right to delete the companies is asked first; what is of them goes as the system. One that is not
		// there is left to the deletion itself: who may delete none is told nothing of which there are.
		CheckAccess(EPerm::Unlink);
		DeleteWhatIsOf(Sudo().Exists());
		bDone = Super();
	});
	return bDone;
}

void FStockCompany::MakeMissingPlaces_Implementation()
{
	MakeWhatIsMissing(Base::Search(Env()["res.company"], FDomain().WithArchived()));
}

#undef LOCTEXT_NAMESPACE
