// Credit limits of customers (SaleCredit.h): what counts, whose limit it is, in which company, who may set it. After Odoo's test_credit_limit.
#include "Harness.h"
#include "SaleStockWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "sale/Sale.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace SaleStockWorld;

namespace
{
	FRecordset Quotation(const FEnv& Env, st_id Customer, double Worth, st_id Company = 0)
	{
		FVals Vals = Env.Vals({{"partner_id", FValue::Ref(Customer)}, {"amount", Worth}});
		if (Company != 0)
		{
			Vals.Set("company_id", FValue::Ref(Company));
		}
		return Base::Create(Env["sale.order"], Vals);
	}
	FRecordset Customer(const FEnv& Env, const char* Name, double Limit)
	{
		return Base::Create(Env["res.partner"], Env.Vals({{"name", Name}, {"kind", "company"}, {"company_credit_limit", Limit}}));
	}
	std::string Warning(const FRecordset& Order)
	{
		return std::string(Order.Get("partner_credit_warning").AsStr());
	}
	double OwesIn(const FRecordset& Contact, const FRecordset& Company)
	{
		const FEnv Env = Contact.Env();
		const FContextScope OfCompany = Env.WithCompany(Company);
		return Env["res.partner"].Browse({Contact.Id()}).Get("credit_to_invoice").AsFloat();
	}
	double LimitIn(const FRecordset& Contact, const FRecordset& Company)
	{
		const FEnv Env = Contact.Env();
		const FContextScope OfCompany = Env.WithCompany(Company);
		return Env["res.partner"].Browse({Contact.Id()}).Get("company_credit_limit").AsFloat();
	}

