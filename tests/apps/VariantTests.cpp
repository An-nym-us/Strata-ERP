// Choosing a product's values: what is possible after what, what takes the place of a value that is not, the limits; and the
// product of a combination, with its price, its name and what follows the product it was made from.
#include "VariantWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_attachment.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace VariantWorld;

namespace
{
	std::vector<st_id> ChosenIn(const FJsonDoc& Answer)
	{
		return Answer["chosen"].get<std::vector<st_id>>();
	}
	double PriceOf(const FRecordset& Product)
	{
		return Product.Get("list_price").AsFloat();
	}
	std::string ShownName(const FRecordset& Product)
	{
		return std::string(Base::DisplayName(Product));
	}

	void AskingTests()
	{
		Run("variants: something of every attribute is always chosen, in the order the attributes are asked in", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FJsonDoc Answer = Ask(World.BikeOf(Env), {});
				CHECK_EQ(Answer["attributes"].size(), size_t(2));
				CHECK_EQ(Answer["attributes"][0]["name"].get<std::string>(), "Color");
				CHECK_EQ(Answer["attributes"][1]["name"].get<std::string>(), "Size");
				CHECK_EQ(Answer["attributes"][1]["values"].size(), size_t(4));
				CHECK_EQ(Answer["attributes"][0]["chosen"].get<st_id>(), World.Red);
				CHECK(ChosenIn(Answer) == (std::vector<st_id>{World.Red, World.Small}));
				CHECK(Answer["complete"].get<bool>() && Answer["changes"].empty() && Answer["product"].is_null());
				CHECK_EQ(Answer["price"].get<double>(), 110.0);
				const FJsonDoc Second = Ask(World.BikeOf(Env), {World.Large, World.Blue});
				CHECK(ChosenIn(Second) == (std::vector<st_id>{World.Blue, World.Large}));
				CHECK_EQ(Second["price"].get<double>(), 105.25);
				CHECK_EQ(ValueIn(Second, World.Large)["extra"].get<double>(), 5.25);
				CHECK(Second["changes"].empty());
			});
		});

		Run("variants: a value that does not go with what is above says why, and the first possible one takes its place", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				World.Exclude(Env, World.Red, {World.Small, World.Large});
				const FJsonDoc Answer = Ask(World.BikeOf(Env), {World.Red, World.Large});
				CHECK(ChosenIn(Answer) == (std::vector<st_id>{World.Red, World.Medium}));
				CHECK_EQ(Answer["changes"].size(), size_t(1));
				CHECK_EQ(Answer["changes"][0].get<std::string>(), "Size L is not made in Red. Size M is chosen now.");
				CHECK(!ValueIn(Answer, World.Large)["possible"].get<bool>());
				CHECK_EQ(ValueIn(Answer, World.Large)["why"].get<std::string>(), "not in Red");
				CHECK(ValueIn(Answer, World.Medium)["possible"].get<bool>() && ValueIn(Answer, World.Medium)["why"].get<std::string>().empty());
				// What stands above is never crossed out for what is chosen below it.
				CHECK(ValueIn(Ask(World.BikeOf(Env), {World.Blue, World.Large}), World.Red)["possible"].get<bool>());
				// Nobody asked for a size: nothing was changed, so nothing is said.
				CHECK(Ask(World.BikeOf(Env), {World.Red})["changes"].empty());
			});
		});

		Run("variants: an exclusion said by the value below holds as well", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				World.Exclude(Env, World.Large, {World.Red});
				CHECK(!ValueIn(Ask(World.BikeOf(Env), {World.Red}), World.Large)["possible"].get<bool>());
				CHECK(ValueIn(Ask(World.BikeOf(Env), {World.Blue}), World.Large)["possible"].get<bool>());
			});
		});

		Run("variants: a value that goes with nothing, one not offered and one of another product are not there at all", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				World.Exclude(Env, World.Huge, {World.Red, World.Blue, World.Green});
				Base::Write(FChoiceWorld::LineOf(Env, World.Bike, World.Small), Env.Vals({{"active", false}}));
				const FJsonDoc Answer = Ask(World.BikeOf(Env), {World.Huge, World.Small});
				CHECK(ValueIn(Answer, World.Huge).is_null() && ValueIn(Answer, World.Small).is_null());
				CHECK(ChosenIn(Answer) == (std::vector<st_id>{World.Red, World.Medium}));
				CHECK(Answer["changes"].empty()); // no word of what cannot be had
				const st_id Pink = FChoiceWorld::MakeValue(Env, World.Color, "Pink");
				CHECK(ChosenIn(Ask(World.BikeOf(Env), {Pink, World.Blue}))[0] == World.Blue);
			});
		});

		Run("variants: a choice that would leave nothing further down is not possible, though nothing above excludes it", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const st_id Frame = FChoiceWorld::MakeAttribute(Env, "Frame", 30);
				const st_id Steel = FChoiceWorld::MakeValue(Env, Frame, "Steel");
				const st_id Carbon = FChoiceWorld::MakeValue(Env, Frame, "Carbon");
				FChoiceWorld::Offer(Env, World.Bike, Steel);
				FChoiceWorld::Offer(Env, World.Bike, Carbon);
				World.Exclude(Env, World.Red, {Steel});
				World.Exclude(Env, World.Small, {Carbon});
				const FJsonDoc Answer = Ask(World.BikeOf(Env), {World.Red, World.Small});
				CHECK_EQ(ValueIn(Answer, World.Small)["why"].get<std::string>(), "not with what is chosen above");
				CHECK_EQ(Answer["changes"][0].get<std::string>(), "Size S is not made with what is chosen above. Size M is chosen now.");
				CHECK(ChosenIn(Answer) == (std::vector<st_id>{World.Red, World.Medium, Carbon}));
			});
		});

		Run("variants: only the combinations asked about are possible when some are given, and none leaves nothing", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Bike = World.BikeOf(Env);
				const FRecordset Values = Env["product.attribute.value"];
				const FRecordset Some = Combine(Bike, {World.Blue, World.Medium}) | Combine(Bike, {World.Green, World.Large});
				const FJsonDoc Answer = FJsonDoc::parse(Bike.Call(Variants::ChoicesFor, Values.Browse({World.Blue, World.Large}), Some, true));
				CHECK(ChosenIn(Answer) == (std::vector<st_id>{World.Blue, World.Medium}));
				CHECK_EQ(Answer["product"].get<st_id>(), Some[0].Id());
				CHECK(ValueIn(Answer, World.Red).is_null() && !ValueIn(Answer, World.Large)["possible"].get<bool>());
				const FJsonDoc None = FJsonDoc::parse(Bike.Call(Variants::ChoicesFor, Values.Browse({}), Bike.Browse({}), true));
				CHECK(!None["complete"].get<bool>() && None["attributes"].empty() && ChosenIn(None).empty());
			});
		});

		Run("variants: a product without choices is complete and is its own product", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Desk = Env["product.product"].Browse({World.Desk});
				const FJsonDoc Answer = Ask(Desk, {World.Red});
				CHECK(Answer["complete"].get<bool>() && Answer["attributes"].empty());
				CHECK_EQ(Answer["product"].get<st_id>(), World.Desk);
				CHECK_EQ(Combine(Desk, {}).Id(), World.Desk);
				CheckRefused(RefusalOf([&]
				{ Combine(Desk, {World.Red}); }),
				             "does not have one of the values");
			});
		});
	}

	// A room with six seats for five guests, of whom each may sit once: nobody can say quickly that this is impossible. Two of
	// the seats may stay empty instead, one of them not in the small room and the other not at a long table. So every value can
	// be had by itself, and only a small room with a long table is tangled.
	struct FTangledRoom
	{
		st_id Room = 0, Large = 0, Small = 0, Round = 0;
		std::vector<st_id> LongTables{};                // twelve, each as tangled as the next
		std::array<std::vector<st_id>, 6> Seated{};     // of each seat, every guest on one of three chairs
		std::vector<std::pair<st_id, FJsonDoc>> Said{}; // each value, and which it does not go with

		explicit FTangledRoom(const FChoiceWorld& World) noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				MakeValues(Env);
				Env.Commit();
			});
			FJsonDoc Lines = FJsonDoc::array();
			for (const auto& [Value, Others] : Said)
			{
				Lines.push_back({0, 0, {{"value_id", Value}, {"excluded_value_ids", {{6, 0, Others}}}}});
			}
			const FRemote Made = On(World.AsAdmin, "product.product", "create", {{"values", {{"name", "Dinner"}, {"family_value_ids", Lines}}}});
			CHECK_EQ(Made.Status, 200);
			Room = Made.Body.value("id", st_id{0});
		}
		FTangledRoom(const FTangledRoom&) = delete;
		FTangledRoom& operator=(const FTangledRoom&) = delete;
		FTangledRoom(FTangledRoom&&) = delete;
		FTangledRoom& operator=(FTangledRoom&&) = delete;
		~FTangledRoom() = default;

	private:
		void MakeValues(FEnv& Env)
		{
			const st_id Rooms = FChoiceWorld::MakeAttribute(Env, "Room", 1);
			const st_id Tables = FChoiceWorld::MakeAttribute(Env, "Table", 2);
			Large = FChoiceWorld::MakeValue(Env, Rooms, "Large");
			Small = FChoiceWorld::MakeValue(Env, Rooms, "Small");
			Round = FChoiceWorld::MakeValue(Env, Tables, "Round");
			for (int Table = 1; Table <= 12; ++Table)
			{
				LongTables.push_back(FChoiceWorld::MakeValue(Env, Tables, "Long " + std::to_string(Table)));
			}
			FJsonDoc NotSmall = FJsonDoc::array();
			FJsonDoc NotLong = FJsonDoc::array();
			for (size_t Seat = 0; Seat < Seated.size(); ++Seat)
			{
				const st_id Seats = FChoiceWorld::MakeAttribute(Env, "Seat " + std::to_string(Seat + 1), 3 + static_cast<int64_t>(Seat));
				for (int Guest = 0; Guest < 15; ++Guest)
				{
					Seated[Seat].push_back(FChoiceWorld::MakeValue(Env, Seats, "Guest " + std::to_string(Guest)));
				}
				if (Seat >= 4)
				{
					NotSmall.push_back(FChoiceWorld::MakeValue(Env, Seats, "Empty"));
					NotLong.push_back(FChoiceWorld::MakeValue(Env, Seats, "Empty too"));
				}
			}
			SayWhatGoesApart(NotSmall, NotLong);
		}
		void SayWhatGoesApart(const FJsonDoc& NotSmall, const FJsonDoc& NotLong)
		{
			const FJsonDoc Nothing = FJsonDoc::array();
			Said = {{Large, Nothing}, {Small, NotSmall}, {Round, Nothing}};
			for (const st_id Table : LongTables)
			{
				Said.emplace_back(Table, NotLong);
			}
			for (size_t Seat = 0; Seat < Seated.size(); ++Seat)
			{
				for (size_t Guest = 0; Guest < Seated[Seat].size(); ++Guest)
				{
					FJsonDoc Others = FJsonDoc::array(); // the three chairs of the same guest at every later seat
					for (size_t Later = Seat + 1; Later < Seated.size(); ++Later)
					{
						for (size_t Chair = 0; Chair < 3; ++Chair)
						{
							Others.push_back(Seated[Later][(Guest / 3 * 3) + Chair]);
						}
					}
					Said.emplace_back(Seated[Seat][Guest], Others);
				}
			}
			for (const FJsonDoc* Empty : {&NotSmall, &NotLong})
			{
				for (const FJsonDoc& One : *Empty)
				{
					Said.emplace_back(One.get<st_id>(), FJsonDoc::array());
				}
			}
		}
	};

	void TangledTests()
	{
		Run("variants: what cannot be worked out quickly is said to be that, and something of every attribute is chosen all the same", []
		{
			const FChoiceWorld World;
			const FTangledRoom Tangled(World);
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Room = Env["product.product"].Browse({Tangled.Room});
				const st_id Long = Tangled.LongTables[0];
				const st_id SecondChair = Tangled.Seated[0][1];
				const FJsonDoc Easy = Ask(Room, {Tangled.Large, Long, SecondChair});
				CHECK(Easy["changes"].empty() && ChosenIn(Easy)[1] == Long && ChosenIn(Easy)[2] == SecondChair);
				const FJsonDoc Answer = Ask(Room, {Tangled.Small, Long});
				CHECK(Answer["complete"].get<bool>());
				CHECK_EQ(ChosenIn(Answer).size(), size_t(8));
				CHECK(ChosenIn(Answer)[0] == Tangled.Small && ChosenIn(Answer)[1] == Tangled.Round);
				CHECK(!ValueIn(Answer, Long)["possible"].get<bool>());
				CHECK_EQ(ValueIn(Answer, Long)["why"].get<std::string>(), "could not be worked out with what is chosen above");
				CHECK_EQ(Answer["changes"][0].get<std::string>(), "Whether Table Long 1 is made with what is chosen above could not be worked out. Table Round is chosen now.");
				// Twelve such tables use up what one answer may take: after that only what was found on the way is possible.
				CHECK(ValueIn(Answer, Tangled.Seated[0][0])["possible"].get<bool>());
				CHECK_EQ(ValueIn(Answer, SecondChair)["why"].get<std::string>(), "could not be worked out with what is chosen above");
			});
		});
	}

	void LimitTests()
	{
		Run("variants: eight attributes are taken and a ninth is refused", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const auto OfferOne = [&](int64_t Number)
				{ FChoiceWorld::Offer(Env, World.Desk, FChoiceWorld::MakeValue(Env, FChoiceWorld::MakeAttribute(Env, "Kind " + std::to_string(Number), Number), "Only")); };
				for (int64_t Number = 1; Number <= 8; ++Number)
				{
					OfferOne(Number);
				}
				CHECK_EQ(Ask(Env["product.product"].Browse({World.Desk}), {})["attributes"].size(), size_t(8));
				CheckRefused(RefusalOf([&]
				{ OfferOne(9); }),
				             "8 kinds of choices at the most");
			});
		});

		Run("variants: sixty values of an attribute are taken, the last as the first, and one more is refused", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const st_id Number = FChoiceWorld::MakeAttribute(Env, "Number", 1);
				st_id Last = 0;
				for (int Count = 1; Count <= 60; ++Count)
				{
					Last = FChoiceWorld::MakeValue(Env, Number, std::to_string(Count));
					FChoiceWorld::Offer(Env, World.Desk, Last);
				}
				CHECK(ChosenIn(Ask(Env["product.product"].Browse({World.Desk}), {Last})) == std::vector<st_id>{Last});
				CheckRefused(RefusalOf([&]
				{ FChoiceWorld::Offer(Env, World.Desk, FChoiceWorld::MakeValue(Env, Number, "61")); }),
				             "60 values of \"Number\" at the most");
			});
		});

		Run("variants: choices nobody could use are refused: nothing offered, nothing that goes together, or too tangled to tell", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Lines = Base::Search(Env["product.family.value"], FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Bike)}, {.Field = "attribute_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Color)}});
				CheckRefused(RefusalOf([&]
				{ Base::Write(Lines, Env.Vals({{"active", false}})); }),
				             "At least one value of \"Color\"");
			});
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const std::vector<st_id> Sizes{World.Small, World.Medium, World.Large, World.Huge};
				World.Exclude(Env, World.Red, Sizes);
				World.Exclude(Env, World.Blue, Sizes); // two that go with nothing are taken: the third is left
				CheckRefused(RefusalOf([&]
				{ World.Exclude(Env, World.Green, Sizes); }),
				             "No combination is left");
			});
		});

		Run("variants: eight choices of seven values where no two may have the same one are refused, not tried for hours", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				std::vector<std::vector<st_id>> Same(7); // for each of the seven, the value of every attribute
				FJsonDoc Lines = FJsonDoc::array();
				for (int64_t Attribute = 1; Attribute <= 8; ++Attribute)
				{
					const st_id Made = FChoiceWorld::MakeAttribute(Env, "Seat " + std::to_string(Attribute), Attribute);
					for (size_t Guest = 0; Guest < Same.size(); ++Guest)
					{
						Same[Guest].push_back(FChoiceWorld::MakeValue(Env, Made, "Guest " + std::to_string(Guest)));
					}
				}
				for (const std::vector<st_id>& Values : Same)
				{
					for (size_t Mine = 0; Mine < Values.size(); ++Mine)
					{
						const std::vector<st_id> Others(Values.begin() + static_cast<std::ptrdiff_t>(Mine) + 1, Values.end());
						Lines.push_back({0, 0, {{"value_id", Values[Mine]}, {"excluded_value_ids", {{6, 0, Others}}}}});
					}
				}
				Env.Commit();
				const FRemote Made = On(World.AsAdmin, "product.product", "create", {{"values", {{"name", "Table"}, {"family_value_ids", Lines}}}});
				CHECK(Made.Status != 200);
				CheckRefused(Made.Body.dump(), "told quickly");
			});
		});

		Run("variants: a value is excluded only when it is the product's own and of another attribute", []
		{
			const FChoiceWorld World;
			for (const bool bSameAttribute : {true, false})
			{
				FChoiceWorld::Try([&](FEnv& Env)
				{
					const st_id Odd = bSameAttribute ? World.Blue : FChoiceWorld::MakeValue(Env, World.Size, "XXL");
					CheckRefused(RefusalOf([&]
					{ World.Exclude(Env, World.Red, {Odd}); }),
					             "cannot be said not to go with");
				});
			}
		});
	}

	void CombinationTests()
	{
		Run("variants: the product of a combination is made once, and holds what the product says", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Bike = World.BikeOf(Env);
				const FRecordset Made = Combine(Bike, {World.Large, World.Red});
				CHECK(Made.Id() != World.Bike && !Made.Get("is_family").AsBool() && Made.Get("active").AsBool());
				CHECK_EQ(Made.Related("family_id").Id(), World.Bike);
				CHECK_EQ(ShownName(Made), "City bike (Red, L)");
				CHECK_EQ(PriceOf(Made), 115.25);
				CHECK_EQ(Made.Get("weight").AsFloat(), 12.5);
				CHECK_EQ(Made.Related("uom_id").Id(), Bike.Related("uom_id").Id());
				CHECK_EQ(Combine(Bike, {World.Red, World.Large}).Id(), Made.Id()); // however they are named
				CHECK_EQ(Ask(Bike, {World.Red, World.Large})["product"].get<st_id>(), Made.Id());
				CHECK(Combine(Bike, {World.Red, World.Small}).Id() != Made.Id());
				CHECK_EQ(Bike.Get("combination_count").AsInt(), int64_t(2));
			});
		});

		Run("variants: products are found by the words of their combination, whatever a value is called now", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Bike = World.BikeOf(Env);
				const st_id RedLarge = Combine(Bike, {World.Red, World.Large}).Id();
				const st_id RedSmall = Combine(Bike, {World.Red, World.Small}).Id();
				const st_id BlueLarge = Combine(Bike, {World.Blue, World.Large}).Id();
				const auto Found = [&](st_op Comparison, const FValue& Wanted)
				{
					std::set<st_id> Out;
					for (const FRecordset&& Product : Base::Search(Env["product.product"], FDomain{{.Field = "combination_words", .OperatorCode = Comparison, .Value = Wanted}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "City bike"}}))
					{
						Out.insert(Product.Id());
					}
					return Out;
				};
				using FFound = std::set<st_id>;
				CHECK(Found(ST_ILIKE, FValue("red")) == FFound({RedLarge, RedSmall}));
				CHECK(Found(ST_ILIKE, FValue("Red, L")) == FFound({RedLarge}));
				CHECK(Found(ST_ILIKE, FValue("l,red")) == FFound({RedLarge})); // in whatever order, with or without a space
				CHECK(Found(ST_ILIKE, FValue("Red, Huge")).empty());
				CHECK(Found(ST_NOT_ILIKE, FValue("red")) == FFound({World.Bike, BlueLarge}));
				CHECK(Found(ST_EQ, FValue()) == FFound({World.Bike}));
				CHECK(Found(ST_NE, FValue()) == FFound({RedLarge, RedSmall, BlueLarge}));
				Base::Write(Env["product.attribute.value"].Browse({World.Red}), Env.Vals({{"name", "Cherry"}}));
				CHECK(Found(ST_ILIKE, FValue("red")).empty());
				CHECK(Found(ST_ILIKE, FValue("cherry, s")) == FFound({RedSmall}));
				CHECK_EQ(ShownName(Env["product.product"].Browse({RedSmall})), "City bike (Cherry, S)");
			});
		});

		Run("variants: a very long text is looked for up to its limit, and no letter is cut in two", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const std::string Long = std::string(198, 'a') + "\u20AC\u20AC"; // the second byte of the first one is the last that is looked at
				const st_id Endless = FChoiceWorld::MakeValue(Env, World.Color, Long);
				FChoiceWorld::Offer(Env, World.Desk, Endless);
				const std::vector<st_id> Only{Combine(Env["product.product"].Browse({World.Desk}), {Endless}).Id()};
				const auto Found = [&](const std::string& Asked)
				{ return Base::Search(Env["product.product"], FDomain{{.Field = "combination_words", .OperatorCode = ST_ILIKE, .Value = Asked}}).Ids(); };
				CHECK(Found(Long) == Only);
				CHECK(Found(Long.substr(1) + "b") == Only); // whole letters up to the limit, and what is after it is not looked at
				CHECK(Found(std::string(199, 'a') + "b").empty());
			});
		});

		Run("variants: what is no whole combination is refused, each with its reason", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				World.Exclude(Env, World.Red, {World.Small});
				Base::Write(FChoiceWorld::LineOf(Env, World.Bike, World.Huge), Env.Vals({{"active", false}}));
				const st_id Pink = FChoiceWorld::MakeValue(Env, World.Color, "Pink");
				const std::vector<std::pair<std::vector<st_id>, std::string>> Cases{
					{{World.Red}, "Choose a value of \"Size\" too"},
					{{}, "Choose a value of \"Color\" too"},
					{{World.Red, World.Blue, World.Medium}, "Choose one value of \"Color\", not two"},
					{{World.Red, World.Small}, "Size S is not made in Red"},
					{{World.Red, World.Huge}, "Size XL is not offered any more"},
					{{Pink, World.Medium}, "does not have one of the values"}};
				for (const auto& [Values, Words] : Cases)
				{
					CheckRefused(RefusalOf([&]
					{ Combine(World.BikeOf(Env), Values); }),
					             Words);
				}
				CHECK_EQ(World.BikeOf(Env).Get("combination_count").AsInt(), int64_t(0));
			});
		});

		Run("variants: an archived combination is not possible any more, and is not made again", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				Base::Write(Combine(World.BikeOf(Env), {World.Red, World.Small}), Env.Vals({{"active", false}}));
				const FJsonDoc Answer = Ask(World.BikeOf(Env), {World.Red, World.Small});
				CHECK(ChosenIn(Answer) == (std::vector<st_id>{World.Red, World.Medium}));
				CHECK(ValueIn(Ask(World.BikeOf(Env), {World.Blue}), World.Small)["possible"].get<bool>());
				CheckRefused(RefusalOf([&]
				{ Combine(World.BikeOf(Env), {World.Red, World.Small}); }),
				             "not offered any more");
			});
		});

		Run("variants: two who choose the same at once get one product", []
		{
			const FChoiceWorld World;
			const std::vector<st_id> Values{World.Green, World.Medium};
			const auto Choose = [&](FEnv& Env)
			{ Combine(World.BikeOf(Env), Values); };
			CHECK_EQ(AtOnce(Choose, Choose), "");
			FChoiceWorld::Try([&](FEnv& Env)
			{ CHECK_EQ(World.BikeOf(Env).Get("combination_count").AsInt(), int64_t(1)); });
		});

		Run("variants: a combination made while its price is being changed has the new price", []
		{
			const FChoiceWorld World;
			CHECK_EQ(AtOnce([&](FEnv& Env)
			{ Base::Write(FChoiceWorld::LineOf(Env, World.Bike, World.Red), Env.Vals({{"price_extra", 20.0}})); }, [&](FEnv& Env)
			{ Combine(World.BikeOf(Env), {World.Red, World.Small}); }),
			         "");
			FChoiceWorld::Try([&](FEnv& Env)
			{ CHECK_EQ(PriceOf(Combine(World.BikeOf(Env), {World.Red, World.Small})), 120.0); });
		});
	}

	void FollowingTests()
	{
		Run("variants: the price of a combination follows both the product's price and what a value costs, archived or not", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Bike = World.BikeOf(Env);
				const FRecordset Red = Combine(Bike, {World.Red, World.Large});
				const FRecordset Blue = Combine(Bike, {World.Blue, World.Small});
				Base::Write(Blue, Env.Vals({{"active", false}}));
				Base::Write(Bike, Env.Vals({{"list_price", 200.0}}));
				CHECK_EQ(PriceOf(Red), 215.25);
				CHECK_EQ(PriceOf(Blue), 200.0);
				Base::Write(FChoiceWorld::LineOf(Env, World.Bike, World.Red), Env.Vals({{"price_extra", -0.25}}));
				CHECK_EQ(PriceOf(Red), 205.0);
				CHECK_EQ(PriceOf(Blue), 200.0);
				CheckRefused(RefusalOf([&]
				{ Base::Write(Red, Env.Vals({{"list_price", 1.0}})); }),
				             "Change it there");
				Base::Write(Red, Env.Vals({{"list_price", 205.0}})); // the same again is no change
			});
		});

		Run("variants: renaming the product renames its combinations, and what follows it is not changed on one of them", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Bike = World.BikeOf(Env);
				const FRecordset Made = Combine(Bike, {World.Blue, World.Medium});
				Base::Write(Bike, Env.Vals({{"name", "Town bike"}, {"purchase_ok", false}}));
				CHECK_EQ(ShownName(Made), "Town bike (Blue, M)");
				CHECK(!Made.Get("purchase_ok").AsBool());
				CheckRefused(RefusalOf([&]
				{ Base::Write(Made, Env.Vals({{"name", "Mine"}})); }),
				             "Change it on the product with the choices");
			});
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Made = Combine(World.BikeOf(Env), {World.Blue, World.Medium});
				Base::Write(Made, Env.Vals({{"default_code", "B-M"}, {"weight", 9.0}}));
				Base::Write(World.BikeOf(Env), Env.Vals({{"weight", 1.0}}));
				CHECK_EQ(Made.Get("weight").AsFloat(), 9.0);
				Base::Write(Env["product.attribute.value"].Browse({World.Blue}), Env.Vals({{"name", "Navy"}}));
				CHECK_EQ(ShownName(Made), "City bike (Navy, M)");
			});
		});

		Run("variants: the days a customer waits, the notes on transfers and the tags of a product are those of its combinations", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Bike = World.BikeOf(Env);
				const auto MakeTag = [&](const char* Name)
				{ return Base::Create(Env["product.tag"], Env.Vals({{"name", Name}})).Id(); };
				const st_id Outdoor = MakeTag("Outdoor"), City = MakeTag("City");
				Base::Write(Bike, Env.Vals({{"sale_delay", 14}, {"description_pickingin", "Look"}, {"description_pickingout", "Fragile"}, {"description_picking", "Two people"}, {"product_tag_ids", FValue::Ids({Outdoor})}}));
				const FRecordset Made = Combine(Bike, {World.Blue, World.Medium});
				CHECK_EQ(Made.Get("sale_delay").AsInt(), int64_t(14));
				CHECK_EQ(std::string(Made.Get("description_pickingin").AsStr()), "Look");
				CHECK_EQ(std::string(Made.Get("description_pickingout").AsStr()), "Fragile");
				CHECK_EQ(std::string(Made.Get("description_picking").AsStr()), "Two people");
				CHECK(Made.Related("product_tag_ids").Ids() == std::vector<st_id>{Outdoor});
				Base::Write(Bike, Env.Vals({{"sale_delay", 3}, {"description_pickingout", "Heavy"}, {"product_tag_ids", FValue::Ids({City})}}));
				CHECK_EQ(Made.Get("sale_delay").AsInt(), int64_t(3));
				CHECK_EQ(std::string(Made.Get("description_pickingout").AsStr()), "Heavy");
				CHECK(Made.Related("product_tag_ids").Ids() == std::vector<st_id>{City});
				Base::Write(Made, Env.Vals({{"sale_delay", 3}, {"product_tag_ids", FValue::Ids({City})}})); // the same again is no change
				for (const FVals& Own : {Env.Vals({{"sale_delay", 1}}), Env.Vals({{"description_picking", "One person"}}), Env.Vals({{"product_tag_ids", FValue::Ids({Outdoor})}})})
				{
					CheckRefused(RefusalOf([&]
					{ Base::Write(Made, Own); }),
					             "Change it on the product with the choices");
				}
			});
		});

		Run("variants: typing the name and the choice finds a combination, in any order of the words", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const FRecordset Made = Combine(World.BikeOf(Env), {World.Blue, World.Medium});
				Combine(World.BikeOf(Env), {World.Red, World.Medium});
				const auto Find = [&](std::string_view Text, int64_t Limit)
				{ return Base::NameSearch(Env["product.product"], Text, FDomain(), Limit).Ids(); };
				CHECK(Find("blue bike", 10) == std::vector<st_id>{Made.Id()});
				CHECK_EQ(Find("bike", 10).size(), size_t(3)); // each of them once
				CHECK_EQ(Find("bike", 2).size(), size_t(2));
				CHECK(Find("blue desk", 10).empty());
				// Of many words the first eight are looked at, and a text longer than any name finds nothing more than the name does.
				CHECK(Find("bike bike bike bike bike bike bike blue nowhere", 10) == std::vector<st_id>{Made.Id()});
				CHECK(Find("bike bike bike bike bike bike bike nowhere", 10).empty());
				CHECK(Find("blue bike" + std::string(191, ' '), 10) == std::vector<st_id>{Made.Id()});
				CHECK(Find("blue bike" + std::string(192, ' '), 10).empty());
			});
		});

		Run("variants: a value products were made with stays, and is switched off instead", []
		{
			const FChoiceWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Combine(World.BikeOf(Env), {World.Red, World.Small}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			FChoiceWorld::Try([&](FEnv& Env)
			{ CheckRefused(RefusalOf([&]
			  { Base::Unlink(FChoiceWorld::LineOf(Env, World.Bike, World.Red)); }),
				           "Switch \"Offered\" off"); });
			FChoiceWorld::Try([&](FEnv& Env)
			{
				const st_id Pink = FChoiceWorld::MakeValue(Env, World.Color, "Pink");
				CheckRefused(RefusalOf([&]
				{ Base::Write(FChoiceWorld::LineOf(Env, World.Bike, World.Red), Env.Vals({{"value_id", FValue::Ref(Pink)}})); }),
				             "Switch \"Offered\" off");
			});
			FChoiceWorld::Try([&](FEnv& Env)
			{
				CHECK(Base::Unlink(FChoiceWorld::LineOf(Env, World.Bike, World.Blue))); // nobody was made with it
				const st_id Steel = FChoiceWorld::MakeValue(Env, FChoiceWorld::MakeAttribute(Env, "Frame", 1), "Steel");
				CheckRefused(RefusalOf([&]
				{ FChoiceWorld::Offer(Env, World.Bike, Steel); }),
				             "made without this choice");
			});
			FChoiceWorld::Try([&](FEnv& Env)
			{
				CheckRefused(RefusalOf([&]
				{ Base::Write(FChoiceWorld::LineOf(Env, World.Bike, World.Blue), Env.Vals({{"family_id", FValue::Ref(World.Desk)}})); }),
				             "stays with its product");
			});
		});

		Run("variants: a value that leaves a product is taken out of what its other values do not go with", []
		{
			const FChoiceWorld World;
			const auto Excluded = [&](FEnv& Env, st_id Product, st_id Value)
			{ return FChoiceWorld::LineOf(Env, Product, Value).Related("excluded_value_ids").Ids(); };
			for (const bool bTakenOff : {true, false})
			{
				FChoiceWorld::Try([&](FEnv& Env)
				{
					const st_id Other = Base::Copy(World.BikeOf(Env), Env.Vals()).Id();
					World.Exclude(Env, World.Red, {World.Small, World.Medium});
					World.Exclude(Env, World.Blue, {World.Small});
					Base::Write(FChoiceWorld::LineOf(Env, World.Bike, World.Blue), Env.Vals({{"active", false}}));
					Base::Write(FChoiceWorld::LineOf(Env, Other, World.Red), Env.Vals({{"excluded_value_ids", FValue::Ids({World.Small})}}));
					const FRecordset Line = FChoiceWorld::LineOf(Env, World.Bike, World.Small);
					if (bTakenOff)
					{
						Base::Unlink(Line);
					}
					else
					{
						Base::Write(Line, Env.Vals({{"value_id", FValue::Ref(World.Small)}})); // the same again takes nothing away
						CHECK_EQ(Excluded(Env, World.Bike, World.Red).size(), size_t(2));
						const st_id Smaller = FChoiceWorld::MakeValue(Env, World.Size, "XS");
						Base::Write(Line, Env.Vals({{"value_id", FValue::Ref(Smaller)}}));
					}
					CHECK(Excluded(Env, World.Bike, World.Red) == std::vector<st_id>{World.Medium});
					CHECK(Excluded(Env, World.Bike, World.Blue).empty());
					CHECK(Excluded(Env, Other, World.Red) == std::vector<st_id>{World.Small}); // which still comes in it
				});
			}
		});

		Run("variants: a copy has the values not offered too, with the exclusions and pictures that name them", []
		{
			const FKeptFiles Files;
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				World.Exclude(Env, World.Red, {World.Small});
				const st_id File = Base::AddFile(Env, "small.png", TinyPicture).Id();
				Base::Create(Env["product.picture"], Env.Vals({{"product_id", FValue::Ref(World.Bike)}, {"picture", FValue::Ref(File)}, {"value_id", FValue::Ref(World.Small)}}));
				const st_id Always = Base::AddFile(Env, "always.png", TinyPicture).Id();
				Base::Create(Env["product.picture"], Env.Vals({{"product_id", FValue::Ref(World.Bike)}, {"picture", FValue::Ref(Always)}, {"sequence", 20}}));
				Base::Write(FChoiceWorld::LineOf(Env, World.Bike, World.Small), Env.Vals({{"active", false}}));
				const FRecordset Copy = Base::Copy(World.BikeOf(Env), Env.Vals());
				const FRecordset Line = FChoiceWorld::LineOf(Env, Copy.Id(), World.Small);
				CHECK(Line.Num() == 1 && !Line.Get("active").AsBool());
				CHECK(FChoiceWorld::LineOf(Env, Copy.Id(), World.Red).Related("excluded_value_ids").Ids() == std::vector<st_id>{World.Small});
				// A file is one record's, so each picture of the copy has its own, which stays when the first product's goes.
				Base::Unlink(World.BikeOf(Env).Related("picture_ids"));
				const FRecordset Pictures = Copy.Related("picture_ids");
				CHECK_EQ(Pictures.Num(), size_t(2));
				CHECK_EQ(Pictures[0].Related("value_id").Id(), World.Small);
				for (const FRecordset&& One : Pictures)
				{
					CHECK_EQ(std::string(Base::BytesOf(One.Sudo().Related("picture"), 0, 1000)), std::string(TinyPicture));
				}
			});
		});

		Run("variants: a product whose last value goes is an ordinary one again, and a copy has the same choices", []
		{
			const FChoiceWorld World;
			FChoiceWorld::Try([&](FEnv& Env)
			{
				World.Exclude(Env, World.Red, {World.Huge});
				const FRecordset Copy = Base::Copy(World.BikeOf(Env), Env.Vals());
				CHECK(Copy.Get("is_family").AsBool() && Copy.Get("combination_count").AsInt() == 0);
				CHECK(!ValueIn(Ask(Copy, {World.Red}), World.Huge)["possible"].get<bool>());
				CHECK(Base::Unlink(Base::Search(Env["product.family.value"], FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Bike)}})));
				CHECK(!World.BikeOf(Env).Get("is_family").AsBool());
				const FRecordset Colors = Base::Copy(Env["product.attribute"].Browse({World.Color}), Env.Vals());
				CHECK_EQ(std::string(Colors.Get("name").AsStr()), "Color (copy)");
				CHECK_EQ(Colors.Related("value_ids").Num(), size_t(3));
			});
		});
	}

	void AppsVariantTestsEach()
	{
		AskingTests();
		TangledTests();
		LimitTests();
		CombinationTests();
		FollowingTests();
	}
} // namespace

extern const FArea AppsVariantTests;
constinit const FArea AppsVariantTests("variants", {}, AppsVariantTestsEach);
