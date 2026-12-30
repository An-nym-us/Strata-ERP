// What keeps the papers and the stock saying the same: a move and its lines are of one product, a done move keeps which
// document and contact it was for, goods picked for one transfer are not taken by another, and one step makes a thousand
// lines of single pieces at the most.
#include "StockReturnWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockCorrect.h"
#include "stock/StockMoves.h"
#include "stock/StockScrap.h"
#include "worlds/LoginWorld.h"

#include <functional>
#include <utility>

#include <stock/StockLots.h>

using namespace Strata;
using namespace StockReturnWorld;

namespace
{
	void ProductTests()
	{
		Run("stock guards: the product of a move under way or with lines is not changed, and a line is of its move's product", []
		{
			const FEngineWorld World;
			World.Receive(5);
			World.Receive(5, World.Desk);
			AsUser(World.Sal, [&](FEnv& Env)
			{
				const auto Give = [&](const FRecordset& One, st_id Product)
				{ Env.Atomic([&]
				  { Base::Write(One, Env.Vals({{"product_id", FValue::Ref(Product)}})); }); };
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2)});
				Give(Out, World.Desk); // a draft without lines
				Give(Out, World.Product);
				const FRecordset Line = FEngineWorld::MakeLine(Env, Out, World.Shelf, 1);
				CHECK_ERROR("The product of a move that is under way or has lines", Give(Out, World.Desk));
				Give(Out, World.Product); // as it is
				CHECK_ERROR("This line is of another product than its move", Give(Line, World.Desk));
				Base::Unlink(Line);
				Out.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Out), "assigned");
				CHECK_ERROR("The product of a move that is under way or has lines", Give(Out, World.Desk));
				CHECK_ERROR("This line is of another product than its move", Give(Out.Related("move_line_ids"), World.Desk));
				CHECK_ERROR("This line is of another product than its move", Env.Atomic([&]
				{ Base::Create(Env["stock.move.line"], Env.Vals({{"move_id", FValue::Ref(Out.Id())}, {"company_id", FValue::Ref(World.Company)}, {"product_id", FValue::Ref(World.Desk)}, {"uom_id", FValue::Ref(World.Units)}, {"quantity", FValue(1.0)}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}})); }));
				CHECK_EQ(Out.Related("move_line_ids").Related("product_id").Id(), World.Product);
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 2.0));
				CHECK(FEngineWorld::OnShelf(Env, World.Shelf, World.Desk) == std::make_pair(5.0, 0.0));
			});
		});
	}

	void PaperTests()
	{
		Run("stock guards: a done move keeps the document, contact and refund it was for, and nobody types where a move or transfer came from", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 3);
			st_id Done = 0;
			st_id Open = 0;
			st_id Transfer = 0;
			st_id Contact = 0;
			AsSystem([&](FEnv& Env)
			{
				Done = Env["stock.picking"].Browse({Receipt}).Related("move_ids").Id();
				Contact = Base::Create(Env["res.partner"], Env.Vals({{"name", "Somebody"}})).Id();
				Transfer = World.MakeTransfer(Env, {{World.Product, 1}});
				Open = Env["stock.picking"].Browse({Transfer}).Related("move_ids").Id();
				Env.Commit();
			});
			const auto Write = [&](const char* Model, st_id Id, const FJsonDoc& Values)
			{ return On(World.AsClerk, Model, "write", FJsonDoc{{"ids", {Id}}, {"values", Values}}); };
			for (const FJsonDoc& Values : {FJsonDoc{{"origin", "SO7"}}, FJsonDoc{{"partner_id", Contact}}, FJsonDoc{{"to_refund", true}}, FJsonDoc{{"procure_method", "make_to_order"}}})
			{
				CHECK(Has(Write("stock.move", Done, Values).Body.dump(), "A done or cancelled move is not changed"));
				CHECK_EQ(Write("stock.move", Open, Values).Status, 200);
			}
			CHECK_EQ(Write("stock.move", Done, {{"date_deadline", "2027-01-01 00:00:00"}}).Status, 200); // what is said beside it is free
			const FJsonDoc One = FJsonDoc::array({Done});
			for (const st_id Move : {Done, Open})
			{
				for (const FJsonDoc& Values : {FJsonDoc{{"origin_model", "sale.order"}}, FJsonDoc{{"origin_id", 7}}, FJsonDoc{{"rule_id", 1}}, FJsonDoc{{"origin_returned_move_id", Done}}, FJsonDoc{{"move_orig_ids", One}}, FJsonDoc{{"move_dest_ids", One}}})
				{
					CHECK(Has(Write("stock.move", Move, Values).Body.dump(), "is read-only"));
				}
			}
			for (const st_id Paper : {Receipt, Transfer})
			{
				for (const FJsonDoc& Values : {FJsonDoc{{"origin_model", "sale.order"}}, FJsonDoc{{"origin_id", 7}}, FJsonDoc{{"backorder_id", Receipt}}, FJsonDoc{{"return_id", Receipt}}})
				{
					CHECK(Has(Write("stock.picking", Paper, Values).Body.dump(), "is read-only"));
				}
			}
		});
	}

	// Whether `Step` is refused because the goods are picked for the transfer, named, and leaves the shelf as it was.
	void CheckPickedKept(const FEnv& Env, const FEngineWorld& World, const std::string& Name, const std::function<void()>& Step)
	{
		const std::pair<double, double> Before = World.OnShelf(Env);
		const std::string Said = RefusalOf([&]
		{ Env.Atomic(Step); });
		CHECK(Has(Said, "cannot be taken: it is picked already for " + Name));
		CHECK(World.OnShelf(Env) == Before);
	}

	void PickedTests()
	{
		Run("stock guards: goods picked for a transfer are not scrapped, corrected away or sent with another", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 10);
			st_id Picked = 0;
			AsSystem([&](FEnv& Env)
			{
				Picked = World.MakeTransfer(Env, {{World.Product, 8}}, "WH/OUT/77");
				const FRecordset Order = Env["stock.picking"].Browse({Picked});
				Order.Related("move_ids").Call(Stock::ConfirmMoves);
				Order.Related("move_ids").Call(Stock::ReserveMoves);
				Base::Write(Order.Related("move_line_ids"), Env.Vals({{"picked", true}}));
				Env.Commit();
			});
			AsUser(World.Admin, [&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::make_pair(10.0, 8.0));
				const auto Scrap = [&](double Quantity)
				{ Base::Create(Env["stock.scrap"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"scrap_qty", FValue(Quantity)}, {"location_id", FValue::Ref(World.Shelf)}})).Call(Stock::ValidateScrap); };
				CheckPickedKept(Env, World, "WH/OUT/77", [&]
				{ Scrap(3); });
				CheckPickedKept(Env, World, "WH/OUT/77", [&]
				{
					const FRecordset Less = Base::Create(Env["stock.correction"], Env.Vals({{"picking_id", FValue::Ref(Receipt)}, {"reason", "Counted wrong"}}));
					Base::Write(Less.Related("line_ids"), Env.Vals({{"quantity", FValue(7.0)}}));
					Less.Call(Stock::ValidateCorrection);
				});
				CheckPickedKept(Env, World, "WH/OUT/77", [&]
				{
					const FRecordset Other = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 3)});
					FEngineWorld::MakeLine(Env, Other, World.Shelf, 3); // by hand, where 2 are free
					Other.Call(Stock::FinishMoves, false);
				});
				Scrap(2); // what is free
				CHECK(World.OnShelf(Env) == std::make_pair(8.0, 8.0));
				Env["stock.picking"].Browse({Picked}).Call(Stock::ValidateTransfer);
				CHECK(World.OnShelf(Env) == std::make_pair(0.0, 0.0));
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});

		Run("stock guards: at a place that allows stock below zero, picked goods are in nobody's way", []
		{
			const FReturnWorld World;
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.location"].Browse({World.Shelf}), Env.Vals({{"allow_negative", true}}));
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 4)});
				Out.Call(Stock::ConfirmMoves);
				Base::Write(Out.Related("move_line_ids"), Env.Vals({{"picked", true}}));
				const FRecordset Other = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 3)});
				FEngineWorld::MakeLine(Env, Other, World.Shelf, 3);
				Other.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Other), "done");
				CHECK_EQ(World.OnShelf(Env).first, 1.0);
			});
		});
	}

	void PieceTests()
	{
		Run("stock guards: a move of a serial product gets a line for each piece up to a thousand; more stay on one line, which is neither numbered nor validated", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Phone = Base::Create(Env["product.product"], Env.Vals({{"name", "Phone"}, {"store_by", "serial"}})).Id();
				const auto Confirmed = [&](st_id From, st_id To, st_id Operation, double Quantity)
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, From, To, Operation, Quantity, 0, Phone)});
					Move.Call(Stock::ConfirmMoves);
					return Move;
				};
				CHECK_EQ(Confirmed(World.Vendors, World.Shelf, World.Receipts, 1000).Related("move_line_ids").Num(), 1000U);
				const FRecordset Slip = Confirmed(World.Vendors, World.Shelf, World.Receipts, 1000000000);
				CHECK_EQ(Slip.Related("move_line_ids").Num(), 1U);
				CHECK_EQ(Confirmed(World.Vendors, World.Shelf, World.Receipts, 1001).Related("move_line_ids").Num(), 1U);
				CHECK_ERROR("At most 1000 pieces", Slip.Call(Stock::NumberLines));
				CHECK_EQ(Slip.Related("move_line_ids").Num(), 1U);
				Base::Write(Slip.Related("move_line_ids"), Env.Vals({{"lot_name", "ONE"}}));
				CHECK_ERROR("Each serial number is one piece", Env.Atomic([&]
				{ Slip.Call(Stock::FinishMoves, false); }));
				// Stock without numbers, brought in where the operation used none.
				Base::Create(Env["stock.quant"], Env.Vals({{"product_id", FValue::Ref(Phone)}, {"location_id", FValue::Ref(World.Shelf)}, {"company_id", FValue::Ref(World.Company)}, {"quantity", FValue(2001.0)}}));
				CHECK_EQ(Confirmed(World.Shelf, World.Customers, 0, 1001).Related("move_line_ids").Num(), 1U);
				CHECK_EQ(Confirmed(World.Shelf, World.Customers, 0, 1000).Related("move_line_ids").Num(), 1000U);
			});
		});
	}

	void AppsStockGuardTestsEach()
	{
		ProductTests();
		PaperTests();
		PickedTests();
		PieceTests();
	}
} // namespace

extern const FArea AppsStockGuardTests;
constinit const FArea AppsStockGuardTests("stock guards", {}, AppsStockGuardTestsEach);
