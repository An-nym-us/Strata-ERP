// What a contact and a user have in Inventory in each company, as Odoo's company-dependent fields: the places a contact's
// goods come from and go to, and the warehouse a user works in. Each company's value is a row of a table of its own.
#pragma once

#include "Stock.h"

#define LOCTEXT_NAMESPACE "Stock"

namespace Stock
{
	// The place the contact has in this company instead of the general one for vendors (`bVendor`) or customers; none when
	// it has none, or one the environment's user may not see.
	Strata::FRecordset OwnPlaceOf(const Strata::FRecordset& Contact, const Strata::FRecordset& Company, bool bVendor);
	// The warehouse the environment's user works in, in the company at work: the one chosen for them, else the company's
	// first. Never one they may not see.
	Strata::FRecordset WarehouseOfUser(const Strata::FEnv& UserEnv);
} // namespace Stock

// The places of a contact in one company.
struct FStockContactPlaces : Strata::TModel<FStockContactPlaces>
{
	STRATA_MODEL_CLASS(FStockContactPlaces)
	static constexpr auto _name = "stock.contact.places";
	static constexpr auto _description = "Locations of a contact in a company";
	static constexpr auto _rec_name = "partner_id";
	static constexpr bool _by_code = true; // written through the contact's own fields alone, which ask for the rights

	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Contact").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().OnDelete(Strata::Cascade);
	Strata::FMany2one CustomerPlaceId = Many2one("customer_place_id", "stock.location").String("Customer Location");
	Strata::FMany2one VendorPlaceId = Many2one("vendor_place_id", "stock.location").String("Vendor Location");

	Strata::FConstraint OncePerCompany = Unique("contact_company_uniq", {"partner_id", "company_id"}, "A contact has its locations once in each company.");
	Strata::FRecordRule CompanyRule = Rule("stock_contact_places_comp_rule", LOCTEXT("RuleContactPlacesCompany", "Locations of a contact in the companies the user works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
};

// The warehouse a user works in, in one company.
struct FStockUserWarehouse : Strata::TModel<FStockUserWarehouse>
{
	STRATA_MODEL_CLASS(FStockUserWarehouse)
	static constexpr auto _name = "stock.user.warehouse";
	static constexpr auto _description = "Warehouse of a user in a company";
	static constexpr auto _rec_name = "user_id";
	static constexpr bool _by_code = true; // written through the user's own field alone, which asks for the rights

	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("User").Required().Index().OnDelete(Strata::Cascade);
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().OnDelete(Strata::Cascade);
	Strata::FMany2one WarehouseId = Many2one("warehouse_id", "stock.warehouse").String("Warehouse").OnDelete(Strata::Cascade);

	Strata::FConstraint OncePerCompany = Unique("user_company_uniq", {"user_id", "company_id"}, "A user has one warehouse in each company.");
	Strata::FRecordRule CompanyRule = Rule("stock_user_warehouse_comp_rule", LOCTEXT("RuleUserWarehouseCompany", "Warehouses of a user in the companies the reader works in"), Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
};

// class ResPartner(models.Model):
//     _inherit = 'res.partner'
struct FStockContact : Strata::TExtend<FStockContact, Strata::FResPartner>
{
	STRATA_MODEL_CLASS(FStockContact)
	// Both are the ones of the company at work. Code asks Stock::OwnPlaceOf.
	// Theirs who use Inventory: a role that a setting stands for (Storage Locations) is held by everybody while it is on, so it
	// says on the form whether they are shown, not here who may read them.
	Strata::FMany2one PropertyStockCustomer = Many2one("property_stock_customer", "stock.location").String("Customer Location").Compute("_compute_stock_places").DependsContext({"company_id"}).DependsOnModels({"stock.contact.places", "stock.location"}).Inverse("_inverse_stock_customer").Copy(false).Groups("stock.group_stock_user").Help("Where goods go that are delivered to this contact, in this company.");
	Strata::FMany2one PropertyStockSupplier = Many2one("property_stock_supplier", "stock.location").String("Vendor Location").Compute("_compute_stock_places").DependsContext({"company_id"}).DependsOnModels({"stock.contact.places", "stock.location"}).Inverse("_inverse_stock_supplier").Copy(false).Groups("stock.group_stock_user").Help("Where goods come from that are received from this contact, in this company.");

	STRATA_METHOD("_compute_stock_places", ComputeStockPlaces)
	void ComputeStockPlaces_Implementation();
	STRATA_METHOD("_inverse_stock_customer", InverseStockCustomer)
	void InverseStockCustomer_Implementation();
	STRATA_METHOD("_inverse_stock_supplier", InverseStockSupplier)
	void InverseStockSupplier_Implementation();
};

// class ResUsers(models.Model):
//     _inherit = 'res.users'
struct FStockUser : Strata::TExtend<FStockUser, Strata::FResUsers>
{
	STRATA_MODEL_CLASS(FStockUser)
	Strata::FMany2one PropertyWarehouseId = Many2one("property_warehouse_id", "stock.warehouse").String("Default Warehouse").Compute("_compute_property_warehouse").Inverse("_inverse_property_warehouse").DependsContext({"company_id"}).Copy(false).Groups("stock.group_stock_user").Help("New transfers of this user start in this warehouse, in this company. Empty: in the company's first.");

	STRATA_METHOD("_compute_property_warehouse", ComputePropertyWarehouse)
	void ComputePropertyWarehouse_Implementation();
	STRATA_METHOD("_inverse_property_warehouse", InversePropertyWarehouse)
	void InversePropertyWarehouse_Implementation();
};

// What each person chooses for themselves: the same warehouse, which is kept with the user and not as a setting, as it is
// another one in each company.
struct FStockUserSettings : Strata::TExtend<FStockUserSettings, Strata::FResUsersSettings>
{
	STRATA_MODEL_CLASS(FStockUserSettings)
	Strata::FMany2one PropertyWarehouseId = Many2one("property_warehouse_id", "stock.warehouse").String("Default Warehouse").Groups("stock.group_stock_user").Help("New transfers start in this warehouse, in the company you work in now. Empty: in its first.");

	STRATA_METHOD("default_get", ShowOwnWarehouse)
	Strata::FVals ShowOwnWarehouse_Implementation(Strata::FSuper Super);
	STRATA_METHOD("set_values", KeepOwnWarehouse)
	bool KeepOwnWarehouse_Implementation(Strata::FSuper Super, Strata::FVals Vals);
};

#undef LOCTEXT_NAMESPACE
