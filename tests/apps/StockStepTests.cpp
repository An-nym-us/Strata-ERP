// What each step of a chain may do: a pick takes from the shelves, an inspection decides on every line and sets apart what
// it rejects, what waits for an order goes to that order, packages are shipped whole; and part of a move done by itself.
#include "StockChainWorld.h"
#include "Harness.h"
#include "StockReturnWorld.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "stock/StockSteps.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockChainWorld;

// Beside the namespace, not inside a test: a method's key is given its number when the tests are loaded.
static constexpr TMethod<bool()> AcceptAll{"action_accept_all"};

namespace
{
	FRecordset LinesOf(const FEnv& Env, st_id Move)
	{
		return MoveOf(Env, Move).Related("move_line_ids");
	}
	// Receives `Quantity` of the lamp from a vendor into a warehouse that inspects: the receipt's move and the inspection's.
	std::pair<st_id, st_id> ReceiveToInspect(const FChainWorld& World, const FEnv& Env, double Quantity)
	{
		const st_id Receipt = World.Announce(Env, Quantity);
		MoveOf(Env, Receipt).Call(Stock::FinishMoves, false);
		return {Receipt, MoveOf(Env, Receipt).Related("move_dest_ids").Id()};
	}

	void InspectionTests()
	{
		Run("stock steps: an inspection decides on every line; what is accepted goes on, what is rejected lies in quarantine with its return proposed", []
		{
			const FChainWorld World("three_steps");
			CHECK(World.Quarantine != 0);
			AsSystem([&](FEnv& Env)
			{
				const st_id Vendor = Base::Create(Env["res.partner"], Env.Vals({{"name", "Glass Works"}})).Id();
				const st_id Receipt = World.Announce(Env, 10);
				Base::Write(TransferOf(Env, Receipt), Env.Vals({{"partner_id", FValue::Ref(Vendor)}}));
				MoveOf(Env, Receipt).Call(Stock::FinishMoves, false);
				const FRecordset Inspect = MoveOf(Env, Receipt).Related("move_dest_ids");
				CHECK(Inspect.Related("move_dest_ids").IsEmpty()); // stored once somebody has decided
				CHECK_ERROR("whether its goods are accepted or rejected", Inspect.Related("picking_id").Call(Stock::ValidateTransfer));
				CHECK_EQ(StateOf(Inspect), "assigned");
				// 7 good, 3 broken.
				const FRecordset Good = LinesOf(Env, Inspect.Id());
				Base::Write(Good, Env.Vals({{"quantity", FValue(7.0)}}));
				Base::Write(FEngineWorld::MakeLine(Env, Inspect, World.Input, 3), Env.Vals({{"inspection_result", "rejected"}}));
				Inspect.Related("picking_id").Call(AcceptAll);
				CHECK_EQ(std::string(Good.Get("inspection_result").AsStr()), "accepted");
				Inspect.Related("picking_id").Call(Stock::ValidateTransfer);
				CHECK(FEngineWorld::OnShelf(Env, World.Quality, World.Product) == std::make_pair(7.0, 7.0));
				CHECK(FEngineWorld::OnShelf(Env, World.Quarantine, World.Product) == std::make_pair(3.0, 0.0));
				const FRecordset Store = Inspect.Related("move_dest_ids");
				CHECK_EQ(NumberOf(Store, "product_uom_qty"), 7.0); // the shelves get what was accepted
				CHECK_EQ(StateOf(Store), "assigned");
				CHECK(Base::Search(Env["stock.picking"], FDomain{{"backorder_id", ST_EQ, FValue::Ref(Inspect.Related("picking_id").Id())}}).IsEmpty());
				// The way back, of the receipt, to who sent it.
				const FRecordset Back = Base::Search(Env["stock.move"], FDomain{{.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Receipt)}});
				CHECK_EQ(Back.Ids().size(), size_t(1));
				CHECK_EQ(StateOf(Back), "draft");
				CHECK_EQ(NumberOf(Back, "product_uom_qty"), 3.0);
				CHECK(Back.Get("to_refund").AsBool());
				CHECK_EQ(Back.Related("location_id").Id(), World.Quarantine);
				CHECK_EQ(Back.Related("location_dest_id").Id(), World.Vendors);
				CHECK_EQ(Back.Related("picking_id").Related("partner_id").Id(), Vendor);
				CHECK_EQ(Back.Related("picking_id").Related("return_id").Id(), TransferOf(Env, Receipt).Id());
				Back.Related("picking_id").Call(Stock::ValidateTransfer);
				CHECK(FEngineWorld::OnShelf(Env, World.Quarantine, World.Product) == std::make_pair(0.0, 0.0));
				CheckStockHolds(Env);
			});
		});

