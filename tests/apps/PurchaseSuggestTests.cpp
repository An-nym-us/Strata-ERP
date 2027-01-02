// The window that suggests a replenishment rule's limits: how much customers take in a day over each period, the limits that
// follow, what saving keeps, and who may look.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "StockChainWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

using namespace Strata;
using namespace PurchaseWorld;

namespace
{
	constexpr TMethod<FVals()> Suggest{"action_replenishment_info"};
	constexpr TMethod<void()> ChangePeriod{"_onchange_period"};
	constexpr TMethod<bool()> Save{"action_save"};

	double Figure(const FRecordset& Record, std::string_view Field)
	{
		return Record.Get(Field).AsFloat();
	}
	bool IsNear(double One, double Other) noexcept
	{
		return std::abs(One - Other) < 1e-6;
	}
	st_id MakeRule(const FPurchaseWorld& World, double Least, double Most)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"is_storable", true}}));
			Env.Commit();
		});
		return FPurchaseWorld::Make("stock.warehouse.orderpoint", {{"product_id", FValue::Ref(World.Product)}, {"warehouse_id", FValue::Ref(World.Warehouse)}, {"product_min_qty", FValue(Least)}, {"product_max_qty", FValue(Most)}, {"trigger", "manual"}});
	}
	FRecordset Moved(const FPurchaseWorld& World, const FEnv& Env, st_id From, st_id To, double Quantity, const FDatetimeValue& When)
	{
		const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, From, To, 0, Quantity)});
		Move.Call(Stock::ConfirmMoves);
		Base::Write(Move, Env.Vals({{"date", FValue(When)}}));
		return Move;
	}
	FRecordset WindowOf(const FRecordset& Rule)
	{
		return Rule.Env()["stock.replenishment.info"].Browse({Rule.Call(Suggest).Get("res_id").AsInt()});
	}
	// How much is asked for in a day, by a period and a percentage chosen in a window.
	double DemandOver(const FRecordset& Window, std::string_view Period, int64_t Percent = 100)
	{
		Base::Write(Window, Window.Env().Vals({{"based_on", Period}, {"percent_factor", FValue(Percent)}}));
		Window.Call(ChangePeriod);
		return Figure(Window, "daily_demand");
	}

	void LimitTests()
	{
		Run("purchase suggestions: a rule's limits last as long at the new demand as they did at the old, and saving keeps them", []
		{
			const FPurchaseWorld World;
			World.Receive(100);
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"delay", 5}});
			const st_id Id = MakeRule(World, 5, 8);
			AsSystem([&](FEnv& Env)
			{
				Moved(World, Env, World.Shelf, World.Customers, 30, Now().AddDays(-3));
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
				const FRecordset Window = WindowOf(Rule);
				CHECK(IsNear(Figure(Window, "daily_demand"), 1.0));
				CHECK(IsNear(Figure(Window, "cover_days"), 5.0));
				CHECK(IsNear(Figure(Window, "frequency_days"), 3.0));
				CHECK_EQ(Figure(Window, "lead_days"), 5.0);
				CHECK_EQ(Window.Get("cover").AsStr(), "just");
				CHECK_EQ(Figure(Window, "product_min_qty"), 5.0);
				CHECK_EQ(Figure(Window, "product_max_qty"), 8.0);
				CHECK(IsNear(DemandOver(Window, "one_month", 200), 2.0));
				CHECK_EQ(Figure(Window, "product_min_qty"), 10.0);
				CHECK_EQ(Figure(Window, "product_max_qty"), 16.0);
				CHECK(IsNear(DemandOver(Window, "one_week"), 30.0 / 7));
				CHECK_EQ(Figure(Window, "product_min_qty"), 21.4);
				CHECK_EQ(Figure(Window, "product_max_qty"), 34.3);
				Base::Write(Window, Env.Vals({{"daily_demand", 2.0}, {"cover_days", 4.0}, {"frequency_days", 10.0}})); // typed by hand
				CHECK_EQ(Window.Get("cover").AsStr(), "short");
				CHECK_EQ(Rule.Get("product_min_qty").AsFloat(), 5.0); // nothing is changed yet
				Window.Call(Save);
				CHECK_EQ(Rule.Get("product_min_qty").AsFloat(), 8.0);
				CHECK_EQ(Rule.Get("product_max_qty").AsFloat(), 28.0);
				CHECK_EQ(Rule.Get("min_max_based_on").AsStr(), "one_week");
				const FRecordset Again = WindowOf(Rule);
				CHECK_EQ(Again.Get("based_on").AsStr(), "one_week");
				CHECK(IsNear(Figure(Again, "cover_days"), 8.0 / (30.0 / 7)));
				CHECK_ERROR("cannot be less than nothing", Env.Atomic([&]
				{ Base::Write(Again, Env.Vals({{"cover_days", -1.0}})); }));
			});
		});

		Run("purchase suggestions: a rule nobody asks anything of keeps its limits", []
		{
			const FPurchaseWorld World;
			const st_id Id = MakeRule(World, 5, 8);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
				const FRecordset Window = WindowOf(Rule);
				CHECK_EQ(Figure(Window, "daily_demand"), 0.0);
				Window.Call(Save);
				CHECK_EQ(Rule.Get("product_min_qty").AsFloat(), 5.0);
				CHECK_EQ(Rule.Get("product_max_qty").AsFloat(), 8.0);
			});
		});
	}

	void DemandTests()
	{
		Run("purchase suggestions: what customers bring back is taken off, and neither drafts nor other goods nor what came in count", []
		{
			const FPurchaseWorld World;
			World.Receive(100);
			World.Receive(50, World.Desk);
			const st_id Id = MakeRule(World, 0, 0);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rule = Env["stock.warehouse.orderpoint"].Browse({Id});
				const FDatetimeValue Lately = Now().AddDays(-2);
				Moved(World, Env, World.Shelf, World.Customers, 28, Lately);
				Moved(World, Env, World.Customers, World.Shelf, 7, Lately);
				Moved(World, Env, World.Vendors, World.Shelf, 500, Lately);
				Moved(World, Env, World.Shelf, World.Customers, 900, Now().AddDays(-9)); // before the week
				Moved(World, Env, World.Shelf, World.Customers, 900, Now().AddDays(2));  // still to come
				Moved(World, Env, World.Shelf, World.Customers, 900, Lately).Call(Stock::CancelMoves);
				Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 900)}), Env.Vals({{"date", FValue(Lately)}}));
				Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 40, 0, World.Desk)}).Call(Stock::ConfirmMoves);
				const FRecordset Window = WindowOf(Rule);
				CHECK(IsNear(DemandOver(Window, "one_week"), 3.0));
				CHECK(IsNear(DemandOver(Window, "one_week", 0), 0.0));
				CHECK(IsNear(DemandOver(Window, "one_month"), 921.0 / 30));
				Moved(World, Env, World.Customers, World.Shelf, 50, Lately);
				CHECK_EQ(DemandOver(Window, "one_week"), 0.0); // more came back than went out
			});
		});

		Run("purchase suggestions: last year's periods are whole months, from the first of this one a year ago", []
		{
			using namespace std::chrono;
			const FPurchaseWorld World;
			World.Receive(9000);
			const st_id Id = MakeRule(World, 0, 0);
			AsSystem([&](FEnv& Env)
			{
				const year_month_day Today{floor<FDays>(system_clock::now())};
				const auto Begin = [&](int Later) // so many months after this one was, a year ago
				{
					const int Month = NumberAs<int>(static_cast<unsigned>(Today.month())) - 1 + Later;
					return FDatetimeValue::Of(static_cast<int>(Today.year()) - 1 + (Month / 12), (Month % 12) + 1, 1);
				};
				const auto DaysOf = [&](int First, int Next)
				{ return NumberCutTo<double>(Begin(Next).Date() - Begin(First).Date()); };
				Moved(World, Env, World.Shelf, World.Customers, DaysOf(0, 1), Begin(0));
				Moved(World, Env, World.Shelf, World.Customers, 2 * DaysOf(1, 2), Begin(1));
				Moved(World, Env, World.Shelf, World.Customers, 3 * DaysOf(2, 3), Begin(3).AddSeconds(-1));
				Moved(World, Env, World.Shelf, World.Customers, 5000, Begin(3));
				Moved(World, Env, World.Shelf, World.Customers, 1000, Begin(0).AddSeconds(-1));
				const FRecordset Window = WindowOf(Env["stock.warehouse.orderpoint"].Browse({Id}));
				CHECK(IsNear(DemandOver(Window, "last_year"), 1.0));
				CHECK(IsNear(DemandOver(Window, "last_year_2"), 2.0));
				CHECK(IsNear(DemandOver(Window, "last_year_3"), 3.0));
				CHECK(IsNear(DemandOver(Window, "last_year_quarter"), (DaysOf(0, 1) + (2 * DaysOf(1, 2)) + (3 * DaysOf(2, 3))) / DaysOf(0, 3)));
				Moved(World, Env, World.Shelf, World.Customers, 365, Now().AddDays(-100));
				const double Year = DemandOver(Window, "one_year");
				CHECK(Year > 10.0); // the months above are within a year but for their first days
				CHECK_EQ(DemandOver(Window, "three_months"), 0.0);
			});
		});
	}

	void RightsTests()
	{
		Run("purchase suggestions: only whoever may change a rule opens its window, and none names another's rule in it", []
		{
			const FPurchaseWorld World;
			const st_id Id = MakeRule(World, 5, 8);
			const FJsonDoc Ask{{"ids", {Id}}, {"args", FJsonDoc::array()}};
			CHECK(On(World.AsOutsider, "stock.warehouse.orderpoint", "call/action_replenishment_info", Ask).Status >= 400);
			const FRemote Opened = On(World.AsBuyer, "stock.warehouse.orderpoint", "call/action_replenishment_info", Ask);
			CHECK_EQ(Opened.Status, 200);
			const st_id Window = Opened.Body.at("result").at("res_id").get<st_id>();
			const st_id Far = StockChainWorld::FChainWorld::MakeOtherWarehouse(World.South);
			st_id Theirs = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id House = Env["stock.location"].Browse({Far}).Related("warehouse_id").Id();
				Theirs = Base::Create(Env["stock.warehouse.orderpoint"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"warehouse_id", FValue::Ref(House)}})).Id();
				Env.Commit();
			});
			CHECK(On(World.AsBuyer, "stock.replenishment.info", "create", FJsonDoc{{"values", {{"orderpoint_id", Theirs}}}}).Status >= 400);
			CHECK(On(World.AsBuyer, "stock.replenishment.info", "write", FJsonDoc{{"ids", {Window}}, {"values", {{"orderpoint_id", Theirs}}}}).Status >= 400);
			const FRemote Named = On(World.AsBuyer, "stock.replenishment.info", "onchange", FJsonDoc{{"id", Window}, {"values", {{"orderpoint_id", Theirs}, {"based_on", "one_week"}}}, {"field", "based_on"}});
			CHECK(Named.Status == 403 || Named.Status == 404 || Named.Status == 422);
			CHECK(On(World.AsOutsider, "stock.replenishment.info", "call/action_save", FJsonDoc{{"ids", {Window}}, {"args", FJsonDoc::array()}}).Status >= 400);
			CHECK_EQ(On(World.AsBuyer, "stock.replenishment.info", "call/action_save", FJsonDoc{{"ids", {Window}}, {"args", FJsonDoc::array()}}).Status, 200);
		});
	}

	void PurchaseSuggestTestsEach()
	{
		LimitTests();
		DemandTests();
		RightsTests();
	}
} // namespace

extern const FArea AppsPurchaseSuggestTests;
constinit const FArea AppsPurchaseSuggestTests("purchase suggestions", {}, PurchaseSuggestTestsEach);
