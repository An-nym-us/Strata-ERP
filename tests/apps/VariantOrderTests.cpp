// Products with choices for who sells and who buys, without any role in Inventory: finding them, what a line and the paper call a
// combination, whose prices are its own as well, and that nobody orders the product with the choices itself.
#include "VariantWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "basics/Crypto.h"
#include "documents/Document.h"
#include "exchange/Sheets.h"
#include "worlds/LoginWorld.h"

#include <initializer_list>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <documents/Print.h>

using namespace Strata;
using namespace VariantWorld;

namespace
{
	// Sam sells and Nia buys. Neither has a role in Inventory: they may read products, and nothing of the values.
	struct FTradeWorld : FChoiceWorld
	{
		static constexpr const char* SamPassword = "sam's own password";
		st_id RedSmall = 0, BlueSmall = 0, Far = 0, FarRed = 0, Request = 0; // the blue one is archived, the far one of the other company
		Server::FHeaders AsSeller{}, AsBuyer{};

		FTradeWorld() noexcept(false)
		{
			CHECK(Install({"purchase"}));
			GiveImportRole(Sam);
			GiveImportRole(Nia);
			AsSystem([&](FEnv& Env)
			{
				RedSmall = Combine(BikeOf(Env), {Red, Small}).Id();
				BlueSmall = Combine(BikeOf(Env), {Blue, Small}).Id();
				Base::Write(Env["product.product"].Browse({BlueSmall}), Env.Vals({{"active", false}}));
				Far = Base::Create(Env["product.product"], Env.Vals({{"name", "Far bike"}, {"company_id", FValue::Ref(South)}})).Id();
				Offer(Env, Far, Red);
				FarRed = Combine(Env["product.product"].Browse({Far}), {Red}).Id();
				const st_id Role = Env.Ref("purchase.group_purchase_user").Id();
				Base::Write(Env["res.users"].Browse({Nia}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Base::Write(Env["res.users"].Browse({Sam}), Env.Vals({{"password", SamPassword}, {"must_change_password", false}}));
				Request = Base::Create(Env["purchase.order"], Env.Vals({{"partner_id", FValue::Ref(Partner)}, {"user_id", FValue::Ref(Nia)}, {"company_id", FValue::Ref(Company)}, {"picking_type_id", FValue::Ref(Receipts)}})).Id();
				Env.Commit();
			});
			AsSeller = MustLogIn("sam", SamPassword);
			AsBuyer = MustLogIn("nia", NiaPw);
		}
		FTradeWorld(const FTradeWorld&) = delete;
		FTradeWorld& operator=(const FTradeWorld&) = delete;
		FTradeWorld(FTradeWorld&&) = delete;
		FTradeWorld& operator=(FTradeWorld&&) = delete;
		~FTradeWorld() = default;
	};

	// What typing this in a box finds, or the refusal.
	std::string Typed(const Server::FHeaders& Who, const char* Text, const FJsonDoc& Conditions = FJsonDoc::array())
	{
		const FRemote Answer = On(Who, "product.product", "name_search", {{"name", Text}, {"domain", Conditions}, {"limit", 8}});
		if (Answer.Status != 200)
		{
			return Answer.Body.dump();
		}
		FJsonDoc Ids = FJsonDoc::array();
		for (const FJsonDoc& One : Answer.Body["result"])
		{
			Ids.push_back(One[0]);
		}
		return Ids.dump();
	}
	// What a search with these conditions finds, or the refusal.
	std::string Searched(const Server::FHeaders& Who, const FJsonDoc& Conditions)
	{
		const FRemote Answer = On(Who, "product.product", "search", {{"domain", Conditions}, {"order", "id"}});
		return Answer.Status == 200 ? Answer.Body["ids"].dump() : Answer.Body.dump();
	}
	std::string ListOf(const std::vector<st_id>& Ids)
	{
		return FJsonDoc(Ids).dump();
	}

	void TradeTests()
	{
		Run("variants: who only sells or only buys finds products by name and by their combination, and nothing of the values", []
		{
			const FTradeWorld World;
			for (const Server::FHeaders& Who : {World.AsSeller, World.AsBuyer})
			{
				CHECK_EQ(Typed(Who, "Desk"), ListOf({World.Desk}));
				CHECK_EQ(Typed(Who, "red bike"), ListOf({World.RedSmall})); // not the one of the other company
				CHECK_EQ(Typed(Who, "blue bike"), "[]");                    // archived
				CHECK_EQ(Typed(Who, "blue bike", {{"active", "=", false}}), ListOf({World.BlueSmall}));
				CHECK_EQ(Searched(Who, {{"combination_words", "ilike", "s, red"}}), ListOf({World.RedSmall}));
				CHECK_EQ(Searched(Who, {{"combination_words", "ilike", "blue"}}), "[]");
				CHECK_EQ(Searched(Who, {{"combination_words", "ilike", "blue"}, {"active", "=", false}}), ListOf({World.BlueSmall}));
				CHECK_EQ(Searched(Who, {{"combination_words", "not ilike", "red"}, {"name", "ilike", "bike"}}), ListOf({World.Bike}));
				CheckRefused(On(Who, "product.attribute.value", "search", FJsonDoc::object()).Body.dump(), "there is no model 'product.attribute.value'");
				CHECK_EQ(On(Who, "product.product", "read", {{"ids", {World.RedSmall}}, {"fields", {"combination_words"}}}).Body["records"][0].value("combination_words", std::string()), "Red, S");
				CHECK(On(Who, "product.attribute.value", "read", {{"ids", {World.Red}}, {"fields", {"name"}}}).Status != 200);
				CHECK(On(Who, "product.product", "search", {{"domain", {{"combination_value_ids", "in", {World.Red}}}}}).Status != 200);
				CHECK(On(Who, "product.product", "search", {{"domain", {{"combination_value_ids.name", "ilike", "red"}}}}).Status != 200);
			}
		});

		Run("variants: who only sells or only buys brings lines over by the name of a product, and reads which name there is not", []
		{
			const FTradeWorld World;
			for (const auto& [Who, Model, Quantity, Order] : {std::tuple{World.AsSeller, "sale.order.line", "product_uom_qty", World.Other}, {World.AsBuyer, "purchase.order.line", "product_qty", World.Request}})
			{
				const auto Import = [&](const char* Name)
				{ return On(Who, Model, "import", {{"fields", {"order_id/.id", "product_id", Quantity}}, {"rows", FJsonDoc::array({{std::to_string(Order), Name, "2"}})}, {"mode", "save"}}).Body; };
				CHECK_EQ(Import("desk").value("created", 0), 1);
				CheckRefused(Import("Red bike").dump(), "There is no 'Red bike' in Product");
			}
		});

		Run("variants: a combination is found by the whole name orders give it, wherever brackets stand in the name and in the values", []
		{
			const FTradeWorld World;
			st_id Bolt = 0, Screw = 0, BlueScrew = 0, OurNut = 0, Tagged = 0, LongRed = 0, LongDark = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Dark = FTradeWorld::MakeValue(Env, World.Color, "Blue (very dark)");
				const auto Make = [&](const char* Name, st_id Company = 0)
				{
					const st_id Made = Base::Create(Env["product.product"], Env.Vals({{"name", Name}, {"company_id", FValue::Ref(Company != 0 ? Company : World.Company)}})).Id();
					FTradeWorld::Offer(Env, Made, World.Red);
					FTradeWorld::Offer(Env, Made, Dark);
					return Env["product.product"].Browse({Made});
				};
				Bolt = Combine(Make("Bolt (old)"), {World.Red}).Id();
				const FRecordset Screws = Make("Screw");
				FTradeWorld::Offer(Env, Screws.Id(), World.Blue);
				Screw = Combine(Screws, {Dark}).Id();
				BlueScrew = Combine(Screws, {World.Blue}).Id();
				Base::Write(Env["product.product"].Browse({Screw}), Env.Vals({{"default_code", "SC 10"}}));
				Base::Write(Env["product.product"].Browse({BlueScrew}), Env.Vals({{"default_code", "SC 1"}}));
				Combine(Make("Wing nut", World.South), {World.Red});
				OurNut = Combine(Make("Wing nut of brass"), {World.Red}).Id();
				Tagged = Combine(Make("[Used] washer"), {World.Red}).Id();
				Base::Write(Env["product.product"].Browse({World.RedSmall}), Env.Vals({{"default_code", "RB S"}}));
				const FRecordset Long = Make("A nail that is good for walls and for wood"); // more words than are looked at
				LongRed = Combine(Long, {World.Red}).Id();
				LongDark = Combine(Long, {Dark}).Id();
				Env.Commit();
			});
			for (const Server::FHeaders& Who : {World.AsSeller, World.AsBuyer})
			{
				for (const char* const Text : {"City bike (Red, S)", "city bike (red, s) ", "City bike (Re", "City bike (Red, ", "City bike (Red, S", "[RB S] City bike (Red, S)", "[rb s] city bike (red, s", "[RB S] bike"})
				{
					CHECK_EQ(Text + Typed(Who, Text), Text + ListOf({World.RedSmall}));
				}
				CHECK_EQ(Typed(Who, "City bike (Blue, S)"), "[]"); // archived
				CHECK_EQ(Typed(Who, "City bike (Green, S)"), "[]");
				CHECK_EQ(Typed(Who, "Far bike (Red)"), "[]"); // of the other company
				CHECK_EQ(Typed(Who, "Bolt (old) (Red)"), ListOf({Bolt}));
				CHECK_EQ(Typed(Who, "Bolt (old) red"), ListOf({Bolt}));
				CHECK_EQ(Typed(Who, "Screw (Blue (very dark))"), ListOf({Screw}));
				CHECK_EQ(Typed(Who, "Screw (Blue (very dark)"), ListOf({Screw}));
				CHECK_EQ(Typed(Who, "screw (blue"), ListOf({Screw, BlueScrew}));
				CHECK_EQ(Typed(Who, "screw (blue)"), ListOf({BlueScrew})); // a whole name, though the other one has these words too
				CHECK_EQ(Typed(Who, "[SC 1] Screw (Blue)"), ListOf({BlueScrew}));
				CHECK_EQ(Typed(Who, "Wing nut (Red)"), ListOf({OurNut})); // nothing tells that the other company has one of just that name
				CHECK_EQ(Typed(Who, "[Used] washer (Red)"), ListOf({Tagged}));
				CHECK_EQ(Typed(Who, "red [Used] washer"), ListOf({Tagged})); // brackets further on are no code
				CHECK_EQ(Typed(Who, "[RB M] City bike (Red, S)"), "[]");     // the code of none
				CHECK_EQ(Typed(Who, "[RB S City bike (Red, S)"), "[]");
				for (const char* const End : {"", ")"}) // as long as the last bracket is missing the choice has to be among the words looked at
				{
					CHECK_EQ(Typed(Who, (std::string("A nail that is good for walls and for wood (Red") + End).c_str()), ListOf({LongRed}));
					CHECK_EQ(Typed(Who, (std::string("A nail that is good for walls and for wood (Blue (very dark)") + End).c_str()), ListOf({LongDark}));
				}
				CHECK_EQ(Typed(Who, "()"), "[]");
				CHECK_EQ(Typed(Who, "(()"), "[]");
				CHECK_EQ(Typed(Who, "(", {{"name", "ilike", "City"}}), "[]");
			}
		});

