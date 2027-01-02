// The steps of a delivery, a receipt and a resupply come one after the other, as in Odoo since 18: confirming makes the first
// transfer alone, and each next one is made when the one before it is done, for what was done. Every scenario here is one of
// Odoo's own (addons/stock/tests: test_warehouse, test_stock_flow, test_move, test_proc_rule), told again in our words.
#include "Harness.h"
#include "StockChainWorld.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "stock/StockSteps.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockChainWorld;

namespace
{
	constexpr TMethod<void()> ApplyChainRoutes{"_apply_chain_routes"};
	constexpr TMethod<FVals()> OpenNext{"action_next_transfer"};

	FRecordset TransfersOf(const FEnv& Env, int64_t Document = 1)
	{
		return Base::Search(Env["stock.picking"], FDomain{{.Field = "origin_id", .OperatorCode = ST_EQ, .Value = FValue(Document)}}.OrderBy("id"));
	}
	// The moves made to take on what a move brought.
	FRecordset Onward(const FEnv& Env, st_id Move)
	{
		return MoveOf(Env, Move).Related("move_dest_ids");
	}
	// What the product's figures say is going out of the warehouse, and what will be left.
	std::pair<double, double> OutgoingAndLeft(const FEnv& Env, st_id Product)
	{
		const FRecordset Lamp = Env["product.product"].Browse({Product});
		const double Outgoing = NumberOf(Lamp, "outgoing_qty");
		const double Left = NumberOf(Lamp, "virtual_available");
		return {Outgoing, Left};
	}

