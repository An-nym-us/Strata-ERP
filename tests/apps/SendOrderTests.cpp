// Sending a quotation, an order or a request for quotation by email with its PDF: what the letter says, that the document
// that went out counts as sent, and that one taken back in time does not (MailWrite.h, SaleOrder.cpp, PurchaseOrder.cpp).
#include "PurchaseWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/LetterWorld.h"
#include "worlds/LoginWorld.h"
#include "worlds/MailWorld.h"

#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

namespace
{
	std::string StateOf(const char* Model, st_id Order)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = Env[Model].Browse({Order}).Get("state").AsStr(); });
		return Out;
	}
	st_id IdOf(std::string_view Name)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Env.Ref(Name).Id(); });
		return Out;
	}
	// The record's own document as a file for a letter, as the client asks for it.
	st_id Paper(const Server::FHeaders& Who, const char* Model, st_id Order, std::string_view Document)
	{
		return On(Who, Model, "print", {{"ids", {Order}}, {"document", IdOf(Document)}, {"keep", true}}).Body.at("id").get<st_id>();
	}
	FJsonDoc Letter(st_id To, const std::vector<st_id>& Files, bool bDocument)
	{
		return {{"body", "Here it is"}, {"partners", {To}}, {"files", Files}, {"document", bDocument}};
	}
	FJsonDoc Send(const Server::FHeaders& Who, const char* Model, st_id Order, const FJsonDoc& What)
	{
		return FJsonDoc::parse(FMailWorld::Call(Who, Model, {Order}, "message_send", {What.dump()}).Body.at("result").get<std::string>());
	}
	bool Undo(const Server::FHeaders& Who, const char* Model, st_id Order, const FJsonDoc& Sent)
	{
		return FMailWorld::Call(Who, Model, {Order}, "message_undo", {Sent.at("id").get<st_id>()}).Status == 200;
	}
	// What a ready-made text says on a record.
	std::string TextOf(const Server::FHeaders& Who, const char* Model, st_id Order, std::string_view Text)
	{
		return FMailWorld::Call(Who, Model, {Order}, "message_text", {IdOf(Text), FJsonDoc::array()}).Body.at("result").get<std::string>();
	}

	void SaleTests()
	{
		Run("send orders: a quotation whose document goes to the customer is sent, and is a draft again when that is taken back", []
		{
			const FOutWorld World;
			const FKeptFiles Files;
			CHECK_EQ(StateOf("sale.order", World.Own), "draft");
			const FJsonDoc Sent = Send(World.AsSal, "sale.order", World.Own, Letter(World.Partner, {Paper(World.AsSal, "sale.order", World.Own, "sale.document_order")}, true));
			CHECK_EQ(Sent.at("emails"), 1);
			CHECK_EQ(StateOf("sale.order", World.Own), "sent");
			CHECK_EQ(FMailWorld::Messages(World.AsSal, World.Own).at(0).at("kind"), "comment"); // the message says it, and no other
			CHECK(Undo(World.AsSal, "sale.order", World.Own, Sent));
			CHECK_EQ(StateOf("sale.order", World.Own), "draft");
			CHECK(!FOutWorld::Send(World.AsSal, World.Own, Letter(World.Partner, {Paper(World.AsSal, "sale.order", World.Own, "sale.document_order")}, true)).contains("error"));
			FOutWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 1U);
			CHECK_EQ(StateOf("sale.order", World.Own), "sent");
		});

		Run("send orders: a letter without the document, or to nobody, sends no quotation", []
		{
			const FOutWorld World;
			const FKeptFiles Files;
			const auto File = [&]
			{ return Paper(World.AsSal, "sale.order", World.Own, "sale.document_order"); };
			Send(World.AsSal, "sale.order", World.Own, Letter(World.Partner, {File()}, false));
			CHECK_EQ(StateOf("sale.order", World.Own), "draft");
			Send(World.AsSal, "sale.order", World.Own, Letter(World.Partner, {}, true));
			CHECK_EQ(StateOf("sale.order", World.Own), "draft");
			Send(World.AsSal, "sale.order", World.Own, {{"body", "For us"}, {"files", {File()}}, {"document", true}});
			CHECK_EQ(StateOf("sale.order", World.Own), "draft");
		});

		Run("send orders: what was sent or confirmed before stays so, also when the letter is taken back", []
		{
			const FOutWorld World;
			const FKeptFiles Files;
			for (const char* const Step : {"action_quotation_sent", "confirm"})
			{
				CHECK_EQ(FMailWorld::Call(World.AsSal, "sale.order", {World.Own}, Step).Status, 200);
				const std::string Before = StateOf("sale.order", World.Own);
				const FJsonDoc Sent = Send(World.AsSal, "sale.order", World.Own, Letter(World.Partner, {Paper(World.AsSal, "sale.order", World.Own, "sale.document_order")}, true));
				CHECK_EQ(StateOf("sale.order", World.Own), Before);
				CHECK(Undo(World.AsSal, "sale.order", World.Own, Sent));
				CHECK_EQ(StateOf("sale.order", World.Own), Before);
			}
			CHECK_EQ(StateOf("sale.order", World.Own), "sale");
		});

		Run("send orders: whoever may only read a quotation writes to its customer, and it stays a draft", []
		{
			const FOutWorld World;
			const FKeptFiles Files;
			LetEverybodyRead("sale.model_sale_order");
			LetEverybodyRead("base.model_res_partner");
			const st_id File = AskAs(World.AsNia, "POST", "/api/files", {{"name", "offer.txt"}, {"size", 2}}).Body.at("id").get<st_id>();
			CHECK_EQ(Server::Handle("POST", "/api/files/" + std::to_string(File) + "/0", "ab", World.AsNia).Status, 200);
			CHECK_EQ(Send(World.AsNia, "sale.order", World.Own, Letter(World.Partner, {File}, true)).at("emails"), 1);
			CHECK_EQ(StateOf("sale.order", World.Own), "draft");
		});

		Run("send orders: the ready-made texts name the order and the customer, and nothing in them is empty", []
		{
			const FOutWorld World;
			const FKeptFiles Files;
			std::string Name;
			AsSystem([&](FEnv& Env)
			{ Name = Env["sale.order"].Browse({World.Own}).Get("name").AsStr(); });
			for (const std::string_view Text : {"sale.email_quotation", "sale.email_order"})
			{
				const std::string Said = TextOf(World.AsSal, "sale.order", World.Own, Text);
				CHECK(Has(Said, "Hello Bob") && Has(Said, Name) && Has(Said, "My Company"));
				CHECK(!Has(Said, "\xE2\x80\xA6") && !Has(Said, "{{"));
			}
		});
	}

	void PurchaseTests()
	{
		Run("send orders: a request for quotation that goes to the vendor is sent, and a draft again when that is taken back", []
		{
			const PurchaseWorld::FPurchaseWorld World;
			const FKeptFiles Files;
			Pretend::FPostOffice Office;
			Office.User = "house";
			Office.Password = "house password";
			FOutWorld::AddServer(Office, {{"smtp_user", "house"}, {"smtp_pass", "house password"}});
			FOutWorld::Write("res.partner", World.Acme, {{"email", "sales@acme.example"}});
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("mail_from", House);
				Env.Commit();
			});
			const st_id Order = World.KeptRequest({{.Product = World.Product, .Quantity = 3, .Price = 2}});
			const auto SendIt = [&]
			{ return Send(World.AsBuyer, "purchase.order", Order, Letter(World.Acme, {Paper(World.AsBuyer, "purchase.order", Order, "purchase.document_purchase_order")}, true)); };
			const FJsonDoc Sent = SendIt();
			CHECK_EQ(StateOf("purchase.order", Order), "sent");
			CHECK(Undo(World.AsBuyer, "purchase.order", Order, Sent));
			CHECK_EQ(StateOf("purchase.order", Order), "draft");
			CHECK_EQ(FMailWorld::Call(World.AsBuyer, "purchase.order", {Order}, "button_confirm").Status, 200);
			CHECK_EQ(StateOf("purchase.order", Order), "purchase");
			const FJsonDoc Placed = SendIt();
			CHECK(Undo(World.AsBuyer, "purchase.order", Order, Placed));
			CHECK_EQ(StateOf("purchase.order", Order), "purchase");
			for (const std::string_view Text : {"purchase.email_request", "purchase.email_order", "purchase.email_reminder"})
			{
				const std::string Said = TextOf(World.AsBuyer, "purchase.order", Order, Text);
				CHECK(Has(Said, "Hello Acme") && !Has(Said, "\xE2\x80\xA6") && !Has(Said, "{{"));
			}
		});
	}

	void ButtonTests()
	{
		Run("send orders: a button that gets a letter ready names its text and document by number, in a form with a chatter", []
		{
			const FOutWorld World;
			AsSystem([](FEnv& Env)
			{
				const auto Save = [&](const char* Name, const char* Model, const std::string& Arch)
				{ return Base::Create(Env["ir.ui.view"], Env.Vals({{"name", Name}, {"model", Model}, {"type", "form"}, {"priority", 90}, {"arch", Env.Hold(Arch)}})); };
				CHECK(!Save("both", "sale.order", R"(<form><header><button type="email" name="1" document="2" string="Send"/></header><field name="name"/><chatter/></form>)").IsEmpty());
				CHECK(!Save("text alone", "sale.order", R"(<form><group><button type="email" name="1" string="Send"/></group><chatter/></form>)").IsEmpty());
				const std::string Numbers = R"(a button of type "email" names a ready-made text and a document by their numbers: write name="%(app.text)d" document="%(app.document)d")";
				CHECK_ERROR("view 'a word': " + Numbers, Env.Atomic([&]
				{ Save("a word", "sale.order", R"(<form><header><button type="email" name="quotation"/></header><chatter/></form>)"); }));
				CHECK_ERROR("view 'no document': " + Numbers, Env.Atomic([&]
				{ Save("no document", "sale.order", R"(<form><header><button type="email" name="1" document="0"/></header><chatter/></form>)"); }));
				const std::string Place = "a button of type \"email\" stands in a form that has a <chatter/>, where the letter is written";
				CHECK_ERROR("view 'no chatter': " + Place, Env.Atomic([&]
				{ Save("no chatter", "sale.order", R"(<form><header><button type="email" name="1"/></header></form>)"); }));
				CHECK_ERROR("view 'in a line': " + Place, Env.Atomic([&]
				{ Save("in a line", "sale.order", R"(<form><field name="line_ids"><list><button type="email" name="1"/></list></field><chatter/></form>)"); }));
			});
		});
	}

	void SendOrderTestsEach()
	{
		SaleTests();
		PurchaseTests();
		ButtonTests();
	}
} // namespace

extern const FArea AppsSendOrderTests;
constinit const FArea AppsSendOrderTests("send orders", {}, SendOrderTestsEach);
