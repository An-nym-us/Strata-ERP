// The contacts app: a contact's kind and greeting, tags linked from both sides, and the tracked fields of its chatter.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "contacts/Contacts.h"

#include <vector>

using namespace Strata;

namespace
{
	void ContactTests()
	{
		Run("contacts: a contact has a kind, a greeting and tags on both sides", []
		{
			Begin({"contacts"});
			CHECK_EQ(Host::Chain("res.partner", "greeting"), (FStrings{"contacts"}));
			CHECK_EQ(Host::Field("res.partner", "kind").Selection, std::string("person,company"));
			CHECK_EQ(Host::Field("res.partner", "tag_ids").Comodel, std::string("res.partner.tag"));
			CHECK_EQ(Host::Field("res.partner.tag", "partner_ids").Comodel, std::string("res.partner"));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			FRecordset Tags = Env["res.partner.tag"];
			CHECK_EQ(Base::Search(Tags, FDomain{{"name", ST_EQ, "VIP"}}).Num(), 0U);
			CHECK_ERROR("required", Base::Create(Tags, Env.Vals({{"name", FValue()}})));
			const FRecordset Vip = Base::Create(Tags, Env.Vals({{"name", "VIP"}}));
			CHECK_EQ(Vip.Get(Contacts::Name), std::string_view("VIP"));
			const FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"email", "ada@example.com"}, {"tag_ids", FValue::Ids({Vip.Id()})}}));
			CHECK_EQ(Ada.Get(Contacts::Kind), std::string_view("person"));
			CHECK_EQ(std::string(Contacts::Greeting(Ada)), std::string("Hello Ada"));
			CHECK_EQ(Ada.Get(Contacts::TagIds).Ids(), (std::vector<st_id>{Vip.Id()}));
			CHECK_EQ(Vip.Get(Contacts::PartnerIds).Ids(), (std::vector<st_id>{Ada.Id()}));
			const FRecordset Acme = Base::Create(Env["res.partner"], Env.Vals({{"name", "Acme"}, {"kind", "company"}}));
			CHECK_EQ(Acme.Get(Contacts::Kind), std::string_view("company"));
			CHECK_EQ(std::string(Contacts::Greeting(Acme)), std::string("Hello Acme"));
			CHECK_EQ(Acme.Get(Contacts::TagIds).Num(), 0U);
			CHECK_ERROR("kind", Base::Create(Env["res.partner"], Env.Vals({{"name", "Robot"}, {"kind", "robot"}})));
			CHECK_ERROR("Contacts require a name", Base::Create(Env["res.partner"], Env.Vals({{"kind", "company"}})));
		});

		Run("contacts: tags link contacts from both sides and unlink when removed", []
		{
			Begin({"contacts"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Tags = Env["res.partner.tag"];
			const FRecordset Vip = Base::Create(Tags, Env.Vals({{"name", "VIP"}}));
			const FRecordset Late = Base::Create(Tags, Env.Vals({{"name", "Pays late"}}));
			const FRecordset Bob = Base::Create(Env["res.partner"], Env.Vals({{"name", "Bob"}}));
			CHECK_EQ(Bob.Get(Contacts::TagIds).Num(), 0U);
			CHECK_EQ(Vip.Get(Contacts::PartnerIds).Num(), 0U);
			const FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"tag_ids", FValue::Ids({Vip.Id(), Late.Id()})}}));
			CHECK_EQ(Ada.Get(Contacts::TagIds).Ids(), (std::vector<st_id>{Vip.Id(), Late.Id()}));
			CHECK_EQ(Vip.Get(Contacts::PartnerIds).Ids(), (std::vector<st_id>{Ada.Id()}));
			CHECK_EQ(Late.Get(Contacts::PartnerIds).Ids(), (std::vector<st_id>{Ada.Id()}));
			Base::Write(Ada, Env.Vals({{"tag_ids", FValue::Unlink(Vip)}}));
			CHECK_EQ(Ada.Get(Contacts::TagIds).Ids(), (std::vector<st_id>{Late.Id()}));
			CHECK_EQ(Vip.Get(Contacts::PartnerIds).Num(), 0U);
			Base::Write(Late, Env.Vals({{"partner_ids", FValue::Link(Bob)}}));
			CHECK_EQ(Bob.Get(Contacts::TagIds).Ids(), (std::vector<st_id>{Late.Id()}));
			CHECK(Base::Unlink(Ada));
			CHECK_EQ(Late.Get(Contacts::PartnerIds).Ids(), (std::vector<st_id>{Bob.Id()}));
			Env.Commit();
			auto Other = Host::NewEnv();
			const FEnv Next(Other.get());
			CHECK_EQ(Next["res.partner"].Browse({Bob.Id()}).Get(Contacts::TagIds).Ids(), (std::vector<st_id>{Late.Id()}));
		});

		Run("contacts: email, phone and active are tracked in the chatter", []
		{
			Begin({"contacts"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"email", "old@example.com"}, {"phone", "111"}, {"active", true}}));
			Env.Commit();
			const auto Messages = [&Env, Ada]
			{ return Env["res.partner"].Browse({Ada.Id()}).Related("message_ids"); };
			CHECK_EQ(Messages().Num(), 0U);
			Base::Write(Ada, Env.Vals({{"email", "new@example.com"}}));
			CHECK_EQ(Messages().Num(), 1U);
			Base::Write(Ada, Env.Vals({{"email", "new@example.com"}}));
			CHECK_EQ(Messages().Num(), 1U);
			Base::Write(Ada, Env.Vals({{"phone", "222"}}));
			CHECK_EQ(Messages().Num(), 2U);
			Base::Write(Ada, Env.Vals({{"active", false}}));
			CHECK_EQ(Messages().Num(), 3U);
		});
	}

	void AppsContactsTestsEach()
	{
		ContactTests();
	}
} // namespace

extern const FArea AppsContactsTests;
constinit const FArea AppsContactsTests("contacts", {}, AppsContactsTestsEach);
