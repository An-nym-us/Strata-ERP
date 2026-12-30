// The world the tests of products with choices start from (VariantTests.cpp, VariantStockTests.cpp, VariantOrderTests.cpp):
// Inventory with goods in it, the Variants app installed into it afterwards, and a bicycle in three colors and four sizes.
#pragma once

#include "StockEngineWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "worlds/LoginWorld.h"

#include <variants/Variants.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace VariantWorld
{
	using namespace Strata;
	using namespace StockEngineWorld;

	// What the server takes for a picture: it looks at the first bytes.
	inline constexpr const char* TinyPicture = "\x89PNG\r\n\x1a\n tiny";

	// What a product answers about its choices once these values are chosen.
	inline FJsonDoc Ask(const FRecordset& Product, const std::vector<st_id>& Chosen)
	{
		const FEnv Env = Product.Env();
		return FJsonDoc::parse(Product.Call(Variants::ChoicesFor, Env["product.attribute.value"].Browse(Chosen), Env["product.product"], false));
	}
	// The product of a whole choice.
	inline FRecordset Combine(const FRecordset& Family, const std::vector<st_id>& Values)
	{
		return Family.Call(Variants::CombinationOf, Family.Env()["product.attribute.value"].Browse(Values));
	}
	// What is said of one value in such an answer; null when it is not there at all.
	inline FJsonDoc ValueIn(const FJsonDoc& Answer, st_id Value)
	{
		for (const FJsonDoc& Attribute : Answer["attributes"])
		{
			for (const FJsonDoc& One : Attribute["values"])
			{
				if (One["id"] == Value)
				{
					return One;
				}
			}
		}
		return {};
	}

	struct FChoiceWorld : FEngineWorld
	{
		st_id Color = 0, Size = 0, Red = 0, Blue = 0, Green = 0, Small = 0, Medium = 0, Large = 0, Huge = 0, Bike = 0;

		FChoiceWorld() noexcept(false)
		{
			CHECK(Install({"variants"}));
			AsSystem([&](FEnv& Env)
			{
				// The size is made first and asked second: the order is what is written, not what came first.
				Size = MakeAttribute(Env, "Size", 20);
				Color = MakeAttribute(Env, "Color", 10);
				Small = MakeValue(Env, Size, "S");
				Medium = MakeValue(Env, Size, "M");
				Large = MakeValue(Env, Size, "L");
				Huge = MakeValue(Env, Size, "XL");
				Red = MakeValue(Env, Color, "Red");
				Blue = MakeValue(Env, Color, "Blue");
				Green = MakeValue(Env, Color, "Green");
				Bike = Base::Create(Env["product.product"], Env.Vals({{"name", "City bike"}, {"list_price", 100.0}, {"weight", 12.5}})).Id();
				for (const auto& [Value, Extra] : {std::pair{Red, 10.0}, {Blue, 0.0}, {Green, 0.0}, {Small, 0.0}, {Medium, 0.0}, {Large, 5.25}, {Huge, 0.0}})
				{
					Offer(Env, Bike, Value, Extra);
				}
				Env.Commit();
			});
		}
		FChoiceWorld(const FChoiceWorld&) = delete;
		FChoiceWorld& operator=(const FChoiceWorld&) = delete;
		FChoiceWorld(FChoiceWorld&&) = delete;
		FChoiceWorld& operator=(FChoiceWorld&&) = delete;
		~FChoiceWorld() = default;

		static st_id MakeAttribute(FEnv& Env, std::string_view Name, int64_t Sequence)
		{
			return Base::Create(Env["product.attribute"], Env.Vals({{"name", Name}, {"sequence", Sequence}})).Id();
		}
		static st_id MakeValue(FEnv& Env, st_id Attribute, std::string_view Name)
		{
			return Base::Create(Env["product.attribute.value"], Env.Vals({{"attribute_id", FValue::Ref(Attribute)}, {"name", Name}})).Id();
		}
		// Gives a product a value it comes in.
		static FRecordset Offer(FEnv& Env, st_id Product, st_id Value, double Extra = 0)
		{
			return Base::Create(Env["product.family.value"], Env.Vals({{"family_id", FValue::Ref(Product)}, {"value_id", FValue::Ref(Value)}, {"price_extra", Extra}}));
		}
		// The line of a product that says it comes in this value.
		static FRecordset LineOf(FEnv& Env, st_id Product, st_id Value)
		{
			return Base::Search(Env["product.family.value"], FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product)}, {.Field = "value_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Value)}}.WithArchived());
		}
		// Says of a value of the bicycle that it does not go with these.
		void Exclude(FEnv& Env, st_id Value, const std::vector<st_id>& Others) const
		{
			Base::Write(LineOf(Env, Bike, Value), Env.Vals({{"excluded_value_ids", FValue::Ids(Others)}}));
		}
		[[nodiscard]] FRecordset BikeOf(FEnv& Env) const
		{
			return Env["product.product"].Browse({Bike});
		}
		// Runs a step as the system and keeps nothing of it.
		static void Try(const std::function<void(FEnv&)>& Step)
		{
			AsSystem([&](FEnv& Env)
			{
				Step(Env);
				Env.Rollback();
			});
		}
	};

	// Changes one record on the server, as whoever asks.
	inline FRemote Write(const Server::FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& Values)
	{
		return On(Who, Model, "write", {{"ids", {Id}}, {"values", Values}});
	}

	// Whether a step was refused in words that hold these.
	inline void CheckRefused(const std::string& Refused, std::string_view Words)
	{
		if (!HasPart(Refused, Words))
		{
			Fail(__FILE__, __LINE__, "\"" + Refused + "\" does not say \"" + std::string(Words) + "\"");
		}
	}
} // namespace VariantWorld
