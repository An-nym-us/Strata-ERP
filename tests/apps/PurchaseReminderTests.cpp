// Reminders of vendors: whom the hourly job writes to and when, as Odoo's own tests of it ask, what stops it, and who sees
// and sets them.
#include "PurchaseWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "worlds/LetterWorld.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendMail.h"

#include <cstdint>
#include <string>

#include <purchase/PurchaseReminders.h>

using namespace Strata;
using namespace PurchaseWorld;

namespace
{
	// A world whose mail goes out and where vendors are reminded; Acme has an address.
	struct FReminderWorld : FPurchaseWorld
	{
		Pretend::FPostOffice Office{};

		explicit FReminderWorld(bool bSwitchedOn = true) noexcept(false)
		{
			Office.User = "house";
			Office.Password = "house password";
			FOutWorld::AddServer(Office, {{"smtp_user", "house"}, {"smtp_pass", "house password"}});
			FOutWorld::Write("res.partner", Acme, {{"email", "sales@acme.example"}});
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("mail_from", House);
				Env.SetSetting("mail_patience", int64_t{300});
				Env.Commit();
			});
			if (bSwitchedOn)
			{
				Switch(true);
			}
		}
		FReminderWorld(const FReminderWorld&) = delete;
		FReminderWorld& operator=(const FReminderWorld&) = delete;
		FReminderWorld(FReminderWorld&&) = delete;
		FReminderWorld& operator=(FReminderWorld&&) = delete;
		~FReminderWorld() = default;

		static void Switch(bool bOn)
		{
			AsSystem([&](FEnv& Env)
			{
				Env["res.config.settings"].Call(TMethod<bool(FVals)>{"set_values"}, Env.Vals({{"group_send_reminder", bOn}}));
				Env.Commit();
			});
		}
		// Has Acme reminded so many days before, in one company.
		void Remind(st_id InCompany, int64_t Days) const
		{
			AsSystem([&](FEnv& Env)
			{
				const FContextScope Scope = Env.WithCompany(Env["res.company"].Browse({InCompany}));
				Base::Write(Env["res.partner"].Browse({Acme}), Env.Vals({{"receipt_reminder_email", true}, {"reminder_date_before_receipt", Days}}));
				Env.Commit();
			});
		}
		// An order to Acme for goods expected in so many days, placed or still a request.
		[[nodiscard]] st_id Expected(int64_t Days, bool bPlaced = true, st_id Item = 0) const
		{
			const st_id Order = KeptRequest({{.Product = Item == 0 ? Product : Item, .Quantity = 3, .Price = 2}});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(OrderIn(Env, Order), Env.Vals({{"date_planned", FValue(Now().AddDays(static_cast<double>(Days)))}}));
				Env.Commit();
			});
			if (bPlaced)
			{
				CHECK_EQ(Press(AsBuyer, "button_confirm", Order).Status, 200);
			}
			return Order;
		}
		// Runs the job and says how many reminders the order's vendor has got in all.
		static int64_t Reminded(st_id Order)
		{
			AsSystem([](FEnv& Env)
			{ Env["purchase.order"].Call(Purchase::RemindVendors); });
			int64_t Count = 0;
			AsSystem([&](FEnv& Env)
			{ Count = Base::SearchCount(Env["mail.mail"], FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = "purchase.order"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Order}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "automatic"}}); });
			return Count;
		}
	};

	// "on 2" or "off 0": whether, and how many days before.
	std::string ReminderOf(const char* Model, st_id Id)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset One = Env[Model].Browse({Id});
			Out = std::string(One.Get("receipt_reminder_email").AsBool() ? "on " : "off ") + std::to_string(One.Get("reminder_date_before_receipt").AsInt());
		});
		return Out;
	}

	void SendingTests()
	{
		// Odoo's test_reminder_1 and test_reminder_2
		Run("purchase reminders: a vendor is written to so many days before, in the companies where they are set to it", []
		{
			const FReminderWorld World;
			World.Remind(World.South, 2);
			const st_id NotHere = World.Expected(2);
			CHECK_EQ(ReminderOf("purchase.order", NotHere), "off 0");
			CHECK_EQ(FReminderWorld::Reminded(NotHere), 0);

			World.Remind(World.Company, 2);
			const st_id Due = World.Expected(2);
			const st_id Later = World.Expected(3);
			const st_id Sooner = World.Expected(1);
			CHECK_EQ(ReminderOf("purchase.order", Due), "on 2");
			CHECK_EQ(FReminderWorld::Reminded(Due), 1);
			CHECK_EQ(FReminderWorld::Reminded(Due), 1); // once a day, however often the job runs
			CHECK_EQ(FReminderWorld::Reminded(Later), 0);
			CHECK_EQ(FReminderWorld::Reminded(Sooner), 0);
			CHECK_EQ(FReminderWorld::Reminded(NotHere), 0); // it keeps what the vendor was set to when it was made

			FOutWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 1U);
			AsSystem([&](FEnv& Env)
			{ CHECK(OrderIn(Env, Due).Get("reminded_on").AsDate() == FDateValue::Today()); });
		});

		Run("purchase reminders: an order the vendor acknowledged, a request and one for services alone remind nobody", []
		{
			const FReminderWorld World;
			World.Remind(World.Company, 2);
			const st_id Known = World.Expected(2);
			CHECK_EQ(Press(World.AsBuyer, "action_acknowledge", Known).Status, 200);
			CHECK_EQ(FReminderWorld::Reminded(Known), 0);
			CHECK_EQ(FReminderWorld::Reminded(World.Expected(2, false)), 0);

			st_id Advice = 0;
			AsSystem([&](FEnv& Env)
			{
				Advice = Base::Create(Env["product.product"], Env.Vals({{"name", "Advice"}, {"type", "service"}})).Id();
				Env.Commit();
			});
			CHECK_EQ(FReminderWorld::Reminded(World.Expected(2, true, Advice)), 0);
		});

		Run("purchase reminders: a letter that cannot go out is tried again the same day, and nobody is written to while it is switched off", []
		{
			const FReminderWorld World(false);
			World.Remind(World.Company, 0);
			const st_id Order = World.Expected(0);
			CHECK_EQ(FReminderWorld::Reminded(Order), 0);
			FReminderWorld::Switch(true);
			FOutWorld::Write("res.partner", World.Acme, {{"email", FValue()}});
			CHECK_EQ(FReminderWorld::Reminded(Order), 0);
			FOutWorld::Write("res.partner", World.Acme, {{"email", "sales@acme.example"}});
			CHECK_EQ(FReminderWorld::Reminded(Order), 1);
		});
	}

	void ScreenTests()
	{
		Run("purchase reminders: whoever buys sets them on a vendor in their company, and sees them only while they are switched on", []
		{
			const FReminderWorld World;
			CHECK_EQ(On(World.AsBuyer, "res.partner", "write", FJsonDoc{{"ids", {World.Acme}}, {"values", {{"receipt_reminder_email", true}, {"reminder_date_before_receipt", 4}}}}).Status, 200);
			CHECK_EQ(ReminderOf("res.partner", World.Acme), "on 4");
			CHECK_EQ(On(World.AsBuyer, "res.partner", "write", FJsonDoc{{"ids", {World.Acme}}, {"values", {{"receipt_reminder_email", false}}}}).Status, 200);
			CHECK_EQ(ReminderOf("res.partner", World.Acme), "off 4"); // the days wait for the next time
			AsSystem([&](FEnv& Env)
			{
				const FContextScope Scope = Env.WithCompany(Env["res.company"].Browse({World.South}));
				CHECK_EQ(Env["res.partner"].Browse({World.Acme}).Get("reminder_date_before_receipt").AsInt(), 0);
			});
			CHECK(On(World.AsOutsider, "res.partner", "write", FJsonDoc{{"ids", {World.Acme}}, {"values", {{"receipt_reminder_email", true}}}}).Status != 200);
			CHECK(On(World.AsBuyer, "res.partner", "write", FJsonDoc{{"ids", {World.Acme}}, {"values", {{"reminder_date_before_receipt", -1}}}}).Status != 200);

			const auto Form = [&]
			{ return FPurchaseWorld::Screen(World.AsBuyer, "purchase.order", "form"); };
			CHECK(Has(Form(), "receipt_reminder_email"));
			FReminderWorld::Switch(false);
			CHECK(!Has(Form(), "receipt_reminder_email"));
		});

		Run("purchase reminders: an order has days of its own, and only a placed one is acknowledged, until it is a request again", []
		{
			const FReminderWorld World;
			World.Remind(World.Company, 5);
			const st_id Order = World.Expected(2, false);
			CHECK_EQ(Press(World.AsBuyer, "action_acknowledge", Order).Status, 422);
			CHECK_EQ(On(World.AsBuyer, "purchase.order", "write", FJsonDoc{{"ids", {Order}}, {"values", {{"reminder_date_before_receipt", -1}}}}).Status, 422);
			CHECK_EQ(On(World.AsBuyer, "purchase.order", "write", FJsonDoc{{"ids", {Order}}, {"values", {{"reminder_date_before_receipt", 2}}}}).Status, 200);
			CHECK_EQ(Press(World.AsBuyer, "button_confirm", Order).Status, 200);
			CHECK_EQ(FReminderWorld::Reminded(Order), 1);
			CHECK_EQ(Press(World.AsOutsider, "action_acknowledge", Order).Status, 404);
			CHECK_EQ(Press(World.AsBuyer, "action_acknowledge", Order).Status, 200);
			const auto Acknowledged = [&]
			{
				bool bOut = false;
				AsSystem([&](FEnv& Env)
				{ bOut = OrderIn(Env, Order).Get("acknowledged").AsBool(); });
				return bOut;
			};
			CHECK(Acknowledged());
			CHECK_EQ(Press(World.AsBuyer, "button_cancel", Order).Status, 200);
			CHECK_EQ(Press(World.AsBuyer, "button_draft", Order).Status, 200);
			CHECK(!Acknowledged());
			AsSystem([&](FEnv& Env)
			{ CHECK(OrderIn(Env, Order).Get("reminded_on").IsNull()); });
		});
	}

	void AppsPurchaseReminderTestsEach()
	{
		SendingTests();
		ScreenTests();
	}
} // namespace

extern const FArea AppsPurchaseReminderTests;
constinit const FArea AppsPurchaseReminderTests("purchase reminders", {}, AppsPurchaseReminderTestsEach);
