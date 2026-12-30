// Returns of done transfers: what can still be returned, by lot and package, in any unit and by whom; that two at once never
// return more than was done; a return of a return, after scrap, and an exchange.
#include "StockChainWorld.h"
#include "Harness.h"
#include "StockReturnWorld.h"
#include "Strata/Base.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "stock/StockReturn.h"
#include "stock/StockScrap.h"
#include "stock/StockSteps.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockReturnWorld;

namespace
{
	double Returnable(const FEnv& Env, st_id Transfer)
	{
		return Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Transfer)}})).Related("line_ids").Get("quantity_returnable").AsFloat();
	}

	// The lots of a move's lines, with how much of each.
	std::map<st_id, double> LotsIn(const FRecordset& Moves)
	{
		std::map<st_id, double> Lots;
		for (const FRecordset&& Line : Moves.Mapped("move_line_ids"))
		{
			Lots[Line.Related("lot_id").Id()] += Line.Get("quantity").AsFloat();
		}
		return Lots;
	}

	void QuantityTests()
	{
		Run("stock returns: a clerk returns part of a receipt, then the rest, and never one more", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 10);
			// The form says where the goods go back to before anything is saved; of a transfer that is not done it says nothing.
			const auto PlaceSaid = [&](st_id Transfer)
			{ return On(World.AsClerk, "stock.return.picking", "onchange", FJsonDoc{{"values", {{"picking_id", Transfer}}}}).Body.at("value").value("location_id", FJsonDoc(nullptr)); };
			CHECK_EQ(PlaceSaid(Receipt).dump(), std::to_string(World.Vendors));
			CHECK(PlaceSaid(On(World.AsClerk, "stock.picking", "create", FJsonDoc{{"values", {{"picking_type_id", World.Receipts}, {"location_id", World.Vendors}, {"location_dest_id", World.Shelf}}}}).Body.at("id").get<st_id>()).is_null());
			FReturnWorld::Keep(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Wizard = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Receipt)}}));
				const FRecordset Line = Wizard.Related("line_ids");
				CHECK_EQ(Line.Num(), 1U);
				CHECK_EQ(Line.Get("quantity").AsFloat(), 0.0);
				CHECK_EQ(Line.Get("quantity_returnable").AsFloat(), 10.0);
				CHECK_EQ(Wizard.Related("location_id").Id(), World.Vendors);
				CHECK_ERROR("Say how much of at least one product", Wizard.Call(Stock::CreateReturn));
				Base::Write(Line, Env.Vals({{"quantity", FValue(10.0001)}}));
				CHECK_ERROR("Lamp: 10 Units can still be returned, not 10.0001", Wizard.Call(Stock::CreateReturn));
				Base::Write(Line, Env.Vals({{"quantity", FValue(4.0)}}));
				Wizard.Call(Stock::CreateReturn);
				CHECK_ERROR("made already", Wizard.Call(Stock::CreateReturn)); // the button pressed twice
				const FRecordset Back = Wizard.Related("new_picking_id");
				const FRecordset Move = Back.Related("move_ids");
				CHECK_EQ(StateOf(Back), "assigned");
				CHECK_EQ(Back.Related("return_id").Id(), Receipt);
				CHECK_EQ(Back.Get("origin_id").AsInt(), 77);
				CHECK_EQ(Move.Related("origin_returned_move_id").Related("picking_id").Id(), Receipt);
				CHECK(Move.Get("to_refund").AsBool());
				CHECK_EQ(Move.Related("location_dest_id").Id(), World.Vendors);
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 4.0));
				CHECK_ERROR("Lamp: 6 Units can still be returned, not 7", FReturnWorld::Returned(Env, Receipt, 7, false)); // the open return counts
				const st_id Rest = FReturnWorld::Returned(Env, Receipt, 6, true);
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Rest})), "done");
				CHECK_ERROR("Nothing of this transfer can be returned any more", Returnable(Env, Receipt));
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 4.0));
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});

		Run("stock returns: a return cancelled gives back what it asked for, and one that holds nothing still counts", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 5);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Back = Env["stock.picking"].Browse({FReturnWorld::Returned(Env, Receipt, 3, false)});
				Back.Related("move_ids").Call(Stock::UnreserveMoves);
				CHECK_EQ(Returnable(Env, Receipt), 2.0);
				Back.Related("move_ids").Call(Stock::CancelMoves);
				CHECK_EQ(Returnable(Env, Receipt), 5.0);
			});
		});

		Run("stock returns: quantities in the move's unit, and in the product's when the unit does not make them", []
		{
			const FReturnWorld World;
			World.Receive(30);
			const st_id Delivery = World.Done(false, 2, World.Dozens);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Wizard = FReturnWorld::Return(Env, Delivery, 2.001);
				CHECK_EQ(Wizard.Related("line_ids").Related("uom_id").Id(), World.Dozens);
				CHECK_EQ(Wizard.Related("line_ids").Get("quantity_returnable").AsFloat(), 2.0);
				CHECK_ERROR("Lamp: 24 Units can still be returned", Wizard.Call(Stock::CreateReturn));
				Base::Write(Wizard.Related("line_ids"), Env.Vals({{"quantity", FValue(1.0)}}));
				Wizard.Call(Stock::CreateReturn);
				Wizard.Related("new_picking_id").Call(Stock::ValidateTransfer);
				CHECK(World.OnShelf(Env) == std::make_pair(18.0, 0.0));
				// Five units more: what is left is seven, which no number of dozens makes.
				const FRecordset Second = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Delivery)}}));
				Base::Write(Second.Related("line_ids"), Env.Vals({{"uom_id", FValue::Ref(World.Units)}, {"quantity", FValue(5.0)}}));
				Second.Call(Stock::CreateReturn);
				const FRecordset Left = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Delivery)}})).Related("line_ids");
				CHECK_EQ(Left.Get("quantity_returnable").AsFloat(), 7.0);
				CHECK_EQ(Left.Related("uom_id").Id(), World.Units);
			});
		});

		Run("stock returns: only a done transfer, and only what it moved", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 5);
			const st_id Other = World.Done(true, 5);
			AsSystem([&](FEnv& Env)
			{
				const st_id Draft = World.MakeTransfer(Env, {{World.Product, 1}});
				Env.Commit();
				FReturnWorld::Keep(World.Sal, [&](FEnv& Theirs)
				{ CHECK_ERROR("Only a transfer that is done", Base::Create(Theirs["stock.return.picking"], Theirs.Vals({{"picking_id", FValue::Ref(Draft)}}))); });
				const FRecordset Wizard = FReturnWorld::Return(Env, Receipt, 1);
				Base::Write(Wizard.Related("line_ids"), Env.Vals({{"move_id", FValue::Ref(Env["stock.picking"].Browse({Other}).Related("move_ids").Id())}}));
				CHECK_ERROR("Only what this transfer moved", Wizard.Call(Stock::CreateReturn));
			});
		});
	}

	void GoodsTests()
	{
		Run("stock returns: exactly the lots chosen, from their package first, each up to its own quantity", []
		{
			const FReturnWorld World;
			const st_id First = World.Lot("L-1");
			const st_id Second = World.Lot("L-2");
			const st_id Box = FReturnWorld::Make("stock.package", {{"name", "Box"}});
			const st_id Receipt = World.DoneInLots(true, {{.Lot = First, .Package = 0, .Quantity = 5}, {.Lot = Second, .Package = Box, .Quantity = 3}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Wizard = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Receipt)}}));
				const FRecordset Lines = Wizard.Related("line_ids");
				CHECK_EQ(Lines.Num(), 2U);
				const FRecordset Boxed = Lines.Filtered([&](const FRecordset& Line)
				{ return Line.Related("lot_id").Id() == Second; });
				CHECK_EQ(Boxed.Related("package_id").Id(), Box);
				Base::Write(Boxed, Env.Vals({{"quantity", FValue(4.0)}}));
				CHECK_ERROR("Lamp (L-2): 3 Units can still be returned, not 4", Wizard.Call(Stock::CreateReturn)); // five of the other lot do not help
				Base::Write(Boxed, Env.Vals({{"quantity", FValue(2.0)}}));
				Wizard.Call(Stock::CreateReturn);
				const FRecordset Held = Wizard.Related("new_picking_id").Related("move_ids").Related("move_line_ids");
				CHECK_EQ(Held.Num(), 1U);
				CHECK_EQ(Held.Related("lot_id").Id(), Second);
				CHECK_EQ(Held.Related("package_id").Id(), Box);
				CHECK_EQ(Held.Get("quantity_held").AsFloat(), 2.0);
				const FRecordset Back = Wizard.Related("new_picking_id").Related("move_ids");
				CHECK(Back.Related("restrict_lot_ids").Ids() == std::vector<st_id>{Second}); // it reserves no other lot later on
				Wizard.Related("new_picking_id").Call(Stock::ValidateTransfer);
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});

		Run("stock returns: goods unpacked since come back all the same, and no lot twice", []
		{
			const FReturnWorld World;
			const st_id First = World.Lot("L-1");
			const st_id Second = World.Lot("L-2");
			const st_id Box = FReturnWorld::Make("stock.package", {{"name", "Box"}});
			const st_id Receipt = World.DoneInLots(true, {{.Lot = First, .Package = Box, .Quantity = 2}, {.Lot = Second, .Package = Box, .Quantity = 2}});
			AsSystem([&](FEnv& Env)
			{
				// Both lots are taken out of the box, onto a bin of the shelf.
				const st_id Bin = World.MakePlace(Env, "Bin");
				for (const st_id Lot : {First, Second})
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, Bin, 0, 2)});
					Base::Write(FEngineWorld::MakeLine(Env, Move, World.Shelf, 2), Env.Vals({{"lot_id", FValue::Ref(Lot)}, {"package_id", FValue::Ref(Box)}}));
					Move.Call(Stock::FinishMoves, false);
				}
				const auto Take = [&](double Quantity)
				{
					const FRecordset Wizard = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Receipt)}}));
					Base::Write(Wizard.Related("line_ids").Filtered([&](const FRecordset& Line)
					{ return Line.Related("lot_id").Id() == First; }),
					            Env.Vals({{"quantity", FValue(Quantity)}}));
					Wizard.Call(Stock::CreateReturn);
					return Wizard.Related("new_picking_id").Related("move_ids").Related("move_line_ids");
				};
				const FRecordset Held = Take(2);
				CHECK_EQ(Held.Related("location_id").Id(), Bin);
				CHECK_EQ(Held.Related("lot_id").Id(), First);
				CHECK_ERROR("Say how much", Take(1)); // the first lot is not offered any more, though it went without its box
			});
		});

		Run("stock returns: after part was scrapped, no more goes back than is there", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 10);
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["stock.scrap"], Env.Vals({{"picking_id", FValue::Ref(Receipt)}, {"product_id", FValue::Ref(World.Product)}, {"scrap_qty", FValue(3.0)}})).Call(Stock::ValidateScrap);
				CHECK_ERROR("Lamp: only 7 of 8 can be taken back now", FReturnWorld::Returned(Env, Receipt, 8, false));
				FReturnWorld::Returned(Env, Receipt, 7, true);
				CHECK(World.OnShelf(Env) == std::make_pair(0.0, 0.0));
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});

		Run("stock returns: a return is returned like any transfer, and the first one's count stays", []
		{
			const FReturnWorld World;
			World.Receive(10);
			const st_id Delivery = World.Done(false, 10);
			AsSystem([&](FEnv& Env)
			{
				const st_id Back = FReturnWorld::Returned(Env, Delivery, 4, true);
				CHECK_EQ(Returnable(Env, Back), 4.0);
				const st_id Again = FReturnWorld::Returned(Env, Back, 3, true);
				CHECK_EQ(Env["stock.picking"].Browse({Again}).Related("location_dest_id").Id(), World.Customers);
				CHECK_EQ(Returnable(Env, Back), 1.0);
				CHECK_EQ(Returnable(Env, Delivery), 6.0);
				CHECK_EQ(Returnable(Env, Again), 3.0);
				CHECK(World.OnShelf(Env) == std::make_pair(1.0, 0.0));
			});
		});

		Run("stock returns: an exchange takes goods back and sends as many again, as no return", []
		{
			const FReturnWorld World;
			World.Receive(10);
			const st_id Delivery = World.Done(false, 4);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Wizard = FReturnWorld::Return(Env, Delivery, 3);
				Wizard.Call(Stock::CreateExchange);
				const FRecordset Sent = Wizard.Related("exchange_picking_id");
				const FRecordset Move = Sent.Related("move_ids");
				CHECK_EQ(StateOf(Sent), "assigned");
				CHECK_EQ(Sent.Related("picking_type_id").Id(), World.Deliveries);
				CHECK_EQ(Move.Get("product_uom_qty").AsFloat(), 3.0);
				CHECK_EQ(Move.Related("location_dest_id").Id(), World.Customers);
				CHECK(Move.Related("origin_returned_move_id").IsEmpty());
				CHECK(!Move.Get("to_refund").AsBool());
				CHECK_EQ(StateOf(Wizard.Related("new_picking_id")), "assigned");
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 3.0));
			});
		});
	}

	void ExchangeTests()
	{
		Run("stock returns: an exchange is brought from stock by the warehouse's own steps, not from where the return arrives", []
		{
			using namespace StockChainWorld;
			const FChainWorld World("two_steps", "pick_ship");
			World.Receive(10);
			AsSystem([&](FEnv& Env)
			{
				const st_id Picked = World.MakeNeed(Env, 4);
				MoveOf(Env, Picked).Call(Stock::FulfilNeeds);
				ValidatePacked(Env, TransferOf(Env, Picked));
				const st_id Shipped = MoveOf(Env, Picked).Related("move_dest_ids").Id();
				ValidatePacked(Env, TransferOf(Env, Shipped));
				CHECK_EQ(StatesOf(Env, {Picked, Shipped}), "done done");
				const FRecordset Wizard = FReturnWorld::Return(Env, TransferOf(Env, Shipped).Id(), 3);
				Wizard.Call(Stock::CreateExchange);
				CHECK_EQ(Wizard.Related("new_picking_id").Related("location_dest_id").Id(), World.Input);
				const FRecordset Sent = Wizard.Related("exchange_picking_id");
				const FRecordset Move = Sent.Related("move_ids");
				CHECK_EQ(Sent.Related("picking_type_id").Id(), Env["stock.warehouse"].Browse({World.Warehouse}).Related("pick_type_id").Id()); // the first step
				CHECK_EQ(Sent.Get("origin_id").AsInt(), 1);                                                                                    // for the same order
				CHECK_EQ(StateOf(Move), "assigned");
				CHECK_EQ(NumberOf(Move, "product_uom_qty"), 3.0);
				CHECK_EQ(Move.Related("location_id").Id(), World.Shelf);
				CHECK_EQ(Move.Related("location_dest_id").Id(), World.Door);
				CHECK_EQ(Move.Related("location_final_id").Id(), World.Customers);
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 3.0));
				CheckStockHolds(Env);
			});
		});

		Run("stock returns: an exchange sends any lot there is, not the one the customer sends back", []
		{
			const FReturnWorld World;
			const st_id First = World.Lot("L-1");
			const st_id Second = World.Lot("L-2");
			World.DoneInLots(true, {{.Lot = First, .Package = 0, .Quantity = 1}, {.Lot = Second, .Package = 0, .Quantity = 1}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Delivery = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}})});
				Base::Write(Delivery.Related("move_ids"), Env.Vals({{"restrict_lot_ids", FValue::Ids(&First, 1)}}));
				Delivery.Call(Stock::ValidateTransfer);
				CHECK_EQ(Delivery.Related("move_line_ids").Related("lot_id").Id(), First);
				const FRecordset Wizard = FReturnWorld::Return(Env, Delivery.Id(), 1);
				Wizard.Call(Stock::CreateExchange);
				const FRecordset Sent = Wizard.Related("exchange_picking_id");
				CHECK_EQ(StateOf(Sent), "assigned");
				CHECK_EQ(Sent.Related("move_line_ids").Related("lot_id").Id(), Second);
				CHECK_EQ(Sent.Get("origin_id").AsInt(), Delivery.Id()); // of no order: of the delivery
			});
		});

		Run("stock returns: goods sent back to a vendor in exchange for others are received again as they were", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 5);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Wizard = FReturnWorld::Return(Env, Receipt, 2);
				Wizard.Call(Stock::CreateExchange);
				const FRecordset Sent = Wizard.Related("exchange_picking_id");
				CHECK_EQ(StateOf(Sent), "assigned");
				CHECK_EQ(Sent.Related("picking_type_id").Id(), World.Receipts);
				CHECK_EQ(Sent.Related("location_id").Id(), World.Vendors);
				CHECK_EQ(Sent.Related("move_ids").Get("product_uom_qty").AsFloat(), 2.0);
			});
		});
	}

	void ReturnMoveTests()
	{
		Run("stock returns: one piece each of two lots comes back as those lots, reserved again too; serial numbers share a move", []
		{
			for (const auto& [StoredBy, Moves] : {std::pair{"lot", 2U}, {"serial", 1U}})
			{
				const FReturnWorld World;
				World.StoreBy(StoredBy);
				const st_id First = World.Lot("L-1");
				const st_id Second = World.Lot("L-2");
				const std::map<st_id, double> Both{{First, 1.0}, {Second, 1.0}};
				World.DoneInLots(true, {{.Lot = First, .Package = 0, .Quantity = 1}, {.Lot = Second, .Package = 0, .Quantity = 1}});
				const st_id Delivery = World.DoneInLots(false, {{.Lot = First, .Package = 0, .Quantity = 1}, {.Lot = Second, .Package = 0, .Quantity = 1}});
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Back = Env["stock.picking"].Browse({FReturnWorld::Returned(Env, Delivery, 1, false)}).Related("move_ids");
					CHECK_EQ(Back.Num(), Moves);
					CHECK(LotsIn(Back) == Both);
					Back.Call(Stock::UnreserveMoves);
					Back.Call(Stock::ReserveMoves);
					CHECK(LotsIn(Back) == Both);
				});
			}
		});

		Run("stock returns: goods whose stock is not counted are returned like others, and no stock of them appears", []
		{
			const FReturnWorld World;
			World.StoreBy("untracked");
			const st_id Receipt = World.Done(true, 10);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({FReturnWorld::Returned(Env, Receipt, 4, true)})), "done");
				CHECK_EQ(Returnable(Env, Receipt), 6.0);
				CHECK(Base::Search(Env["stock.quant"], FDomain{{"product_id", ST_EQ, FValue::Ref(World.Product)}}).IsEmpty());
			});
		});

		Run("stock returns: goods on their way back from an inspection are not asked back by what else is inspected", []
		{
			using namespace StockChainWorld;
			const FChainWorld World("three_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Receipt = World.Announce(Env, 10);
				MoveOf(Env, Receipt).Call(Stock::FinishMoves, false);
				const FRecordset Inspection = MoveOf(Env, Receipt).Related("move_dest_ids");
				const auto Accept = [](const FRecordset& Transfer)
				{
					Transfer.CallDynamic("action_accept_all");
					Transfer.Call(Stock::ValidateTransfer);
				};
				Base::Write(Inspection.Related("move_line_ids"), Env.Vals({{"quantity", FValue(6.0)}}));
				Accept(Inspection.Related("picking_id"));
				Inspection.Related("move_dest_ids").Call(Stock::UnreserveMoves);
				const FRecordset Back = Env["stock.picking"].Browse({FReturnWorld::Returned(Env, Inspection.Related("picking_id").Id(), 2, false)});
				const FRecordset Rest = Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = Inspection.Get("picking_id")}});
				CHECK_EQ(Rest.Num(), 1U);
				Accept(Rest);
				CHECK_EQ(StateOf(Back), "assigned");
				CHECK_EQ(NumberOf(Back.Related("move_ids"), "product_uom_qty"), 2.0);
				CheckStockHolds(Env);
			});
		});
	}

	void PeopleTests()
	{
		Run("stock returns: two who return the same goods at once never return more than was done", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 10);
			st_id Mine = 0;
			st_id Theirs = 0;
			AsSystem([&](FEnv& Env)
			{
				Mine = FReturnWorld::Return(Env, Receipt, 6).Id();
				Theirs = FReturnWorld::Return(Env, Receipt, 6).Id();
				Env.Commit();
			});
			const auto Make = [](st_id Wizard)
			{ return [Wizard](FEnv& Env)
			  { Env["stock.return.picking"].Browse({Wizard}).Call(Stock::CreateReturn); }; };
			CHECK(Has(AtOnce(Make(Mine), Make(Theirs)), "Lamp: 4 Units can still be returned, not 6"));
			AsSystem([&](FEnv& Env)
			{ CHECK(World.OnShelf(Env) == std::make_pair(10.0, 6.0)); });
		});

		Run("stock returns: nobody returns another company's transfer, sees another's return, or returns without Inventory", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 5);
			st_id Wizard = 0;
			st_id Line = 0;
			st_id Away = 0;
			st_id AwayMove = 0;
			FReturnWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				const FRecordset Made = FReturnWorld::Return(Env, Receipt, 1);
				Wizard = Made.Id();
				Line = Made.Related("line_ids").Id();
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Stores = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Southern"}, {"code", "STH"}, {"company_id", FValue::Ref(World.South)}}));
				const st_id Place = Stores.Related("lot_stock_id").Id();
				const st_id Type = Stores.Related("in_type_id").Id();
				Away = Base::Create(Env["stock.picking"], Env.Vals({{"company_id", FValue::Ref(World.South)}, {"picking_type_id", FValue::Ref(Type)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(Place)}})).Id();
				const FRecordset Move = Base::Create(Env["stock.move"], Env.Vals({{"company_id", FValue::Ref(World.South)}, {"product_id", FValue::Ref(World.Product)}, {"uom_id", FValue::Ref(World.Units)}, {"product_uom_qty", FValue(1.0)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(Place)}, {"picking_type_id", FValue::Ref(Type)}, {"picking_id", FValue::Ref(Away)}, {"date", FValue(Now())}}));
				AwayMove = Move.Id();
				Env["stock.picking"].Browse({Away}).Call(Stock::ValidateTransfer);
				Env.Commit();
			});
			CHECK(On(World.AsClerk, "stock.return.picking", "create", FJsonDoc{{"values", {{"picking_id", Away}}}}).Status != 200);
			CHECK(On(World.AsNobody, "stock.return.picking", "create", FJsonDoc{{"values", {{"picking_id", Receipt}}}}).Status != 200);
			CHECK(On(World.AsClerk, "stock.return.picking", "call/action_create_returns", FJsonDoc{{"ids", {Wizard}}}).Status != 200);
			CHECK(On(World.AsClerk, "stock.return.picking.line", "write", FJsonDoc{{"ids", {Line}}, {"values", {{"quantity", 5}}}}).Status != 200);
			CHECK_EQ(On(World.AsClerk, "stock.return.picking", "search_read", FJsonDoc::object()).Body.at("records").size(), size_t(0));
			FReturnWorld::Keep(World.Sal, [&](FEnv& Env)
			{
				CHECK_ACCESS(OutOfReach, Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Away)}})));
				const FRecordset Own = FReturnWorld::Return(Env, Receipt, 1);
				CHECK_ACCESS(OutOfReach, Base::Write(Own.Related("line_ids"), Env.Vals({{"move_id", FValue::Ref(AwayMove)}})));
				CHECK_ACCESS(OutOfReach, Base::Create(Env["stock.return.picking.line"], Env.Vals({{"wizard_id", FValue::Ref(Wizard)}, {"move_id", FValue::Ref(Env["stock.picking"].Browse({Receipt}).Related("move_ids").Id())}, {"uom_id", FValue::Ref(World.Units)}})));
			});
			AsSystem([&](FEnv& Env)
			{ CHECK(World.OnShelf(Env) == std::make_pair(5.0, 0.0)); });
		});

		Run("stock returns: no request says which document a move is of, or which move it takes back", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 5);
			st_id Draft = 0;
			st_id Move = 0;
			st_id DoneMove = 0;
			AsSystem([&](FEnv& Env)
			{
				Draft = World.MakeTransfer(Env, {{World.Product, 1}});
				Move = Env["stock.picking"].Browse({Draft}).Related("move_ids").Id();
				DoneMove = Env["stock.picking"].Browse({Receipt}).Related("move_ids").Id();
				Env.Commit();
			});
			const auto IsRefused = [&](const char* Model, st_id Id, const FJsonDoc& Values)
			{
				for (const auto& Who : {World.AsClerk, World.AsAdmin})
				{
					const FRemote Written = On(Who, Model, "write", FJsonDoc{{"ids", {Id}}, {"values", Values}});
					const FRemote Made = On(Who, Model, "create", FJsonDoc{{"values", Values}});
					CHECK(Written.Status != 200 && Has(Written.Body.dump(), "read-only"));
					CHECK(Made.Status != 200 && Has(Made.Body.dump(), "read-only"));
				}
			};
			for (const auto& [Model, Id] : {std::pair{"stock.move", Move}, {"stock.picking", Draft}})
			{
				IsRefused(Model, Id, {{"origin_model", "stock.count"}});
				IsRefused(Model, Id, {{"origin_id", 1}});
			}
			IsRefused("stock.move", Move, {{"origin_returned_move_id", DoneMove}});
		});

		Run("stock returns: which move a done return took back stays said", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 5);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.picking"].Browse({FReturnWorld::Returned(Env, Receipt, 5, true)}).Related("move_ids");
				CHECK_ERROR("A done or cancelled move is not changed", Base::Write(Move, Env.Vals({{"origin_returned_move_id", FValue()}})));
			});
		});
	}

	void AppsStockReturnTestsEach()
	{
		QuantityTests();
		GoodsTests();
		ExchangeTests();
		ReturnMoveTests();
		PeopleTests();
	}
} // namespace

extern const FArea AppsStockReturnTests;
constinit const FArea AppsStockReturnTests("stock returns", {}, AppsStockReturnTestsEach);
