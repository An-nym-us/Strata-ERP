// The next step of goods that one line of a transfer put on several shelves or in several packages: each shelf and each kind of
// package goes its own way, and every step takes the goods that are its own.
#include "Harness.h"
#include "StockChainWorld.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockChainWorld;

namespace
{
	// Goods put down: where, how many, and in which package.
	struct FPutDown
	{
		st_id Place = 0;
		double Quantity = 0;
		st_id Package = 0;
	};

	// A warehouse with shelves inside its stock and halls outside it, that push rules bring goods to.
	struct FShelfWorld : FChainWorld
	{
		st_id ShelfA = 0, ShelfB = 0, ShelfC = 0, Hall = 0, Cold = 0, Front = 0, Inside = 0; // Cold and Front lie in Hall

		FShelfWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Hub = Env["stock.warehouse"].Browse({Warehouse});
				Inside = Hub.Related("int_type_id").Id();
				Base::Write(Hub.Related("int_type_id"), Env.Vals({{"active", true}})); // in use only with several locations
				ShelfA = MakePlace(Env, "Shelf A");
				ShelfB = MakePlace(Env, "Shelf B");
				ShelfC = MakePlace(Env, "Shelf C");
				Hall = MakePlace(Env, "Hall");
				Cold = MakePlace(Env, "Cold");
				Front = MakePlace(Env, "Front");
				Base::Write(Env["stock.location"].Browse({Hall}), Env.Vals({{"location_id", Hub.Get("view_location_id")}}));
				Base::Write(Env["stock.location"].Browse({Cold, Front}), Env.Vals({{"location_id", FValue::Ref(Hall)}}));
				Env.Commit();
			});
		}
		FShelfWorld(const FShelfWorld&) = delete;
		FShelfWorld& operator=(const FShelfWorld&) = delete;
		FShelfWorld(FShelfWorld&&) = delete;
		FShelfWorld& operator=(FShelfWorld&&) = delete;
		~FShelfWorld() = default;

		// What is put on a shelf there goes to that hall.
		void Push(const FEnv& Env, const std::vector<std::pair<st_id, st_id>>& Ways) const
		{
			for (const auto& [From, To] : Ways)
			{
				AddRoute(Env, {{From, To, Inside, "make_to_order"}}, "push");
			}
		}
		// A receipt whose goods are put down so, confirmed and not done.
		[[nodiscard]] FRecordset Receive(const FEnv& Env, const std::vector<FPutDown>& Goods) const
		{
			double All = 0;
			for (const FPutDown& One : Goods)
			{
				All += One.Quantity;
			}
			const FRecordset Receipt = MoveOf(Env, Announce(Env, All));
			Base::Unlink(Receipt.Related("move_line_ids"));
			for (const FPutDown& One : Goods)
			{
				Base::Write(MakeLine(Env, Receipt, Vendors, One.Quantity), Env.Vals({{"location_dest_id", FValue::Ref(One.Place)}, {"result_package_id", (One.Package != 0) ? FValue::Ref(One.Package) : FValue()}}));
			}
			return Receipt;
		}
		[[nodiscard]] FRecordset Received(const FEnv& Env, const std::vector<FPutDown>& Goods) const
		{
			FRecordset Receipt = Receive(Env, Goods);
			Receipt.Call(Stock::FinishMoves, false);
			return Receipt;
		}
		[[nodiscard]] std::pair<double, double> At(const FEnv& Env, st_id Place) const
		{
			return OnShelf(Env, Place, Product);
		}
		// A box of a type whose goods go to the hall, whatever lies beside it.
		[[nodiscard]] st_id BoxFor(const FEnv& Env, st_id To) const
		{
			const FRecordset Route = Base::Create(Env["stock.route"], Env.Vals({{"name", "By the box"}, {"sequence", 5}, {"package_type_selectable", true}, {"company_id", FValue::Ref(Company)}}));
			Base::Create(Env["stock.rule"], Env.Vals({{"name", "Boxes"}, {"action", "push"}, {"location_src_id", FValue::Ref(Shelf)}, {"location_dest_id", FValue::Ref(To)}, {"picking_type_id", FValue::Ref(Inside)}, {"route_id", FValue::Ref(Route.Id())}, {"company_id", FValue::Ref(Company)}}));
			const st_id Way = Route.Id();
			const st_id Type = Base::Create(Env["stock.package.type"], Env.Vals({{"name", "Cool box"}, {"route_ids", FValue::Ids(&Way, 1)}})).Id();
			return Base::Create(Env["stock.package"], Env.Vals({{"package_type_id", FValue::Ref(Type)}, {"company_id", FValue::Ref(Company)}})).Id();
		}
	};

	// The open steps after the move that bring goods to that place.
	FRecordset StepTo(const FRecordset& Move, st_id Place)
	{
		return Move.Related("move_dest_ids").Filtered([&](const FRecordset& Step)
		{ return Step.Related("location_dest_id").Id() == Place && StateOf(Step) != "cancel"; });
	}
	// What the step holds, and that all of it is from there.
	double HoldsFrom(const FRecordset& Step, st_id Place)
	{
		double Held = 0;
		for (const FRecordset&& Line : Step.Related("move_line_ids"))
		{
			CHECK_EQ(Line.Related("location_id").Id(), Place);
			Held += NumberOf(Line, "quantity");
		}
		return Held;
	}

	void ShelfTests()
	{
		Run("shelf steps: goods of one line put on several shelves each go on by the rule of their shelf, and those of a shelf without one stay", []
		{
			const FShelfWorld World;
			AsSystem([&](FEnv& Env)
			{
				World.Push(Env, {{World.ShelfA, World.Cold}, {World.ShelfB, World.Front}});
				const FRecordset Receipt = World.Received(Env, {{.Place = World.ShelfA, .Quantity = 5}, {.Place = World.ShelfB, .Quantity = 3}, {.Place = World.ShelfC, .Quantity = 2}});
				CHECK_EQ(Receipt.Related("move_dest_ids").Num(), 2U);
				const FRecordset ToCold = StepTo(Receipt, World.Cold);
				const FRecordset ToFront = StepTo(Receipt, World.Front);
				CHECK_EQ(NumberOf(ToCold, "product_uom_qty"), 5.0);
				CHECK_EQ(NumberOf(ToFront, "product_uom_qty"), 3.0);
				CHECK_EQ(ToCold.Related("location_id").Id(), World.ShelfA);
				CHECK_EQ(StateOf(ToCold) + " " + StateOf(ToFront), "assigned assigned");
				CHECK_EQ(HoldsFrom(ToCold, World.ShelfA), 5.0);
				CHECK_EQ(HoldsFrom(ToFront, World.ShelfB), 3.0);
				CheckStockHolds(Env);
				ToCold.Call(Stock::FinishMoves, false);
				ToFront.Call(Stock::FinishMoves, false);
				CHECK_EQ(Receipt.Related("move_dest_ids").Num(), 2U); // what stays on Shelf C is nobody's to take on
				CHECK(World.At(Env, World.Cold) == std::make_pair(5.0, 0.0));
				CHECK(World.At(Env, World.Front) == std::make_pair(3.0, 0.0));
				CHECK(World.At(Env, World.ShelfC) == std::make_pair(2.0, 0.0));
				CheckStockHolds(Env);
			});
		});
		Run("shelf steps: one rule for the place around the shelves takes all of them on in one step", []
		{
			const FShelfWorld World;
			AsSystem([&](FEnv& Env)
			{
				World.Push(Env, {{World.Shelf, World.Cold}});
				const FRecordset Receipt = World.Received(Env, {{.Place = World.ShelfA, .Quantity = 6}, {.Place = World.ShelfB, .Quantity = 4}});
				const FRecordset Step = Receipt.Related("move_dest_ids");
				CHECK_EQ(Step.Num(), 1U);
				CHECK_EQ(NumberOf(Step, "product_uom_qty"), 10.0);
				CHECK_EQ(Step.Related("location_id").Id(), World.Shelf);
				CHECK_EQ(NumberOf(Step, "quantity"), 10.0);
				CheckStockHolds(Env);
			});
		});
		Run("shelf steps: a shelf's own rule goes before that of the place around it, and neither step takes the other's goods, held again too", []
		{
			const FShelfWorld World;
			AsSystem([&](FEnv& Env)
			{
				World.Push(Env, {{World.Shelf, World.Front}, {World.ShelfB, World.Cold}});
				const FRecordset Receipt = World.Received(Env, {{.Place = World.ShelfA, .Quantity = 6}, {.Place = World.ShelfB, .Quantity = 4}});
				const FRecordset ToCold = StepTo(Receipt, World.Cold);
				const FRecordset ToFront = StepTo(Receipt, World.Front);
				CHECK_EQ(HoldsFrom(ToFront, World.ShelfA), 6.0);
				CHECK_EQ(HoldsFrom(ToCold, World.ShelfB), 4.0);
				// Let go of by both and held again, the wider one first: it asks for more than its own shelf has, and is not given it.
				(ToCold | ToFront).Call(Stock::UnreserveMoves);
				Base::Write(ToFront, Env.Vals({{"product_uom_qty", FValue(8.0)}}));
				ToFront.Call(Stock::ReserveMoves);
				ToCold.Call(Stock::ReserveMoves);
				CHECK_EQ(HoldsFrom(ToFront, World.ShelfA), 6.0);
				CHECK_EQ(HoldsFrom(ToCold, World.ShelfB), 4.0);
				CheckStockHolds(Env);
			});
		});
		Run("shelf steps: a step never holds goods that lie at its start and that its rule does not take on, unless its rule is gone", []
		{
			const FShelfWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Box = World.BoxFor(Env, World.Cold);
				const FRecordset Receipt = World.Received(Env, {{.Place = World.Shelf, .Quantity = 4}, {.Place = World.Shelf, .Quantity = 6, .Package = Box}});
				const FRecordset Step = StepTo(Receipt, World.Cold);
				Step.Call(Stock::UnreserveMoves);
				Base::Write(Step, Env.Vals({{"product_uom_qty", FValue(8.0)}}));
				Step.Call(Stock::ReserveMoves);
				CHECK_EQ(NumberOf(Step, "quantity"), 6.0); // the four loose ones stay where they are
				CHECK_EQ(Step.Related("move_line_ids").Related("package_id").Id(), Box);
				// Once nobody can say any more what was whose, whatever was brought is taken.
				Base::Write(Step.Related("rule_id"), Env.Vals({{"active", false}}));
				Step.Call(Stock::ReserveMoves);
				CHECK_EQ(NumberOf(Step, "quantity"), 8.0);
				CheckStockHolds(Env);
			});
		});
		Run("shelf steps: what is scrapped on one shelf is asked for less by that shelf's step alone", []
		{
			const FShelfWorld World;
			AsSystem([&](FEnv& Env)
			{
				World.Push(Env, {{World.ShelfA, World.Cold}, {World.ShelfB, World.Front}});
				const FRecordset Receipt = World.Received(Env, {{.Place = World.ShelfA, .Quantity = 5}, {.Place = World.ShelfB, .Quantity = 3}, {.Place = World.ShelfC, .Quantity = 2}});
				const auto Scrap = [&](st_id Place)
				{
					const FRecordset Move = MoveOf(Env, World.MakeMove(Env, Place, Env.Ref("stock.stock_location_inventory").Id(), 0, 1));
					FEngineWorld::MakeLine(Env, Move, Place, 1);
					Move.Call(Stock::FinishMoves, false);
				};
				const auto Asked = [&]
				{ return std::make_pair(NumberOf(StepTo(Receipt, World.Cold), "product_uom_qty"), NumberOf(StepTo(Receipt, World.Front), "product_uom_qty")); };
				Scrap(World.ShelfA);
				CHECK(Asked() == std::make_pair(4.0, 3.0));
				Scrap(World.ShelfB);
				CHECK(Asked() == std::make_pair(4.0, 2.0));
				Scrap(World.ShelfC);
				CHECK(Asked() == std::make_pair(4.0, 2.0));
				CHECK_EQ(HoldsFrom(StepTo(Receipt, World.Cold), World.ShelfA), 4.0);
				CheckStockHolds(Env);
			});
		});
		Run("shelf steps: what waits further on for the whole of it waits for every step", []
		{
			const FShelfWorld World;
			AsSystem([&](FEnv& Env)
			{
				World.Push(Env, {{World.ShelfA, World.Cold}, {World.ShelfB, World.Front}});
				const FRecordset Receipt = World.Receive(Env, {{.Place = World.ShelfA, .Quantity = 6}, {.Place = World.ShelfB, .Quantity = 4}});
				const FRecordset Sent = MoveOf(Env, World.MakeMove(Env, World.Hall, World.Customers, World.Deliveries, 10));
				Base::Write(Sent, Env.Vals({{"procure_method", "make_to_order"}, {"move_orig_ids", FValue::Ids(Receipt)}}));
				Sent.Call(Stock::ConfirmMoves);
				Receipt.Call(Stock::FinishMoves, false);
				const FRecordset Steps = StepTo(Receipt, World.Cold) | StepTo(Receipt, World.Front);
				CHECK_EQ(Steps.Num(), 2U);
				CHECK((Sent.Related("move_orig_ids") - Steps).IsEmpty() && (Steps - Sent.Related("move_orig_ids")).IsEmpty());
				CHECK_EQ(StateOf(Sent), "waiting");
				Steps.Call(Stock::FinishMoves, false);
				CHECK_EQ(StateOf(Sent), "assigned");
				CHECK_EQ(NumberOf(Sent, "quantity"), 10.0);
				CheckStockHolds(Env);
			});
		});
	}

	void PackageTests()
	{
		Run("shelf steps: a kind of package brings its own route: the box goes its way, also inside another package, and loose goods stay or go theirs", []
		{
			const FShelfWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Box = World.BoxFor(Env, World.Cold);
				const FRecordset Alone = World.Received(Env, {{.Place = World.Shelf, .Quantity = 4}, {.Place = World.Shelf, .Quantity = 6, .Package = Box}});
				CHECK_EQ(Alone.Related("move_dest_ids").Num(), 1U);
				const FRecordset Boxed = StepTo(Alone, World.Cold);
				CHECK_EQ(NumberOf(Boxed, "product_uom_qty"), 6.0);
				CHECK_EQ(Boxed.Related("move_line_ids").Related("package_id").Id(), Box);
				Boxed.Call(Stock::FinishMoves, false);
				CHECK(World.At(Env, World.Cold) == std::make_pair(6.0, 0.0));
				// With a rule of the warehouse's for whatever comes, the box still goes its own way.
				World.Push(Env, {{World.Shelf, World.Front}});
				const st_id Plain = Base::Create(Env["stock.package"], Env.Vals({{"company_id", FValue::Ref(World.Company)}})).Id();
				const st_id Crate = Base::Create(Env["stock.package"], Env.Vals({{"package_type_id", Env["stock.package"].Browse({Box}).Get("package_type_id")}, {"company_id", FValue::Ref(World.Company)}})).Id();
				Base::Write(Env["stock.package"].Browse({Plain}), Env.Vals({{"parent_package_id", FValue::Ref(Crate)}}));
				const FRecordset Both = World.Received(Env, {{.Place = World.Shelf, .Quantity = 3}, {.Place = World.Shelf, .Quantity = 2, .Package = Plain}});
				const FRecordset NotBoxed = StepTo(Both, World.Front);
				CHECK_EQ(NumberOf(NotBoxed, "product_uom_qty"), 3.0);
				CHECK(NotBoxed.Related("move_line_ids").Related("package_id").IsEmpty());
				CHECK_EQ(NumberOf(NotBoxed, "quantity"), 3.0);
				CHECK_EQ(NumberOf(StepTo(Both, World.Cold), "quantity"), 2.0);
				CHECK_EQ(StepTo(Both, World.Cold).Related("move_line_ids").Related("package_id").Id(), Plain);
				CheckStockHolds(Env);
			});
		});
	}

	void AppsStockShelfStepTestsEach()
	{
		ShelfTests();
		PackageTests();
	}
} // namespace

extern const FArea AppsStockShelfStepTests;
constinit const FArea AppsStockShelfStepTests("shelf steps", {}, AppsStockShelfStepTestsEach);
