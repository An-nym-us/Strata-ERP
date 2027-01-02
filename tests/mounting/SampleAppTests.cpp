// The sample apps (contacts, sale, loyalty) as libraries mounted from disk, working together.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "contacts/Contacts.h"
#include "sale/Sale.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;

namespace
{
	// The sample apps installed, and one customer: Ada, with a credit limit of 250.
	struct FShop
	{
		Host::FEnvPtr Handle;
		FEnv Env;
		st_id AdaId = 0;

		FShop(const FShop&) = delete;
		FShop& operator=(const FShop&) = delete;
		FShop(FShop&&) = delete;
		FShop& operator=(FShop&&) = delete;
		~FShop() = default;
		FShop() noexcept(false)
			: Handle((Begin({"sale", "loyalty"}), Host::NewEnv())), Env(Handle.get())
		{
			AdaId = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"email", "ada@example.com"}, {"credit_limit", 250.0}})).Id();
			Env.Commit();
		}
	};

	void LibraryTests()
	{
		Run("libraries that are not valid apps are refused", [&]
		{
			// Every app in the repository is mounted, and nothing else: a new one is no reason to change this.
			FStrings Sources;
			for (const auto& One : std::filesystem::directory_iterator(STRATA_SOURCE_DIR "/apps"))
			{
				if (std::filesystem::exists(One.path() / "app.json") && One.path().filename() != "base") // which is part of the program
				{
					Sources.push_back(One.path().filename().string());
				}
			}
			CHECK(!Sources.empty());
			CHECK_EQ(Sorted(Program().Mounted), Sorted(Sources));
			const size_t Before = Host::Apps().size();
			std::string ErrorText;
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/notanapp" STRATA_LIB_EXT, ErrorText));
			CHECK(Strata::HasPart(ErrorText, "not a Strata app"));
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/badabi" STRATA_LIB_EXT, ErrorText));
			CHECK(ErrorText.find("built for Strata interface v" + std::to_string(STRATA_ABI_VERSION + 1) + ", this host speaks v" + std::to_string(STRATA_ABI_VERSION) + ": it needs a newer Strata, or has to be rebuilt for this one") != std::string::npos); // the next one
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/oldabi" STRATA_LIB_EXT, ErrorText));
			CHECK(ErrorText.find("built for Strata interface v" + std::to_string(STRATA_ABI_OLDEST - 1) + ", this host speaks v" + std::to_string(STRATA_ABI_VERSION) + ": it has to be rebuilt for this one") != std::string::npos); // the one before the oldest that is taken
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/badsig" STRATA_LIB_EXT, ErrorText));
			CHECK(Strata::HasPart(ErrorText, "method 'greeting' is already declared with a different signature"));
			CHECK_EQ(Core::MethodFind(Core::MakePermanentName("_badsig_only_here")), 0U); // what it declared before that is taken back: its next build may say it otherwise
			CHECK(Core::MethodFind(Core::MakePermanentName("greeting")) != 0);
			CHECK(!Host::LoadApp(STRATA_FIXTURES_DIR "/nothing_here" STRATA_LIB_EXT, ErrorText));
			CHECK_EQ(Host::Apps().size(), Before); // none of them got in
		});

		Run("with only the contacts app installed, the libraries give the plain contact", [&]
		{
			CHECK(Start(Storage("lite")));
			CHECK(Install({"contacts"}));
			auto Handle = Host::NewEnv();
			FEnv Lite(Handle.get());
			FRecordset Ada = Base::Create(Lite["res.partner"], Lite.Vals({{"name", "Ada"}})); // email is optional here
			CHECK_EQ(std::string(Contacts::Greeting(Ada)), std::string("Hello Ada"));
			CHECK(!Host::Field("res.partner", "credit_limit").bFound);
			CHECK_EQ(Host::Field("res.partner", "kind").Selection, std::string("person,company"));
			CHECK_ERROR("has no field 'credit_limit'", Ada.Get(Sale::CreditLimit));
			CHECK_ERROR("no model 'sale.order'", Lite["sale.order"]);
			CHECK_ERROR("provides the service 'sale.counter'", Lite.Service<Sale::FCounter>("sale.counter"));
		});

		Run("installing more apps changes the same classes", [&]
		{
			CHECK(Start(Storage("main")));
			CHECK(Install({"sale", "loyalty"}));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "mail", "contacts", "stock", "sale", "loyalty"}));
			CHECK_EQ(Host::Chain("res.partner", "greeting"), (FStrings{"loyalty", "sale", "contacts"}));
			CHECK_EQ(Host::Chain("res.partner", "write"), (FStrings{"sale", "mail", "base", "base"})); // the chatter's, base's res.partner (its guard of the system user's contact), then the base model
			CHECK_EQ(Host::Field("res.partner", "kind").Selection, std::string("person,company,reseller"));
		});

		Run("create, read, write and search across app boundaries", [&]
		{
			Begin({"sale", "loyalty"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			CHECK_ERROR("'Kind' is required on Contact", Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"kind", FValue()}}))); // sale made it so
			FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"email", "ada@example.com"}}));
			const st_id AdaId = Ada.Id();
			CHECK_EQ(Ada.Get(Contacts::Name), std::string_view("Ada"));
			CHECK_EQ(Ada.Get(Contacts::Kind), std::string_view("person")); // default from contacts
			CHECK_EQ(Ada.Get(Sale::CreditLimit), 0.0);                     // default from sale: none of their own
			CHECK_EQ(std::string(Contacts::Greeting(Ada)), std::string("Hello Ada *member*"));
			CHECK_EQ(std::string(Base::DisplayName(Ada)), std::string("Ada"));

			Base::Create(Env["res.partner"], Env.Vals({{"name", "Bob"}, {"email", "bob@example.com"}, {"kind", "reseller"}}));
			CHECK(Base::Write(Ada, Env.Vals({{"credit_limit", 200.0}})));
			CHECK_EQ(Ada.Get(Sale::CreditLimit), 200.0);
			Ada.Set(Sale::CreditLimit, 250.0); // one field of one record, through the same write chain
			CHECK_EQ(Ada.Get(Sale::CreditLimit), 250.0);
			CHECK_EQ(Base::Search(Env["res.partner"], FDomain{{"name", ST_ILIKE, "b"}}).Num(), 1U);
			CHECK_EQ(Base::Search(Env["res.partner"], FDomain{{"credit_limit", ST_EQ, 0.0}}).Num(), 3U); // and the two contacts there before sale: a new column gives them its default
			CHECK_EQ(Base::Search(Env["res.partner"], FDomain{{"kind", ST_EQ, "reseller"}}).Get(Contacts::Name), std::string_view("Bob"));
			CHECK_EQ(Base::Search(Env["res.partner"], FDomain{}).Sum(Sale::CreditLimit), 250.0);
			CHECK_ERROR("expects a number", Base::Write(Ada, Env.Vals({{"credit_limit", "lots"}})));

			// A second environment reads what the first one stored, once it is committed.
			Env.Commit();
			auto Other = Host::NewEnv();
			const FRecordset Again = FEnv(Other.get())["res.partner"].Browse({AdaId});
			CHECK_EQ(Again.Get(Sale::CreditLimit), 250.0);
			CHECK_EQ(Again.Get(Contacts::Email), std::string_view("ada@example.com"));
		});

		Run("overriding write in one app affects every caller; events reach services", [&]
		{
			FShop const Shop;
			const FEnv& Env = Shop.Env;
			const st_id AdaId = Shop.AdaId;
			auto& Counter = Env.Service<Sale::FCounter>("sale.counter");
			const int64_t Before = Counter.Changes;
			const FRecordset Ada = Env["res.partner"].Browse({AdaId});
			Base::Write(Ada, Env.Vals({{"email", "ada@lovelace.org"}}));
			CHECK_EQ(Counter.Changes.load(), Before + 1);
			// A form being typed in is not a write: the app's own write, which counts, is not run for it.
			CHECK(Base::Onchange(Ada, Env.Vals({{"name", "Ada L."}}), "name").Has("credit_limit"));
			Base::Onchange(Env["res.partner"], Env.Vals({{"name", "Somebody"}}), "name");
			CHECK_EQ(Counter.Changes.load(), Before + 1);
			CHECK_EQ(Env.Setting("default_credit").AsFloat(), 0.0);
		});

		Run("methods defined by one app use fields added by another", [&]
		{
			FShop const Shop;
			const FEnv& Env = Shop.Env;
			const st_id AdaId = Shop.AdaId;
			const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"name", "S001"}, {"partner_id", FValue::Ref(AdaId)}, {"amount", 900.0}}));
			CHECK_EQ(Order.Get(Sale::State), std::string_view("draft"));
			CHECK(!Order.Get("partner_email").IsNull()); // the contacts app's
			CHECK(Sale::Confirm(Order));
			CHECK_EQ(Order.Get(Sale::State), std::string_view("sale"));
		});

		Run("a delegating model stores part of each record on its parent", [&]
		{
			FShop const Shop;
			const FEnv& Env = Shop.Env;
			const st_id AdaId = Shop.AdaId;
			Host::FFieldInfo const Info = Host::Field("loyalty.card", "email");
			CHECK(Info.bFound && Info.bInherited);
			const FRecordset Card = Base::Create(Env["loyalty.card"], Env.Vals({{"name", "Cy"}, {"email", "cy@example.com"}, {"points", 5}}));
			CHECK_EQ(Card.Get("points").AsInt(), int64_t{5});
			CHECK_EQ(Card.Get(Contacts::Name), std::string_view("Cy")); // read through the link
			const st_id PartnerId = Card.Get("partner_id").AsInt();
			CHECK(PartnerId > 0);
			const FRecordset Partner = Env["res.partner"].Browse({PartnerId});
			CHECK_EQ(Partner.Get(Contacts::Email), std::string_view("cy@example.com"));
			CHECK_EQ(Partner.Get(Contacts::Kind), std::string_view("person")); // the parent was created through its own chain

			Base::Write(Card, Env.Vals({{"name", "Cyrus"}, {"points", 9}})); // split between the two records
			CHECK_EQ(Partner.Get(Contacts::Name), std::string_view("Cyrus"));
			CHECK_EQ(Card.Get("points").AsInt(), int64_t{9});

			// Linking a card to an existing contact creates no new contact.
			const uint32_t ContactsBefore = Base::Search(Env["res.partner"], FDomain{}).Num();
			FRecordset Card2 = Base::Create(Env["loyalty.card"], Env.Vals({{"partner_id", FValue::Ref(AdaId)}}));
			CHECK_EQ(Base::Search(Env["res.partner"], FDomain{}).Num(), ContactsBefore);
			CHECK_EQ(Card2.Get(Contacts::Name), std::string_view("Ada"));
			// The card is a different model: it does not take the contact's methods.
			CHECK_ERROR("has no method 'greeting'", Contacts::Greeting(Card2));
		});

		Run("methods can be called by name with untyped arguments", [&]
		{
			FShop const Shop;
			const FEnv& Env = Shop.Env;
			const st_id AdaId = Shop.AdaId;
			FRecordset Ada = Env["res.partner"].Browse({AdaId});
			Base::Write(Ada, Env.Vals({{"kind", "reseller"}}));
			CHECK_EQ(std::string(Ada.CallDynamic("greeting").AsStr()), std::string("Hello Ada (reseller) *member*"));
			CHECK_ERROR("has no method 'no_such_method'", Ada.CallDynamic("no_such_method"));
			CHECK_ERROR("wrong number of arguments", Ada.CallDynamic("greeting", {FValue(1)}));
		});

		Run("one-to-many: an order lists its lines, found through the lines' link", [&]
		{
			FShop Shop;
			FEnv& Env = Shop.Env;
			const st_id AdaId = Shop.AdaId;
			const FRecordset Lines = Env["sale.order.line"];
			FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"name", "S100"}, {"partner_id", FValue::Ref(AdaId)}}));
			const FRecordset Other = Base::Create(Env["sale.order"], Env.Vals({{"name", "S101"}, {"partner_id", FValue::Ref(AdaId)}}));
			CHECK_EQ(Order.Get(Sale::LineIds).Num(), 0U);
			CHECK_EQ(Sale::Total(Order), 0.0);

			const FRecordset Pen = Base::Create(Lines, Env.Vals({{"name", "Pen"}, {"order_id", FValue::Ref(Order.Id())}, {"price", 2.5}}));
			const FRecordset Ink = Base::Create(Lines, Env.Vals({{"name", "Ink"}, {"order_id", FValue::Ref(Order.Id())}, {"price", 10.0}}));
			FRecordset Pad = Base::Create(Lines, Env.Vals({{"name", "Pad"}, {"order_id", FValue::Ref(Other.Id())}, {"price", 4.0}}));
			CHECK_EQ(Order.Get(Sale::LineIds).Ids(), (std::vector<st_id>{Pen.Id(), Ink.Id()}));
			CHECK_EQ(Sale::Total(Order), 12.5); // a method in the app, summing a column of the related records
			CHECK_EQ(Order.Get("line_ids").Count(), 2U);
			CHECK_EQ(Ink.Related("order_id").Get(Contacts::Name), std::string_view("S100"));

			Base::Write(Order, Env.Vals({{"line_ids", FValue::Link(Pad)}})); // take a line from the other order
			CHECK_EQ(Sale::Total(Order), 16.5);
			CHECK_EQ(Other.Get(Sale::LineIds).Num(), 0U);
			CHECK_EQ(Pad.Get(Sale::OrderId), Order.Id());
			CHECK_ERROR("'Order' is required on Sales order line", Base::Write(Order, Env.Vals({{"line_ids", FValue::Unlink(Pad)}})));
			CHECK(Base::Unlink(Pen));
			CHECK_EQ(Order.Get(Sale::LineIds).Ids(), (std::vector<st_id>{Ink.Id(), Pad.Id()}));

			Env.Commit();
			auto Again = Host::NewEnv(); // another environment reads the same from storage
			const FRecordset Stored = FEnv(Again.get())["sale.order"].Browse({Order.Id(), Other.Id()});
			CHECK_EQ(Stored[0].Get(Sale::LineIds).Num(), 2U);
			CHECK_EQ(Stored[1].Get(Sale::LineIds).Num(), 0U);
			CHECK_EQ(Sale::Total(Stored[0]), 14.0);
			CHECK_ERROR("expects a list of record ids", Base::Write(Order, Env.Vals({{"line_ids", 5}})));
		});

		Run("many-to-many: links live in a relation table and show from both sides", [&]
		{
			FShop const Shop;
			const FEnv& Env = Shop.Env;
			const st_id AdaId = Shop.AdaId;
			const FRecordset Tags = Env["res.partner.tag"];
			const FRecordset Vip = Base::Create(Tags, Env.Vals({{"name", "VIP"}}));
			const FRecordset Late = Base::Create(Tags, Env.Vals({{"name", "Pays late"}}));
			const FRecordset FreshTag = Base::Create(Tags, Env.Vals({{"name", "New"}}));
			const FRecordset Ada = Env["res.partner"].Browse({AdaId});
			const FRecordset Dee = Base::Create(Env["res.partner"], Env.Vals({{"name", "Dee"}, {"email", "dee@example.com"}, {"tag_ids", FValue::Ids({Vip.Id(), FreshTag.Id()})}}));
			CHECK_EQ(Dee.Get(Contacts::TagIds).Ids(), (std::vector<st_id>{Vip.Id(), FreshTag.Id()}));
			CHECK_EQ(Ada.Get(Contacts::TagIds).Num(), 0U);

			Base::Write(Ada, Env.Vals({{"tag_ids", FValue::Link(Vip)}}));
			Base::Write(Ada, Env.Vals({{"tag_ids", FValue::Link(Vip)}}));                         // linking twice changes nothing
			CHECK_EQ(Vip.Get(Contacts::PartnerIds).Ids(), (std::vector<st_id>{AdaId, Dee.Id()})); // seen from the tag
			CHECK_EQ(Late.Get(Contacts::PartnerIds).Num(), 0U);

			Base::Write(Late, Env.Vals({{"partner_ids", FValue::Ids({Dee.Id()})}})); // written from the other side
			CHECK_EQ(Dee.Get(Contacts::TagIds).Num(), 3U);
			Base::Write(Dee, Env.Vals({{"tag_ids", FValue::Unlink(FreshTag)}}));
			CHECK_EQ(Dee.Get(Contacts::TagIds).Ids(), (std::vector<st_id>{Vip.Id(), Late.Id()}));
			CHECK_EQ(FreshTag.Get(Contacts::PartnerIds).Num(), 0U);

			CHECK(Base::Unlink(Late)); // deleting a record removes its links
			CHECK_EQ(Dee.Get(Contacts::TagIds).Ids(), (std::vector<st_id>{Vip.Id()}));
			Base::Write(Dee, Env.Vals({{"tag_ids", FValue()}})); // null clears the list
			CHECK_EQ(Dee.Get(Contacts::TagIds).Num(), 0U);
			CHECK_EQ(Vip.Get(Contacts::PartnerIds).Ids(), (std::vector<st_id>{AdaId}));

			// A loyalty card stores its contact details on a contact, tags included.
			const FRecordset Card = Base::Create(Env["loyalty.card"], Env.Vals({{"name", "Eve"}, {"email", "eve@example.com"}, {"tag_ids", FValue::Ids({FreshTag.Id()})}}));
			CHECK_EQ(Card.Get(Contacts::TagIds).Ids(), (std::vector<st_id>{FreshTag.Id()}));
			Base::Write(Card, Env.Vals({{"tag_ids", FValue::Link(Vip)}}));
			CHECK_EQ(Card.Related("partner_id").Get(Contacts::TagIds).Num(), 2U);
			CHECK_EQ(Vip.Get(Contacts::PartnerIds).Num(), 2U);

			Env.Commit();
			auto Again = Host::NewEnv();
			CHECK_EQ(FEnv(Again.get())["res.partner.tag"].Browse({Vip.Id()}).Get(Contacts::PartnerIds).Num(), 2U);
			Host::FFieldInfo const Info = Host::Field("res.partner", "tag_ids");
			CHECK_EQ(Info.Type, std::string("many2many"));
			CHECK_EQ(Info.Comodel, std::string("res.partner.tag"));
			CHECK_EQ(Info.Relation, std::string("res_partner_res_partner_tag_rel"));
		});

		Run("search follows links: many2one, one-to-many, many-to-many and delegated fields", [&]
		{
			FShop const Shop;
			const FEnv& Env = Shop.Env;
			const FRecordset Partners = Env["res.partner"];
			const FRecordset Orders = Env["sale.order"];
			const FRecordset Lines = Env["sale.order.line"];
			const FRecordset Cards = Env["loyalty.card"];
			const FRecordset Gold = Base::Create(Env["res.partner.tag"], Env.Vals({{"name", "Gold"}}));
			const FRecordset Fay = Base::Create(Partners, Env.Vals({{"name", "Fay"}, {"email", "fay@example.com"}, {"tag_ids", FValue::Ids({Gold.Id()})}}));
			const FRecordset Gus = Base::Create(Partners, Env.Vals({{"name", "Gus"}, {"email", "gus@example.com"}}));
			const FRecordset Big = Base::Create(Orders, Env.Vals({{"name", "Q-big"}, {"partner_id", FValue::Ref(Fay.Id())}}));
			const FRecordset Small = Base::Create(Orders, Env.Vals({{"name", "Q-small"}, {"partner_id", FValue::Ref(Gus.Id())}}));
			Base::Create(Orders, Env.Vals({{"name", "Q-empty"}, {"partner_id", FValue::Ref(Gus.Id())}}));
			Base::Create(Lines, Env.Vals({{"name", "Desk"}, {"order_id", FValue::Ref(Big.Id())}, {"price", 400.0}}));
			Base::Create(Lines, Env.Vals({{"name", "Lamp"}, {"order_id", FValue::Ref(Big.Id())}, {"price", 30.0}}));
			Base::Create(Lines, Env.Vals({{"name", "Clip"}, {"order_id", FValue::Ref(Small.Id())}, {"price", 2.0}}));

			// Through a one-to-many: "has a line that...".
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain{{"name", ST_LIKE, "Q-"}, {"line_ids.price", ST_GT, 100.0}})), (FStrings{"Q-big"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain{{"name", ST_LIKE, "Q-"}, {"line_ids.price", ST_LT, 50.0}})), (FStrings{"Q-big", "Q-small"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain{{"name", ST_LIKE, "Q-"}, {"line_ids", ST_EQ, FValue()}})), (FStrings{"Q-empty"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain{{"name", ST_LIKE, "Q-"}, {"line_ids", ST_NE, FValue()}})), (FStrings{"Q-big", "Q-small"}));
			// Through a many2one, and further.
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain{{"partner_id.name", ST_EQ, "Gus"}})), (FStrings{"Q-small", "Q-empty"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain{{"partner_id.tag_ids.name", ST_EQ, "Gold"}})), (FStrings{"Q-big"}));
			CHECK_EQ(NamesOf(Base::Search(Lines, FDomain{{"order_id.partner_id.name", ST_EQ, "Fay"}})), (FStrings{"Desk", "Lamp"}));
			// Through a many-to-many.
			const std::vector<st_id> Both{Fay.Id(), Gus.Id()};
			const FValue Pair = FValue::Ids(Both); // a Value only points at its ids, so the list must outlive it
			CHECK_EQ(NamesOf(Base::Search(Partners, FDomain{{"tag_ids.name", ST_ILIKE, "gol"}})), (FStrings{"Fay"}));
			CHECK_EQ(NamesOf(Base::Search(Partners, FDomain{{"tag_ids", ST_IN, FValue::Ids({Gold.Id()})}})), (FStrings{"Fay"}));
			CHECK_EQ(NamesOf(Base::Search(Partners, FDomain{{"id", ST_IN, Pair}, {"tag_ids", ST_NOT_IN, FValue::Ids({Gold.Id()})}})), (FStrings{"Gus"}));
			CHECK_EQ(NamesOf(Base::Search(Partners, FDomain{{"id", ST_IN, Pair}, {"tag_ids", ST_EQ, FValue()}})), (FStrings{"Gus"}));
			// A card's name and email are kept on its contact; searching the card finds them there.
			const FRecordset Card = Base::Create(Cards, Env.Vals({{"name", "Hal"}, {"email", "hal@example.com"}, {"points", 3}}));
			CHECK_EQ(Base::Search(Cards, FDomain{{"name", ST_EQ, "Hal"}}).Ids(), (std::vector<st_id>{Card.Id()}));
			CHECK_EQ(Base::Search(Cards, FDomain{{"email", ST_ILIKE, "HAL@"}, {"points", ST_EQ, 3}}).Ids(), (std::vector<st_id>{Card.Id()}));
			CHECK_EQ(Base::Search(Cards, FDomain{{"name", ST_EQ, "Nobody"}}).Num(), 0U);

			CHECK_ERROR("does not refer to other records", Base::Search(Orders, FDomain{{"name.first", ST_EQ, "x"}}));
			CHECK_ERROR("search it with =, !=, in or not in", Base::Search(Orders, FDomain{{"line_ids", ST_GT, 1}}));
			CHECK_ERROR("has no field 'nope'", Base::Search(Orders, FDomain{{"partner_id.nope", ST_EQ, 1}}));
		});

		Run("search: either-or and not, a chosen order, pages and counts", [&]
		{
			FShop Shop;
			FEnv& Env = Shop.Env;
			const FRecordset Partners = Env["res.partner"];
			const FRecordset Orders = Env["sale.order"];
			const FRecordset Ida = Base::Create(Partners, Env.Vals({{"name", "Ida"}, {"email", "ida@example.com"}}));
			const FRecordset Jon = Base::Create(Partners, Env.Vals({{"name", "Jon"}, {"email", "jon@example.com"}}));
			const auto Order = [&](const char* Name, double Amount, const FRecordset& Customer)
			{
				Base::Create(Orders, Env.Vals({{"name", Name}, {"partner_id", FValue::Ref(Customer.Id())}, {"amount", Amount}}));
			};
			Order("S-c", 30.0, Ida);
			Order("S-a", 10.0, Jon);
			Order("S-d", 30.0, Ida);
			Order("S-b", 20.0, Jon);
			const FDomain Mine{{.Field = "name", .OperatorCode = ST_LIKE, .Value = "S-"}};
			const FDomain Cheap{{.Field = "amount", .OperatorCode = ST_LT, .Value = 15.0}};
			const FDomain Dear{{.Field = "amount", .OperatorCode = ST_GT, .Value = 25.0}};

			// Either-or, not, and the two mixed; without an order, records come by id.
			CHECK_EQ(NamesOf(Base::Search(Orders, Mine && (Cheap || Dear))), (FStrings{"S-c", "S-a", "S-d"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, Mine && !Dear)), (FStrings{"S-a", "S-b"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, Mine && !(Cheap || Dear))), (FStrings{"S-b"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain::All({Mine, FDomain::Any({Cheap, Dear, FDomain{{"amount", ST_EQ, 20.0}}})}))), (FStrings{"S-c", "S-a", "S-d", "S-b"}));
			// Conditions on linked records combine the same way.
			CHECK_EQ(NamesOf(Base::Search(Orders, Mine && (FDomain{{"partner_id.name", ST_EQ, "Jon"}} || Dear))), (FStrings{"S-c", "S-a", "S-d", "S-b"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, Mine && !FDomain{{"partner_id.name", ST_EQ, "Jon"}})), (FStrings{"S-c", "S-d"}));
			// The same, written as Odoo writes it: "or" stands before the two conditions it joins.
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain().Where("name", ST_LIKE, "S-").Operator(ST_OR).Where("amount", ST_LT, 15.0).Where("amount", ST_GT, 25.0))),
			         (FStrings{"S-c", "S-a", "S-d"}));
			CHECK_EQ(Base::Search(Orders, FDomain::Any({})).Num(), 0U);         // one of nothing: no record
			CHECK_EQ(Base::Search(Orders, Mine && FDomain::All({})).Num(), 4U); // all of nothing: every record
			CHECK_ERROR("incomplete", Base::Search(Orders, FDomain().Operator(ST_OR).Where("amount", ST_LT, 15.0)));
			{ // a long list of alternatives is fine however it is nested
				FDomain Many{{.Field = "amount", .OperatorCode = ST_EQ, .Value = -1.0}};
				for (int Index = 0; Index < 500; ++Index)
				{
					Many = Many || FDomain{{.Field = "amount", .OperatorCode = ST_EQ, .Value = Index % 2 != 0 ? 10.0 : -2.0}};
				}
				CHECK_EQ(NamesOf(Base::Search(Orders, Mine && Many)), (FStrings{"S-a"}));
			}

			// A chosen order; records that tie come by id.
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain(Mine).OrderBy("name"))), (FStrings{"S-a", "S-b", "S-c", "S-d"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain(Mine).OrderBy("name", true))), (FStrings{"S-d", "S-c", "S-b", "S-a"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain(Mine).OrderBy("amount desc"))), (FStrings{"S-c", "S-d", "S-b", "S-a"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain(Mine).OrderBy("amount DESC, name desc"))), (FStrings{"S-d", "S-c", "S-b", "S-a"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain(Mine).OrderBy("id desc"))), (FStrings{"S-b", "S-d", "S-a", "S-c"}));
			// By a link: in the order of the records linked to, two of one name apart, and the same backwards.
			const auto ByCustomer = [&](const char* Wanted)
			{
				FStrings Out;
				const FRecordset Found = Base::Search(Orders, FDomain(Mine).OrderBy(Wanted));
				for (uint32_t Index = 0; Index < Found.Num(); ++Index)
				{
					Out.push_back(std::string(Found[Index].Related("partner_id").Get("name").AsStr()) + " " + std::string(Found[Index].Get("name").AsStr()));
				}
				return Out;
			};
			FStrings Forwards = ByCustomer("partner_id, name");
			FStrings Backwards = ByCustomer("partner_id desc, name desc");
			CHECK(Forwards.size() == 4 && std::ranges::is_sorted(Forwards) && Forwards.front().substr(0, 3) != Forwards.back().substr(0, 3));
			std::ranges::reverse(Backwards);
			CHECK_EQ(Forwards, Backwards);
			// Pages.
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain(Mine).OrderBy("name").Offset(1).Limit(2))), (FStrings{"S-b", "S-c"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain(Mine).OrderBy("name").Offset(3).Limit(2))), (FStrings{"S-d"}));
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain(Mine).Offset(3))), (FStrings{"S-b"}));
			CHECK_EQ(Base::Search(Orders, FDomain(Mine).Offset(9)).Num(), 0U);
			// Counting does not fetch, and ignores the page asked for.
			CHECK_EQ(Base::SearchCount(Orders, Mine), 4);
			CHECK_EQ(Base::SearchCount(Orders, (Mine && Dear).Limit(1).Offset(1)), 1); // counting stops at the limit
			CHECK_EQ(Base::SearchCount(Orders, (Mine && Dear).Limit(3)), 2);
			CHECK_EQ(Base::SearchCount(Orders, Mine && FDomain{{"partner_id.name", ST_EQ, "Jon"}}), 2);

			CHECK_ERROR("has no field 'nope' to order by", Base::Search(Orders, FDomain(Mine).OrderBy("nope")));
			CHECK_ERROR("it lists records", Base::Search(Orders, FDomain(Mine).OrderBy("line_ids")));
			CHECK_ERROR("not stored with the record", Base::Search(Orders, FDomain(Mine).OrderBy("partner_email")));
			CHECK_ERROR("is not understood", Base::Search(Orders, FDomain(Mine).OrderBy("name sideways")));
		});

		Run("delete rules: a customer with orders stays, lines go with their order, a card goes with its contact", [&]
		{
			FShop const Shop;
			const FEnv& Env = Shop.Env;
			const FRecordset Partners = Env["res.partner"];
			const FRecordset Lines = Env["sale.order.line"];
			FRecordset Ivy = Base::Create(Partners, Env.Vals({{"name", "Ivy"}, {"email", "ivy@example.com"}}));
			const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"name", "D-1"}, {"partner_id", FValue::Ref(Ivy.Id())}}));
			Base::Create(Lines, Env.Vals({{"name", "D-line 1"}, {"order_id", FValue::Ref(Order.Id())}}));
			Base::Create(Lines, Env.Vals({{"name", "D-line 2"}, {"order_id", FValue::Ref(Order.Id())}}));
			FRecordset Card = Base::Create(Env["loyalty.card"], Env.Vals({{"partner_id", FValue::Ref(Ivy.Id())}}));

			CHECK_ERROR("1 Sales order record still refers to it through 'Customer'", Base::Unlink(Ivy));
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_EQ, "Ivy"}}).Num(), 1U);
			CHECK(Base::Unlink(Order));
			CHECK_EQ(Base::Search(Lines, FDomain{{"name", ST_LIKE, "D-line"}}).Num(), 0U);
			CHECK(Base::Unlink(Ivy));
			CHECK_EQ(Base::Search(Env["loyalty.card"], FDomain{{"id", ST_EQ, Card.Id()}}).Num(), 0U);
			CHECK_ERROR("does not exist", Card.Get("points"));
		});

		Run("computed fields: worked out from other records, kept up to date, searchable when stored", [&]
		{
			FShop Shop;
			FEnv& Env = Shop.Env;
			const FRecordset Partners = Env["res.partner"];
			const FRecordset Orders = Env["sale.order"];
			const FRecordset Lines = Env["sale.order.line"];
			const FRecordset Lia = Base::Create(Partners, Env.Vals({{"name", "Lia"}, {"email", "lia@example.com"}}));
			FRecordset First = Base::Create(Orders, Env.Vals({{"name", "C-1"}, {"partner_id", FValue::Ref(Lia.Id())}}));
			const FRecordset Second = Base::Create(Orders, Env.Vals({{"name", "C-2"}, {"partner_id", FValue::Ref(Lia.Id())}}));
			CHECK_EQ(First.Get(Sale::TotalAmount), 0.0);
			const FRecordset Desk = Base::Create(Lines, Env.Vals({{"name", "Desk"}, {"order_id", FValue::Ref(First.Id())}, {"price", 300.0}}));
			const FRecordset Lamp = Base::Create(Lines, Env.Vals({{"name", "Lamp"}, {"order_id", FValue::Ref(First.Id())}, {"price", 40.0}}));
			const FRecordset Pen = Base::Create(Lines, Env.Vals({{"name", "Pen"}, {"order_id", FValue::Ref(Second.Id())}, {"price", 2.0}}));
			CHECK_EQ(First.Get(Sale::TotalAmount), 340.0);
			CHECK_EQ(Second.Get(Sale::TotalAmount), 2.0);
			Base::Write(Lamp, Env.Vals({{"price", 60.0}})); // a price changes
			CHECK_EQ(First.Get(Sale::TotalAmount), 360.0);
			Base::Write(Lamp, Env.Vals({{"order_id", FValue::Ref(Second.Id())}})); // a line moves: both orders change
			CHECK_EQ(First.Get(Sale::TotalAmount), 300.0);
			CHECK_EQ(Second.Get(Sale::TotalAmount), 62.0);
			CHECK(Base::Unlink(Pen)); // a line is deleted
			CHECK_EQ(Second.Get(Sale::TotalAmount), 60.0);
			Base::Write(First, Env.Vals({{"line_ids", FValue::Link(Lamp)}})); // the list is changed from the order's side
			CHECK_EQ(First.Get(Sale::TotalAmount), 360.0);
			CHECK_EQ(Second.Get(Sale::TotalAmount), 0.0);

			// A stored computed field is a column like any other: it can be searched.
			CHECK_EQ(NamesOf(Base::Search(Orders, FDomain{{"name", ST_LIKE, "C-"}, {"total_amount", ST_GT, 100.0}})), (FStrings{"C-1"}));
			CHECK(Host::Field("sale.order", "total_amount").bComputed && Host::Field("sale.order", "total_amount").bStored);
			CHECK_EQ(Host::Field("sale.order", "total_amount").Depends, std::string("line_ids.price_subtotal"));

			// A customer's revenue: computed from a computed field, through a list.
			CHECK_EQ(Lia.Get(Sale::Revenue), 360.0);
			Base::Write(Desk, Env.Vals({{"price", 500.0}}));
			CHECK_EQ(Lia.Get(Sale::Revenue), 560.0);
			FRecordset Mo = Base::Create(Partners, Env.Vals({{"name", "Mo"}, {"email", "mo@example.com"}}));
			Base::Write(Second, Env.Vals({{"partner_id", FValue::Ref(Mo.Id())}, {"line_ids", FValue::Link(Lamp)}})); // an order, and a line with it, go to Mo
			CHECK_EQ(Lia.Get(Sale::Revenue), 500.0);
			CHECK_EQ(Mo.Get(Sale::Revenue), 60.0);
			// A total worked out when read is not searched; its children are, and the refusal says so.
			CHECK_ERROR("search the children instead, as [('order_ids.total_in_company', '>=', 100)]", Base::Search(Partners, FDomain{{"revenue", ST_GE, 500.0}}));
			CHECK_EQ(NamesOf(Base::Search(Partners, FDomain{{"order_ids.total_amount", ST_GE, 500.0}})), (FStrings{"Lia"}));

			// A related field reads through a link, and follows both the link and the value behind it.
			CHECK_EQ(First.Get(Sale::PartnerEmail), std::string_view("lia@example.com"));
			Base::Write(Lia, Env.Vals({{"email", "lia@new.example.com"}}));
			CHECK_EQ(First.Get(Sale::PartnerEmail), std::string_view("lia@new.example.com"));
			Base::Write(First, Env.Vals({{"partner_id", FValue::Ref(Mo.Id())}}));
			CHECK_EQ(First.Get(Sale::PartnerEmail), std::string_view("mo@example.com"));
			CHECK_EQ(Host::Field("sale.order", "partner_email").Type, std::string("char"));
			CHECK_ERROR("it is not stored (declare it with .stored() to search on it)", Base::Search(Orders, FDomain{{"partner_email", ST_EQ, "x"}}));
			CHECK_EQ(Lia.Get(Sale::Revenue), 0.0);
			CHECK_EQ(Mo.Get(Sale::Revenue), 560.0);

			// Nobody sets a computed value by hand.
			CHECK_ERROR("'Total Amount' on Sales order is worked out from other fields and cannot be set directly",
			            Base::Write(First, Env.Vals({{"total_amount", 1.0}})));
			CHECK_ERROR("cannot be set directly", First.Set(Sale::TotalAmount, 1.0));
			CHECK_ERROR("cannot be set directly",
			            Base::Create(Orders, Env.Vals({{"name", "C-3"}, {"partner_id", FValue::Ref(Mo.Id())}, {"total_amount", 5.0}})));

			// A card's label uses a field kept on its contact; it follows changes made on either record.
			const FRecordset Card = Base::Create(Env["loyalty.card"], Env.Vals({{"name", "Nia"}, {"email", "nia@example.com"}, {"points", 7}}));
			CHECK_EQ(Card.Get("label").AsStr(), std::string_view("Nia (7)"));
			Base::Write(Card, Env.Vals({{"points", 8}}));
			CHECK_EQ(Card.Get("label").AsStr(), std::string_view("Nia (8)"));
			Base::Write(Card.Related("partner_id"), Env.Vals({{"name", "Nina"}}));
			CHECK_EQ(Card.Get("label").AsStr(), std::string_view("Nina (8)"));

			// What was stored is what another environment reads, with nothing left to work out.
			Env.Commit();
			auto OtherHandle = Host::NewEnv();
			const FEnv Other(OtherHandle.get());
			CHECK_EQ(Other["sale.order"].Browse({Second.Id()}).Get(Sale::TotalAmount), 60.0);
			CHECK_EQ(Other["res.partner"].Browse({Mo.Id()}).Get(Sale::Revenue), 560.0);
			CHECK_EQ(Other["loyalty.card"].Browse({Card.Id()}).Get("label").AsStr(), std::string_view("Nina (8)"));
			CHECK_EQ(Base::Search(Other["loyalty.card"], FDomain{{"label", ST_EQ, "Nina (8)"}}).Ids(), (std::vector<st_id>{Card.Id()}));
		});

		Run("transactions: changes are private until commit, and can be undone", [&]
		{
			FShop Shop;
			FEnv& Env = Shop.Env;
			const st_id AdaId = Shop.AdaId;
			Env.Commit();
			FRecordset Partners = Env["res.partner"];
			const FRecordset Ada = Partners.Browse({AdaId});
			const uint32_t Before = Base::Search(Partners, FDomain{}).Num();
			FRecordset Jo = Base::Create(Partners, Env.Vals({{"name", "Jo"}, {"email", "jo@example.com"}}));
			Base::Write(Ada, Env.Vals({{"credit_limit", 999.0}}));
			CHECK_EQ(Ada.Get(Sale::CreditLimit), 999.0);
			if (!Program().Postgres.empty())
			{ // the in-memory storage can undo, but does not hide unfinished work from others
				auto OtherHandle = Host::NewEnv();
				const FEnv Other(OtherHandle.get());
				CHECK_EQ(Base::Search(Other["res.partner"], FDomain{{"name", ST_EQ, "Jo"}}).Num(), 0U);
				CHECK_EQ(Other["res.partner"].Browse({AdaId}).Get(Sale::CreditLimit), 250.0);
			}
			Env.Rollback();
			CHECK_EQ(Base::Search(Partners, FDomain{}).Num(), Before);
			CHECK_EQ(Ada.Get(Sale::CreditLimit), 250.0); // what the environment remembered was undone too
			CHECK_ERROR("does not exist", Jo.Get(Contacts::Name));

			// One step of a transaction can be all-or-nothing on its own.
			FRecordset Kit = Base::Create(Partners, Env.Vals({{"name", "Kit"}, {"email", "kit@example.com"}}));
			CHECK_ERROR("boom", Env.Atomic([&]
			{
				Base::Write(Kit, Env.Vals({{"name", "Kitty"}}));
				Base::Create(Partners, Env.Vals({{"name", "Lost"}, {"email", "lost@example.com"}}));
				throw FError("boom");
			}));
			CHECK_EQ(Kit.Get(Contacts::Name), std::string_view("Kit"));
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_EQ, "Lost"}}).Num(), 0U);
			Env.Atomic([&]
			{ Base::Write(Kit, Env.Vals({{"name", "Kim"}})); });
			CHECK_EQ(Kit.Get(Contacts::Name), std::string_view("Kim"));

			{ // an environment that closes without committing leaves nothing behind
				auto ThirdHandle = Host::NewEnv();
				const FEnv Tmp(ThirdHandle.get());
				Base::Create(Tmp["res.partner"], Tmp.Vals({{"name", "Ghost"}, {"email", "ghost@example.com"}}));
			}
			Env.Commit();
			auto OtherHandle = Host::NewEnv();
			const FRecordset Seen = FEnv(OtherHandle.get())["res.partner"];
			CHECK_EQ(Base::Search(Seen, FDomain{{"name", ST_EQ, "Kim"}}).Num(), 1U);
			CHECK_EQ(Base::Search(Seen, FDomain{{"name", ST_EQ, "Ghost"}}).Num(), 0U);
			CHECK_EQ(Base::Search(Seen, FDomain{}).Num(), Before + 1);
		});

		Run("threads: each works in its own environment, on its own connection", [&]
		{
			FShop const Shop;
			const FEnv& Env = Shop.Env;
			Env.SetSetting("default_credit", 100.0);
			Env.Commit();
			constexpr int Threads = 8;
			constexpr int Each = 25;
			std::atomic<int> Failures{0};
			std::mutex Mutex;
			std::string FirstError;
			std::vector<std::thread> Workers;
			Workers.reserve(Threads);
			for (int ThreadIndex = 0; ThreadIndex < Threads; ++ThreadIndex)
			{
				Workers.emplace_back([&, ThreadIndex]
				{
					try
					{
						auto Handle = Host::NewEnv();
						const FEnv Mine(Handle.get());
						const std::string TagName = "Team " + std::to_string(ThreadIndex);
						const std::string Name = "Worker-" + std::to_string(ThreadIndex);
						const FRecordset Tag = Base::Create(Mine["res.partner.tag"], Mine.Vals({{"name", TagName}}));
						for (int Index = 0; Index < Each; ++Index)
						{
							const FRecordset Record = Base::Create(Mine["res.partner"], Mine.Vals({{"name", Name}, {"email", "w@example.com"}, {"tag_ids", FValue::Link(Tag)}}));
							if (!Detail::IsExactly(Mine.Setting("default_credit").AsFloat(), 100.0) || Record.Get(Contacts::Kind) != "person")
							{
								++Failures;
							}
							if (Index % 5 == 4)
							{
								Mine.Commit(); // several transactions per thread
							}
						}
						if (Base::Search(Mine["res.partner"], FDomain{{.Field = "tag_ids.name", .OperatorCode = ST_EQ, .Value = TagName}}).Num() != NumberAs<uint32_t>(Each))
						{
							++Failures;
						}
						if (Tag.Get(Contacts::PartnerIds).Num() != NumberAs<uint32_t>(Each))
						{
							++Failures;
						}
						// Work that is rolled back in one thread does not disturb the others.
						Base::Create(Mine["res.partner"], Mine.Vals({{"name", "Worker-undone"}, {"email", "w@example.com"}}));
						Mine.Rollback();
					}
					catch (const std::exception& Ex)
					{
						++Failures;
						std::scoped_lock<std::mutex> const Lock(Mutex);
						if (FirstError.empty())
						{
							FirstError = Ex.what();
						}
					}
				});
			}
			for (std::thread& Worker : Workers)
			{
				Worker.join();
			}
			if (!FirstError.empty())
			{
				std::cout << "    thread: " << FirstError << "\n";
			}
			CHECK_EQ(Failures.load(), 0);
			CHECK_EQ(Base::Search(Env["res.partner"], FDomain{{"name", ST_LIKE, "Worker-"}}).Num(), uint32_t(Threads * Each));
			CHECK_EQ(Base::Search(Env["res.partner.tag"], FDomain{{"name", ST_LIKE, "Team "}}).Num(), uint32_t(Threads));
		});

		Run("removing an app removes its behaviour and its data, and leaves the others' alone", [&]
		{
			FShop const Shop;
			const FEnv& Env = Shop.Env;
			const st_id AdaId = Shop.AdaId;
			Base::Create(Env["res.partner"], Env.Vals({{"name", "Bob"}, {"email", "bob@example.com"}}));
			Base::Create(Env["sale.order"], Env.Vals({{"name", "S1"}, {"partner_id", FValue::Ref(AdaId)}}));
			Base::Create(Env["loyalty.card"], Env.Vals({{"partner_id", FValue::Ref(AdaId)}, {"points", 5}}));
			Env.Commit();
			std::string ErrorText;
			CHECK(!Host::Uninstall("contacts", ErrorText));
			CHECK(Strata::HasPart(ErrorText, "still needed by"));
			ErrorText.clear();
			CHECK(Host::Uninstall("sale", ErrorText));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "mail", "contacts", "loyalty", "stock"}));
			auto Handle = Host::NewEnv();
			const FRecordset Partners = FEnv(Handle.get())["res.partner"];
			CHECK_EQ(std::string(Contacts::Greeting(Partners.Browse({AdaId}))), std::string("Hello Ada *member*"));
			CHECK_ERROR("no model 'sale.order'", FEnv(Handle.get())["sale.order"]);
			const FRecordset Bob = Base::Search(Partners, FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Bob"}});
			CHECK(Bob.Num() == 1 && Base::Unlink(Bob));
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_EQ, "Bob"}}).Num(), 0U);
			// Ada's order went with the app, and her loyalty card, another app's, did not.
			const FRecordset Cards = FEnv(Handle.get())["loyalty.card"];
			CHECK_EQ(Base::Search(Cards, FDomain{}).Num(), 1U);
			FEnv(Handle.get()).Commit();
			auto Again = Host::NewEnv();
			CHECK_EQ(Base::Search(FEnv(Again.get())["res.partner"], FDomain{{"name", ST_EQ, "Bob"}}).Num(), 0U);
		});
	}

	void PostgresTests()
	{
		Run("a PostgreSQL database keeps its records and its installed apps", [&]
		{
			if (Program().Postgres.empty())
			{
				Skip("the records are kept in memory");
				return;
			}
			const std::string Storage = FreshSchema("disk");
			std::string ErrorText;
			CHECK(Start(Storage));
			CHECK(Install({"sale", "loyalty"}));
			st_id AdaId = 0;
			st_id CardId = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"email", "ada@example.com"}, {"kind", "reseller"}}));
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Bob"}, {"email", "bob@example.com"}, {"credit_limit", 20.5}}));
				const FRecordset Card = Base::Create(Env["loyalty.card"], Env.Vals({{"name", "Cy"}, {"email", "cy@example.com"}, {"points", 5}}));
				Base::Write(Ada, Env.Vals({{"credit_limit", 250.0}}));
				const FRecordset Vip = Base::Create(Env["res.partner.tag"], Env.Vals({{"name", "VIP"}}));
				Base::Write(Ada, Env.Vals({{"tag_ids", FValue::Link(Vip)}}));
				const FRecordset Order = Base::Create(Env["sale.order"], Env.Vals({{"name", "S1"}, {"partner_id", FValue::Ref(Ada.Id())}}));
				Base::Create(Env["sale.order.line"], Env.Vals({{"name", "Pen"}, {"order_id", FValue::Ref(Order.Id())}, {"price", 2.5}}));
				Base::Create(Env["sale.order.line"], Env.Vals({{"name", "Ink"}, {"order_id", FValue::Ref(Order.Id())}, {"price", 10.0}}));
				AdaId = Ada.Id();
				CardId = Card.Id();
				Env.Commit();
				CHECK(!Host::Close(ErrorText)); // refused while an environment is open
			}
			ErrorText.clear();
			CHECK(Host::Close(ErrorText));
			CHECK(Host::Open(Storage, ErrorText));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "mail", "contacts", "stock", "sale", "loyalty"}));

			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			FRecordset Partners = Env["res.partner"];
			FRecordset Ada = Partners.Browse({AdaId});
			CHECK_EQ(Ada.Get(Contacts::Name), std::string_view("Ada"));
			CHECK_EQ(Ada.Get(Contacts::Kind), std::string_view("reseller"));
			CHECK_EQ(Ada.Get(Sale::CreditLimit), 250.0);
			CHECK_EQ(std::string(Contacts::Greeting(Ada)), std::string("Hello Ada (reseller) *member*"));
			CHECK_EQ(Ada.Get(Contacts::TagIds).Get(Contacts::Name), std::string_view("VIP")); // links survived the restart
			CHECK_EQ(Ada.Get(Contacts::TagIds).Get(Contacts::PartnerIds).Ids(), (std::vector<st_id>{AdaId}));
			const FRecordset Order = Base::Search(Env["sale.order"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "S1"}});
			CHECK_EQ(Order.Get(Sale::LineIds).Num(), 2U);
			CHECK_EQ(Sale::Total(Order), 12.5);
			CHECK_EQ(Base::Search(Partners, FDomain{}).Num(), 5U); // and base.main_partner (the first company's contact) and base.partner_admin
			CHECK_EQ(NamesOf(Base::Search(Partners, FDomain{{"name", ST_ILIKE, "AD"}}).Sorted("name")), (FStrings{"Ada", "Administrator"}));
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_LIKE, "AD"}}).Num(), 0U);
			CHECK_EQ(Base::Search(Partners, FDomain{{"credit_limit", ST_EQ, 0.0}}).Num(), 3U); // and the two contacts there before sale: a new column gives them its default
			CHECK_EQ(Base::Search(Partners, FDomain{{"credit_limit", ST_LT, 100.0}, {"credit_limit", ST_GT, 0.0}}).Get(Contacts::Name), std::string_view("Bob"));
			CHECK_EQ(Base::Search(Partners, FDomain{{"kind", ST_NE, "reseller"}}).Num(), 4U); // base.main_partner and the administrator's have no kind: not 'reseller' either
			CHECK_EQ(Base::Search(Partners, FDomain{{"kind", ST_EQ, "reseller"}, {"name", ST_EQ, "Ada"}}).Num(), 1U);
			CHECK_EQ(Base::Search(Partners, FDomain{}.Limit(2)).Num(), 2U);
			CHECK_EQ(Base::Search(Partners, FDomain{}).Sum(Sale::CreditLimit), 270.5);

			const FRecordset Card = Env["loyalty.card"].Browse({CardId});
			CHECK_EQ(Card.Get(Contacts::Name), std::string_view("Cy")); // stored on the linked contact
			CHECK_EQ(Card.Get("points").AsInt(), int64_t{5});
			// Searches that follow links run as one statement in the database.
			CHECK_EQ(Base::Search(Env["sale.order"], FDomain{{"line_ids.price", ST_GT, 5.0}}).Num(), 1U);
			CHECK_EQ(Base::Search(Env["sale.order"], FDomain{{"line_ids.price", ST_GT, 50.0}}).Num(), 0U);
			CHECK_EQ(Base::Search(Env["sale.order.line"], FDomain{{"order_id.partner_id.tag_ids.name", ST_EQ, "VIP"}}).Num(), 2U);
			CHECK_EQ(Base::Search(Env["loyalty.card"], FDomain{{"name", ST_EQ, "Cy"}}).Id(), CardId); // a field kept on the linked contact

			// Ada still has an order, and an order must have a customer.
			CHECK_ERROR("1 Sales order record still refers to it through 'Customer'", Base::Unlink(Ada));
			CHECK(Base::Unlink(Order)); // its lines go with it
			CHECK_EQ(Base::Search(Env["sale.order.line"], FDomain{}).Num(), 0U);
			CHECK(Base::Unlink(Ada));
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_EQ, "Ada"}}).Num(), 0U);
			CHECK_ERROR("does not exist", Partners.Browse({9999}).Get(Contacts::Name));

			// Text is data, never SQL: quotes, semicolons and wildcards are stored and matched literally.
			const char* Odd = "O'Brien\"; DROP TABLE res_partner; -- 100%_";
			const FRecordset Tricky = Base::Create(Partners, Env.Vals({{"name", Odd}, {"email", "o@example.com"}}));
			Env.Commit();
			auto Other = Host::NewEnv();
			CHECK_EQ(FEnv(Other.get())["res.partner"].Browse({Tricky.Id()}).Get(Contacts::Name), std::string_view(Odd));
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_EQ, Odd}}).Num(), 1U);
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_LIKE, "100%_"}}).Num(), 1U);
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_LIKE, "%"}}).Num(), 1U);        // a literal percent sign, not "anything"
			const FRecordset Zoe = Base::Create(Partners, Env.Vals({{"name", "Zoë Ødegård"}})); // letters of more than one byte are looked for whole
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_LIKE, "oë Ø"}}).Num(), 1U);
			Base::Unlink(Zoe);
			CHECK_EQ(Base::Search(Partners, FDomain{}).Num(), 5U); // the table is still there
			const FRecordset Slashed = Base::Create(Partners, Env.Vals({{"name", "C:\\_old\\50%off"}, {"email", "c@example.com"}}));
			for (const char* Part : {"\\_OLD", "\\50%", "c:\\", "50%OFF"})
			{
				CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_ILIKE, Part}}).Ids(), Slashed.Ids());
				CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_NOT_ILIKE, Part}}).Num(), 5U);
			}
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_LIKE, "_old"}}).Ids(), Slashed.Ids());
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_LIKE, "_OLD"}}).Num(), 0U);
			CHECK_EQ(Base::Search(Partners, FDomain{{"name", ST_NOT_LIKE, "_OLD"}}).Num(), 6U);

			// Names are never SQL either: a field, an order, a grouping or a time zone that tries to be is refused or taken
			// as a value, and the table stays.
			const char* Sneaky = "name\"; DROP TABLE res_partner; --";
			CHECK_ERROR("has no field", Base::Search(Partners, FDomain{{Sneaky, ST_EQ, "x"}}));
			CHECK_ERROR("is not understood", Base::Search(Partners, FDomain{}.OrderBy(Sneaky)));
			CHECK_ERROR("is not understood", Base::Search(Partners, FDomain{}.OrderBy("name; DROP TABLE res_partner")));
			CHECK_ERROR("has no field", Partners.ReadGroup(FDomain(), {Sneaky}, {"__count"}));
			CHECK_ERROR("a date can be grouped by", Partners.ReadGroup(FDomain(), {"create_date:month') ; DROP TABLE res_partner; --"}, {"__count"}));
			CHECK_ERROR("a total is written", Partners.ReadGroup(FDomain(), {"name"}, {"id:sum); DROP TABLE res_partner; --"}));
			{
				const FContextScope Zone = Env.WithContext({{"tz", "UTC'; DROP TABLE res_partner; --"}});
				CHECK_ERROR("there is no time zone", Partners.ReadGroup(FDomain(), {"create_date:day"}, {"__count"}));
			}
			CHECK_EQ(Base::Search(Partners, FDomain{}).Num(), 6U); // the table is still there
		});
	}

	void MountingSampleAppTestsEach()
	{
		LibraryTests();
		PostgresTests();
	}
} // namespace

extern const FArea MountingSampleAppTests;
constinit const FArea MountingSampleAppTests("sample apps", {}, MountingSampleAppTestsEach);
