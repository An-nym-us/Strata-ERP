// The stock engine's rules at their edges: another company's stock, units, views, lines given to other moves, holds let go
// of when stock is gone, chains of moves, owners, lots and packages, two who reserve, confirm or validate at once, and the
// steps nobody calls from outside. Who may move what is in StockEngineBarrierTests.cpp.
#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdlib>
#include <exception>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	void OtherCompanyTests()
	{
		Run("stock engine: another company's places are refused when moves are confirmed or done, and its stock is never taken", []
		{
			const FEngineWorld World;
			st_id AwayStock = 0;
			st_id Shared = 0;
			AsSystem([&](FEnv& Env)
			{
				AwayStock = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Away"}, {"code", "AWAY"}, {"company_id", FValue::Ref(World.South)}})).Related("lot_stock_id").Id();
				Base::Create(Env["stock.move"], Env.Vals({{"company_id", FValue::Ref(World.South)}, {"product_id", FValue::Ref(World.Product)}, {"uom_id", FValue::Ref(World.Units)}, {"product_uom_qty", FValue(50.0)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(AwayStock)}, {"date", FValue(Now())}})).Call(Stock::FinishMoves, false);
				Shared = Base::Create(Env["stock.location"], Env.Vals({{"name", "Shared"}, {"usage", "internal"}})).Id(); // of every company
				// As Odoo, a move of the main company from another company's place is made, and refused once confirmed.
				const FRecordset Crossed = Env["stock.move"].Browse({World.MakeMove(Env, AwayStock, World.Customers, World.Deliveries, 1)});
				CHECK_ERROR("no company crossover is allowed", Crossed.Call(Stock::ConfirmMoves));
				CHECK_ERROR("no company crossover is allowed", Crossed.Call(Stock::FinishMoves, false));
				Base::Unlink(Crossed);
				// As Odoo's: a product, a place or a contact may be of a company above the move's; the rest of its own. A contact
				// may be shared by several companies: one of them is enough.
				const FRecordset Branch = Base::Create(Env["res.company"], Env.Vals({{"name", "Branch"}, {"parent_id", FValue::Ref(World.Company)}}));
				const auto ContactOf = [&](const std::vector<st_id>& Companies)
				{ return FValue::Ref(Base::Create(Env["res.partner"], Env.Vals({{"name", "Buyer"}, {"company_ids", FValue::Ids(Companies)}})).Id()); };
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"company_id", FValue::Ref(World.Company)}}));
				const auto BranchMove = [&](st_id Type, FValue Contact)
				{ return Base::Create(Env["stock.move"], Env.Vals({{"company_id", FValue::Ref(Branch.Id())}, {"product_id", FValue::Ref(World.Desk)}, {"uom_id", FValue::Ref(World.Units)}, {"product_uom_qty", FValue(1.0)}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}, {"picking_type_id", Type ? FValue::Ref(Type) : FValue()}, {"restrict_partner_id", Contact}, {"date", FValue(Now())}})); };
				const FRecordset FromAbove = BranchMove(0, ContactOf({World.Company}));
				FromAbove.Call(Stock::ConfirmMoves);
				CHECK(StateOf(FromAbove) != "draft");
				BranchMove(0, ContactOf({World.South, Branch.Id()})).Call(Stock::ConfirmMoves);
				CHECK_ERROR("\"restrict_partner_id\"", BranchMove(0, ContactOf({World.South})).Call(Stock::ConfirmMoves));
				CHECK_ERROR("\"picking_type_id\"", BranchMove(World.Deliveries, FValue()).Call(Stock::ConfirmMoves)); // the main company's type
				const st_id BranchShelf = Base::Create(Env["stock.location"], Env.Vals({{"name", "Branch shelf"}, {"usage", "internal"}, {"company_id", FValue::Ref(Branch.Id())}})).Id();
				CHECK_ERROR("\"location_id\"", Env["stock.move"].Browse({World.MakeMove(Env, BranchShelf, World.Customers, 0, 1)}).Call(Stock::ConfirmMoves)); // a company below
				// A transfer of the main company by the other's operation type, its move by the main one's.
				const st_id AwayType = Base::Search(Env["stock.picking.type"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.South)}}.Limit(1)).Id();
				const st_id Mixed = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(AwayType)}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}, {"company_id", FValue::Ref(World.Company)}})).Id();
				const FRecordset InMixed = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Base::Write(InMixed, Env.Vals({{"picking_id", FValue::Ref(Mixed)}}));
				CHECK_ERROR("\"picking_type_id\"", InMixed.Call(Stock::ConfirmMoves));
				Env.Commit();
			});
			World.Receive(5, 0, Shared);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Quant = Base::Search(Env["stock.quant"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Shared)}});
				CHECK(Quant.Related("company_id").IsEmpty()); // a quant is of its place's company
				Base::Write(Quant, Env.Vals({{"company_id", FValue::Ref(World.South)}}));
				const FRecordset Taking = Env["stock.move"].Browse({World.MakeMove(Env, Shared, World.Customers, 0, 5)});
				Taking.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Taking), "confirmed"); // the stock there is another company's
				CHECK(FEngineWorld::OnShelf(Env, Shared, World.Product) == std::make_pair(5.0, 0.0));
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{ CHECK(FEngineWorld::OnShelf(Env, AwayStock, World.Product) == std::make_pair(50.0, 0.0)); });
		});
	}

	void UnitTests()
	{
		Run("stock engine: a product's unit changes with its moves while they all count in it, else stays; a unit's ratio stays once stock is counted in it", []
		{
			const FEngineWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Dozens = Env.Ref("stock.uom_dozens");
				const FRecordset Units = Env.Ref("stock.uom_units");
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2)});
				Out.Call(Stock::ConfirmMoves);
				// As Odoo: every move of the lamp counts in its unit, so they all go to dozens with their numbers.
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"uom_id", FValue::Ref(Dozens.Id())}}));
				CHECK_EQ(Out.Related("uom_id").Id(), Dozens.Id());
				CHECK_EQ(Out.Related("move_line_ids").Related("uom_id").Id(), Dozens.Id());
				CHECK_EQ(Out.Get("product_qty").AsFloat(), 2.0);
				CHECK(World.OnShelf(Env) == std::make_pair(3.0, 2.0)); // held as before
				Out.Call(Stock::FinishMoves, false);
				CHECK(World.OnShelf(Env) == std::make_pair(1.0, 0.0));
				World.MakeMove(Env, World.Shelf, World.Customers, 0, 1, Dozens.Id(), World.Desk); // in another unit than the desk's
				CHECK_ERROR("As other units of measure (ex : Dozens) than Units have already been used for this product", Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"uom_id", FValue::Ref(Dozens.Id())}})));
				CHECK_ERROR("You cannot change the ratio", Base::Write(Dozens, Env.Vals({{"factor", FValue(10.0)}}))); // moves count in it
				Base::Write(Dozens, Env.Vals({{"factor", FValue(12.0)}}));                                             // as it is: no change
				const FRecordset Pack = Base::Create(Env["uom.uom"], Env.Vals({{"name", "Pack"}, {"category_id", FValue::Ref(Units.Related("category_id").Id())}, {"factor", FValue(6.0)}}));
				const FRecordset Cancelled = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 1, Pack.Id(), World.Desk)});
				Cancelled.Call(Stock::CancelMoves);
				Base::Write(Pack, Env.Vals({{"factor", FValue(8.0)}})); // a cancelled move does not count
				CHECK_EQ(Pack.Get("factor").AsFloat(), 8.0);
				// A move counted in units of a product counted in packs counts in packs too: its demand in packs would change.
				const st_id Boxed = Base::Create(Env["product.product"], Env.Vals({{"name", "Boxed"}, {"uom_id", FValue::Ref(Pack.Id())}})).Id();
				Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 1, Units.Id(), Boxed)}).Call(Stock::ConfirmMoves);
				CHECK_ERROR("You cannot change the ratio", Base::Write(Pack, Env.Vals({{"factor", FValue(9.0)}})));
				// As Odoo, a done move's unit stays, but for the product's own change (above).
				CHECK_ERROR("You cannot change the UoM for a stock move that has been set to 'Done'", Base::Write(Out, Env.Vals({{"uom_id", FValue::Ref(Units.Id())}})));
			});
		});

		Run("stock engine: a unit's ratio stays while a line alone counts in it, or a quant alone holds back of a product counted in it", []
		{
			const FEngineWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				const FValue Category = FValue::Ref(Env.Ref("stock.uom_units").Related("category_id").Id());
				const auto UnitOf = [&](std::string_view Name, double Factor)
				{ return Base::Create(Env["uom.uom"], Env.Vals({{"name", Name}, {"category_id", Category}, {"factor", FValue(Factor)}})); };
				// A line in boxes of a move in units.
				const FRecordset Box = UnitOf("Box", 4.0);
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2)});
				Base::Write(FEngineWorld::MakeLine(Env, Out, World.Shelf, 0.25), Env.Vals({{"uom_id", FValue::Ref(Box.Id())}}));
				CHECK_ERROR("You cannot change the ratio", Base::Write(Box, Env.Vals({{"factor", FValue(5.0)}})));
				// A product in crates, none of it moved or on hand, but a quant of it holding one back (written by hand).
				const FRecordset Crate = UnitOf("Crate", 6.0);
				const st_id Crated = Base::Create(Env["product.product"], Env.Vals({{"name", "Crated"}, {"uom_id", FValue::Ref(Crate.Id())}})).Id();
				Base::Create(Env["stock.quant"], Env.Vals({{"product_id", FValue::Ref(Crated)}, {"location_id", FValue::Ref(World.Shelf)}, {"company_id", FValue::Ref(World.Company)}, {"quantity", FValue(0.0)}, {"reserved_quantity", FValue(1.0)}}));
				CHECK_ERROR("You cannot change the ratio", Base::Write(Crate, Env.Vals({{"factor", FValue(7.0)}})));
			});
		});

		Run("stock engine: what is done in a unit that does not divide it goes on in the product's unit, and no rest of nothing is left", []
		{
			const FEngineWorld World;
			World.Receive(13);
			st_id Dozens = 0;
			st_id Units = 0;
			AsSystem([&](FEnv& Env)
			{
				Dozens = Env.Ref("stock.uom_dozens").Id();
				Units = Env.Ref("stock.uom_units").Id();
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2, Dozens)});
				Out.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Out), "partially_available");
				Out.Related("picking_id").Call(Stock::ValidateTransfer);
				CHECK_EQ(Out.Related("uom_id").Id(), Units); // 13 is no number of whole dozens
				CHECK_EQ(Out.Get("product_uom_qty").AsFloat(), 13.0);
				const FRecordset Rest = Base::Search(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Product)}});
				CHECK_EQ(Rest.Related("uom_id").Id(), Units);
				CHECK_EQ(Rest.Get("product_uom_qty").AsFloat(), 11.0);
				CHECK_EQ(Rest.Get("product_qty").AsFloat(), 11.0);
				Env.Commit();
			});
			World.Receive(24);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Whole = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 1, Dozens)});
				Whole.Call(Stock::ConfirmMoves);
				Base::Write(Whole.Related("move_line_ids"), Env.Vals({{"quantity", FValue(11.99999)}})); // less than a step of units short
				Whole.Call(Stock::FinishMoves, false);
				CHECK_EQ(Whole.Related("uom_id").Id(), Dozens);                                                       // what was done is a whole dozen, and nothing is left
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain{{"state", ST_NE, "done"}}).Ids().size(), size_t(1)); // the rest of before
			});
		});

		Run("stock engine: a move or a line filled in before its unit is chosen works its quantity out without one", []
		{
			const FEngineWorld World;
			CHECK_EQ(On(World.AsClerk, "stock.move", "onchange", FJsonDoc{{"values", {{"product_id", World.Product}, {"product_uom_qty", 3}}}, {"field", "product_uom_qty"}}).Status, 200);
			CHECK_EQ(On(World.AsClerk, "stock.move.line", "onchange", FJsonDoc{{"values", {{"product_id", World.Product}, {"quantity", 2}}}, {"field", "quantity"}}).Status, 200);
		});
	}

	void PlaceTests()
	{
		Run("stock engine: a move from a view takes from the places under it, one into a view puts under it, as Odoo's; stock into a view itself is refused when done, a line of nothing there is not; a count gives without end, and a transit place keeps stock", []
		{
			const FEngineWorld World;
			World.Receive(2);
			AsSystem([&](FEnv& Env)
			{
				const st_id View = Env["stock.warehouse"].Browse({World.Warehouse}).Related("view_location_id").Id();
				const FRecordset FromView = Env["stock.move"].Browse({World.MakeMove(Env, View, World.Customers, 0, 1)});
				FromView.Call(Stock::ConfirmMoves);
				CHECK_EQ(FromView.Related("move_line_ids").Related("location_id").Id(), World.Shelf);
				Base::Write(FromView.Related("move_line_ids"), Env.Vals({{"location_dest_id", FValue::Ref(View)}})); // only the screens hide views
				CHECK_ERROR("You cannot take products from or deliver products to a location of type \"view\" (HUB)", FromView.Call(Stock::FinishMoves, false));
				// Odoo's putaway sends what goes into a view to the first place under it that keeps stock, by name.
				const FRecordset IntoView = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, View, 0, 1)});
				IntoView.Call(Stock::ConfirmMoves);
				CHECK_EQ(IntoView.Related("move_line_ids").Related("location_dest_id").Id(), World.Output);
				IntoView.Call(Stock::FinishMoves, false);
				CHECK(World.OnShelf(Env) == std::make_pair(1.0, 1.0));
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Product) == std::make_pair(1.0, 0.0));
				// A line of nothing at the view, left out when the other is done, moves nothing there.
				Base::Write(FromView.Related("move_line_ids"), Env.Vals({{"location_dest_id", FValue::Ref(World.Customers)}, {"picked", true}}));
				FEngineWorld::MakeLine(Env, FromView, View, 0);
				FromView.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(FromView), "done");
				CHECK(World.OnShelf(Env) == std::make_pair(0.0, 0.0));
				const st_id Count = Env.Ref("stock.stock_location_inventory").Id();
				const st_id Transit = Env.Ref("stock.stock_location_inter_company").Id();
				Env["stock.move"].Browse({World.MakeMove(Env, Count, Transit, 0, 4)}).Call(Stock::FinishMoves, false);
				CHECK(FEngineWorld::OnShelf(Env, Transit, World.Product) == std::make_pair(4.0, 0.0));
				CHECK(Base::Search(Env["stock.quant"], FDomain{{"location_id", ST_EQ, FValue::Ref(Count)}}).IsEmpty());
			});
		});
	}

	void LineTests()
	{
		Run("stock engine: a line given to another move takes its hold along, by its own write or its move's list; to or from a finished move it is refused", []
		{
			const FEngineWorld World;
			World.Receive(5);
			AsSystem([&](FEnv& Env)
			{
				World.ReserveDeliveriesByHand(Env);
				const FRecordset First = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2)});
				const FRecordset Second = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 3)});
				(First | Second).Call(Stock::ConfirmMoves);
				First.Call(Stock::ReserveMoves);
				const FRecordset Line = First.Related("move_line_ids");
				const st_id LineId = Line.Id();
				Base::Write(Line, Env.Vals({{"move_id", FValue::Ref(Second.Id())}}));
				CHECK_EQ(StateOf(First), "confirmed");
				CHECK_EQ(StateOf(Second), "partially_available");
				CHECK_EQ(Second.Get("quantity").AsFloat(), 2.0);
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 2.0));
				Base::Write(First, Env.Vals({{"move_line_ids", FValue::Ids(&LineId, 1, ST_IDS_ADD)}})); // back, through the move's list
				CHECK_EQ(StateOf(First), "assigned");
				CHECK_EQ(StateOf(Second), "confirmed");
				const FRecordset Done = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 1)});
				Done.Call(Stock::FinishMoves, false);
				CHECK_ERROR("The lines of a done or cancelled move are not changed", Base::Write(Line, Env.Vals({{"move_id", FValue::Ref(Done.Id())}})));
				CHECK_ERROR("A done or cancelled move is not changed", Base::Write(Done, Env.Vals({{"move_line_ids", FValue::Ids(&LineId, 1, ST_IDS_ADD)}})));
				CHECK_ERROR("The lines of a done or cancelled move are not changed", Base::Write(Done.Related("move_line_ids"), Env.Vals({{"move_id", FValue::Ref(Second.Id())}})));
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 2.0));
				// A draft holding all it asks by a line made by hand is ready once confirmed, though it reserves only when asked.
				const FRecordset Draft = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				FEngineWorld::MakeLine(Env, Draft, World.Shelf, 1);
				Draft.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Draft), "assigned");
			});
		});

		Run("stock engine: no line moves less than nothing; stock gone takes others' holds with it, its own transfer's first, then the latest planned; more done than asked keeps the demand", []
		{
			const FEngineWorld World;
			World.Receive(6);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Taking = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 3)});
				const FRecordset Sibling = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				const FRecordset Outside = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2)}); // the newest
				for (const FRecordset& Move : {Taking, Sibling, Outside})
				{
					Move.Call(Stock::ConfirmMoves);
				}
				CHECK_EQ(Taking.Related("picking_id").Id(), Sibling.Related("picking_id").Id());
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 6.0));
				CHECK_ERROR("You can not enter negative quantities", FEngineWorld::MakeLine(Env, Taking, World.Shelf, -1));
				Base::Write(Taking.Related("move_line_ids"), Env.Vals({{"quantity", FValue(5.0)}})); // two more than asked, held by the others
				Taking.Call(Stock::FinishMoves, false);
				CHECK_EQ(Taking.Get("product_uom_qty").AsFloat(), 3.0); // as Odoo from 17 on
				CHECK_EQ(Taking.Get("quantity").AsFloat(), 5.0);
				CHECK(World.OnShelf(Env) == std::make_pair(1.0, 1.0));
				CHECK_EQ(StateOf(Sibling), "confirmed"); // of the transfer done: let go of first
				CHECK_EQ(StateOf(Outside), "partially_available");
				CHECK_EQ(Outside.Get("quantity").AsFloat(), 1.0);
			});
		});

		Run("stock engine: a line said by hand where nothing is free holds nothing back, nor takes what is brought there later", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Bin = World.MakePlace(Env, "Bin");
				const FRecordset Hand = Env["stock.move"].Browse({World.MakeMove(Env, Bin, World.Customers, 0, 2)});
				FEngineWorld::MakeLine(Env, Hand, Bin, 2); // held by hand where there is nothing yet
				Hand.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Hand), "assigned");
				Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, Bin, 0, 1)}).Call(Stock::FinishMoves, false);
				CHECK(FEngineWorld::OnShelf(Env, Bin, World.Product) == std::make_pair(1.0, 0.0));
				CHECK_EQ(StateOf(Hand), "assigned"); // it says what it will move, as Odoo's
			});
		});

		Run("stock engine: what is left after a partial pick is reserved by its operation type alone; a line of nothing is not done", []
		{
			const FEngineWorld World;
			World.Receive(5);
			World.Receive(2, World.Desk);
			AsSystem([&](FEnv& Env)
			{
				World.ReserveDeliveriesByHand(Env);
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 5)});
				Out.Call(Stock::ConfirmMoves);
				Out.Call(Stock::ReserveMoves);
				Base::Write(Out.Related("move_line_ids"), Env.Vals({{"quantity", FValue(2.0)}, {"picked", true}}));
				Out.Related("picking_id").Call(Stock::ValidateTransfer);
				const FRecordset Rest = Base::Search(Env["stock.move"], FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "done"}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Product)}});
				CHECK_EQ(StateOf(Rest), "confirmed"); // deliveries reserve only when asked
				CHECK(World.OnShelf(Env) == std::make_pair(3.0, 0.0));
				const FRecordset Desk = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2, 0, World.Desk)});
				Desk.Call(Stock::ConfirmMoves);
				FEngineWorld::MakeLine(Env, Desk, World.MakePlace(Env, "Bin"), 0);
				Desk.Call(Stock::FinishMoves, false);
				CHECK_EQ(Desk.Related("move_line_ids").Ids().size(), size_t(1)); // the line of nothing went
			});
		});
	}

	void ChainTests()
	{
		Run("stock engine: a move after another takes only what that one brought, part by part, never other stock", []
		{
			const FEngineWorld World;
			World.Receive(3);
			World.Receive(1, 0, World.Output); // another order's, at the output already
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Pick = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, 0, 2)});
				const FRecordset Ship = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, 0, 2)});
				Base::Write(Ship, Env.Vals({{"move_orig_ids", FValue::Ids(std::vector<st_id>{Pick.Id()})}}));
				(Pick | Ship).Call(Stock::ConfirmMoves);
				Ship.Call(Stock::ReserveMoves);
				CHECK_EQ(StateOf(Ship), "waiting");
				Base::Write(Pick.Related("move_line_ids"), Env.Vals({{"quantity", FValue(1.0)}, {"picked", true}}));
				Pick.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Ship), "partially_available"); // what arrived of it
				CHECK_EQ(Ship.Get("quantity").AsFloat(), 1.0);
				const FRecordset Other = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, 0, 2)});
				Other.Call(Stock::ConfirmMoves);
				CHECK_EQ(Other.Get("quantity").AsFloat(), 1.0); // the unit that was there, not the one brought for the ship
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Product) == std::make_pair(2.0, 2.0));
				Base::Search(Env["stock.move"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Shelf)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}}).Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Ship), "assigned");
			});
		});

		Run("stock engine: what a move brought is shared among those after it as Odoo counts them: those done, ready or partly ready; a draft's lines are not", []
		{
			const FEngineWorld World;
			World.Receive(2);
			World.Receive(2, 0, World.Output); // another order's, at the output already
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Pick = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, 0, 2)});
				const FRecordset Ship = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, 0, 2)});
				const FRecordset Draft = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, 0, 1)});
				Base::Write(Ship | Draft, Env.Vals({{"move_orig_ids", FValue::Ids(std::vector<st_id>{Pick.Id()})}}));
				FEngineWorld::MakeLine(Env, Draft, World.Output, 1); // a draft after the same move, holding one by hand
				(Pick | Ship).Call(Stock::ConfirmMoves);
				Pick.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Ship), "assigned"); // both that were brought
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Product) == std::make_pair(4.0, 3.0));
			});
		});

		Run("stock engine: what was brought for one move is shared with every move after the same ones, as Odoo counts it: what the moves before its siblings brought too", []
		{
			const FEngineWorld World;
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				// Two picks; the first ship comes after the first, the second (a draft) after both.
				const FRecordset First = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, 0, 2)});
				const FRecordset Second = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Output, 0, 2)});
				const FRecordset Ship = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, 0, 2)});
				const FRecordset Draft = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, 0, 2)});
				Base::Write(Ship, Env.Vals({{"move_orig_ids", FValue::Ids(std::vector<st_id>{First.Id()})}}));
				Base::Write(Draft, Env.Vals({{"move_orig_ids", FValue::Ids(std::vector<st_id>{First.Id(), Second.Id()})}}));
				(First | Second | Ship).Call(Stock::ConfirmMoves);
				Second.Call(Stock::FinishMoves, false);
				Ship.Call(Stock::ReserveMoves);
				CHECK_EQ(StateOf(Ship), "assigned"); // what the second pick brought
				CHECK(FEngineWorld::OnShelf(Env, World.Output, World.Product) == std::make_pair(2.0, 2.0));
			});
		});

		Run("stock engine: a cancel goes on as Odoo's: to the moves after that start where it ends, once every other before them is cancelled; without, it lets them go once every other is done or cancelled", []
		{
			const FEngineWorld World;
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				const st_id Bin = World.MakePlace(Env, "Bin");
				const auto Move = [&](st_id From, st_id To)
				{ return Env["stock.move"].Browse({World.MakeMove(Env, From, To, 0, 1)}); };
				const auto After = [&](const FRecordset& Next, const FRecordset& Before)
				{ Base::Write(Next, Env.Vals({{"move_orig_ids", FValue::Ids(Before)}})); };
				// Propagated: one after it in the chain, one beside it (it starts elsewhere).
				const FRecordset Propagates = Move(World.Shelf, World.Output);
				const FRecordset InChain = Move(World.Output, World.Customers);
				const FRecordset Aside = Move(Bin, World.Customers);
				Base::Write(Propagates, Env.Vals({{"propagate_cancel", true}}));
				After(InChain | Aside, Propagates);
				// Not propagated: two before one.
				const FRecordset One = Move(World.Shelf, World.Output);
				const FRecordset Other = Move(World.Shelf, World.Output);
				const FRecordset Both = Move(World.Output, World.Customers);
				After(Both, One | Other);
				(Propagates | InChain | Aside | One | Other | Both).Call(Stock::ConfirmMoves);
				Propagates.Call(Stock::CancelMoves);
				CHECK_EQ(StateOf(InChain), "cancel");
				CHECK_EQ(StateOf(Aside), "confirmed"); // waits for it no more
				CHECK(Aside.Related("move_orig_ids").IsEmpty());
				CHECK(InChain.Related("move_orig_ids").IsEmpty()); // a cancelled move waits for nothing
				One.Call(Stock::CancelMoves);
				CHECK_EQ(Both.Related("move_orig_ids").Ids().size(), size_t(2)); // the other is still to come
				CHECK_EQ(StateOf(Both), "waiting");
				Other.Call(Stock::CancelMoves);
				CHECK_EQ(StateOf(Both), "confirmed");
			});
		});

		Run("stock engine: a copy of a done move or transfer is a draft holding nothing, outside any chain, as Odoo's, and may be cancelled", []
		{
			const FEngineWorld World;
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Before = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 1)});
				const FRecordset Next = Env["stock.move"].Browse({World.MakeMove(Env, World.Customers, World.Shelf, 0, 1)});
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}})});
				const FRecordset Out = Transfer.Related("move_ids");
				Base::Write(Out, Env.Vals({{"move_orig_ids", FValue::Ids(Before)}, {"move_dest_ids", FValue::Ids(Next)}, {"price_unit", FValue(5.0)}, {"date_deadline", FValue(Now())}, {"origin_returned_move_id", FValue::Ref(Before.Id())}}));
				Before.Call(Stock::FinishMoves, false);
				Transfer.Call(Stock::ReserveTransfer);
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Out), "done");
				const FRecordset Copied = Base::Copy(Out, Env.Vals({{"picking_id", FValue()}})); // the transfer is copied below
				CHECK_EQ(StateOf(Copied), "draft");
				CHECK_EQ(Copied.Get("quantity").AsFloat(), 0.0);
				CHECK(!Copied.Get("picked").AsBool());
				CHECK((Copied.Related("move_orig_ids") | Copied.Related("move_dest_ids") | Copied.Related("origin_returned_move_id")).IsEmpty());
				CHECK_EQ(Copied.Get("price_unit").AsFloat(), 0.0);
				CHECK(Copied.Get("date_deadline").IsNull());
				Copied.Call(Stock::CancelMoves);
				CHECK_EQ(StateOf(Copied), "cancel");
				const FRecordset Again = Base::Copy(Transfer, Env.Vals({}));
				CHECK_EQ(StateOf(Again.Related("move_ids")), "draft");
				Again.Related("move_ids").Call(Stock::ConfirmMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 1.0)); // its move holds what it asks for again
			});
		});

		Run("stock engine: a move asked for less than it holds lets go of all it holds, a receipt holds again at once; one given moves before it waits for them, as Odoo's", []
		{
			const FEngineWorld World;
			World.Receive(5);
			AsSystem([&](FEnv& Env)
			{
				const auto Move = [&](st_id From, st_id To, st_id Type, double Quantity, st_id Item)
				{ return Env["stock.move"].Browse({World.MakeMove(Env, From, To, Type, Quantity, 0, Item)}); };
				const auto Ask = [&](const FRecordset& Asked, double Quantity)
				{ Base::Write(Asked, Env.Vals({{"product_uom_qty", FValue(Quantity)}})); };
				const FRecordset Out = Move(World.Shelf, World.Customers, 0, 5, World.Product);
				Out.Call(Stock::ConfirmMoves);
				Ask(Out, 2);
				CHECK_EQ(StateOf(Out), "confirmed");
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 0.0));
				Out.Call(Stock::ReserveMoves);
				Ask(Out, 3); // asked for more: it keeps what it holds
				CHECK_EQ(StateOf(Out), "partially_available");
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 2.0));
				const FRecordset In = Move(World.Vendors, World.Shelf, World.Receipts, 4, World.Product);
				In.Call(Stock::ConfirmMoves);
				In.Call(Stock::ReserveMoves);
				Ask(In, 1);
				CHECK_EQ(StateOf(In), "assigned");
				CHECK_EQ(In.Get("quantity").AsFloat(), 1.0);
				const FRecordset Later = Move(World.Shelf, World.Customers, 0, 1, World.Desk);
				Later.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Later), "confirmed"); // there is no desk
				Base::Write(Later, Env.Vals({{"move_orig_ids", FValue::Ids(In)}}));
				CHECK_EQ(StateOf(Later), "waiting");
			});
		});

		Run("stock engine: steps that would archive a place holding stock are refused, as Odoo's; a place archived takes those under it along", []
		{
			const FEngineWorld World;
			st_id Input = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Warehouse = Env["stock.warehouse"].Browse({World.Warehouse});
				Base::Write(Warehouse, Env.Vals({{"reception_steps", "two_steps"}}));
				Input = Warehouse.Related("wh_input_stock_loc_id").Id();
				Env.Commit();
			});
			World.Receive(1, 0, Input);
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("still contain products", Base::Write(Env["stock.warehouse"].Browse({World.Warehouse}), Env.Vals({{"reception_steps", "one_step"}}))); });
			AsSystem([&](FEnv& Env)
			{
				CHECK(Env["stock.location"].Browse({Input}).Get("active").AsBool());
				const st_id Row = World.MakePlace(Env, "Row");
				const st_id Bin = Base::Create(Env["stock.location"], Env.Vals({{"name", "Bin"}, {"usage", "internal"}, {"location_id", FValue::Ref(Row)}})).Id();
				Base::Write(Env["stock.location"].Browse({Row}), Env.Vals({{"active", false}}));
				CHECK(!Env["stock.location"].Browse({Bin}).Get("active").AsBool());
				Base::Write(Env["stock.location"].Browse({Row}), Env.Vals({{"active", true}}));
				CHECK(Env["stock.location"].Browse({Bin}).Get("active").AsBool());
			});
		});

		Run("stock engine: a move given another unit, quantity, place or transfer from outside follows as Odoo's; a line given a transfer and no move joins one of its product or makes one", []
		{
			const FEngineWorld World;
			World.Receive(12);
			World.Receive(1, World.Desk);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 12)});
				Move.Call(Stock::ConfirmMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(12.0, 12.0));
				// Twelve dozens asked, the twelve units held are one of them: what is held stays, the state follows.
				Base::Write(Move, Env.Vals({{"uom_id", FValue::Ref(Env.Ref("stock.uom_dozens").Id())}}));
				CHECK(std::abs(Move.Get("quantity").AsFloat() - 1.0) < 1e-6);
				CHECK_EQ(StateOf(Move), "partially_available");
				Base::Write(Move, Env.Vals({{"quantity", FValue(0.5)}}));
				CHECK(World.OnShelf(Env) == std::make_pair(12.0, 6.0));
				Base::Write(Move, Env.Vals({{"quantity", FValue(1.0)}}));
				CHECK(World.OnShelf(Env) == std::make_pair(12.0, 12.0));
				const FRecordset Transfer = Move.Related("picking_id");
				const FRecordset Lines = Env["stock.move.line"];
				const auto LineOf = [&](st_id Item)
				{ return Base::Create(Lines, Env.Vals({{"picking_id", FValue::Ref(Transfer.Id())}, {"company_id", FValue::Ref(World.Company)}, {"product_id", FValue::Ref(Item)}, {"uom_id", FValue::Ref(World.Units)}, {"quantity", FValue(1.0)}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}})); };
				CHECK_EQ(LineOf(World.Product).Related("move_id").Id(), Move.Id());
				const FRecordset Made = LineOf(World.Desk).Related("move_id");
				CHECK(Made.Id() != Move.Id() && Made.Related("picking_id").Id() == Transfer.Id());
				CHECK_EQ(Made.Get("product_uom_qty").AsFloat(), 0.0);
				// Moved to another transfer, its lines go with it; taken from elsewhere, those from the shelf let go.
				const st_id Other = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}})).Id();
				Base::Write(Move, Env.Vals({{"picking_id", FValue::Ref(Other)}}));
				CHECK(Move.Related("move_line_ids").Mapped("picking_id").Ids() == std::vector<st_id>{Other});
				Base::Write(Move, Env.Vals({{"location_id", FValue::Ref(World.Output)}}));
				CHECK(Move.Related("move_line_ids").IsEmpty());
				CHECK_EQ(StateOf(Move), "confirmed");
				CHECK(World.OnShelf(Env) == std::make_pair(12.0, 0.0));
			});
		});

		Run("stock engine: a move after one that delivered elsewhere no longer waits for it and reserves as any move, as Odoo's; one from above that place finds nothing kept there", []
		{
			const FEngineWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				const st_id Partners = Env.Ref("stock.stock_location_locations_partner").Id();
				const FRecordset Bought = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Customers, 0, 2)}); // sent on at once
				const FRecordset Elsewhere = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2)});
				const FRecordset Above = Env["stock.move"].Browse({World.MakeMove(Env, Partners, World.Shelf, 0, 1)});
				Base::Write(Elsewhere | Above, Env.Vals({{"procure_method", "make_to_order"}, {"move_orig_ids", FValue::Ids(std::vector<st_id>{Bought.Id()})}}));
				(Bought | Elsewhere | Above).Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Elsewhere), "waiting");
				Bought.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Bought), "done");
				CHECK(Elsewhere.Related("move_orig_ids").IsEmpty());
				CHECK_EQ(std::string(Elsewhere.Get("procure_method").AsStr()), "make_to_stock");
				CHECK_EQ(StateOf(Elsewhere), "confirmed"); // reserved when asked, as any move
				CHECK(World.OnShelf(Env) == std::make_pair(3.0, 0.0));
				Elsewhere.Call(Stock::ReserveMoves);
				CHECK_EQ(StateOf(Elsewhere), "assigned");
				CHECK_EQ(Above.Related("move_orig_ids").Id(), Bought.Id());
				CHECK_EQ(StateOf(Above), "confirmed");
			});
		});
	}

	void KindTests()
	{
		Run("stock engine: a transfer's owner owns what comes in, and a move takes the stock of the owner it asks for alone", []
		{
			const FEngineWorld World;
			World.Receive(2);
			AsSystem([&](FEnv& Env)
			{
				const st_id Owner = Base::Create(Env["res.partner"], Env.Vals({{"name", "Consigner"}})).Id();
				const FRecordset In = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(World.Shelf)}, {"owner_id", FValue::Ref(Owner)}}));
				Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 4)}), Env.Vals({{"picking_id", FValue::Ref(In.Id())}}));
				In.Call(Stock::ReserveTransfer);
				In.Call(Stock::ValidateTransfer);
				const auto OwnedBy = [&](st_id Whose)
				{ return Base::Search(Env["stock.quant"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Shelf)}, {.Field = "owner_id", .OperatorCode = ST_EQ, .Value = Whose ? FValue::Ref(Whose) : FValue()}}); };
				CHECK_EQ(OwnedBy(Owner).Get("quantity").AsFloat(), 4.0);
				const FRecordset Theirs = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 3)});
				Base::Write(Theirs, Env.Vals({{"restrict_partner_id", FValue::Ref(Owner)}}));
				Theirs.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Theirs), "assigned");
				const FRecordset Own = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 3)});
				Own.Call(Stock::ConfirmMoves);
				CHECK_EQ(Own.Get("quantity").AsFloat(), 2.0); // the company's own alone
				CHECK_EQ(OwnedBy(Owner).Get("reserved_quantity").AsFloat(), 3.0);
				CHECK_EQ(OwnedBy(0).Get("reserved_quantity").AsFloat(), 2.0);
			});
		});

		Run("stock engine: the oldest stock goes first across lots, and a package's stock is taken with its package", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto ReceiveInto = [&](std::string_view Field, st_id Into, double Quantity)
				{
					const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, Quantity)});
					In.Call(Stock::ConfirmMoves);
					Base::Write(In.Related("move_line_ids"), Env.Vals({{Field, FValue::Ref(Into)}}));
					In.Call(Stock::FinishMoves, false);
					return Base::Search(Env["stock.quant"], FDomain{{.Field = Field == "lot_id" ? "lot_id" : "package_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Into)}});
				};
				const auto Lot = [&](std::string_view Name)
				{ return Base::Create(Env["stock.lot"], Env.Vals({{"name", Name}, {"product_id", FValue::Ref(World.Product)}, {"company_id", FValue::Ref(World.Company)}})).Id(); };
				const st_id First = Lot("A");
				const st_id Second = Lot("B");
				const FRecordset FirstQuant = ReceiveInto("lot_id", First, 1);
				ReceiveInto("lot_id", Second, 1);
				Base::Write(FirstQuant, Env.Vals({{"in_date", FValue(Now().AddDays(1))}})); // A came in after B
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 1)});
				Out.Call(Stock::ConfirmMoves);
				CHECK_EQ(Out.Related("move_line_ids").Related("lot_id").Id(), Second);
				const st_id Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "Box"}, {"company_id", FValue::Ref(World.Company)}})).Id();
				ReceiveInto("result_package_id", Box, 3);
				const FRecordset Boxed = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 4)});
				Boxed.Call(Stock::ConfirmMoves);
				const auto TakenOf = [&](std::string_view Field, st_id From)
				{ return Boxed.Related("move_line_ids").Filtered([&](const FRecordset& Line)
				  { return Line.Related(Field).Id() == From; })
					  .Get("quantity")
					  .AsFloat(); };
				CHECK_EQ(TakenOf("package_id", Box), 3.0); // the box's three, older than A, then A
				CHECK_EQ(TakenOf("lot_id", First), 1.0);
				CHECK_EQ(StateOf(Boxed), "assigned");
			});
		});

		Run("stock engine: a move asked for nothing is cancelled when its transfer is done, and less than nothing is refused; a cancel lets a part held go", []
		{
			const FEngineWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}, {World.Desk, 0}})});
				Transfer.Call(Stock::ReserveTransfer);
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Transfer), "done");
				CHECK_EQ(Base::Search(Env["stock.move"], FDomain{{"picking_id", ST_EQ, FValue::Ref(Transfer.Id())}, {"state", ST_EQ, "cancel"}}).Related("product_id").Id(), World.Desk);
				CHECK(Base::Search(Env["stock.picking"], FDomain{{"backorder_id", ST_EQ, FValue::Ref(Transfer.Id())}}).IsEmpty());
				const FRecordset Short = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 5)});
				Short.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Short), "partially_available");
				Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, 0, 1)}).Call(Stock::FinishMoves, false);
				Short.Call(Stock::ReserveMoves); // a move holding part takes more as it comes
				CHECK_EQ(Short.Get("quantity").AsFloat(), 3.0);
				Short.Call(Stock::CancelMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(3.0, 0.0));
				// Last: on PostgreSQL the refusal ends the transaction, as in Odoo.
				CHECK_ERROR("A move cannot ask for less than nothing", World.MakeMove(Env, World.Shelf, World.Customers, 0, -1));
			});
		});
	}

	void AtOnceTests()
	{
		Run("stock engine: of two who reserve from one quant at once, both hold what they asked once the first is done", []
		{
			const FEngineWorld World;
			World.Receive(100);
			World.Receive(2, World.Desk);
			std::vector<st_id> Moves;
			AsSystem([&](FEnv& Env)
			{
				for (const st_id Item : {World.Product, World.Product, World.Desk, World.Desk})
				{
					Moves.push_back(World.MakeMove(Env, World.Shelf, World.Customers, 0, 1, 0, Item));
				}
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::ConfirmMoves, Moves.at(0)), StepOn(Stock::ConfirmMoves, Moves.at(1))), "");
			CHECK_EQ(AtOnce(StepOn(Stock::ConfirmMoves, Moves.at(2)), StepOn(Stock::ConfirmMoves, Moves.at(3))), ""); // two on hand, two of one
			AsSystem([&](FEnv& Env)
			{
				for (const st_id Move : Moves)
				{
					CHECK_EQ(StateOf(Env["stock.move"].Browse({Move})), "assigned");
				}
				CHECK(World.OnShelf(Env) == std::make_pair(100.0, 2.0));
			});
		});

		Run("stock engine: of two who reserve at once, the second takes another quant without waiting for the first", []
		{
			const FEngineWorld World;
			st_id Bin = 0;
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				Bin = World.MakePlace(Env, "Bin");
				Env.Commit();
			});
			World.Receive(1);
			World.Receive(1, 0, Bin);
			AsSystem([&](FEnv& Env)
			{
				First = World.MakeMove(Env, World.Shelf, World.Customers, 0, 1);
				Second = World.MakeMove(Env, World.Shelf, World.Customers, 0, 1);
				Env.Commit();
			});
			CHECK_EQ(AtOnce(StepOn(Stock::ConfirmMoves, First), StepOn(Stock::ConfirmMoves, Second), false), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env["stock.move"].Browse({First}).Related("move_line_ids").Related("location_id").Id(), World.Shelf);
				CHECK_EQ(Env["stock.move"].Browse({Second}).Related("move_line_ids").Related("location_id").Id(), Bin); // a place under the shelf
			});
		});

		Run("stock engine: a move confirmed while its transfer is validated or cancelled goes to a new transfer", []
		{
			const FEngineWorld World;
			World.Receive(5);
			st_id Open = 0;
			st_id Late = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset First = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				First.Call(Stock::ConfirmMoves);
				Open = First.Related("picking_id").Id();
				Late = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1); // of the same kind
				Env.Commit();
			});
			CHECK_EQ(AtOnce(ValidateThem({Open}), StepOn(Stock::ConfirmMoves, Late)), "");
			std::vector<st_id> Cancelling;
			st_id Next = 0;
			st_id Later = 0;
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Open})), "done");
				const FRecordset Moved = Env["stock.move"].Browse({Late}).Related("picking_id");
				CHECK(Moved.Id() != Open);
				CHECK_EQ(StateOf(Moved), "assigned");
				Next = Moved.Id();
				Cancelling = Moved.Related("move_ids").Ids();
				Later = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1);
				Env.Commit();
			});
			const auto CancelAll = [&](FEnv& Env)
			{ Env["stock.move"].Browse(Cancelling).Call(Stock::CancelMoves); };
			CHECK_EQ(AtOnce(CancelAll, StepOn(Stock::ConfirmMoves, Later)), "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Next})), "cancel");
				const FRecordset Into = Env["stock.move"].Browse({Later}).Related("picking_id");
				CHECK(Into.Id() != Next && Into.Id() != Open);
				CHECK_EQ(StateOf(Into), "assigned");
			});
		});

		Run("stock engine: a place or a category made below one that is renamed at the same moment is called by the new name (882)", []
		{
			const FEngineWorld World;
			for (const auto& [Model, Parent, Whole] : std::vector<std::tuple<const char*, const char*, const char*>>{{"stock.location", "location_id", "/"}, {"product.category", "parent_id", " / "}})
			{
				st_id Top = 0;
				st_id Middle = 0;
				AsSystem([&](FEnv& Env)
				{
					Top = Base::Create(Env[Model], Env.Vals({{"name", "Top"}})).Id();
					Middle = Base::Create(Env[Model], Env.Vals({{"name", "Middle"}, {Parent, FValue::Ref(Top)}})).Id();
					Env.Commit();
				});
				const auto Renames = [&](const char* Name)
				{ return [&, Name](FEnv& Env)
				  { Base::Write(Env[Model].Browse({Top}), Env.Vals({{"name", Name}})); }; };
				const auto Makes = [&](const char* Name)
				{ return [&, Name](FEnv& Env)
				  {
					  CHECK(!Env[Model].Browse({Middle}).Get("complete_name").IsNull()); // read before, as a screen does
					  Base::Create(Env[Model], Env.Vals({{"name", Name}, {Parent, FValue::Ref(Middle)}}));
				  }; };
				CHECK_EQ(AtOnce(Renames("Second"), Makes("one")), "");
				CHECK_EQ(AtOnce(Makes("two"), Renames("Third")), "");
				AsSystem([&](FEnv& Env)
				{
					for (const char* Name : {"one", "two"})
					{
						const std::string Wanted = std::string("Third") + Whole + "Middle" + Whole + Name;
						CHECK_EQ(Base::SearchCount(Env[Model], FDomain{{.Field = "complete_name", .OperatorCode = ST_EQ, .Value = FValue(Wanted)}}), 1);
					}
				});
			}
		});

		Run("stock engine: two who validate the same transfers in opposite orders at once never wait in a circle", []
		{
			const FEngineWorld World;
			World.Receive(4);
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				First = World.MakeTransfer(Env, {{World.Product, 1}}, "First");
				Second = World.MakeTransfer(Env, {{World.Product, 1}}, "Second");
				Env["stock.picking"].Browse({First, Second}).Call(Stock::ReserveTransfer);
				Env.Commit();
			});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			Mine["stock.picking"].Browse({First}).Call(Stock::ValidateTransfer); // keeps the first
			std::string Refused;
			std::string MineRefused;
			std::thread Later([&]
			{
				try
				{
					Theirs["stock.picking"].Browse({Second, First}).Call(Stock::ValidateTransfer);
					Theirs.Commit();
				}
				catch (const std::exception& Error)
				{
					Refused = Error.what();
					Theirs.Rollback();
				}
			});
			// Theirs waits for the first, before it takes the second. In memory nobody is asked who waits (the engine agent is
			// adding it): Mine goes on at once, and only the end is checked.
			CHECK(!OnPostgres() || Becomes([]
			{ return SomeoneWaitsForALock(Program().Opened); }));
			try
			{
				Mine["stock.picking"].Browse({Second}).Call(Stock::ValidateTransfer); // the second was not taken
				Mine.Commit();
			}
			catch (const std::exception& Error)
			{
				MineRefused = Error.what();
				Mine.Rollback();
			}
			Later.join();
			CHECK_EQ(MineRefused, "");
			CHECK_EQ(Refused, "");
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({First})), "done");
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Second})), "done");
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 0.0));
			});
		});
	}

	void OutsideTests()
	{
		Run("stock engine: the engine's inner steps are not called from outside; a transfer deleted cancels and takes its moves, a done one stays", []
		{
			const FEngineWorld World;
			World.Receive(4);
			st_id Delivery = 0;
			st_id Move = 0;
			st_id Line = 0;
			st_id Quant = 0;
			st_id Receipt = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 4)});
				Out.Call(Stock::ConfirmMoves);
				Delivery = Out.Related("picking_id").Id();
				Move = Out.Id();
				Line = Out.Related("move_line_ids").Id();
				Quant = Base::Search(Env["stock.quant"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Shelf)}}).Id();
				Receipt = Base::Search(Env["stock.picking"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}}).Id();
				Env.Commit();
			});
			const auto Calls = [&](const char* Model, const char* Name, st_id Id)
			{ return On(World.AsClerk, Model, std::string("call/") + Name, FJsonDoc{{"ids", {Id}}}).Status == 200; };
			for (const char* Name : {"stock_after_done", "_stock_after_done", "stock_move_compute_product_qty", "_compute_product_qty"})
			{
				CHECK(!Calls("stock.move", Name, Move));
			}
			CHECK(!Calls("stock.move.line", "stock_move_line_compute_product_qty", Line));
			CHECK(!Calls("stock.quant", "stock_quant_compute_available", Quant));
			CHECK_EQ(On(World.AsClerk, "stock.picking", "unlink", FJsonDoc{{"ids", {Delivery}}}).Status, 200);
			const FRemote DoneGone = On(World.AsClerk, "stock.picking", "unlink", FJsonDoc{{"ids", {Receipt}}});
			CHECK(DoneGone.Status != 200 && Has(DoneGone.Body.dump(), "Create a return in order to reverse the moves")); // as Odoo: its moves refuse to be cancelled
			AsSystem([&](FEnv& Env)
			{
				CHECK(Env["stock.move"].Browse({Move}).Exists().IsEmpty());
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0));
				CHECK(!Env["stock.picking"].Browse({Receipt}).Exists().IsEmpty());
			});
		});
	}

	void AppsStockEngineRulesTestsEach()
	{
		OtherCompanyTests();
		UnitTests();
		PlaceTests();
		LineTests();
		ChainTests();
		KindTests();
		AtOnceTests();
		OutsideTests();
	}
} // namespace

extern const FArea AppsStockEngineRulesTests;
constinit const FArea AppsStockEngineRulesTests("stock engine rules", {}, AppsStockEngineRulesTestsEach);
