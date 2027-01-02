// What vendors charge: which of their prices a line takes for a product, quantity, unit, currency, day and company, and what
// a buyer types by hand and keeps.
#include "Harness.h"
#include "PurchaseWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "purchase/Purchase.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>
#include <vector>

using namespace Strata;
using namespace PurchaseWorld;

namespace
{
	// A line of the lamp made on a request to Acme of 2026-05-10, without a price: what it was filled in with.
	FRecordset Priced(const FEnv& Env, const FPurchaseWorld& World, double Quantity, st_id Unit = 0)
	{
		const FRecordset Order = World.Request(Env, {});
		Base::Write(Order, Env.Vals({{"date_order", FValue(FDatetimeValue::Of(2026, 5, 10, 8))}}));
		FVals Values = Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Product)}, {"product_qty", FValue(Quantity)}});
		if (Unit != 0)
		{
			Values.Set("uom_id", FValue::Ref(Unit));
		}
		return Base::Create(Env["purchase.order.line"], Values);
	}
	double PriceOf(const FRecordset& Line)
	{
		return Line.Get("price_unit").AsFloat();
	}

	void ChoiceTests()
	{
		Run("purchase prices: a line takes the price its quantity reaches, with its discount, description and day", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 10, {{"delay", 3}, {"product_code", "AC-7"}, {"product_name", "Glow"}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 8, {{"min_qty", FValue(100.0)}, {"delay", 14}, {"discount", FValue(5.0)}});
			FPurchaseWorld::Charges(World.Bolt, World.Product, 1);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Few = Priced(Env, World, 99.9999);
				CHECK_EQ(PriceOf(Few), 10.0);
				CHECK_EQ(Few.Get("discount").AsFloat(), 0.0);
				CHECK_EQ(std::string(Few.Get("name").AsStr()), "[AC-7] Glow");
				CHECK(Few.Get("date_planned").AsDatetime() == FDatetimeValue::Of(2026, 5, 13, 8));
				const FRecordset Many = Priced(Env, World, 100);
				CHECK_EQ(PriceOf(Many), 8.0);
				CHECK_EQ(Many.Get("discount").AsFloat(), 5.0);
				CHECK_EQ(std::string(Many.Get("name").AsStr()), "Lamp");
				CHECK(Many.Get("date_planned").AsDatetime() == FDatetimeValue::Of(2026, 5, 24, 8));
				CHECK_EQ(Many.Get("price_subtotal").AsFloat(), 760.0);
			});
		});

		Run("purchase prices: where one of a vendor's prices is chosen, each says from how much and what it costs behind the vendor's name", []
		{
			const FPurchaseWorld World;
			const st_id Few = FPurchaseWorld::Charges(World.Acme, World.Product, 10.5);
			const st_id Many = FPurchaseWorld::Charges(World.Acme, World.Product, 80, {{"min_qty", FValue(12.0)}, {"uom_id", FValue::Ref(World.Dozens)}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Prices = Env["product.supplierinfo"];
				const std::string Dozens(Env["uom.uom"].Browse({World.Dozens}).Get("name").AsStr());
				const std::string OfMany(Base::DisplayName(Prices.Browse({Many})));
				CHECK(OfMany.starts_with("Acme (12"));
				CHECK(OfMany.find(" " + Dozens + " - ") != std::string::npos);
				CHECK(OfMany.find("80.00") != std::string::npos);
				const std::string OfFew(Base::DisplayName(Prices.Browse({Few})));
				CHECK(OfFew.starts_with("Acme (0"));
				CHECK(OfFew.find("10.50") != std::string::npos);
				CHECK_EQ(std::string(Base::DisplayName(Prices.Browse({}))), "");
			});
		});

		Run("purchase prices: a vendor without a price for so little leaves the price to the buyer", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 8, {{"min_qty", FValue(10.0)}, {"delay", 4}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Line = Priced(Env, World, 9);
				CHECK_EQ(PriceOf(Line), 0.0);
				CHECK(Line.Get("date_planned").AsDatetime() == FDatetimeValue::Of(2026, 5, 10, 8));
			});
		});

		Run("purchase prices: a price per dozen is worked out for units, and its least quantity is counted in dozens", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 30, {{"min_qty", FValue(2.0)}, {"uom_id", FValue::Ref(World.Dozens)}});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(PriceOf(Priced(Env, World, 23)), 0.0);
				CHECK_EQ(PriceOf(Priced(Env, World, 24)), 2.5);
				CHECK_EQ(PriceOf(Priced(Env, World, 2, World.Dozens)), 30.0);
				CHECK_EQ(PriceOf(Priced(Env, World, 1.9, World.Dozens)), 0.0);
			});
		});

		Run("purchase prices: a price in another currency is turned into the order's at the rate of the day", []
		{
			const FPurchaseWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Home = Env["res.company"].Browse({World.Company}).Related("currency_id");
				const FRecordset Euro = Env.Ref(Home.Id() == Env.Ref("base.EUR").Id() ? "base.USD" : "base.EUR");
				Base::Write(Euro, Env.Vals({{"active", true}}));
				Base::Create(Env["res.currency.rate"], Env.Vals({{"currency_id", FValue::Ref(Euro.Id())}, {"company_id", FValue::Ref(World.Company)}, {"name", FValue(FDateValue::Of(2026, 1, 1))}, {"rate", FValue(0.8)}}));
				Base::Create(Env["res.currency.rate"], Env.Vals({{"currency_id", FValue::Ref(Euro.Id())}, {"company_id", FValue::Ref(World.Company)}, {"name", FValue(FDateValue::Of(2026, 5, 11))}, {"rate", FValue(0.5)}}));
				Base::Create(Env["product.supplierinfo"], Env.Vals({{"partner_id", FValue::Ref(World.Acme)}, {"product_id", FValue::Ref(World.Product)}, {"price", FValue(8.0)}, {"currency_id", FValue::Ref(Euro.Id())}, {"company_id", FValue::Ref(World.Company)}}));
				CHECK_EQ(PriceOf(Priced(Env, World, 1)), 10.0);
			});
		});

		Run("purchase prices: a price holds from its first day to its last, and in its own company", []
		{
			const FPurchaseWorld World;
			const auto Day = [](int Of) noexcept
			{ return FValue(FDateValue::Of(2026, 5, Of)); };
			FPurchaseWorld::Charges(World.Acme, World.Product, 1, {{"date_end", Day(9)}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 2, {{"date_start", Day(11)}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 3, {{"company_id", FValue::Ref(World.South)}});
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(PriceOf(Priced(Env, World, 1)), 0.0); });
			FPurchaseWorld::Charges(World.Acme, World.Product, 7, {{"date_start", Day(10)}, {"date_end", Day(10)}, {"company_id", FValue()}});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(PriceOf(Priced(Env, World, 1)), 7.0);
				CHECK_ERROR("cannot be before its first", Base::Create(Env["product.supplierinfo"], Env.Vals({{"partner_id", FValue::Ref(World.Acme)}, {"product_id", FValue::Ref(World.Product)}, {"date_start", Day(3)}, {"date_end", Day(2)}})));
				CHECK_ERROR("is not measured in", Base::Create(Env["product.supplierinfo"], Env.Vals({{"partner_id", FValue::Ref(World.Acme)}, {"product_id", FValue::Ref(World.Product)}, {"uom_id", FValue::Ref(Env.Ref("stock.uom_kg").Id())}})));
			});
		});

		Run("purchase prices: of a vendor's prices the cheapest that is reached is taken, whatever its place in the list", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 10, {{"sequence", 1}, {"delay", 1}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 8, {{"sequence", 2}, {"min_qty", 100.0}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 12, {{"sequence", 0}, {"min_qty", 5.0}});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(PriceOf(Priced(Env, World, 99)), 10.0);
				CHECK_EQ(PriceOf(Priced(Env, World, 100)), 8.0);
			});
			FPurchaseWorld::Charges(World.Acme, World.Product, 14, {{"sequence", 3}, {"discount", 50.0}});
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(PriceOf(Priced(Env, World, 100)), 14.0); });
			FPurchaseWorld::Charges(World.Acme, World.Product, 7, {{"sequence", 2}, {"delay", 9}}); // as cheap: the place in the list decides
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(PriceOf(Priced(Env, World, 100)), 7.0); });
		});

		Run("purchase prices: somebody at a vendor sells at the vendor's prices", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 6);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {});
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(Base::Create(Env["res.partner"], Env.Vals({{"name", "Jo"}, {"parent_id", FValue::Ref(World.Acme)}})).Id())}}));
				const FRecordset Line = Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(World.Product)}}));
				CHECK_EQ(PriceOf(Line), 6.0);
			});
		});
	}

	void VendorTests()
	{
		Run("purchase prices: an order that goes to another vendor takes their price, day and words, and keeps what was typed", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 8, {{"delay", 2}, {"product_code", "AC-7"}});
			FPurchaseWorld::Charges(World.Bolt, World.Product, 11, {{"delay", 6}, {"discount", 10.0}, {"product_code", "B-1"}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Follows = Priced(Env, World, 1);
				const FRecordset Order = Follows.Related("order_id");
				const auto Add = [&](st_id Item, const char* Field, const FValue& Value)
				{
					const FRecordset Line = Base::Create(Env["purchase.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(Item)}}));
					Base::Write(Line, Env.Vals({{Field, Value}}));
					return Line;
				};
				const FRecordset PriceTyped = Add(World.Product, "price_unit", FValue(7.5));
				const FRecordset WordsTyped = Add(World.Product, "name", "The red one");
				const FRecordset Unsold = Add(World.Desk, "price_unit", FValue(3.0));
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}}));
				CHECK_EQ(PriceOf(Follows), 11.0);
				CHECK_EQ(Follows.Get("discount").AsFloat(), 10.0);
				CHECK_EQ(std::string(Follows.Get("name").AsStr()), "[B-1] Lamp");
				CHECK(Follows.Get("date_planned").AsDatetime() == FDatetimeValue::Of(2026, 5, 16, 8));
				CHECK_EQ(PriceOf(PriceTyped), 7.5);
				CHECK(PriceTyped.Get("date_planned").AsDatetime() == FDatetimeValue::Of(2026, 5, 12, 8));
				CHECK_EQ(PriceOf(WordsTyped), 11.0);
				CHECK_EQ(std::string(WordsTyped.Get("name").AsStr()), "The red one");
				CHECK_EQ(PriceOf(Unsold), 3.0);
				Base::Write(Follows, Env.Vals({{"price_unit", 8.0}})); // the former vendor's, but typed since
				Base::Write(Order, Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}}));
				CHECK_EQ(PriceOf(Follows), 8.0);
			});
		});

		Run("purchase prices: the price of a vendor who is archived since is still known as theirs", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 8);
			FPurchaseWorld::Charges(World.Bolt, World.Product, 11);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Line = Priced(Env, World, 1);
				Base::Write(Env["res.partner"].Browse({World.Acme}), Env.Vals({{"active", false}}));
				Base::Write(Line.Related("order_id"), Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}}));
				CHECK_EQ(PriceOf(Line), 11.0);
			});
		});

		Run("purchase prices: a form filled in for one vendor and saved for another takes the prices of the other", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 8, {{"product_code", "AC-7"}});
			FPurchaseWorld::Charges(World.Bolt, World.Product, 11);
			const FJsonDoc Chosen = Shown(World.AsBuyer, "purchase.order.line", {{"product_id", World.Product}, {"product_qty", 1}}, "product_id", {{"order_vendor", World.Acme}, {"order_company", World.Company}});
			CHECK_EQ(Chosen.at("priced_for_id").get<st_id>(), World.Acme);
			FJsonDoc Line{{"product_id", World.Product}, {"product_qty", 1}};
			for (const char* Kept : {"price_unit", "technical_price_unit", "name", "technical_name", "priced_for_id"}) // the form's own
			{
				Line[Kept] = Chosen.at(Kept);
			}
			FJsonDoc const Unasked{{"product_id", World.Product}, {"product_qty", 1}, {"price_unit", 0}, {"priced_for_id", nullptr}}; // chosen before any vendor
			const auto Lines = FJsonDoc::array({FJsonDoc::array({0, 0, Line}), FJsonDoc::array({0, 0, Unasked})});
			const FRemote Made = On(World.AsBuyer, "purchase.order", "create", FJsonDoc{{"values", {{"partner_id", World.Bolt}, {"picking_type_id", World.Receipts}, {"order_line", Lines}}}});
			CHECK_EQ(Made.Status, 200);
			AsSystem([&](FEnv& Env)
			{
				for (const FRecordset&& One : LinesOf(OrderIn(Env, Made.Body.at("id").get<st_id>())))
				{
					CHECK_EQ(PriceOf(One), 11.0);
					CHECK_EQ(std::string(One.Get("name").AsStr()), "Lamp");
				}
			});
		});

		Run("purchase prices: every quantity typed asks the vendor of the form for the price, whoever the line was filled in for", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 8);
			FPurchaseWorld::Charges(World.Bolt, World.Product, 11, {{"product_code", "B-1"}});
			FPurchaseWorld::Charges(World.Bolt, World.Product, 9, {{"min_qty", 100.0}, {"product_code", "B-1"}});
			FJsonDoc Line{{"product_id", World.Product}, {"uom_id", World.Units}, {"price_unit", 8}, {"technical_price_unit", 8}, {"name", "Lamp"}, {"technical_name", "Lamp"}, {"priced_for_id", World.Acme}};
			const auto Asks = [&](double Quantity)
			{
				Line["product_qty"] = Quantity;
				const FJsonDoc Said = Shown(World.AsBuyer, "purchase.order.line", Line, "product_qty", {{"order_vendor", World.Bolt}, {"order_company", World.Company}});
				for (const auto& [Field, Value] : Said.items())
				{
					if (Line.contains(Field)) // a form keeps what it can type in, and sends that again
					{
						Line.update(FJsonDoc{{Field, Value}});
					}
				}
				return Line.at("price_unit").get<double>();
			};
			CHECK_EQ(Asks(5), 11.0);
			CHECK_EQ(Asks(100), 9.0);
			CHECK_EQ(Asks(99), 11.0);
			CHECK_EQ(Line.at("name").get<std::string>(), "[B-1] Lamp"); // saving finds nothing more to do for the new vendor
			Line["price_unit"] = 9;                                     // typed, though the vendor charges it for more
			CHECK_EQ(Asks(5), 9.0);
		});

		Run("purchase prices: vendor and currency changed together leave no price of the former vendor", []
		{
			const FPurchaseWorld World;
			st_id Euro = 0;
			AsSystem([&](FEnv& Env)
			{
				Euro = Env.Ref(Env["res.company"].Browse({World.Company}).Related("currency_id").Id() == Env.Ref("base.EUR").Id() ? "base.USD" : "base.EUR").Id();
				Base::Create(Env["res.currency.rate"], Env.Vals({{"currency_id", FValue::Ref(Euro)}, {"company_id", FValue::Ref(World.Company)}, {"name", FValue(FDateValue::Of(2026, 1, 1))}, {"rate", FValue(0.8)}}));
				Env.Commit();
			});
			FPurchaseWorld::Charges(World.Acme, World.Product, 8);
			FPurchaseWorld::Charges(World.Bolt, World.Product, 11, {{"currency_id", FValue::Ref(Euro)}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Line = Priced(Env, World, 1);
				const FRecordset Typed = Base::Create(Line, Env.Vals({{"order_id", Line.Get("order_id")}, {"product_id", FValue::Ref(World.Product)}, {"price_unit", 6.4}})); // what Acme's comes to in the other
				Base::Write(Line.Related("order_id"), Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}, {"currency_id", FValue::Ref(Euro)}}));
				CHECK_EQ(PriceOf(Line), 11.0);
				CHECK_EQ(PriceOf(Typed), 6.4);
			});
		});

		Run("purchase prices: a line that does not know what was filled in counts as typed by hand", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 8);
			FPurchaseWorld::Charges(World.Bolt, World.Product, 11);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Line = Priced(Env, World, 1);
				Base::Write(Line, Env.Vals({{"technical_price_unit", FValue()}, {"technical_name", FValue()}, {"technical_date_planned", FValue()}}));
				const FValue Day = Line.Get("date_planned");
				Base::Write(Line.Related("order_id"), Env.Vals({{"partner_id", FValue::Ref(World.Bolt)}}));
				CHECK_EQ(PriceOf(Line), 8.0);
				CHECK_EQ(std::string(Line.Get("name").AsStr()), "Lamp");
				CHECK(Line.Get("date_planned").AsDatetime() == Day.AsDatetime());
			});
		});
	}

	void FormTests()
	{
		Run("purchase prices: in the form a product brings its price and day, another quantity its own, and a price typed by hand stays", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 24, {{"uom_id", FValue::Ref(World.Dozens)}, {"delay", 2}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 1.5, {{"min_qty", FValue(50.0)}, {"delay", 5}});
			const FJsonDoc Order{{"order_vendor", World.Acme}, {"order_company", World.Company}, {"order_date", "2026-05-10 08:00:00"}};
			const auto Typed = [&](const FJsonDoc& Values, const char* Field)
			{ return Shown(World.AsBuyer, "purchase.order.line", Values, Field, Order); };

			const FJsonDoc Chosen = Typed({{"product_id", World.Product}, {"product_qty", 1}}, "product_id");
			CHECK_EQ(Chosen.at("price_unit").get<double>(), 24.0); // the least the vendor sells: one dozen
			CHECK_EQ(Chosen.at("uom_id").get<st_id>(), World.Dozens);
			CHECK_EQ(Chosen.at("name").get<std::string>(), "Lamp");
			CHECK(Chosen.at("date_planned").get<std::string>().find("2026-05-12") == 0);
			const auto At = [&](double Quantity, double Price, st_id Unit)
			{ return Typed({{"product_id", World.Product}, {"uom_id", Unit}, {"price_unit", Price}, {"technical_price_unit", 2}, {"product_qty", Quantity}}, "product_qty"); };
			CHECK_EQ(At(50, 2, World.Units).at("price_unit").get<double>(), 1.5);
			CHECK(At(50, 2, World.Units).at("date_planned").get<std::string>().find("2026-05-15") == 0);
			CHECK_EQ(At(1, 2, World.Dozens).at("price_unit").get<double>(), 24.0); // the price was filled in, not typed
			CHECK(!At(50, 1.99, World.Units).contains("price_unit"));              // not among what changed
		});

		Run("purchase prices: the forms hold the unit a price is for, also of whoever is shown no units", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 24, {{"uom_id", FValue::Ref(World.Dozens)}});
			for (const char* Model : {"purchase.order", "product.supplierinfo", "product.product"})
			{
				const std::string Form = On(World.AsBuyer, Model, "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, "form"})})}}).Body.at("views").at("form").at("arch").get<std::string>();
				CHECK(Has(Form, "<field name=\"uom_id\" invisible=\"1\"") || Has(Form, "<field name=\"uom_id\" column_invisible=\"1\""));
			}
		});

		Run("purchase prices: a product chosen starts at the least its vendor sells", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 4, {{"min_qty", FValue(20.0)}});
			FPurchaseWorld::Charges(World.Acme, World.Product, 3, {{"min_qty", FValue(60.0)}});
			const FJsonDoc Chosen = Shown(World.AsBuyer, "purchase.order.line", {{"product_id", World.Product}, {"product_qty", 1}}, "product_id", {{"order_vendor", World.Acme}, {"order_company", World.Company}});
			CHECK_EQ(Chosen.at("product_qty").get<double>(), 20.0);
			CHECK_EQ(Chosen.at("price_unit").get<double>(), 4.0);
		});

		Run("purchase prices: a vendor who sells a product for the first time joins its vendors, and once only", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Bolt, World.Product, 5, {{"sequence", 4}});
			FPurchaseWorld::Keep(World.Nia, [&](FEnv& Env)
			{
				const FRecordset Order = World.Request(Env, {{.Product = World.Product, .Quantity = 2, .Price = 36, .Unit = World.Dozens}, {.Product = World.Product, .Quantity = 1, .Price = 9}});
				Order.Call(Purchase::ConfirmOrder);
				const FRecordset Known = Base::Search(Env["product.supplierinfo"], FDomain{{.Field = "partner_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Acme)}});
				CHECK_EQ(Known.Num(), uint32_t{1});
				CHECK_EQ(Known.Get("price").AsFloat(), 36.0);
				CHECK_EQ(Known.Related("uom_id").Id(), World.Dozens);
				CHECK_EQ(Known.Get("sequence").AsInt(), 5);
				CHECK_EQ(Known.Related("company_id").Id(), World.Company);
			});
		});

		Run("purchase prices: a product with more than ten prices takes on no other vendor by itself", []
		{
			const FPurchaseWorld World;
			for (int Count = 0; Count < 10; ++Count)
			{
				FPurchaseWorld::Charges(World.Bolt, World.Product, 5);
				FPurchaseWorld::Charges(World.Bolt, World.Desk, 5);
			}
			FPurchaseWorld::Charges(World.Bolt, World.Desk, 5);
			AsSystem([&](FEnv& Env)
			{
				World.Request(Env, {{.Product = World.Product, .Quantity = 1}, {.Product = World.Desk, .Quantity = 1}}).Call(Purchase::ConfirmOrder);
				CHECK_EQ(Base::Search(Env["product.supplierinfo"], FDomain{{"partner_id", ST_EQ, FValue::Ref(World.Acme)}}).Related("product_id").Id(), World.Product);
			});
		});

		Run("purchase prices: a form without a vendor, or with one out of sight, prices nothing", []
		{
			const FPurchaseWorld World;
			FPurchaseWorld::Charges(World.Acme, World.Product, 24);
			const FJsonDoc Chosen = Shown(World.AsBuyer, "purchase.order.line", {{"product_id", World.Product}, {"product_qty", 1}}, "product_id");
			CHECK_EQ(Chosen.at("name").get<std::string>(), "Lamp");
			CHECK_EQ(Chosen.at("price_unit").get<double>(), 0.0);
			st_id Hidden = 0;
			AsSystem([&](FEnv& Env)
			{
				Hidden = Base::Create(Env["res.partner"], Env.Vals({{"name", "South's own"}, {"company_ids", FValue::Ids({World.South})}})).Id();
				Env.Commit();
			});
			const FJsonDoc Same = Shown(World.AsBuyer, "purchase.order.line", {{"product_id", World.Product}, {"product_qty", 1}}, "product_id", {{"order_vendor", Hidden}, {"order_date", "no day"}});
			CHECK_EQ(Same.at("name").get<std::string>(), "Lamp");
		});
	}

	void AppsPurchasePriceTestsEach()
	{
		ChoiceTests();
		VendorTests();
		FormTests();
	}
} // namespace

extern const FArea AppsPurchasePriceTests;
constinit const FArea AppsPurchasePriceTests("purchase prices", {}, AppsPurchasePriceTestsEach);
