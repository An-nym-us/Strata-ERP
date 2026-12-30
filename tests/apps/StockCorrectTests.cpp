// Corrections of done transfers: moves both ways that put the stock right, the transfer itself unchanged; for an Inventory
// administrator alone; never less than what was returned; two at once.
#include "StockChainWorld.h"
#include "Harness.h"
#include "StockReturnWorld.h"
#include "Strata/Base.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockCorrect.h"
#include "stock/StockMoves.h"
#include "stock/StockReturn.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockReturnWorld;
using namespace StockChainWorld;

namespace
{
	FRecordset Correction(const FEnv& Env, st_id Transfer)
	{
		return Base::Create(Env["stock.correction"], Env.Vals({{"picking_id", FValue::Ref(Transfer)}, {"reason", "Counted wrong"}}));
	}
	// A correction of a transfer's one line to `Quantity`, made.
	FRecordset Corrected(const FEnv& Env, st_id Transfer, double Quantity)
	{
		const FRecordset Made = Correction(Env, Transfer);
		Base::Write(Made.Related("line_ids"), Env.Vals({{"quantity", FValue(Quantity)}}));
		Made.Call(Stock::ValidateCorrection);
		return Made;
	}

	void QuantityTests()
	{
		Run("stock corrections: an administrator corrects a receipt down and up, by linked moves, and the receipt stays", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 10);
			FReturnWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({Receipt});
				const FRecordset Original = Transfer.Related("move_ids");
				const FRecordset Less = Corrected(Env, Receipt, 8);
				const FRecordset Back = Less.Related("move_ids");
				CHECK_EQ(std::string(Less.Get("name").AsStr()), std::string(Transfer.Get("name").AsStr()) + "/C1");
				CHECK_EQ(Less.Related("user_id").Id(), World.Admin);
				CHECK_EQ(Back.Num(), 1U);
				CHECK_EQ(Back.Related("corrected_move_id").Id(), Original.Id());
				CHECK_EQ(Back.Related("origin_returned_move_id").Id(), Original.Id());
				CHECK_EQ(Back.Get("quantity").AsFloat(), 2.0);
				CHECK(Back.Get("to_refund").AsBool());
				CHECK_EQ(Back.Related("location_dest_id").Id(), World.Vendors);
				CHECK(World.OnShelf(Env) == std::make_pair(8.0, 0.0));
				const FRecordset More = Correction(Env, Receipt);
				CHECK_EQ(More.Related("line_ids").Get("quantity_done").AsFloat(), 8.0); // with what was corrected before
				Base::Write(More.Related("line_ids"), Env.Vals({{"quantity", FValue(11.0)}}));
				More.Call(Stock::ValidateCorrection);
				CHECK_EQ(std::string(More.Get("name").AsStr()), std::string(Transfer.Get("name").AsStr()) + "/C2");
				CHECK(More.Related("move_ids").Related("origin_returned_move_id").IsEmpty());
				CHECK(World.OnShelf(Env) == std::make_pair(11.0, 0.0));
				CHECK_EQ(Original.Get("quantity").AsFloat(), 10.0);
				CHECK_EQ(Transfer.Related("move_ids").Num(), 1U);
				CHECK_ERROR("not changed or deleted", More.Call(Stock::ValidateCorrection));
				CHECK_ERROR("not changed or deleted", Base::Write(More, Env.Vals({{"reason", "Another"}})));
				CHECK_ERROR("not changed or deleted", Base::Write(More.Related("line_ids"), Env.Vals({{"quantity", FValue(1.0)}})));
				CHECK_ERROR("Nothing is different", Corrected(Env, Receipt, 11));
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(FReturnWorld::Return(Env, Receipt, 0).Related("line_ids").Num(), 2U); // what it brought, and what the correction added
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});

		Run("stock corrections: another lot, and a product the transfer did not name", []
		{
			const FReturnWorld World;
			const st_id First = World.Lot("L-1");
			const st_id Second = World.Lot("L-2");
			const st_id Receipt = World.DoneInLots(true, {{.Lot = First, .Package = 0, .Quantity = 5}});
			FReturnWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				const auto Add = [&](const FRecordset& To, st_id Item, st_id Lot, double Quantity)
				{ return Base::Create(Env["stock.correction.line"], Env.Vals({{"correction_id", FValue::Ref(To.Id())}, {"product_id", FValue::Ref(Item)}, {"lot_id", FReturnWorld::Ref(Lot)}, {"quantity", FValue(Quantity)}})); };
				const FRecordset Made = Correction(Env, Receipt);
				const FRecordset Wrong = Made.Related("line_ids");
				CHECK_ERROR("only the quantity is changed", Base::Write(Wrong, Env.Vals({{"lot_id", FValue::Ref(Second)}})));
				Base::Write(Wrong, Env.Vals({{"quantity", FValue(0.0)}}));
				const FRecordset Right = Add(Made, World.Product, Second, 5);
				const FRecordset Desk = Add(Made, World.Desk, 0, 1);
				CHECK_EQ(Right.Related("move_id").Id(), Env["stock.picking"].Browse({Receipt}).Related("move_ids").Id());
				CHECK(Desk.Related("move_id").IsEmpty());
				const FRecordset Twice = Add(Made, World.Desk, 0, 2);
				CHECK_ERROR("Desk is listed twice", Made.Call(Stock::ValidateCorrection));
				Base::Unlink(Twice);
				Made.Call(Stock::ValidateCorrection);
				CHECK_EQ(Made.Related("move_ids").Num(), 3U);
				const FRecordset Quants = Base::Search(Env["stock.quant"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Shelf)}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}}.OrderBy("product_id"));
				CHECK_EQ(Quants.Num(), 2U);
				CHECK_EQ(Quants[0].Related("lot_id").Id(), Second);
				CHECK_EQ(Quants[0].Get("quantity").AsFloat(), 5.0);
				// The desk was no move of the receipt's: it is corrected, and returned, as what the correction added.
				const FRecordset Again = Correction(Env, Receipt);
				CHECK_EQ(Again.Related("line_ids").Num(), 2U);
				Base::Write(Again.Related("line_ids").Filtered([&](const FRecordset& Line)
				{ return Line.Related("product_id").Id() == World.Desk; }),
				            Env.Vals({{"quantity", FValue(0.0)}}));
				Again.Call(Stock::ValidateCorrection);
				CHECK(FEngineWorld::OnShelf(Env, World.Shelf, World.Desk) == std::make_pair(0.0, 0.0));
			});
			AsSystem([&](FEnv& Env)
			{ FReturnWorld::CheckQuantsAddUp(Env); });
		});

		Run("stock corrections: not below what was returned, nor what is there now", []
		{
			const FReturnWorld World;
			World.Receive(10);
			const st_id Delivery = World.Done(false, 10);
			FReturnWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				FReturnWorld::Returned(Env, Delivery, 4, true);
				CHECK_ERROR("Lamp cannot be corrected to so little", Corrected(Env, Delivery, 3));
				Corrected(Env, Delivery, 4);
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 0.0));
				CHECK_ERROR("Nothing of this transfer can be returned any more", FReturnWorld::Return(Env, Delivery, 0));
				CHECK_ERROR("There is not enough stock of Lamp", Corrected(Env, Delivery, 15)); // eleven more left than there are
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 0.0));
			});
		});
	}

	void ReturnedTests()
	{
		Run("stock corrections: a return that was corrected leaves as much to return as really stayed away", []
		{
			const FReturnWorld World;
			World.Receive(10);
			const st_id Delivery = World.Done(false, 10);
			FReturnWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				const auto Left = [&]
				{ return FReturnWorld::Return(Env, Delivery, 0).Related("line_ids").Get("quantity_returnable").AsFloat(); };
				const st_id Back = FReturnWorld::Returned(Env, Delivery, 5, true);
				Corrected(Env, Back, 8);
				CHECK_EQ(Left(), 2.0);
				Corrected(Env, Back, 3);
				CHECK_EQ(Left(), 7.0);
				CHECK_ERROR("Lamp: 7 Units can still be returned, not 8", FReturnWorld::Returned(Env, Delivery, 8, false));
				FReturnWorld::Returned(Env, Delivery, 7, true);
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 0.0));
			});
		});

		Run("stock corrections: a transfer whose operation asks for no lots is corrected without them", []
		{
			const FReturnWorld World;
			World.StoreBy("lot");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({World.Receipts}), Env.Vals({{"use_create_lots", false}, {"use_existing_lots", false}}));
				Env.Commit();
			});
			const st_id Receipt = World.Done(true, 10);
			FReturnWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				for (const double Quantity : {12.0, 8.0, 0.0})
				{
					Corrected(Env, Receipt, Quantity);
					CHECK(World.OnShelf(Env) == std::make_pair(Quantity, 0.0));
				}
			});
		});
	}

	FRecordset OpenMoves(const FEnv& Env)
	{
		return Base::Search(Env["stock.move"], Stock::OpenMoves());
	}
	// The moves after one, each after the one before it.
	std::vector<st_id> WithAllAfter(const FEnv& Env, st_id Move)
	{
		std::vector<st_id> Chain;
		for (FRecordset After = MoveOf(Env, Move).Related("move_dest_ids"); !After.IsEmpty(); After = After.Related("move_dest_ids"))
		{
			Chain.push_back(After.Id());
		}
		return Chain;
	}
	// Receives 10 into a warehouse with steps after the receipt, and corrects them down, up and to nothing.
	void CorrectReceived(const char* Steps)
	{
		const FChainWorld World(Steps);
		AsSystem([&](FEnv& Env)
		{
			const st_id Move = World.Announce(Env, 10);
			const st_id Receipt = TransferOf(Env, Move).Id();
			MoveOf(Env, Move).Call(Stock::FinishMoves, false);
			const std::vector<st_id> After = WithAllAfter(Env, Move);
			CHECK_EQ(NumberOf(MoveOf(Env, After.at(0)), "quantity"), 10.0);
			Corrected(Env, Receipt, 8);
			for (const st_id Step : After)
			{
				CHECK_EQ(NumberOf(MoveOf(Env, Step), "product_uom_qty"), 8.0);
			}
			CHECK_EQ(StateOf(MoveOf(Env, After.at(0))), "assigned");
			CHECK_EQ(NumberOf(MoveOf(Env, After.at(0)), "quantity"), 8.0);
			CHECK(MoveOf(Env, After.at(0)).Related("move_orig_ids").Ids() == std::vector<st_id>{Move});
			CHECK(FEngineWorld::OnShelf(Env, World.Input, World.Product) == std::make_pair(8.0, 8.0));
			Corrected(Env, Receipt, 9); // the one more is taken on by a step of its own
			CHECK_EQ(NumberOf(MoveOf(Env, After.at(0)), "quantity"), 8.0);
			CHECK(FEngineWorld::OnShelf(Env, World.Input, World.Product) == std::make_pair(9.0, 9.0));
			Corrected(Env, Receipt, 0);
			CHECK_EQ(StateOf(MoveOf(Env, After.at(0))), "cancel");
			CHECK_EQ(StateOf(MoveOf(Env, After.back())), "cancel");
			CHECK(OpenMoves(Env).IsEmpty());
			CheckStockHolds(Env);
		});
	}

	void ChainTests()
	{
		Run("stock corrections: a pick corrected down takes back what its delivery holds, never another order's; up, the delivery gets it", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(20);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> First = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 10));
				const std::vector<st_id> Second = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 5, 0, 0, 2));
				Env["stock.move"].Browse({First.at(0), Second.at(0)}).Call(Stock::FinishMoves, false);
				const st_id Pick = TransferOf(Env, First.at(0)).Id();
				const FRecordset Delivery = MoveOf(Env, First.at(1));
				const FRecordset Other = MoveOf(Env, Second.at(1));
				CHECK_EQ(StatesOf(Env, {First.at(1), Second.at(1)}), "assigned assigned");
				Corrected(Env, Pick, 8);
				CHECK_EQ(NumberOf(Delivery, "quantity"), 8.0);
				CHECK_EQ(NumberOf(Delivery, "product_uom_qty"), 10.0); // the order still asks for ten
				CHECK_EQ(StateOf(Delivery), "partially_available");
				CHECK(Delivery.Related("move_orig_ids").Ids() == std::vector<st_id>{First.at(0)});
				CHECK_EQ(NumberOf(Other, "quantity"), 5.0);
				CHECK(FEngineWorld::OnShelf(Env, World.Door, World.Product) == std::make_pair(13.0, 13.0));
				CHECK(World.OnShelf(Env) == std::make_pair(7.0, 0.0));
				Corrected(Env, Pick, 10);
				CHECK_EQ(StateOf(Delivery), "assigned");
				// Once the first order is gone, what lies there is the second's.
				Delivery.Call(Stock::FinishMoves, false);
				CHECK_ERROR("with the next step already", Corrected(Env, Pick, 9));
				CHECK_EQ(NumberOf(Other, "quantity"), 5.0);
				CheckStockHolds(Env);
			});
		});

		Run("stock corrections: a delivery whose pick was corrected down does not take as much again from what lies there free", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(10);
			World.Receive(3, 0, World.Door);
			AsSystem([&](FEnv& Env)
			{
				const std::vector<st_id> Chain = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 10));
				MoveOf(Env, Chain.at(0)).Call(Stock::FinishMoves, false);
				Corrected(Env, TransferOf(Env, Chain.at(0)).Id(), 8);
				MoveOf(Env, Chain.at(1)).Call(Stock::ReserveMoves);
				CHECK_EQ(NumberOf(MoveOf(Env, Chain.at(1)), "quantity"), 8.0);
				CHECK(FEngineWorld::OnShelf(Env, World.Door, World.Product) == std::make_pair(11.0, 8.0));
			});
		});

		Run("stock corrections: what a storage gives back is taken on by the one still open, which gives way when the receipt is corrected", []
		{
			const FChainWorld World("two_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Receipt = World.Announce(Env, 14);
				DoSome(Env, Receipt, 10);
				const st_id First = MoveOf(Env, Receipt).Related("move_dest_ids").Id();
				MoveOf(Env, First).Call(Stock::FinishMoves, false);
				Base::Search(Env["stock.move"], Stock::OpenMoves() && FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Vendors)}}).Call(Stock::FinishMoves, false);
				const FRecordset Second = OpenMoves(Env);
				CHECK_EQ(Second.Num(), 1U);
				const auto AsksAndHolds = [&](double Quantity)
				{
					double Asked = 0;
					double Held = 0;
					for (const FRecordset&& Open : OpenMoves(Env))
					{
						Asked += NumberOf(Open, "product_uom_qty");
						Held += NumberOf(Open, "quantity");
					}
					return IsSame(Asked, Quantity) && IsSame(Held, Quantity) && OpenMoves(Env).Mapped("picking_id").Num() == 1U;
				};
				CHECK(AsksAndHolds(4));
				Corrected(Env, TransferOf(Env, First).Id(), 7);
				CHECK(AsksAndHolds(7)); // three lie there again
				Corrected(Env, TransferOf(Env, Receipt).Id(), 7);
				CHECK(AsksAndHolds(4));
				CHECK(FEngineWorld::OnShelf(Env, World.Input, World.Product) == std::make_pair(4.0, 4.0));
				CHECK_EQ(OpenMoves(Env).Num(), 1U);
				Second.Call(Stock::FinishMoves, false);
				CHECK(World.OnShelf(Env) == std::make_pair(11.0, 0.0));
				CHECK(OpenMoves(Env).IsEmpty());
				CheckStockHolds(Env);
			});
		});

		Run("stock corrections: a storage corrected down leaves goods to store, for one step made again, until the receipt is corrected too", []
		{
			const FChainWorld World("two_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Receipt = World.Announce(Env, 10);
				MoveOf(Env, Receipt).Call(Stock::FinishMoves, false);
				const st_id Stored = MoveOf(Env, Receipt).Related("move_dest_ids").Id();
				MoveOf(Env, Stored).Call(Stock::FinishMoves, false);
				Corrected(Env, TransferOf(Env, Stored).Id(), 8);
				const FRecordset Again = OpenMoves(Env);
				CHECK_EQ(Again.Num(), 1U);
				CHECK_EQ(NumberOf(Again, "product_uom_qty"), 2.0);
				CHECK_EQ(StateOf(Again), "assigned");
				CHECK_EQ(Again.Related("location_id").Id(), World.Input);
				CHECK_EQ(Again.Related("location_dest_id").Id(), World.Shelf);
				Corrected(Env, TransferOf(Env, Receipt).Id(), 8);
				CHECK_EQ(StateOf(Again), "cancel");
				CHECK(OpenMoves(Env).IsEmpty());
				CHECK(World.OnShelf(Env) == std::make_pair(8.0, 0.0));
				CheckStockHolds(Env);
			});
		});

		Run("stock corrections: a receipt whose goods are stored already is not corrected at the cost of another's", []
		{
			const FChainWorld World("two_steps");
			AsSystem([&](FEnv& Env)
			{
				const st_id Stored = World.Announce(Env, 10);
				MoveOf(Env, Stored).Call(Stock::FinishMoves, false);
				MoveOf(Env, Stored).Related("move_dest_ids").Call(Stock::FinishMoves, false);
				const st_id Other = World.Announce(Env, 5);
				MoveOf(Env, Other).Call(Stock::FinishMoves, false);
				CHECK_ERROR("3 of \"Lamp\" went on from", Corrected(Env, TransferOf(Env, Stored).Id(), 7));
				const FRecordset Storage = OpenMoves(Env);
				CHECK_EQ(Storage.Num(), 1U);
				CHECK_EQ(NumberOf(Storage, "quantity"), 5.0);
				CHECK(Storage.Related("move_orig_ids").Ids() == std::vector<st_id>{Other});
				CHECK(FEngineWorld::OnShelf(Env, World.Input, World.Product) == std::make_pair(5.0, 5.0));
			});
		});

		Run("stock corrections: what lies at the door after one goes to the rest of its order, or is proposed back to stock", []
		{
			const FChainWorld World("one_step", "pick_ship", EDeliverySteps::AllAtOnce);
			World.Receive(40);
			AsSystem([&](FEnv& Env)
			{
				const auto Proposed = [&](double Quantity)
				{
					const FRecordset Back = Base::Search(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}});
					return Back.Num() == 1 && IsSame(NumberOf(Back, "product_uom_qty"), Quantity) && Back.Related("location_id").Id() == World.Door && Back.Related("location_dest_id").Id() == World.Shelf;
				};
				const auto TakeBack = [&]
				{
					Base::Search(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}}).Related("picking_id").Call(Stock::ValidateTransfer);
					CHECK(FEngineWorld::OnShelf(Env, World.Door, World.Product) == std::make_pair(0.0, 0.0));
					CHECK(OpenMoves(Env).IsEmpty());
				};
				// Ten went to the customer, as was said: it was eight.
				const std::vector<st_id> Less = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 10));
				MoveOf(Env, Less.at(0)).Call(Stock::FinishMoves, false);
				MoveOf(Env, Less.at(1)).Call(Stock::FinishMoves, false);
				Corrected(Env, TransferOf(Env, Less.at(1)).Id(), 8);
				CHECK(Proposed(2));
				TakeBack();
				// Eight were picked, as was said, and delivered: it was ten.
				const std::vector<st_id> More = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 8, 0, 0, 2));
				MoveOf(Env, More.at(0)).Call(Stock::FinishMoves, false);
				MoveOf(Env, More.at(1)).Call(Stock::FinishMoves, false);
				Corrected(Env, TransferOf(Env, More.at(0)).Id(), 10);
				CHECK(Proposed(2));
				TakeBack();
				// The rest of the order still waits for its pick: it takes what comes back.
				const std::vector<st_id> Part = StockChainWorld::FChainWorld::Answer(Env, World.MakeNeed(Env, 10, 0, 0, 3));
				DoSome(Env, Part.at(0), 8);
				DoSome(Env, Part.at(1), 8);
				const FRecordset Rest = Base::Search(Env["stock.move"], Stock::OpenMoves() && FDomain{{.Field = "location_dest_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Customers)}});
				CHECK_EQ(NumberOf(Rest, "product_uom_qty"), 2.0);
				CHECK_EQ(NumberOf(Rest, "quantity"), 0.0);
				Corrected(Env, TransferOf(Env, Part.at(1)).Id(), 6);
				CHECK_EQ(NumberOf(Rest, "quantity"), 2.0);
				CHECK(!Proposed(2));
				CheckStockHolds(Env);
			});
		});

		Run("stock corrections: a receipt corrected down is stored as corrected, by the same step", []
		{ CorrectReceived("two_steps"); });
		Run("stock corrections: a receipt corrected down is inspected and stored as corrected, by the same steps", []
		{ CorrectReceived("three_steps"); });
	}

	void PeopleTests()
	{
		Run("stock corrections: a clerk sees them and makes none, nobody reaches another company's, and no move says it is one", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 5);
			st_id Draft = 0;
			st_id Line = 0;
			st_id Finished = 0;
			st_id Move = 0;
			FReturnWorld::Keep(World.Admin, [&](FEnv& Env)
			{
				Finished = Corrected(Env, Receipt, 4).Id();
				const FRecordset Made = Correction(Env, Receipt);
				Draft = Made.Id();
				Line = Made.Related("line_ids").Id();
				Move = Env["stock.picking"].Browse({Receipt}).Related("move_ids").Id();
				CHECK_ERROR("Only a correction says", Base::Write(Env["stock.move"].Browse({Move}), Env.Vals({{"correction_id", FValue::Ref(Draft)}})));
				CHECK_ERROR("Only a correction says", Base::Write(Env["stock.correction"].Browse({Finished}).Related("move_ids"), Env.Vals({{"correction_id", FValue()}})));
				CHECK_ERROR("the correction sets them", Base::Write(Env["stock.correction.line"].Browse({Line}), Env.Vals({{"quantity_done", FValue(9.0)}})));
				CHECK_ERROR("the correction sets them", Base::Write(Env["stock.correction"].Browse({Draft}), Env.Vals({{"state", "done"}})));
			});
			CHECK_EQ(On(World.AsClerk, "stock.correction", "search_read", FJsonDoc::object()).Body.at("records").size(), size_t(2));
			CHECK_EQ(On(World.AsClerk, "stock.correction", "create", FJsonDoc{{"values", {{"picking_id", Receipt}, {"reason", "Mine"}}}}).Status, 403);
			for (const char* Button : {"call/action_validate", "call/action_validate_as_counted", "call/action_validate_with_stock"})
			{
				CHECK_EQ(On(World.AsClerk, "stock.correction", Button, FJsonDoc{{"ids", {Draft}}}).Status, 403);
			}
			CHECK_EQ(On(World.AsClerk, "stock.correction.line", "write", FJsonDoc{{"ids", {Line}}, {"values", {{"quantity", 0}}}}).Status, 403);
			CHECK(On(World.AsNobody, "stock.correction", "search_read", FJsonDoc::object()).Status != 200);
			AsSystem([&](FEnv& Env) { // Sal works in the southern company alone from now on
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"company_ids", FValue::Ids(std::vector<st_id>{World.South})}, {"company_id", FValue::Ref(World.South)}}));
				Env.Commit();
			});
			CHECK_EQ(On(World.AsClerk, "stock.correction", "search_read", FJsonDoc::object()).Body.at("records").size(), size_t(0));
			CHECK_EQ(On(World.AsClerk, "stock.correction.line", "search_read", FJsonDoc::object()).Body.at("records").size(), size_t(0));
		});

		Run("stock corrections: of two at once, and of a return at once, the second decides from what the first left", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 10);
			st_id Mine = 0;
			st_id Theirs = 0;
			st_id Return = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Begun = [&]
				{
					const FRecordset Made = Correction(Env, Receipt);
					Base::Write(Made.Related("line_ids"), Env.Vals({{"quantity", FValue(4.0)}}));
					return Made.Id();
				};
				Mine = Begun();
				Theirs = Begun();
				Return = FReturnWorld::Return(Env, Receipt, 6).Id();
				Env.Commit();
			});
			const auto Correct = [](st_id One)
			{ return [One](FEnv& Env)
			  { Env["stock.correction"].Browse({One}).Call(Stock::ValidateCorrection); }; };
			CHECK(Has(AtOnce(Correct(Mine), Correct(Theirs)), "corrected since this correction was begun"));
			CHECK(Has(RefusalOf([&]
			{ AsSystem([&](FEnv& Env)
			  { Env["stock.return.picking"].Browse({Return}).Call(Stock::CreateReturn); }); }),
			          "Lamp: 4 Units can still be returned, not 6"));
			AsSystem([&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0));
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});
	}

	void AppsStockCorrectTestsEach()
	{
		QuantityTests();
		ReturnedTests();
		ChainTests();
		PeopleTests();
	}
} // namespace

extern const FArea AppsStockCorrectTests;
constinit const FArea AppsStockCorrectTests("stock corrections", {}, AppsStockCorrectTestsEach);