		Run("stock steps: all of it rejected, nothing goes on; without a place for it, or a vendor behind it, it is refused or stays", []
		{
			const FChainWorld World("three_steps");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Inspects = Env["stock.warehouse"].Browse({World.Warehouse}).Related("qc_type_id");
				const auto [Receipt, Inspect] = ReceiveToInspect(World, Env, 4);
				Base::Write(LinesOf(Env, Inspect), Env.Vals({{"inspection_result", "rejected"}}));
				Base::Write(Inspects, Env.Vals({{"reject_location_id", FValue()}}));
				CHECK_ERROR("where rejected goods go", MoveOf(Env, Inspect).Call(Stock::FinishMoves, false));
				Base::Write(Inspects, Env.Vals({{"reject_location_id", FValue::Ref(World.Quarantine)}}));
				MoveOf(Env, Inspect).Call(Stock::FinishMoves, false);
				CHECK(MoveOf(Env, Inspect).Related("move_dest_ids").IsEmpty()); // there is nothing to store
				CHECK(FEngineWorld::OnShelf(Env, World.Quarantine, World.Product) == std::make_pair(4.0, 0.0));
				// Goods inspected that no vendor sent: they stay in quarantine until somebody decides.
				const st_id Moved = World.MakeMove(Env, World.Shelf, World.Quality, Inspects.Id(), 1);
				const FRecordset Brought = MoveOf(Env, World.MakeMove(Env, Env.Ref("stock.location_production").Id(), World.Shelf, 0, 1));
				Brought.Call(Stock::FinishMoves, false);
				MoveOf(Env, Moved).Call(Stock::ConfirmMoves);
				Base::Write(LinesOf(Env, Moved), Env.Vals({{"inspection_result", "rejected"}}));
				const size_t Drafts = Base::Search(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}}).Ids().size();
				MoveOf(Env, Moved).Call(Stock::FinishMoves, false);
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain{{"state", ST_EQ, "draft"}}).Ids().size(), Drafts);
				CHECK(FEngineWorld::OnShelf(Env, World.Quarantine, World.Product) == std::make_pair(5.0, 0.0));
				CheckStockHolds(Env);
			});
		});
	}

	// Brings 10 to the door, has the order ask for 6, and takes 4 back by the step before the delivery.
	void TakeStepBack(const char* Steps)
	{
		const FChainWorld World("one_step", Steps, EDeliverySteps::AllAtOnce);
		World.Receive(10);
		AsSystem([&](FEnv& Env)
		{
			const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 10));
			for (size_t Step = 0; Step + 1 < Chain.size(); ++Step)
			{
				DoSome(Env, Chain.at(Step), 10);
			}
			const FRecordset Delivery = MoveOf(Env, Chain.back());
			const FRecordset Before = MoveOf(Env, Chain.at(Chain.size() - 2));
			Base::Write(Delivery, Env.Vals({{"product_uom_qty", FValue(6.0)}}));
			CHECK_EQ(NumberOf(Delivery, "quantity"), 0.0); // it let go of all
			const st_id Back = StockReturnWorld::FReturnWorld::Returned(Env, Before.Related("picking_id").Id(), 4, true);
			CHECK_EQ(StateOf(Env["stock.picking"].Browse({Back})), "done");
			CHECK(FEngineWorld::OnShelf(Env, Before.Related("location_id").Id(), World.Product) == std::make_pair(4.0, 0.0));
			Delivery.Call(Stock::ReserveMoves);
			CHECK_EQ(StateOf(Delivery), "assigned");
			CHECK(FEngineWorld::OnShelf(Env, World.Door, World.Product) == std::make_pair(6.0, 6.0));
			CheckStockHolds(Env);
		});
	}

	void OwnGoodsTests()
	{
		Run("stock steps: a part of a pick is taken back from the door", []
		{ TakeStepBack("pick_ship"); });
		Run("stock steps: a part of what was packed is taken back from the door, without a package", []
		{ TakeStepBack("pick_pack_ship"); });

		Run("stock steps: a pick takes nothing picked before, and what waits for one order is not handed over for another", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> First = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 4));
				const std::vector<st_id> Second = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 4, 0, 0, 2));
				MoveOf(Env, First.at(0)).Call(Stock::FinishMoves, false);
				CHECK_EQ(StatesOf(Env, First), "done assigned");
				// The second order's delivery says it takes them.
				const st_id Taken = FEngineWorld::MakeLine(Env, MoveOf(Env, Second.at(1)), World.Door, 4).Id();
				CHECK_ERROR("waits for the order it was brought for", MoveOf(Env, Second.at(1)).Call(Stock::FinishMoves, false));
				Base::Unlink(Env["stock.move.line"].Browse({Taken}));
				// Its pick says it takes them.
				Base::Write(LinesOf(Env, Second.at(0)), Env.Vals({{"location_id", FValue::Ref(World.Door)}}));
				CHECK_ERROR("A pick takes goods off the shelves", MoveOf(Env, Second.at(0)).Call(Stock::FinishMoves, false));
				Base::Write(LinesOf(Env, Second.at(0)), Env.Vals({{"location_id", FValue::Ref(World.Shelf)}}));
				MoveOf(Env, Second.at(0)).Call(Stock::FinishMoves, false);
				Env["stock.move"].Browse({First.at(1), Second.at(1)}).Call(Stock::FinishMoves, false);
				CHECK_EQ(StatesOf(Env, First) + " " + StatesOf(Env, Second), "done done done done");
				CheckStockHolds(Env);
			});
		});

		Run("stock steps: what is lost where goods wait for their order is written off, whoever it was for", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 4));
				MoveOf(Env, Chain.at(0)).Call(Stock::FinishMoves, false);
				const FRecordset Lost = MoveOf(Env, World.MakeMove(Env, World.Door, Env.Ref("stock.stock_location_inventory").Id(), 0, 1));
				FEngineWorld::MakeLine(Env, Lost, World.Door, 1);
				Lost.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Lost), "done");
				CHECK(FEngineWorld::OnShelf(Env, World.Door, World.Product) == std::make_pair(3.0, 3.0));
				CheckStockHolds(Env);
			});
		});

		Run("stock steps: a package brought to the door is shipped whole, not opened there", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 4));
				const st_id Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "BOX1"}})).Id();
				Base::Write(LinesOf(Env, Chain.at(0)), Env.Vals({{"result_package_id", FValue::Ref(Box)}}));
				MoveOf(Env, Chain.at(0)).Call(Stock::FinishMoves, false);
				const FRecordset Line = LinesOf(Env, Chain.at(1));
				CHECK_EQ(Line.Related("package_id").Id(), Box);
				Base::Write(Line, Env.Vals({{"result_package_id", FValue()}}));
				CHECK_ERROR("Package \"BOX1\" is not opened at the door", MoveOf(Env, Chain.at(1)).Call(Stock::FinishMoves, false));
				Base::Write(Line, Env.Vals({{"result_package_id", FValue::Ref(Box)}}));
				MoveOf(Env, Chain.at(1)).Call(Stock::FinishMoves, false);
				CHECK_EQ(StatesOf(Env, Chain), "done done");
			});
		});
	}

	void PackTests()
	{
		Run("stock steps: what is packed leaves the packing in a package, every line of it", []
		{
			const FChainWorld World("one_step", "pick_pack_ship", EDeliverySteps::AllAtOnce);
			World.Receive(6);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 6));
				MoveOf(Env, Chain.at(0)).Call(Stock::FinishMoves, false); // the pick needs none
				const FRecordset Pack = MoveOf(Env, Chain.at(1));
				const FRecordset Line = LinesOf(Env, Chain.at(1));
				CHECK_ERROR("Put \"Lamp\" into a package", Pack.Related("picking_id").Call(Stock::ValidateTransfer));
				CHECK_EQ(StateOf(Pack), "assigned");
				const st_id Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "BOX1"}})).Id();
				Base::Write(Line, Env.Vals({{"quantity", FValue(4.0)}, {"result_package_id", FValue::Ref(Box)}}));
				const FRecordset Unpacked = FEngineWorld::MakeLine(Env, Pack, World.Packing, 2);
				CHECK_ERROR("Put \"Lamp\" into a package", Pack.Call(Stock::FinishMoves, false));
				Base::Write(Unpacked, Env.Vals({{"result_package_id", FValue::Ref(Box)}}));
				Pack.Call(Stock::FinishMoves, false);
				CHECK_EQ(StatesOf(Env, Chain), "done done assigned");
				CHECK_EQ(LinesOf(Env, Chain.at(2)).Related("package_id").Id(), Box);
				CheckStockHolds(Env);
			});
		});
	}

	void PackWithoutPackagesTests()
	{
		Run("stock steps: a step that asks for packages gets them from a clerk also while packages are switched off", []
		{
			const FChainWorld World("one_step", "pick_pack_ship", EDeliverySteps::AllAtOnce);
			World.Receive(6);
			std::vector<st_id> Chain;
			st_id Transfer = 0;
			AsSystem([&](FEnv& Env)
			{
				Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 6));
				MoveOf(Env, Chain.at(0)).Call(Stock::FinishMoves, false);
				Transfer = TransferOf(Env, Chain.at(1)).Id();
				Env.Commit();
			});
			World.SwitchParts({{"group_tracking_lot", false}});
			const FJsonDoc It{{"ids", {Transfer}}};
			CHECK_EQ(On(World.AsClerk, "stock.package", "create", FJsonDoc{{"values", FJsonDoc::object()}}).Status, 403); // by itself it is not theirs to make
			CHECK(On(World.AsNobody, "stock.picking", "call/action_put_in_pack", It).Status != 200);
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/action_put_in_pack", It).Status, 200);
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/action_put_in_pack", It).Status, 200); // the package itself, into another
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/button_validate", It).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StatesOf(Env, Chain), "done done assigned");
				const FRecordset Box = LinesOf(Env, Chain.at(2)).Related("package_id");
				CHECK(!Box.IsEmpty() && !Box.Related("parent_package_id").IsEmpty());
				CheckStockHolds(Env);
			});
		});
	}

	void PartTests()
	{
		Run("stock steps: the picked part of a move is done by itself, and the move stays open with the rest and what is held for it", []
		{
			const FChainWorld World;
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = MoveOf(Env, World.MakeMove(Env, World.Shelf, World.Customers, 0, 6));
				CHECK_ERROR("Nothing was picked", Move.Call(Stock::DoPartOfMove));
				Move.Call(Stock::ConfirmMoves);
				Base::Write(LinesOf(Env, Move.Id()), Env.Vals({{"quantity", FValue(4.0)}}));
				Base::Write(FEngineWorld::MakeLine(Env, Move, World.Shelf, 2), Env.Vals({{"picked", true}}));
				Move.Call(Stock::DoPartOfMove);
				CHECK_EQ(StateOf(Move), "assigned");
				CHECK_EQ(NumberOf(Move, "product_uom_qty"), 4.0);
				CHECK(World.OnShelf(Env) == std::make_pair(8.0, 4.0));
				Base::Write(LinesOf(Env, Move.Id()), Env.Vals({{"picked", true}}));
				Move.Call(Stock::DoPartOfMove);
				CHECK_EQ(StateOf(Move), "done");
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0));
				CheckStockHolds(Env);
			});
		});

		Run("stock steps: lots are made where goods are received, not by the steps after", []
		{
			const FChainWorld World("three_steps", "pick_ship");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Hub = Env["stock.warehouse"].Browse({World.Warehouse});
				CHECK(Hub.Related("in_type_id").Get("use_create_lots").AsBool());
				for (const char* Type : {"qc_type_id", "store_type_id", "int_type_id", "pick_type_id", "pack_type_id", "out_type_id"})
				{
					CHECK(!Hub.Related(Type).Get("use_create_lots").AsBool());
				}
			});
		});
	}

	void ScreenTests()
	{
		Run("stock steps: a clerk inspects from the transfer's screen; one of no inventory, or of another company, does not", []
		{
			const FChainWorld World("three_steps", "pick_ship", EDeliverySteps::AllAtOnce);
			st_id Transfer = 0;
			st_id Inspect = 0;
			AsSystem([&](FEnv& Env)
			{
				Inspect = ReceiveToInspect(World, Env, 2).second;
				Transfer = TransferOf(Env, Inspect).Id();
				Env.Commit();
			});
			const std::string Form = StockChainWorld::FChainWorld::Screen(World.AsClerk, "stock.picking", "form");
			CHECK(Strata::HasPart(Form, "action_accept_all") && Strata::HasPart(Form, "name=\"inspection\""));
			const FJsonDoc It{{"ids", {Transfer}}};
			CHECK(On(World.AsNobody, "stock.picking", "call/action_accept_all", It).Status != 200);
			CHECK(On(World.AsClerk, "stock.picking", "call/button_validate", It).Status != 200); // nothing decided yet
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/action_accept_all", It).Status, 200);
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/button_validate", It).Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(StateOf(MoveOf(Env, Inspect)), "done"); });
			st_id Line = 0;
			AsSystem([&](FEnv& Env)
			{ Line = LinesOf(Env, Inspect).Id(); });
			CHECK(On(World.AsClerk, "stock.move.line", "write", FJsonDoc{{"ids", {Line}}, {"values", {{"inspection_result", "rejected"}}}}).Status != 200); // it is done
			// The screen's own search for what is late: first nothing waits for anything any more, then a delivery does.
			const auto Search = [&](const char* Comparison, const FJsonDoc& Wanted)
			{ return On(World.AsClerk, "stock.picking", "search", FJsonDoc{{"domain", FJsonDoc::array({FJsonDoc::array({"delay_alert_date", Comparison, Wanted})})}}); };
			CHECK_EQ(Search("!=", false).Status, 200);
			CHECK_EQ(Search("!=", false).Body.at("ids").size(), size_t(0));
			st_id Late = 0;
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 1));
				const FRecordset After = MoveOf(Env, Chain.at(1));
				Base::Write(MoveOf(Env, Chain.at(0)), Env.Vals({{"date", FValue(FDatetimeValue::Of(2031, 5, 6))}}));
				Late = After.Related("picking_id").Id();
				CHECK(After.Get("delay_alert_date").AsDatetime() == FDatetimeValue::Of(2031, 5, 6));
				Env.Commit();
			});
			const auto FindsIt = [&](const char* Comparison, const FJsonDoc& Wanted)
			{
				const FJsonDoc Answer = Search(Comparison, Wanted).Body;
				return std::ranges::any_of(Answer["ids"], [&](const FJsonDoc& One) noexcept
				{ return One == Late; });
			};
			CHECK(FindsIt("!=", false));
			CHECK(!FindsIt("=", false));
			CHECK(FindsIt(">", "2031-05-05 00:00:00"));
			CHECK(!FindsIt(">", "2031-05-07 00:00:00"));
			CHECK_EQ(Search(">", "soon").Status, 422);
		});

		Run("stock steps: a part of a lot is rejected with what the inspection's page asks", []
		{
			const FChainWorld World("three_steps");
			st_id Milk = 0;
			st_id Lot = 0;
			st_id Transfer = 0;
			st_id Line = 0;
			AsSystem([&](FEnv& Env)
			{
				Milk = Base::Create(Env["product.product"], Env.Vals({{"name", "Milk"}, {"store_by", "lot"}})).Id();
				Lot = Base::Create(Env["stock.lot"], Env.Vals({{"name", "Monday"}, {"product_id", FValue::Ref(Milk)}, {"company_id", FValue::Ref(World.Company)}})).Id();
				const FRecordset In = MoveOf(Env, World.MakeMove(Env, World.Vendors, World.Input, World.Receipts, 10, 0, Milk));
				In.Call(Stock::ConfirmMoves);
				Base::Write(In.Related("move_line_ids"), Env.Vals({{"lot_id", FValue::Ref(Lot)}}));
				In.Call(Stock::FinishMoves, false);
				const FRecordset Inspect = In.Related("move_dest_ids");
				Transfer = Inspect.Related("picking_id").Id();
				Line = Inspect.Related("move_line_ids").Id();
				Env.Commit();
			});
			const std::string Form = StockChainWorld::FChainWorld::Screen(World.AsClerk, "stock.picking", "form");
			const size_t From = Form.find("name=\"inspection\"");
			const size_t To = Form.find("</page>", From);
			CHECK(From != std::string::npos && To != std::string::npos);
			const std::string Page = Form.substr(From, To - From);
			// A line as the page's list sends it: only what is asked there.
			for (const char* Field : {"product_id", "lot_id", "quantity", "inspection_result", "package_id", "result_package_id"})
			{
				CHECK(Has(Page, "name=\"" + std::string(Field) + "\""));
			}
			CHECK_EQ(On(World.AsClerk, "stock.move.line", "write", FJsonDoc{{"ids", {Line}}, {"values", {{"quantity", 7.0}, {"inspection_result", "accepted"}}}}).Status, 200);
			const FJsonDoc Broken{{"picking_id", Transfer}, {"product_id", Milk}, {"lot_id", Lot}, {"quantity", 3.0}, {"inspection_result", "rejected"}};
			CHECK_EQ(On(World.AsClerk, "stock.move.line", "create", FJsonDoc{{"values", Broken}}).Status, 200);
			CHECK_EQ(On(World.AsClerk, "stock.picking", "call/button_validate", FJsonDoc{{"ids", {Transfer}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK(FEngineWorld::OnShelf(Env, World.Quality, Milk) == std::make_pair(7.0, 7.0));
				CHECK(FEngineWorld::OnShelf(Env, World.Quarantine, Milk) == std::make_pair(3.0, 0.0));
				CheckStockHolds(Env);
			});
		});
	}

	void AppsStockStepTestsEach()
	{
		InspectionTests();
		OwnGoodsTests();
		PackTests();
		PackWithoutPackagesTests();
		PartTests();
		ScreenTests();
	}
} // namespace

extern const FArea AppsStockStepTests;
constinit const FArea AppsStockStepTests("stock steps", {}, AppsStockStepTestsEach);
