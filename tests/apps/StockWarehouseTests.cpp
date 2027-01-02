// What a warehouse is made of (apps/stock/StockWarehouse.cpp): its places, operations and numbering, the two routes and
// their rules by its steps, a new code or name; and who sees warehouses, places and operations: their own companies, and
// with "Only Assigned Warehouses" the warehouses a user is assigned to.
#include "worlds/StockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "worlds/EveryWorld.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

using namespace Strata;

namespace
{
	// A warehouse as the system reads it, and what it holds.
	struct FWarehouseLook
	{
		FEnv Env;
		FRecordset Warehouse;

		FWarehouseLook(FEnv& InEnv, st_id Id)
			: Env(InEnv), Warehouse(InEnv["stock.warehouse"].Browse({Id}))
		{
		}
		FRecordset Of(const char* Field) const
		{
			return Warehouse.Related(Field);
		}
		bool IsActive(const char* Field) const
		{
			return Of(Field).Get("active").AsBool();
		}
		std::string NameHeldBy(const char* Field) const
		{
			return std::string(Of(Field).Get("name").AsStr());
		}
		st_id Into(const char* Operation) const
		{
			return Of(Operation).Related("default_location_dest_id").Id();
		}
		st_id From(const char* Operation) const
		{
			return Of(Operation).Related("default_location_src_id").Id();
		}
		// How many rules a route of the warehouse has.
		uint32_t RulesOf(const char* Route) const
		{
			return Base::Search(Env["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Of(Route).Id())}}).Num();
		}
		std::string PrefixOf(const char* Operation) const
		{
			return std::string(Of(Operation).Related("sequence_id").Get("prefix").AsStr());
		}
	};

	// Looks at a warehouse as the system.
	void Look(st_id Warehouse, const std::function<void(const FWarehouseLook&)>& Check)
	{
		AsSystem([&](FEnv& Env)
		{ Check(FWarehouseLook(Env, Warehouse)); });
	}

	st_id MakeWarehouse(const Server::FHeaders& Who, const char* Name, const char* Code, const FJsonDoc& Context = FJsonDoc::object())
	{
		FJsonDoc Values{{"name", Name}, {"code", Code}};
		const FRemote Made = On(Who, "stock.warehouse", "create", FJsonDoc{{"values", Values}, {"context", Context}});
		CHECK_EQ(Made.Status, 200);
		return Made.Status == 200 ? Made.Body["id"].get<st_id>() : 0;
	}

	void MadeWithTests()
	{
		Run("stock: a new warehouse brings its places, its operations with their numbering, and two routes", []
		{
			const FLocationWorld World;
			const st_id Hub = MakeWarehouse(World.AsAdmin, "Hub", "HUB");
			const st_id Other = MakeWarehouse(World.AsAdmin, "Other", "OTH");
			Look(Hub, [&](const FWarehouseLook& Wh)
			{
				CHECK_EQ(Wh.NameHeldBy("view_location_id"), "HUB");
				CHECK_EQ(Wh.Of("view_location_id").Related("location_id").Id(), Wh.Env.Ref("stock.stock_location_locations").Id());
				for (const char* Place : {"lot_stock_id", "wh_input_stock_loc_id", "wh_qc_stock_loc_id", "wh_output_stock_loc_id", "wh_pack_stock_loc_id"})
				{
					CHECK_EQ(Wh.Of(Place).Related("location_id").Id(), Wh.Of("view_location_id").Id());
					CHECK_EQ(Wh.Of(Place).Related("warehouse_id").Id(), Hub);
					CHECK_EQ(Wh.Of(Place).Related("company_id").Id(), Wh.Warehouse.Related("company_id").Id());
				}
				CHECK_EQ(Wh.NameHeldBy("lot_stock_id"), "Stock");
				CHECK_EQ(Wh.PrefixOf("in_type_id"), "HUB/IN/");
				CHECK_EQ(Wh.PrefixOf("out_type_id"), "HUB/OUT/");
				CHECK_EQ(Wh.PrefixOf("pick_type_id"), "HUB/PICK/");
				CHECK_EQ(std::string(Wh.Of("in_type_id").Get("code").AsStr()), "incoming");
				CHECK_EQ(Wh.Of("in_type_id").Related("return_picking_type_id").Id(), Wh.Of("out_type_id").Id());
				CHECK_EQ(Wh.Of("out_type_id").Related("return_picking_type_id").Id(), Wh.Of("in_type_id").Id());
				CHECK(!Wh.Of("pack_type_id").Get("package_required").AsBool()); // as Odoo: who wants every line packed says so
				CHECK_EQ(Wh.NameHeldBy("reception_route_id"), "Hub: Receive in 1 step");
				CHECK_EQ(Wh.NameHeldBy("delivery_route_id"), "Hub: Deliver in 1 step");
				// A warehouse begins with one step each way: goods come straight into stock and go straight out.
				CHECK(Wh.IsActive("lot_stock_id") && !Wh.IsActive("wh_input_stock_loc_id") && !Wh.IsActive("wh_output_stock_loc_id"));
				CHECK_EQ(Wh.From("in_type_id"), Wh.Env.Ref("stock.stock_location_suppliers").Id());
				CHECK_EQ(Wh.Into("in_type_id"), Wh.Of("lot_stock_id").Id());
				CHECK_EQ(Wh.From("out_type_id"), Wh.Of("lot_stock_id").Id());
				CHECK_EQ(Wh.Into("out_type_id"), Wh.Env.Ref("stock.stock_location_customers").Id());
				CHECK_EQ(Wh.RulesOf("reception_route_id"), 0U);
				CHECK_EQ(Wh.RulesOf("delivery_route_id"), 1U);
			});
			// Each warehouse has places and operations of its own.
			Look(Other, [&](const FWarehouseLook& Wh)
			{
				CHECK_EQ(Wh.Of("lot_stock_id").Related("warehouse_id").Id(), Other);
				CHECK_EQ(Wh.PrefixOf("in_type_id"), "OTH/IN/");
			});
		});

		Run("stock: a stock user may not make a warehouse, and nothing of one is made", []
		{
			const FLocationWorld World;
			uint32_t Before = 0;
			AsSystem([&](FEnv& Env)
			{ Before = Base::Search(Env["stock.location"], FDomain{}.WithArchived()).Num(); });
			CHECK_EQ(On(World.AsClerk, "stock.warehouse", "create", FJsonDoc{{"values", {{"name", "Clerk's"}, {"code", "CLK"}}}}).Status, 403);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["stock.location"], FDomain{}.WithArchived()).Num(), Before); });
		});
	}

	// How many records of each model that belongs to a company the companies have, and how many are nobody's.
	std::string CountsOf(const FEnv& Env, const FValue& Companies)
	{
		std::string Out;
		for (const char* Model : {"stock.warehouse", "stock.location", "stock.picking.type", "stock.route", "stock.rule", "ir.sequence"})
		{
			Out += std::string(Model) + " " + std::to_string(Base::Search(Env[Model], FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Companies}}.WithArchived()).Num());
			Out += " and " + std::to_string(Base::Search(Env[Model], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}}.WithArchived()).Num()) + "; ";
		}
		return Out;
	}
	FRecordset WarehousesOf(const FEnv& Env, st_id Company)
	{
		return Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}}.WithArchived());
	}
	st_id MakeCompany(const FEnv& Env, const char* Name)
	{
		return Base::Create(Env["res.company"], Env.Vals({{"name", Name}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
	}

	// Rules somebody added or changed on a warehouse's routes, and what a change of the warehouse leaves of them.
	struct FRouteOfPeople
	{
		FEnv Env;
		FRecordset Warehouse;

		FRouteOfPeople(FEnv& InEnv, st_id Id)
			: Env(InEnv), Warehouse(InEnv["stock.warehouse"].Browse({Id}))
		{
		}
		FRecordset RulesOf(const FRecordset& Route) const
		{
			return Base::Search(Env["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Route.Id())}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}}.WithArchived());
		}
		// A rule of somebody's own, which comes before those of the steps, from the stock to a place of its own.
		FRecordset Add(const FRecordset& Route, const char* Name) const
		{
			const FRecordset Place = Base::Create(Env["stock.location"], Env.Vals({{"name", Name}, {"usage", "internal"}, {"company_id", Warehouse.Get("company_id")}, {"location_id", Warehouse.Get("view_location_id")}}));
			return Base::Create(Env["stock.rule"], Env.Vals({{"name", Name}, {"action", "pull"}, {"sequence", -1}, {"route_id", FValue::Ref(Route.Id())}, {"warehouse_id", FValue::Ref(Warehouse.Id())}, {"company_id", Warehouse.Get("company_id")}, {"location_src_id", Warehouse.Get("lot_stock_id")}, {"location_dest_id", FValue::Ref(Place.Id())}, {"picking_type_id", Warehouse.Get("int_type_id")}}));
		}
		void Write(const char* Field, const FValue& Value) const
		{
			Base::Write(Warehouse, Env.Vals({{Field, Value}}));
		}
	};
	std::string GivenName(const FRecordset& Record)
	{
		return std::string(Record.Get("name").AsStr());
	}
	bool InUse(const FRecordset& Record)
	{
		return Record.Get("active").AsBool();
	}

	void RoutesOfPeopleTests()
	{
		Run("stock: a new name or code of a warehouse only renames its routes and rules, and people's own rules and settings stay", []
		{
			const FLocationWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRouteOfPeople House(Env, WarehousesOf(Env, World.Company).Id());
				House.Write("name", "North");
				House.Write("code", "NO");
				const FRecordset Delivery = House.Warehouse.Related("delivery_route_id");
				const FRecordset Reception = House.Warehouse.Related("reception_route_id");
				const FRecordset Made = House.RulesOf(Delivery);
				CHECK_EQ(Made.Num(), 1U);
				CHECK_EQ(GivenName(Made).substr(0, 4), "NO: ");
				Base::Write(Made, Env.Vals({{"delay", 3}, {"procure_method", "make_to_order"}}));
				Base::Write(Reception, Env.Vals({{"name", "How we receive"}}));
				const FRecordset Own = House.Add(Delivery, "To the shop");
				const FRecordset ToOrder = House.Add(Env.Ref("stock.route_warehouse0_mto"), "Ordered for the shop");
				const std::string Rest = GivenName(Made).substr(4);

				House.Write("name", "North: old");
				House.Write("code", "N2");
				CHECK_EQ(GivenName(Delivery), "North: old: Deliver in 1 step");
				CHECK_EQ(GivenName(Reception), "How we receive");
				CHECK_EQ(GivenName(Made), "N2: " + Rest);
				CHECK_EQ(Made.Get("delay").AsInt(), 3);
				CHECK_EQ(std::string(Made.Get("procure_method").AsStr()), "make_to_order");
				CHECK_EQ(House.RulesOf(Delivery).Num(), 2U);
				CHECK(InUse(Own) && InUse(ToOrder));
				CHECK_EQ(GivenName(Own), "To the shop");
				CHECK_EQ(GivenName(ToOrder), "Ordered for the shop");
				CHECK_EQ(ToOrder.Related("picking_type_id").Id(), House.Warehouse.Related("int_type_id").Id());

				// A name and other steps at once: the steps say the whole name.
				Base::Write(House.Warehouse, Env.Vals({{"name", "North"}, {"delivery_steps", "pick_ship"}}));
				CHECK_EQ(GivenName(Delivery), "North: Deliver in 2 steps");
			});
		});

		Run("stock: other steps of a warehouse archive the rules that no longer fit and delete none; the former steps bring theirs back as they were", []
		{
			const FLocationWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRouteOfPeople House(Env, WarehousesOf(Env, World.Company).Id());
				const FRecordset Delivery = House.Warehouse.Related("delivery_route_id");
				House.Write("delivery_steps", "pick_ship");
				const FRecordset Steps = House.RulesOf(Delivery).Filtered(InUse);
				CHECK_EQ(Steps.Num(), 2U);
				Base::Write(Steps, Env.Vals({{"delay", 4}}));
				const FRecordset Own = House.Add(Delivery, "To the shop");
				House.Write("reception_steps", "two_steps"); // the other route is not touched
				CHECK(InUse(Own));

				const FRecordset OfArrivals = House.Add(House.Warehouse.Related("reception_route_id"), "To the yard");
				House.Write("delivery_steps", "ship_only");
				CHECK(InUse(OfArrivals)); // nor this one now
				CHECK_EQ(GivenName(House.Warehouse.Related("reception_route_id")), GivenName(House.Warehouse) + ": Receive in 2 steps");
				CHECK_EQ(Own.Exists().Num(), 1U);
				CHECK(!InUse(Own));
				CHECK_EQ(House.RulesOf(Delivery).Filtered(InUse).Num(), 1U);

				House.Write("delivery_steps", "pick_ship");
				const FRecordset Again = House.RulesOf(Delivery).Filtered(InUse);
				CHECK_EQ(Again.Num(), 2U);
				for (const FRecordset&& Rule : Again)
				{
					CHECK(Steps.Contains(Rule.Id()));
					CHECK_EQ(Rule.Get("delay").AsInt(), 4);
				}
				CHECK(!InUse(Own));
			});
		});

		Run("stock: a route between two warehouses keeps its own name, switch and rules until one is no longer supplied from the other", []
		{
			const FLocationWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Near = WarehousesOf(Env, World.Company)[0];
				const FRecordset Far = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Far"}, {"code", "FA"}, {"company_id", FValue::Ref(World.Company)}}));
				const FRouteOfPeople House(Env, Near.Id());
				House.Write("name", "Near");
				House.Write("resupply_wh_ids", FValue::Ids({Far.Id()}));
				const FRecordset Route = Base::Search(Env["stock.route"], FDomain{{.Field = "supplied_wh_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Near.Id())}});
				CHECK_EQ(GivenName(Route), "Near: supplied from Far");
				const FRecordset Own = House.Add(Route, "To the shop");
				Base::Write(Far, Env.Vals({{"name", "Away"}}));
				House.Write("name", "Here");
				CHECK_EQ(GivenName(Route), "Here: supplied from Away");

				Base::Write(Route, Env.Vals({{"active", false}, {"name", "By boat"}})); // as somebody wants it
				Base::Write(Far, Env.Vals({{"name", "Far"}, {"delivery_steps", "pick_ship"}}));
				House.Write("reception_steps", "two_steps");
				CHECK_EQ(GivenName(Route), "By boat");
				CHECK(!InUse(Route));
				CHECK(InUse(Own));
				const FRecordset First = FRouteOfPeople(Env, Far.Id()).RulesOf(Route);
				CHECK_EQ(First.Num(), 1U);
				CHECK_EQ(First.Related("picking_type_id").Id(), Far.Related("pick_type_id").Id()); // it follows the steps all the same
				CHECK(!First.Get("location_dest_from_rule").AsBool());

				const FRecordset Address = Base::Create(Env["res.partner"], Env.Vals({{"name", "The new gate"}}));
				House.Write("partner_id", FValue::Ref(Address.Id()));
				CHECK_EQ(First.Related("partner_address_id").Id(), Address.Id());

				House.Write("resupply_wh_ids", FValue::Ids(std::vector<st_id>{}));
				House.Write("resupply_wh_ids", FValue::Ids({Far.Id()}));
				CHECK(InUse(Route));
				CHECK(InUse(Own));
			});
		});
	}

	void FromTheStartTests()
	{
		Run("stock: every company has a warehouse from the start, of its name, and a receipt opens with its operation", []
		{
			const FLocationWorld World; // the main company was there before Inventory, South came after it
			st_id Receipts = 0;
			AsSystem([&](FEnv& Env)
			{
				for (const st_id Company : {World.Company, World.South})
				{
					const FRecordset First = WarehousesOf(Env, Company);
					CHECK_EQ(First.Num(), 1U);
					CHECK_EQ(std::string(First.Get("name").AsStr()), std::string(Env["res.company"].Browse({Company}).Get("name").AsStr()));
					CHECK_EQ(std::string(First.Get("code").AsStr()), "WH001");
					const FWarehouseLook Wh(Env, First.Id());
					CHECK_EQ(Wh.Of("in_type_id").Related("company_id").Id(), Company);
					CHECK_EQ(Wh.Of("lot_stock_id").Related("company_id").Id(), Company);
					CHECK_EQ(Wh.PrefixOf("in_type_id"), "WH001/IN/");
					CHECK_EQ(Base::Search(Env["stock.rule"], FDomain{{.Field = "route_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env.Ref("stock.route_warehouse0_mto").Id())}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(First.Id())}}).Num(), 1U);
				}
				Receipts = WarehousesOf(Env, World.Company).Related("in_type_id").Id();
			});
			const FRemote Opened = On(World.AsClerk, "stock.picking", "default_get", FJsonDoc{{"context", {{"default_picking_type_code", "incoming"}}}});
			CHECK(Has(Opened.Body["values"].value("picking_type_id", FJsonDoc()).dump(), std::to_string(Receipts)));
		});

		Run("stock: a company gets no second warehouse, an archived one counts, and one without any gets it with the next version", []
		{
			const FLocationWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Upgrade = [&]
				{ Env["res.company"].CallDynamic("_make_missing_stock_places"); };
				const FRecordset First = WarehousesOf(Env, World.South);
				Upgrade();
				CHECK_EQ(WarehousesOf(Env, World.South).Ids(), First.Ids());
				Base::Write(First, Env.Vals({{"active", false}}));
				Upgrade();
				CHECK_EQ(WarehousesOf(Env, World.South).Ids(), First.Ids());
				CHECK(!WarehousesOf(Env, World.South).Get("active").AsBool());
				// As a company of a version before this one, which had none; an archived company is given one too.
				Base::Write(First, Env.Vals({{"company_id", FValue::Ref(World.Company)}, {"code", "OLD"}}));
				Base::Write(Env["res.company"].Browse({World.South}), Env.Vals({{"active", false}}));
				Upgrade();
				CHECK_EQ(WarehousesOf(Env, World.South).Num(), 1U);
				CHECK_EQ(std::string(WarehousesOf(Env, World.South).Get("name").AsStr()), "South");
				CHECK_EQ(WarehousesOf(Env, World.Company).Num(), 2U);
				// Made archived itself, its warehouse is there to be used the day the company is.
				const FContextScope Archived = Env.WithContext({{"default_active", false}});
				CHECK(WarehousesOf(Env, MakeCompany(Env, "Later")).Get("active").AsBool());
			});
		});
	}

	// The models of Inventory a record of which is of a company or of every one, from the registry.
	FStrings ModelsOfAnyCompany(const FEnv& Env)
	{
		FStrings Out;
		for (const auto& Model : Core::Owner(Env.Raw())->ModelRegistry->AllModels())
		{
			const bool bAnyCompany = std::ranges::any_of(Model->Fields, [](const Core::FField& Field)
			{ return Core::NameToText(Field.Name) == "company_id" && Field.Stored() && !Field.Computed() && !Field.bInherited && Field.Related.empty() && !Field.Required(); });
			if (Model->OriginApp == "stock" && !Model->bAbstract && !Model->bTransient && bAnyCompany)
			{
				Out.push_back(Model->NameText);
			}
		}
		return Out;
	}
	// Makes everything else that was made for the company everybody's, so that only `Model` can hold its deletion back.
	void LeaveOnly(const FEnv& Env, const FStrings& Models, const std::string& Model, st_id Company)
	{
		static constexpr auto OfItsWarehouse = FixedSet<std::string_view>({"stock.location", "stock.route", "stock.rule"});
		for (const std::string& Other : Models)
		{
			if (Other != Model && !OfItsWarehouse.contains(Other))
			{
				Base::Write(Base::Search(Env[Other], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}}.WithArchived()), Env.Vals({{"company_id", FValue()}}));
			}
		}
	}

	void CompanyGoneTests()
	{
		Run("stock: a company in which nothing moved is deleted with all of its warehouses, and nothing of them is left for everybody", []
		{
			const FLocationWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Kept = WarehousesOf(Env, World.South).Id();
				const auto Shared = [&](const char* Name, const FValue& Parent)
				{ return Base::Create(Env["stock.location"], Env.Vals({{"name", Name}, {"usage", "internal"}, {"company_id", FValue()}, {"location_id", Parent}})); };
				const FRecordset Hall = Shared("Hall", FValue());
				const FRecordset Shelf = Shared("Shelf in the hall", FValue::Ref(Hall.Id()));
				const std::string South = CountsOf(Env, FValue::Ids({World.South}));
				const st_id Short = MakeCompany(Env, "Short-lived");
				const FValue Its = FValue::Ref(Short);
				const FRecordset First = WarehousesOf(Env, Short);
				const FRecordset Second = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Second"}, {"code", "SEC"}, {"company_id", Its}, {"reception_steps", "three_steps"}}));
				Base::Write(First, Env.Vals({{"resupply_wh_ids", FValue::Ids({Second.Id()})}})); // by way of a transit place
				Base::Create(Env["stock.location"], Env.Vals({{"name", "Their shelf"}, {"usage", "internal"}, {"company_id", Its}}));
				// Their rule for putting goods away in places of every company goes, the places stay.
				const FRecordset PutAway = Base::Create(Env["stock.putaway.rule"], Env.Vals({{"location_in_id", FValue::Ref(Hall.Id())}, {"location_out_id", FValue::Ref(Shelf.Id())}, {"company_id", Its}}));
				// An operation that counts with another company's numbers leaves them to it.
				const st_id Numbers = Env["stock.warehouse"].Browse({Kept}).Related("in_type_id").Related("sequence_id").Id();
				const FRecordset Own = Second.Related("in_type_id").Related("sequence_id");
				Base::Write(Second.Related("in_type_id"), Env.Vals({{"sequence_id", FValue::Ref(Numbers)}}));
				Base::Unlink(Own);
				Base::Unlink(Env["res.company"].Browse({Short}));
				CHECK(Env["res.company"].Browse({Short}).Exists().IsEmpty());
				CHECK((First | Second).Exists().IsEmpty());
				CHECK(PutAway.Exists().IsEmpty() && (Hall | Shelf).Exists().Num() == 2);
				CHECK_EQ(CountsOf(Env, FValue::Ids({World.South})), South); // of South as many as before, and of nobody
				CHECK_EQ(Env["ir.sequence"].Browse({Numbers}).Exists().Num(), 1U);
			});
		});

		Run("stock: nothing of a deleted company is left for everybody, whichever model of Inventory it is of", []
		{
			const FLocationWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FStrings Models = ModelsOfAnyCompany(Env);
				CHECK(Models.size() >= 10); // from the registry: places, products, lots, ...
				for (const std::string& Model : Models)
				{
					const st_id Short = MakeCompany(Env, "Short-lived");
					const st_id One = Everything::MakeOne(Env, Model, 50, 0, Short);
					const FRecordset Record = Env[Model].Browse({One});
					Base::Write(Record, Env.Vals({{"company_id", FValue::Ref(Short)}}));
					LeaveOnly(Env, Models, Model, Short);
					std::string Refused;
					try
					{
						Env.Atomic([&]
						{ Base::Unlink(Env["res.company"].Browse({Short})); });
					}
					catch (const FError& Why)
					{
						Refused = Why.what();
					}
					Everything::Hold(Refused.empty() ? Record.Exists().IsEmpty() : Record.Related("company_id").Id() == Short, Model, "left without its company: " + Refused);
					Everything::Hold(Refused.empty() || Has(Refused, "is archived, not deleted"), Model, "refused in other words: " + Refused);
					Env.Rollback();
				}
			});
		});

		Run("stock: a company with goods, with lots, or for somebody without the right is not deleted, and keeps its warehouse", []
		{
			const FLocationWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Company = Env["res.company"].Browse({MakeCompany(Env, "Busy")});
				const FRecordset House = WarehousesOf(Env, Company.Id());
				const auto Refused = [&](const char* Words)
				{
					CHECK_ERROR(Words, Base::Unlink(Company));
					CHECK_EQ(WarehousesOf(Env, Company.Id()).Related("lot_stock_id").Exists().Num(), 1U);
				};
				const FRecordset Lamp = Base::Create(Env["product.product"], Env.Vals({{"name", "Lamp"}}));
				const FRecordset Lot = Base::Create(Env["stock.lot"], Env.Vals({{"name", "BUSY-1"}, {"product_id", FValue::Ref(Lamp.Id())}, {"company_id", FValue::Ref(Company.Id())}}));
				Refused("is archived, not deleted");
				Base::Unlink(Lot);
				const FRecordset Transfer = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(House.Related("in_type_id").Id())}}));
				Refused("");
				Base::Unlink(Transfer);
				Env.Commit();
			});
			const st_id Busy = World.South;
			CHECK_EQ(On(World.AsClerk, "res.company", "unlink", FJsonDoc{{"ids", {Busy}}}).Status, 403);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(WarehousesOf(Env, Busy).Related("in_type_id").Exists().Num(), 1U); });
		});
	}

	void StepTests()
	{
		Run("stock: a warehouse's steps decide which places are in use, where operations go, and the rules of its routes", []
		{
			const FLocationWorld World;
			const st_id Hub = MakeWarehouse(World.AsAdmin, "Hub", "HUB");
			const auto Steps = [&](const char* Field, const char* Value)
			{ CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {Hub}}, {"values", {{Field, Value}}}}).Status, 200); };

			Steps("reception_steps", "three_steps");
			Look(Hub, [&](const FWarehouseLook& Wh)
			{
				CHECK(Wh.IsActive("wh_input_stock_loc_id") && Wh.IsActive("wh_qc_stock_loc_id") && Wh.IsActive("qc_type_id") && Wh.IsActive("store_type_id"));
				CHECK_EQ(Wh.Into("in_type_id"), Wh.Of("wh_input_stock_loc_id").Id());
				CHECK_EQ(Wh.From("store_type_id"), Wh.Of("wh_qc_stock_loc_id").Id());
				CHECK_EQ(Wh.RulesOf("reception_route_id"), 2U);
				CHECK_EQ(Wh.NameHeldBy("reception_route_id"), "Hub: Receive in 3 steps");
			});
			Steps("reception_steps", "two_steps");
			Look(Hub, [&](const FWarehouseLook& Wh)
			{
				CHECK(Wh.IsActive("wh_input_stock_loc_id") && !Wh.IsActive("wh_qc_stock_loc_id") && !Wh.IsActive("qc_type_id"));
				CHECK_EQ(Wh.From("store_type_id"), Wh.Of("wh_input_stock_loc_id").Id());
				CHECK_EQ(Wh.RulesOf("reception_route_id"), 1U);
			});
			// Back to one step: the places are archived, not lost, and no rule of before is left over.
			Steps("reception_steps", "one_step");
			Look(Hub, [&](const FWarehouseLook& Wh)
			{
				CHECK(!Wh.IsActive("wh_input_stock_loc_id") && !Wh.IsActive("store_type_id") && Wh.Of("wh_input_stock_loc_id").Id() != 0);
				CHECK_EQ(Wh.Into("in_type_id"), Wh.Of("lot_stock_id").Id());
				CHECK_EQ(Wh.RulesOf("reception_route_id"), 0U);
			});

			Steps("delivery_steps", "pick_pack_ship");
			Look(Hub, [&](const FWarehouseLook& Wh)
			{
				CHECK(Wh.IsActive("wh_output_stock_loc_id") && Wh.IsActive("wh_pack_stock_loc_id") && Wh.IsActive("pick_type_id") && Wh.IsActive("pack_type_id"));
				CHECK_EQ(Wh.Into("pick_type_id"), Wh.Of("wh_pack_stock_loc_id").Id());
				CHECK_EQ(Wh.From("out_type_id"), Wh.Of("wh_output_stock_loc_id").Id());
				CHECK_EQ(Wh.RulesOf("delivery_route_id"), 3U);
			});
			Steps("delivery_steps", "pick_ship");
			Look(Hub, [&](const FWarehouseLook& Wh)
			{
				CHECK(Wh.IsActive("wh_output_stock_loc_id") && !Wh.IsActive("wh_pack_stock_loc_id") && !Wh.IsActive("pack_type_id"));
				CHECK_EQ(Wh.Into("pick_type_id"), Wh.Of("wh_output_stock_loc_id").Id());
				CHECK_EQ(Wh.RulesOf("delivery_route_id"), 2U);
				CHECK_EQ(Wh.NameHeldBy("delivery_route_id"), "Hub: Deliver in 2 steps");
			});
		});

		Run("stock: a new code renumbers the warehouse's operations, and a new name renames its routes", []
		{
			const FLocationWorld World;
			const st_id Hub = MakeWarehouse(World.AsAdmin, "Hub", "HUB");
			CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {Hub}}, {"values", {{"code", "HB2"}}}}).Status, 200);
			CHECK_EQ(On(World.AsAdmin, "stock.warehouse", "write", FJsonDoc{{"ids", {Hub}}, {"values", {{"name", "Big Hub"}}}}).Status, 200);
			Look(Hub, [&](const FWarehouseLook& Wh)
			{
				CHECK_EQ(Wh.NameHeldBy("view_location_id"), "HB2");
				CHECK_EQ(Wh.PrefixOf("in_type_id"), "HB2/IN/");
				CHECK_EQ(Wh.PrefixOf("qc_type_id"), "HB2/QC/");
				CHECK_EQ(Wh.NameHeldBy("reception_route_id"), "Big Hub: Receive in 1 step");
				CHECK_EQ(Wh.NameHeldBy("delivery_route_id"), "Big Hub: Deliver in 1 step");
			});
		});
	}

	// Whether a user finds a record of a model by searching, and may read it by its id.
	bool Sees(const Server::FHeaders& Who, const char* Model, st_id Id)
	{
		const FRemote Found = On(Who, Model, "search", FJsonDoc{{"domain", FJsonDoc::array({FJsonDoc::array({"id", "=", Id})})}, {"active_test", false}});
		const bool bFound = Found.Status == 200 && Found.Body["ids"].size() == 1;
		const bool bRead = On(Who, Model, "read", FJsonDoc{{"ids", {Id}}, {"fields", {"name"}}}).Status == 200;
		CHECK_EQ(bFound, bRead);
		return bFound && bRead;
	}

	void SightTests()
	{
		Run("stock: warehouses, their places and operations are seen in their own company only", []
		{
			const FLocationWorld World;
			MultiCompany(true);
			st_id Main = 0;
			AsSystem([&](FEnv& Env)
			{ Main = Env.Ref("base.main_company").Id(); });
			const st_id Here = MakeWarehouse(World.AsAdmin, "Here", "HERE");
			FJsonDoc Values{{"name", "Away"}, {"code", "AWAY"}, {"company_id", World.South}};
			const FRemote Made = On(World.AsAdmin, "stock.warehouse", "create", FJsonDoc{{"values", Values}, {"context", {{"allowed_company_ids", {Main, World.South}}}}});
			CHECK_EQ(Made.Status, 200);
			const st_id Away = Made.Body["id"].get<st_id>();
			st_id AwayStock = 0;
			st_id AwayIn = 0;
			st_id AwayRoute = 0;
			st_id HereStock = 0;
			st_id Shared = 0;
			Look(Away, [&](const FWarehouseLook& Wh)
			{
				AwayStock = Wh.Of("lot_stock_id").Id();
				AwayIn = Wh.Of("in_type_id").Id();
				AwayRoute = Wh.Of("delivery_route_id").Id();
				Shared = Wh.Env.Ref("stock.stock_location_customers").Id();
			});
			Look(Here, [&](const FWarehouseLook& Wh)
			{ HereStock = Wh.Of("lot_stock_id").Id(); });
			// Sal works in the main company alone.
			CHECK(Sees(World.AsClerk, "stock.warehouse", Here) && Sees(World.AsClerk, "stock.location", HereStock));
			CHECK(!Sees(World.AsClerk, "stock.warehouse", Away));
			CHECK(!Sees(World.AsClerk, "stock.location", AwayStock));
			CHECK(!Sees(World.AsClerk, "stock.picking.type", AwayIn));
			CHECK(!Sees(World.AsClerk, "stock.route", AwayRoute));
			CHECK(Sees(World.AsClerk, "stock.location", Shared)); // the places of no company are everybody's
			// The administrator, working in both, sees both; working in the main one only, as Sal does.
			CHECK(Sees(World.AsAdmin, "stock.warehouse", Here) && !Sees(World.AsAdmin, "stock.warehouse", Away));
		});
	}

	void AppsStockWarehouseTestsEach()
	{
		MadeWithTests();
		FromTheStartTests();
		RoutesOfPeopleTests();
		CompanyGoneTests();
		StepTests();
		SightTests();
	}
} // namespace

extern const FArea AppsStockWarehouseTests;
constinit const FArea AppsStockWarehouseTests("stock warehouses", {}, AppsStockWarehouseTestsEach);
