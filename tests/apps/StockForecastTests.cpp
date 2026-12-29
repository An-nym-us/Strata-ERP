// The forecast of a product (StockForecast.cpp): what is there, what comes and goes on which day, when it runs out, for one
// warehouse or all, on the days of whoever asks, and for nobody else.
#include "StockCountWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/StockWorld.h"

#include <cstddef>
#include <string>

using namespace Strata;
using namespace StockCountWorld;

namespace
{
	struct FForecastWorld : FCountWorld
	{
		FForecastWorld() = default;
		FForecastWorld(const FForecastWorld&) = delete;
		FForecastWorld& operator=(const FForecastWorld&) = delete;
		FForecastWorld(FForecastWorld&&) = delete;
		FForecastWorld& operator=(FForecastWorld&&) = delete;
		~FForecastWorld() = default;

		// A confirmed move of a product (the lamp when none) planned so many days from now.
		void Plan(st_id From, st_id To, double Quantity, int Days, st_id Item = 0, bool bConfirm = true) const
		{
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Move = Env["stock.move"].Browse({MakeMove(Env, From, To, 0, Quantity, 0, Item)});
				Base::Write(Move, Env.Vals({{"date", FValue(Now().AddSeconds(86400.0 * Days))}}));
				if (bConfirm)
				{
					Move.Call(Stock::ConfirmMoves);
				}
				Env.Commit();
			});
		}
		// The forecast behind the product's button; 0 when it is refused.
		static st_id Open(const Server::FHeaders& Who, st_id Item, const FJsonDoc& Context = FJsonDoc::object())
		{
			const FRemote Answer = On(Who, "product.product", "call/action_product_forecast_report", FJsonDoc{{"ids", {Item}}, {"context", Context}});
			if (Answer.Status != 200)
			{
				return 0;
			}
			CHECK_EQ(Answer.Body["result"].value("res_model", std::string()), "stock.forecast");
			return Answer.Body["result"].value("res_id", st_id{0});
		}
		static FJsonDoc Of(const Server::FHeaders& Who, st_id Forecast, const char* Field)
		{
			return Read(Who, "stock.forecast", Forecast, Field);
		}
		// The days on which something comes or goes, as "+2:4-1=8" (two days from today four come, one goes, eight are left).
		static std::string Changes(st_id Forecast)
		{
			std::string All;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset One = Env["stock.forecast"].Browse({Forecast});
				const FDateValue First = One.Related("line_ids")[0].Get("date").AsDate();
				const auto Whole = [](const FRecordset& Day, const char* Field)
				{ return std::to_string(static_cast<int>(Day.Get(Field).AsFloat())); };
				for (const FRecordset&& Day : One.Related("change_ids"))
				{
					All += (All.empty() ? "+" : " +") + std::to_string(Day.Get("date").AsDate() - First) + ":" + Whole(Day, "incoming_qty") + "-" + Whole(Day, "outgoing_qty") + "=" + Whole(Day, "balance");
				}
			});
			return All;
		}
	};

	void DayTests()
	{
		Run("stock forecast: what comes and goes by day, late moves today, and the day it runs out", []
		{
			const FForecastWorld World;
			World.Receive(5);
			World.Plan(World.Shelf, World.Customers, 2, -3);
			World.Plan(World.Shelf, World.Customers, 3, 4);
			World.Plan(World.Shelf, World.Customers, 1, 6);
			World.Plan(World.Vendors, World.Shelf, 10, 6);
			World.Plan(World.Vendors, World.Shelf, 7, 45);
			World.Plan(World.Shelf, World.Output, 1, 2);               // inside the warehouse: neither
			World.Plan(World.Vendors, World.Shelf, 50, 3, 0, false);   // a draft
			World.Plan(World.Vendors, World.Shelf, 60, 3, World.Desk); // another product
			const st_id Forecast = FForecastWorld::Open(World.AsClerk, World.Product);
			CHECK_EQ(FForecastWorld::Changes(Forecast), "+0:0-2=3 +4:0-3=0 +6:10-1=9");
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "display_name"), FCountWorld::Read(World.AsClerk, "product.product", World.Product, "display_name"));
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "quantity_on_hand"), FJsonDoc(5.0));
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "incoming_qty"), FJsonDoc(17.0));
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "outgoing_qty"), FJsonDoc(6.0));
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "virtual_available"), FJsonDoc(16.0));
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "virtual_available"), FCountWorld::Read(World.AsClerk, "product.product", World.Product, "virtual_available"));
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "lowest_quantity"), FJsonDoc(0.0));
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "runs_out_on"), FJsonDoc((Today() + 4).ToString()));
			const FJsonDoc Bars = FForecastWorld::Of(World.AsClerk, Forecast, "bars");
			CHECK_EQ(Bars.size(), size_t{31}); // today and thirty days
			CHECK_EQ(Bars.at(3).value("tone", std::string()), "info");
			CHECK_EQ(Bars.at(4).value("tone", std::string()), "warning");
			CHECK_EQ(Bars.at(30).value("value", 0.0), 9.0);

			// Further ahead, asked again on the same page.
			World.Plan(World.Shelf, World.Customers, 12, 7);
			CHECK_EQ(FCountWorld::Write(World.AsClerk, "stock.forecast", Forecast, {{"days_ahead", "90"}}), "");
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.forecast", Forecast, "action_forecast"), "");
			CHECK_EQ(FForecastWorld::Changes(Forecast), "+0:0-2=3 +4:0-3=0 +6:10-1=9 +7:0-12=-3 +45:7-0=4");
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "lowest_quantity"), FJsonDoc(-3.0));
			const FJsonDoc Longer = FForecastWorld::Of(World.AsClerk, Forecast, "bars");
			CHECK_EQ(Longer.size(), size_t{31}); // three days in one, the least of them shown
			CHECK_EQ(Longer.at(1).value("value", 1.0), 0.0);
			CHECK_EQ(Longer.at(2).value("tone", std::string()), "danger");
			CHECK_EQ(Longer.at(30).value("value", 0.0), 4.0);
		});

		Run("stock forecast: nothing there has run out today, plenty never does, and other units are the product's own", []
		{
			const FForecastWorld World;
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, FForecastWorld::Open(World.AsClerk, World.Desk), "runs_out_on"), FJsonDoc(Today().ToString()));
			World.Receive(30);
			AsSystem([&](FEnv& Env)
			{
				const st_id Dozen = Env.Ref("stock.uom_dozens").Id();
				Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 2, Dozen)}).Call(Stock::ConfirmMoves);
				Env.Commit();
			});
			const st_id Forecast = FForecastWorld::Open(World.AsClerk, World.Product);
			CHECK_EQ(FForecastWorld::Changes(Forecast), "+0:0-24=6");
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "runs_out_on"), FJsonDoc(nullptr));
		});

		Run("stock forecast: what is not counted has none, and its button is not shown", []
		{
			const FForecastWorld World;
			const st_id Screws = FLocationWorld::Make("product.product", {{"name", "Screws"}, {"store_by", "untracked"}});
			CHECK(Has(On(World.AsClerk, "product.product", "call/action_product_forecast_report", FJsonDoc{{"ids", {Screws}}}).Body.dump(), "Screws is not counted"));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "product.product", Screws, "counts_stock"), FJsonDoc(false));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "product.product", World.Product, "counts_stock"), FJsonDoc(true));
			const std::string Form = FLocationWorld::Screen(World.AsClerk, "product.product", "form");
			const size_t Button = Form.find("action_product_forecast_report");
			CHECK(Button != std::string::npos && Has(Form.substr(Button, 200), "not counts_stock"));
		});

		Run("stock forecast: a move is on the day it is where its reader is", []
		{
			const FForecastWorld World;
			World.Receive(5);
			World.Plan(World.Shelf, World.Customers, 2, 2);
			for (const char* Zone : {"Pacific/Kiritimati", "Pacific/Pago_Pago"}) // fourteen hours before UTC and eleven behind it: at any moment one of them has another day
			{
				CHECK_EQ(FForecastWorld::Changes(FForecastWorld::Open(World.AsClerk, World.Product, {{"tz", Zone}})), "+2:0-2=3");
			}
			CHECK_EQ(FForecastWorld::Open(World.AsClerk, World.Product, {{"tz", "Mars/Olympus"}}), st_id{0});
		});
	}

	void ReaderTests()
	{
		Run("stock forecast: one warehouse or all of them, never another company's, and only of one's own", []
		{
			const FForecastWorld World;
			const st_id Far = FEngineWorld::MakeOtherWarehouse();
			const st_id Away = FEngineWorld::MakeOtherWarehouse(World.South);
			World.Receive(5);
			World.Receive(2, 0, Far);
			World.ReceiveSouth(40, Away);
			World.Plan(World.Shelf, Far, 3, 1);
			const st_id Forecast = FForecastWorld::Open(World.AsClerk, World.Product);
			CHECK_EQ(FForecastWorld::Of(World.AsClerk, Forecast, "quantity_on_hand"), FJsonDoc(7.0));
			CHECK_EQ(FForecastWorld::Changes(Forecast), ""); // from one to the other: nothing for both together
			CHECK_EQ(FCountWorld::Write(World.AsClerk, "stock.forecast", Forecast, {{"warehouse_id", World.Warehouse}}), "");
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.forecast", Forecast, "action_forecast"), "");
			CHECK_EQ(FForecastWorld::Changes(Forecast), "+1:0-3=2");
			CHECK_EQ(FForecastWorld::Changes(FForecastWorld::Open(World.AsClerk, World.Product, {{"warehouse_id", World.Warehouse}})), "+1:0-3=2");
			st_id AwayHouse = 0;
			AsSystem([&](FEnv& Env)
			{ AwayHouse = Env["stock.location"].Browse({Away}).Related("warehouse_id").Id(); });
			CHECK(!FCountWorld::Write(World.AsClerk, "stock.forecast", Forecast, {{"warehouse_id", AwayHouse}}).empty());

			CHECK_EQ(FForecastWorld::Open(World.AsNobody, World.Product), st_id{0});
			CHECK(On(World.AsNobody, "stock.forecast", "create", FJsonDoc{{"values", {{"product_id", World.Product}}}}).Status != 200);
			CHECK(!FCountWorld::Press(World.AsAdmin, "stock.forecast", Forecast, "action_forecast").empty()); // the clerk's
			CHECK_EQ(On(World.AsAdmin, "stock.forecast.line", "search", FJsonDoc{{"domain", {{"forecast_id", "=", Forecast}}}}).Body.value("ids", FJsonDoc()), FJsonDoc::array());
			const std::string Form = FLocationWorld::Screen(World.AsClerk, "product.product", "form");
			CHECK(Has(Form, "action_product_forecast_report"));
			CHECK(Has(FLocationWorld::Screen(World.AsClerk, "stock.forecast", "form"), "dashboard_graph"));
		});
	}

	void AppsStockForecastTestsEach()
	{
		DayTests();
		ReaderTests();
	}
} // namespace

extern const FArea AppsStockForecastTests;
constinit const FArea AppsStockForecastTests("stock forecast", {}, AppsStockForecastTestsEach);
