// The places of a contact and the warehouse of a user, one of each in every company (StockPerCompany.h). The rows are read
// and written as the system; what is given is asked of the user first, and what they may not see is not shown them.
#include "StockPerCompany.h"
#include "StockEngineParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <map>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// The rows of these owners in a company.
	FRecordset RowsOf(const FRecordset& Owners, const FRecordset& Company, const char* Model, std::string_view Owner)
	{
		return Base::Search(Owners.Env().Sudo()[Model], FDomain{{.Field = Owner, .OperatorCode = ST_IN, .Value = FValue::Ids(Owners)}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}});
	}

	// Keeps the value of one owner in the company at work.
	void KeepRow(const FRecordset& Owner, const char* Model, std::string_view Link, std::string_view Field, const FValue& Value)
	{
		const FRecordset Row = RowsOf(Owner, Owner.Env().Company(), Model, Link);
		const FEnv System = Owner.Env().Sudo();
		if (!Row.IsEmpty())
		{
			Base::Write(Row, System.Vals({{Field, Value}}));
		}
		else if (!Value.IsNull())
		{
			Base::Create(System[Model], System.Vals({{Link, FValue::Ref(Owner.Id())}, {"company_id", FValue::Ref(Owner.Env().Company().Id())}, {Field, Value}}));
		}
	}

	FRecordset GeneralPlace(const FEnv& Env, bool bVendor)
	{
		return Env["stock.location"].Browse({Env.Sudo().Ref(bVendor ? "stock.stock_location_suppliers" : "stock.stock_location_customers").Id()});
	}

	// One given is one the user sees, of the company at work or of none.
	void RequireOfThisCompany(const FRecordset& Given)
	{
		RequireSeen(Given);
		const st_id Its = Given.Sudo().Related("company_id").Id();
		if (Its != 0 && Its != Given.Env().Company().Id())
		{
			throw FError(LOCTEXT("PerCompanyElsewhere", "This is kept for the company you work in now: choose one of that company."));
		}
	}

	// Keeps the place a contact was given; the general one is the same as none of its own.
	void KeepPlace(const FRecordset& Contacts, const char* Property, std::string_view Field, bool bVendor)
	{
		for (const FRecordset&& Contact : Contacts)
		{
			const FRecordset Place = Contact.Related(Property);
			RequireOfThisCompany(Place);
			KeepRow(Contact, "stock.contact.places", "partner_id", Field, Place.Id() == GeneralPlace(Contact.Env(), bVendor).Id() ? FValue() : LinkOrNone(Place.Id()));
		}
	}
	void KeepWarehouse(const FRecordset& User, const FRecordset& Warehouse)
	{
		RequireOfThisCompany(Warehouse);
		KeepRow(User, "stock.user.warehouse", "user_id", "warehouse_id", LinkOrNone(Warehouse.Id()));
	}

	// Of each owner, what its row links to, as far as the user sees it.
	std::map<st_id, FRecordset> SeenByOwner(const FRecordset& Owners, const FRecordset& Company, const char* Model, std::string_view Owner, const char* Field)
	{
		std::map<st_id, FRecordset> Out;
		for (const FRecordset&& Row : RowsOf(Owners, Company, Model, Owner))
		{
			const FRecordset Linked = Row.Related(Field);
			Out[IdIn(Row, Owner)] = Owners.Env()[Linked.Model()].Browse(Linked.Ids()).Seen();
		}
		return Out;
	}

	// The same of one owner.
	FRecordset SeenOf(const FRecordset& Owner, const FRecordset& Company, const char* Model, std::string_view Link, const char* Field)
	{
		std::map<st_id, FRecordset> Seen = SeenByOwner(Owner, Company, Model, Link, Field);
		const st_id Id = Owner.Id();
		return Seen[Id];
	}
	FRecordset ChosenWarehouse(const FRecordset& User)
	{
		return SeenOf(User, User.Env().Company(), "stock.user.warehouse", "user_id", "warehouse_id");
	}
} // namespace

