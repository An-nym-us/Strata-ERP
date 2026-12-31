// Sales orders (apps/sale): numbering from the sale.order sequence, what an order is worth, a customer's revenue,
// the confirming of an order, and the count of contact writes.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "sale/Sale.h"

#include <cstdint>
#include <string>

using namespace Strata;

namespace
{
	FRecordset MakeOrder(const FEnv& Env, st_id Partner, const char* Name, double Amount = 0.0)
	{
		return Base::Create(Env["sale.order"], Env.Vals({{"name", Name}, {"partner_id", FValue::Ref(Partner)}, {"amount", Amount}}));
	}

	FRecordset AddLine(const FEnv& Env, st_id Order, const char* Name, double Price)
	{
		return Base::Create(Env["sale.order.line"], Env.Vals({{"name", Name}, {"order_id", FValue::Ref(Order)}, {"price", Price}}));
	}

	void NamingTests()
	{
		Run("sale: an order without a name takes the next number of the sale.order sequence, and a real name is kept", []
		{
			FLoginWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Numbered = [&]()
				{ return std::string(Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(World.Partner)}})).Get("name").AsStr()); };
				const auto Named = [&](const char* Name)
				{ return std::string(Base::Create(Env["sale.order"], Env.Vals({{"name", Name}, {"partner_id", FValue::Ref(World.Partner)}})).Get("name").AsStr()); };
				CHECK_EQ(Numbered(), std::string("S00001"));
				CHECK_EQ(Numbered(), std::string("S00002"));
				CHECK_EQ(Named("Mine"), std::string("Mine"));
				CHECK_EQ(Numbered(), std::string("S00003"));   // a name of one's own uses no number
				CHECK_EQ(Named("New"), std::string("S00004")); // "New" is only the placeholder, so it takes one too
				CHECK(Base::Unlink(Env.Ref("sale.seq_sale_order")));
				CHECK_EQ(Numbered(), std::string("New")); // without a sequence the field's own default stands
				CHECK_EQ(Named("New"), std::string("New"));
			});
		});
	}

	void TotalTests()
	{
		Run("sale: an order's total sums its lines, and what is to pay adds its extra amount", []
		{
			FLoginWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = MakeOrder(Env, World.Partner, "T-1", 5.0);
				CHECK_EQ(Order.Get(Sale::TotalAmount), 0.0);        // no lines yet
				CHECK_EQ(Order.Get("amount_total").AsFloat(), 5.0); // the extra amount alone
				const FRecordset First = AddLine(Env, Order.Id(), "First", 12.5);
				CHECK_EQ(Order.Get(Sale::TotalAmount), 12.5);
				CHECK_EQ(Order.Get("amount_total").AsFloat(), 17.5);
				const FRecordset Second = AddLine(Env, Order.Id(), "Second", 2.5);
				CHECK_EQ(Order.Get(Sale::TotalAmount), 15.0);
				CHECK_EQ(Order.Get("amount_total").AsFloat(), 20.0);
				Base::Write(Second, Env.Vals({{"price", 4.0}}));
				CHECK_EQ(Order.Get(Sale::TotalAmount), 16.5);
				CHECK_EQ(Order.Get("amount_total").AsFloat(), 21.5);
				Base::Write(Order, Env.Vals({{"amount", 0.0}})); // the lines alone now
				CHECK_EQ(Order.Get(Sale::TotalAmount), 16.5);
				CHECK_EQ(Order.Get("amount_total").AsFloat(), 16.5);
				CHECK(Base::Unlink(First));
				CHECK_EQ(Order.Get(Sale::TotalAmount), 4.0);
				CHECK_EQ(Order.Get("amount_total").AsFloat(), 4.0);
				CHECK_EQ(Env["sale.order"].Browse({World.Own}).Get("amount_total").AsFloat(), 10.0);
				CHECK_EQ(Env["sale.order"].Browse({World.Other}).Get("amount_total").AsFloat(), 777.25);
			});
		});
	}

	void RevenueTests()
	{
		Run("sale: a customer's revenue is the total of its orders' lines and follows their changes", []
		{
			FLoginWorld World;
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Env["res.partner"].Browse({World.Partner}).Get(Sale::Revenue), 787.25);
				const FRecordset Customer = Base::Create(Env["res.partner"], Env.Vals({{"name", "Big"}, {"email", "big@example.com"}}));
				CHECK_EQ(Customer.Get(Sale::Revenue), 0.0);
				const FRecordset First = MakeOrder(Env, Customer.Id(), "R-1");
				CHECK_EQ(Customer.Get(Sale::Revenue), 0.0); // an order with no lines is worth nothing yet
				AddLine(Env, First.Id(), "Rug", 30.0);
				CHECK_EQ(Customer.Get(Sale::Revenue), 30.0);
				const FRecordset Second = MakeOrder(Env, Customer.Id(), "R-2");
				const FRecordset SecondLine = AddLine(Env, Second.Id(), "Lamp", 12.5);
				CHECK_EQ(Customer.Get(Sale::Revenue), 42.5);
				Base::Write(SecondLine, Env.Vals({{"price", 20.0}}));
				CHECK_EQ(Customer.Get(Sale::Revenue), 50.0);
				const FRecordset Other = Base::Create(Env["res.partner"], Env.Vals({{"name", "Other"}, {"email", "other@example.com"}}));
				Base::Write(Second, Env.Vals({{"partner_id", FValue::Ref(Other.Id())}})); // an order moves to another customer
				CHECK_EQ(Customer.Get(Sale::Revenue), 30.0);
				CHECK_EQ(Other.Get(Sale::Revenue), 20.0);
				CHECK_EQ(Customer.Get("sale_order_count").AsInt(), 1);
				CHECK_EQ(Other.Get("sale_order_count").AsInt(), 1);
				const FRecordset Both = Env["res.partner"].Browse({Customer.Id(), Other.Id()});
				double Sum = 0;
				for (const FRecordset&& One : Both)
				{
					Sum += One.Get(Sale::Revenue);
				}
				CHECK_EQ(Sum, 50.0); // both read in one statement, each its own
				CHECK(Base::Unlink(First));
				CHECK_EQ(Customer.Get(Sale::Revenue), 0.0);
				CHECK_EQ(Customer.Get("sale_order_count").AsInt(), 0);
				CHECK_EQ(Other.Get(Sale::Revenue), 20.0);
			});
		});
	}

	void ConfirmTests()
	{
		Run("sale: an order is confirmed whatever it is worth, and only by who may see it", []
		{
			FLoginWorld World;
			st_id Hidden = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Free = MakeOrder(Env, World.Partner, "Free");
				CHECK_EQ(Free.Get("amount_total").AsFloat(), 0.0);
				CHECK(Sale::Confirm(Free));
				CHECK_EQ(Free.Get(Sale::State), std::string_view("sale"));
				const FRecordset Exact = MakeOrder(Env, World.Partner, "Exact", 40.0);
				AddLine(Env, Exact.Id(), "Exact line", 60.0);
				CHECK_EQ(Exact.Get("amount_total").AsFloat(), 100.0);
				const FRecordset Over = MakeOrder(Env, World.Partner, "Over", 40.5);
				AddLine(Env, Over.Id(), "Over line", 60.0);
				CHECK_EQ(Over.Get("amount_total").AsFloat(), 100.5);
				CHECK(Sale::Confirm(Exact));
				CHECK(Sale::Confirm(Over));
				const st_id Abroad = Base::Create(Env["res.company"], Env.Vals({{"name", "Abroad"}, {"currency_id", FValue::Ref(Env.Company().Related("currency_id").Id())}})).Id();
				Hidden = Base::Create(Env["sale.order"], Env.Vals({{"name", "Abroad"}, {"partner_id", FValue::Ref(World.Partner)}, {"company_id", FValue::Ref(Abroad)}})).Id();
			});
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				FEnv Env(Handle.get());
				CHECK_ACCESS("does not exist, or you may not", Sale::Confirm(Env["sale.order"].Browse({World.Other}))); // Sam's order
				CHECK_ACCESS("does not exist, or you may not", Sale::Confirm(Env["sale.order"].Browse({Hidden})));      // another company's order
			}
		});
	}

	void CounterTests()
	{
		Run("sale: every write on a contact is counted once, and a form being typed in is not a write", []
		{
			FLoginWorld World;
			AsSystem([&](FEnv& Env)
			{
				auto& Counter = Env.Service<Sale::FCounter>("sale.counter");
				const int64_t Before = Counter.Changes.load();
				const FRecordset Partner = Env["res.partner"].Browse({World.Partner});
				CHECK_EQ(Counter.Changes.load(), Before); // nothing written yet
				CHECK(Base::Write(Partner, Env.Vals({{"email", "customer@example.com"}})));
				CHECK_EQ(Counter.Changes.load(), Before + 1);
				CHECK(Base::Onchange(Partner, Env.Vals({{"name", "Typing"}}), "name").Has("credit_limit"));
				CHECK_EQ(Counter.Changes.load(), Before + 1); // an onchange writes nothing
				CHECK(Base::Write(Partner, Env.Vals({{"name", "Customer Again"}})));
				CHECK_EQ(Counter.Changes.load(), Before + 2);
			});
		});
	}

	void LabelTests()
	{
		Run("sale: the lines of an order are called so wherever the field is named, as in Studio", []
		{
			const FLoginWorld World;
			CHECK_EQ(std::string(Host::Field("sale.order", "line_ids").Label), std::string("Order lines"));
		});
	}

	void AppsSaleTestsEach()
	{
		LabelTests();
		NamingTests();
		TotalTests();
		RevenueTests();
		ConfirmTests();
		CounterTests();
	}
} // namespace

extern const FArea AppsSaleTests;
constinit const FArea AppsSaleTests("sale", {}, AppsSaleTestsEach);
