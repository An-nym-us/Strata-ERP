// Counts (apps/stock/StockCount*.cpp): their lines, what stock said when each was counted whatever moved before and after,
// what a counter posts alone and what an administrator approves, and what posting does to stock and to the orders on it.
#include "StockCountWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockCorrect.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <utility>
#include <vector>

using namespace StockCountWorld;

namespace
{
	void LineTests()
	{
		Run("stock counts: starting one makes a line of everything there is in its scope, once", []
		{
			const FCountWorld World;
			World.Receive(10);
			World.Receive(3, World.Desk);
			World.Receive(2, 0, World.Output);
			World.Receive(4, World.Desk, World.Output);
			World.Send(0); // nothing: no line of it
			const st_id Whole = World.Count(World.AsClerk);
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Whole, "line_count"), FJsonDoc(4));
			CHECK_EQ(FCountWorld::State(Whole), "in_progress");
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Whole, "action_start"), std::string()); // somebody else pressed first
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Whole, "line_count"), FJsonDoc(4));
			const st_id Place = World.Count(World.AsClerk, {{"location_ids", {World.Shelf}}});
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Place, "line_count"), FJsonDoc(2));
			const st_id Lamps = World.Count(World.AsClerk, {{"product_ids", {World.Product}}});
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Lamps, "line_count"), FJsonDoc(2));
			CHECK(World.Line(Lamps) != 0);
			CHECK_EQ(World.Line(Lamps, World.Desk), st_id(0));
			const st_id Kinds = FCountWorld::Make("product.category", {{"name", "Furniture"}});
			const st_id Chairs = FCountWorld::Make("product.category", {{"name", "Chairs"}, {"parent_id", FValue::Ref(Kinds)}});
			FCountWorld::Set("product.product", World.Desk, {{"categ_id", FValue::Ref(Chairs)}});
			const st_id Furniture = World.Count(World.AsClerk, {{"categ_ids", {Kinds}}});
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Furniture, "line_count"), FJsonDoc(2));
			CHECK_EQ(World.Line(Furniture), st_id(0));
			CHECK(Has(FCountWorld::Read(World.AsClerk, "stock.count", Whole, "name").dump(), "CNT/"));
		});

		Run("stock counts: what is found and on no list gets a line, with a lot that is new or known, where the count is", []
		{
			const FCountWorld World;
			World.Receive(10);
			const st_id Count = World.Count(World.AsClerk, {{"location_ids", {World.Shelf}}});
			const auto Found = [&](FJsonDoc Values)
			{
				Values["count_id"] = Count;
				return FCountWorld::Refusal(On(World.AsClerk, "stock.count.line", "create", FJsonDoc{{"values", Values}}));
			};
			// The screen of a count names it beside the line, not in it.
			CHECK_EQ(FCountWorld::Refusal(On(World.AsClerk, "stock.count.line", "create", FJsonDoc{{"values", {{"product_id", World.Desk}, {"location_id", World.Shelf}, {"lot_name", "D-7"}, {"qty_counted", 3}}}, {"context", {{"default_count_id", Count}}}})), std::string());
			CHECK(Has(Found({{"product_id", World.Desk}, {"location_id", World.Shelf}, {"lot_name", "D-7"}, {"qty_counted", 1}}), "has a line for that already"));
			CHECK(Has(Found({{"product_id", World.Product}, {"location_id", World.Shelf}, {"qty_counted", 1}}), "has a line for that already"));
			CHECK(Has(Found({{"product_id", World.Desk}, {"location_id", World.Output}, {"qty_counted", 1}}), "not part of the count"));
			const st_id Service = FCountWorld::Make("product.product", {{"name", "Repair"}, {"type", "service"}});
			const st_id Screws = FCountWorld::Make("product.product", {{"name", "Screws"}, {"store_by", "untracked"}}); // moved, never on hand
			for (const st_id NotKept : {Service, Screws})
			{
				CHECK(Has(Found({{"product_id", NotKept}, {"location_id", World.Shelf}, {"qty_counted", 1}}), "Only goods"));
			}
			st_id Lot = 0;
			AsSystem([&](FEnv& Env)
			{ Lot = Base::Search(Env["stock.lot"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "D-7"}}).Id(); });
			CHECK(Lot != 0);
			CHECK(Has(Found({{"product_id", World.Product}, {"location_id", World.Shelf}, {"lot_id", Lot}, {"qty_counted", 1}}), "of another product"));
			const st_id Line = World.Line(Count, World.Desk);
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "unexpected"), FJsonDoc(true));
			CHECK(Has(FCountWorld::Write(World.AsClerk, "stock.count.line", Line, {{"product_id", World.Product}}), "stays as it is"));
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), std::string());
			CHECK_EQ(World.Stock(World.Desk), 3.0);
			CHECK_EQ(World.Stock(), 10.0); // the line nobody counted changed nothing
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["stock.quant"], FDomain{{"lot_id", ST_EQ, FValue::Ref(Lot)}}).Get("quantity").AsFloat(), 3.0); });
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: the counting buttons write one more, none and as many as stock says, and a number is taken back", []
		{
			const FCountWorld World;
			World.Receive(10);
			const st_id Count = World.Count(World.AsClerk);
			const st_id Line = World.Line(Count);
			const auto Counted = [&]
			{ return FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "qty_counted"); };
			CHECK_EQ(Counted(), FJsonDoc(nullptr));
			for (const auto& [Button, After] : {std::pair{"action_one_more", 1.0}, {"action_one_more", 2.0}, {"action_none_here", 0.0}, {"action_as_expected", 10.0}, {"action_one_more", 11.0}})
			{
				CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count.line", Line, Button), std::string());
				CHECK_EQ(Counted(), FJsonDoc(After));
			}
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "qty_difference"), FJsonDoc(1.0));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "counted_by_id")["id"], FJsonDoc(World.Sal));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Count, "progress"), FJsonDoc(100.0));
			CHECK_EQ(FCountWorld::Write(World.AsClerk, "stock.count.line", Line, {{"qty_counted", nullptr}}), std::string());
			CHECK_EQ(Counted(), FJsonDoc(nullptr));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "counted_at"), FJsonDoc(nullptr));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Count, "progress"), FJsonDoc(0.0));
			CHECK(!FCountWorld::Type(World.AsClerk, Line, -1).empty());
			CHECK(Has(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), "Nothing was counted"));
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_zero_rest"), std::string());
			CHECK_EQ(Counted(), FJsonDoc(0.0));
		});

		Run("stock counts: a line is found by the barcode of its place or product, a name, a lot or a package, typed as a scanner does", []
		{
			const FCountWorld World;
			World.Receive(10);
			World.Receive(1, World.Desk, World.Output);
			FCountWorld::Set("product.product", World.Product, {{"barcode", "4006381333931"}});
			FCountWorld::Set("stock.location", World.Output, {{"barcode", "OUT-1"}});
			const st_id Count = World.Count(World.AsClerk);
			const auto Finds = [&](const char* Text)
			{
				const FRemote Answer = On(World.AsClerk, "stock.count.line", "search", FJsonDoc{{"domain", {{"find_text", "ilike", Text}}}});
				CHECK_EQ(Answer.Status, 200);
				return Answer.Body["ids"];
			};
			CHECK_EQ(Finds("4006381333931"), FJsonDoc::array({World.Line(Count)}));
			CHECK_EQ(Finds("OUT-1"), FJsonDoc::array({World.Line(Count, World.Desk, World.Output)}));
			CHECK_EQ(Finds("lam"), FJsonDoc::array({World.Line(Count)}));
			CHECK_EQ(Finds("400638"), FJsonDoc::array()); // a barcode is read whole
			CHECK(Has(FCountWorld::Read(World.AsClerk, "stock.count.line", World.Line(Count), "find_text").dump(), "Lamp"));
		});
	}

	void PostingTests()
	{
		Run("stock counts: what moves before, between and after counting is taken into account, whatever any clock says", []
		{
			const FCountWorld World;
			World.Receive(10);
			const st_id Count = World.Count(World.AsClerk);
			const st_id Line = World.Line(Count);
			World.Receive(5);                                                    // 15 when it is counted
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 14), std::string()); // one is missing
			World.Send(4);
			World.Receive(2);
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "qty_expected"), FJsonDoc(15.0));
			// The server that wrote it down was a year ahead: nothing is worked out from its clock.
			FCountWorld::Set("stock.count.line", Line, {{"counted_at", FValue(Now().AddDays(365))}});
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(World.Stock(), 13.0);
			World.Send(1);
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), std::string());
			CHECK_EQ(World.Stock(), 11.0); // 10 + 5 - 4 + 2 - 1, less the one missing
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.count.line"].Browse({Line}).Related("move_id");
				CHECK_EQ(Move.Get("product_uom_qty").AsFloat(), 1.0);
				CHECK_EQ(Move.Related("location_id").Id(), World.Shelf);
				CHECK_EQ(Move.Related("location_dest_id").Id(), Env["res.company"].Browse({World.Company}).Related("inventory_loss_location_id").Id());
				CHECK_EQ(std::string(Move.Get("origin_model").AsStr()), "stock.count");
				CHECK_EQ(Move.Get("origin_id").AsInt(), Count);
				CHECK_EQ(std::string(Move.Get("reference").AsStr()), std::string(Env["stock.count"].Browse({Count}).Get("name").AsStr()));
			});
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: numbers typed in later from a sheet are compared with the stock of the sheet's moment", []
		{
			const FCountWorld World;
			World.Receive(10);
			World.Receive(6, World.Desk);
			const st_id Count = World.Count(World.AsClerk);
			const FDatetimeValue Moment = Now();
			CHECK(Becomes([&]
			{ return Now().ToString() > Moment.ToString(); }));
			World.Receive(5);
			World.Send(2);
			// Another count puts one desk right after the sheet was written: that moved nothing.
			const st_id Other = World.Count(World.AsAdmin, {{"product_ids", {World.Desk}}});
			CHECK_EQ(FCountWorld::Type(World.AsAdmin, World.Line(Other, World.Desk), 5), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Other, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Other, "action_approve"), std::string());
			CHECK(Has(FCountWorld::Write(World.AsClerk, "stock.count", Count, {{"counted_at", Now().AddDays(1).ToString()}}), "between the start"));
			CHECK(Has(FCountWorld::Write(World.AsClerk, "stock.count", Count, {{"counted_at", Now().AddDays(-1).ToString()}}), "between the start"));
			CHECK_EQ(FCountWorld::Write(World.AsClerk, "stock.count", Count, {{"counted_at", Moment.ToString()}}), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count), 9), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count, World.Desk), 5), std::string());
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", World.Line(Count), "qty_expected"), FJsonDoc(10.0));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", World.Line(Count, World.Desk), "qty_difference"), FJsonDoc(0.0));
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), std::string());
			CHECK_EQ(World.Stock(), 12.0); // 10 + 5 - 2, less the one the sheet missed
			CHECK_EQ(World.Stock(World.Desk), 5.0);
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: a transfer corrected after its goods were counted is put right once", []
		{
			const FCountWorld World;
			World.Receive(20);
			const st_id Delivery = World.Deliver(10); // twelve left: stock says ten, eight are there
			const st_id Count = World.Count(World.AsClerk);
			const st_id Line = World.Line(Count);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 8), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Count), "to_approve");
			FCountWorld::Correct(Delivery, 12);
			CHECK_EQ(World.Stock(), 8.0);
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), std::string());
			CHECK_EQ(World.Stock(), 8.0);
			CHECK_EQ(FCountWorld::Adjustments(Count), size_t(0));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "outcome"), FJsonDoc("right"));
			// The other way round: stock was right when it was counted, and a wrong correction made it differ.
			const st_id Second = World.Count(World.AsClerk);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Second), 8), std::string());
			FCountWorld::Correct(Delivery, 13, Stock::ValidateWithStock); // the first count saw these goods as well
			CHECK_EQ(World.Stock(), 7.0);
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Second, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Second), "to_approve");
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Second, "action_approve"), std::string());
			CHECK_EQ(World.Stock(), 8.0);
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: a sheet's numbers leave out corrections of what moved before it, not of what moved since", []
		{
			const FCountWorld World;
			World.Receive(20);
			const st_id Before = World.Deliver(10); // twelve left
			const st_id Count = World.Count(World.AsClerk);
			const st_id Line = World.Line(Count);
			const FDatetimeValue Moment = Now(); // eight are there
			CHECK(Becomes([&]
			{ return Now().ToString() > Moment.ToString(); }));
			const st_id Since = World.Deliver(5); // three left
			FCountWorld::Correct(Before, 12);
			FCountWorld::Correct(Since, 3);
			CHECK_EQ(World.Stock(), 5.0);
			CHECK_EQ(FCountWorld::Write(World.AsClerk, "stock.count", Count, {{"counted_at", Moment.ToString()}}), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 8), std::string());
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "qty_expected"), FJsonDoc(8.0));
			FCountWorld::Correct(Since, 4); // after the number was typed in, and still of goods that left after the sheet
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Count), "posted");
			CHECK_EQ(World.Stock(), 4.0);
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: a count is posted once, and stays as it is with who counted, who approved and when", []
		{
			const FCountWorld World;
			World.Receive(10);
			World.Receive(4, World.Desk);
			FCountWorld::Set("product.product", World.Product, {{"list_price", 7.0}});
			const st_id Count = World.Count(World.AsClerk);
			const st_id Line = World.Line(Count);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 8), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count, World.Desk), 4), std::string());
			CHECK(Has(FCountWorld::Said(World.AsClerk, "stock.count", Count, "action_finish"), "administrator looks"));
			CHECK_EQ(FCountWorld::State(Count), "to_approve");
			CHECK_EQ(World.Stock(), 10.0);
			for (int Press = 0; Press < 2; ++Press)
			{
				CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), std::string());
				CHECK_EQ(World.Stock(), 8.0);
				CHECK_EQ(FCountWorld::Adjustments(Count), size_t(1));
			}
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Count, "accuracy"), FJsonDoc(50.0));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Count, "value_lost"), FJsonDoc(14.0));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Count, "value_found"), FJsonDoc(0.0));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "outcome"), FJsonDoc("missing"));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", World.Line(Count, World.Desk), "outcome"), FJsonDoc("right"));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "counted_by_id")["id"], FJsonDoc(World.Sal));
			CHECK(FCountWorld::Read(World.AsClerk, "stock.count", Count, "approved_by_id")["id"] != FJsonDoc(World.Sal));
			for (const auto& Who : {World.AsClerk, World.AsAdmin})
			{
				CHECK(!FCountWorld::Type(Who, Line, 3).empty());
				CHECK(!FCountWorld::Write(Who, "stock.count.line", Line, {{"note", "changed"}}).empty());
				CHECK(!FCountWorld::Write(Who, "stock.count", Count, {{"blind", true}}).empty());
				CHECK(!FCountWorld::Write(Who, "stock.count", Count, {{"state", "draft"}}).empty());
				CHECK(!FCountWorld::Press(Who, "stock.count", Count, "action_cancel").empty());
				CHECK(!FCountWorld::Press(Who, "stock.count", Count, "action_send_back").empty());
				CHECK(!FCountWorld::Refusal(On(Who, "stock.count", "unlink", FJsonDoc{{"ids", {Count}}})).empty());
				CHECK(!FCountWorld::Refusal(On(Who, "stock.count.line", "unlink", FJsonDoc{{"ids", {Line}}})).empty());
			}
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: what an order holds is let go of when it is missing, and the order is named; what is picked is not", []
		{
			const FCountWorld World;
			World.Receive(10);
			st_id Order = 0;
			AsSystem([&](FEnv& Env)
			{
				Order = World.MakeTransfer(Env, {{World.Product, 8}}, "WH/OUT/77");
				Env["stock.picking"].Browse({Order}).CallDynamic("action_confirm");
				Env["stock.picking"].Browse({Order}).Related("move_ids").Call(Stock::ReserveMoves);
				Env.Commit();
			});
			const auto CountsTo = [&](double Quantity)
			{
				const st_id Count = World.Count(World.AsClerk);
				CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count), Quantity), std::string());
				CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
				return Count;
			};
			CHECK(Has(FCountWorld::Said(World.AsAdmin, "stock.count", CountsTo(5), "action_approve"), "WH/OUT/77"));
			FCountWorld::StockAddsUp();
			AsSystem([&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::pair(5.0, 5.0));
				Base::Write(Env["stock.picking"].Browse({Order}).Related("move_line_ids"), Env.Vals({{"picked", true}}));
				Env.Commit();
			});
			const st_id Second = CountsTo(3);
			CHECK(Has(FCountWorld::Press(World.AsAdmin, "stock.count", Second, "action_approve"), "WH/OUT/77"));
			CHECK_EQ(World.Stock(), 5.0);
			CHECK_EQ(FCountWorld::State(Second), "to_approve");
			CHECK_EQ(FCountWorld::Adjustments(Second), size_t(0));
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: what is counted as missing and left meanwhile refuses the count, which can be counted again", []
		{
			const FCountWorld World;
			World.Receive(10);
			const st_id Count = World.Count(World.AsClerk);
			const st_id Line = World.Line(Count);
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count.line", Line, "action_none_here"), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			World.Send(7);
			CHECK(Has(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), "not enough stock"));
			CHECK_EQ(World.Stock(), 3.0);
			CHECK(Has(FCountWorld::Type(World.AsClerk, Line, 3), "under way"));
			CHECK(!FCountWorld::Press(World.AsClerk, "stock.count.line", Line, "action_count_again").empty()); // not a clerk's
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count.line", Line, "action_count_again"), std::string());
			CHECK_EQ(FCountWorld::State(Count), "in_progress");
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 3), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Count), "posted"); // nothing differs: nobody has to look
			CHECK_EQ(FCountWorld::Adjustments(Count), size_t(0));
			CHECK_EQ(World.Stock(), 3.0);
		});

		Run("stock counts: the same stock is counted in one open count at a time", []
		{
			const FCountWorld World;
			World.Receive(10);
			const st_id First = World.Count(World.AsClerk);
			const st_id Second = World.Count(World.AsClerk);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(First), 9), std::string());
			CHECK(Has(FCountWorld::Type(World.AsClerk, World.Line(Second), 9), "counted already in"));
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", First, "action_finish"), std::string());
			CHECK(Has(FCountWorld::Type(World.AsClerk, World.Line(Second), 9), "counted already in"));
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", First, "action_approve"), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Second), 9), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Second, "action_finish"), std::string());
			CHECK_EQ(World.Stock(), 9.0); // the one missing is taken off once
			const st_id Third = World.Count(World.AsClerk);
			const st_id Fourth = World.Count(World.AsClerk);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Third), 1), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Third, "action_cancel"), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Fourth), 9), std::string());
		});
	}

	void ApprovalTests()
	{
		Run("stock counts: a counter posts alone up to what the company allows, of products an administrator set a value on", []
		{
			const FCountWorld World;
			World.Receive(100);
			World.Receive(100, World.Desk);
			const auto Limit = [&](double Value)
			{ CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", {{{"count_approval_value", Value}}}}}).Status, 200); };
			// Counts so many less than there are; whether it was posted without an administrator.
			const auto PostsAlone = [&](double Missing, st_id Item = 0)
			{
				const st_id Count = World.Count(World.AsClerk);
				CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count, Item), World.Stock(Item) - Missing), std::string());
				CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
				const bool bPosted = FCountWorld::State(Count) == "posted";
				CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Count, "approved_by_id"), FJsonDoc(nullptr));
				CHECK(!bPosted || FCountWorld::Read(World.AsClerk, "stock.count", Count, "posted_by_id")["id"] == FJsonDoc(World.Sal));
				if (!bPosted)
				{
					CHECK(!FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_approve").empty());
					CHECK(!FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_cancel").empty());
					CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_cancel"), std::string());
				}
				return bPosted;
			};
			FCountWorld::Set("product.product", World.Product, {{"count_value", 10.0}});
			CHECK(PostsAlone(0));
			CHECK(!PostsAlone(0.5)); // nothing is allowed until the company says so
			Limit(100);
			CHECK(PostsAlone(10));
			CHECK(!PostsAlone(10.5));
			CHECK(!PostsAlone(-10.5)); // too much is weighed as what is missing
			// The price it is sold at does not vouch for a product.
			CHECK_EQ(FCountWorld::Write(World.AsAdmin, "product.product", World.Desk, {{"list_price", 0.01}}), std::string());
			CHECK(!PostsAlone(1, World.Desk));
			CHECK(!FCountWorld::Write(World.AsClerk, "product.product", World.Desk, {{"count_value", 0.01}}).empty());
			FCountWorld::Set("product.product", World.Desk, {{"count_value", 0.0}});
			CHECK(!PostsAlone(1, World.Desk));
			CHECK(On(World.AsClerk, "res.config.settings", "call/set_values", FJsonDoc{{"args", {{{"count_approval_value", 100000}}}}}).Status != 200);
			CHECK(!PostsAlone(11));
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: pieces counted one by one while stock changed are marked, and an administrator looks", []
		{
			const FCountWorld World;
			World.Receive(10);
			FCountWorld::Set("product.product", World.Product, {{"count_value", 1.0}});
			CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", {{{"count_approval_value", 1000}}}}}).Status, 200);
			const st_id Count = World.Count(World.AsClerk);
			const st_id Line = World.Line(Count);
			const auto PressTwice = [&]
			{
				for (int Press = 0; Press < 2; ++Press)
				{
					CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count.line", Line, "action_one_more"), std::string());
				}
			};
			const auto IsMarked = [&]
			{ return FCountWorld::Read(World.AsAdmin, "stock.count.line", Line, "changed_while_counted"); };
			PressTwice();
			CHECK_EQ(IsMarked(), FJsonDoc(false));
			World.Send(2); // those counted, or others: nobody knows
			PressTwice();  // the second finds stock as the first did, and the mark stays
			CHECK_EQ(IsMarked(), FJsonDoc(true));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", Line, "changed_while_counted"), FJsonDoc("refused"));
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Count), "to_approve"); // worth little enough, but for the mark
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count.line", Line, "action_count_again"), std::string());
			CHECK_EQ(IsMarked(), FJsonDoc(false));
			PressTwice();
			World.Send(1);
			PressTwice();
			CHECK_EQ(IsMarked(), FJsonDoc(true));
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 7), std::string()); // all counted in one go
			CHECK_EQ(IsMarked(), FJsonDoc(false));
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Count), "posted");
		});

		Run("stock counts: what a count covers and what was counted cannot be changed to get round its approval", []
		{
			const FCountWorld World;
			World.Receive(10);
			const st_id Count = World.Count(World.AsClerk);
			const st_id Line = World.Line(Count);
			CHECK(Has(FCountWorld::Write(World.AsClerk, "stock.count", Count, {{"kind", "spot"}}), "before it is started"));
			CHECK(!FCountWorld::Refusal(On(World.AsClerk, "stock.count", "unlink", FJsonDoc{{"ids", {Count}}})).empty());
			CHECK(!FCountWorld::Refusal(On(World.AsClerk, "stock.count.line", "unlink", FJsonDoc{{"ids", {Line}}})).empty());
			for (const char* Field : {"state", "counted_at", "counted_by_id", "stock_difference", "stock_when_counted", "open_slot", "hides_stock", "outcome", "move_id"})
			{
				CHECK(!FCountWorld::Write(World.AsClerk, "stock.count.line", Line, {{Field, nullptr}}).empty());
			}
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 1), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK(!FCountWorld::Type(World.AsClerk, Line, 10).empty());
			CHECK(!FCountWorld::Press(World.AsClerk, "stock.count.line", Line, "action_one_more").empty());
			CHECK(!FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_send_back").empty());
			CHECK(!FCountWorld::Write(World.AsClerk, "stock.count", Count, {{"counted_at", nullptr}}).empty());
			CHECK(!FCountWorld::Refusal(On(World.AsClerk, "stock.count.line", "create", FJsonDoc{{"values", {{"count_id", Count}, {"product_id", World.Desk}, {"location_id", World.Shelf}, {"qty_counted", 1}}}})).empty());
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_send_back"), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 10), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Count), "posted");
		});
	}

	void CycleTests()
	{
		Run("stock counts: a place whose turn it is gets one draft count a day, and its next date when that is posted", []
		{
			const FCountWorld World;
			World.Receive(10);
			World.Receive(2, 0, World.Output);
			const FDateValue Today = FDateValue::Today();
			const auto Next = [&](st_id Place)
			{
				FValue Date;
				AsSystem([&](FEnv& Env)
				{ Date = Env["stock.location"].Browse({Place}).Get("next_inventory_date"); });
				return Date.IsNull() ? FDateValue{} : Date.AsDate();
			};
			FCountWorld::Set("stock.location", World.Output, {{"last_inventory_date", Today + -3}, {"cyclic_inventory_frequency", 10}});
			CHECK(Next(World.Output) == Today + 7);
			FCountWorld::Set("stock.location", World.Output, {{"cyclic_inventory_frequency", 2}}); // the turn is past
			CHECK(Next(World.Output) == Today);
			FCountWorld::Set("stock.location", World.Output, {{"cyclic_inventory_frequency", 5}, {"next_inventory_date", Today + 1}});
			CHECK(Next(World.Output) == Today + 1);
			const auto RunJob = [&]
			{
				std::vector<st_id> Counts;
				AsSystem([&](FEnv& Env)
				{
					Env["stock.count"].CallDynamic("_cron_make_cycle_counts");
					Counts = Base::Search(Env["stock.count"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "cycle"}}).Ids();
					Env.Commit();
				});
				return Counts;
			};
			CHECK(RunJob().empty()); // tomorrow, not today
			FCountWorld::Set("stock.location", World.Output, {{"next_inventory_date", Today}});
			const std::vector<st_id> Made = RunJob();
			CHECK_EQ(Made.size(), size_t(1));
			CHECK_EQ(FCountWorld::State(Made.at(0)), "draft");
			FCountWorld::Set("stock.location", World.Shelf, {{"next_inventory_date", Today}});
			CHECK_EQ(RunJob().size(), size_t(1)); // the day's count is there
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Made.at(0), "action_start"), std::string());
			CHECK_EQ(World.Line(Made.at(0)), st_id(0));
			const st_id Line = World.Line(Made.at(0), 0, World.Output);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Line, 2), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Made.at(0), "action_finish"), std::string());
			CHECK_EQ(FCountWorld::State(Made.at(0)), "posted");
			CHECK(Next(World.Output) == Today + 5);
			// A place with a line nobody counted stays due.
			const st_id Whole = World.Count(World.AsClerk);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Whole, 0, World.Output), 2), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Whole, "action_finish"), std::string());
			CHECK(Next(World.Shelf) == Today);
		});

		Run("stock counts: asking for a count of chosen stock starts one with exactly that", []
		{
			const FCountWorld World;
			World.Receive(10);
			World.Receive(3, World.Desk);
			World.Receive(4, World.Desk, World.Output);
			std::vector<st_id> Desks;
			st_id Action = 0;
			AsSystem([&](FEnv& Env)
			{
				Desks = Base::Search(Env["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Desk)}, {.Field = "location_id.usage", .OperatorCode = ST_EQ, .Value = "internal"}}).Ids();
				Action = Env.Ref("stock.action_server_request_count").Id();
			});
			const FRemote Asked = On(World.AsClerk, "stock.quant", "run_action", FJsonDoc{{"action", Action}, {"ids", Desks}});
			CHECK_EQ(FCountWorld::Refusal(Asked), std::string());
			CHECK(Has(Asked.Body.dump(), "CNT/"));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Count = Base::Search(Env["stock.count"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "spot"}});
				CHECK_EQ(Count.Num(), 1U);
				CHECK_EQ(StateOf(Count), "in_progress");
				CHECK_EQ(Count.Related("line_ids").Num(), 2U);
				CHECK_EQ(Count.Related("line_ids").Mapped("product_id").Id(), World.Desk);
			});
		});
	}

	void AppsStockCountTestsEach()
	{
		LineTests();
		PostingTests();
		ApprovalTests();
		CycleTests();
	}
} // namespace

extern const FArea AppsStockCountTests;
constinit const FArea AppsStockCountTests("stock counts", {}, AppsStockCountTestsEach);
