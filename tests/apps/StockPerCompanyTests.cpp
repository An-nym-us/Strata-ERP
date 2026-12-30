// What a contact and a user have in each company (apps/stock/StockPerCompany.cpp): the places a contact's receipts come
// from and its deliveries go to, and the warehouse a user's new transfers start in. Never one the user may not see.
#include "worlds/StockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace Strata;

namespace
{
	// Storage Locations are on; there is a contact, a second warehouse, and places of vendors and customers of their own.
	struct FPerCompanyWorld : FLocationWorld
	{
		st_id Contact = 0, House = 0, Second = 0, SouthHouse = 0;
		st_id OwnVendors = 0, OwnCustomers = 0, SouthCustomers = 0, Vendors = 0, Customers = 0;

		FPerCompanyWorld() noexcept(false)
		{
			SwitchParts({{"group_stock_multi_locations", true}});
			MultiCompany(true);
			AsSystem([&](FEnv& Env)
			{
				const auto Place = [&](const char* Name, const char* Usage, st_id Whose)
				{ return Base::Create(Env["stock.location"], Env.Vals({{"name", Name}, {"usage", Usage}, {"company_id", Whose != 0 ? FValue::Ref(Whose) : FValue()}})).Id(); };
				Contact = Base::Create(Env["res.partner"], Env.Vals({{"name", "Azure"}})).Id();
				OwnVendors = Place("Azure's dock", "supplier", 0);
				OwnCustomers = Place("Azure's shop", "customer", Company);
				SouthCustomers = Place("Azure in the south", "customer", South);
				Vendors = Env.Ref("stock.stock_location_suppliers").Id();
				Customers = Env.Ref("stock.stock_location_customers").Id();
				House = FirstOf(Env, Company).Id();
				SouthHouse = FirstOf(Env, South).Id();
				Second = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Second"}, {"code", "SEC"}, {"company_id", FValue::Ref(Company)}, {"sequence", 90}})).Id();
				Env.Commit();
			});
		}
		~FPerCompanyWorld() = default;
		FPerCompanyWorld(const FPerCompanyWorld&) = delete;
		FPerCompanyWorld& operator=(const FPerCompanyWorld&) = delete;
		FPerCompanyWorld(FPerCompanyWorld&&) = delete;
		FPerCompanyWorld& operator=(FPerCompanyWorld&&) = delete;
		static FRecordset FirstOf(const FEnv& Env, st_id Whose)
		{
			return Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Whose)}}.Limit(1));
		}
		// What a record's link leads to, as this user reads it while they work in this company.
		static st_id Link(const Server::FHeaders& Who, const char* Model, st_id Id, const char* Field, st_id Where)
		{
			const FRemote Seen = On(Who, Model, "read", FJsonDoc{{"ids", {Id}}, {"fields", {Field}}, {"context", {{"allowed_company_ids", {Where}}}}});
			CHECK_EQ(Seen.Status, 200);
			const FJsonDoc Value = Seen.Status == 200 ? Seen.Body.at("records").at(0).at(Field) : FJsonDoc();
			return Value.is_object() ? Value.at("id").get<st_id>() : 0;
		}
		static int Give(const Server::FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& Values, st_id Where)
		{
			return On(Who, Model, "write", FJsonDoc{{"ids", {Id}}, {"values", Values}, {"context", {{"allowed_company_ids", {Where}}}}}).Status;
		}
		[[nodiscard]] st_id TypeOf(st_id Warehouse, const char* Field) const
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{ Out = Env["stock.warehouse"].Browse({Warehouse}).Related(Field).Id(); });
			return Out;
		}
	};

	void ContactTests()
	{
		Run("stock per company: a contact has a customer and a vendor location in each company, the general ones until told otherwise", []
		{
			const FPerCompanyWorld World;
			const auto Of = [&](const char* Field, st_id Where)
			{ return FPerCompanyWorld::Link(World.AsAdmin, "res.partner", World.Contact, Field, Where); };
			const auto Give = [&](const FJsonDoc& Values, st_id Where)
			{ return FPerCompanyWorld::Give(World.AsAdmin, "res.partner", World.Contact, Values, Where); };
			CHECK_EQ(Of("property_stock_customer", World.Company), World.Customers);
			CHECK_EQ(Of("property_stock_supplier", World.Company), World.Vendors);
			CHECK_EQ(Give({{"property_stock_customer", World.OwnCustomers}, {"property_stock_supplier", World.OwnVendors}}, World.Company), 200);
			CHECK_EQ(Of("property_stock_customer", World.Company), World.OwnCustomers);
			CHECK_EQ(Of("property_stock_supplier", World.Company), World.OwnVendors);
			CHECK_EQ(Of("property_stock_customer", World.South), World.Customers);
			CHECK_EQ(Give({{"property_stock_customer", World.SouthCustomers}}, World.South), 200);
			CHECK_EQ(Of("property_stock_customer", World.South), World.SouthCustomers);
			CHECK_EQ(Of("property_stock_customer", World.Company), World.OwnCustomers);
			// Another company's place is refused, seen or not, and changes nothing.
			CHECK(Give({{"property_stock_customer", World.SouthCustomers}}, World.Company) != 200);
			CHECK(On(World.AsAdmin, "res.partner", "write", FJsonDoc{{"ids", {World.Contact}}, {"values", {{"property_stock_customer", World.SouthCustomers}}}, {"context", {{"allowed_company_ids", {World.Company, World.South}}}}}).Status != 200);
			CHECK_EQ(Of("property_stock_customer", World.Company), World.OwnCustomers);
			// Emptied, or given the general one, it has none of its own.
			CHECK_EQ(Give({{"property_stock_customer", nullptr}, {"property_stock_supplier", World.Vendors}}, World.Company), 200);
			CHECK_EQ(Of("property_stock_customer", World.Company), World.Customers);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rows = Base::Search(Env["stock.contact.places"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Company)}});
				CHECK_EQ(Rows.Num(), 1U);
				CHECK(Rows.Get("customer_place_id").IsNull() && Rows.Get("vendor_place_id").IsNull());
			});
		});

		Run("stock per company: transfers go by the contact's own places where the operation is a vendor's or a customer's", []
		{
			const FPerCompanyWorld World;
			const auto Give = [&](const FJsonDoc& Values)
			{ CHECK_EQ(FPerCompanyWorld::Give(World.AsAdmin, "res.partner", World.Contact, Values, World.Company), 200); };
			const st_id Receipts = World.TypeOf(World.House, "in_type_id");
			const st_id Deliveries = World.TypeOf(World.House, "out_type_id");
			const st_id Internal = World.TypeOf(World.House, "int_type_id");
			const auto Made = [&](const FJsonDoc& Values)
			{
				const FRemote Answer = On(World.AsClerk, "stock.picking", "create", FJsonDoc{{"values", Values}});
				CHECK_EQ(Answer.Status, 200);
				return Answer.Body.at("id").get<st_id>();
			};
			const auto Place = [&](st_id Transfer, const char* Field)
			{ return FPerCompanyWorld::Link(World.AsClerk, "stock.picking", Transfer, Field, World.Company); };
			Give({{"property_stock_customer", World.OwnCustomers}, {"property_stock_supplier", World.OwnVendors}});
			CHECK_EQ(Place(Made({{"picking_type_id", Receipts}, {"partner_id", World.Contact}}), "location_id"), World.OwnVendors);
			CHECK_EQ(Place(Made({{"picking_type_id", Deliveries}, {"partner_id", World.Contact}}), "location_dest_id"), World.OwnCustomers);
			CHECK_EQ(Place(Made({{"picking_type_id", Deliveries}}), "location_dest_id"), World.Customers);
			CHECK(Place(Made({{"picking_type_id", Internal}, {"partner_id", World.Contact}}), "location_dest_id") != World.OwnCustomers);
			// A place that was said is kept.
			CHECK_EQ(Place(Made({{"picking_type_id", Deliveries}, {"partner_id", World.Contact}, {"location_dest_id", World.Customers}}), "location_dest_id"), World.Customers);
			// The form shows it when the contact is chosen, and the type's again when the contact is taken away or has none.
			const auto Told = [&](FJsonDoc Values, const char* Field, const char* Filled)
			{
				Values["state"] = "draft";
				return On(World.AsClerk, "stock.picking", "onchange", FJsonDoc{{"values", Values}, {"field", Field}}).Body.at("value").value(Filled, FJsonDoc());
			};
			CHECK_EQ(Told({{"picking_type_id", Deliveries}, {"partner_id", World.Contact}}, "partner_id", "location_dest_id"), FJsonDoc(World.OwnCustomers));
			CHECK_EQ(Told({{"picking_type_id", Receipts}, {"partner_id", World.Contact}}, "picking_type_id", "location_id"), FJsonDoc(World.OwnVendors));
			Give({{"property_stock_customer", nullptr}});
			CHECK_EQ(Told({{"picking_type_id", Deliveries}, {"partner_id", World.Contact}, {"location_dest_id", World.OwnCustomers}}, "partner_id", "location_dest_id"), FJsonDoc(World.Customers));
		});

		Run("stock per company: who may not change contacts changes none of their places, and without Storage Locations nobody sees them", []
		{
			const FPerCompanyWorld World;
			CHECK(FPerCompanyWorld::Give(World.AsNobody, "res.partner", World.Contact, {{"property_stock_customer", World.OwnCustomers}}, World.Company) != 200);
			CHECK_EQ(FPerCompanyWorld::Link(World.AsAdmin, "res.partner", World.Contact, "property_stock_customer", World.Company), World.Customers);
			CHECK(Has(FLocationWorld::Screen(World.AsAdmin, "res.partner", "form"), "property_stock_customer"));
			CHECK(!Has(FLocationWorld::Screen(World.AsNobody, "res.partner", "form"), "property_stock_customer"));
			for (const char* Table : {"stock.contact.places", "stock.user.warehouse"})
			{
				CHECK(On(World.AsAdmin, Table, "create", FJsonDoc{{"values", {{"company_id", World.Company}}}}).Status != 200);
				CHECK(On(World.AsClerk, Table, "search_read", FJsonDoc{{"fields", {"company_id"}}}).Status != 200);
			}
			World.SwitchParts({{"group_stock_multi_locations", false}});
			CHECK(!Has(FLocationWorld::Screen(World.AsAdmin, "res.partner", "form"), "property_stock_customer"));
		});
	}

	// Gives a user every role that brings no role of Inventory with it.
	void GiveEveryOtherRole(const FEnv& Env, st_id User)
	{
		const FRecordset Inventory = Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "stock"}, {.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}});
		std::set<st_id> OfInventory;
		for (const FRecordset&& Named : Inventory)
		{
			OfInventory.insert(Named.Get("res_id").AsInt());
		}
		std::vector<st_id> Given;
		for (const FRecordset&& Role : Base::Search(Env["res.groups"], FDomain{{.Field = "share", .OperatorCode = ST_EQ, .Value = false}}))
		{
			FRecordset Bases = Role;
			for (uint32_t Before = 0; Before != Bases.Num();)
			{
				Before = Bases.Num();
				Bases = Bases | Bases.Mapped("implied_ids");
			}
			if (std::ranges::none_of(Bases.Ids(), [&](st_id One)
			{ return OfInventory.contains(One); }))
			{
				Given.push_back(Role.Id());
			}
		}
		CHECK(OfInventory.size() > 5 && Given.size() > 5);
		Base::Write(Env["res.users"].Browse({User}), Env.Vals({{"group_ids", FValue::Ids(Given)}}));
	}

	// What the server tells somebody of every model there is, its fields and its screens, and their menus.
	std::map<std::string, std::string> ToldOf(const Server::FHeaders& Who)
	{
		std::vector<std::string> Models;
		AsSystem([&](FEnv& Env)
		{
			for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
			{
				Models.push_back(Model->NameText);
			}
		});
		std::map<std::string, std::string> Out{{"the menus", AskAs(Who, "GET", "/api/menus").Body.dump()}};
		for (const std::string& Model : Models)
		{
			Out["the fields of " + Model] = On(Who, Model, "fields_get").Body.dump();
			std::string& Screens = Out["the screens of " + Model];
			for (const char* Kind : {"form", "list", "search"})
			{
				Screens += On(Who, Model, "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, Kind})})}}).Body.dump();
			}
		}
		return Out;
	}

	void NobodyElseTests()
	{
		Run("stock per company: Storage Locations give nothing more to somebody with every role but Inventory's", []
		{
			const FLocationWorld World;
			AsSystem([&](FEnv& Env)
			{
				GiveEveryOtherRole(Env, World.Nia);
				Env.Commit();
			});
			const st_id Contact = FLocationWorld::Make("res.partner", {{"name", "Azure"}});
			FLocationWorld::Make("product.product", {{"name", "Lamp"}});
			const std::map<std::string, std::string> Before = ToldOf(World.AsNobody);
			CHECK(Has(Before.at("the fields of res.partner"), "email"));
			World.SwitchParts({{"group_stock_multi_locations", true}});
			const std::map<std::string, std::string> After = ToldOf(World.AsNobody);
			// Every internal user may read the first three, on or off, whoever sells or buys the next two, and whoever sells an order,
			// whose lines may name a route. Their screens show the fields only while it is on: the engine has everybody hold the
			// role a setting stands for.
			const std::set<std::string> Shown{"the screens of sale.order", "the screens of stock.location", "the screens of stock.route", "the screens of stock.warehouse", "the screens of product.product", "the screens of product.category"};
			for (const auto& [What, Told] : After)
			{
				if (Told != Before.at(What) && !Shown.contains(What))
				{
					Fail(__FILE__, __LINE__, What + " are others while Storage Locations are on");
				}
			}
			// Whoever sells or buys opens a product with all that is there of it for them: no field asks for what they may not read.
			for (const char* Model : {"product.product", "product.category"})
			{
				FJsonDoc Fields = FJsonDoc::array();
				const FRemote Known = On(World.AsNobody, Model, "fields_get");
				for (const FJsonDoc& Field : Known.Body.at("fields"))
				{
					Fields.push_back(Field.at("name"));
				}
				CHECK(Fields.size() > 5 && !Has(Fields.dump(), "putaway"));
				const FRemote Opened = On(World.AsNobody, Model, "search_read", FJsonDoc{{"fields", Fields}});
				CHECK_EQ(Opened.Status, 200);
				CHECK(!Opened.Body.at("records").empty());
			}
			CHECK(!Has(After.at("the fields of res.partner"), "property_stock_customer"));
			CHECK(On(World.AsNobody, "res.partner", "write", FJsonDoc{{"ids", {Contact}}, {"values", {{"property_stock_customer", nullptr}}}}).Status != 200);
			CHECK_EQ(On(World.AsNobody, "res.partner", "write", FJsonDoc{{"ids", {Contact}}, {"values", {{"name", "Azure Interior"}}}}).Status, 200);
			CHECK(Has(On(World.AsClerk, "res.partner", "fields_get").Body.dump(), "property_stock_customer"));
		});
	}

	void UserTests()
	{
		Run("stock per company: a user's new transfers start in their own warehouse, chosen by themselves or by who keeps the users", []
		{
			const FPerCompanyWorld World;
			const auto Starts = [&](const char* Kind)
			{ return On(World.AsClerk, "stock.picking", "default_get", FJsonDoc{{"context", {{"default_picking_type_code", Kind}}}}).Body.at("values").at("picking_type_id").get<st_id>(); };
			const auto Choose = [&](const Server::FHeaders& Who, const FJsonDoc& Warehouse)
			{ return On(Who, "res.users.settings", "call/set_values", FJsonDoc{{"args", {{{"property_warehouse_id", Warehouse}}}}}).Status; };
			CHECK_EQ(Starts("incoming"), World.TypeOf(World.House, "in_type_id"));
			CHECK_EQ(Choose(World.AsClerk, World.Second), 200);
			CHECK_EQ(Starts("incoming"), World.TypeOf(World.Second, "in_type_id"));
			CHECK_EQ(Starts("outgoing"), World.TypeOf(World.Second, "out_type_id"));
			CHECK_EQ(FPerCompanyWorld::Link(World.AsAdmin, "res.users", World.Sal, "property_warehouse_id", World.Company), World.Second);
			CHECK_EQ(FPerCompanyWorld::Link(World.AsAdmin, "res.users", World.Sal, "property_warehouse_id", World.South), 0);
			CHECK(Has(On(World.AsClerk, "res.users.settings", "default_get").Body.at("values").at("property_warehouse_id").dump(), std::to_string(World.Second)));
			CHECK_EQ(On(World.AsClerk, "res.users.settings", "call/set_values", FJsonDoc{{"args", {{{"theme", "light"}}}}}).Status, 200); // the rest is left alone
			CHECK_EQ(Starts("incoming"), World.TypeOf(World.Second, "in_type_id"));
			// While its own receipts are archived, one made by hand for it comes before the first warehouse's.
			st_id Dock = 0;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.warehouse"].Browse({World.Second}).Related("in_type_id"), Env.Vals({{"active", false}}));
				Dock = Base::Create(Env["stock.picking.type"], Env.Vals({{"name", "Dock receipts"}, {"sequence_code", "DOCK"}, {"warehouse_id", FValue::Ref(World.Second)}})).Id();
				Env.Commit();
			});
			CHECK_EQ(Starts("incoming"), Dock);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({Dock}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK_EQ(Starts("incoming"), World.TypeOf(World.House, "in_type_id")); // none of its own is left
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.warehouse"].Browse({World.Second}).Related("in_type_id"), Env.Vals({{"active", true}}));
				Env.Commit();
			});
			// Another company's warehouse is refused, and so is anybody without Inventory.
			CHECK(Choose(World.AsClerk, World.SouthHouse) != 200);
			CHECK(Choose(World.AsNobody, World.Second) != 200);
			CHECK_EQ(Starts("incoming"), World.TypeOf(World.Second, "in_type_id"));
			// Archived, it is no start for anything; the company's first is.
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.warehouse"].Browse({World.Second}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK_EQ(Starts("incoming"), World.TypeOf(World.House, "in_type_id"));
			CHECK_EQ(Choose(World.AsClerk, nullptr), 200);
			CHECK_EQ(FPerCompanyWorld::Link(World.AsAdmin, "res.users", World.Sal, "property_warehouse_id", World.Company), 0);
			// Who keeps the users says it on their form, in the company they work in; a clerk says it of nobody else.
			CHECK_EQ(FPerCompanyWorld::Give(World.AsAdmin, "res.users", World.Sal, {{"property_warehouse_id", World.House}}, World.Company), 200);
			CHECK_EQ(FPerCompanyWorld::Link(World.AsAdmin, "res.users", World.Sal, "property_warehouse_id", World.Company), World.House);
			CHECK(FPerCompanyWorld::Give(World.AsClerk, "res.users", World.Nia, {{"property_warehouse_id", World.House}}, World.Company) != 200);
		});

		Run("stock per company: the default warehouse stands in the preferences of Inventory's users and on a user's form", []
		{
			const FPerCompanyWorld World;
			CHECK(Has(FLocationWorld::Screen(World.AsClerk, "res.users.settings", "form"), "property_warehouse_id"));
			CHECK(!Has(FLocationWorld::Screen(World.AsNobody, "res.users.settings", "form"), "property_warehouse_id"));
			CHECK(!On(World.AsNobody, "res.users.settings", "default_get").Body.at("values").contains("property_warehouse_id"));
			CHECK(Has(FLocationWorld::Screen(World.AsAdmin, "res.users", "form"), "property_warehouse_id"));
		});
	}

	void AppsStockPerCompanyTestsEach()
	{
		ContactTests();
		UserTests();
		NobodyElseTests();
	}
} // namespace

extern const FArea AppsStockPerCompanyTests;
constinit const FArea AppsStockPerCompanyTests("stock per company", {}, AppsStockPerCompanyTestsEach);
