// Discounts of sales (SaleDiscount.h): on a line, on every line of an order, off the whole order, and who is shown them.
#include "SaleStockWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "sale/Sale.h"
#include "worlds/LoginWorld.h"

#include <string>

using namespace SaleStockWorld;

namespace
{
	void SwitchDiscounts(bool bOn)
	{
		AsSystem([&](FEnv& Env)
		{
			Env["res.config.settings"].Call(TMethod<bool(FVals)>{"set_values"}, Env.Vals({{"group_discount_per_so_line", bOn}}));
			Env.Commit();
		});
	}
	double TotalOf(st_id Order)
	{
		double Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = OrderOf(Env, Order).Get(Sale::TotalAmount); });
		return Out;
	}
	// An order of ten lamps at 2.50 and one desk at 5.00, or whatever a line's own values say.
	st_id Quotation(const FSaleWorld& World, double Discount = 0)
	{
		st_id Made = 0;
		FSaleWorld::Keep(World.Sam, [&](FEnv& Env)
		{
			const FRecordset Order = World.MakeOrder(Env);
			Base::Write(World.AddLine(Order, 10), Env.Vals({{"discount", Discount}}));
			Base::Create(Env["sale.order.line"], Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"name", "Setting up"}, {"price", 5.0}}));
			Made = Order.Id();
		});
		return Made;
	}
	// Presses Apply in the window; what was wrong, or "".
	std::string Give(const Server::FHeaders& Who, st_id Order, const char* Kind, double Percentage, double Amount)
	{
		const FRemote Made = On(Who, "sale.order.discount", "create", {{"values", {{"sale_order_id", Order}, {"discount_type", Kind}, {"discount_percentage", Percentage}, {"discount_amount", Amount}}}});
		if (Made.Status != 200)
		{
			return PartOfError(Made.Body, "message");
		}
		const FRemote Pressed = On(Who, "sale.order.discount", "call/action_apply_discount", {{"ids", {Made.Body.at("id")}}});
		return Pressed.Status == 200 ? "" : PartOfError(Pressed.Body, "message");
	}

	void LineTests()
	{
		Run("sale discount: a line costs its price less the discount, rounded once, also where one thing is sold", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Line = World.AddLine(World.MakeOrder(Env), 3);
				const auto Costs = [&](double Quantity, double Price, double Discount)
				{
					Base::Write(Line, Env.Vals({{"product_uom_qty", Quantity}, {"price", Price}, {"discount", Discount}}));
					return Line.Get(Sale::Subtotal);
				};
				CHECK_EQ(Costs(3, 2.5, 0), 7.5);
				CHECK_EQ(Costs(3, 2.5, 10), 6.75);
				CHECK_EQ(Costs(1, 9.99, 50), 5.0);   // 4.995
				CHECK_EQ(Costs(1, 9.995, 0), 9.995); // as it was typed
				CHECK_EQ(Costs(3, 2.5, 100), 0.0);
			});
		});
	}

	void WindowTests()
	{
		Run("sale discount: every line gets the discount, or a line of its own takes a part or an amount off the order", []
		{
			const FSaleWorld World;
			const st_id Order = Quotation(World);
			CHECK_EQ(TotalOf(Order), 30.0);
			CHECK_EQ(Give(World.AsSam, Order, "sol_discount", 10, 0), "");
			CHECK_EQ(TotalOf(Order), 27.0);
			CHECK_EQ(Give(World.AsSam, Order, "so_discount", 12.5, 0), ""); // 3.375
			CHECK_EQ(TotalOf(Order), 23.62);
			CHECK_EQ(Give(World.AsSam, Order, "amount", 0, 3.62), "");
			CHECK_EQ(TotalOf(Order), 20.0);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Lines = OrderOf(Env, Order).Related("line_ids");
				CHECK_EQ(Lines.Num(), 4U);
				CHECK_EQ(Lines[2].Get("name").AsStr(), "Discount 12.5%");
				CHECK_EQ(Lines[3].Get("name").AsStr(), "Discount");
			});
			CHECK(Has(Give(World.AsSam, Order, "sol_discount", 100.5, 0), "between 0 and 100"));
			CHECK(Has(Give(World.AsSam, Order, "sol_discount", -1, 0), "between 0 and 100"));
			CHECK(Has(Give(World.AsSam, Order, "amount", 0, -1), "less than nothing"));
			CHECK_EQ(TotalOf(Order), 20.0);
		});

		Run("sale discount: a locked order's prices stay, and somebody else's order cannot be given one", []
		{
			const FSaleWorld World;
			const st_id Order = Quotation(World);
			AsSystem([&](FEnv& Env)
			{
				Sale::Confirm(OrderOf(Env, Order));
				Sale::Lock(OrderOf(Env, Order));
				Env.Commit();
			});
			CHECK(!Give(World.AsSam, Order, "sol_discount", 10, 0).empty());
			CHECK(!Give(World.AsSam, Order, "amount", 0, 5).empty());
			CHECK(!Give(MustLogIn("sal", SalPw), Order, "amount", 0, 5).empty()); // does not see it
			CHECK_EQ(TotalOf(Order), 30.0);
		});
	}

	void SwitchTests()
	{
		Run("sale discount: whoever sells is shown discounts while they are switched on, and nobody before or after", []
		{
			const FSaleWorld World;
			const auto Shown = [&]
			{ return Has(On(World.AsSam, "sale.order", "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({false, "form"})})}}).Body.at("views").at("form").at("arch").get<std::string>(), "\"discount\""); };
			CHECK(!Shown());
			SwitchDiscounts(true);
			CHECK(Shown());
			SwitchDiscounts(true); // once more changes nothing
			CHECK(Shown());
			SwitchDiscounts(false);
			CHECK(!Shown());
			CHECK_EQ(TotalOf(Quotation(World, 20)), 25.0); // a line that has one keeps it
		});
	}

	void SaleDiscountTestsEach()
	{
		LineTests();
		WindowTests();
		SwitchTests();
	}
} // namespace

extern const FArea AppsSaleDiscountTests;
constinit const FArea AppsSaleDiscountTests("sale discount", {}, SaleDiscountTestsEach);
