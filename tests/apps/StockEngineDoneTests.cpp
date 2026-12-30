// What a done or cancelled move and its lines moved stays as it was, whichever way it is written; a line always has a
// move; and no quant holds back more than it has, whatever a line is said to hold.
#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <string>
#include <utility>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	constexpr const char* MoveFrozen = "A done or cancelled move is not changed";
	constexpr const char* LineFrozen = "The lines of a done or cancelled move are not changed";

	// The refusal of a request, or nothing when it was carried out.
	std::string RefusalOn(const Server::FHeaders& Who, const char* Model, const char* Method, const FJsonDoc& Body)
	{
		const FRemote Answer = On(Who, Model, Method, Body);
		return Answer.Status == 200 ? "" : Answer.Body.dump();
	}

	// That the request was refused in these words, showing those it was answered with when not.
	void CheckRefusedInWords(const std::string& Refusal, const char* Words)
	{
		if (!Has(Refusal, Words))
		{
			CHECK_EQ(Refusal, Words);
		}
	}

	void FrozenTests()
	{
		Run("stock engine: a done or cancelled move, and a done line, are not changed by a write, through their transfer, or by a delete", []
		{
			const FEngineWorld World;
			World.Receive(4);
			st_id Done = 0;
			st_id Line = 0;
			st_id Receipt = 0;
			st_id Cancelled = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Base::Search(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}});
				Done = Move.Id();
				Line = Move.Related("move_line_ids").Id();
				Receipt = Move.Related("picking_id").Id();
				const FRecordset Dropped = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Dropped.Call(Stock::CancelMoves);
				Cancelled = Dropped.Id();
				CHECK_ERROR(MoveFrozen, Base::Write(Move, Env.Vals({{"state", "assigned"}}))); // not even by the system
				Env.Commit();
			});
			const FJsonDoc Ids = FJsonDoc::array({Done});
			for (const FJsonDoc& Values : {FJsonDoc{{"product_uom_qty", 9}}, FJsonDoc{{"quantity", 9}}, FJsonDoc{{"location_dest_id", World.Output}}, FJsonDoc{{"picking_id", nullptr}}, FJsonDoc{{"date", "2026-01-01 00:00:00"}}})
			{
				CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move", "write", FJsonDoc{{"ids", Ids}, {"values", Values}}), MoveFrozen);
			}
			CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move", "write", FJsonDoc{{"ids", {Cancelled}}, {"values", {{"product_uom_qty", 9}}}}), MoveFrozen);
			for (const FJsonDoc& Values : {FJsonDoc{{"quantity", 9}}, FJsonDoc{{"picked", false}}, FJsonDoc{{"lot_name", "L1"}}, FJsonDoc{{"date", "2026-01-01 00:00:00"}}, FJsonDoc{{"location_dest_id", World.Output}}})
			{
				CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move.line", "write", FJsonDoc{{"ids", {Line}}, {"values", Values}}), LineFrozen);
			}
			// Through the transfer: a move or a line written, or a move taken out of it.
			CHECK(!RefusalOn(World.AsClerk, "stock.picking", "write", FJsonDoc{{"ids", {Receipt}}, {"values", {{"move_ids", {{1, Done, {{"product_uom_qty", 9}}}}}}}}).empty());
			CHECK(!RefusalOn(World.AsClerk, "stock.picking", "write", FJsonDoc{{"ids", {Receipt}}, {"values", {{"move_ids", {{3, Done}}}}}}).empty());
			CHECK(!RefusalOn(World.AsClerk, "stock.picking", "write", FJsonDoc{{"ids", {Receipt}}, {"values", {{"move_line_ids", {{1, Line, {{"quantity", 9}}}}}}}}).empty());
			CHECK(!RefusalOn(World.AsClerk, "stock.move", "unlink", FJsonDoc{{"ids", Ids}}).empty());
			CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move.line", "unlink", FJsonDoc{{"ids", {Line}}}), LineFrozen);
			// A copy would be a draft in the done transfer: refused, as any move given one.
			CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move", "copy", FJsonDoc{{"ids", Ids}}), "A done or cancelled transfer is not given moves or lines");
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({Done});
				CHECK_EQ(StateOf(Move), "done");
				CHECK_EQ(Move.Get("product_uom_qty").AsFloat(), 4.0);
				CHECK_EQ(Move.Related("picking_id").Id(), Receipt);
				CHECK_EQ(Move.Related("move_line_ids").Get("quantity").AsFloat(), 4.0);
				CHECK_EQ(Env["stock.move"].Browse({Cancelled}).Get("product_uom_qty").AsFloat(), 1.0);
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain{{"state", ST_EQ, "done"}}).Ids().size(), size_t(1));
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0));
			});
		});

		Run("stock engine: a done move after a cancelled one stays done, its lines as they were", []
		{
			const FEngineWorld World;
			World.Receive(2, 0, World.Output);
			st_id Before = 0;
			st_id After = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset First = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, 0, 1)});
				const FRecordset Next = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, World.Deliveries, 1)});
				Base::Write(Next, Env.Vals({{"move_orig_ids", FValue::Ids(First)}}));
				First.Call(Stock::ConfirmMoves);
				FEngineWorld::MakeLine(Env, Next, World.Output, 1); // picked by hand, before the move before it
				Next.Call(Stock::FinishMoves, false);
				Before = First.Id();
				After = Next.Id();
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				Env["stock.move"].Browse({Before}).Call(Stock::CancelMoves);
				const FRecordset Next = Env["stock.move"].Browse({After});
				CHECK_EQ(StateOf(Next), "done");
				CHECK_EQ(Next.Get("quantity").AsFloat(), 1.0);
				CHECK(Next.Related("move_orig_ids").IsEmpty()); // it waits for nothing, as Odoo
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Product) == std::make_pair(1.0, 0.0));
			});
		});
	}

	void LineMoveTests()
	{
		Run("stock engine: a line always has a move: given none it finds or makes one in its open transfer, and is refused without a transfer or with a finished one; a finished transfer is given no move or line", []
		{
			const FEngineWorld World;
			World.Receive(4);
			st_id Open = 0;
			st_id Receipt = 0;
			st_id Held = 0;
			st_id Moved = 0;
			AsSystem([&](FEnv& Env)
			{
				Open = World.MakeTransfer(Env, {{World.Product, 1}});
				Env["stock.picking"].Browse({Open}).Related("move_ids").Call(Stock::ConfirmMoves);
				Receipt = Base::Search(Env["stock.picking"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}}).Id();
				Held = Env["stock.picking"].Browse({Open}).Related("move_ids").Related("move_line_ids").Id();
				Moved = Env["stock.picking"].Browse({Open}).Related("move_ids").Id();
				Env.Commit();
			});
			const auto LineValues = [&](const FJsonDoc& Move, const FJsonDoc& Transfer)
			{ return FJsonDoc{{"values", {{"move_id", Move}, {"picking_id", Transfer}, {"company_id", World.Company}, {"product_id", World.Product}, {"uom_id", World.Units}, {"quantity", 1}, {"location_id", World.Shelf}, {"location_dest_id", World.Customers}}}}; };
			// An empty move is none: the line joins the transfer's move of its product.
			CHECK_EQ(On(World.AsClerk, "stock.move.line", "create", LineValues(0, Open)).Status, 200);
			CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move.line", "create", LineValues(nullptr, nullptr)), "A stock line belongs to a move");
			CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move.line", "create", LineValues(nullptr, Receipt)), "A done or cancelled transfer is not given moves or lines");
			CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move.line", "write", FJsonDoc{{"ids", {Held}}, {"values", {{"move_id", nullptr}}}}), "A stock line belongs to a move");
			// Given a done transfer, an open line or move would open it again (a copy of its move: above).
			CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move.line", "write", FJsonDoc{{"ids", {Held}}, {"values", {{"picking_id", Receipt}}}}), "A done or cancelled transfer is not given moves or lines");
			CheckRefusedInWords(RefusalOn(World.AsClerk, "stock.move", "write", FJsonDoc{{"ids", {Moved}}, {"values", {{"picking_id", Receipt}}}}), "A done or cancelled transfer is not given moves or lines");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Receipt})), "done");
				CHECK(Base::Search(Env["stock.move.line"], FDomain{{"move_id", ST_EQ, FValue()}}).IsEmpty());
				const FRecordset Moves = Env["stock.picking"].Browse({Open}).Related("move_ids");
				CHECK_EQ(Moves.Ids().size(), size_t(1));
				CHECK_EQ(Moves.Related("move_line_ids").Ids().size(), size_t(2));
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 2.0));
			});
		});
	}

	// What the open lines at the shelf hold back, as they say.
	double HeldByLines(const FEnv& Env, st_id Place)
	{
		double Held = 0;
		for (const FRecordset&& Line : Base::Search(Env["stock.move.line"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}))
		{
			Held += Line.Get("quantity_held").AsFloat();
		}
		return Held;
	}

	void HoldTests()
	{
		Run("stock engine: no quant holds back more than it has: a line said to hold more holds what is free, and lets go of only that", []
		{
			const FEngineWorld World;
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 10)});
				Out.Call(Stock::ConfirmMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 4.0));
				// Said by hand to hold 10, the line holds the 4 there are.
				Base::Write(Out.Related("move_line_ids"), Env.Vals({{"quantity", FValue(10.0)}}));
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 4.0));
				CHECK_EQ(HeldByLines(Env, World.Shelf), 4.0);
				// Another line by hand holds nothing: nothing is free.
				const FRecordset Other = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 3)});
				Base::Write(Other, Env.Vals({{"picking_id", Out.Get("picking_id")}}));
				const FRecordset Hand = FEngineWorld::MakeLine(Env, Other, World.Shelf, 3);
				CHECK_EQ(Hand.Get("quantity_held").AsFloat(), 0.0);
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 4.0));
				// Lowered to 1, the first line frees 3, and the hand-made one does not take them by itself.
				Base::Write(Out.Related("move_line_ids"), Env.Vals({{"quantity", FValue(1.0)}}));
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 1.0));
				// Written again, the hand-made line holds what is free now.
				Base::Write(Hand, Env.Vals({{"quantity", FValue(3.0)}, {"picked", true}}));
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 4.0));
				CHECK_EQ(HeldByLines(Env, World.Shelf), 4.0);
				// A move said to hold 10 makes a line for what is missing, which holds nothing.
				Base::Write(Out, Env.Vals({{"quantity", FValue(10.0)}}));
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 4.0));
				CHECK_EQ(HeldByLines(Env, World.Shelf), 4.0);
				// Let go of, each lets go of what it held: nothing is held, and nothing below nothing.
				(Out | Other).Call(Stock::UnreserveMoves);
				Base::Unlink(Hand);
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0));
				CHECK_EQ(HeldByLines(Env, World.Shelf), 0.0);
			});
		});
	}

	void AppsStockEngineDoneTestsEach()
	{
		FrozenTests();
		LineMoveTests();
		HoldTests();
	}
} // namespace

extern const FArea AppsStockEngineDoneTests;
constinit const FArea AppsStockEngineDoneTests("stock engine done", {}, AppsStockEngineDoneTestsEach);
