// Replenishment rules in Inventory alone, without the Purchase app: brought from the warehouse that supplies this one, by the
// button, by a delivery that leaves too little and by the daily job; the Replenish window; the screens; and who may do what.
// What buying adds is tested in PurchaseNeedTests.cpp.
#include "Harness.h"
#include "StockChainWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "stock/StockReplenish.h"
#include "worlds/LoginWorld.h"

#include <array>
#include <cstddef>
#include <string>
#include <utility>

using namespace Strata;
using namespace StockChainWorld;

namespace
{
	constexpr const char* RuleModel = "stock.warehouse.orderpoint";

	// Hub, which is supplied by Far, where twenty lamps are.
	struct FSuppliedWorld : FEngineWorld
	{
		st_id FarShelf = 0;

		FSuppliedWorld() noexcept(false)
			: FarShelf(MakeOtherWarehouse())
		{
			Receive(20, 0, FarShelf);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({Product}), Env.Vals({{"is_storable", true}}));
				const FRecordset Hub = Env["stock.warehouse"].Browse({Warehouse});
				const st_id Far = Env["stock.location"].Browse({FarShelf}).Related("warehouse_id").Id();
				Base::Write(Hub, Env.Vals({{"resupply_wh_ids", FValue::Ids(&Far, 1)}}));
				Base::Write(Env["product.product"].Browse({Product}), Env.Vals({{"route_ids", FValue::Ids(Hub.Related("resupply_route_ids"))}}));
				Env.Commit();
			});
		}
		FSuppliedWorld(const FSuppliedWorld&) = delete;
		FSuppliedWorld& operator=(const FSuppliedWorld&) = delete;
		FSuppliedWorld(FSuppliedWorld&&) = delete;
		FSuppliedWorld& operator=(FSuppliedWorld&&) = delete;
		~FSuppliedWorld() = default;

		// A rule for a product (the lamp when none) in Hub: its id.
		[[nodiscard]] st_id Limits(double Least, double Most, const char* Trigger, st_id Item = 0) const
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{
				Out = Base::Create(Env[RuleModel], Env.Vals({{"product_id", FValue::Ref((Item != 0) ? Item : Product)}, {"warehouse_id", FValue::Ref(Warehouse)}, {"product_min_qty", FValue(Least)}, {"product_max_qty", FValue(Most)}, {"trigger", Trigger}})).Id();
				Env.Commit();
			});
			return Out;
		}
		// How many lamps are held in Far, for what is to go to Hub.
		[[nodiscard]] double HeldInFar(const FEnv& Env) const
		{
			return FEngineWorld::OnShelf(Env, FarShelf, Product).second;
		}
	};

	void RuleTests()
	{
		Run("stock replenishment: what a warehouse lacks is brought from the one that supplies it, up to the most, and once", []
		{
			const FSuppliedWorld World;
			const st_id Id = World.Limits(5, 8, "manual");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rule = Env[RuleModel].Browse({Id});
				CHECK_EQ(std::string(Rule.Get("name").AsStr()), "OP/00001");
				CHECK_EQ(NumberOf(Rule, "qty_forecast"), 0.0);
				CHECK_EQ(NumberOf(Rule, "qty_to_order"), 8.0);
				CHECK(Rule.Get("deadline_date").AsDate() == Today());
				Rule.Call(Stock::Replenish);
				CHECK_EQ(World.HeldInFar(Env), 8.0);
				CHECK_EQ(NumberOf(Rule, "qty_forecast"), 8.0);
				CHECK_EQ(NumberOf(Rule, "qty_to_order"), 0.0);
				Rule.Call(Stock::Replenish);
				CHECK_EQ(World.HeldInFar(Env), 8.0);
				// In whole ones of the unit the rule names; without one, exactly what is missing: nobody sells it here.
				Base::Write(Rule, Env.Vals({{"product_min_qty", 9.0}, {"product_max_qty", 9.0}}));
				CHECK_EQ(NumberOf(Rule, "qty_to_order"), 1.0);
				Base::Write(Rule, Env.Vals({{"replenishment_uom_id", FValue::Ref(Env.Ref("stock.uom_dozens").Id())}}));
				CHECK_EQ(NumberOf(Rule, "qty_to_order"), 12.0);
				CHECK_ERROR("does not convert to the product's", Env.Atomic([&]
				{ Base::Write(Rule, Env.Vals({{"replenishment_uom_id", FValue::Ref(Env.Ref("stock.uom_kg").Id())}})); }));
			});
		});

		Run("stock replenishment: a delivery that leaves too little has more brought at once, and the daily job looks after the rest", []
		{
			const FSuppliedWorld World;
			World.Receive(6);
			const st_id Id = World.Limits(5, 8, "auto");
			AsSystem([&](FEnv& Env)
			{
				const auto Send = [&](double Quantity)
				{ Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, Quantity)}).Call(Stock::ConfirmMoves); };
				Send(1);
				CHECK_EQ(World.HeldInFar(Env), 0.0); // five are left
				Send(1);
				CHECK_EQ(World.HeldInFar(Env), 4.0);
				Base::Write(Env[RuleModel].Browse({Id}), Env.Vals({{"product_min_qty", 10.0}, {"product_max_qty", 10.0}}));
				Env[RuleModel].CallDynamic("_cron_replenish");
				CHECK_EQ(World.HeldInFar(Env), 6.0);
			});
		});

		Run("stock replenishment: a product nobody brings is told about on its rule once, and holds up neither a delivery nor the other rules", []
		{
			const FSuppliedWorld World;
			World.Receive(6, World.Desk);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"is_storable", true}, {"responsible_id", FValue::Ref(Env.Ref("base.user_admin").Id())}}));
				Env.Commit();
			});
			const st_id Desks = World.Limits(5, 8, "auto", World.Desk);
			const st_id Lamps = World.Limits(5, 8, "auto");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 3, 0, World.Desk)});
				Move.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Move), "assigned");
				CHECK_EQ(Env[RuleModel].Browse({Desks}).Related("activity_ids").Num(), 1U);
				Env[RuleModel].CallDynamic("_cron_replenish");
				CHECK_EQ(Env[RuleModel].Browse({Desks}).Related("activity_ids").Num(), 1U);
				CHECK(Env[RuleModel].Browse({Lamps}).Related("activity_ids").IsEmpty());
				CHECK_EQ(World.HeldInFar(Env), 8.0);
				CHECK_ERROR("Desk", Env[RuleModel].Browse({Desks}).Call(Stock::Replenish)); // whoever presses the button is told
			});
		});
	}

	void ScreenTests()
	{
		Run("stock replenishment: Replenish on a product brings so much of it now, and opens the transfer that does", []
		{
			const FSuppliedWorld World;
			const Server::FHeaders& Admin = World.AsAdmin;
			const auto Launch = [&](double Quantity)
			{
				const FRemote Window = On(Admin, "product.replenish", "create", FJsonDoc{{"values", {{"product_id", World.Product}, {"warehouse_id", World.Warehouse}, {"quantity", Quantity}}}});
				CHECK_EQ(Window.Status, 200);
				return On(Admin, "product.replenish", "call/launch_replenishment", FJsonDoc{{"ids", {Window.Body.at("id")}}, {"args", FJsonDoc::array()}});
			};
			const FRemote Made = Launch(3);
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(Made.Body.at("result").value("res_model", ""), "stock.picking");
			CHECK_EQ(Launch(0).Status, 422);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(World.HeldInFar(Env), 3.0);
				const FRecordset Opened = Env["stock.picking"].Browse({Made.Body.at("result").at("res_id").get<st_id>()});
				CHECK_EQ(Opened.Related("move_ids").Related("product_id").Id(), World.Product);
				CHECK_EQ(NumberOf(Opened.Related("move_ids"), "product_uom_qty"), 3.0);
			});
		});

		Run("stock replenishment: the list has what runs short though nobody made a rule for it, and names no vendor", []
		{
			const FSuppliedWorld World;
			AsSystem([&](FEnv& Env)
			{
				Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 4)}).Call(Stock::ConfirmMoves);
				Env.Commit();
			});
			const Server::FHeaders& Admin = World.AsAdmin;
			const FJsonDoc Nobody{{"ids", FJsonDoc::array()}, {"args", FJsonDoc::array()}};
			const FRemote Opened = On(Admin, RuleModel, "call/action_open_orderpoints", Nobody);
			CHECK_EQ(Opened.Status, 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Opened.Body.at("result").at("id").get<st_id>(), Env.Ref("stock.action_orderpoints").Id());
				const FRecordset Rule = Base::Search(Env[RuleModel], FDomain());
				CHECK_EQ(Rule.Num(), 1U);
				CHECK_EQ(Rule.Related("product_id").Id(), World.Product);
				CHECK_EQ(NumberOf(Rule, "qty_to_order"), 4.0);
			});
			for (const char* Kind : {"list", "form"})
			{
				const std::string Screen = FEngineWorld::Screen(Admin, RuleModel, Kind);
				CHECK(Has(Screen, "action_replenish") && !Has(Screen, "vendor_id") && !Has(Screen, "supplier_id"));
			}
			CHECK(Has(FEngineWorld::Screen(Admin, "product.product", "form"), "Reordering Rules"));
			CHECK(Has(FEngineWorld::Screen(Admin, "product.product", "form"), "string=\"Replenish\""));
			// Inventory's users see the rules and change none; whoever has no role in it sees nothing of them.
			CHECK_EQ(On(World.AsClerk, RuleModel, "search_read", FJsonDoc{{"fields", {"name"}}}).Body.at("records").size(), size_t{1});
			CHECK(On(World.AsClerk, RuleModel, "call/action_open_orderpoints", Nobody).Status >= 400);
			CHECK(!Has(FEngineWorld::Screen(World.AsClerk, "product.product", "form"), "string=\"Replenish\""));
			// Who may only look at the rules is offered no button that would refuse them.
			for (const char* Kind : {"list", "form"})
			{
				for (const char* Button : {"name=\"action_replenish\"", "name=\"action_replenish_auto\"", "name=\"open_snooze\""})
				{
					CHECK(Has(FEngineWorld::Screen(Admin, RuleModel, Kind), Button));
					CHECK(!Has(FEngineWorld::Screen(World.AsClerk, RuleModel, Kind), Button));
				}
			}
			CHECK(Has(FEngineWorld::Screen(Admin, RuleModel, "form"), "action_replenishment_info"));
			CHECK(!Has(FEngineWorld::Screen(World.AsClerk, RuleModel, "form"), "action_replenishment_info"));
			CHECK(On(World.AsNobody, RuleModel, "search_read", FJsonDoc{{"fields", {"name"}}}).Status >= 400);
		});
	}

	// StockSweepTests.cpp tries the same of the rules themselves.
	void HiddenTests()
	{
		Run("stock replenishment: the Replenish window takes nothing of a company its user does not work in, and does not say what it is", []
		{
			const FSuppliedWorld World;
			const st_id AwayShelf = FSuppliedWorld::MakeOtherWarehouse(World.South);
			st_id Item = 0;
			st_id House = 0;
			st_id Route = 0;
			AsSystem([&](FEnv& Env)
			{
				Item = Base::Create(Env["product.product"], Env.Vals({{"name", "Secret"}, {"company_id", FValue::Ref(World.South)}})).Id();
				Route = Base::Create(Env["stock.route"], Env.Vals({{"name", "Secret"}, {"product_selectable", true}, {"company_id", FValue::Ref(World.South)}})).Id();
				const FRecordset Away = Env["stock.location"].Browse({AwayShelf}).Related("warehouse_id");
				Base::Write(Away, Env.Vals({{"name", "Secret"}}));
				House = Away.Id();
				Env.Commit();
			});
			const FJsonDoc InHub{{"allowed_company_ids", {World.Company}}};
			const FJsonDoc Good{{"product_id", World.Product}, {"warehouse_id", World.Warehouse}, {"quantity", 1}};
			const FRemote Window = On(World.AsAdmin, "product.replenish", "create", FJsonDoc{{"values", Good}, {"context", InHub}});
			CHECK_EQ(Window.Status, 200);
			for (const auto& [Field, Hidden] : std::to_array<std::pair<const char*, st_id>>({{"product_id", Item}, {"warehouse_id", House}, {"route_id", Route}}))
			{
				FJsonDoc Bad = Good;
				Bad[Field] = Hidden;
				const FRemote Made = On(World.AsAdmin, "product.replenish", "create", FJsonDoc{{"values", Bad}, {"context", InHub}});
				const FRemote Changed = On(World.AsAdmin, "product.replenish", "write", FJsonDoc{{"ids", {Window.Body.at("id")}}, {"values", {{Field, Hidden}}}, {"context", InHub}});
				CHECK_EQ(Made.Status, 403);
				CHECK_EQ(Changed.Status, 403);
				CHECK(!Has(Made.Error(), "Secret") && !Has(Changed.Error(), "Secret"));
			}
		});
	}

	void StockReplenishTestsEach()
	{
		RuleTests();
		HiddenTests();
		ScreenTests();
	}
} // namespace

extern const FArea AppsStockReplenishTests;
constinit const FArea AppsStockReplenishTests("stock replenishment", {}, StockReplenishTestsEach);