		Run("variants: a line of a combination that a seller or a buyer exports is brought over again as it was", []
		{
			const FTradeWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("base.group_allow_export").Id();
				Base::Write(Env["res.users"].Browse({World.Sam, World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			for (const auto& [Who, Model, Quantity, Order] : {std::tuple{World.AsSeller, "sale.order.line", "product_uom_qty", World.Other}, {World.AsBuyer, "purchase.order.line", "product_qty", World.Request}})
			{
				const FJsonDoc Fields{"order_id/.id", "product_id", Quantity};
				const FRemote Made = On(Who, Model, "create", {{"values", {{"order_id", Order}, {"product_id", World.RedSmall}, {Quantity, 3}}}});
				const FRemote File = On(Who, Model, "export", {{"ids", {Made.Body.value("id", st_id(0))}}, {"fields", Fields}, {"format", "csv"}});
				CHECK_EQ(File.Error(), std::string());
				std::string Csv;
				CHECK(Core::Crypto::FromBase64(File.Body.value("data", "?"), Core::Crypto::EBase64::Standard, Csv));
				const std::vector<std::vector<std::string>> Rows = Core::Sheets::Read(Csv).Rows;
				CHECK_EQ(Rows.back().at(1), "City bike (Red, S)");
				const FRemote Again = On(Who, Model, "import", {{"fields", Fields}, {"rows", FJsonDoc::array({Rows.back()})}, {"mode", "save"}});
				CHECK_EQ(Again.Body.value("created", 0), 1);
				CHECK_EQ(On(Who, Model, "count", {{"domain", {{"product_id", "=", World.RedSmall}, {"order_id", "=", Order}, {Quantity, "=", 3}}}}).Body.value("count", 0), 2);
			}
		});
	}

	// One who writes orders, one order of theirs, and what its lines are called.
	struct FSide
	{
		Server::FHeaders Who{};
		st_id User = 0, Order = 0;
		const char* Model = "";
		const char* Lines = "";
		const char* Quantity = "";
		const char* Price = "";
		const char* Paper = "";
	};
	std::vector<FSide> SidesOf(const FTradeWorld& World)
	{
		return {{.Who = World.AsSeller, .User = World.Sam, .Order = World.Other, .Model = "sale.order", .Lines = "sale.order.line", .Quantity = "product_uom_qty", .Price = "price", .Paper = "sale.document_order"},
		        {.Who = World.AsBuyer, .User = World.Nia, .Order = World.Request, .Model = "purchase.order", .Lines = "purchase.order.line", .Quantity = "product_qty", .Price = "price_unit", .Paper = "purchase.document_purchase_order"}};
	}
	FRemote AddLine(const FSide& Side, const Server::FHeaders& Who, st_id Product)
	{
		return On(Who, Side.Lines, "create", FJsonDoc{{"values", {{"order_id", Side.Order}, {"product_id", Product}, {Side.Quantity, 1}}}});
	}
	// What a new line of one of this product says, and what it costs: "Desk, 1.0". Or the refusal.
	std::string LineFor(const FSide& Side, st_id Product)
	{
		const FRemote Made = AddLine(Side, Side.Who, Product);
		if (Made.Status != 200)
		{
			return Made.Body.dump();
		}
		const FRemote Read = On(Side.Who, Side.Lines, "read", FJsonDoc{{"ids", {Made.Body["id"].get<st_id>()}}, {"fields", {"name", Side.Price}}});
		const FJsonDoc& Line = Read.Body.at("records").at(0);
		return Line.at("name").get<std::string>() + ", " + Line.at(Side.Price).dump();
	}
	// What the lines of the order are called on its paper, as who wrote it prints it.
	std::string PrintedLines(const FSide& Side)
	{
		std::string Out;
		AsUser(Side.User, [&](FEnv& Env)
		{
			const FRecordset Order = Env[Side.Model].Browse({Side.Order});
			const std::string Layout(Base::GetView(Order, Env.Ref(Side.Paper).Id(), "document").Get("arch").AsStr());
			for (const Documents::FPart& Part : Documents::Fill(Order, Layout).Parts)
			{
				for (const std::vector<std::string>& Row : Part.Rows)
				{
					Out += Row.at(0) + ";";
				}
			}
		});
		return Out;
	}
	// Says that the vendor of the request charges so much for a product, with whatever else is given.
	void Charge(const FTradeWorld& World, st_id Product, double Price, std::initializer_list<std::pair<std::string_view, FValue>> More = {})
	{
		AsSystem([&](FEnv& Env)
		{
			FVals Values = Env.Vals({{"partner_id", FValue::Ref(World.Partner)}, {"product_id", FValue::Ref(Product)}, {"price", Price}});
			for (const auto& [Field, Value] : More)
			{
				Values.Set(Field, Value);
			}
			Base::Create(Env["product.supplierinfo"], Values);
			Env.Commit();
		});
	}

	void WordTests()
	{
		Run("variants: a line of an order and its paper say which combination it is, also under a vendor's own name for the product", []
		{
			const FTradeWorld World;
			const std::vector<FSide> Sides = SidesOf(World);
			CHECK_EQ(LineFor(Sides[0], World.RedSmall), "City bike (Red, S), 110.0");
			CHECK_EQ(LineFor(Sides[0], World.Desk), "Desk, 1.0");
			CHECK_EQ(PrintedLines(Sides[0]), "line;City bike (Red, S);Desk;");
			CHECK_EQ(LineFor(Sides[1], World.RedSmall), "City bike (Red, S), 0.0");
			Charge(World, World.Bike, 50, {{"product_name", "Stadtrad"}, {"product_code", "SR"}});
			CHECK_EQ(LineFor(Sides[1], World.RedSmall), "[SR] Stadtrad (Red, S), 50.0");
			CHECK_EQ(LineFor(Sides[1], World.Desk), "Desk, 0.0");
			CHECK_EQ(PrintedLines(Sides[1]), "City bike (Red, S);[SR] Stadtrad (Red, S);Desk;");
			for (const FSide& Side : Sides) // while the line is still typed
			{
				const FRemote Typing = On(Side.Who, Side.Lines, "onchange", FJsonDoc{{"values", {{"order_id", Side.Order}, {"product_id", World.RedSmall}, {Side.Quantity, 1}}}, {"field", "product_id"}});
				CheckRefused(Typing.Body.dump(), " (Red, S)\"");
			}
		});
	}

	void PriceTests()
	{
		Run("variants: a price rule for a product with choices holds for its combinations, and one of a combination's own goes before it", []
		{
			const FTradeWorld World;
			const FSide Sale = SidesOf(World)[0];
			st_id List = 0, RedMedium = 0;
			const auto AddRule = [&](st_id Product, double Price)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Create(Env["product.pricelist.item"], Env.Vals({{"pricelist_id", FValue::Ref(List)}, {"applied_on", "0_product_variant"}, {"product_id", FValue::Ref(Product)}, {"fixed_price", Price}}));
					Env.Commit();
				});
			};
			AsSystem([&](FEnv& Env)
			{
				RedMedium = Combine(World.BikeOf(Env), {World.Red, World.Medium}).Id();
				List = Base::Create(Env["product.pricelist"], Env.Vals({{"name", "Friends"}})).Id();
				Base::Write(Env["sale.order"].Browse({Sale.Order}), Env.Vals({{"pricelist_id", FValue::Ref(List)}}));
				Env.Commit();
			});
			CHECK_EQ(LineFor(Sale, World.RedSmall), "City bike (Red, S), 110.0");
			AddRule(World.Bike, 80);
			CHECK_EQ(LineFor(Sale, World.RedSmall), "City bike (Red, S), 80.0");
			AddRule(World.RedSmall, 90);
			CHECK_EQ(LineFor(Sale, World.RedSmall), "City bike (Red, S), 90.0");
			CHECK_EQ(LineFor(Sale, RedMedium), "City bike (Red, M), 80.0"); // it is no other one's
			CHECK_EQ(LineFor(Sale, World.Desk), "Desk, 1.0");
		});