	void DeliveryTests()
	{
		Run("stock in turn: confirming a delivery makes the pick alone; the pack comes when it is done, and the delivery when the pack is", []
		{
			const FChainWorld World("one_step", "pick_pack_ship");
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const st_id Pick = World.MakeNeed(Env, 4);
				MoveOf(Env, Pick).Call(Stock::FulfilNeeds);
				CHECK_EQ(TransfersOf(Env).Num(), uint32_t{1});
				CHECK(Onward(Env, Pick).IsEmpty());
				CHECK_EQ(StateOf(MoveOf(Env, Pick)), "assigned");
				CHECK_EQ(MoveOf(Env, Pick).Related("location_id").Id(), World.Shelf);
				CHECK_EQ(MoveOf(Env, Pick).Related("location_dest_id").Id(), World.Packing);
				CHECK_EQ(MoveOf(Env, Pick).Related("location_final_id").Id(), World.Customers);
				CHECK(OutgoingAndLeft(Env, World.Product) == std::make_pair(4.0, 6.0)); // promised to the customer already

				ValidatePacked(Env, TransferOf(Env, Pick));
				CHECK_EQ(TransfersOf(Env).Num(), uint32_t{2});
				const FRecordset Pack = Onward(Env, Pick);
				CHECK_EQ(Pack.Num(), uint32_t{1});
				CHECK_EQ(StateOf(Pack), "assigned");
				CHECK_EQ(NumberOf(Pack, "product_uom_qty"), 4.0);
				CHECK_EQ(Pack.Related("location_id").Id(), World.Packing);
				CHECK_EQ(Pack.Related("location_dest_id").Id(), World.Door);
				CHECK_EQ(Pack.Related("location_final_id").Id(), World.Customers);
				CHECK_EQ(std::string(Pack.Related("picking_id").Get("origin").AsStr()), "SO1");
				CHECK(OutgoingAndLeft(Env, World.Product) == std::make_pair(4.0, 6.0));

				ValidatePacked(Env, Pack.Related("picking_id"));
				CHECK_EQ(TransfersOf(Env).Num(), uint32_t{3});
				const FRecordset Ship = Onward(Env, Pack.Id());
				CHECK_EQ(StateOf(Ship), "assigned");
				CHECK_EQ(Ship.Related("location_dest_id").Id(), World.Customers);
				CHECK(OutgoingAndLeft(Env, World.Product) == std::make_pair(4.0, 6.0));

				ValidatePacked(Env, Ship.Related("picking_id"));
				CHECK_EQ(TransfersOf(Env).Num(), uint32_t{3});
				CHECK(Onward(Env, Ship.Id()).IsEmpty());
				CHECK(OutgoingAndLeft(Env, World.Product) == std::make_pair(0.0, 6.0));
				CheckStockHolds(Env);
			});
		});

		Run("stock in turn: in two steps the delivery is made when the pick is done, and in one step it is all there is", []
		{
			for (const char* Steps : {"pick_ship", "ship_only"})
			{
				const FChainWorld World("one_step", Steps);
				World.Receive(3);
				AsSystem([&](FEnv& Env)
				{
					const bool bPicks = std::string(Steps) == "pick_ship";
					const st_id First = World.MakeNeed(Env, 3);
					MoveOf(Env, First).Call(Stock::FulfilNeeds);
					CHECK_EQ(TransfersOf(Env).Num(), uint32_t{1});
					CHECK_EQ(MoveOf(Env, First).Related("location_dest_id").Id(), bPicks ? World.Door : World.Customers);
					TransferOf(Env, First).Call(Stock::ValidateTransfer);
					CHECK_EQ(TransfersOf(Env).Num(), bPicks ? uint32_t{2} : uint32_t{1});
					if (bPicks)
					{
						const FRecordset Ship = Onward(Env, First);
						CHECK_EQ(StateOf(Ship), "assigned");
						CHECK_EQ(Ship.Related("location_dest_id").Id(), World.Customers);
					}
					CheckStockHolds(Env);
				});
			}
		});

		Run("stock in turn: a part picked goes on alone; the rest joins the next transfer while it is open, and gets one of its own after", []
		{
			const FChainWorld World("one_step", "pick_ship");
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const auto RestOf = [&](st_id Move)
				{ return Base::Search(Env["stock.move"], FDomain{{.Field = "picking_id.backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(TransferOf(Env, Move).Id())}}); };
				const st_id Pick = World.MakeNeed(Env, 10);
				MoveOf(Env, Pick).Call(Stock::FulfilNeeds);
				DoSome(Env, Pick, 6);
				const FRecordset Ship = Onward(Env, Pick);
				CHECK_EQ(NumberOf(Ship, "product_uom_qty"), 6.0);
				CHECK_EQ(StateOf(Ship), "assigned");
				const FRecordset Rest = RestOf(Pick);
				CHECK_EQ(NumberOf(Rest, "product_uom_qty"), 4.0);
				CHECK(OutgoingAndLeft(Env, World.Product) == std::make_pair(10.0, 10.0)); // 6 at the door and 4 on the shelf
				Rest.Related("picking_id").Call(Stock::ValidateTransfer);
				CHECK_EQ(Onward(Env, Rest.Id()).Related("picking_id").Id(), Ship.Related("picking_id").Id());
				CHECK_EQ(NumberOf(Ship, "product_uom_qty") + NumberOf(Onward(Env, Rest.Id()) - Ship, "product_uom_qty"), 10.0);
				CheckStockHolds(Env);

				const st_id Second = World.MakeNeed(Env, 5, 0, 0, 2);
				MoveOf(Env, Second).Call(Stock::FulfilNeeds);
				DoSome(Env, Second, 2);
				const FRecordset Gone = Onward(Env, Second).Related("picking_id");
				Gone.Call(Stock::ValidateTransfer);
				const FRecordset Later = RestOf(Second);
				Later.Related("picking_id").Call(Stock::ValidateTransfer);
				CHECK(Onward(Env, Later.Id()).Related("picking_id").Id() != Gone.Id());
				CHECK_EQ(NumberOf(Onward(Env, Later.Id()), "product_uom_qty"), 3.0);
				CheckStockHolds(Env);
			});
		});

		Run("stock in turn: a pick cancelled leaves nothing behind; a pack cancelled makes no other, and its goods are proposed back to stock", []
		{
			const FChainWorld World("one_step", "pick_pack_ship");
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const st_id First = World.MakeNeed(Env, 2);
				MoveOf(Env, First).Call(Stock::FulfilNeeds);
				MoveOf(Env, First).Call(Stock::CancelMoves);
				CHECK_EQ(TransfersOf(Env).Num(), uint32_t{1});
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 0.0));
				const st_id Pick = World.MakeNeed(Env, 3, 0, 0, 2);
				MoveOf(Env, Pick).Call(Stock::FulfilNeeds);
				TransferOf(Env, Pick).Call(Stock::ValidateTransfer);
				const FRecordset Pack = Onward(Env, Pick);
				Pack.Call(Stock::CancelMoves);
				CHECK(Base::Search(Env["stock.move"], Stock::OpenMoves() && FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Packing)}, {.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue()}}).IsEmpty());
				const FRecordset Back = Base::Search(Env["stock.move"], FDomain{{.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Pick)}});
				CHECK_EQ(NumberOf(Back, "product_uom_qty"), 3.0);
				CHECK_EQ(StateOf(Back), "draft");
				CheckStockHolds(Env);
			});
		});

		Run("stock in turn: moves of one document go on together in one transfer, and those of another in their own", []
		{
			const FChainWorld World("one_step", "pick_ship");
			World.Receive(10);
			World.Receive(4, World.Desk);
			AsSystem([&](FEnv& Env)
			{
				const st_id Lamps = World.MakeNeed(Env, 5);
				const st_id Desks = World.MakeNeed(Env, 2, World.Desk);
				const st_id Other = World.MakeNeed(Env, 1, 0, 0, 2);
				Env["stock.move"].Browse({Lamps, Desks, Other}).Call(Stock::FulfilNeeds);
				CHECK_EQ(TransferOf(Env, Lamps).Id(), TransferOf(Env, Desks).Id());
				CHECK(TransferOf(Env, Lamps).Id() != TransferOf(Env, Other).Id());
				TransferOf(Env, Lamps).Call(Stock::ValidateTransfer);
				TransferOf(Env, Other).Call(Stock::ValidateTransfer);
				CHECK_EQ(Onward(Env, Lamps).Related("picking_id").Id(), Onward(Env, Desks).Related("picking_id").Id());
				CHECK(Onward(Env, Lamps).Related("picking_id").Id() != Onward(Env, Other).Related("picking_id").Id());
				CHECK_EQ(TransfersOf(Env).Num(), uint32_t{2});
			});
		});
	}

	void NextTransferTests()
	{
		Run("stock in turn: a transfer leads to the next one once there is one, to the list of them when there are several, and not to one cancelled", []
		{
			const FChainWorld World("one_step", "pick_ship");
			World.Receive(10);
			// What the button answers whoever presses it in a browser.
			const auto Pressed = [](st_id Transfer)
			{
				const FRemote Answer = On(LogIn("admin", AdminPw), "stock.picking", "call/action_next_transfer", {{"ids", {Transfer}}});
				CHECK_EQ(Answer.Status, 200);
				return Answer.Body.value("result", FJsonDoc::object());
			};
			st_id From = 0;
			st_id First = 0;
			st_id Other = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Pick = World.MakeNeed(Env, 5);
				const st_id Desks = World.MakeNeed(Env, 1, World.Desk);
				Env["stock.move"].Browse({Pick, Desks}).Call(Stock::FulfilNeeds);
				const FRecordset Picking = TransferOf(Env, Pick);
				CHECK(!Picking.Get("show_next_pickings").AsBool());
				CHECK_ERROR("its next step is made when it is done", Picking.Call(OpenNext));
				DoSome(Env, Pick, 5);
				CHECK(Picking.Get("show_next_pickings").AsBool());
				const FRecordset Ship = Onward(Env, Pick).Related("picking_id");
				const FVals One = Picking.Call(OpenNext);
				CHECK_EQ(One.Get("res_id").AsInt(), int64_t{Ship.Id()});
				CHECK_EQ(One.Get("view_mode").AsStr(), "form");
				CHECK(!Ship.Get("show_next_pickings").AsBool());

				// A second transfer that takes from the same pick: both are listed.
				const FRecordset Second = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}})});
				Base::Write(Second.Related("move_ids"), Env.Vals({{"move_orig_ids", FValue::Ids(&Pick, 1)}}));
				CHECK_EQ(Picking.Call(OpenNext).Get("view_mode").AsStr(), "list,form");
				From = Picking.Id();
				First = Ship.Id();
				Other = Second.Id();
				Env.Commit();
			});
			const FJsonDoc Both = Pressed(From);
			CHECK_EQ(Both.value("res_ids", FJsonDoc()), FJsonDoc({First, Other}));
			CHECK_EQ(Both.value("res_model", ""), "stock.picking");
			AsSystem([&](FEnv& Env)
			{
				Env["stock.picking"].Browse({Other}).Related("move_ids").Call(Stock::CancelMoves);
				Env.Commit();
			});
			CHECK_EQ(Pressed(From).value("res_id", st_id{0}), First);
		});
	}

	void ReceiptTests()
	{
		Run("stock in turn: a receipt is announced alone; what came is inspected, then stored, each step made when the one before is done", []
		{
			const FChainWorld World("three_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Receipt = World.Announce(Env, 5);
				CHECK(Onward(Env, Receipt).IsEmpty());
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain()).Num(), uint32_t{1});
				DoSome(Env, Receipt, 7); // more than was announced
				const FRecordset Inspect = Onward(Env, Receipt);
				CHECK_EQ(Inspect.Num(), uint32_t{1});
				CHECK_EQ(NumberOf(Inspect, "product_uom_qty"), 7.0);
				CHECK_EQ(Inspect.Related("location_dest_id").Id(), World.Quality);
				CHECK(Onward(Env, Inspect.Id()).IsEmpty());
				Base::Write(Inspect.Related("move_line_ids"), Env.Vals({{"inspection_result", "accepted"}}));
				Inspect.Call(Stock::FinishMoves, false);
				const FRecordset Store = Onward(Env, Inspect.Id());
				CHECK_EQ(StateOf(Store), "assigned");
				CHECK_EQ(Store.Related("location_dest_id").Id(), World.Shelf);
				Store.Call(Stock::FinishMoves, false);
				CHECK(World.OnShelf(Env) == std::make_pair(7.0, 0.0));
				CheckStockHolds(Env);
			});
		});
	}

	void UpgradeTests()
	{
		Run("stock in turn: a warehouse from before gets the steps of now; what it had begun is finished as it was, and is counted once", []
		{
			const FChainWorld World("one_step", "pick_pack_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Begun = FChainWorld::Answer(Env, World.MakeNeed(Env, 4));
				CHECK_EQ(Begun.size(), size_t(3));
				for (const st_id Move : Begun) // as they were written before
				{
					Base::Write(MoveOf(Env, Move), Env.Vals({{"location_final_id", FValue::Ref(World.Customers)}}));
				}
				const FRecordset Hub = Env["stock.warehouse"].Browse({World.Warehouse});
				const FRecordset Inventory = Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "stock"}});
				Base::Write(Inventory, Env.Vals({{"latest_version", "1.1"}}));
				Hub.Call(ApplyChainRoutes);
				CHECK(OutgoingAndLeft(Env, World.Product) == std::make_pair(4.0, 6.0));
				const FRecordset Rules = Hub.Related("delivery_route_id").Related("rule_ids");
				CHECK_EQ(Rules.Num(), uint32_t{3});
				CHECK_EQ(Rules.Filtered([](const FRecordset& Rule)
				{ return Rule.Get("action").AsStr() == "pull"; })
				             .Num(),
				         uint32_t{1});
				// A lead time somebody gives a rule stays, whenever this runs again, and so does a rule they add.
				Base::Write(Rules, Env.Vals({{"delay", 2}}));
				Base::Write(Inventory, Env.Vals({{"latest_version", "1.2"}}));
				const FRecordset ToOrder = Env.Ref("stock.route_warehouse0_mto").Related("rule_ids")[0];
				Base::Write(ToOrder, Env.Vals({{"procure_method", "make_to_stock"}}));
				const FRecordset Pull = Rules.Filtered([](const FRecordset& Rule)
				{ return Rule.Get("action").AsStr() == "pull"; });
				const FRecordset Added = Base::Create(Env["stock.rule"], Env.Vals({{"name", "Ours"}, {"action", "pull"}, {"procure_method", "make_to_stock"}, {"route_id", Pull.Get("route_id")}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"company_id", Pull.Get("company_id")}, {"location_src_id", FValue::Ref(World.Quality)}, {"location_dest_id", Pull.Get("location_dest_id")}, {"picking_type_id", Pull.Get("picking_type_id")}}));
				Hub.Call(ApplyChainRoutes);
				CHECK(!Added.Exists().IsEmpty());
				Base::Unlink(Added);
				Base::Write(Hub, Env.Vals({{"code", "HUBS"}})); // renamed: called anew, and nothing else of it
				CHECK_EQ(std::string(ToOrder.Get("procure_method").AsStr()), "make_to_stock");
				CHECK(ToOrder.Get("name").AsStr().starts_with("HUBS: "));
				Base::Write(ToOrder, Env.Vals({{"procure_method", "make_to_order"}}));
				CHECK_EQ(Hub.Related("delivery_route_id").Related("rule_ids").Filtered([](const FRecordset& Rule)
				{ return Rule.Get("delay").AsInt() == 2; })
				             .Num(),
				         uint32_t{3});

				for (const st_id Move : Begun)
				{
					ValidatePacked(Env, TransferOf(Env, Move));
				}
				CHECK_EQ(StatesOf(Env, Begun), "done done done");
				CHECK_EQ(TransfersOf(Env).Num(), uint32_t{3}); // none made beside them
				const st_id Next = World.MakeNeed(Env, 1, 0, 0, 2);
				MoveOf(Env, Next).Call(Stock::FulfilNeeds);
				CHECK_EQ(TransfersOf(Env, 2).Num(), uint32_t{1});
				CheckStockHolds(Env);
			});
		});
	}

	void AppsStockInTurnTestsEach()
	{
		DeliveryTests();
		NextTransferTests();
		ReceiptTests();
		UpgradeTests();
	}
} // namespace

extern const FArea AppsStockInTurnTests;
constinit const FArea AppsStockInTurnTests("stock-in-turn", {}, AppsStockInTurnTestsEach);