	void WarningTests()
	{
		// Odoo's test_credit_limit_delivered_policy
		Run("sale credit: what a customer confirmed counts with the quotation, and nothing is refused", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Buyer = Customer(Env, "Buyer", 1000.0);
				const FRecordset Unasked = Quotation(Env, Buyer.Id(), 2000.0);
				CHECK_EQ(Warning(Unasked), ""); // nobody switched it on
				Env.SetSetting("use_credit_limit", true);
				const FRecordset First = Quotation(Env, Buyer.Id(), 2000.0);
				CHECK_EQ(Warning(First), "Buyer has reached their credit limit of 1000 USD.\nAmount due, with this document: 2000 USD");
				CHECK_EQ(Buyer.Get("credit_to_invoice").AsFloat(), 0.0); // quotations are owed by nobody
				CHECK(Sale::Confirm(First));
				CHECK_EQ(First.Get(Sale::State), std::string_view("sale"));
				CHECK_EQ(Warning(First), "");
				CHECK_EQ(Buyer.Get("credit_to_invoice").AsFloat(), 2000.0);
				const FRecordset Next = Quotation(Env, Buyer.Id(), 100.0);
				CHECK_EQ(Warning(Next), "Buyer has reached their credit limit of 1000 USD.\nAmount due, with confirmed orders and this document: 2100 USD");
				CHECK(Sale::Cancel(First));
				CHECK_EQ(Buyer.Get("credit_to_invoice").AsFloat(), 0.0);
				CHECK_EQ(Warning(Next), "");
			});
		});

		Run("sale credit: the limit itself is within it, and 0 is no limit", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("use_credit_limit", true);
				const FRecordset Buyer = Customer(Env, "Buyer", 100.0);
				const FRecordset Order = Quotation(Env, Buyer.Id(), 100.0);
				CHECK_EQ(Warning(Order), "");
				Base::Write(Order, Env.Vals({{"amount", 100.01}}));
				CHECK(!Warning(Order).empty());
				CHECK(Sale::MarkSent(Order));
				CHECK(!Warning(Order).empty()); // sent, it is a quotation still
				Base::Write(Buyer, Env.Vals({{"company_credit_limit", 0.0}}));
				CHECK_EQ(Warning(Order), "");
				Base::Write(Order, Env.Vals({{"amount", 0.0}}));
				World.AddLine(Order, 4); // of 2.50
				Base::Write(Buyer, Env.Vals({{"company_credit_limit", 9.0}}));
				CHECK(!Warning(Order).empty()); // its lines count as its extra amount does
				CHECK(Sale::Confirm(Order));
				Base::Write(Order, Env.Vals({{"amount", 1.5}}));
				CHECK_EQ(Buyer.Get("credit_to_invoice").AsFloat(), 11.5);
			});
		});
	}

	void HolderTests()
	{
		// Odoo's test_credit_limit_commercial_partner
		Run("sale credit: a person buys on the limit of their company, with everybody of it", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("use_credit_limit", true);
				const FRecordset Firm = Customer(Env, "Firm", 1200.0);
				const FRecordset Buyer = Base::Create(Env["res.partner"], Env.Vals({{"name", "Their buyer"}, {"parent_id", FValue::Ref(Firm.Id())}}));
				const FRecordset Branch = Base::Create(Env["res.partner"], Env.Vals({{"name", "Their branch"}, {"kind", "company"}, {"parent_id", FValue::Ref(Firm.Id())}}));
				CHECK(Sale::Confirm(Quotation(Env, Firm.Id(), 600.0)));
				CHECK(Sale::Confirm(Quotation(Env, Buyer.Id(), 600.0)));
				CHECK(Sale::Confirm(Quotation(Env, Branch.Id(), 5000.0))); // a company of its own
				CHECK_EQ(Firm.Get("credit_to_invoice").AsFloat(), 1200.0);
				CHECK_EQ(Buyer.Get("credit_to_invoice").AsFloat(), 0.0);
				CHECK_EQ(Buyer.Get("company_credit_limit").AsFloat(), 1200.0);
				CHECK_EQ(Warning(Quotation(Env, Buyer.Id(), 1.0)), "Firm has reached their credit limit of 1200 USD.\nAmount due, with confirmed orders and this document: 1201 USD");
				CHECK_EQ(Warning(Quotation(Env, Branch.Id(), 1.0)), "");
				CHECK_ERROR("has the credit limit of Firm: change it there", Base::Write(Buyer, Env.Vals({{"company_credit_limit", 5.0}})));
			});
		});
	}

	void CompanyTests()
	{
		// Odoo's test_credit_limit_multi_company
		Run("sale credit: each company has its own limit for a customer, and counts its own orders", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Home = Env["res.company"].Browse({World.Company});
				const FRecordset Second = Base::Create(Env["res.company"], Env.Vals({{"name", "Second"}, {"currency_id", FValue::Ref(Home.Related("currency_id").Id())}}));
				const FRecordset Buyer = Customer(Env, "Buyer", 50.0);
				CHECK(Sale::Confirm(Quotation(Env, Buyer.Id(), 1000.0, Second.Id())));
				CHECK_EQ(OwesIn(Buyer, Second), 1000.0);
				CHECK_EQ(OwesIn(Buyer, Home), 0.0);
				CHECK_EQ(LimitIn(Buyer, Home), 50.0);
				CHECK_EQ(LimitIn(Buyer, Second), 0.0);
				const FRecordset Themselves = Env["res.users"].Browse({World.Sam}); // a user's contact says the same through the user
				Base::Write(Themselves.Related("partner_id"), Env.Vals({{"company_credit_limit", 60.0}}));
				CHECK_EQ(Themselves.Get("company_credit_limit").AsFloat(), 60.0);
				{
					const FContextScope There = Env.WithCompany(Second);
					CHECK_EQ(Themselves.Get("company_credit_limit").AsFloat(), 0.0);
				}
				Env.SetSetting("use_credit_limit", true); // in the company at work alone
				CHECK(!Warning(Quotation(Env, Buyer.Id(), 60.0)).empty());
				CHECK_EQ(Warning(Quotation(Env, Buyer.Id(), 60.0, Second.Id())), "");
			});
		});

		Run("sale credit: quotations of two companies read together each warn by their own company's limit", []
		{
			const FSaleWorld World;
			std::vector<st_id> Orders;
			st_id Elsewhere = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Home = Env["res.company"].Browse({World.Company});
				const FRecordset Second = Base::Create(Env["res.company"], Env.Vals({{"name", "Second"}, {"currency_id", FValue::Ref(Home.Related("currency_id").Id())}}));
				Elsewhere = Second.Id();
				Env.SetSetting("group_multi_company", true);
				Base::Write(Env["res.users"].Browse({World.Sam}), Env.Vals({{"company_ids", FValue::Ids({Home.Id(), Second.Id()})}}));
				const FRecordset Buyer = Customer(Env, "Buyer", 50.0);
				Env.SetSetting("use_credit_limit", true);
				{
					const FContextScope There = Env.WithCompany(Second);
					Env.SetSetting("use_credit_limit", true);
					Base::Write(Env["res.partner"].Browse({Buyer.Id()}), Env.Vals({{"company_credit_limit", 70.0}}));
				}
				for (const st_id Company : {Home.Id(), Second.Id(), Home.Id(), Second.Id()})
				{
					Orders.push_back(Quotation(Env, Buyer.Id(), Orders.size() < 2 ? 60.0 : 80.0, Company).Id());
				}
				Env.Commit();
			});
			const FRemote Read = On(World.AsSam, "sale.order", "read", {{"ids", Orders}, {"fields", {"partner_credit_warning"}}, {"context", {{"allowed_company_ids", {World.Company, Elsewhere}}}}});
			CHECK_EQ(Read.Status, 200);
			FStrings Warnings;
			for (const FJsonDoc& Order : Read.Body.at("records"))
			{
				Warnings.push_back(Order.at("partner_credit_warning").get<std::string>().substr(0, 47));
			}
			CHECK_EQ(Warnings, (FStrings{"Buyer has reached their credit limit of 50 USD.", "", "Buyer has reached their credit limit of 50 USD.", "Buyer has reached their credit limit of 70 USD."}));
		});

		Run("sale credit: who has no limit of their own follows the default, also when it changes later", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Home = Env["res.company"].Browse({World.Company});
				const FRecordset Plain = Base::Create(Env["res.partner"], Env.Vals({{"name", "Plain"}}));
				const FRecordset Own = Customer(Env, "Own", 70.0);
				const FRecordset Old = Base::Create(Env["res.partner"], Env.Vals({{"name", "Old"}, {"credit_limit", 30.0}})); // from when one limit was for every company
				for (const double Default : {100.0, 200.0})
				{
					Env.SetSetting("default_credit", Default);
					CHECK_EQ(LimitIn(Plain, Home), Default);
					CHECK_EQ(LimitIn(Own, Home), 70.0);
					CHECK_EQ(LimitIn(Old, Home), 30.0);
				}
				CHECK(!Plain.Get("use_partner_credit_limit").AsBool());
				CHECK(Own.Get("use_partner_credit_limit").AsBool() && Old.Get("use_partner_credit_limit").AsBool());
				Base::Write(Own, Env.Vals({{"use_partner_credit_limit", false}}));
				Base::Write(Old, Env.Vals({{"use_partner_credit_limit", false}}));
				CHECK_EQ(LimitIn(Own, Home), 200.0);
				CHECK_EQ(LimitIn(Old, Home), 200.0);
				CHECK_EQ(Base::SearchCount(Env["sale.customer.credit"], FDomain{{.Field = "partner_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Own.Id())}}), int64_t{0});
				Base::Write(Old, Env.Vals({{"company_credit_limit", 45.0}}));
				CHECK_EQ(LimitIn(Old, Home), 45.0);
				Base::Write(Old, Env.Vals({{"company_credit_limit", 200.0}})); // the default itself is none of their own
				Env.SetSetting("default_credit", 300.0);
				CHECK_EQ(LimitIn(Old, Home), 300.0);
				const FRecordset Both = Env["res.partner"].Browse({Own.Id(), Old.Id()}); // written and read together, each keeps what it was given
				Base::Write(Both, Env.Vals({{"company_credit_limit", 33.0}}));
				CHECK_EQ(LimitIn(Own, Home), 33.0);
				CHECK_EQ(LimitIn(Old, Home), 33.0);
				CHECK_EQ(Both[1].Get("company_credit_limit").AsFloat() + Both[0].Get("company_credit_limit").AsFloat(), 66.0);
			});
		});
	}

	void RightsTests()
	{
		// Odoo's test_credit_limit_access
		Run("sale credit: whoever sells is warned while typing, and only a Sales administrator sees or changes limits", []
		{
			const FSaleWorld World;
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("use_credit_limit", true);
				Base::Write(Env["res.partner"].Browse({World.Partner}), Env.Vals({{"company_credit_limit", 40.0}}));
				CHECK(Sale::Confirm(Quotation(Env, World.Partner, 30.0))); // of nobody Sam may see
				Env.Commit();
			});
			const FRemote Typed = On(World.AsSam, "sale.order", "onchange", {{"values", {{"partner_id", World.Partner}, {"amount", 11}}}, {"field", "amount"}});
			CHECK_EQ(Typed.Status, 200);
			CHECK(Typed.Body.at("value").at("partner_credit_warning").get<std::string>().ends_with("with confirmed orders and this document: 41 USD"));
			for (const char* Field : {"company_credit_limit", "credit_limit", "use_partner_credit_limit"})
			{
				CHECK(On(World.AsSam, "res.partner", "write", {{"ids", {World.Partner}}, {"values", {{Field, 0}}}}).Status >= 400);
				CHECK(On(World.AsSam, "res.partner", "read", {{"ids", {World.Partner}}, {"fields", {Field}}}).Status >= 400);
			}
			CHECK(On(World.AsSam, "sale.customer.credit", "search", {{"domain", FJsonDoc::array()}}).Status >= 400);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["res.partner"].Browse({World.Partner}).Get("company_credit_limit").AsFloat(), 40.0); });
		});
	}

	void SaleCreditTestsEach()
	{
		WarningTests();
		HolderTests();
		CompanyTests();
		RightsTests();
	}
} // namespace

extern const FArea AppsSaleCreditTests;
constinit const FArea AppsSaleCreditTests("sale credit", {}, SaleCreditTestsEach);
