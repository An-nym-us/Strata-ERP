// The sample vendors, customers, goods and orders of the app trade_demo: made once, in every state, with stock that adds up.
#include "Harness.h"
#include "StockChainWorld.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>
#include <string_view>

using namespace Strata;

namespace
{
	constexpr TMethod<void()> MakeSamples{"_make_samples"};

	int64_t CountIn(const FEnv& Env, const char* Model, std::string_view State)
	{
		return Base::SearchCount(Env[Model], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = State}});
	}

	void AppsTradeDemoTestsEach()
	{
		Run("trade samples: orders in every state are made once, and nothing is on hand that did not come in", []
		{
			Begin({"trade_demo"});
			AsSystem([](FEnv& Env)
			{
				const int64_t Bought = Base::SearchCount(Env["purchase.order"], FDomain());
				CHECK_EQ(Bought, 45); // one of each vendor, 36 in every state, one of goods with numbers
				CHECK_EQ(CountIn(Env, "purchase.order", "draft"), 8);
				CHECK_EQ(CountIn(Env, "purchase.order", "sent"), 4);
				CHECK_EQ(CountIn(Env, "purchase.order", "cancel"), 2);
				CHECK_EQ(Base::SearchCount(Env["sale.order"], FDomain()), 35);
				CHECK_EQ(CountIn(Env, "sale.order", "draft"), 7);
				CHECK_EQ(Base::SearchCount(Env["stock.lot"], FDomain()), 21); // three lots, three times six serial numbers
				CHECK_EQ(Base::SearchCount(Env["stock.warehouse.orderpoint"], FDomain()), 20);
				CHECK(Base::SearchCount(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_NE, .Value = FValue()}}) > 0);
				CHECK(CountIn(Env, "stock.picking", "assigned") > 0);
				CHECK_EQ(Base::SearchCount(Env["stock.quant"], FDomain{{.Field = "location_id.usage", .OperatorCode = ST_EQ, .Value = "internal"}, {.Field = "quantity", .OperatorCode = ST_LT, .Value = 0.0}}), 0);
				StockChainWorld::CheckStockHolds(Env);
				Env["stock.warehouse"].Call(MakeSamples);
				CHECK_EQ(Base::SearchCount(Env["purchase.order"], FDomain()), Bought);
			});
		});

		Run("trade samples: a warehouse that picks, packs and ships packs what it sends", []
		{
			Begin({"stock"});
			AsSystem([](FEnv& Env)
			{
				Base::Write(Base::Search(Env["stock.warehouse"], FDomain()), Env.Vals({{"delivery_steps", "pick_pack_ship"}}));
				Env.Commit();
			});
			std::string Why;
			CHECK(Host::Install({"trade_demo"}, Why));
			CHECK_EQ(Why, "");
			AsSystem([](FEnv& Env)
			{
				CHECK(Base::SearchCount(Env["stock.package"], FDomain()) > 0);
				CHECK_EQ(CountIn(Env, "sale.order", "sale"), 28);
				CHECK_EQ(Base::SearchCount(Env["sale.order"], FDomain{{.Field = "delivery_status", .OperatorCode = ST_EQ, .Value = "partial"}}), 7);
				StockChainWorld::CheckStockHolds(Env);
			});
		});
	}
} // namespace

extern const FArea AppsTradeDemoTests;
constinit const FArea AppsTradeDemoTests("trade samples", {}, AppsTradeDemoTestsEach);
