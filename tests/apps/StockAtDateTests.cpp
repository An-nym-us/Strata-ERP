// Stock at a moment in the past (StockAtDate.cpp): what was there then, whatever was moved since, and for whom.
#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <stock/StockAtDate.h>

#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

using namespace Strata;
using namespace StockEngineWorld;

namespace
{
	// The answer to a question about the stock at `Moment`, as "Lamp@Stock:5 ..." in the lines' order.
	std::string AnswerOf(const FEnv& Env, const FDatetimeValue& Moment, const char* Detail, std::initializer_list<std::pair<std::string_view, FValue>> More = {})
	{
		FVals Values = Env.Vals({{"moment", FValue(Moment)}, {"detail", Detail}});
		for (const auto& Each : More)
		{
			Values.Set(Each.first, Each.second);
		}
		const FRecordset Question = Base::Create(Env["stock.at.date"], Values);
		Question.Call(Stock::CountAtDate);
		std::string All;
		for (const FRecordset&& Line : Question.Related("line_ids"))
		{
			const FRecordset Place = Line.Related("location_id");
			All += (All.empty() ? "" : " ") + std::string(Line.Related("product_id").Get("name").AsStr()) + (Place.IsEmpty() ? "" : "@" + std::string(Place.Get("name").AsStr())) + ":" + std::to_string(static_cast<int>(Line.Get("quantity").AsFloat()));
		}
		return All;
	}
	// A moment after everything done so far and before everything done from now on.
	FDatetimeValue MomentBetween()
	{
		const int64_t Before = Now().Micros;
		while (Now().Micros - Before < 20000)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		return FDatetimeValue{Before + 10000};
	}

	void PastTests()
	{
		Run("stock at a date: what was there then, whatever came in, went out or was moved inside since", []
		{
			const FEngineWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Bin = World.MakePlace(Env, "Bin");
				const auto Do = [&](st_id From, st_id To, double Quantity, st_id Item)
				{ Env["stock.move"].Browse({World.MakeMove(Env, From, To, 0, Quantity, 0, Item)}).Call(Stock::FinishMoves, false); };
				const FDatetimeValue Empty = MomentBetween();
				Do(World.Vendors, World.Shelf, 5, World.Product);
				Do(World.Vendors, World.Shelf, 1, World.Desk);
				const FDatetimeValue First = MomentBetween();
				Do(World.Shelf, Bin, 2, World.Product);
				Do(World.Shelf, World.Customers, 1, World.Desk);
				const FDatetimeValue Second = MomentBetween();
				Do(Bin, World.Customers, 1, World.Product);
				CHECK_EQ(AnswerOf(Env, Empty, "product"), "");
				CHECK_EQ(AnswerOf(Env, First, "product"), "Lamp:5 Desk:1"); // the desk that is gone now, too
				CHECK_EQ(AnswerOf(Env, Second, "product"), "Lamp:5");
				CHECK_EQ(AnswerOf(Env, First, "place"), "Lamp@Stock:5 Desk@Stock:1");
				CHECK_EQ(AnswerOf(Env, Second, "place"), "Lamp@Stock:3 Lamp@Bin:2");
				CHECK_EQ(AnswerOf(Env, Now(), "lot"), "Lamp@Stock:3 Lamp@Bin:1");
				CHECK_EQ(AnswerOf(Env, Second, "product", {{"location_id", FValue::Ref(Bin)}}), "Lamp:2");
				CHECK_EQ(AnswerOf(Env, First, "product", {{"product_id", FValue::Ref(World.Desk)}}), "Desk:1");
				const st_id Other = Base::Create(Env["product.category"], Env.Vals({{"name", "Other"}})).Id();
				CHECK_EQ(AnswerOf(Env, First, "product", {{"categ_id", FValue::Ref(Other)}}), "");
				// Products that are not counted were moved, and never there.
				const st_id Screws = Base::Create(Env["product.product"], Env.Vals({{"name", "Screws"}, {"store_by", "untracked"}})).Id();
				const FDatetimeValue Third = MomentBetween();
				Do(World.Vendors, World.Shelf, 9, Screws);
				CHECK_EQ(AnswerOf(Env, Third, "product"), "Lamp:4");
			});
		});

		Run("stock at a date: asked twice it answers anew; one's question is nobody else's, and another company's stock is not in it", []
		{
			const FEngineWorld World;
			World.Receive(3);
			st_id SouthShelf = 0;
			st_id Question = 0;
			AsSystem([&](FEnv& Env)
			{
				SouthShelf = Base::Create(Env["stock.location"], Env.Vals({{"name", "South shelf"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.South)}})).Id();
				const FRecordset In = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, SouthShelf, 0, 7)});
				Base::Write(In, Env.Vals({{"company_id", FValue::Ref(World.South)}}));
				In.Call(Stock::FinishMoves, false);
				Env.Commit();
			});
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				FEnv Env(Handle.get());
				const FRecordset Asked = Base::Create(Env["stock.at.date"], Env.Vals({{"moment", FValue(Now())}, {"detail", "place"}}));
				Asked.Call(Stock::CountAtDate);
				Asked.Call(Stock::CountAtDate);
				CHECK_EQ(Asked.Related("line_ids").Num(), 1U);
				CHECK_EQ(Asked.Related("line_ids").Get("quantity").AsFloat(), 3.0);
				CHECK_EQ(RefusalOf([&]
				{ Base::Write(Asked, Env.Vals({{"location_id", FValue::Ref(SouthShelf)}})); }),
				         OutOfReach);
				Question = Asked.Id();
				Env.Commit();
			}
			AsSystem([&](FEnv& Env)
			{
				const st_id StockRole = Env.Ref("stock.group_stock_user").Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&StockRole, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Nia);
			FEnv Env(Handle.get());
			CHECK(Env["stock.at.date"].Browse({Question}).Seen().IsEmpty());
			CHECK(!RefusalOf([&]
			{ Env["stock.at.date"].Browse({Question}).Call(Stock::CountAtDate); })
			           .empty());
			CHECK(Base::Search(Env["stock.at.date.line"], FDomain()).IsEmpty());
		});
	}

	void AppsStockAtDateTestsEach()
	{
		PastTests();
	}
} // namespace

extern const FArea AppsStockAtDateTests;
constinit const FArea AppsStockAtDateTests("stock at a date", {}, AppsStockAtDateTestsEach);
