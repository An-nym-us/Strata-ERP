// Who may move what in the stock engine, tested past the server's own checks: another company's places and moves (and
// which warehouse a place is of), the records the engine reckons with though the user may not see them, the names its
// refusals give, a cancel that goes on to the moves after, and who may change a unit.
#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	// A move made through the API by one user, from a place to the customers: what the server answers.
	FRemote MoveFrom(const FEngineWorld& World, const Server::FHeaders& Who, st_id Place)
	{
		return On(Who, "stock.move", "create", FJsonDoc{{"values", {{"product_id", World.Product}, {"uom_id", World.Units}, {"product_uom_qty", 1}, {"location_id", Place}, {"location_dest_id", World.Customers}, {"date", "2026-12-20 10:00:00"}}}});
	}
	// A line made through the API by one user on a move, taking one from a place.
	FRemote LineFrom(const FEngineWorld& World, const Server::FHeaders& Who, st_id Move, st_id Place)
	{
		return On(Who, "stock.move.line", "create", FJsonDoc{{"values", {{"move_id", Move}, {"company_id", World.Company}, {"product_id", World.Product}, {"uom_id", World.Units}, {"quantity", 1}, {"location_id", Place}, {"location_dest_id", World.Customers}}}});
	}
	// The warehouse a place is part of, as the system reads it.
	st_id WarehouseOf(st_id Place)
	{
		st_id Found = 0;
		AsSystem([&](FEnv& Env)
		{ Found = Env["stock.location"].Browse({Place}).Related("warehouse_id").Id(); });
		return Found;
	}

	void CompanyTests()
	{
		Run("stock engine: past the server's checks, a clerk of one company links, lets go of, cancels, deletes or does nothing at another company's places", []
		{
			const FEngineWorld World;
			World.Receive(2);
			st_id AwayStock = 0;
			st_id Mine = 0;
			st_id OwnLine = 0;
			st_id AwayLine = 0;
			st_id Own = 0;
			st_id Holding = 0;
			st_id AwayDraft = 0;
			st_id AwayMove = 0;
			AsSystem([&](FEnv& Env)
			{
				AwayStock = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Away"}, {"code", "AWAY"}, {"company_id", FValue::Ref(World.South)}})).Related("lot_stock_id").Id();
				Base::Create(Env["stock.move"], Env.Vals({{"company_id", FValue::Ref(World.South)}, {"product_id", FValue::Ref(World.Product)}, {"uom_id", FValue::Ref(World.Units)}, {"product_uom_qty", FValue(50.0)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(AwayStock)}, {"date", FValue(Now())}})).Call(Stock::FinishMoves, false);
				// A move of the main company holding one on its own shelf and, put there by the system, one on the other's.
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2)});
				Mine = Move.Id();
				OwnLine = FEngineWorld::MakeLine(Env, Move, World.Shelf, 1).Id();
				AwayLine = FEngineWorld::MakeLine(Env, Move, AwayStock, 1).Id();
				const auto Transfer = [&]
				{ return Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}})).Id(); };
				Own = Transfer();
				Base::Write(Move, Env.Vals({{"picking_id", FValue::Ref(Own)}}));
				// A transfer of Sal's company holding, put there by the system, a draft from the other's shelf.
				Holding = Transfer();
				AwayDraft = World.MakeMove(Env, AwayStock, World.Customers, 0, 1);
				AwayMove = World.MakeMove(Env, AwayStock, World.Customers, 0, 1);
				Base::Write(Env["stock.move"].Browse({AwayDraft}), Env.Vals({{"picking_id", FValue::Ref(Holding)}}));
				Env.Commit();
			});
			// Over the server, what links to the other company's places is refused before the engine is reached.
			CHECK(MoveFrom(World, World.AsClerk, AwayStock).Status != 200);
			CHECK(LineFrom(World, World.AsClerk, Mine, AwayStock).Status != 200);
			AsUser(World.Sal, [&](FEnv& Env)
			{
				// Not even a draft, which moves nothing, is made at the other's places; nor is one made there by the system moved.
				CHECK_ACCESS(OutOfReach, World.MakeMove(Env, AwayStock, World.Customers, 0, 1));
				const FRecordset Away = Env["stock.move"].Browse({AwayMove});
				const FRecordset Move = Env["stock.move"].Browse({Mine});
				const FRecordset Lines = Env["stock.move.line"];
				CHECK_ACCESS(OutOfReach, Base::Write(Away, Env.Vals({{"picking_id", FValue::Ref(Own)}})));
				CHECK_ACCESS(OutOfReach, Away.Call(Stock::ConfirmMoves));
				CHECK_ACCESS(OutOfReach, Away.Call(Stock::FinishMoves, false));
				CHECK_ACCESS(OutOfReach, FEngineWorld::MakeLine(Env, Move, AwayStock, 1));
				CHECK_ACCESS(OutOfReach, Base::Write(Lines.Browse({OwnLine}), Env.Vals({{"location_id", FValue::Ref(AwayStock)}})));
				CHECK_ACCESS(OutOfReach, Base::Unlink(Lines.Browse({AwayLine})));
				// Sal's own move, of Sal's own places, still holds at the other's: none of its steps lets go of that.
				CHECK_ACCESS(OutOfReach, Move.Call(Stock::UnreserveMoves));
				CHECK_ACCESS(OutOfReach, Move.Call(Stock::CancelMoves));
				CHECK_ACCESS(OutOfReach, Move.Call(Stock::FinishMoves, false));
				// Moved to another transfer, its lines would go with it, the other's too.
				CHECK_ACCESS(OutOfReach, Base::Write(Move, Env.Vals({{"picking_id", FValue::Ref(Holding)}})));
				CHECK_ACCESS(OutOfReach, Env["stock.picking"].Browse({Own}).Call(Stock::ValidateTransfer));
				CHECK_ACCESS(OutOfReach, Base::Unlink(Env["stock.picking"].Browse({Own})));
				// Nor is the other's draft, though it holds nothing, cancelled or deleted with Sal's transfer.
				CHECK_ACCESS(OutOfReach, Env["stock.move"].Browse({AwayDraft}).Call(Stock::CancelMoves));
				CHECK_ACCESS(OutOfReach, Base::Unlink(Env["stock.picking"].Browse({Holding})));
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK(FEngineWorld::OnShelf(Env, AwayStock, World.Product) == std::make_pair(50.0, 1.0));
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 1.0));
				CHECK_EQ(Env["stock.move.line"].Browse({OwnLine, AwayLine}).Exists().Ids().size(), size_t(2));
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Mine})), "draft");
				CHECK_EQ(StateOf(Env["stock.move"].Browse({AwayDraft})), "draft");
			});
		});

		Run("stock engine: a refusal names only what its user may read, else says only that they may not read it", []
		{
			const FEngineWorld World;
			st_id Short = 0;
			st_id Crossed = 0;
			AsSystem([&](FEnv& Env)
			{
				// Sal works in a branch of the main company alone; the desk is the main company's, which Sal may not read.
				const st_id Branch = Base::Create(Env["res.company"], Env.Vals({{"name", "Branch"}, {"parent_id", FValue::Ref(World.Company)}})).Id();
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"company_ids", FValue::Ids(std::vector<st_id>{Branch})}, {"company_id", FValue::Ref(Branch)}}));
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"company_id", FValue::Ref(World.Company)}}));
				const st_id BranchShelf = Base::Create(Env["stock.location"], Env.Vals({{"name", "Branch shelf"}, {"usage", "internal"}, {"company_id", FValue::Ref(Branch)}})).Id();
				const auto BranchMove = [&](st_id Item, st_id From, FValue Contact)
				{ return Base::Create(Env["stock.move"], Env.Vals({{"company_id", FValue::Ref(Branch)}, {"product_id", FValue::Ref(Item)}, {"uom_id", FValue::Ref(World.Units)}, {"product_uom_qty", FValue(1.0)}, {"location_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(World.Customers)}, {"restrict_partner_id", Contact}, {"date", FValue(Now())}})); };
				// A desk taken by hand from the branch's empty shelf, and a lamp for a contact of another company.
				const FRecordset Desk = BranchMove(World.Desk, BranchShelf, FValue());
				FEngineWorld::MakeLine(Env, Desk, BranchShelf, 1);
				Desk.Call(Stock::ConfirmMoves);
				Short = Desk.Id();
				const st_id Southern = Base::Create(Env["res.partner"], Env.Vals({{"name", "Southern buyer"}, {"company_ids", FValue::Ids(std::vector<st_id>{World.South})}})).Id();
				Crossed = BranchMove(World.Product, World.Customers, FValue::Ref(Southern)).Id();
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				CHECK(Env["product.product"].Browse({World.Desk}).Seen().IsEmpty());
				CHECK_ERROR("There is not enough stock of a record you may not read to move", Env["stock.move"].Browse({Short}).Call(Stock::FinishMoves, false));
				std::string Refusal;
				try
				{
					Env["stock.move"].Browse({Crossed}).Call(Stock::ConfirmMoves);
				}
				catch (const FError& Error)
				{
					Refusal = Error.what();
				}
				CHECK(Has(Refusal, "\"restrict_partner_id\" (a record you may not read)"));
				CHECK(!Has(Refusal, "Southern"));
			});
		});

		Run("stock engine: a transfer validated checks the company of what its lines were given: a lot, a package, a place", []
		{
			const FEngineWorld World;
			World.Receive(3);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Out.Call(Stock::ConfirmMoves);
				CHECK_EQ(StateOf(Out), "assigned");
				const FRecordset Line = Out.Related("move_line_ids");
				const FValue SouthLot = FValue::Ref(Base::Create(Env["stock.lot"], Env.Vals({{"name", "S1"}, {"product_id", FValue::Ref(World.Product)}, {"company_id", FValue::Ref(World.South)}})).Id());
				const FValue SouthBox = FValue::Ref(Base::Create(Env["stock.package"], Env.Vals({{"name", "South box"}, {"company_id", FValue::Ref(World.South)}})).Id());
				const FValue SouthShelf = FValue::Ref(Base::Create(Env["stock.location"], Env.Vals({{"name", "South shelf"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.South)}})).Id());
				for (const auto& [Field, Value] : std::vector<std::pair<const char*, FValue>>{{"lot_id", SouthLot}, {"package_id", SouthBox}, {"result_package_id", SouthBox}, {"location_dest_id", SouthShelf}})
				{
					const FValue Was = Line.Get(Field);
					Base::Write(Line, Env.Vals({{Field, Value}}));
					CHECK_ERROR("\"" + std::string(Field) + "\"", Out.Related("picking_id").Call(Stock::ValidateTransfer));
					Base::Write(Line, Env.Vals({{Field, Was}}));
				}
				Out.Related("picking_id").Call(Stock::ValidateTransfer);
				CHECK_EQ(StateOf(Out), "done");
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 0.0));
			});
		});
	}

	void WarehouseTests()
	{
		Run("stock engine: a clerk's step on their own moves reckons with another company's line and move they may not see: a transfer's state, a move's holds", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(1, AwayStock);
			World.Receive(1);
			st_id Own = 0;
			st_id OwnMove = 0;
			st_id OwnLine = 0;
			st_id AwayLine = 0;
			AsSystem([&](FEnv& Env)
			{
				// Sal's move of two holds one on Sal's shelf and, put there by the system, one of the other company at its
				// place; its transfer has a draft move of the other company too.
				Own = World.MakeTransfer(Env, {{World.Product, 2}});
				const FRecordset Move = Env["stock.picking"].Browse({Own}).Related("move_ids");
				Move.Call(Stock::ConfirmMoves);
				OwnMove = Move.Id();
				OwnLine = Move.Related("move_line_ids").Id();
				AwayLine = FEngineWorld::MakeLine(Env, Move, AwayStock, 1).Id();
				Base::Write(Env["stock.move.line"].Browse({AwayLine}), Env.Vals({{"company_id", FValue::Ref(World.South)}}));
				Base::Write(Env["stock.move"].Browse({World.MakeSouthMove(Env, AwayStock, World.Customers, 1)}), Env.Vals({{"picking_id", FValue::Ref(Own)}}));
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{ CHECK(Env["stock.move.line"].Browse({AwayLine}).Seen().IsEmpty()); });
			CHECK_EQ(On(World.AsClerk, "stock.move.line", "write", FJsonDoc{{"ids", {OwnLine}}, {"values", {{"quantity", 1}}}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({OwnMove})), "assigned"); // both lines hold for it
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({Own})), "draft");     // its other move is a draft
			});
		});

		Run("stock engine: a move after one of another company waits for it and takes what it brought, whoever reserves it", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(2, AwayStock);
			World.Receive(5);
			st_id Transit = 0;
			st_id AwayPick = 0;
			st_id Own = 0;
			st_id OwnMove = 0;
			AsSystem([&](FEnv& Env)
			{
				// The other company sends two through a transit place; Sal's transfer takes them on to the customers.
				Transit = Base::Create(Env["stock.location"], Env.Vals({{"name", "Transit"}, {"usage", "transit"}})).Id();
				AwayPick = World.MakeSouthMove(Env, AwayStock, Transit, 2);
				Own = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}, {"location_id", FValue::Ref(Transit)}, {"location_dest_id", FValue::Ref(World.Customers)}})).Id();
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, Transit, World.Customers, World.Deliveries, 2)});
				OwnMove = Move.Id();
				Base::Write(Move, Env.Vals({{"picking_id", FValue::Ref(Own)}, {"procure_method", "make_to_order"}, {"move_orig_ids", FValue::Ids(std::vector<st_id>{AwayPick})}}));
				Env["stock.move"].Browse({AwayPick}).Call(Stock::ConfirmMoves);
				Move.Call(Stock::ConfirmMoves);
				Env.Commit();
			});
			const auto Reserve = [&]
			{ CHECK_EQ(On(World.AsClerk, "stock.picking", "call/action_assign", FJsonDoc{{"ids", {Own}}}).Status, 200); };
			Reserve();
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({OwnMove})), "waiting");
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 0.0)); // the stock there is not what it waits for
				Env["stock.move"].Browse({AwayPick}).Call(Stock::FinishMoves, false);
				Env["stock.move"].Browse({OwnMove}).Call(Stock::UnreserveMoves);
				CHECK_EQ(StateOf(Env["stock.move"].Browse({OwnMove})), "confirmed");
				Env.Commit();
			});
			Reserve();
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Line = Env["stock.move"].Browse({OwnMove}).Related("move_line_ids");
				CHECK_EQ(Line.Related("location_id").Id(), Transit);
				CHECK_EQ(Line.Get("quantity").AsFloat(), 2.0);
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 0.0));
			});
		});
	}

	void PlaceTests()
	{
		Run("stock engine: a place is of the warehouse it is under, however deep, as Odoo's; moved, of the one it goes to; a warehouse given another view gives its places up", []
		{
			const FEngineWorld World;
			const st_id FarStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse();
			const st_id Far = WarehouseOf(FarStock);
			st_id Row = 0;
			st_id Bin = 0;
			AsSystem([&](FEnv& Env)
			{
				Row = Base::Create(Env["stock.location"], Env.Vals({{"name", "Row 1"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.Company)}, {"location_id", FValue::Ref(FarStock)}})).Id();
				Bin = Base::Create(Env["stock.location"], Env.Vals({{"name", "Bin A"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.Company)}, {"location_id", FValue::Ref(Row)}})).Id();
				Base::Write(Env["stock.location"].Browse({Bin}), Env.Vals({{"warehouse_id", FValue::Ref(World.Warehouse)}})); // worked out again
				Env.Commit();
			});
			CHECK_EQ(WarehouseOf(Bin), Far);
			CHECK_EQ(WarehouseOf(Row), Far);
			st_id Later = 0;
			st_id Aside = 0;
			AsSystem([&](FEnv& Env)
			{
				// The row moved to the hub takes the bin with it, and an archived place under it. A place made in an archived
				// warehouse is still of it.
				Aside = Base::Create(Env["stock.location"], Env.Vals({{"name", "Aside"}, {"usage", "internal"}, {"location_id", FValue::Ref(Row)}})).Id();
				Base::Write(Env["stock.location"].Browse({Aside}), Env.Vals({{"active", false}}));
				Base::Write(Env["stock.location"].Browse({Row}), Env.Vals({{"location_id", FValue::Ref(World.Shelf)}}));
				Base::Write(Env["stock.warehouse"].Browse({Far}), Env.Vals({{"active", false}}));
				Later = Base::Create(Env["stock.location"], Env.Vals({{"name", "Row 2"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.Company)}, {"location_id", FValue::Ref(FarStock)}})).Id();
				Base::Write(Env["stock.warehouse"].Browse({Far}), Env.Vals({{"active", true}}));
				Env.Commit();
			});
			CHECK_EQ(WarehouseOf(Row), World.Warehouse);
			CHECK_EQ(WarehouseOf(Bin), World.Warehouse);
			CHECK_EQ(WarehouseOf(Aside), World.Warehouse);
			CHECK_EQ(WarehouseOf(Later), Far);
			AsSystem([&](FEnv& Env)
			{
				const auto Place = [&](st_id Id)
				{ return Env["stock.location"].Browse(Id == 0 ? std::vector<st_id>{} : std::vector<st_id>{Id}); };
				CHECK(Stock::IsWithin(Place(Bin), Place(Row)) && Stock::IsWithin(Place(Bin), Place(World.Shelf)) && Stock::IsWithin(Place(Row), Place(Row)));
				CHECK(!Stock::IsWithin(Place(Row), Place(Bin)) && !Stock::IsWithin(Place(Bin), Place(FarStock)));
				CHECK(!Stock::IsWithin(Place(Aside), Place(Row))); // archived
				CHECK(!Stock::IsWithin(Place(0), Place(Row)) && !Stock::IsWithin(Place(Row), Place(0)));
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Elsewhere = Base::Create(Env["stock.location"], Env.Vals({{"name", "FAR 2"}, {"usage", "view"}, {"company_id", FValue::Ref(World.Company)}}));
				Base::Write(Env["stock.warehouse"].Browse({Far}), Env.Vals({{"view_location_id", FValue::Ref(Elsewhere.Id())}}));
				Env.Commit();
			});
			CHECK_EQ(WarehouseOf(FarStock), st_id(0));
		});

		Run("stock engine: a place made under one being moved to another warehouse waits for the move, and is of the warehouse the row ends in", []
		{
			const FEngineWorld World;
			const st_id FarStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse();
			st_id Row = 0;
			st_id Bin = 0;
			AsSystem([&](FEnv& Env)
			{
				Row = Base::Create(Env["stock.location"], Env.Vals({{"name", "Row"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.Company)}, {"location_id", FValue::Ref(FarStock)}})).Id();
				Env.Commit();
			});
			const auto MoveTheRow = [&](FEnv& Env)
			{ Base::Write(Env["stock.location"].Browse({Row}), Env.Vals({{"location_id", FValue::Ref(World.Shelf)}})); };
			const auto MakeABin = [&](FEnv& Env)
			{ Bin = Base::Create(Env["stock.location"], Env.Vals({{"name", "Bin"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.Company)}, {"location_id", FValue::Ref(Row)}})).Id(); };
			CHECK_EQ(AtOnce(MoveTheRow, MakeABin), "");
			CHECK_EQ(WarehouseOf(Bin), World.Warehouse);
		});
	}

	void CancelTests()
	{
		Run("stock engine: a cancel goes on as its user: a move after it, or beside it in the chain, that the user may not see refuses it", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			st_id ToSouth = 0;
			st_id BesideSouth = 0;
			st_id SouthAfter = 0;
			st_id SouthBeside = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Transit = Base::Create(Env["stock.location"], Env.Vals({{"name", "Transit"}, {"usage", "transit"}})).Id();
				// Sal's move to the transit place, and one of the other company after it from there (or, beside the chain, from
				// its own place).
				const auto Chain = [&](st_id From, st_id To, st_id& After)
				{
					const FRecordset Before = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, Transit, 0, 1)});
					const FRecordset Next = Env["stock.move"].Browse({World.MakeSouthMove(Env, From ? From : Transit, To, 1)});
					Base::Write(Next, Env.Vals({{"move_orig_ids", FValue::Ids(std::vector<st_id>{Before.Id()})}}));
					Base::Write(Before, Env.Vals({{"propagate_cancel", true}}));
					Before.Call(Stock::ConfirmMoves);
					Next.Call(Stock::ConfirmMoves);
					After = Next.Id();
					return Before.Id();
				};
				ToSouth = Chain(0, AwayStock, SouthAfter);
				BesideSouth = Chain(AwayStock, World.Customers, SouthBeside); // let go of, not cancelled: as the user too
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				for (const st_id Own : {ToSouth, BesideSouth})
				{
					CHECK_ACCESS(OutOfReach, Env["stock.move"].Browse({Own}).Call(Stock::CancelMoves));
				}
			});
			AsSystem([&](FEnv& Env)
			{
				for (const st_id Next : {SouthAfter, SouthBeside})
				{
					CHECK_EQ(StateOf(Env["stock.move"].Browse({Next})), "waiting");
					CHECK_EQ(Env["stock.move"].Browse({Next}).Related("move_orig_ids").Ids().size(), size_t(1));
				}
			});
		});
	}

	void ModelTests()
	{
		Run("stock engine: a clerk neither reads, renames, moves nor makes another company's packages, nor reads its rules, nor links its route by a command", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			const st_id Away = WarehouseOf(AwayStock);
			st_id AwayBox = 0;
			st_id OwnBox = 0;
			st_id EmptyBox = 0;
			st_id OwnRoute = 0;
			st_id AwayRoute = 0;
			st_id Category = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Box = [&](std::string_view Name, FValue Place, st_id Company)
				{ return Base::Create(Env["stock.package"], Env.Vals({{"name", Name}, {"location_id", Place}, {"company_id", Company ? FValue::Ref(Company) : FValue()}})).Id(); };
				AwayBox = Box("Away box", FValue::Ref(AwayStock), World.South);
				OwnBox = Box("Own box", FValue::Ref(World.Shelf), World.Company);
				EmptyBox = Box("Empty box", FValue(), 0); // anywhere, nowhere yet
				OwnRoute = Base::Create(Env["stock.route"], Env.Vals({{"name", "Ours"}, {"company_id", FValue::Ref(World.Company)}})).Id();
				AwayRoute = Base::Create(Env["stock.route"], Env.Vals({{"name", "Theirs"}, {"company_id", FValue::Ref(World.South)}})).Id();
				Category = Env["product.product"].Browse({World.Product}).Related("categ_id").Id();
				const st_id Manager = Env.Ref("stock.group_stock_manager").Id(); // who may change a category's routes
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Manager, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				const FRecordset Boxes = Env["stock.package"];
				CHECK(Boxes.Browse({AwayBox}).Seen().IsEmpty());
				CHECK_EQ(Boxes.Browse({OwnBox, EmptyBox}).Seen().Ids().size(), size_t(2));
				CHECK_ACCESS("you may not", Base::Write(Boxes.Browse({AwayBox}), Env.Vals({{"name", "Mine now"}})));
				// Nobody types where a package is or whose, so it is refused before the place is looked at: in the same words
				// for a place out of sight, for one that is not there, and for the clerk's own.
				for (const st_id Place : {AwayStock, st_id{987654321}, World.Shelf})
				{
					CHECK_ERROR("Where a package is, and whose, follows from what is in it", Base::Write(Boxes.Browse({OwnBox}), Env.Vals({{"location_id", FValue::Ref(Place)}})));
					CHECK_ERROR("Where a package is, and whose, follows from what is in it", Base::Create(Boxes, Env.Vals({{"name", "Planted"}, {"location_id", FValue::Ref(Place)}, {"company_id", FValue::Ref(World.South)}})));
				}
				CHECK_EQ(Boxes.Browse({OwnBox}).Related("location_id").Id(), World.Shelf);
				const auto RulesOf = [&](st_id Warehouse)
				{ return Base::Search(Env["stock.rule"], FDomain{{.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse)}}); };
				CHECK(RulesOf(Away).IsEmpty());
				CHECK(!RulesOf(World.Warehouse).IsEmpty());
				// Given by Odoo's commands, a route is asked as one given by its id (B10).
				const auto Routes = [&](st_id Route)
				{ Base::Write(Env["product.category"].Browse({Category}), Env.Vals({{"route_ids", FCommand::List({FCommand::Link(Route)})}})); };
				Routes(OwnRoute);
				CHECK_ACCESS("do not exist", Routes(AwayRoute));
				CHECK(Env["product.category"].Browse({Category}).Related("route_ids").Ids() == std::vector<st_id>{OwnRoute});
			});
		});

		Run("stock engine: a place archived while an unfinished move starts or ends there is refused, counting and naming only the transfers its user may read", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			st_id Row = 0;
			st_id Bin = 0;
			std::string Seen;
			AsSystem([&](FEnv& Env)
			{
				const st_id Manager = Env.Ref("stock.group_stock_manager").Id(); // who may archive places at all
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Manager, 1, ST_IDS_ADD)}}));
				Row = World.MakePlace(Env, "Row");
				Bin = Base::Create(Env["stock.location"], Env.Vals({{"name", "Bin"}, {"usage", "internal"}, {"location_id", FValue::Ref(Row)}})).Id();
				const FRecordset Made = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}, {"location_id", FValue::Ref(Row)}, {"location_dest_id", FValue::Ref(World.Customers)}}));
				Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, Row, World.Customers, World.Deliveries, 1)}), Env.Vals({{"picking_id", FValue::Ref(Made.Id())}}));
				Made.Related("move_ids").Call(Stock::ConfirmMoves);
				Seen = std::string(Made.Get("name").AsStr());
				// Into the bin under the row, by the other company: Sal may not read it.
				Env["stock.move"].Browse({World.MakeSouthMove(Env, AwayStock, Bin, 1)}).Call(Stock::ConfirmMoves);
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				const auto ArchiveRow = [&]
				{ Base::Write(Env["stock.location"].Browse({Row}), Env.Vals({{"active", false}})); };
				// Counted and named only as far as Sal may read them; the bin, in the way of the other company's work alone, is
				// refused without a number.
				CHECK_ERROR("1 of them you may read", ArchiveRow());
				CHECK_ERROR("unfinished work still takes goods", Base::Write(Env["stock.location"].Browse({Bin}), Env.Vals({{"active", false}})));
				CHECK_ERROR(Seen, ArchiveRow());
				CHECK_ERROR("used by warehouse", Base::Write(Env["stock.location"].Browse({World.Shelf}), Env.Vals({{"active", false}})));
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("unfinished transfers", Base::Write(Env["stock.warehouse"].Browse({World.Warehouse}), Env.Vals({{"active", false}})));
				CHECK(Env["stock.location"].Browse({Row}).Get("active").AsBool());
			});
		});
	}

	void RefuseFirstTests()
	{
		Run("stock engine: a clerk's cancel or validation that reaches another company's move is refused before it waits for that move", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			st_id Own = 0;
			st_id SouthAfter = 0;
			st_id Barred = 0;
			st_id SouthMove = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Transit = Base::Create(Env["stock.location"], Env.Vals({{"name", "Transit"}, {"usage", "transit"}})).Id();
				const FRecordset Before = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, Transit, 0, 1)});
				const FRecordset Next = Env["stock.move"].Browse({World.MakeSouthMove(Env, Transit, AwayStock, 1)});
				Base::Write(Before, Env.Vals({{"propagate_cancel", true}}));
				Base::Write(Next, Env.Vals({{"move_orig_ids", FValue::Ids(Before)}}));
				Before.Call(Stock::ConfirmMoves);
				Next.Call(Stock::ConfirmMoves);
				Own = Before.Id();
				SouthAfter = Next.Id();
				// A transfer of Sal's company holding a draft of the other, put there by the system.
				Barred = World.MakeTransfer(Env, {});
				SouthMove = World.MakeSouthMove(Env, AwayStock, World.Customers, 1);
				Base::Write(Env["stock.move"].Browse({SouthMove}), Env.Vals({{"picking_id", FValue::Ref(Barred)}}));
				Env.Commit();
			});
			// The system changes the other company's moves meanwhile, keeping them: Sal's steps end before it does.
			const auto KeepTheirMove = [](st_id Move)
			{
				return [Move](FEnv& Env)
				{ Base::Write(Env["stock.move"].Browse({Move}), Env.Vals({{"date_deadline", FValue(Now())}})); };
			};
			CHECK(Has(AtOnce(KeepTheirMove(SouthAfter), StepOn(Stock::CancelMoves, Own), false, World.Sal), OutOfReach));
			CHECK(Has(AtOnce(KeepTheirMove(SouthMove), ValidateThem({Barred}), false, World.Sal), OutOfReach));
		});
	}

	void CancelledOriginTests()
	{
		Run("stock engine: a move a clerk cancels waits for nothing after, not even another company's move before it", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			st_id Own = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Transit = Base::Create(Env["stock.location"], Env.Vals({{"name", "Transit"}, {"usage", "transit"}})).Id();
				const FRecordset Before = Env["stock.move"].Browse({World.MakeSouthMove(Env, AwayStock, Transit, 1)});
				const FRecordset After = Env["stock.move"].Browse({World.MakeMove(Env, Transit, World.Customers, 0, 1)});
				Base::Write(After, Env.Vals({{"move_orig_ids", FValue::Ids(Before)}}));
				Before.Call(Stock::ConfirmMoves);
				After.Call(Stock::ConfirmMoves);
				Own = After.Id();
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				Env["stock.move"].Browse({Own}).Call(Stock::CancelMoves);
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Own})), "cancel");
				CHECK(Env.Sudo()["stock.move"].Browse({Own}).Related("move_orig_ids").IsEmpty());
			});
		});
	}

	void DoneTests()
	{
		Run("stock engine: a clerk's move done with a line at another company's place left unpicked is refused, not done with that line left holding", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(2, AwayStock);
			World.Receive(2);
			st_id Move = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Own = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2)});
				Own.Call(Stock::ConfirmMoves); // holds both on the shelf
				Base::Write(Own.Related("move_line_ids"), Env.Vals({{"picked", true}}));
				FEngineWorld::MakeLine(Env, Own, AwayStock, 1); // and one at the other company's place, by the system, not picked
				Move = Own.Id();
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{ CHECK_ACCESS(OutOfReach, Env["stock.move"].Browse({Move}).Call(Stock::FinishMoves, false)); });
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.move"].Browse({Move})), "assigned");
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 2.0));
				CHECK(FEngineWorld::OnShelf(Env, AwayStock, World.Product) == std::make_pair(2.0, 1.0));
			});
		});
	}

	void UnitTests()
	{
		Run("stock engine: a unit, or a product's unit, is changed only by who may, and all of it or none", []
		{
			const FEngineWorld World;
			World.Receive(2);
			st_id Out = 0;
			st_id Dozens = 0;
			AsSystem([&](FEnv& Env)
			{
				Dozens = Env.Ref("stock.uom_dozens").Id();
				Out = World.MakeMove(Env, World.Shelf, World.Customers, 0, 1);
				Env["stock.move"].Browse({Out}).Call(Stock::ConfirmMoves);
				World.MakeMove(Env, World.Shelf, World.Customers, 0, 1, Dozens, World.Desk); // the desk is moved in dozens
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				// Sal reads units, and is told nothing of where they were used.
				CHECK_ACCESS("you may not", Base::Write(Env["uom.uom"].Browse({Dozens}), Env.Vals({{"factor", FValue(10.0)}})));
			});
			AsUser(World.Nia, [&](FEnv& Env)
			{
				// Nia may not change the product: neither it nor its moves change.
				CHECK_ACCESS("you may not", Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"uom_id", FValue::Ref(Dozens)}})));
				const FRecordset Seen = Env.Sudo()["stock.move"].Browse({Out});
				CHECK_EQ(Seen.Related("uom_id").Id(), World.Units);
				CHECK_EQ(Seen.Related("move_line_ids").Related("uom_id").Id(), World.Units);
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				// The moves relabelled are every company's that moved it: a stock user changes the unit of no product that was moved.
				CHECK_ACCESS("you may not write Product records", Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"uom_id", FValue::Ref(Dozens)}})));
			});
			AsSystem([&](FEnv& Env)
			{
				const st_id Manager = Env.Ref("stock.group_stock_manager").Id();
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Manager, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				// A manager does, and the moves follow (taken back with the rest of this step).
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"uom_id", FValue::Ref(Dozens)}}));
				CHECK_EQ(Env.Sudo()["stock.move"].Browse({Out}).Related("uom_id").Id(), Dozens);
			});
			st_id SouthManager = 0;
			AsSystem([&](FEnv& Env)
			{
				// A manager of the other company, which moved none of it, does not: the moves are Sal's company's.
				const std::vector<st_id> Roles{Env.Ref("base.group_user").Id(), Env.Ref("stock.group_stock_manager").Id()};
				SouthManager = Base::Create(Env["res.users"], Env.Vals({{"name", "South manager"}, {"login", "southmanager"}, {"group_ids", FValue::Ids(Roles)}, {"company_id", FValue::Ref(World.South)}, {"company_ids", FValue::Ids({World.South})}})).Id();
				Env.Commit();
			});
			AsUser(SouthManager, [&](FEnv& Env)
			{ CHECK_ACCESS("of every company that moved it", Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"uom_id", FValue::Ref(Dozens)}}))); });
			AsSystem([&](FEnv& Env)
			{
				// A change refused for another of its values relabels none of the moves.
				CHECK_ERROR("", Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"uom_id", FValue::Ref(Dozens)}, {"name", FValue()}})));
				CHECK_EQ(Env["stock.move"].Browse({Out}).Related("uom_id").Id(), World.Units);
				CHECK_EQ(Env["stock.move"].Browse({Out}).Related("move_line_ids").Related("uom_id").Id(), World.Units);
			});
		});
	}

	void HiddenEndTests()
	{
		Run("stock engine: a clerk writes no end at another company's place away: a line's or move's place, a move's demand, are refused before anything is let go of", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			World.ReceiveSouth(3, AwayStock);
			st_id Across = 0;
			st_id Line = 0;
			AsSystem([&](FEnv& Env)
			{
				// A move of Sal's company from the other's place, holding two there by a line the system made.
				const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, AwayStock, World.Shelf, 0, 2)});
				Across = Move.Id();
				Line = FEngineWorld::MakeLine(Env, Move, AwayStock, 2).Id();
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				// Seen by its company, but not where it starts: written to start at the hub, it would let go of what it holds there.
				CHECK_ACCESS(OutOfReach, Base::Write(Env["stock.move.line"].Browse({Line}), Env.Vals({{"location_id", FValue::Ref(World.Shelf)}})));
				CHECK_ACCESS(OutOfReach, Base::Write(Env["stock.move"].Browse({Across}), Env.Vals({{"location_id", FValue::Ref(World.Shelf)}})));
				CHECK_ACCESS(OutOfReach, Base::Write(Env["stock.move"].Browse({Across}), Env.Vals({{"product_uom_qty", FValue(3.0)}})));
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({Across});
				CHECK(FEngineWorld::OnShelf(Env, AwayStock, World.Product) == std::make_pair(3.0, 2.0));
				CHECK_EQ(Move.Related("location_id").Id(), AwayStock);
				CHECK_EQ(Move.Get("product_uom_qty").AsFloat(), 2.0);
			});
		});

		Run("stock engine: what is left of a move done in part by a clerk goes on to another company's open moves after it, not to one done", []
		{
			const FEngineWorld World;
			const st_id AwayStock = StockEngineWorld::FEngineWorld::MakeOtherWarehouse(World.South);
			World.Receive(4);
			World.Receive(1, 0, World.Output);
			st_id Out = 0;
			st_id SouthAfter = 0;
			st_id DoneAfter = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Transit = Base::Create(Env["stock.location"], Env.Vals({{"name", "Transit"}, {"usage", "transit"}})).Id();
				const FRecordset Before = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, Transit, 0, 2)});
				const FRecordset Next = Env["stock.move"].Browse({World.MakeSouthMove(Env, Transit, AwayStock, 2)});
				const FRecordset Done = Env["stock.move"].Browse({World.MakeMove(Env, World.Output, World.Customers, World.Deliveries, 1)});
				Base::Write(Before, Env.Vals({{"move_dest_ids", FValue::Ids(Next | Done)}}));
				Before.Call(Stock::ConfirmMoves);
				Next.Call(Stock::ConfirmMoves);
				FEngineWorld::MakeLine(Env, Done, World.Output, 1); // done by hand before the move before it
				Done.Call(Stock::FinishMoves, false);
				Base::Write(Before.Related("move_line_ids"), Env.Vals({{"quantity", FValue(1.0)}}));
				Out = Before.Id();
				SouthAfter = Next.Id();
				DoneAfter = Done.Id();
				Env.Commit();
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Sal(Handle.get());
			CHECK(Sal["stock.move"].Browse({SouthAfter}).Seen().IsEmpty());
			Sal["stock.move"].Browse({Out}).Call(Stock::FinishMoves, false);
			Sal.Commit();
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rest = Base::Search(Env["stock.move"], FDomain{{.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Shelf)}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}});
				CHECK_EQ(Rest.Ids().size(), size_t(1));
				CHECK_EQ(Rest.Related("move_dest_ids").Ids(), std::vector<st_id>{SouthAfter});
				CHECK_EQ(StateOf(Env["stock.move"].Browse({DoneAfter})), "done");
				CHECK_EQ(Env["stock.move"].Browse({SouthAfter}).Related("move_orig_ids").Ids().size(), size_t(2));
			});
		});
	}
} // namespace