		Run("variants: what a vendor charges for a product with choices is what its combinations cost, unless they charge less for one", []
		{
			const FTradeWorld World;
			const FSide Purchase = SidesOf(World)[1];
			st_id RedMedium = 0;
			AsSystem([&](FEnv& Env)
			{
				RedMedium = Combine(World.BikeOf(Env), {World.Red, World.Medium}).Id();
				Env.Commit();
			});
			Charge(World, World.Bike, 7, {{"company_id", FValue::Ref(World.South)}});
			CHECK_EQ(LineFor(Purchase, World.RedSmall), "City bike (Red, S), 0.0"); // which the other company pays
			Charge(World, World.Bike, 50);
			CHECK_EQ(LineFor(Purchase, World.RedSmall), "City bike (Red, S), 50.0");
			Charge(World, World.RedSmall, 45);
			CHECK_EQ(LineFor(Purchase, World.RedSmall), "City bike (Red, S), 45.0");
			CHECK_EQ(LineFor(Purchase, RedMedium), "City bike (Red, M), 50.0");
			CHECK_EQ(LineFor(Purchase, World.Desk), "Desk, 0.0");
		});
	}

	void RefusalTests()
	{
		Run("variants: a product with choices is refused on an order when the line is saved, goods and services alike, and from the catalogue", []
		{
			const FTradeWorld World;
			constexpr const char* AskSomebody = "Choose the product of one combination, or ask an Inventory administrator to make it.";
			for (const char* Kind : {"consu", "service"})
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(World.BikeOf(Env), Env.Vals({{"type", Kind}}));
					Env.Commit();
				});
				for (const FSide& Side : SidesOf(World))
				{
					const std::string Before = PrintedLines(Side);
					CheckRefused(LineFor(Side, World.Bike), AskSomebody);
					CheckRefused(AddLine(Side, World.AsAdmin, World.Bike).Body.dump(), "and press");
					const auto Put = [&](st_id Product)
					{ return On(Side.Who, Side.Model, "call/catalog_put", FJsonDoc{{"ids", {Side.Order}}, {"args", {Product, 2}}}); };
					CheckRefused(Put(World.Bike).Body.dump(), AskSomebody);
					CHECK_EQ(PrintedLines(Side), Before);
					const FRemote Made = AddLine(Side, Side.Who, World.RedSmall);
					CHECK_EQ(Made.Status, 200);
					const st_id Line = Made.Body.value("id", st_id(0));
					CheckRefused(Write(Side.Who, Side.Lines, Line, {{"product_id", World.Bike}}).Body.dump(), AskSomebody);
					CHECK_EQ(On(Side.Who, Side.Lines, "unlink", {{"ids", {Line}}}).Status, 200);
					CHECK_EQ(Put(World.RedSmall).Status, 200);
					CHECK_EQ(Put(World.RedSmall).Status, 200);
				}
			}
		});

		Run("variants: a purchase agreement takes a combination, and not the product with the choices", []
		{
			const FTradeWorld World;
			CHECK(Install({"purchase_requisition"}));
			AsUser(World.Nia, [&](FEnv& Env)
			{
				const FRecordset Agreement = Base::Create(Env["purchase.requisition"], Env.Vals({{"vendor_id", FValue::Ref(World.Partner)}}));
				const auto Agree = [&](st_id Product)
				{ return Base::Create(Env["purchase.requisition.line"], Env.Vals({{"requisition_id", FValue::Ref(Agreement.Id())}, {"product_id", FValue::Ref(Product)}, {"product_qty", 1.0}, {"price_unit", 5.0}})); };
				CHECK_EQ(Agree(World.RedSmall).Num(), size_t(1));
				CheckRefused(RefusalOf([&]
				{ Agree(World.Bike); }),
				             "comes in several choices");
			});
		});

		Run("variants: a product of another company, with choices or made of them, is refused on an order without a word of what it is", []
		{
			const FTradeWorld World;
			for (const FSide& Side : SidesOf(World))
			{
				for (const st_id Product : {World.Far, World.FarRed})
				{
					const FRemote Refused = AddLine(Side, Side.Who, Product);
					CHECK(Refused.Status != 200);
					const std::string Words = Refused.Body.dump();
					CHECK(!HasPart(Words, "Far bike") && !HasPart(Words, "choices") && !HasPart(Words, "Red"));
				}
			}
		});
	}

	void BoxTests()
	{
		Run("variants: where only what is sold is asked for, a product with choices is not offered, and its combinations are", []
		{
			const FTradeWorld World;
			CHECK_EQ(Typed(World.AsSeller, "city", {{"sale_ok", "=", true}}), ListOf({World.RedSmall}));
			CHECK_EQ(Typed(World.AsSeller, "", {{"sale_ok", "=", true}, {"id", "in", {World.Bike, World.Desk}}}), ListOf({World.Desk}));
			CHECK_EQ(Typed(World.AsSeller, "city"), ListOf({World.Bike, World.RedSmall})); // a price rule may name it
			AsSystem([&](FEnv& Env)
			{
				Base::Write(World.BikeOf(Env), Env.Vals({{"sale_ok", false}}));
				Env.Commit();
			});
			CHECK_EQ(Typed(World.AsSeller, "city", {{"sale_ok", "=", true}}), "[]");
			CHECK_EQ(Typed(World.AsSeller, "city", {{"sale_ok", "=", false}}), ListOf({World.Bike, World.RedSmall}));
		});
	}

	void AppsVariantOrderTestsEach()
	{
		TradeTests();
		WordTests();
		PriceTests();
		RefusalTests();
		BoxTests();
	}
} // namespace

extern const FArea AppsVariantOrderTests;
constinit const FArea AppsVariantOrderTests("variants on orders", {}, AppsVariantOrderTestsEach);