FRecordset Stock::OwnPlaceOf(const FRecordset& Contact, const FRecordset& Company, bool bVendor)
{
	return SeenOf(Contact, Company, "stock.contact.places", "partner_id", bVendor ? "vendor_place_id" : "customer_place_id");
}

FRecordset Stock::WarehouseOfUser(const FEnv& UserEnv)
{
	const FRecordset User = UserEnv["res.users"].Browse({UserEnv.Uid()});
	FRecordset Warehouse = ChosenWarehouse(User);
	if (Warehouse.IsEmpty() || !Warehouse.Get("active").AsBool())
	{
		Warehouse = Base::Search(UserEnv["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(UserEnv.Company().Id())}}.Limit(1));
	}
	return Warehouse;
}

void FStockContact::ComputeStockPlaces_Implementation()
{
	std::map<st_id, FRecordset> Customers = SeenByOwner(*this, Env().Company(), "stock.contact.places", "partner_id", "customer_place_id");
	std::map<st_id, FRecordset> Vendors = SeenByOwner(*this, Env().Company(), "stock.contact.places", "partner_id", "vendor_place_id");
	for (const FStockContact& Contact : *this)
	{
		const FRecordset Customer = Customers[Contact.Id()];
		const FRecordset Vendor = Vendors[Contact.Id()];
		Contact.PropertyStockCustomer = Customer.IsEmpty() ? GeneralPlace(Env(), false) : Customer;
		Contact.PropertyStockSupplier = Vendor.IsEmpty() ? GeneralPlace(Env(), true) : Vendor;
	}
}
void FStockContact::InverseStockCustomer_Implementation()
{
	KeepPlace(*this, "property_stock_customer", "customer_place_id", false);
}
void FStockContact::InverseStockSupplier_Implementation()
{
	KeepPlace(*this, "property_stock_supplier", "vendor_place_id", true);
}

void FStockUser::ComputePropertyWarehouse_Implementation()
{
	std::map<st_id, FRecordset> Chosen = SeenByOwner(*this, Env().Company(), "stock.user.warehouse", "user_id", "warehouse_id");
	for (const FStockUser& User : *this)
	{
		User.PropertyWarehouseId = Chosen[User.Id()];
	}
}
void FStockUser::InversePropertyWarehouse_Implementation()
{
	for (const FStockUser& User : *this)
	{
		KeepWarehouse(User, User.Related("property_warehouse_id"));
	}
}

FVals FStockUserSettings::ShowOwnWarehouse_Implementation(FSuper Super)
{
	FVals Values = Super();
	if (Values.Has("property_warehouse_id")) // left out for who has no part in Inventory
	{
		const FRecordset User = Env()["res.users"].Browse({Env().Uid()});
		Values.Set("property_warehouse_id", LinkOrNone(ChosenWarehouse(User).Id()));
	}
	return Values;
}

bool FStockUserSettings::KeepOwnWarehouse_Implementation(FSuper Super, FVals Vals)
{
	if (!Vals.Has("property_warehouse_id") || !Env().HasGroup("stock.group_stock_user"))
	{
		return Super(Vals); // which refuses it from who has no part in Inventory
	}
	const FRecordset Warehouse = Env()["stock.warehouse"].Browse(Vals.Get("property_warehouse_id").IsNull() ? std::vector<st_id>{} : std::vector<st_id>{Vals.Get("property_warehouse_id").AsInt()});
	bool bDone = false;
	Env().Atomic([&]
	{
		// access: everybody may choose their own; it is asked whether they see the warehouse
		KeepWarehouse(Env()["res.users"].Browse({Env().Uid()}), Warehouse);
		Vals.Set("property_warehouse_id", FValue()); // the setting itself stays empty
		bDone = Super(Vals);
	});
	return bDone;
}

#undef LOCTEXT_NAMESPACE