namespace
{
	void IntegrityTests()
	{
		Run("stock engine: a warehouse is archived, not deleted; a place stock went through keeps its company; a line's package is not deleted; a place is archived only by who may change it", []
		{
			const FEngineWorld World;
			World.Receive(2);
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("archived, not deleted", Base::Unlink(Env["stock.warehouse"].Browse({World.Warehouse})));
				const st_id Unused = World.MakePlace(Env, "Unused");
				CHECK_ERROR("Changing the company of this record is forbidden", Base::Write(Env["stock.location"].Browse({World.Shelf}), Env.Vals({{"company_id", FValue::Ref(World.South)}})));
				Base::Write(Env["stock.location"].Browse({Unused}), Env.Vals({{"company_id", FValue::Ref(World.South)}, {"location_id", FValue()}}));
				CHECK_EQ(Env["stock.location"].Browse({Unused}).Related("company_id").Id(), World.South);
				const FRecordset Box = Base::Create(Env["stock.package"], Env.Vals({{"name", "Box"}}));
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 1)});
				Out.Call(Stock::ConfirmMoves);
				Out.Call(Stock::ReserveMoves);
				const FRecordset Line = Out.Related("move_line_ids");
				Base::Write(Line, Env.Vals({{"result_package_id", FValue::Ref(Box.Id())}}));
				CHECK_ERROR("", Base::Unlink(Box));
				CHECK_EQ(Line.Related("result_package_id").Id(), Box.Id());
				Base::Create(Env["stock.location"], Env.Vals({{"name", "South shop"}, {"usage", "customer"}, {"company_id", FValue::Ref(World.South)}, {"location_id", FValue::Ref(World.Customers)}}));
				Env.Commit();
			});
			AsUser(World.Sal, [&](FEnv& Env)
			{
				// Sal may not change places: told so before the places under, another company's among them, are sought.
				std::string Said;
				try
				{
					Base::Write(Env["stock.location"].Browse({World.Customers}), Env.Vals({{"active", false}}));
				}
				catch (const FAccessError& Refused)
				{
					Said = Refused.what();
				}
				CHECK(!Said.empty() && !Strata::HasPart(Said, "do not exist"));
			});
		});
	}

	void AppsStockEngineBarrierTestsEach()
	{
		CompanyTests();
		WarehouseTests();
		PlaceTests();
		CancelTests();
		DoneTests();
		CancelledOriginTests();
		ModelTests();
		RefuseFirstTests();
		UnitTests();
		HiddenEndTests();
		IntegrityTests();
	}
} // namespace

extern const FArea AppsStockEngineBarrierTests;
constinit const FArea AppsStockEngineBarrierTests("stock engine barriers", {}, AppsStockEngineBarrierTestsEach);
