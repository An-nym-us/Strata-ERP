// The loyalty app: its membership greeting added to contacts, its card model, and the stored label worked out from name and points.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "contacts/Contacts.h"

#include <cstdint>
#include <vector>

using namespace Strata;

namespace
{
	void CardTests()
	{
		Run("loyalty: the app extends the contact greeting and registers its cards", []
		{
			Begin({"loyalty"});
			CHECK_EQ(Host::Installed(), (FStrings{"base", "mail", "contacts", "loyalty"}));
			CHECK_EQ(Host::Chain("res.partner", "greeting"), (FStrings{"loyalty", "contacts"}));
			CHECK_EQ(Host::Field("loyalty.card", "partner_id").Comodel, std::string("res.partner"));
			CHECK(Host::Field("loyalty.card", "email").bFound && Host::Field("loyalty.card", "email").bInherited);
			CHECK(Host::Field("loyalty.card", "label").bFound && Host::Field("loyalty.card", "label").bComputed && Host::Field("loyalty.card", "label").bStored);
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"email", "ada@example.com"}}));
			CHECK_EQ(std::string(Contacts::Greeting(Ada)), std::string("Hello Ada *member*"));
			CHECK_EQ(std::string(Ada.CallDynamic("greeting").AsStr()), std::string("Hello Ada *member*"));
			const FRecordset Card = Base::Create(Env["loyalty.card"], Env.Vals({{"name", "Cy"}, {"email", "cy@example.com"}}));
			CHECK_EQ(Card.Get("points").AsInt(), int64_t(0));
			CHECK_EQ(Card.Related("partner_id").Get(Contacts::Email), std::string_view("cy@example.com"));
		});

		Run("loyalty: a card label follows its contact name and points, and is stored", []
		{
			Begin({"loyalty"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(Base::Search(Env["loyalty.card"], FDomain{}).Num(), 0U);
			const FRecordset Ada = Base::Create(Env["loyalty.card"], Env.Vals({{"name", "Ada"}, {"email", "ada@example.com"}, {"points", 3}}));
			CHECK_EQ(Ada.Get("label").AsStr(), std::string_view("Ada (3)"));
			const FRecordset Bob = Base::Create(Env["loyalty.card"], Env.Vals({{"name", "Bob"}}));
			CHECK_EQ(Bob.Get("points").AsInt(), int64_t(0));
			CHECK_EQ(Bob.Get("label").AsStr(), std::string_view("Bob (0)"));
			const FRecordset Cy = Base::Create(Env["loyalty.card"], Env.Vals({{"name", "Cy"}, {"points", -15}}));
			CHECK_EQ(Cy.Get("label").AsStr(), std::string_view("Cy (-15)"));
			Base::Write(Ada, Env.Vals({{"points", 12}}));
			CHECK_EQ(Ada.Get("label").AsStr(), std::string_view("Ada (12)"));
			Base::Write(Ada, Env.Vals({{"name", "Ada L."}}));
			CHECK_EQ(Ada.Get("label").AsStr(), std::string_view("Ada L. (12)"));
			Base::Write(Ada.Related("partner_id"), Env.Vals({{"name", "Ada Lovelace"}}));
			CHECK_EQ(Ada.Get("label").AsStr(), std::string_view("Ada Lovelace (12)"));
			CHECK_EQ(Bob.Get("label").AsStr(), std::string_view("Bob (0)"));
			CHECK_EQ(Base::Search(Env["loyalty.card"], FDomain{{"label", ST_EQ, "Ada Lovelace (12)"}}).Ids(), (std::vector<st_id>{Ada.Id()}));
			Env.Commit();
			auto Other = Host::NewEnv();
			const FEnv Next(Other.get());
			CHECK_EQ(Next["loyalty.card"].Browse({Ada.Id()}).Get("label").AsStr(), std::string_view("Ada Lovelace (12)"));
			CHECK_EQ(Base::Search(Next["loyalty.card"], FDomain{{"label", ST_EQ, "Ada Lovelace (12)"}}).Ids(), (std::vector<st_id>{Ada.Id()}));
		});
	}

	void AppsLoyaltyTestsEach()
	{
		CardTests();
	}
} // namespace

extern const FArea AppsLoyaltyTests;
constinit const FArea AppsLoyaltyTests("loyalty", {}, AppsLoyaltyTestsEach);
