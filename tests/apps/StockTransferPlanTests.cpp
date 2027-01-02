// What a transfer says of its plan, as in Odoo 20: its day and its state follow its moves, which of them stock is held for
// first, the number of another operation type, and that nothing done is urgent.
#include "Harness.h"
#include "StockEngineWorld.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	// The ids of these records, in the order they were made.
	std::vector<st_id> InOrder(const FRecordset& Records)
	{
		std::vector<st_id> Ids = Records.Ids();
		std::ranges::stable_sort(Ids);
		return Ids;
	}

	FRecordset MoveOfItem(const FRecordset& Transfer, st_id Item)
	{
		return Transfer.Related("move_ids").Filtered([&](const FRecordset& Move)
		{ return Move.Related("product_id").Id() == Item; });
	}
	std::string TextIn(const FRecordset& One, std::string_view Field)
	{
		return std::string(One.Get(Field).AsStr());
	}

	// The transfers what was left of this one went to.
	FRecordset LeftOverOf(const FRecordset& Transfer)
	{
		return Base::Search(Transfer, FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer.Id())}});
	}

	void DayTests()
	{
		Run("stock plan: a transfer is planned for the first of its moves, or for the last when it goes all at once", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				for (const std::string_view Policy : {"direct", "one"})
				{
					const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}, {World.Desk, 1}})});
					Base::Write(Transfer, Env.Vals({{"move_type", Policy}}));
					const FDatetimeValue Early = Now().AddDays(3);
					const FDatetimeValue Late = Now().AddDays(9);
					Base::Write(MoveOfItem(Transfer, World.Product), Env.Vals({{"date", FValue(Late)}}));
					Base::Write(MoveOfItem(Transfer, World.Desk), Env.Vals({{"date", FValue(Early)}}));
					CHECK_EQ(Transfer.Get("scheduled_date").AsDatetime().Micros, (Policy == "one" ? Late : Early).Micros);
				}
			});
		});
	}

	void StateTests()
	{
		Run("stock plan: with one line waiting for a step before and one for stock, a transfer waits, unless it goes all at once", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				for (const std::string_view Policy : {"direct", "one"})
				{
					const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}, {World.Desk, 1}})});
					Base::Write(Transfer, Env.Vals({{"move_type", Policy}}));
					const st_id Before = World.MakeMove(Env, World.Output, World.Shelf, 0, 1);
					Base::Write(MoveOfItem(Transfer, World.Product), Env.Vals({{"move_orig_ids", FValue::Ids(&Before, 1)}}));
					Transfer.Related("move_ids").Call(Stock::ConfirmMoves);
					CHECK_EQ(TextIn(MoveOfItem(Transfer, World.Product), "state"), "waiting");
					CHECK_EQ(TextIn(MoveOfItem(Transfer, World.Desk), "state"), "confirmed");
					CHECK_EQ(TextIn(Transfer, "state"), Policy == "one" ? "confirmed" : "waiting");
				}
			});
		});

		Run("stock plan: a transfer that is done is not urgent any more", []
		{
			const FEngineWorld World;
			World.Receive(1);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}})});
				Base::Write(Transfer, Env.Vals({{"priority", "1"}}));
				Transfer.Call(Stock::ReserveTransfer);
				CHECK_EQ(TextIn(Transfer, "priority"), "1");
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(TextIn(Transfer, "state"), "done");
				CHECK_EQ(TextIn(Transfer, "priority"), "0");
			});
		});
	}

	void OrderTests()
	{
		Run("stock plan: stock is held for the urgent line first, then for what is promised first, then for what is planned first", []
		{
			const FEngineWorld World;
			World.Receive(1);
			AsSystem([&](FEnv& Env)
			{
				World.ReserveDeliveriesByHand(Env);
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}, {World.Product, 1}, {World.Product, 1}, {World.Product, 1}})});
				Transfer.Related("move_ids").Call(Stock::ConfirmMoves);
				const std::vector<st_id> Moves = InOrder(Transfer.Related("move_ids"));
				const auto At = [&](size_t Which)
				{ return Env["stock.move"].Browse({Moves.at(Which)}); };
				const auto HeldFor = [&]
				{
					Transfer.Related("move_ids").Call(Stock::UnreserveMoves);
					Transfer.Call(Stock::ReserveTransfer);
					size_t Held = Moves.size();
					for (size_t Which = 0; Which < Moves.size(); ++Which)
					{
						Held = At(Which).Get("quantity").AsFloat() > 0 ? Which : Held;
					}
					return Held;
				};
				Base::Write(At(0), Env.Vals({{"date", FValue(Now().AddDays(5))}}));
				Base::Write(At(1), Env.Vals({{"date", FValue(Now().AddDays(1))}}));
				Base::Write(At(2), Env.Vals({{"date", FValue(Now().AddDays(5))}}));
				Base::Write(At(3), Env.Vals({{"date", FValue(Now().AddDays(5))}}));
				CHECK_EQ(HeldFor(), size_t{1}); // planned first
				Base::Write(At(2), Env.Vals({{"date_deadline", FValue(Now().AddDays(7))}}));
				CHECK_EQ(HeldFor(), size_t{2}); // promised, the others not
				Base::Write(At(0), Env.Vals({{"date_deadline", FValue(Now().AddDays(6))}}));
				CHECK_EQ(HeldFor(), size_t{0}); // promised earlier
				Base::Write(At(3), Env.Vals({{"priority", "1"}}));
				CHECK_EQ(HeldFor(), size_t{3}); // urgent
			});
		});

		Run("stock plan: goods on their way back are held at once, whatever their operation type says", []
		{
			const FEngineWorld World;
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				World.ReserveDeliveriesByHand(Env);
				const FRecordset Sent = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
				Sent.Call(Stock::ConfirmMoves);
				CHECK_EQ(Sent.Get("quantity").AsFloat(), 0.0);
				const FRecordset Back = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Vendors, World.Deliveries, 2)});
				Base::Write(Back, Env.Vals({{"origin_returned_move_id", FValue::Ref(Sent.Id())}}));
				Back.Call(Stock::ConfirmMoves);
				CHECK_EQ(Back.Get("quantity").AsFloat(), 2.0);
			});
		});
	}

	void SplitTests()
	{
		// Odoo's test_action_split_transfer
		Run("stock plan: a transfer split keeps what is ready, and the rest waits on one of its own", []
		{
			const FEngineWorld World;
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 10}, {World.Desk, 3}})});
				CHECK_ERROR("confirmed and not done yet", Transfer.CallDynamic("action_split_transfer"));
				Transfer.Call(Stock::ReserveTransfer);
				Transfer.CallDynamic("action_split_transfer");
				const FRecordset Rest = LeftOverOf(Transfer);
				CHECK_EQ(Rest.Num(), 1);
				CHECK_EQ(Transfer.Related("move_ids").Num(), 1);
				CHECK_EQ(Transfer.Related("move_ids").Get("product_uom_qty").AsFloat(), 4.0);
				CHECK_EQ(Transfer.Related("move_ids").Get("quantity").AsFloat(), 4.0);
				CHECK_EQ(TextIn(Transfer, "state"), "assigned");
				CHECK_EQ(MoveOfItem(Rest, World.Product).Get("product_uom_qty").AsFloat(), 6.0);
				CHECK_EQ(MoveOfItem(Rest, World.Desk).Get("product_uom_qty").AsFloat(), 3.0);
				CHECK_EQ(TextIn(Rest, "state"), "confirmed");
				CHECK_ERROR("all that was asked for is ready", Transfer.CallDynamic("action_split_transfer"));
				CHECK_ERROR("say on the lines how much stays", Rest.CallDynamic("action_split_transfer"));
				Transfer.Call(Stock::ValidateTransfer);
				CHECK_EQ(TextIn(Transfer, "state"), "done");
				CHECK_EQ(LeftOverOf(Transfer).Num(), 1); // nothing was left over a second time
				CHECK_ERROR("confirmed and not done yet", Transfer.CallDynamic("action_split_transfer"));
			});
		});

		Run("stock plan: a transfer with more on a line than was asked for is not split", []
		{
			const FEngineWorld World;
			World.Receive(9);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 5}, {World.Desk, 3}})});
				Transfer.Call(Stock::ReserveTransfer);
				Base::Write(Transfer.Related("move_line_ids"), Env.Vals({{"quantity", 7.0}}));
				CHECK_ERROR("more is on its lines than was asked for", Transfer.CallDynamic("action_split_transfer"));
			});
		});
	}

	void JoinTests()
	{
		// Odoo's test_merge_moves_1
		Run("stock plan: the same goods asked for three times in a transfer are one move, for the first of their days", []
		{
			const FEngineWorld World;
			World.Receive(4);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 3}, {World.Product, 5}, {World.Desk, 2}, {World.Product, 1}})});
				const std::vector<st_id> Moves = InOrder(MoveOfItem(Transfer, World.Product));
				const FDatetimeValue Early = Now().AddDays(-2);
				Base::Write(Env["stock.move"].Browse({Moves.at(1)}), Env.Vals({{"date", FValue(Early)}, {"origin", "SO7"}}));
				Base::Write(Env["stock.move"].Browse({Moves.at(2)}), Env.Vals({{"origin", "SO8"}, {"priority", "1"}}));
				Transfer.CallDynamic("action_confirm");
				const FRecordset One = MoveOfItem(Transfer, World.Product);
				CHECK_EQ(One.Ids(), std::vector<st_id>{Moves.at(0)});
				CHECK_EQ(One.Get("product_uom_qty").AsFloat(), 9.0);
				CHECK_EQ(One.Get("quantity").AsFloat(), 4.0); // what the three held is held still
				CHECK_EQ(TextIn(One, "state"), "partially_available");
				CHECK_EQ(One.Get("date").AsDatetime().Micros, Early.Micros);
				CHECK_EQ(TextIn(One, "origin"), "SO7/SO8");
				CHECK_EQ(TextIn(One, "priority"), "1");
				CHECK_EQ(MoveOfItem(Transfer, World.Desk).Get("product_uom_qty").AsFloat(), 2.0);
				CHECK_EQ(TextIn(Transfer, "state"), "assigned");
			});
		});

		Run("stock plan: goods asked for by lot join those of the same lots, in whatever order they were chosen", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"store_by", "lot"}}));
				std::vector<st_id> Lots;
				for (const char* Name : {"L1", "L2"})
				{
					Lots.push_back(Base::Create(Env["stock.lot"], Env.Vals({{"name", Name}, {"product_id", FValue::Ref(World.Product)}})).Id());
				}
				const std::vector<st_id> Turned{Lots.at(1), Lots.at(0)};
				const std::vector<st_id> Single{Lots.at(0)};
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 3}, {World.Product, 5}, {World.Product, 1}})});
				const std::vector<st_id> Moves = InOrder(Transfer.Related("move_ids"));
				Base::Write(Env["stock.move"].Browse({Moves.at(0)}), Env.Vals({{"restrict_lot_ids", FValue::Ids(Lots)}}));
				Base::Write(Env["stock.move"].Browse({Moves.at(1)}), Env.Vals({{"restrict_lot_ids", FValue::Ids(Turned)}}));
				Base::Write(Env["stock.move"].Browse({Moves.at(2)}), Env.Vals({{"restrict_lot_ids", FValue::Ids(Single)}}));
				Transfer.CallDynamic("action_confirm");
				CHECK_EQ(InOrder(Transfer.Related("move_ids")), (std::vector<st_id>{Moves.at(0), Moves.at(2)}));
				CHECK_EQ(Env["stock.move"].Browse({Moves.at(0)}).Get("product_uom_qty").AsFloat(), 8.0);
			});
		});

		Run("stock plan: goods added to a transfer under way join those there, unless their price, day or words differ", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 3}})});
				Transfer.CallDynamic("action_confirm");
				const auto Add = [&](FVals Extra)
				{
					FVals Values = Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"uom_id", FValue::Ref(World.Units)}, {"product_uom_qty", 2.0}, {"location_id", FValue::Ref(World.Shelf)}, {"location_dest_id", FValue::Ref(World.Customers)}, {"picking_type_id", FValue::Ref(World.Deliveries)}, {"picking_id", FValue::Ref(Transfer.Id())}, {"date", FValue(Now())}});
					for (const std::string_view Field : {"description_picking", "price_unit", "date_deadline"})
					{
						if (Extra.Has(Field))
						{
							Values.Set(Field, Extra.Get(Field));
						}
					}
					Base::Create(Env["stock.move"], Values);
					Transfer.CallDynamic("action_confirm");
				};
				Add(Env.Vals({}));
				CHECK_EQ(Transfer.Related("move_ids").Num(), 1);
				CHECK_EQ(Transfer.Related("move_ids").Get("product_uom_qty").AsFloat(), 5.0);
				Add(Env.Vals({{"description_picking", "The red ones"}}));
				CHECK_EQ(Transfer.Related("move_ids").Num(), 2);
				Add(Env.Vals({{"price_unit", 4.0}}));
				CHECK_EQ(Transfer.Related("move_ids").Num(), 3);
				Add(Env.Vals({{"date_deadline", FValue(Now().AddDays(3))}}));
				CHECK_EQ(Transfer.Related("move_ids").Num(), 4);
			});
		});

		Run("stock plan: goods added on the form of a transfer under way join those there once, also where the same save is sent again", []
		{
			const FEngineWorld World;
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				Id = World.MakeTransfer(Env, {{World.Product, 3}});
				Env["stock.picking"].Browse({Id}).CallDynamic("action_confirm");
				Env.Commit();
			});
			const auto Ask = [&](const std::string& Action, FJsonDoc Body)
			{
				Body["ids"] = FJsonDoc::array({Id});
				return On(World.AsClerk, "stock.picking", Action, Body);
			};
			const FJsonDoc Read = Ask("read", {{"fields", {"scheduled_date"}}, {"stamps", true}}).Body;
			const FJsonDoc Move{{"product_id", World.Product}, {"uom_id", World.Units}, {"product_uom_qty", 5}, {"location_id", World.Shelf}, {"location_dest_id", World.Customers}, {"picking_type_id", World.Deliveries}, {"date", Read.at("records").at(0).at("scheduled_date")}};
			FJsonDoc Save{{"stamps", Read.at("stamps")}};
			Save["values"]["move_ids"] = FJsonDoc::array({FJsonDoc::array({0, 0, Move})});
			for (const int Told : {200, 409})
			{
				CHECK_EQ(Ask("write", Save).Status, Told);
				CHECK_EQ(Ask("call/action_confirm", FJsonDoc::object()).Status, 200);
				AsSystem([&](const FEnv& Env)
				{
					const FRecordset One = Env["stock.picking"].Browse({Id}).Related("move_ids");
					CHECK_EQ(One.Num(), 1);
					CHECK_EQ(One.Get("product_uom_qty").AsFloat(), 8.0);
				});
			}
		});

		Run("stock plan: moves that become one keep the steps before and after them", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 3}, {World.Product, 5}})});
				const std::vector<st_id> Moves = InOrder(Transfer.Related("move_ids"));
				std::vector<st_id> Before;
				for (const st_id Move : Moves)
				{
					const double Quantity = Env["stock.move"].Browse({Move}).Get("product_uom_qty").AsFloat();
					const st_id First = Before.emplace_back(World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, Quantity));
					Base::Write(Env["stock.move"].Browse({Move}), Env.Vals({{"move_orig_ids", FValue::Ids(&First, 1)}}));
				}
				Transfer.CallDynamic("action_confirm");
				const FRecordset One = Transfer.Related("move_ids");
				CHECK_EQ(One.Num(), 1);
				CHECK_EQ(InOrder(One.Related("move_orig_ids")), Before);
				CHECK_EQ(TextIn(One, "state"), "waiting");
				Env["stock.move"].Browse(Before).Call(Stock::FinishMoves, false);
				CHECK_EQ(One.Get("quantity").AsFloat(), 8.0);
				CHECK_EQ(TextIn(One, "state"), "assigned");
			});
		});
	}

	void NumberTests()
	{
		Run("stock plan: a transfer given another operation type gets the next number of that one, and keeps one typed with it", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({World.MakeTransfer(Env, {{World.Product, 1}})});
				const std::string First = TextIn(Transfer, "name");
				CHECK(First.starts_with("HUB/OUT/"));
				Base::Write(Transfer, Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}}));
				CHECK_EQ(TextIn(Transfer, "name"), First); // the same type once more
				Base::Write(Transfer, Env.Vals({{"picking_type_id", FValue::Ref(World.Receipts)}}));
				CHECK(TextIn(Transfer, "name").starts_with("HUB/IN/"));
				CHECK_EQ(TextIn(Transfer, "unique_number"), TextIn(Transfer, "name"));
				Base::Write(Transfer, Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}, {"name", "HUB/OUT/90000"}}));
				CHECK_EQ(TextIn(Transfer, "name"), "HUB/OUT/90000");
			});
		});
	}

	void AppsStockTransferPlanTestsEach()
	{
		DayTests();
		StateTests();
		OrderTests();
		SplitTests();
		JoinTests();
		NumberTests();
	}
} // namespace

extern const FArea AppsStockTransferPlanTests;
constinit const FArea AppsStockTransferPlanTests("stock plan", {}, AppsStockTransferPlanTestsEach);
