// Studio: arranging a contact's form. Drafts, publishing, history and who may do it; what a change may say; that the
// shipped screen is never written to; the editor's page; and what is left when Studio, or an app arranged with it, goes.
#include "server/PageRules.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "StudioWorld.h"
#include "base/models/ir_model.h"
#include "worlds/EveryWorld.h"
#include "worlds/LoginWorld.h"

#include <pugixml.hpp>
#include <studio/Editor.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	constexpr TMethod<std::string_view(int64_t)> ReadWork{"work_on"};
	constexpr TMethod<std::string_view(int64_t, std::string_view, int64_t, std::string_view)> KeepWork{"keep_draft"};
	constexpr TMethod<bool(int64_t, std::string_view)> DropWork{"drop_draft"};
	constexpr TMethod<int64_t(int64_t, std::string_view, int64_t)> PublishWork{"publish"};
	constexpr TMethod<std::string_view(int64_t, int64_t)> ReadVersion{"content_of"};
	constexpr TMethod<std::string_view(int64_t, std::string_view)> TryLook{"look"};
	constexpr TMethod<std::string_view(int64_t, std::string_view)> FitToScreen{"fitting"};
	constexpr TMethod<std::string_view()> ListRoles{"roles"};

	void DraftTests()
	{
		Run("studio: a draft is its author's own, and nobody else's screen shows it", []
		{
			const FStudioWorld World;
			const std::string Shipped = FStudioWorld::ScreenOf(World.Seller);
			const FJsonDoc Mine = PhoneFirst();
			const FJsonDoc Hers = EmailCalled("Write to");
			FJsonDoc Work = World.WorkOf(World.Admin);
			CHECK(Work["published"] == 0 && Work["content"] == FJsonDoc::array() && Work["draft"].is_null() && Work["history"] == FJsonDoc::array());
			CHECK_EQ(World.Keep(World.Admin, Mine.dump()).Error(), std::string());
			CHECK(World.WorkOf(World.Ada)["draft"].is_null());
			CHECK_EQ(World.Keep(World.Ada, Hers.dump()).Error(), std::string());
			CHECK_EQ(World.WorkOf(World.Admin)["draft"]["content"], Mine);
			CHECK_EQ(World.WorkOf(World.Ada)["draft"]["content"], Hers);
			CHECK_EQ(World.VersionCount(), 2);
			for (const Server::FHeaders& Who : {World.Admin, World.Ada})
			{ // a draft is neither published nor a part of the history
				Work = World.WorkOf(Who);
				CHECK(Work["published"] == 0 && Work["content"] == FJsonDoc::array() && Work["history"] == FJsonDoc::array());
			}
			CHECK_EQ(World.ScreenOf(World.Seller), Shipped);
			CHECK_EQ(World.LayerCount(), 0);

			// Kept again, it is the same draft with other changes; dropped, only one's own goes.
			CHECK_EQ(World.Keep(World.Admin, "[]", 7).Error(), std::string());
			CHECK_EQ(World.VersionCount(), 2);
			Work = World.WorkOf(World.Admin)["draft"];
			CHECK(Work["based_on"] == 7 && Work["content"] == FJsonDoc::array());
			const FJsonDoc Older = World.WorkOf(World.Admin)["draft"]["mark"];
			CHECK_EQ(World.Keep(World.Admin, "[]", 7).Error(), std::string());
			CHECK_EQ(World.Ask(World.Admin, "drop_draft", FJsonDoc::array({World.Form, Older})).Body.at("result"), false); // of a window that knows an older one
			CHECK_EQ(World.WorkOf(World.Admin)["draft"]["content"], FJsonDoc::array());
			CHECK_EQ(World.Drop(World.Admin), true);
			CHECK(World.WorkOf(World.Admin)["draft"].is_null());
			CHECK_EQ(World.WorkOf(World.Ada)["draft"]["content"], Hers);
			CHECK_EQ(World.Drop(World.Admin), true); // none there is no fault
			const FRemote Nothing = World.PublishDraft(World.Admin, 0);
			CHECK(Nothing.Status == 422 && Has(Nothing.Error(), "no draft"));
			CHECK_EQ(World.WorkOf(World.Ada)["draft"]["content"], Hers);
		});

		Run("studio: a draft is of one screen", []
		{
			const FStudioWorld World;
			const FJsonDoc Customer = FJsonDoc::array({SetAttribute(FieldAt("partner_id"), "string", "Buyer")});
			CHECK_EQ(World.Keep(World.Admin, Customer.dump(), 0, World.OrderForm).Error(), std::string());
			CHECK(World.WorkOf(World.Admin)["draft"].is_null());
			CHECK_EQ(World.PublishDraft(World.Admin, 0).Status, 422);
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			CHECK_EQ(World.WorkOf(World.Admin, World.OrderForm)["draft"]["content"], Customer);
			CHECK_EQ(World.PublishDraft(World.Admin, 0, "", World.OrderForm).Body.at("result"), 1); // each screen counts its own versions
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller, "sale.order")).AttributeOf("partner_id", "string"), "Buyer");
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).PlaceOf("phone"), "contact/-");
			CHECK_EQ(World.LayerCount(), 2);
		});

		Run("studio: looking at a draft shows the screen as it would be, and leaves nothing behind", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Ada, PhoneFirst(), 0), 1);
			const std::map<std::string, std::string> Before = Everything::WholeDatabase();
			const FReadScreen Tried(World.Look(FJsonDoc::array({SetAttribute(FieldAt("email"), "string", "Write to"), KeepTo(FieldAt("vat"), {"base.group_system"})})));
			CHECK_EQ(Tried.AttributeOf("email", "string"), "Write to");
			CHECK_EQ(Tried.PlaceOf("phone"), "contact/email"); // in place of what is published, not on top of it
			CHECK(Tried.Shows("vat"));                         // for every role together
			CHECK_EQ(FReadScreen(World.Look(FJsonDoc::array())).PlaceOf("phone"), "contact/email");
			CHECK_EQ(World.LookAt(R"([{"do": "nothing"}])").Status, 422);
			CHECK_EQ(World.LookAt(FJsonDoc::array({SetAttribute(FieldAt("nowhere"), "string", "x")}).dump()).Status, 422);
			CHECK_EQ(Everything::Differences(Before, Everything::WholeDatabase()), std::string());
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).PlaceOf("phone"), "contact/-");
		});
	}

	void PublishTests()
	{
		Run("studio: what is published is on everybody's screen, and a field kept to a role is on its holders' alone", []
		{
			const FStudioWorld World;
			const std::map<std::string, std::string> Views = FStudioWorld::ShippedViews();
			const std::string List = FStudioWorld::ScreenOf(World.Seller, "res.partner", "list");
			const FReadScreen Before(FStudioWorld::ScreenOf(World.Seller));
			CHECK(Before.PlaceOf("phone") == "contact/email" && Before.Shows("vat") && Before.AttributeOf("email", "string").empty());
			const FJsonDoc Changes = FJsonDoc::array({MoveTo(FieldAt("phone"), "before", FieldAt("email")), SetAttribute(FieldAt("email"), "string", "Write to"), KeepTo(FieldAt("vat"), {"base.group_system"})});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0), 1);
			const std::string Sold = FStudioWorld::ScreenOf(World.Seller);
			const FReadScreen Sellers(Sold);
			const FReadScreen Admins(FStudioWorld::ScreenOf(World.Admin));
			const FReadScreen Adas(FStudioWorld::ScreenOf(World.Ada));
			for (const FReadScreen& Screen : {std::cref(Sellers), std::cref(Admins), std::cref(Adas)})
			{
				CHECK_EQ(Screen.PlaceOf("phone"), "contact/-");
				CHECK_EQ(Screen.PlaceOf("email"), "contact/phone");
				CHECK_EQ(Screen.AttributeOf("email", "string"), "Write to");
			}
			CHECK(!Sellers.Shows("vat") && Admins.PlaceOf("vat") == "contact/email" && Adas.Shows("vat"));
			CHECK(!Has(Sold, "\"vat\"") && !Has(Sold, "group_system")); // nothing says that it was there
			CHECK_EQ(Sellers.FieldCount(), Before.FieldCount() - 1);
			CHECK_EQ(World.LayerCount(), 1);
			CHECK_EQ(Everything::Differences(Views, World.ShippedViews()), std::string()); // no shipped view was written to
			CHECK_EQ(World.ScreenOf(World.Seller, "res.partner", "list"), List);
			FJsonDoc Work = World.WorkOf(World.Ada);
			CHECK(Work["published"] == 1 && Work["content"] == Changes && Work["draft"].is_null());
			CHECK(World.WorkOf(World.Admin)["draft"].is_null()); // the draft became the version
		});

		Run("studio: a field is kept to any of the roles named, and to none again when that is taken back", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(FieldAt("vat"), {"base.group_system", "sale.group_sale_salesman"})}), 0), 1);
			CHECK(FReadScreen(World.ScreenOf(World.Seller)).Shows("vat") && FReadScreen(World.ScreenOf(World.Ada)).Shows("vat"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 1), 2);
			CHECK(FReadScreen(World.ScreenOf(World.Seller)).Shows("vat"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(ElementAt("group", "contact"), {"base.group_system"})}), 2), 3);
			const FReadScreen Sellers(FStudioWorld::ScreenOf(World.Seller)); // a group takes along what is in it
			CHECK(!Sellers.Shows("email") && !Sellers.Shows("vat") && Sellers.Shows("kind") && FReadScreen(World.ScreenOf(World.Ada)).Shows("email"));
		});

		Run("studio: what the app keeps to a role stays hidden from the others, whatever roles it is given and wherever it is moved", []
		{
			const FStudioWorld World;
			FStudioWorld::AddView(World.Form, R"(<xpath expr="//field[@name='lang']" position="after"><separator name="ours" string="Ours" groups="base.group_system"/><group name="secret" groups="base.group_system"><separator name="inner" string="Inner"/></group></xpath>)");
			const FJsonDoc Ours = ElementAt("separator", "ours");
			const FJsonDoc Inner = ElementAt("separator", "inner");
			const auto Shows = [](const Server::FHeaders& Who, const char* Name)
			{ return !FReadScreen(FStudioWorld::ScreenOf(Who)).Element(Name, "separator").empty(); };
			CHECK(Shows(World.Ada, "ours") && Shows(World.Ada, "inner") && !Shows(World.Seller, "ours") && !Shows(World.Seller, "inner"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(Ours, {"sale.group_sale_salesman", "base.group_system"}), MoveTo(Inner, "before", FieldAt("email"))}), 0), 1);
			CHECK(Shows(World.Ada, "ours") && Shows(World.Ada, "inner"));
			CHECK(!Shows(World.Seller, "ours") && !Shows(World.Seller, "inner"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(Ours, {"sale.group_sale_salesman"})}), 1), 2);
			CHECK(!Shows(World.Ada, "ours") && !Shows(World.Seller, "ours")); // each of the two lists is asked
		});

		Run("studio: a layer that was none yet is one once its screen is published again, or changed by an app", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			const auto IsLayer = [&]
			{
				bool bOut = false;
				AsSystem([&](FEnv& Env)
				{ bOut = Env["ir.ui.view"].Browse({FStudioWorld::OnlyLayer().Id}).Get("layer").AsBool(); });
				return bOut;
			};
			PutRaw("ir_ui_view", FStudioWorld::OnlyLayer().Id, "layer", false);
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 1), 2);
			CHECK(IsLayer());
			PutRaw("ir_ui_view", FStudioWorld::OnlyLayer().Id, "layer", false);
			FStudioWorld::AddView(World.Form, CallingIt("//field[@name='lang']", "Tongue"));
			CHECK(IsLayer());
		});

		Run("studio: what is published takes the place of what was, and an empty list puts the screen back as shipped", []
		{
			const FStudioWorld World;
			const std::string Shipped = FStudioWorld::ScreenOf(World.Seller);
			const std::string ShippedToAdmin = FStudioWorld::ScreenOf(World.Admin);
			const std::map<std::string, std::string> Views = FStudioWorld::ShippedViews();
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 1), 2);
			const FReadScreen Second(FStudioWorld::ScreenOf(World.Seller));
			CHECK(Second.PlaceOf("phone") == "contact/email" && Second.AttributeOf("email", "string") == "Write to");
			CHECK_EQ(World.LayerCount(), 1);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 2), 3);
			CHECK_EQ(World.ScreenOf(World.Seller), Shipped);
			CHECK_EQ(World.ScreenOf(World.Admin), ShippedToAdmin);
			CHECK_EQ(World.LayerCount(), 0);
			CHECK_EQ(Everything::Differences(Views, World.ShippedViews()), std::string());
			FJsonDoc Work = World.WorkOf(World.Admin);
			CHECK(Work["published"] == 3 && Work["content"] == FJsonDoc::array() && Work["history"].size() == 3);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 3), 4); // with nothing there to take off
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 4), 5);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).PlaceOf("phone"), "contact/-");
		});

		Run("studio: a label is shown as it was typed, whatever it is made of", []
		{
			const FStudioWorld World;
			const std::string Typed = R"x(Say "hi" & <b>'bye'</b> &amp; ]]> </attribute> $0)x";
			FJsonDoc Changes = FJsonDoc::array();
			for (const char* Attribute : {"string", "help", "placeholder"})
			{
				Changes.push_back(SetAttribute(FieldAt("email"), Attribute, Typed));
			}
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, Typed), 1);
			const FReadScreen Sellers(FStudioWorld::ScreenOf(World.Seller));
			for (const char* Attribute : {"string", "help", "placeholder"})
			{
				CHECK_EQ(Sellers.AttributeOf("email", Attribute), Typed);
			}
			CHECK_EQ(Sellers.CountOf("b"), 0U);
			CHECK_EQ(FReadScreen(World.Look(Changes)).AttributeOf("email", "string"), Typed);
			CHECK_EQ(FReadScreen(World.Look(EmailCalled("Write\tto"))).AttributeOf("email", "string"), "Write\tto");
			FJsonDoc Work = World.WorkOf(World.Admin);
			CHECK(Work["content"] == Changes && Work["history"][0]["note"] == Typed);
		});
	}

	void HistoryTests()
	{
		Run("studio: a draft is read by the one who made it alone, also as a record", []
		{
			const FStudioWorld World;
			const auto Seen = [&](const Server::FHeaders& Who)
			{ return On(Who, "studio.screen", "search", {{"fields", {"state"}}}).Body.at("records").size(); };
			CHECK_EQ(World.Keep(World.Admin, PhoneFirst().dump()).Error(), std::string());
			CHECK(Seen(World.Admin) == 1U && Seen(World.Ada) == 0U);
			CHECK_EQ(World.PublishDraft(World.Admin, 0).Status, 200);
			CHECK_EQ(Seen(World.Ada), 1U);
		});

		Run("studio: what a version holds is told by Studio's methods alone, which ask more than who may read the row", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			const FJsonDoc Ids = On(World.Admin, "studio.screen", "search").Body.at("ids");
			const std::string Fields = On(World.Admin, "studio.screen", "fields_get").Body.at("fields").dump();
			CHECK(Has(Fields, "\"published_on\""));
			for (const char* const Field : {"content", "things", "stands_now"})
			{
				CHECK(!Has(Fields, "\"" + std::string(Field) + "\""));
				CHECK(On(World.Admin, "studio.screen", "read", {{"ids", Ids}, {"fields", {Field}}}).Status != 200);
				CHECK(On(World.Admin, "studio.screen", "search", {{"fields", {Field}}}).Status != 200);
			}
			CHECK_EQ(World.WorkOf(World.Admin)["content"], PhoneFirst());
		});

		Run("studio: of two who publish at the same moment, one waits for the other and is then told", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Keep(World.Admin, PhoneFirst().dump()).Error(), std::string());
			CHECK_EQ(World.Keep(World.Ada, EmailCalled("Write to").dump()).Error(), std::string());
			const std::string Told = AnswerBehind(Administrator(), UserCalled("ada"), [&](const FEnv& Mine)
			{ CHECK_EQ(PublishWork(Mine["studio.screen"], World.Form, "", 0), 1); }, [&](const FEnv& Theirs)
			{ return std::to_string(PublishWork(Theirs["studio.screen"], World.Form, "", 0)); });
			CHECK(Has(Told, "newer version"));
			CHECK_EQ(World.LayerCount(), 1);
		});

		Run("studio: of two windows of one person, the second to keep or drop the draft waits for the first and changes nothing", []
		{
			const FStudioWorld World;
			const st_id Ada = UserCalled("ada");
			const std::string First = PhoneFirst().dump();
			const std::string Second = EmailCalled("Write to").dump();
			const std::string Third = EmailCalled("Mail").dump();
			const std::string None = World.MarkOf(World.Ada).get<std::string>();
			const std::string Kept = AnswerBehind(Ada, Ada, [&](const FEnv& Mine)
			{ CHECK(!KeepWork(Mine["studio.screen"], World.Form, First, 0, None).empty()); }, [&](const FEnv& Theirs)
			{ return std::string(KeepWork(Theirs["studio.screen"], World.Form, Second, 0, None)); });
			CHECK_EQ(Kept, std::string()); // told that the draft is another one by now
			CHECK_EQ(World.VersionCount(), 1);
			CHECK_EQ(World.WorkOf(World.Ada)["draft"]["content"], PhoneFirst());
			const std::string Mark = World.MarkOf(World.Ada).get<std::string>();
			const std::string Dropped = AnswerBehind(Ada, Ada, [&](const FEnv& Mine)
			{ CHECK(!KeepWork(Mine["studio.screen"], World.Form, Third, 0, Mark).empty()); }, [&](const FEnv& Theirs)
			{ return std::string(DropWork(Theirs["studio.screen"], World.Form, Mark) ? "dropped" : "another one by now"); });
			CHECK_EQ(Dropped, std::string("another one by now"));
			CHECK_EQ(World.WorkOf(World.Ada)["draft"]["content"], EmailCalled("Mail"));
		});

		Run("studio: a note has a thousand bytes at the most", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Keep(World.Admin, PhoneFirst().dump()).Error(), std::string());
			CHECK_EQ(World.PublishDraft(World.Admin, 0, std::string(1001, 'x')).Error(), "The note is too long.");
			CHECK_EQ(World.PublishDraft(World.Admin, 0, std::string(1000, 'x')).Error(), "");
		});

		Run("studio: an administrator who may not change views cannot do it by arranging a screen either", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Keep(World.Ada, PhoneFirst().dump()).Error(), std::string());
			ForbidViews("ada");
			CHECK_EQ(World.Keep(World.Ada, "[]").Status, 403);
			CHECK_EQ(World.PublishDraft(World.Ada, 0).Status, 403);
			CHECK_EQ(World.LayerCount(), 0);
		});

		Run("studio: of two who publish, the second is refused and keeps the draft", []
		{
			const FStudioWorld World;
			const FJsonDoc Hers = EmailCalled("Write to");
			CHECK_EQ(World.Keep(World.Ada, Hers.dump(), 0).Error(), std::string());
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			const FRemote Late = World.PublishDraft(World.Ada, 0);
			CHECK_EQ(Late.Status, 422);
			CHECK(Has(Late.Error(), World.AdminName) && Has(Late.Error(), "newer version"));
			FJsonDoc Work = World.WorkOf(World.Ada);
			CHECK(Work["published"] == 1 && Work["content"] == PhoneFirst() && Work["draft"]["based_on"] == 0 && Work["draft"]["content"] == Hers);
			const FReadScreen Sellers(FStudioWorld::ScreenOf(World.Seller));
			CHECK(Sellers.PlaceOf("phone") == "contact/-" && Sellers.AttributeOf("email", "string").empty());
			CHECK_EQ(World.PublishDraft(World.Ada, 2).Status, 422); // nor is one that was never there what she saw
			CHECK_EQ(World.PublishDraft(World.Ada, 1).Body.at("result"), 2);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).AttributeOf("email", "string"), "Write to");
		});

		Run("studio: the history says who published what and when, the newest first", []
		{
			const FStudioWorld World;
			const std::string From = Now().ToString();
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0, "The phone comes first"), 1);
			CHECK_EQ(World.Publish(World.Ada, EmailCalled("Write to"), 1), 2);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 2, "As it was"), 3);
			CHECK_EQ(World.Keep(World.Ada, "[]", 3).Error(), std::string());
			const std::string Until = Now().AddSeconds(1).ToString();
			const FJsonDoc History = World.WorkOf(World.Ada)["history"];
			CHECK_EQ(History.size(), 3U);
			std::string Told;
			for (const FJsonDoc& Version : History)
			{
				Told += std::to_string(Version["number"].get<int>()) + " " + Version["author"].get<std::string>() + ": " + Version["note"].get<std::string>() + "\n";
				const std::string When = Version["on"].get<std::string>();
				CHECK(From <= When && When <= Until);
			}
			CHECK_EQ(Told, "3 " + World.AdminName + ": As it was\n2 Ada: \n1 " + World.AdminName + ": The phone comes first\n");
		});

		Run("studio: an old version is put back by keeping what it held and publishing that", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			const std::string First = FStudioWorld::ScreenOf(World.Seller);
			CHECK_EQ(World.Publish(World.Ada, EmailCalled("Write to"), 1), 2);
			CHECK(World.ScreenOf(World.Seller) != First);
			const auto Held = [&](int Number)
			{ return FStudioWorld::Ask(World.Ada, "content_of", FJsonDoc::array({World.Form, Number})); };
			const FRemote Old = Held(1);
			CHECK_EQ(Old.Error(), std::string());
			const std::string Content = Old.Status == 200 ? Old.Body["result"].get<std::string>() : std::string("[]");
			CHECK_EQ(FJsonDoc::parse(Content), PhoneFirst());
			CHECK_EQ(World.Keep(World.Ada, Content, 2).Error(), std::string());
			for (const int Missing : {0, 3, -1}) // a draft, which has the number 0, is no version
			{
				CHECK_EQ(Held(Missing).Status, 404);
			}
			CHECK_EQ(World.PublishDraft(World.Ada, 2, "Back").Body.at("result"), 3);
			CHECK_EQ(World.ScreenOf(World.Seller), First);
			CHECK_EQ(FJsonDoc::parse(Held(2).Body.at("result").get<std::string>()), EmailCalled("Write to"));
			CHECK_EQ(FJsonDoc::parse(Held(3).Body.at("result").get<std::string>()), PhoneFirst());
			CHECK_EQ(World.Ask(World.Ada, "content_of", FJsonDoc::array({World.OrderForm, 1})).Status, 404); // another screen's
		});
	}

	void ChangeTests()
	{
		Run("studio: an element is moved before, after and inside another, into another group too", []
		{
			const FStudioWorld World;
			const size_t Fields = FReadScreen(World.Look(FJsonDoc::array())).FieldCount();
			struct FMove
			{
				const char* What;
				const char* Where;
				FJsonDoc Target;
				const char* Expected;
			};
			const std::vector<FMove> Moves{
				{.What = "phone", .Where = "before", .Target = FieldAt("email"), .Expected = "contact/-"},
				{.What = "email", .Where = "after", .Target = FieldAt("lang"), .Expected = "contact/lang"},
				{.What = "phone", .Where = "after", .Target = FieldAt("email"), .Expected = "contact/email"}, // where it is already
				{.What = "lang", .Where = "before", .Target = FieldAt("name"), .Expected = "main/-"},
				{.What = "kind", .Where = "after", .Target = FieldAt("email"), .Expected = "contact/email"},
				{.What = "lang", .Where = "inside", .Target = ElementAt("group", "main"), .Expected = "main/country_id"},
				{.What = "city", .Where = "inside", .Target = ElementAt("page", "orders"), .Expected = "orders/order_ids"},
				{.What = "phone", .Where = "inside", .Target = ElementAt("sheet"), .Expected = "sheet/notebook"},
			};
			for (const FMove& Move : Moves)
			{
				const FReadScreen Screen(World.Look(FJsonDoc::array({MoveTo(FieldAt(Move.What), Move.Where, Move.Target)})));
				const std::string Said = std::string(Move.What) + " " + Move.Where + ": ";
				CHECK_EQ(Said + Screen.PlaceOf(Move.What), Said + Move.Expected);
				CHECK_EQ(Screen.FieldCount(), Fields);
			}
			const FReadScreen Turned(World.Look(FJsonDoc::array({MoveTo(ElementAt("group", "contact"), "before", ElementAt("group", "main"))})));
			CHECK_EQ(Turned.PlaceOf("contact", "group"), "group/-");
			CHECK_EQ(Turned.PlaceOf("main", "group"), "group/contact");
			CHECK_EQ(Turned.PlaceOf("phone"), "contact/email"); // with what is in it
		});

		Run("studio: each change is made to the screen as those before it left it", []
		{
			const FStudioWorld World;
			const FReadScreen Twice(World.Look(FJsonDoc::array({MoveTo(FieldAt("phone"), "before", FieldAt("email")), MoveTo(FieldAt("phone"), "after", FieldAt("lang"))})));
			CHECK(Twice.PlaceOf("email") == "contact/-" && Twice.PlaceOf("phone") == "contact/lang" && Twice.PlaceOf("tag_ids") == "contact/phone");
			const FReadScreen Renamed(World.Look(FJsonDoc::array({SetAttribute(FieldAt("email"), "string", "One"), SetAttribute(FieldAt("email"), "string", "Two")})));
			CHECK_EQ(Renamed.AttributeOf("email", "string"), "Two");
			// The third group is the one of the ways to reach somebody; once it is moved, it is the second.
			const FReadScreen Counted(World.Look(FJsonDoc::array({MoveTo(ElementAt("group", "", 3), "before", ElementAt("group", "", 2)), SetAttribute(ElementAt("group", "", 2), "string", "Reach")})));
			CHECK_EQ(Counted.AttributeOf("contact", "string", "group"), "Reach");
			CHECK_EQ(Counted.AttributeOf("main", "string", "group"), "");
		});

		Run("studio: an attribute is set, and taken away by an empty value", []
		{
			const FStudioWorld World;
			CHECK_EQ(FReadScreen(World.Look(FJsonDoc::array())).AttributeOf("name", "required"), "type == 'contact'");
			const FReadScreen Screen(World.Look(FJsonDoc::array({SetAttribute(FieldAt("name"), "required", ""),
			                                                     SetAttribute(FieldAt("name"), "placeholder", ""),
			                                                     SetAttribute(FieldAt("name"), "readonly", "0"),
			                                                     SetAttribute(FieldAt("kind"), "invisible", "1"),
			                                                     SetAttribute(FieldAt("lang"), "help", "")}))); // it had none
			CHECK(Screen.Element("name").attribute("required").empty() && Screen.Element("name").attribute("placeholder").empty());
			CHECK_EQ(Screen.AttributeOf("name", "readonly"), "0");
			CHECK_EQ(Screen.AttributeOf("kind", "invisible"), "1");
			CHECK(Screen.Element("lang").attribute("help").empty());
		});

		Run("studio: a change whose place is not on the screen is refused, and the screen stays as it is", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			const std::string Before = FStudioWorld::ScreenOf(World.Seller);
			// Not there at all; one more of what there is; a kind of element the form has none of.
			for (const FJsonDoc& Place : {FieldAt("nowhere"), ElementAt("field", "name", 9), ElementAt("notebook", "", 2), ElementAt("header")})
			{
				for (const FJsonDoc& Change : {SetAttribute(Place, "string", "x"), MoveTo(Place, "before", FieldAt("email")), MoveTo(FieldAt("email"), "before", Place)})
				{
					const std::string Content = FJsonDoc::array({EmailCalled("Half done")[0], Change}).dump();
					CHECK_EQ(Content + " " + std::to_string(World.LookAt(Content).Status), Content + " 422");
					World.Keep(World.Admin, Content, 1); // refused here or when it is published
					CHECK_EQ(World.PublishDraft(World.Admin, 1).Status, 422);
					CHECK_EQ(World.ScreenOf(World.Seller), Before);
				}
			}
			CHECK_EQ(World.WorkOf(World.Admin)["published"], 1);
			CHECK_EQ(World.LayerCount(), 1);
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 1), 2);
		});

		Run("studio: a move never loses what it moves", []
		{
			const FStudioWorld World;
			// Beside the form is nowhere, in a field nothing is drawn, and nothing goes into itself: refused, or without effect.
			for (const FJsonDoc& Change : {MoveTo(FieldAt("phone"), "after", ElementAt("form")), MoveTo(FieldAt("phone"), "before", ElementAt("form")),
			                               MoveTo(FieldAt("phone"), "inside", FieldAt("email")), MoveTo(ElementAt("group", "contact"), "inside", ElementAt("group", "contact"))})
			{
				const FRemote Got = World.LookAt(FJsonDoc::array({Change}).dump());
				const bool bShown = Got.Status == 200 && FReadScreen(Got.Body["result"].get<std::string>()).Shows("phone");
				CHECK_EQ(Change.dump() + (Got.Status == 422 || bShown ? "" : " loses it"), Change.dump());
			}
		});

		Run("studio: a whole form cannot be kept to a role as if it were", []
		{
			const FStudioWorld World;
			// Who may open a form is said by the roles of its model. Taken without effect, it would seem to be kept from others.
			const std::string Content = FJsonDoc::array({KeepTo(ElementAt("form"), {"base.group_system"})}).dump();
			const bool bRefused = World.Keep(World.Admin, Content).Status == 422 || World.PublishDraft(World.Admin, 0).Status == 422;
			CHECK(bRefused || !FReadScreen(World.ScreenOf(World.Seller)).Shows("email"));
		});
	}

	// The changes nobody can make, by what is wrong with them.
	void AddingTests()
	{
		Run("studio: fields, headings, groups and tabs are added to a form, and things put into them", []
		{
			const FStudioWorld World;
			const FReadScreen Shipped(World.Look(FJsonDoc::array()));
			CHECK(!Shipped.Shows("active") && Shipped.Element("studio_more", "page").empty());
			const FJsonDoc Changes = FJsonDoc::array({AddTo("notebook", "studio_book", "inside", ElementAt("sheet")),
			                                          AddTo("page", "studio_more", "inside", ElementAt("notebook", "studio_book")),
			                                          SetAttribute(ElementAt("page", "studio_more"), "string", "More"),
			                                          AddTo("group", "studio_group", "inside", ElementAt("page", "studio_more")),
			                                          AddTo("field", "active", "inside", ElementAt("group", "studio_group")),
			                                          MoveTo(FieldAt("vat"), "after", FieldAt("active")),
			                                          AddTo("separator", "studio_heading", "before", FieldAt("email")),
			                                          KeepTo(FieldAt("active"), {"base.group_system"})});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0), 1);
			const FReadScreen Mine(FStudioWorld::ScreenOf(World.Admin));
			const FReadScreen Theirs(FStudioWorld::ScreenOf(World.Seller));
			CHECK_EQ(Mine.PlaceOf("active"), "studio_group/-");
			CHECK_EQ(Mine.PlaceOf("vat"), "studio_group/active");
			CHECK_EQ(Mine.PlaceOf("studio_group", "group"), "studio_more/-");
			CHECK_EQ(Mine.AttributeOf("studio_more", "string", "page"), "More");
			CHECK_EQ(Mine.PlaceOf("email"), "contact/studio_heading");
			CHECK(!Theirs.Shows("active") && Theirs.Shows("vat"));
		});

		Run("studio: a list is arranged as a form is: columns moved, added, called otherwise, totalled and kept to a role", []
		{
			const FStudioWorld World;
			const st_id List = FStudioWorld::ViewCalled("sale.view_order_list");
			const FReadScreen Shipped(FStudioWorld::ScreenOf(World.Seller, "sale.order", "list"));
			CHECK(Shipped.Shows("partner_id") && !Shipped.Shows("validity_date"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({MoveTo(FieldAt("total_amount"), "before", FieldAt("partner_id")), AddTo("field", "validity_date", "inside", ElementAt("list")), SetAttribute(FieldAt("total_amount"), "sum", "Worth"), KeepTo(FieldAt("state"), {"base.group_system"})}), 0, "", List), 1);
			const FReadScreen Theirs(FStudioWorld::ScreenOf(World.Seller, "sale.order", "list"));
			CHECK_EQ(Theirs.PlaceOf("partner_id"), "list/total_amount");
			CHECK_EQ(Theirs.PlaceOf("validity_date"), "list/delivery_status");
			CHECK_EQ(Theirs.AttributeOf("total_amount", "sum"), "Worth");
			CHECK(!Theirs.Shows("state") && FReadScreen(World.ScreenOf(World.Admin, "sale.order", "list")).Shows("state"));
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({MoveTo(ElementAt("list"), "after", FieldAt("state"))}).dump(), 1, List).Status, 422);
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({KeepTo(ElementAt("list"), {"base.group_system"})}).dump(), 1, List).Status, 422);
		});

		Run("studio: a chart and a pivot table are drawn from other fields, by other parts of the calendar", []
		{
			const FStudioWorld World;
			const st_id Chart = FStudioWorld::ViewCalled("sale.view_sale_order_graph");
			const st_id Table = FStudioWorld::ViewCalled("sale.view_sale_order_pivot");
			const FJsonDoc Root = ElementAt("graph");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(Root, "type", "line"), SetAttribute(Root, "order", "desc"), SetAttribute(Root, "stacked", "0"), Without("partner_id"), Without("state"), AddTo("field", "date_order", "inside", Root), SetAttribute(FieldAt("date_order"), "interval", "week")}), 0, "", Chart), 1);
			const FReadScreen Line(FStudioWorld::ScreenOf(World.Seller, "sale.order", "graph"));
			CHECK_EQ(Line.Drawn("type") + " " + Line.Drawn("order") + " " + Line.Drawn("stacked"), "line desc 0");
			CHECK(!Line.Shows("partner_id") && !Line.Shows("state") && Line.Shows("total_in_company"));
			CHECK_EQ(Line.PlaceOf("date_order") + " " + Line.AttributeOf("date_order", "interval"), "graph/total_in_company week");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(FieldAt("state"), "type", "row")}), 0, "", Table), 1);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller, "sale.order", "pivot")).AttributeOf("state", "type"), "row");
			// An empty value takes the attribute away.
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(Root, "type", "line"), SetAttribute(Root, "order", "desc"), SetAttribute(Root, "type", "")}), 1, "", Chart), 2);
			const FReadScreen Plain(FStudioWorld::ScreenOf(World.Seller, "sale.order", "graph"));
			CHECK_EQ(Plain.Drawn("type") + " " + Plain.Drawn("order"), " desc");
			// What cannot be added up is refused by the engine, before anybody sees it.
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({SetAttribute(FieldAt("state"), "type", "measure")}).dump(), 1, Table).Error(), std::string());
			CHECK_EQ(World.PublishDraft(World.Admin, 1, "", Table).Status, 422);
		});

		Run("studio: a calendar begins with another field, and never with none", []
		{
			const FStudioWorld World;
			st_id Calendar = 0;
			AsSystem([&](FEnv& Env)
			{
				Calendar = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "orders in a calendar"}, {"model", "sale.order"}, {"type", "calendar"}, {"arch_db", R"(<calendar date_start="create_date"><field name="partner_id"/></calendar>)"}})).Id();
				Env.Commit();
			});
			const FJsonDoc Root = ElementAt("calendar");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(Root, "date_start", "date_order"), SetAttribute(Root, "color", "partner_id"), SetAttribute(Root, "mode", "week")}), 0, "", Calendar), 1);
			const FReadScreen Read(FStudioWorld::ScreenOf(World.Seller, "sale.order", "calendar"));
			CHECK_EQ(Read.Drawn("date_start") + " " + Read.Drawn("color") + " " + Read.Drawn("mode"), "date_order partner_id week");
			for (const char* Field : {"", "partner_id", "nothing"})
			{
				CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({SetAttribute(Root, "date_start", Field)}).dump(), 1, Calendar).Error(), std::string());
				CHECK_EQ(std::string(Field) + " " + std::to_string(World.PublishDraft(World.Admin, 1, "", Calendar).Status), std::string(Field) + " 422");
			}
		});

		Run("studio: a search gets filters with rules and groupings, and loses what is not wanted", []
		{
			const FStudioWorld World;
			const st_id Search = FStudioWorld::ViewCalled("sale.view_order_search");
			const FJsonDoc Rules = FJsonDoc::parse(R"(["&", "&", ["name", "=ilike", "S%"], "|", ["name", "ilike", "O'Neil \\ \"Sons\""], ["total_amount", ">=", 12.5], "!", ["partner_id", "any", [["email", "!=", false], ["id", "in", [1, 2]], ["kind", "not in", ["company"]]]], ["partner_id", "not any", [["email", "=", "x"]]]])");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewFilter("studio_rules", Rules), SetAttribute(ElementAt("filter", "studio_rules"), "string", "Ours"), NewFilter("studio_month", "date_order:month"), FJsonDoc{{"do", "remove"}, {"what", ElementAt("filter", "draft")}}, Without("partner_id")}), 0, "", Search), 1);
			const FReadScreen Read(FStudioWorld::ScreenOf(World.Seller, "sale.order", "search"));
			CHECK_EQ(FJsonDoc::parse(Read.AttributeOf("studio_rules", "domain-json", "filter")).dump(), Rules.dump());
			CHECK_EQ(Read.AttributeOf("studio_rules", "string", "filter"), "Ours");
			CHECK_EQ(Read.AttributeOf("studio_month", "context-json", "filter"), R"({"group_by":"date_order:month"})");
			CHECK(Read.Element("draft", "filter").empty() && !Read.Element("confirmed", "filter").empty());
			CHECK(!Read.Shows("partner_id") && Read.Shows("name"));
			CHECK_EQ(On(World.Seller, "sale.order", "search", FJsonDoc{{"domain", Rules}}).Error(), std::string());
		});

		Run("studio: a filter that asks for what the records do not have is refused before anybody can press it", []
		{
			const FStudioWorld World;
			const st_id Search = FStudioWorld::ViewCalled("sale.view_order_search");
			for (const FJsonDoc& Rules : {FJsonDoc::parse(R"([["nothing", "=", 1]])"), FJsonDoc::parse(R"([["name", "=", "x"], ["partner_id", "any", [["nothing", "=", 1]]]])"), FJsonDoc("nothing"), FJsonDoc("nothing:month")})
			{
				CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({NewFilter("studio_x", Rules)}).dump(), 0, Search).Status, 422);
			}
			CHECK_EQ(World.VersionCount(), 0);
		});

		Run("studio: a filter has two hundred rules at the most, and a rule two hundred values", []
		{
			const FStudioWorld World;
			const auto Said = [&](const FJsonDoc& Rules)
			{ return World.Keep(World.Admin, FJsonDoc::array({NewFilter("studio_x", Rules)}).dump()).Error(); };
			const std::string Refusal = "These rules cannot be read.";
			FJsonDoc Values(size_t{200}, FJsonDoc("en"));
			CHECK_EQ(Said(FJsonDoc::array({FJsonDoc::array({"lang", "in", Values})})), std::string());
			Values.push_back("en");
			CHECK_EQ(Said(FJsonDoc::array({FJsonDoc::array({"lang", "in", Values})})), Refusal);
			FJsonDoc Rules(size_t{200}, FJsonDoc::array({"lang", "=", "en"}));
			CHECK_EQ(Said(Rules), std::string());
			Rules.push_back(Rules[0]);
			CHECK_EQ(Said(Rules), Refusal);
			// Those of linked records count with the others.
			const auto Within = [](size_t Inner, size_t Beside)
			{
				const FJsonDoc Rule{"lang", "=", "en"};
				FJsonDoc Out(Beside, Rule);
				Out.push_back(FJsonDoc::array({"parent_id", "any", FJsonDoc(Inner, Rule)}));
				return Out;
			};
			CHECK_EQ(Said(Within(150, 49)), std::string());
			CHECK_EQ(Said(Within(150, 50)), Refusal);
		});

		Run("studio: the way to the field of a rule has two hundred letters at the most, the links before it counted", []
		{
			const FStudioWorld World;
			const auto Said = [&](const FJsonDoc& Rules)
			{ return World.Keep(World.Admin, FJsonDoc::array({NewFilter("studio_x", Rules)}).dump()).Error(); };
			const std::string Refusal = "These rules cannot be read.";
			const auto Named = [](size_t Letters)
			{ return FJsonDoc::array({FJsonDoc::array({std::string(Letters, 'x'), "=", "en"})}); };
			const auto Linked = [&](size_t Letters)
			{ return FJsonDoc::array({FJsonDoc::array({"parent_id", "any", Named(Letters)})}); };
			for (const FJsonDoc& Taken : {Named(200), Linked(190)}) // it is read, and then no such field is there
			{
				const std::string Answer = Said(Taken);
				CHECK(!Answer.empty() && Answer != Refusal);
			}
			CHECK_EQ(Said(Named(201)), Refusal);
			CHECK_EQ(Said(Linked(191)), Refusal);
		});

		Run("studio: a new field is not asked for the rules and groupings only a filter has", []
		{
			const FStudioWorld World;
			FJsonDoc Change = AddTo("field", "active", "after", FieldAt("email"));
			Change["new"]["group_by"] = "nothing";
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({Change}).dump()).Error(), std::string());
		});

		Run("studio: a filter written beside a change that makes none is not read, whatever it is made of", []
		{
			const FStudioWorld World;
			for (const char* Rules : {"[[]]", R"([["email"]])", R"([["parent_id", "any"]])", "[[5, 5, 5]]", R"([["nothing", "=", 1]])"})
			{
				FJsonDoc Change = SetAttribute(FieldAt("email"), "string", "Mail");
				Change["new"] = {{"tag", "filter"}, {"conditions", FJsonDoc::parse(Rules)}};
				const std::string Content = FJsonDoc::array({Change}).dump();
				CHECK_EQ(Content + " " + World.LookAt(Content).Error(), Content + " ");
				CHECK_EQ(World.Ask(World.Admin, "fitting", FJsonDoc::array({World.Form, Content})).Body.at("result"), Content);
			}
		});

		Run("studio: a board's cards are arranged, and its columns are by another field", []
		{
			const FStudioWorld World;
			const st_id Board = FStudioWorld::ViewCalled("contacts.view_partner_kanban");
			const FReadScreen Shipped(FStudioWorld::ScreenOf(World.Seller, "res.partner", "kanban"));
			CHECK(!Shipped.Shows("lang") && Shipped.Drawn("default_group_by") != "lang");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({AddTo("field", "lang", "inside", ElementAt("card")), SetAttribute(ElementAt("kanban"), "default_group_by", "kind")}), 0, "", Board), 1);
			const FReadScreen Read(FStudioWorld::ScreenOf(World.Seller, "res.partner", "kanban"));
			CHECK(Read.PlaceOf("lang").starts_with("card/"));
			CHECK_EQ(Read.Drawn("default_group_by"), "kind");
		});

		Run("studio: a field the records do not have, and a place that is not there, are refused when it is looked at or published", []
		{
			const FStudioWorld World;
			for (const FJsonDoc& Change : {AddTo("field", "studio_x", "after", FieldAt("email")), AddTo("group", "studio_x", "after", FieldAt("studio_gone"))})
			{
				const std::string Content = FJsonDoc::array({Change}).dump();
				CHECK_EQ(World.LookAt(Content).Status, 422);
				CHECK_EQ(World.Keep(World.Admin, Content).Error(), std::string());
				CHECK_EQ(World.PublishDraft(World.Admin, 0).Status, 422);
			}
			CHECK_EQ(World.LayerCount(), 0);
		});
	}

	FStrings WrongChanges()
	{
		const std::string Email = R"("what": {"tag": "field", "name": "email"})";
		FStrings Out{
			"",
			"not json",
			"[",
			"null",
			"5",
			"\"move\"",
			"{}", // no list at all
			R"({"do": "set", )" + Email + R"(, "attribute": "string", "value": "x"})",
			"[5]",
			R"(["move"])",
			"[[]]",
			"[{}]",
			"[null]", // what is in it is no change
			"[{" + Email + "}]",
			R"([{"do": "replace", )" + Email + "}]",
			R"([{"do": "Move", )" + Email + R"(, "where": "after", "at": {"tag": "field", "name": "phone"}}])",
			R"([{"do": "set", "attribute": "string", "value": "x"}])",
			R"([{"do": "move", )" + Email + R"(, "where": "after"}])",
			R"([{"do": "move", "where": "after", "at": {"tag": "field", "name": "phone"}}])",
		};
		for (const char* Where : {"", "replace", "attributes", "move", "Inside"})
		{
			Out.push_back(FJsonDoc::array({MoveTo(FieldAt("email"), Where, FieldAt("phone"))}).dump());
		}
		for (const char* Tag : {"", "script", "xpath", "chatter", "activity", "*", "Field", "field | //form"})
		{
			Out.push_back(FJsonDoc::array({SetAttribute(ElementAt(Tag, "email"), "string", "x")}).dump());
		}
		for (const char* Name : {"email' or @name='phone", "email\"/><field name=\"phone", "email]", "email phone", "email\n", "\xC3\xA9mail", "(email)"})
		{
			Out.push_back(FJsonDoc::array({SetAttribute(FieldAt(Name), "string", "x")}).dump());
			Out.push_back(FJsonDoc::array({MoveTo(FieldAt("phone"), "after", FieldAt(Name))}).dump());
		}
		for (const int Nth : {0, -1, 10001})
		{
			Out.push_back(FJsonDoc::array({SetAttribute(ElementAt("field", "email", Nth), "string", "x")}).dump());
		}
		for (const char* Attribute : {"", "name", "groups", "class", "domain", "context", "widget", "onclick", "String", "string\" readonly=\"1"})
		{
			for (const char* Value : {"1", "", "bar"}) // nor is one taken away, or given a word others may have
			{
				if (std::string_view(Attribute) == "widget" && std::string_view(Value).empty())
				{
					continue; // a look can be taken away
				}
				Out.push_back(FJsonDoc::array({SetAttribute(FieldAt("email"), Attribute, Value)}).dump());
			}
		}
		for (const char* Switch : {"invisible", "readonly", "required"})
		{
			for (const char* Value : {"2", "true", " 1", "type == 'contact'"})
			{
				Out.push_back(FJsonDoc::array({SetAttribute(FieldAt("email"), Switch, Value)}).dump());
			}
		}
		// How a chart is drawn is one of a few words, a field a plain name, and neither is for a button.
		for (const FJsonDoc& Change : {SetAttribute(ElementAt("graph"), "type", "object"), SetAttribute(ElementAt("graph"), "order", "name desc"), SetAttribute(FieldAt("email"), "interval", "decade"),
		                               SetAttribute(ElementAt("calendar"), "date_start", "a b"), SetAttribute(ElementAt("button", "x"), "type", "bar"), SetAttribute(ElementAt("group", "contact"), "color", "email"),
		                               FJsonDoc{{"do", "remove"}, {"what", ElementAt("group", "contact")}}, FJsonDoc{{"do", "remove"}}})
		{
			Out.push_back(FJsonDoc::array({Change}).dump());
		}
		// Only what Studio makes, by a name that cannot be an app's, and only where it would stay.
		for (const FJsonDoc& New : {AddTo("group", "contact", "after", FieldAt("email")), AddTo("button", "studio_x", "after", FieldAt("email")),
		                            AddTo("field", "", "after", FieldAt("email")), AddTo("group", R"(studio_"><field name="x"/>)", "after", FieldAt("email")), AddTo("field", "lang", "beside", FieldAt("email")),
		                            AddTo("field", "lang", "inside", FieldAt("email")), AddTo("group", "studio_x", "after", ElementAt("form"))})
		{
			Out.push_back(FJsonDoc::array({New}).dump());
		}
		// Rules are whole conditions of plain names, known operators and plain values.
		for (const char* Rules : {"[]", R"(["&"])", R"(["|", ["email", "=", "x"]])", R"(["!"])", R"(["and", ["email", "=", "x"], ["email", "=", "y"]])", R"([["email", "="]])", R"([["email", "=", "x", 1]])",
		                          R"([[1, "=", "x"]])", R"([["email", 1, "x"]])", R"([["email' or", "=", "x"]])", R"([["", "=", "x"]])", R"([["email", "=?", "x"]])", R"([["email", "child_of", 1]])", R"([["email", "=", null]])",
		                          R"([["email", "=", ["x"]]])", R"([["email", "=", {"a": 1}]])", R"([["email", "in", "x"]])", R"([["email", "in", [["x"]]]])", R"([["email", "=", "a\nb"]])", R"([["parent_id", "any", "x"]])",
		                          R"([["parent_id", "any", []]])", "[5]", "\"\"", R"("lang:decade")", R"("lang:")", R"("lang'")"})
		{
			Out.push_back(FJsonDoc::array({NewFilter("studio_x", FJsonDoc::parse(Rules))}).dump());
		}
		Out.push_back(FJsonDoc::array({NewFilter("people", "lang")}).dump()); // a name of Studio's own, always
		Out.emplace_back(R"([{"do": "add", "where": "after", "at": {"tag": "field", "name": "email"}}])");
		for (const char* Role : {"", "base.group_nobody", "nothing.group_system", "base.main_company", "!base.group_system", "base.group_system,base.group_user", "base.group_system' or '1"})
		{
			Out.push_back(FJsonDoc::array({KeepTo(FieldAt("vat"), {"base.group_system", Role})}).dump());
		}
		return Out;
	}

	void RefusalTests()
	{
		Run("studio: a change that is none of those there are is refused, and nothing of it is kept", []
		{
			const FStudioWorld World;
			for (const std::string& Content : WrongChanges())
			{
				CHECK_EQ(Content + " " + std::to_string(World.Keep(World.Admin, Content).Status), Content + " 422");
				CHECK_EQ(Content + " " + std::to_string(World.LookAt(Content).Status), Content + " 422");
			}
			CHECK_EQ(World.VersionCount(), 0);
			CHECK_EQ(World.LayerCount(), 0);
		});

		Run("studio: what is no change is refused with its reason also where a change without a place is only left out", []
		{
			const FStudioWorld World;
			const char* const NoChange = "This is no change Studio can make.";
			const char* const NoRules = "These rules cannot be read.";
			const auto Filter = [](const char* Rules)
			{ return NewFilter("studio_x", FJsonDoc::parse(Rules)); };
			const std::vector<std::pair<FJsonDoc, const char*>> Wrong{
				{FJsonDoc(5), "This arrangement cannot be read."},
				{FJsonDoc{{"do", "replace"}}, NoChange},
				{Filter(R"("lang'")"), NoChange},
				{Filter(R"([["email' or", "=", "x"]])"), NoRules},
				{Filter(R"([{"a": "email", "b": "=", "c": "x"}])"), NoRules},               // no list, though it has three parts
				{Filter(R"([["parent_id", "any", {"a": ["lang", "=", "en"]}]])"), NoRules}, // nor this, though what is in it is a rule
			};
			for (const auto& [Change, Reason] : Wrong)
			{
				const std::string Content = FJsonDoc::array({Change}).dump();
				CHECK_EQ(Content + " " + World.Ask(World.Admin, "fitting", FJsonDoc::array({World.Form, Content})).Error(), Content + " " + Reason);
			}
			const FRemote Misfit = FStudioWorld::Ask(World.Admin, "fitting", FJsonDoc::array({World.Form, FJsonDoc::array({MoveTo(FieldAt("nowhere"), "after", FieldAt("email"))}).dump()}));
			CHECK_EQ(Misfit.Body["result"], "[]");
		});

		Run("studio: a name is of plain letters, digits, points, dashes and underscores, and a place the ten thousandth at the most", []
		{
			const FStudioWorld World;
			const auto Said = [&](const FJsonDoc& Place)
			{ return World.Keep(World.Admin, FJsonDoc::array({SetAttribute(Place, "string", "x")}).dump()).Error(); };
			CHECK_EQ(Said(FieldAt("azAZ09_.-")), std::string()); // whether it is there is asked when it is looked at or published
			CHECK_EQ(Said(ElementAt("field", "email", 10000)), std::string());
			for (const char Letter : std::string("`{@[/:")) // the neighbours of those that may be
			{
				CHECK_EQ(Letter + Said(FieldAt(std::string("a") + Letter)), Letter + std::string("This is no change Studio can make."));
			}
		});

		Run("studio: a role without an app before it is refused as any that is not there", []
		{
			const FStudioWorld World;
			for (const char* Role : {"group_system", "nobody"})
			{
				CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({KeepTo(FieldAt("vat"), {Role})}).dump()).Status, 422);
			}
			CHECK_EQ(World.VersionCount(), 0);
		});

		Run("studio: a part of a change that is of the wrong kind is refused, not read as if it were not there", []
		{
			const FStudioWorld World;
			// Read as missing, the first two would show a field kept to a role to everybody, and the third take a label away. A list
			// of no roles would keep it from everybody.
			for (const char* Content : {R"([{"do": "roles", "what": {"tag": "field", "name": "vat"}, "roles": []}])",
			                            R"([{"do": "roles", "what": {"tag": "field", "name": "vat"}, "roles": "base.group_system"}])",
			                            R"([{"do": "roles", "what": {"tag": "field", "name": "vat"}, "roles": {"0": "base.group_system"}}])",
			                            R"([{"do": "set", "what": {"tag": "field", "name": "email"}, "attribute": "string", "value": 5}])",
			                            R"([{"do": "set", "what": {"tag": "field", "name": 5}, "attribute": "string", "value": "x"}])",
			                            R"([{"do": "set", "what": {"tag": "field", "name": "email", "nth": "2"}, "attribute": "string", "value": "x"}])",
			                            R"([{"do": "set", "what": {"tag": "field", "name": "email", "nth": 1.5}, "attribute": "string", "value": "x"}])",
			                            R"([{"do": "roles", "what": {"tag": "field", "name": "vat"}, "roles": [5]}])"})
			{
				CHECK_EQ(std::string(Content) + " " + std::to_string(World.Keep(World.Admin, Content).Status), std::string(Content) + " 422");
			}
		});

		Run("studio: an arrangement has so many changes and so many characters at the most", []
		{
			const FStudioWorld World;
			FJsonDoc Many = FJsonDoc::array();
			for (int Index = 0; Index < 1000; ++Index)
			{
				Many.push_back(SetAttribute(FieldAt("email"), "string", "x"));
			}
			CHECK_EQ(World.Keep(World.Admin, Many.dump()).Error(), std::string());
			Many.push_back(Many[0]);
			CHECK_EQ(World.Keep(World.Admin, Many.dump()).Status, 422);
			CHECK_EQ(World.WorkOf(World.Admin)["draft"]["content"].size(), 1000U);
			CHECK_EQ(World.Keep(World.Admin, "[" + std::string(999998, ' ') + "]").Error(), std::string());
			CHECK_EQ(World.Keep(World.Admin, "[" + std::string(999999, ' ') + "]").Status, 422);
		});

		Run("studio: an arrangement nested without end is refused, and does not stop the server", []
		{
			const FStudioWorld World;
			const std::string Deep = R"([{"do": "move", "where": "after", "what": {"tag": "field", "name": "email"}, "at": )" + std::string(300000, '[') + std::string(300000, ']') + "}]";
			CHECK_EQ(World.Keep(World.Admin, Deep).Status, 422);
			CHECK_EQ(World.LookAt(Deep).Status, 422);
			CHECK_EQ(World.VersionCount(), 0);
		});
	}

	void AccessTests()
	{
		Run("studio: only who looks after the settings may ask Studio anything", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			CHECK_EQ(World.Keep(World.Admin, EmailCalled("Not yet").dump(), 1).Error(), std::string());
			// Neither a salesperson, nor who manages the users, nor who holds no role; and nobody who is not logged in.
			const Server::FHeaders Manager = LogIn("eva", EvaPw);
			const Server::FHeaders Nobody = LogIn("nia", NiaPw);
			const std::map<std::string, std::string> Before = Everything::WholeDatabase();
			std::vector<std::pair<std::string, FJsonDoc>> Calls = FStudioWorld::CallsAbout(World.Form);
			Calls.emplace_back("roles", FJsonDoc::array());
			for (const auto& [Method, Arguments] : Calls)
			{
				for (const Server::FHeaders& Who : {World.Seller, Manager, Nobody})
				{
					const int Status = FStudioWorld::Ask(Who, Method, Arguments).Status;
					CHECK(Status == 403 || Status == 404);
				}
				CHECK_EQ(World.Ask({}, Method, Arguments).Status, 401);
				CHECK_EQ(Method + " " + World.Ask(World.Ada, Method, Arguments).Error(), Method + " " + (Method == "publish" ? "There is no draft to publish." : ""));
				World.Drop(World.Ada);
			}
			CHECK_EQ(Everything::Differences(Before, Everything::WholeDatabase()), std::string());
			for (const char* Internal : {"_require_editor", "_check_content", "_put_in_place"})
			{
				CHECK_EQ(World.Ask(World.Admin, Internal, FJsonDoc::array()).Status, 403);
			}
			CHECK_EQ(On(World.Admin, "studio.need", "call/_needed_by", FJsonDoc{{"args", FJsonDoc::array({"{}"})}}).Status, 403);
		});

		Run("studio: its own side is shown to who looks after the settings alone", []
		{
			const FStudioWorld World;
			const Server::FReply Shown = Server::Handle("GET", "/api/studio/sides", "", World.Admin);
			CHECK_EQ(Shown.Status, 200);
			CHECK(Has(Shown.Header("Content-Type"), "application/json"));
			CHECK_EQ(JsonOf(Shown), FJsonDoc::array({FJsonDoc{{"key", "screens"}, {"label", "Screens"}, {"icon", "form"}}, FJsonDoc{{"key", "apps"}, {"label", "Apps"}, {"icon", "menu"}}, FJsonDoc{{"key", "dashboards"}, {"label", "Dashboards"}, {"icon", "bars"}}}));
			const FRemote Others = AskAs(World.Seller, "GET", "/api/studio/sides");
			CHECK(Others.Status == 200 && Others.Body == FJsonDoc::array());
			CHECK_EQ(AskAs({}, "GET", "/api/studio/sides").Status, 401);
		});

		Run("studio: the button that opens the screen one looks at is offered to who looks after the settings alone", []
		{
			const FStudioWorld World;
			const auto Offered = [](const Server::FHeaders& Who)
			{
				const FJsonDoc Screens = AskAs(Who, "GET", "/api/screens").Body;
				return std::ranges::any_of(Screens, [](const FJsonDoc& One)
				{ return One["tag"] == "studio.edit" && One["bar"] == "view" && One["module"] == "/studio/open.js" && !One["icon"].get<std::string>().empty(); });
			};
			CHECK(Offered(World.Admin));
			CHECK(!Offered(World.Seller));
		});

		Run("studio: a model built on Studio's versions that does not say who may arrange its things lets nobody", []
		{
			const FStudioWorld World;
			const auto Asked = [](const char* Method, std::initializer_list<FValue> Arguments) { // a refusal ends its work, so each has one of its own
				AsSystem([&](FEnv& Env)
				{ Env["studio.version"].CallDynamic(Method, Arguments); });
			};
			CHECK_ACCESS("says who may arrange its things", Asked("_require_editor", {FValue(int64_t(1))}));
			CHECK_ACCESS("says who may arrange its things", Asked("work_on", {FValue(int64_t(1))}));
			CHECK_ERROR("says which field links to its thing", Asked("_thing_field", {}));
			// Without a word of its own on what an arrangement holds, it is any JSON.
			Asked("_check_content", {FValue(int64_t{1}), FValue("[]")});
			CHECK_ERROR("This arrangement cannot be read.", Asked("_check_content", {FValue(int64_t(1)), FValue("not json")}));
		});

		Run("studio: the methods themselves refuse who may not, whatever stands before them", []
		{
			const FStudioWorld World;
			const auto Asked = [&](const auto& Body) { // a refusal ends its work, so each has one of its own
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
				const FEnv Env(Handle.get());
				Body(Env["studio.screen"]);
			};
			const char* const Refusal = "Only a Settings administrator arranges screens";
			CHECK_ACCESS(Refusal, Asked([&](const FRecordset& Screens)
			{ ReadWork(Screens, World.Form); }));
			CHECK_ACCESS(Refusal, Asked([&](const FRecordset& Screens)
			{ KeepWork(Screens, World.Form, "[]", 0, ""); }));
			CHECK_ACCESS(Refusal, Asked([&](const FRecordset& Screens)
			{ FitToScreen(Screens, World.Form, "[]"); }));
			CHECK_ACCESS(Refusal, Asked([&](const FRecordset& Screens)
			{ DropWork(Screens, World.Form, ""); }));
			CHECK_ACCESS(Refusal, Asked([&](const FRecordset& Screens)
			{ PublishWork(Screens, World.Form, "", 0); }));
			CHECK_ACCESS(Refusal, Asked([&](const FRecordset& Screens)
			{ ReadVersion(Screens, World.Form, 1); }));
			CHECK_ACCESS(Refusal, Asked([&](const FRecordset& Screens)
			{ TryLook(Screens, World.Form, "[]"); }));
			CHECK_ACCESS(Refusal, Asked([&](const FRecordset& Screens)
			{ ListRoles(Screens); }));
		});

		Run("studio: versions are made, changed and deleted by Studio's methods alone, whoever asks and whatever their role gives", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			const FJsonDoc Ids = On(World.Admin, "studio.screen", "search", FJsonDoc::object()).Body.at("ids");
			CHECK_EQ(Ids.size(), 1U);
			const FJsonDoc New{{"values", {{"view_id", World.Form}, {"state", "published"}, {"number", 9}}}};
			const FJsonDoc Changed{{"ids", Ids}, {"values", {{"note", "forged"}}}};
			const auto RefusedTo = [&](const Server::FHeaders& Who)
			{
				for (const auto& [Action, Body] : std::vector<std::pair<std::string, FJsonDoc>>{{"create", New}, {"write", Changed}, {"unlink", FJsonDoc{{"ids", Ids}}}, {"copy", FJsonDoc{{"ids", Ids}}}})
				{
					const int Status = On(Who, "studio.screen", Action, Body).Status;
					CHECK_EQ(Action + (Status == 403 || Status == 404 ? " refused" : " answered " + std::to_string(Status)), Action + " refused");
				}
			};
			RefusedTo(World.Seller);
			RefusedTo(World.Admin);
			AsSystem([&](FEnv& Env) { // an administrator gives the role everything there is to give
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", "everything"},
				                                               {"model_id", FValue::Ref(Env.Ref("studio.model_studio_screen").Id())},
				                                               {"group_id", FValue::Ref(Env.Ref("base.group_system").Id())},
				                                               {"perm_read", true},
				                                               {"perm_write", true},
				                                               {"perm_create", true},
				                                               {"perm_unlink", true}}));
				Env.Commit();
			});
			RefusedTo(World.Admin);
			FJsonDoc Work = World.WorkOf(World.Admin);
			CHECK(Work["published"] == 1 && Work["history"].size() == 1 && Work["history"][0]["note"] == FJsonDoc(""));
			CHECK_EQ(World.VersionCount(), 1);
		});

		Run("studio: the roles offered are those there are, each by a name to read and a key it can be kept to by", []
		{
			const FStudioWorld World;
			const FRemote Got = FStudioWorld::Ask(World.Admin, "roles", FJsonDoc::array());
			CHECK_EQ(Got.Error(), std::string());
			const FJsonDoc Roles = Got.Status == 200 ? FJsonDoc::parse(Got.Body["result"].get<std::string>()) : FJsonDoc::array();
			FStrings Keys;
			for (const FJsonDoc& Role : Roles)
			{
				Keys.push_back(Role["key"].get<std::string>());
				CHECK(!Role["name"].get<std::string>().empty());
			}
			for (const char* Key : {"base.group_system", "sale.group_sale_manager", "sale.group_sale_salesman"})
			{
				CHECK_EQ(std::ranges::count(Keys, Key), 1);
			}
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({KeepTo(FieldAt("vat"), Keys)}).dump()).Error(), std::string());
		});
	}

	void LostRoleTests()
	{
		Run("studio: a role that was deleted is not offered, and no draft that keeps something to it is published", []
		{
			const FStudioWorld World;
			const std::string Key = "__export__.careful";
			st_id Role = 0;
			AsSystem([&](FEnv& Env) // one somebody made, by the name an export gives it
			{
				const FRecordset Made = Base::Create(Env["res.groups"], Env.Vals({{"name", "Careful"}}));
				FIrModelData::Assign(Env, Key, Made);
				Role = Made.Id();
				Env.Commit();
			});
			const auto Offered = [&]
			{ return FStudioWorld::Ask(World.Admin, "roles", FJsonDoc::array()).Body.at("result").get<std::string>(); };
			CHECK(Has(Offered(), Key));
			const std::string Content = FJsonDoc::array({KeepTo(FieldAt("vat"), {Key})}).dump();
			CHECK_EQ(World.Keep(World.Admin, Content).Error(), std::string());
			FStudioWorld::TakeAway("res.groups", Role); // its name stays behind
			CHECK(!Has(Offered(), Key));
			CHECK_EQ(World.PublishDraft(World.Admin, 0).Error(), "There is no role '" + Key + "'.");
			CHECK_EQ(World.Ask(World.Admin, "fitting", FJsonDoc::array({World.Form, Content})).Body.at("result"), "[]");
			CHECK_EQ(World.LayerCount(), 0);
		});

		Run("studio: what is published for a role that is gone stays hidden, whoever arranges the rest of the screen", []
		{
			const FStudioWorld World;
			const st_id Role = MakeNight();
			const FJsonDoc Both = KeepTo(FieldAt("vat"), {"own.night", "base.group_system"});
			const FJsonDoc Alone = KeepTo(FieldAt("phone"), NightRole());
			const FJsonDoc Before = KeepTo(FieldAt("lang"), NightRole());
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Before}), 0), 1);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Both, Alone}), 1), 2);
			FStudioWorld::TakeAway("res.groups", Role);
			const FJsonDoc More = FJsonDoc::array({SetAttribute(FieldAt("email"), "string", "Write to"), Both, Alone, Before});
			CHECK_EQ(World.FittingOf(World.Ada, More), More);
			CHECK_EQ(World.LookAt(More.dump()).Error(), std::string());
			CHECK_EQ(World.Publish(World.Ada, More, 2), 3);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).AttributeOf("email", "string"), "Write to");
			CHECK_EQ(World.HiddenFrom(World.Seller), "phone vat lang ");
			CHECK_EQ(World.HiddenFrom(World.Ada), "phone lang ");
			// Of another part, or beside another role, it is a new wish, which nobody could mean.
			const FJsonDoc Beside = KeepTo(FieldAt("phone"), {"own.night", "base.group_system"});
			for (const FJsonDoc& New : {KeepTo(FieldAt("email"), NightRole()), KeepTo(FieldAt("vat"), NightRole()), Beside})
			{
				CHECK_EQ(World.Keep(World.Ada, FJsonDoc::array({Both, New}).dump(), 3).Error(), "There is no role 'own.night'.");
			}
			CHECK_EQ(World.FittingOf(World.Ada, FJsonDoc::array({KeepTo(FieldAt("email"), NightRole()), Both})), FJsonDoc::array({Both}));
			// Nor does what was published on one screen count on another.
			const st_id Short = FStudioWorld::AddView(World.Form, CallingIt("//field[@name='zip']", "Code"), "primary");
			CHECK_EQ(World.Keep(World.Ada, FJsonDoc::array({Both}).dump(), 0, Short).Error(), "There is no role 'own.night'.");
		});

		Run("studio: a draft from before a role went shows nothing that is published for somebody", []
		{
			const FStudioWorld World;
			const st_id Role = MakeNight();
			const FJsonDoc VatForSystem = KeepTo(FieldAt("vat"), {"base.group_system"});
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({VatForSystem, KeepTo(FieldAt("phone"), NightRole())}), 0), 1);
			// One part for others than it is published for, one for more of them, and one that is still everybody's.
			const FJsonDoc Draft = FJsonDoc::array({KeepTo(FieldAt("vat"), NightRole()), KeepTo(FieldAt("phone"), {"own.night", "base.group_system"}), KeepTo(FieldAt("lang"), NightRole())});
			CHECK_EQ(World.Keep(World.Ada, Draft.dump(), 1).Error(), std::string());
			FStudioWorld::TakeAway("res.groups", Role);
			CHECK_EQ(World.PublishDraft(World.Ada, 1).Error(), "There is no role 'own.night'.");
			CHECK_EQ(World.HiddenFrom(World.Seller), "phone vat ");
			const FJsonDoc Fitting = World.FittingOf(World.Ada, Draft);
			CHECK_EQ(Fitting, FJsonDoc::array({VatForSystem, KeepTo(FieldAt("phone"), {"base.group_system"})}));
			CHECK_EQ(World.FittingOf(World.Ada, FJsonDoc::array({VatForSystem, KeepTo(FieldAt("vat"), NightRole())})), FJsonDoc::array({VatForSystem})); // said once
			CHECK_EQ(World.Publish(World.Ada, Fitting, 1), 2);
			CHECK_EQ(World.HiddenFrom(World.Seller), "phone vat ");
			CHECK_EQ(World.HiddenFrom(World.Ada), "");
		});

		Run("studio: what a draft took out of a kept group into one for a role that went is kept as it is published", []
		{
			const FStudioWorld World;
			const st_id Role = MakeNight();
			const auto Into = [](const char* Field, const char* Group)
			{ return MoveTo(FieldAt(Field), "inside", ElementAt("group", Group)); };
			const FStrings System{"base.group_system"};
			const FJsonDoc First = AddTo("group", "studio_first", "after", FieldAt("lang"));
			const FJsonDoc Second = AddTo("group", "studio_second", "after", FieldAt("lang"));
			const FJsonDoc FirstKept = KeepTo(ElementAt("group", "studio_first"), System);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({First, Into("email", "studio_first"), FirstKept}), 0), 1);
			const FJsonDoc Email = Into("email", "studio_second");
			const FJsonDoc Phone = Into("phone", "studio_second");
			const FJsonDoc Draft = FJsonDoc::array({First, Second, Email, Phone, FirstKept, KeepTo(ElementAt("group", "studio_second"), NightRole())});
			CHECK_EQ(World.Keep(World.Ada, Draft.dump(), 1).Error(), std::string());
			FStudioWorld::TakeAway("res.groups", Role);
			const FJsonDoc Fitting = World.FittingOf(World.Ada, Draft);
			CHECK_EQ(Fitting, FJsonDoc::array({First, Second, KeepTo(FieldAt("email"), System), Email, Phone, FirstKept}));
			CHECK_EQ(World.Publish(World.Ada, Fitting, 1), 2);
			CHECK_EQ(World.HiddenFrom(World.Seller), "email ");
			CHECK_EQ(World.HiddenFrom(World.Ada), "");
		});
	}

	void ScreenTests()
	{
		Run("studio: a view that only changes another, or is not there, is no screen", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			st_id Layer = 0;
			st_id Gone = 0;
			AsSystem([&](FEnv& Env)
			{
				Layer = Base::Search(Env["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "studio.layer"}}).Id();
				Gone = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "t.gone"}, {"model", "res.partner"}, {"type", "form"}, {"priority", 99}, {"arch_db", R"(<form><field name="email"/></form>)"}})).Id();
				Env.Commit();
			});
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 0, "", Gone), 1);
			CHECK_EQ(World.Keep(World.Ada, "[]", 1, Gone).Error(), std::string());
			CHECK_EQ(World.LayerCount(), 2);
			AsSystem([&](FEnv& Env) { // a view that goes takes along what was arranged on it, and nothing else
				CHECK(Base::Unlink(Env["ir.ui.view"].Browse({Gone})));
				Env.Commit();
			});
			CHECK_EQ(World.LayerCount(), 1);
			CHECK_EQ(World.VersionCount(), 1);
			for (const st_id View : {World.FormOfSale, Layer, Gone, st_id{0}, st_id{-1}})
			{
				for (const auto& [Method, Arguments] : FStudioWorld::CallsAbout(View))
				{
					const std::string Said = Method + " of " + std::to_string(View) + ": ";
					CHECK_EQ(Said + std::to_string(World.Ask(World.Admin, Method, Arguments).Status), Said + "404");
				}
			}
			CHECK_EQ(World.VersionCount(), 1);
		});

		Run("studio: an app's change of a screen is made before what was arranged, or after it as a layer with a number above a million", []
		{
			const FStudioWorld World;
			const auto Label = [&]
			{ return FReadScreen(FStudioWorld::ScreenOf(World.Seller)).AttributeOf("email", "string"); };
			FStudioWorld::AddView(World.Form, CallingIt("//field[@name='email']", "Of an app"));
			CHECK_EQ(Label(), std::string("Of an app"));
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Arranged"), 0), 1);
			CHECK_EQ(Label(), std::string("Arranged"));
			CHECK_ERROR("was not found", World.AddView(World.Form, CallingIt("//field[@string='Arranged']", "Too early"), "extension", "res.partner", 1000001));
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "afterwards"}, {"model", "res.partner"}, {"type", "form"}, {"layer", true}, {"priority", 1000001}, {"inherit_id", FValue::Ref(World.Form)}, {"arch_db", CallingIt("//field[@string='Arranged']", "Of an app, afterwards")}}));
				Env.Commit();
			});
			CHECK_EQ(Label(), std::string("Of an app, afterwards"));
			// What it builds on may be taken away: its change is left out, which is nothing against what is published.
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(FieldAt("phone"), "string", "Rings")}), 1), 2);
			CHECK_EQ(Label(), std::string("Of an app"));
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).AttributeOf("phone", "string"), "Rings");
		});

		Run("studio: a file of an editor is given by its address, and one that is not there is said to be missing", []
		{
			const std::vector<Studio::FPackedFile> Packed{{.Name = "index.html", .Type = "text/html; charset=utf-8", .Bytes = "the page"}, {.Name = "assets/index-1a2b.js", .Type = "text/javascript", .Bytes = "the code"}};
			const auto Answer = [](const std::vector<Studio::FPackedFile>& Files, const std::string& Path)
			{
				FRouteReply Reply;
				Studio::AnswerFile(Files, "/studio", FRouteRequest{.Method = "GET", .Path = Path, .Body = ""}, Reply);
				return Reply;
			};
			const auto Said = [](const FRouteReply& Reply)
			{ return std::to_string(Reply.Status) + " " + Reply.ContentType + ": " + Reply.Body; };
			for (const char* Path : {"/studio", "/studio/", "/studio?view=5", "/studio/index.html"})
			{
				CHECK_EQ(Said(Answer(Packed, Path)), "200 text/html; charset=utf-8: the page");
			}
			CHECK_EQ(Said(Answer(Packed, "/studio/assets/index-1a2b.js")), "200 text/javascript: the code");
			CHECK_EQ(Said(Answer(Packed, "/studio/assets/index.js")), "404 text/plain; charset=utf-8: There is no such file.");
			CHECK(Has(Said(Answer({}, "/studio")), "404 text/plain; charset=utf-8: This Strata was built without Studio's editor"));
			// It asks for nothing the server does not grant: that would be left out, and said on the server's console each time.
			std::vector<std::string> NotTaken;
			for (const auto& [Name, Value] : Answer(Packed, "/studio").Headers)
			{
				if (Name == "Content-Security-Policy")
				{
					CHECK(Has(Server::PageRulesFrom(Value, NotTaken), "img-src 'self' data:"));
				}
			}
			CHECK_EQ(FJsonDoc(NotTaken).dump(), "[]");
		});

		Run("studio: the editor's page is anybody's, and runs nothing but its own code", []
		{
			Begin({"studio"});
			const auto Page = [](const std::string& Path)
			{ return Server::Handle("GET", Path, ""); };
			for (const char* Path : {"/studio/nothing.js", "/studio/assets/", "/studio/../app.json", "/studio/index.html/more"})
			{
				CHECK_EQ(std::string(Path) + " " + std::to_string(Page(Path).Status), std::string(Path) + " 404");
			}
			const Server::FReply Index = Page("/studio");
			if (Has(Index.Body, "built without Studio's editor"))
			{
				Skip("this build has no editor", "Node.js and the client's packages");
				return;
			}
			CHECK_EQ(Index.Status, 200);
			CHECK(Has(Index.Header("Content-Type"), "text/html"));
			const std::string Policy = Index.Header("Content-Security-Policy");
			for (const char* Part : {"default-src 'self'", "script-src 'self';", "object-src 'none'", "base-uri 'none'", "frame-ancestors 'none'"})
			{
				CHECK(Has(Policy, Part));
			}
			CHECK_EQ(Index.Header("X-Frame-Options"), "DENY");
			CHECK_EQ(Index.Header("Cache-Control"), "no-cache");
			CHECK_EQ(Page("/studio/").Body, Index.Body);
			CHECK_EQ(Page("/studio/index.html").Body, Index.Body);
			CHECK_EQ(Server::Handle("GET", "/studio", "", {{Server::QueryString, "view=5"}}).Body, Index.Body);
			// Every file the page asks for is there.
			size_t Files = 0;
			for (size_t At = Index.Body.find("/studio/assets/"); At != std::string::npos; At = Index.Body.find("/studio/assets/", At + 1))
			{
				const Server::FReply File = Page(Index.Body.substr(At, Index.Body.find('"', At) - At));
				CHECK(File.Status == 200 && !File.Body.empty() && Has(File.Header("Cache-Control"), "immutable") && File.Header("Content-Security-Policy") == Policy);
				++Files;
			}
			CHECK(Files > 0);
		});
	}

	void FittingTests()
	{
		Run("studio: an arrangement gives way when a view it builds on is changed or taken away, and is whole when that is back", []
		{
			const FStudioWorld World;
			const std::string Corner = R"(<xpath expr="//field[@name='email']" position="before"><group name="corner"/></xpath>)";
			const st_id Theirs = FStudioWorld::AddView(World.Form, Corner);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(ElementAt("group", "corner"), "string", "Ours"), SetAttribute(FieldAt("email"), "string", "Write to")}), 0), 1);
			const auto Rewritten = [&](const std::string& Arch)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["ir.ui.view"].Browse({Theirs}), Env.Vals({{"arch_db", Arch}}));
					Env.Commit();
				});
			};
			// What the corner and the e-mail address are called for a salesperson.
			const auto Called = [&]
			{
				const FReadScreen Screen(FStudioWorld::ScreenOf(World.Seller));
				return Screen.AttributeOf("corner", "string", "group") + ", " + Screen.AttributeOf("email", "string");
			};
			CHECK_EQ(Called(), "Ours, Write to");
			Rewritten(CallingIt("//field[@name='lang']", "Tongue"));
			CHECK_EQ(Called(), ", Write to");
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).AttributeOf("lang", "string"), "Tongue");
			Rewritten(Corner);
			CHECK_EQ(Called(), "Ours, Write to");
			FStudioWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(Called(), ", Write to");
		});

		Run("studio: only an arrangement that a change can touch is written anew, and only when it comes out otherwise", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			const std::string Made = FStudioWorld::OnlyLayer().Arch;
			const std::string Marked = CallingIt("//field[@name='email']", "Marked");
			PutRaw("ir_ui_view", FStudioWorld::OnlyLayer().Id, "arch_db", Marked); // what is written anew loses the mark
			FStudioWorld::AddView(World.Form, CallingIt("//field[@name='lang']", "Tongue"), "primary");
			CHECK_EQ(World.OnlyLayer().Arch, Marked); // a screen made out of the arranged one is not what that one is made of
			FStudioWorld::AddView(World.OrderForm, CallingIt("//field[@name='partner_id']", "Buyer"), "extension", "sale.order");
			CHECK_EQ(World.OnlyLayer().Arch, Marked); // another screen
			AsSystem([](FEnv& Env)
			{
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "contacts"}}), Env.Vals({{"summary", "People"}}));
				Env.Commit();
			});
			CHECK_EQ(World.OnlyLayer().Arch, Marked); // no app came or went
			FStudioWorld::AddView(World.Form, CallingIt("//field[@name='lang']", "Tongue"));
			const FStudioWorld::FLayer Anew = FStudioWorld::OnlyLayer();
			CHECK_EQ(Anew.Arch, Made);
			FStudioWorld::AddView(World.Form, CallingIt("//field[@name='vat']", "Number"));
			CHECK_EQ(World.OnlyLayer().Written, Anew.Written); // the same again
		});

		Run("studio: a screen that is itself at fault keeps what was arranged on it until it is mended", []
		{
			const FStudioWorld World;
			const std::string Good = CallingIt("//field[@name='lang']", "Tongue");
			const st_id Faulty = FStudioWorld::AddView(World.Form, Good);
			const st_id Other = FStudioWorld::AddView(World.Form, CallingIt("//field[@name='vat']", "Number"));
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			PutRaw("ir_ui_view", Faulty, "arch_db", CallingIt("//field[@name='nowhere']", "Tongue"));
			FStudioWorld::TakeAway("ir.ui.view", Other);
			CHECK_EQ(World.LayerCount(), 1);
			PutRaw("ir_ui_view", Faulty, "arch_db", Good);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).PlaceOf("phone"), "contact/-");
		});

		Run("studio: who may not take a screen away takes nothing that was arranged on it, not even until the refusal", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			CHECK_ACCESS("", Base::Unlink(Env["ir.ui.view"].Browse({World.Form})));
			CHECK_EQ(Base::SearchCount(Env.Sudo()["ir.ui.view"], {{"key", ST_EQ, "studio.layer"}}), 1);
		});

		Run("studio: a view that says it changes another and names none is refused for that", []
		{
			const FStudioWorld World;
			CHECK_ERROR("it is an extension, but of no view", AsSystem([](FEnv& Env)
			{ Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "of none"}, {"model", "res.partner"}, {"type", "form"}, {"mode", "extension"}, {"arch_db", CallingIt("//field[@name='email']", "x")}})); }));
		});
	}

	// A contact's form with a group of an app's, which goes and comes back.
	struct FGroupWorld : FStudioWorld
	{
		st_id Theirs = 0;

		FGroupWorld() noexcept(false)
		{
			AddTheirs();
		}
		FGroupWorld(const FGroupWorld&) = delete;
		FGroupWorld& operator=(const FGroupWorld&) = delete;
		FGroupWorld(FGroupWorld&&) = delete;
		FGroupWorld& operator=(FGroupWorld&&) = delete;
		~FGroupWorld() = default;
		void AddTheirs()
		{
			Theirs = AddView(Form, R"(<xpath expr="//group[@name='contact']" position="after"><group name="t_theirs"><field name="active"/><group name="t_inner"/></group></xpath>)");
		}
		// A group of Studio's beside that one, which goes with it.
		static FJsonDoc Own()
		{
			return AddTo("group", "studio_own", "after", ElementAt("group", "t_theirs"));
		}
		static FJsonDoc Into(const std::string& Field, const std::string& Group)
		{
			return MoveTo(FieldAt(Field), "inside", ElementAt("group", Group));
		}
		// Beside the field in their group, which is how the editor puts something into a group that is not empty.
		static FJsonDoc BesideTheirs(const std::string& Field)
		{
			return MoveTo(FieldAt(Field), "after", FieldAt("active"));
		}
		static FJsonDoc Keeping(const std::string& Group)
		{
			return KeepTo(ElementAt("group", Group), {"base.group_system"});
		}
	};

	void LostGroupTests()
	{
		Run("studio: what stood in a group kept to a role is kept to it where it was, when that group goes with an app", []
		{
			FGroupWorld World;
			const FJsonDoc Changes = FJsonDoc::array({FGroupWorld::Own(), FGroupWorld::Into("email", "studio_own"), MoveTo(FieldAt("phone"), "after", FieldAt("email")),
			                                          AddTo("group", "studio_inner", "inside", ElementAt("group", "studio_own")), FGroupWorld::Into("vat", "studio_inner"),
			                                          AddTo("group", "studio_beside", "after", FieldAt("email")), FGroupWorld::Into("tag_ids", "studio_beside"), FGroupWorld::Keeping("studio_own")});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0), 1);
			CHECK_EQ(World.HiddenFrom(World.Seller), "email phone vat tag_ids ");
			FGroupWorld::TakeAway("ir.ui.view", World.Theirs);
			CHECK_EQ(World.HiddenFrom(World.Seller), "email phone vat tag_ids ");
			const FReadScreen Left(FGroupWorld::ScreenOf(World.Ada));
			CHECK_EQ(Left.PlaceOf("email") + " " + Left.PlaceOf("phone") + " " + Left.PlaceOf("vat") + " " + Left.PlaceOf("tag_ids"), "contact/- contact/email contact/phone contact/lang");
			CHECK(Left.Element("studio_beside", "group").empty());  // it was to stand in the group that is gone
			CHECK(World.WorkOf(World.Admin)["content"] != Changes); // it is given as it stands now
			World.AddTheirs();
			CHECK_EQ(World.WorkOf(World.Admin)["content"], Changes);
			CHECK_EQ(World.HiddenFrom(World.Seller), "email phone vat tag_ids ");
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Ada)).PlaceOf("email"), "studio_own/-");
			// Whoever arranges the screen while the app is gone goes on with what fits, which keeps it hidden too.
			FGroupWorld::TakeAway("ir.ui.view", World.Theirs);
			CHECK_EQ(World.Publish(World.Admin, World.FittingOf(World.Admin, Changes), 1), 2);
			CHECK_EQ(World.HiddenFrom(World.Seller), "email phone vat tag_ids ");
			CHECK_EQ(World.HiddenFrom(World.Ada), "");
		});

		Run("studio: only what stood in a kept group when it was kept, or later, is hidden once that group is gone", []
		{
			FGroupWorld World;
			const FJsonDoc PhoneOut = MoveTo(FieldAt("phone"), "before", FieldAt("lang"));
			const FJsonDoc Stays = AddTo("group", "studio_stays", "before", ElementAt("group", "contact"));
			const FJsonDoc IntoStays = MoveTo(ElementAt("group", "t_theirs"), "inside", ElementAt("group", "studio_stays"));
			const std::vector<std::pair<FJsonDoc, std::string>> Cases{
				{FJsonDoc::array({FGroupWorld::Own(), FGroupWorld::Into("email", "studio_own")}), ""}, // of a group for everybody
				{FJsonDoc::array({FGroupWorld::Own(), FGroupWorld::Into("email", "studio_own"), FGroupWorld::Into("phone", "studio_own"), PhoneOut, FGroupWorld::Keeping("studio_own")}), "email "},
				{FJsonDoc::array({FGroupWorld::Own(), FGroupWorld::Into("phone", "studio_own"), FGroupWorld::Keeping("studio_own"), PhoneOut, FGroupWorld::Into("email", "studio_own")}), "email phone "},
				{FJsonDoc::array({FGroupWorld::Into("email", "t_theirs"), FGroupWorld::Keeping("t_theirs")}), "email "},
				// the app's group stood in one that stays, and that one is kept
				{FJsonDoc::array({Stays, IntoStays, FGroupWorld::Into("email", "t_theirs"), FGroupWorld::Keeping("studio_stays")}), "email "},
				// a group with all that is in it was put there
				{FJsonDoc::array({FGroupWorld::Own(), FGroupWorld::Into("kind", "contact"), MoveTo(ElementAt("group", "contact"), "inside", ElementAt("group", "studio_own")), FGroupWorld::Keeping("studio_own")}), "kind email phone vat lang tag_ids "},
				{FJsonDoc::array({FGroupWorld::Own(), FGroupWorld::Keeping("studio_own"), AddTo("group", "studio_inner", "inside", ElementAt("group", "studio_own")), FGroupWorld::Into("vat", "studio_inner")}), "vat "},
				// beside something of the app's: no change says which group that is in
				{FJsonDoc::array({FGroupWorld::BesideTheirs("vat"), MoveTo(FieldAt("phone"), "after", FieldAt("vat")), FGroupWorld::Keeping("t_theirs")}), "phone vat "},
				{FJsonDoc::array({FGroupWorld::Keeping("t_theirs"), FGroupWorld::BesideTheirs("vat")}), "vat "},
				{FJsonDoc::array({FGroupWorld::Into("vat", "t_inner"), FGroupWorld::Keeping("t_theirs")}), "vat "},
				{FJsonDoc::array({Stays, IntoStays, FGroupWorld::BesideTheirs("vat"), FGroupWorld::Keeping("studio_stays")}), "vat "},
				{FJsonDoc::array({Stays, FGroupWorld::Keeping("studio_stays"), IntoStays, FGroupWorld::BesideTheirs("vat")}), "vat "},
				// but it is in no field, and in no group of Studio's
				{FJsonDoc::array({FGroupWorld::BesideTheirs("vat"), FGroupWorld::Own(), FGroupWorld::Into("email", "studio_own"), FGroupWorld::Keeping("studio_own"), KeepTo(FieldAt("phone"), {"base.group_system"})}), "email phone "},
			};
			for (size_t At = 0; At < Cases.size(); ++At)
			{
				const auto& [Changes, Hidden] = Cases.at(At);
				CHECK_EQ(World.Publish(World.Admin, Changes, static_cast<int64_t>(At)), static_cast<int64_t>(At) + 1);
				FGroupWorld::TakeAway("ir.ui.view", World.Theirs);
				CHECK_EQ(Changes.dump() + " " + World.HiddenFrom(World.Seller), Changes.dump() + " " + Hidden);
				CHECK_EQ(World.HiddenFrom(World.Ada), "");
				CHECK_EQ(Has(FReadScreen(World.ScreenOf(World.Ada)).PlaceOf("kind"), "contact/"), Has(Hidden, "kind")); // it stays in the group it was put into
				World.AddTheirs();
			}
			// What is kept to roles itself is said once.
			FGroupWorld::TakeAway("ir.ui.view", World.Theirs);
			CHECK_EQ(World.FittingOf(World.Admin, FJsonDoc::array({MoveTo(ElementAt("group", "contact"), "after", ElementAt("group", "t_theirs")), World.Keeping("contact")})), FJsonDoc::array({World.Keeping("contact")}));
		});

		Run("studio: what a draft keeps to a role is not lost among many changes without a place, or the draft is refused", []
		{
			const FStudioWorld World;
			const FJsonDoc Kept = KeepTo(FieldAt("vat"), {"base.group_system"});
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Kept}), 0), 1);
			FJsonDoc Moves(size_t{101}, MoveTo(FieldAt("nowhere"), "before", FieldAt("email")));
			FJsonDoc Roles(size_t{101}, KeepTo(FieldAt("nowhere"), {"base.group_system"}));
			Moves.push_back(Kept);
			CHECK_EQ(World.FittingOf(World.Admin, Moves), FJsonDoc::array({Kept}));
			Roles.push_back(Kept);
			const FRemote Refused = FStudioWorld::Ask(World.Admin, "fitting", FJsonDoc::array({World.Form, Roles.dump()}));
			CHECK(Refused.Status == 422 && Has(Refused.Error(), "cannot tell whether all that is kept to a role would stay hidden"));
			CHECK_EQ(World.HiddenFrom(World.Seller), "vat ");
		});
	}

	void LostAppTests()
	{
		Run("studio: what is kept to the roles of an app stays hidden when that app is uninstalled, also from whoever arranges the screen then", []
		{
			const FStudioWorld World;
			const Server::FHeaders Cas = World.Colleague(); // still works here when the roles of sale are gone
			const auto Own = [](const char* Name)
			{ return ElementAt("group", Name); };
			const FJsonDoc Both = KeepTo(FieldAt("vat"), {"sale.group_sale_manager", "base.group_system"});
			const FJsonDoc Gone = KeepTo(FieldAt("phone"), {"sale.group_sale_manager", "sale.group_sale_salesman"});
			// Two groups beside a field of sale's, one for a role of sale's and one for another.
			const FJsonDoc Changes = FJsonDoc::array({AddTo("group", "studio_sales", "after", FieldAt("revenue")), MoveTo(FieldAt("email"), "inside", Own("studio_sales")),
			                                          AddTo("group", "studio_system", "after", FieldAt("revenue")), MoveTo(FieldAt("lang"), "inside", Own("studio_system")),
			                                          MoveTo(FieldAt("tag_ids"), "after", FieldAt("order_ids")), KeepTo(ElementAt("page", "orders"), {"base.group_system"}), // a tab of sale's
			                                          Both, Gone, KeepTo(Own("studio_sales"), {"sale.group_sale_manager"}), KeepTo(Own("studio_system"), {"base.group_system"})});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0), 1);
			CHECK_EQ(World.HiddenFrom(Cas), "email phone vat lang tag_ids ");
			CHECK_EQ(World.HiddenFrom(World.Admin), "");
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			CHECK_EQ(World.HiddenFrom(Cas), "email phone vat lang tag_ids ");
			CHECK_EQ(World.HiddenFrom(World.Ada), "email phone ");
			// Another administrator opens the screen and changes something else.
			const FJsonDoc Found = World.WorkOf(World.Ada)["content"];
			CHECK(Found != Changes); // what was arranged has no place any more, and what is given has
			CHECK_EQ(World.LookAt(Changes.dump()).Status, 422);
			CHECK_EQ(World.LookAt(Found.dump()).Error(), std::string());
			FJsonDoc More = World.FittingOf(World.Ada, Found);
			CHECK_EQ(World.LookAt(More.dump()).Error(), std::string());
			More.push_back(SetAttribute(FieldAt("kind"), "string", "Sort"));
			CHECK_EQ(World.Publish(World.Ada, More, 1), 2);
			CHECK_EQ(FReadScreen(World.ScreenOf(Cas)).AttributeOf("kind", "string"), "Sort");
			CHECK_EQ(World.HiddenFrom(Cas), "email phone vat lang tag_ids ");
			CHECK_EQ(World.HiddenFrom(World.Ada), "email phone ");
			const FJsonDoc Stored = World.WorkOf(World.Admin)["content"];
			CHECK(std::ranges::count(Stored, Both) == 1 && std::ranges::count(Stored, Gone) == 1);
		});
	}

	// Whoever may arrange screens, as the list of roles KeepTo takes.
	FStrings SystemRole()
	{
		return {"base.group_system"};
	}

	// The names a sentence about what is hidden to be safe ends with: "phone, City".
	std::string NamedIn(const std::string& Told)
	{
		const std::string Before = "does not see this either: ";
		const size_t From = Told.find(Before);
		return From == std::string::npos ? Told : Told.substr(From + Before.size(), Told.find(". Look whether", From) - From - Before.size());
	}

	std::string AllOfCard()
	{
		return "name kind [Private] email phone [Open] vat lang";
	}
	std::string OpenOfCard()
	{
		return "name kind [Open] vat lang";
	}

	// A contact's form of an app's own, which is the first people get, and what other apps change of it.
	struct FCardWorld : FStudioWorld
	{
		st_id Screen = 0;

		explicit FCardWorld(const std::string& Sheet = R"(<group name="top"><field name="name"/><field name="kind"/></group>
			<group string="Private"><field name="email"/><field name="phone"/></group><group string="Open"><field name="vat"/></group><field name="lang"/>)") noexcept(false)
		{
			Screen = AddOf("form", 0, "<form><sheet>" + Sheet + "</sheet></form>");
		}
		FCardWorld(const FCardWorld&) = delete;
		FCardWorld& operator=(const FCardWorld&) = delete;
		FCardWorld(FCardWorld&&) = delete;
		FCardWorld& operator=(FCardWorld&&) = delete;
		~FCardWorld() = default;

		// What somebody sees of it from top to bottom: each field by its name, all else by its words. What is there but hidden
		// counts not, nor do the smart buttons the engine adds by itself: they are in no view, and lead only to what the reader may read.
		static std::string Shown(const Server::FHeaders& Who)
		{
			const std::string Arch = ScreenOf(Who);
			pugi::xml_document Document;
			CHECK(Document.load_buffer(Arch.data(), Arch.size()));
			std::string Out;
			for (const pugi::xpath_node& One : Document.select_nodes("//sheet//*[(self::field or @string) and not(@made) and not(ancestor::field)]"))
			{
				const pugi::xml_node Node = One.node();
				const std::string Words = std::string(Node.name()) == "field" ? Node.attribute("name").value() : "[" + std::string(Node.attribute("string").value()) + "]";
				Out += Node.attribute("invisible").as_bool() ? std::string() : (Out.empty() ? "" : " ") + Words;
			}
			return Out;
		}
		[[nodiscard]] std::string Both() const
		{
			return Shown(Seller) + " / " + Shown(Ada);
		}
		void Arrange(const FJsonDoc& Changes, int64_t Based = 0) const
		{
			CHECK_EQ(Publish(Admin, Changes, Based, "", Screen), Based + 1);
		}
		static void Rewrite(st_id View, const std::string& Arch)
		{
			Rewrite(View, "arch_db", Arch);
		}
		static void Rewrite(st_id View, const char* Field, const FValue& Value)
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.ui.view"].Browse({View}), Env.Vals({{Field, Value}}));
				Env.Commit();
			});
		}
	};

	std::string AtPlace(const std::string& Place, const char* Where, const std::string& Element)
	{
		return "<xpath expr=\"" + Place + "\" position=\"" + Where + "\">" + Element + "</xpath>";
	}
	std::string Taking(const std::string& Field)
	{
		return "<xpath expr=\"//field[@name='" + Field + R"(']" position="move"/>)";
	}
	std::string Together(const std::string& One, const std::string& Other)
	{
		return "<data>" + One + Other + "</data>";
	}

	constexpr const char *AtTop = "//group[@name='top']", *Private = "//group[@string='Private']", *Lang = "//field[@name='lang']";
	constexpr const char *NewGroup = R"(<group string="New"><field name="city"/></group>)", *CityField = R"(<field name="city"/>)", *ZipField = R"(<field name="zip"/>)";
	FJsonDoc PrivateKept()
	{
		return KeepTo(ElementAt("group", "", 2), SystemRole());
	}

	// What an app makes of the form of a contact, and who sees what of it then.
	struct FCase
	{
		const char* Name;
		std::string Arch;    // of the app's view
		std::string Sellers; // what is shown to who has not the role
		std::string Ours;    // and to who has it
		std::string Unsure;  // what the administrator is told is hidden to be safe
	};

	// A card with this between a group everybody sees and another.
	std::string NamedCard(const std::string& Between)
	{
		return R"(<group name="top"><field name="name"/><field name="kind"/></group>)" + Between + R"(<group string="Open"><field name="vat"/></group><field name="lang"/>)";
	}
	// One whose group with a name is kept, and what keeps it.
	std::string ReachCard()
	{
		return NamedCard(R"(<group name="reach"><field name="email"/><field name="phone"/></group>)");
	}
	FJsonDoc ReachKept()
	{
		return FJsonDoc::array({KeepTo(ElementAt("group", "reach"), SystemRole())});
	}
	// Puts something in place of its kept group, and more into the group before.
	std::string InsteadOfReach(const std::string& There, const std::string& AtTheTop)
	{
		return Together(AtPlace("//group[@name='reach']", "replace", There), AtPlace(AtTop, "inside", AtTheTop));
	}

	void KeptThingTests()
	{
		Run("studio: a part that was added and one that is kept to a role both last while an app puts something before them", []
		{
			const FCardWorld World;
			World.Arrange(FJsonDoc::array({AddTo("field", "zip", "after", FieldAt("lang")), PrivateKept()}));
			CHECK_EQ(World.Both(), OpenOfCard() + " zip / " + AllOfCard() + " zip");
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace(AtTop, "before", NewGroup));
			CHECK_EQ(World.Both(), "[New] city " + OpenOfCard() + " zip / [New] city " + AllOfCard() + " zip");
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(World.Both(), OpenOfCard() + " zip / " + AllOfCard() + " zip");
		});

		Run("studio: a part without a name stays hidden whatever an app puts before, around, into and in place of it", []
		{
			const FCardWorld World;
			CHECK_EQ(World.Shown(World.Seller), AllOfCard());
			World.Arrange(FJsonDoc::array({PrivateKept()}));
			const std::string Layer = FCardWorld::OnlyLayer().Arch;
			const std::vector<FCase> Cases{
				{.Name = "a group before it", .Arch = AtPlace(AtTop, "before", NewGroup), .Sellers = "[New] city " + OpenOfCard(), .Ours = "[New] city " + AllOfCard(), .Unsure = ""},
				{.Name = "the group before it goes", .Arch = AtPlace(AtTop, "replace", ""), .Sellers = "[Open] vat lang", .Ours = "[Private] email phone [Open] vat lang", .Unsure = ""},
				{.Name = "a field put into it", .Arch = AtPlace("//field[@name='email']", "after", R"(<field name="city"/>)"), .Sellers = OpenOfCard(), .Ours = "name kind [Private] email city phone [Open] vat lang", .Unsure = ""},
				{.Name = "both", .Arch = Together(AtPlace(AtTop, "before", R"(<group string="New"><field name="zip"/></group>)"), AtPlace("//field[@name='email']", "after", R"(<field name="city"/>)")), .Sellers = "[New] zip " + OpenOfCard(), .Ours = "[New] zip name kind [Private] email city phone [Open] vat lang", .Unsure = ""},
				{.Name = "a field taken out of it", .Arch = AtPlace(Lang, "after", Taking("phone")), .Sellers = OpenOfCard(), .Ours = "name kind [Private] email [Open] vat lang phone", .Unsure = ""},
				{.Name = "a field of it shown a second time", .Arch = AtPlace(Lang, "after", R"(<group string="Extra"><field name="email"/><field name="city"/></group>)"), .Sellers = OpenOfCard() + " [Extra] city", .Ours = AllOfCard() + " [Extra] email city", .Unsure = ""},
				{.Name = "a field of it there a second time, for nobody", .Arch = AtPlace(Lang, "after", R"(<field name="email" invisible="1"/>)"), .Sellers = OpenOfCard(), .Ours = AllOfCard(), .Unsure = ""},
				{.Name = "two groups in place of it", .Arch = AtPlace(Private, "replace", R"(<group string="Mail"><field name="email"/><field name="city"/></group><group string="Calls"><field name="phone"/><field name="zip"/></group>)"), .Sellers = OpenOfCard(), .Ours = "name kind [Mail] email city [Calls] phone zip [Open] vat lang", .Unsure = "Mail, city, Calls, zip"},
				{.Name = "its fields in a group others see, and a new one with them", .Arch = Together(AtPlace(Private, "replace", ""), AtPlace(AtTop, "inside", R"(<field name="email"/><field name="phone"/><field name="city"/>)")), .Sellers = OpenOfCard(), .Ours = "name kind email phone city [Open] vat lang", .Unsure = "city"},
				{.Name = "something else in place of it", .Arch = AtPlace(Private, "replace", NewGroup), .Sellers = OpenOfCard(), .Ours = "name kind [New] city [Open] vat lang", .Unsure = "New, city"},
				{.Name = "nothing in place of it", .Arch = AtPlace(Private, "replace", ""), .Sellers = OpenOfCard(), .Ours = OpenOfCard(), .Unsure = ""},
				{.Name = "what others saw put into it", .Arch = AtPlace(Private, "inside", Taking("lang")), .Sellers = "name kind [Open] vat", .Ours = "name kind [Private] email phone lang [Open] vat", .Unsure = ""},
			};
			for (const FCase& Case : Cases)
			{
				const std::string Said = std::string(Case.Name) + ": ";
				const st_id Theirs = FCardWorld::AddView(World.Screen, Case.Arch);
				CHECK_EQ(Said + World.Both(), Said + Case.Sellers + " / " + Case.Ours);
				CHECK_EQ(Said + NamedIn(Notices()), Said + Case.Unsure);
				CHECK_EQ(Said + NamedIn(World.WorkOf(World.Ada, World.Screen)["unsure"].get<std::string>()), Said + Case.Unsure);
				FCardWorld::TakeAway("ir.ui.view", Theirs);
				CHECK_EQ(Said + World.Both(), Said + OpenOfCard() + " / " + AllOfCard());
				CHECK_EQ(Said + World.OnlyLayer().Arch, Said + Layer);
				CHECK_EQ(Said + Notices(), Said);
			}
		});

		Run("studio: what an app put into a kept part stays hidden where it goes then, until somebody publishes without that", []
		{
			const FCardWorld World;
			World.Arrange(FJsonDoc::array({PrivateKept()}));
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace("//field[@name='email']", "after", R"(<field name="city"/>)"));
			CHECK_EQ(World.Both(), OpenOfCard() + " / name kind [Private] email city phone [Open] vat lang");
			CHECK_EQ(Notices(), std::string());
			FCardWorld::Rewrite(Theirs, AtPlace(Lang, "after", R"(<field name="city"/>)"));
			CHECK_EQ(World.Both(), OpenOfCard() + " / " + AllOfCard() + " city");
			CHECK_EQ(NamedIn(Notices()), "city");
			World.Arrange(FJsonDoc::array({PrivateKept()}), 1);
			CHECK_EQ(World.Both(), OpenOfCard() + " city / " + AllOfCard() + " city");
			CHECK_EQ(Notices(), std::string());
		});

		Run("studio: where only a group with a name is gone, what was in it stays hidden wherever it is now, and nothing else is", []
		{
			const FCardWorld World(ReachCard());
			World.Arrange(ReachKept());
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email phone [Open] vat lang");
			const auto Anew = [](const std::string& Sheet)
			{ return AtPlace("//sheet", "replace", "<sheet>" + Sheet + "</sheet>"); };
			const std::vector<FCase> Cases{
				{.Name = "laid out anew", .Arch = Anew(R"(<group name="who" string="Who"><field name="name"/><field name="city" string="Town"/><button name="action_new_order" type="object" string="Call"/></group><notebook><page name="rest" string="Rest"><field name="kind"/><group><field name="phone"/><field name="email"/></group><field name="vat"/><field name="lang"/><field name="street"/></page></notebook>)"), .Sellers = "[Who] name city [Call] [Rest] kind vat lang street", .Ours = "[Who] name city [Call] [Rest] kind phone email vat lang street", .Unsure = ""},
				{.Name = "its fields among others", .Arch = InsteadOfReach("", R"(<field name="email"/><field name="city"/><field name="phone"/>)"), .Sellers = "name kind city [Open] vat lang", .Ours = "name kind email city phone [Open] vat lang", .Unsure = ""},
				{.Name = "a field of it twice", .Arch = InsteadOfReach(R"(<group string="More"><field name="phone"/><field name="vat"/></group>)", R"(<field name="email"/><field name="phone"/><field name="zip"/>)"), .Sellers = "name kind zip [More] vat [Open] vat lang", .Ours = "name kind email phone zip [More] phone vat [Open] vat lang", .Unsure = ""},
				{.Name = "a field of it called otherwise", .Arch = InsteadOfReach("", R"(<field name="street"/><field name="phone"/>)"), .Sellers = "name kind [Open] vat lang", .Ours = "name kind street phone [Open] vat lang", .Unsure = "street"},
				{.Name = "a field of it in a list", .Arch = InsteadOfReach(R"(<field name="child_ids"><list><field name="email"/></list></field>)", R"(<field name="phone"/><field name="zip"/>)"), .Sellers = "name kind [Open] vat lang", .Ours = "name kind phone zip child_ids [Open] vat lang", .Unsure = "zip, child_ids, email"},
				{.Name = "another group in place of it", .Arch = InsteadOfReach(R"(<group name="contact" string="Contact"><field name="email"/><field name="phone"/><field name="city"/></group><field name="zip"/>)", ""), .Sellers = "name kind zip [Open] vat lang", .Ours = "name kind [Contact] email phone city zip [Open] vat lang", .Unsure = "Contact, city"},
				{.Name = "a heading that may be its title", .Arch = InsteadOfReach(R"(<separator string="Contact"/><group string="Empty"/>)", R"(<field name="email"/><field name="phone"/><field name="zip"/>)"), .Sellers = "name kind zip [Open] vat lang", .Ours = "name kind email phone zip [Contact] [Empty] [Open] vat lang", .Unsure = "Contact, Empty"},
			};
			for (const FCase& Case : Cases)
			{
				const std::string Said = std::string(Case.Name) + ": ";
				const st_id Theirs = FCardWorld::AddView(World.Screen, Case.Arch);
				CHECK_EQ(Said + World.Both(), Said + Case.Sellers + " / " + Case.Ours);
				const std::string Told = World.WorkOf(World.Ada, World.Screen)["unsure"].get<std::string>();
				CHECK_EQ(Said + (Has(Told, "To be safe") ? NamedIn(Told) : std::string()), Said + Case.Unsure);
				CHECK_EQ(Said + LostIn(Told), Said + "Reach");
				FCardWorld::TakeAway("ir.ui.view", Theirs);
				CHECK_EQ(Said + World.Both(), Said + "name kind [Open] vat lang / name kind email phone [Open] vat lang");
				CHECK_EQ(Said + Notices(), Said); // and what came with it is forgotten once that is saved
			}
		});

		Run("studio: what was hidden only to be safe is there for everybody once what was missing is back", []
		{
			// The field may be the other one that was kept, by itself or in a frame without words.
			for (const std::string Zip : {R"(<field name="zip"/>)", R"(<group><field name="zip"/></group>)"})
			{
				const FCardWorld World(ReachCard());
				World.Arrange(ReachKept());
				const st_id Theirs = FCardWorld::AddView(World.Screen, InsteadOfReach("", R"(<field name="phone"/>)" + Zip));
				CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind phone zip [Open] vat lang");
				FCardWorld::Rewrite(Theirs, AtPlace(Lang, "after", R"(<field name="zip"/>)"));
				CHECK_EQ(World.Both(), "name kind [Open] vat lang zip / name kind email phone [Open] vat lang zip");
			}
		});

		Run("studio: where only a group with a name is gone from a search, a new filter is there for everybody", []
		{
			const FStudioWorld World;
			const st_id Search = FStudioWorld::AddOf("search", 0, R"(<search><group name="reach"><filter name="mail" string="Mail" domain="[('email', '!=', False)]"/></group><filter name="calls" string="Calls" domain="[('phone', '!=', False)]"/></search>)");
			CHECK_EQ(World.Publish(World.Admin, ReachKept(), 0, "", Search), 1);
			FStudioWorld::AddOf("search", Search, R"(<xpath expr="//group" position="replace"><filter name="mail" string="Mail" domain="[('email', '!=', False)]"/><filter name="taxed" string="Taxed" domain="[('vat', '!=', False)]"/></xpath>)");
			const std::string Arch = FStudioWorld::ScreenOf(World.Seller, "res.partner", "search");
			CHECK(!Has(Arch, "\"Mail\"") && Has(Arch, "\"Taxed\"") && Has(Arch, "\"Calls\""));
		});

		Run("studio: what is new stays hidden while a button, words or anything else of a kept group that is gone is not there", []
		{
			struct FLeft
			{
				const char* Name;
				std::string Before, After; // what was in the kept part, and what an app puts there instead of all of it
				bool bKnown;               // whether that is sure to be all of it
			};
			const std::string Mail = R"(<field name="email"/>)", Button = R"(<button name="action_new_order" type="object" string="Call"/>)", Words = R"(<separator string="Margin"/>)";
			const auto Within = [](const char* Tag, const std::string& What)
			{ return "<" + std::string(Tag) + R"( name="reach">)" + What + "</" + Tag + ">"; };
			const std::vector<FLeft> Cases{
				{.Name = "all there", .Before = Within("group", Mail + Button + Words), .After = Mail + Button + Words, .bKnown = true},
				{.Name = "a button called otherwise", .Before = Within("group", Mail + Button), .After = Mail + R"(<button name="action_new_order" type="object" string="Phone"/>)", .bKnown = false},
				{.Name = "no button", .Before = Within("group", Mail + Button), .After = Mail, .bKnown = false},
				{.Name = "other words", .Before = Within("group", Mail + Words), .After = Mail + R"(<separator string="Profit"/>)", .bKnown = false},
				{.Name = "no words", .Before = Within("group", Mail + Words), .After = Mail, .bKnown = false},
				{.Name = "no field", .Before = Within("group", Mail), .After = "", .bKnown = false},
				{.Name = "a group with nothing in it", .Before = Within("group", ""), .After = R"(<separator string="Its title once"/>)", .bKnown = true},
				{.Name = "a set of tabs", .Before = Within("notebook", R"(<page name="one">)" + Mail + "</page>"), .After = Mail, .bKnown = true},
				{.Name = "a tab without a name", .Before = Within("notebook", R"(<page string="One">)" + Mail + "</page>"), .After = Mail, .bKnown = false},
				{.Name = "an app's own HTML, which can say something itself", .Before = Within("div", Mail), .After = Mail, .bKnown = false},
			};
			for (const FLeft& Case : Cases)
			{
				const FCardWorld World(NamedCard(Case.Before));
				World.Arrange(FJsonDoc::array({KeepTo(ElementAt(Has(Case.Before, "<div") ? "div" : Has(Case.Before, "<notebook") ? "notebook"
				                                                                                                                 : "group",
				                                                "reach"),
				                                      SystemRole())}));
				FCardWorld::AddView(World.Screen, AtPlace("//*[@name='reach']", "replace", Case.After + R"(<field name="zip"/>)"));
				CHECK_EQ(std::string(Case.Name) + ": " + World.Shown(World.Seller), std::string(Case.Name) + ": name kind " + (Case.bKnown ? "zip " : "") + "[Open] vat lang");
			}
		});

		Run("studio: a frame without words stays hidden with all that is in it, what is new in it too, and that is said", []
		{
			const FCardWorld World(R"(<group><field name="name"/></group><group><field name="email"/><field name="phone"/></group><field name="lang"/>)");
			World.Arrange(FJsonDoc::array({PrivateKept()}));
			CHECK_EQ(World.Both(), "name lang / name email phone lang");
			FCardWorld::AddView(World.Screen, Together(AtPlace("//group[1]", "before", NewGroup), AtPlace("//field[@name='phone']", "after", R"(<field name="zip"/>)")));
			CHECK_EQ(World.Both(), "[New] city name lang / [New] city name email phone zip lang");
			CHECK_EQ(NamedIn(Notices()), "zip");
			CHECK_EQ(World.WorkOf(World.Ada, World.Screen)["content"], FJsonDoc::array({KeepTo(ElementAt("group", "", 3), SystemRole())}));
		});

		Run("studio: of the same thing twice, kept once, each is as it was until one comes or goes, and then all are kept", []
		{
			const std::string Note = R"(<separator string="Note"/>)";
			const FCardWorld World(R"(<group name="left"><separator string="Note"/><field name="name"/></group><group name="right"><separator string="Note"/><field name="vat"/></group>)");
			World.Arrange(FJsonDoc::array({KeepTo(ElementAt("separator", "", 2), SystemRole())}));
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace("//group[1]", "before", R"(<separator string="Hello"/>)"));
			CHECK_EQ(World.Shown(World.Seller), "[Hello] [Note] name vat");
			CHECK_EQ(World.Shown(World.Ada), "[Hello] [Note] name [Note] vat");
			FCardWorld::Rewrite(Theirs, AtPlace("//field[@name='name']", "after", R"(<field name="city"/>)"));
			CHECK_EQ(World.Both(), "[Note] name city vat / [Note] name city [Note] vat");
			CHECK_EQ(Notices(), std::string());
			FCardWorld::Rewrite(Theirs, AtPlace("//field[@name='vat']", "after", Note));
			CHECK_EQ(World.Both(), "name vat / [Note] name [Note] vat [Note]");
			CHECK_EQ(NamedIn(Notices()), "Note, Note, Note");
			// Gone from there, it may be the one that is left, or new words.
			FCardWorld::Rewrite(Theirs, AtPlace("//group[@name='right']/separator", "replace", R"(<separator string="Remark"/>)"));
			CHECK_EQ(World.Both(), "name vat / [Note] name [Remark] vat");
		});

		Run("studio: while something kept is not on the screen, one more of what everybody saw may be it", []
		{
			const FCardWorld World(R"(<field name="name"/><separator string="Note"/><separator string="Secret"/><field name="lang"/>)");
			World.Arrange(FJsonDoc::array({KeepTo(ElementAt("separator", "", 2), SystemRole())}));
			CHECK_EQ(World.Both(), "name [Note] lang / name [Note] [Secret] lang");
			const st_id Theirs = FCardWorld::AddView(World.Screen, CallingIt("//separator[@string='Secret']", "Note"));
			CHECK_EQ(World.Both(), "name lang / name [Note] [Note] lang");
			CHECK_EQ(NamedIn(Notices()), "Note, Note");
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			FCardWorld::AddView(World.Screen, AtPlace(Lang, "after", R"(<separator string="Note"/>)"));
			CHECK_EQ(World.Both(), "name [Note] lang [Note] / name [Note] [Secret] lang [Note]");
		});

		Run("studio: of two buttons that do the same, the kept one stays hidden and the words typed for one never show on the other", []
		{
			const FCardWorld World(R"(<field name="name"/><button name="action_new_order" type="object" string="Cancel"/><button name="action_new_order" type="object" string="Discard"/><field name="lang"/>)");
			const std::string Swapped = AtPlace("//button[@string='Cancel']", "before", R"(<xpath expr="//button[@string='Discard']" position="move"/>)");
			World.Arrange(FJsonDoc::array({KeepTo(ElementAt("button", "action_new_order", 2), SystemRole())}));
			const st_id Theirs = FCardWorld::AddView(World.Screen, Swapped);
			CHECK_EQ(World.Both(), "name [Cancel] lang / name [Discard] [Cancel] lang");
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			const FJsonDoc First = ElementAt("button", "action_new_order", 1);
			World.Arrange(FJsonDoc::array({KeepTo(First, SystemRole()), SetAttribute(First, "string", "Our price")}), 1);
			CHECK_EQ(World.Both(), "name [Discard] lang / name [Our price] [Discard] lang");
			FCardWorld::AddView(World.Screen, Swapped);
			CHECK_EQ(World.Both(), "name [Discard] lang / name [Discard] [Cancel] lang");
		});

		Run("studio: the second field of a name stays hidden when an app puts another one of it before", []
		{
			const std::string Column = R"(<field name="child_ids"><list><field name="email"/></list></field>)";
			const FCardWorld World(R"(<field name="name"/>)" + Column + R"(<field name="email"/><field name="lang"/>)");
			const FJsonDoc Own = ElementAt("field", "email", 2);
			World.Arrange(FJsonDoc::array({SetAttribute(Own, "string", "Private mail"), KeepTo(Own, SystemRole())}));
			CHECK_EQ(World.Both(), "name child_ids lang / name child_ids email lang");
			FCardWorld::AddView(World.Screen, AtPlace("//field[@name='name']", "after", Column));
			CHECK_EQ(World.Both(), "name child_ids child_ids lang / name child_ids child_ids email lang");
			CHECK(!Has(World.ScreenOf(World.Seller), "Private mail"));
			CHECK_EQ(World.WorkOf(World.Ada, World.Screen)["content"], FJsonDoc::array({KeepTo(ElementAt("field", "email", 3), SystemRole())}));
		});

		Run("studio: the title typed for a kept group without words is gone once an app puts into it what everybody sees", []
		{
			const FCardWorld World(R"(<group><field name="name"/></group><group><field name="email"/></group><field name="lang"/>)");
			World.Arrange(FJsonDoc::array({SetAttribute(ElementAt("group", "", 2), "string", "Our margin"), PrivateKept()}));
			CHECK_EQ(World.Both(), "name lang / name [Our margin] email lang");
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace("//field[@name='email']", "after", Taking("lang")));
			CHECK_EQ(World.Both(), "name lang / name email lang");
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(World.Both(), "name lang / name [Our margin] email lang");
		});

		Run("studio: an app's change of a board with a thousand changes is made, and keeps each part of its cards", []
		{
			const FStudioWorld World;
			const st_id Board = FStudioWorld::AddOf("kanban", 0, R"(<kanban><card><div><field name="email"/><field name="phone"/></div><field name="name"/><field name="lang"/></card></kanban>)");
			FJsonDoc Changes(size_t{999}, SetAttribute(FieldAt("lang"), "string", "Speaks"));
			Changes.push_back(KeepTo(ElementAt("div"), SystemRole()));
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", Board), 1);
			FStudioWorld::AddOf("kanban", Board, AtPlace(Lang, "after", Taking("email")));
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller, "res.partner", "kanban")).FieldCount(), 0);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Ada, "res.partner", "kanban")).FieldCount(), 4);
		});

		Run("studio: a view that changes another screen from now on, or none, leaves what was kept on the first one hidden", []
		{
			const FCardWorld World;
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace("//group[1]", "before", NewGroup));
			World.Arrange(FJsonDoc::array({KeepTo(ElementAt("group", "", 3), SystemRole())}));
			const std::string With = "[New] city " + OpenOfCard() + " / [New] city " + AllOfCard();
			const std::string Alone = OpenOfCard() + " / " + AllOfCard();
			CHECK_EQ(World.Both(), With);
			FCardWorld::Rewrite(Theirs, "inherit_id", FValue::Ref(World.Form));
			CHECK_EQ(World.Both(), Alone);
			FCardWorld::Rewrite(Theirs, "inherit_id", FValue::Ref(World.Screen));
			CHECK_EQ(World.Both(), With);
			FCardWorld::Rewrite(Theirs, "mode", "primary");
			CHECK_EQ(World.Both(), Alone);
		});

		Run("studio: what is kept to two lists of roles is for who has one of each, also where an app moved it to", []
		{
			const FCardWorld World;
			const st_id Role = MakeNight();
			World.Arrange(FJsonDoc::array({PrivateKept(), KeepTo(FieldAt("email"), NightRole())}));
			FCardWorld::AddView(World.Screen, Together(AtPlace(AtTop, "before", NewGroup), AtPlace(Lang, "after", Taking("email"))));
			CHECK_EQ(World.Both(), "[New] city " + OpenOfCard() + " / [New] city name kind [Private] phone [Open] vat lang");
			AsSystem([&](FEnv& Env)
			{
				for (const char* Login : {"ada", "sal"})
				{
					Base::Write(Base::Search(Env["res.users"], {{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				}
				Env.Commit();
			});
			CHECK_EQ(World.Both(), "[New] city " + OpenOfCard() + " / [New] city name kind [Private] phone [Open] vat lang email");
		});

		Run("studio: what an app moves from a part kept to one role into one kept to another is for who has both, and that is told", []
		{
			const FCardWorld World;
			MakeNight();
			World.Arrange(FJsonDoc::array({PrivateKept(), KeepTo(ElementAt("group", "", 3), NightRole())}));
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace("//field[@name='vat']", "after", CityField));
			CHECK_EQ(World.Both(), "name kind lang / name kind [Private] email phone lang");
			CHECK_EQ(Notices(), std::string());
			FCardWorld::Rewrite(Theirs, Together(AtPlace(AtTop, "before", ZipField), AtPlace("//field[@name='email']", "after", CityField)));
			CHECK_EQ(World.Both(), "zip name kind lang / zip name kind [Private] email phone lang");
			CHECK_EQ(NamedIn(Notices()), "city");
		});

		Run("studio: what is hidden from everybody by its number stays so, and words typed for one part never show on another", []
		{
			const FCardWorld World(R"(<separator string="Terms"/><field name="name"/><separator string="Bank"/><field name="vat"/><field name="lang"/>)");
			World.Arrange(FJsonDoc::array({SetAttribute(ElementAt("separator", "", 1), "invisible", "1"), SetAttribute(ElementAt("separator", "", 2), "string", "Our margin"), KeepTo(ElementAt("separator", "", 2), SystemRole())}));
			CHECK_EQ(World.Both(), "name vat lang / name [Our margin] vat lang");
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace("//separator[1]", "before", R"(<separator string="Hello"/>)"));
			CHECK_EQ(World.Both(), "[Hello] name vat lang / [Hello] name [Bank] vat lang");
			CHECK_EQ(LostIn(Notices()), "Our margin");
			CHECK_EQ(LostIn(World.WorkOf(World.Ada, World.Screen)["unsure"].get<std::string>()), "Our margin");
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(World.Both(), "name vat lang / name [Our margin] vat lang");
		});

		Run("studio: a filter taken off by its number stays off when an app puts another one before it", []
		{
			const FStudioWorld World;
			const auto Shown = [&]
			{
				const std::string Arch = FStudioWorld::ScreenOf(World.Seller, "res.partner", "search");
				pugi::xml_document Document;
				CHECK(Document.load_buffer(Arch.data(), Arch.size()));
				std::string Out;
				for (const pugi::xpath_node& One : Document.select_nodes("//filter[not(@invisible='1')]"))
				{
					Out += std::string(One.node().attribute("string").value()) + " ";
				}
				return Out;
			};
			const st_id Search = FStudioWorld::AddOf("search", 0, R"(<search><filter string="Mail" domain="[('email', '!=', False)]"/><filter string="Taxed" domain="[('vat', '!=', False)]"/><filter string="Calls" domain="[('phone', '!=', False)]"/></search>)");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({FJsonDoc{{"do", "remove"}, {"what", ElementAt("filter", "", 2)}}}), 0, "", Search), 1);
			CHECK_EQ(Shown(), "Mail Calls ");
			const st_id Theirs = FStudioWorld::AddOf("search", Search, R"(<xpath expr="(//filter)[1]" position="before"><filter string="Speaks" domain="[('lang', '!=', False)]"/></xpath>)");
			CHECK_EQ(Shown(), "Speaks Mail Calls ");
			FStudioWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(Shown(), "Mail Calls ");
		});

		Run("studio: what went with its app while others published is kept when it comes back, and is not looked for meanwhile", []
		{
			const FCardWorld World;
			const std::string Theirs = AtPlace(AtTop, "before", R"(<group string="Margin"><field name="city"/></group>)");
			const st_id First = FCardWorld::AddView(World.Screen, Theirs);
			World.Arrange(FJsonDoc::array({KeepTo(ElementAt("group", "", 1), SystemRole())}));
			FCardWorld::TakeAway("ir.ui.view", First);
			CHECK_EQ(World.Both(), AllOfCard() + " / " + AllOfCard());
			World.Arrange(FJsonDoc::array({SetAttribute(FieldAt("lang"), "string", "Speaks")}), 1);
			const st_id Other = FCardWorld::AddView(World.Screen, AtPlace(Lang, "after", R"(<field name="zip"/>)"));
			CHECK_EQ(World.Both(), AllOfCard() + " zip / " + AllOfCard() + " zip");
			FCardWorld::TakeAway("ir.ui.view", Other);
			FCardWorld::AddView(World.Screen, Theirs);
			CHECK_EQ(World.Both(), AllOfCard() + " / [Margin] city " + AllOfCard());
			// Shown to everybody on purpose, it stays that.
			World.Arrange(FJsonDoc::array(), 2);
			CHECK_EQ(World.Shown(World.Seller), "[Margin] city " + AllOfCard());
		});

		Run("studio: an app's own field stays hidden in the kept group it was put into, through two uninstalls and installs", []
		{
			const FStudioWorld World;
			FStudioWorld::AddView(World.Form, R"(<xpath expr="//sheet" position="inside"><notebook><page name="private" string="Private"><separator string="Ours"/></page></notebook></xpath>)");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(ElementAt("notebook", "", 2), SystemRole())}), 0), 1); // the first is sale's
			const Server::FHeaders Cas = World.Colleague();                                                                    // still works here when the roles of sale are gone
			const auto Seen = [&]
			{ return std::string(FReadScreen(FStudioWorld::ScreenOf(Cas)).Element("private", "page").empty() ? "hidden" : "shown") + ", " + (FReadScreen(FStudioWorld::ScreenOf(World.Ada)).Element("private", "page").empty() ? "hidden" : "shown"); };
			std::string Why;
			for (int Time = 0; Time < 2; ++Time)
			{
				CHECK_EQ(Seen(), "hidden, shown");
				CHECK(Has(World.OnlyLayer().Arch, "(//notebook)[2]"));
				CHECK(Host::Uninstall("sale", Why));
				CHECK_EQ(Why, std::string());
				CHECK_EQ(Seen(), "hidden, shown");
				CHECK(Has(World.OnlyLayer().Arch, "(//notebook)[1]") && Notices().empty());
				CHECK(Install({"sale"}, &Why));
				CHECK_EQ(Why, std::string());
			}
			CHECK_EQ(Seen(), "hidden, shown");
		});

		Run("studio: a part kept to a role that is gone stays hidden when an app moves it, whoever publishes the rest", []
		{
			const FCardWorld World;
			const st_id Role = MakeNight();
			World.Arrange(FJsonDoc::array({KeepTo(ElementAt("group", "", 2), NightRole())}));
			FCardWorld::TakeAway("res.groups", Role);
			FCardWorld::AddView(World.Screen, AtPlace(Lang, "after", Taking("phone")));
			CHECK_EQ(World.Both(), OpenOfCard() + " / " + OpenOfCard());
			const FJsonDoc Content = World.WorkOf(World.Ada, World.Screen)["content"];
			CHECK_EQ(Content, FJsonDoc::array({KeepTo(ElementAt("group", "", 2), NightRole()), KeepTo(FieldAt("phone"), NightRole())}));
			CHECK_EQ(World.Publish(World.Ada, Content, 1, "", World.Screen), 2);
			CHECK_EQ(World.Both(), OpenOfCard() + " / " + OpenOfCard());
			CHECK_EQ(World.Keep(World.Ada, FJsonDoc::array({KeepTo(FieldAt("vat"), NightRole())}).dump(), 2, World.Screen).Error(), "There is no role 'own.night'.");
		});

		Run("studio: where more would have to be kept than an arrangement holds, the whole screen is", []
		{
			const FCardWorld World;
			FJsonDoc Changes(size_t{999}, SetAttribute(FieldAt("lang"), "string", "Speaks"));
			Changes.push_back(PrivateKept());
			World.Arrange(Changes);
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace(Lang, "after", Taking("phone")));
			CHECK_EQ(World.Both(), " / name kind [Private] email [Open] vat lang phone");
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(World.Both(), OpenOfCard() + " / " + AllOfCard());
		});

		Run("studio: a screen made out of an arranged one is arranged after it, when an app comes back", []
		{
			const FCardWorld World;
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace(AtTop, "before", R"(<group name="theirs"><field name="city"/></group>)"));
			const FJsonDoc Own = ElementAt("group", "studio_own");
			World.Arrange(FJsonDoc::array({AddTo("group", "studio_own", "before", ElementAt("group", "theirs")), MoveTo(FieldAt("lang"), "inside", Own)}));
			const st_id Made = FCardWorld::AddView(World.Screen, "<data/>", "primary", "res.partner", 0); // which people get now
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(ElementAt("group", "", 4), SystemRole())}), 0, "", Made), 1);
			const std::string Before = "lang city name kind [Open] vat";
			CHECK_EQ(World.Shown(World.Seller), Before);
			FCardWorld::Rewrite(Theirs, "active", false);
			CHECK_EQ(World.Shown(World.Seller), OpenOfCard());
			FCardWorld::Rewrite(Theirs, "active", true);
			CHECK_EQ(World.Both(), Before + " / lang city name kind [Private] email phone [Open] vat");
		});
	}

	// Marks what Studio told as seen to.
	void SeeToNotices()
	{
		AsSystem([](FEnv& Env)
		{
			Base::Write(Base::Search(Env["ir.notice"], {{.Field = "kind", .OperatorCode = ST_EQ, .Value = "studio"}}), Env.Vals({{"done", true}}));
			Env.Commit();
		});
	}

	// How many notices there are, and how many of them somebody has seen to: "1, 0". By what they are about: without Studio its
	// kind of notice is no choice any more that could be asked for.
	std::string NoticesThere()
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			const FDomain Ours{{.Field = "key", .OperatorCode = ST_LIKE, .Value = "ir.ui.view,"}};
			Out = std::to_string(Base::SearchCount(Env["ir.notice"], Ours)) + ", " + std::to_string(Base::SearchCount(Env["ir.notice"], Ours && FDomain{{.Field = "done", .OperatorCode = ST_EQ, .Value = true}}));
		});
		return Out;
	}

	// The same once what is due has run.
	std::string NoticeCount()
	{
		RunWhatIsDue();
		return NoticesThere();
	}

	// How often the action that tells is there, and how often it was asked to run: "1, 0".
	std::string TellingActions()
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Actions = Base::Search(Env["ir.cron"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "studio.screen"}});
			Out = std::to_string(Actions.Num()) + ", " + std::to_string(Base::SearchCount(Env["ir.cron.trigger"], FDomain{{.Field = "cron_id.model", .OperatorCode = ST_EQ, .Value = "studio.screen"}}));
		});
		return Out;
	}

	// The form of a card with these fields in its kept group, or without that group where there are none, and these in the first one.
	std::string FormWithin(const std::string& Reach, const std::string& AtTheTop = "", const std::string& AtTheEnd = "")
	{
		const std::string Kept = Reach.empty() ? std::string() : R"(<group name="reach">)" + Reach + "</group>";
		return R"(<form><sheet><group name="top"><field name="name"/><field name="kind"/>)" + AtTheTop + "</group>" + Kept + R"(<group string="Open"><field name="vat"/></group><field name="lang"/>)" + AtTheEnd + "</sheet></form>";
	}
	constexpr const char *Mailed = R"(<field name="email"/><field name="phone"/>)", *MailedInCity = R"(<field name="email"/><field name="city"/><field name="phone"/>)";

	// A card whose group of how to reach somebody is kept to a role, which an app writes anew with each update.
	struct FUpdatedCard : FCardWorld
	{
		FUpdatedCard() noexcept(false)
			: FCardWorld(ReachCard())
		{
			Arrange(ReachKept());
			CHECK_EQ(Both(), "name kind [Open] vat lang / name kind email phone [Open] vat lang");
		}
		FUpdatedCard(const FUpdatedCard&) = delete;
		FUpdatedCard& operator=(const FUpdatedCard&) = delete;
		FUpdatedCard(FUpdatedCard&&) = delete;
		FUpdatedCard& operator=(FUpdatedCard&&) = delete;
		~FUpdatedCard() = default;

		// `bSettled`: the scheduled action runs after it, before anything else is done.
		void Update(const std::string& Arch, bool bSettled = false) const
		{
			Rewrite(Screen, Arch);
			if (bSettled)
			{
				RunWhatIsDue();
			}
		}
	};

	void CameSinceTests()
	{
		Run("studio: a field an update puts into a kept group stays kept when the next one lays the fields of the group loose", []
		{
			for (const bool bSettled : {false, true})
			{
				const FUpdatedCard World;
				World.Update(FormWithin(MailedInCity), bSettled);
				CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email city phone [Open] vat lang");
				World.Update(FormWithin("", MailedInCity), bSettled);
				CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email city phone [Open] vat lang");
				// Nobody has said so of it.
				CHECK_EQ(NamedIn(World.WorkOf(World.Ada, World.Screen)["unsure"].get<std::string>()), "city");
				World.Update(FormWithin("", MailedInCity, ZipField), bSettled); // while each thing of the group is there, what is new is open
				CHECK_EQ(World.Both(), "name kind [Open] vat lang zip / name kind email city phone [Open] vat lang zip");
				World.Update(FormWithin(MailedInCity), bSettled);
				CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email city phone [Open] vat lang");
				World.Update(FormWithin(Mailed, CityField), bSettled); // out of the group, which stays
				CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind city email phone [Open] vat lang");
			}
		});

		Run("studio: a field an update puts into a kept group stays kept too where the group goes with all of it and comes back loose", []
		{
			const FUpdatedCard World;
			World.Update(FormWithin(MailedInCity));
			World.Update(FormWithin(""), true);
			World.Update(FormWithin("", MailedInCity), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email city phone [Open] vat lang");
			// The same where somebody published the screen while all of it was away.
			World.Update(FormWithin(""), true);
			World.Arrange(FJsonDoc::array({SetAttribute(FieldAt("lang"), "string", "Speaks")}), 1);
			World.Update(FormWithin("", MailedInCity), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email city phone [Open] vat lang");
		});

		Run("studio: a field an update puts into a kept group stays kept too where the screen was published while the group was away", []
		{
			const FUpdatedCard World;
			World.Update(FormWithin(""), true);
			World.Arrange(FJsonDoc::array({SetAttribute(FieldAt("lang"), "string", "Speaks")}), 1); // it knows the group only as gone
			World.Update(FormWithin(MailedInCity), true);
			World.Update(FormWithin(""), true);
			World.Update(FormWithin("", MailedInCity), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email city phone [Open] vat lang");
			World.Update(FormWithin(MailedInCity), true);
			World.Update(FormWithin(Mailed), true); // it goes while all that was away is there
			World.Update(FormWithin(Mailed, "", ZipField), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang zip / name kind email phone [Open] vat lang zip");
		});

		Run("studio: what came into a kept group and went again hides nothing new either where something kept before is gone for good", []
		{
			const FUpdatedCard World;
			const std::string OnlyMail = R"(<field name="email"/>)";
			World.Update(FormWithin(OnlyMail), true);
			World.Arrange(ReachKept(), 1); // the phone is known only as gone
			World.Update(FormWithin(OnlyMail + CityField), true);
			World.Update(FormWithin(OnlyMail), true);
			World.Update(FormWithin(OnlyMail, "", ZipField), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang zip / name kind email [Open] vat lang zip");
			CHECK(!Has(World.WorkOf(World.Ada, World.Screen)["unsure"].get<std::string>(), "To be safe"));
		});

		Run("studio: what is new round something that came into a kept group stays kept with it, and is told each time until somebody publishes", []
		{
			const FUpdatedCard World;
			const std::string Heading = R"(<separator string="Reach"/>)";
			const auto Told = [&]
			{ return World.WorkOf(World.Ada, World.Screen)["unsure"].get<std::string>(); };
			World.Update(FormWithin(MailedInCity + Heading), true);
			World.Update(FormWithin("", MailedInCity + Heading), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email city phone [Reach] [Open] vat lang");
			CHECK_EQ(NamedIn(Told()), "city, Reach");
			World.Update(FormWithin("", Mailed + Heading + R"(<group string="Contact"><field name="city"/><field name="zip"/></group>)"), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email phone [Reach] [Contact] city zip [Open] vat lang");
			CHECK_EQ(NamedIn(Told()), "Reach, Contact, city, zip");
			World.Update(FormWithin(MailedInCity + Heading, ZipField), true); // it came into a part that was kept, so it is no guess
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind zip email city phone [Reach] [Open] vat lang");
			CHECK_EQ(NamedIn(Told()), "zip");
		});

		Run("studio: what an update puts into a group that came into a kept one before stays kept, also where that group and then the field go out of it", []
		{
			const FUpdatedCard World;
			const auto Extra = [](const std::string& Fields)
			{ return R"(<group string="Extra">)" + Fields + "</group>"; };
			World.Update(FormWithin(Mailed + Extra(CityField)), true);
			World.Update(FormWithin(Mailed, "", Extra(std::string(CityField) + ZipField)), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email phone [Open] vat lang [Extra] city zip");
			World.Update(FormWithin(Mailed, "", Extra(CityField) + ZipField), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email phone [Open] vat lang [Extra] city zip");
		});

		Run("studio: a field an update puts into a kept group and into the open is open, wherever it goes", []
		{
			const FUpdatedCard World;
			World.Update(FormWithin(MailedInCity, "", CityField));
			CHECK_EQ(World.Both(), "name kind [Open] vat lang city / name kind email city phone [Open] vat lang city");
			World.Update(FormWithin("", MailedInCity));
			CHECK_EQ(World.Both(), "name kind city [Open] vat lang / name kind email city phone [Open] vat lang");
		});

		Run("studio: a field that was hidden only as it might be what was missing is open once that is back", []
		{
			const FUpdatedCard World;
			World.Update(FormWithin("", R"(<field name="email"/><field name="city"/>)"), true); // the phone is missing
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email city [Open] vat lang");
			World.Update(FormWithin(Mailed, CityField), true);
			CHECK_EQ(World.Both(), "name kind city [Open] vat lang / name kind city email phone [Open] vat lang");
		});

		Run("studio: a heading that was hidden only as it might be the title of a kept group is open once that is back", []
		{
			const FUpdatedCard World;
			const std::string Heading = R"(<separator string="Reach"/>)";
			World.Update(FormWithin("", Mailed + Heading), true); // only the group is missing
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email phone [Reach] [Open] vat lang");
			World.Update(FormWithin(Mailed, Heading), true);
			CHECK_EQ(World.Both(), "name kind [Reach] [Open] vat lang / name kind [Reach] email phone [Open] vat lang");
		});

		Run("studio: what came into a kept group is kept as whoever publishes next says", []
		{
			const FUpdatedCard World;
			World.Update(FormWithin(MailedInCity));
			World.Arrange(FJsonDoc::array(), 1);
			World.Update(FormWithin("", MailedInCity), true);
			CHECK_EQ(World.Both(), "name kind email city phone [Open] vat lang / name kind email city phone [Open] vat lang");
			World.Update(FormWithin(MailedInCity), true);
			World.Arrange(ReachKept(), 2);
			World.Update(FormWithin("", MailedInCity), true);
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email city phone [Open] vat lang");
		});

		Run("studio: what came into a kept group and went again hides nothing new once that is saved, and until then it does", []
		{
			const FUpdatedCard World;
			World.Update(FormWithin(MailedInCity), true);
			CHECK_EQ(TellingActions(), "1, 0"); // it does not ask for itself again
			World.Update(FormWithin(Mailed));
			World.Update(FormWithin(Mailed, "", ZipField));
			CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email phone [Open] vat lang zip");
			RunWhatIsDue();
			CHECK_EQ(World.Both(), "name kind [Open] vat lang zip / name kind email phone [Open] vat lang zip");
			World.Update(FormWithin(Mailed));
			CHECK_EQ(TellingActions(), "1, 0");                // nothing to tell, and nothing to forget
			World.Update(FormWithin(Mailed, CityField), true); // it is new again, and open
			CHECK_EQ(World.Both(), "name kind city [Open] vat lang / name kind city email phone [Open] vat lang");
		});

		Run("studio: what came into a kept group of a draft and went again hides nothing new in the draft either", []
		{
			const FCardWorld World(ReachCard());
			const FJsonDoc Kept = ReachKept();
			const auto Content = [&]
			{ return World.WorkOf(World.Admin, World.Screen)["draft"]["content"]; };
			CHECK_EQ(World.Keep(World.Admin, Kept.dump(), 0, World.Screen).Error(), std::string());
			RunWhatIsDue();
			FCardWorld::Rewrite(World.Screen, FormWithin(MailedInCity));
			FCardWorld::Rewrite(World.Screen, FormWithin(Mailed));
			RunWhatIsDue();
			FCardWorld::Rewrite(World.Screen, FormWithin(Mailed, "", ZipField));
			CHECK_EQ(Content(), Kept);
			FCardWorld::Rewrite(World.Screen, FormWithin(MailedInCity));
			FCardWorld::Rewrite(World.Screen, FormWithin("", MailedInCity));
			CHECK_EQ(Content().size(), size_t{3}); // each field of the group by itself
			CHECK_EQ(NoticeCount(), "0, 0");
			CHECK_EQ(World.LayerCount(), 0); // and nobody's screen shows it
		});

		Run("studio: on a printed document too a field an update puts into a kept group stays kept when the next one lays it loose", []
		{
			const FStudioWorld World;
			const auto Slip = [](const std::string& Reach, const std::string& Outside)
			{ return R"(<document string="Slip">)" + (Reach.empty() ? std::string() : R"(<group name="reach">)" + Reach + "</group>") + R"(<group name="open"><field name="name"/>)" + Outside + "</group></document>"; };
			const st_id View = FStudioWorld::AddOf("document", 0, Slip(Mailed, ""));
			CHECK_EQ(World.Publish(World.Admin, ReachKept(), 0, "", View), 1);
			FCardWorld::Rewrite(View, Slip(MailedInCity, ""));
			FCardWorld::Rewrite(View, Slip("", MailedInCity));
			CHECK_EQ(World.WorkOf(World.Admin, View)["content"], FJsonDoc::array({KeepTo(FieldAt("email"), SystemRole()), KeepTo(FieldAt("city"), SystemRole()), KeepTo(FieldAt("phone"), SystemRole())}));
		});
	}

	// Puts these elements in place of all there is on a card.
	std::string LaidAnew(const std::string& Sheet)
	{
		return AtPlace("//sheet", "replace", "<sheet>" + Sheet + "</sheet>");
	}
	std::string InGroup(const std::string& Fields)
	{
		return "<group>" + Fields + "</group>";
	}
	constexpr const char *NameField = R"(<field name="name"/>)", *LangField = R"(<field name="lang"/>)", *VatField = R"(<field name="vat"/>)", *MailField = R"(<field name="email"/>)", *PhoneField = R"(<field name="phone"/>)";

	// What nobody is to be sent who does not see it: of these names each one that `Seen` does not say.
	void CheckNotSent(const FCardWorld& World, const std::string& Said, const std::string& Seen)
	{
		const std::string Arch = FCardWorld::ScreenOf(World.Seller);
		for (const std::string Name : {"email", "phone", "city", "zip", "Reach"})
		{
			CHECK_EQ(Said + Name + (!Has(Seen, Name) && Has(Arch, "\"" + Name + "\"") ? " is sent" : ""), Said + Name);
		}
	}

	// Each of these updates by itself, on a card that is arranged already, and that all is as before once it is taken away.
	void CheckEachCase(const FCardWorld& World, const std::vector<FCase>& Cases)
	{
		const std::string Before = World.Both();
		const std::string Layer = FCardWorld::OnlyLayer().Arch;
		for (const FCase& Case : Cases)
		{
			const std::string Said = std::string(Case.Name) + ": ";
			const st_id Theirs = FCardWorld::AddView(World.Screen, Case.Arch);
			CHECK_EQ(Said + World.Both(), Said + Case.Sellers + " / " + Case.Ours);
			CheckNotSent(World, Said, Case.Sellers);
			CHECK_EQ(Said + NamedIn(World.WorkOf(World.Ada, World.Screen)["unsure"].get<std::string>()), Said + Case.Unsure);
			CHECK_EQ(Said + NamedIn(Notices()), Said + Case.Unsure);
			CHECK_EQ(Said + World.Both(), Said + Case.Sellers + " / " + Case.Ours); // also once that was told
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(Said + Notices(), Said);
			CHECK_EQ(Said + World.Both(), Said + Before);
			CHECK_EQ(Said + FCardWorld::OnlyLayer().Arch, Said + Layer);
		}
	}

	// A card whose second group has neither a name nor words, and is kept to a role.
	struct FFrameCard : FCardWorld
	{
		FFrameCard() noexcept(false)
			: FCardWorld(InGroup(NameField) + InGroup(Mailed) + LangField + VatField)
		{
			Arrange(FJsonDoc::array({PrivateKept()}));
			CHECK_EQ(Both(), "name lang vat / name email phone lang vat");
		}
		FFrameCard(const FFrameCard&) = delete;
		FFrameCard& operator=(const FFrameCard&) = delete;
		FFrameCard(FFrameCard&&) = delete;
		FFrameCard& operator=(FFrameCard&&) = delete;
		~FFrameCard() = default;
	};

	void KeptFrameTests()
	{
		Run("studio: what is new in a kept group without name or words stays hidden, also beside what everybody saw before, and that stays seen", []
		{
			const FFrameCard World;
			const std::string Seen = "name lang vat", Name = InGroup(NameField), Mail = Mailed, Zip = ZipField;
			const auto Titled = [](const std::string& Fields)
			{ return R"(<group string="More">)" + Fields + "</group>"; };
			const std::vector<FCase> Cases{
				{.Name = "both", .Arch = LaidAnew(Name + InGroup(Mail + Zip + LangField) + VatField), .Sellers = Seen, .Ours = "name email phone zip lang vat", .Unsure = "zip"},
				{.Name = "both, the known one first", .Arch = LaidAnew(Name + InGroup(LangField + Mail + Zip) + VatField), .Sellers = Seen, .Ours = "name lang email phone zip vat", .Unsure = "zip"},
				{.Name = "the new one alone", .Arch = LaidAnew(Name + InGroup(Mail + Zip) + LangField + VatField), .Sellers = Seen, .Ours = "name email phone zip lang vat", .Unsure = ""},
				{.Name = "the known one alone", .Arch = LaidAnew(Name + InGroup(Mail + LangField) + VatField), .Sellers = Seen, .Ours = "name email phone lang vat", .Unsure = ""},
				{.Name = "a group before it", .Arch = LaidAnew(NewGroup + Name + InGroup(Mail + Zip + LangField) + VatField), .Sellers = "[New] city " + Seen, .Ours = "[New] city name email phone zip lang vat", .Unsure = "zip"},
				{.Name = "in a group inside it", .Arch = LaidAnew(Name + InGroup(Mail + InGroup(Zip) + LangField) + VatField), .Sellers = Seen, .Ours = "name email phone zip lang vat", .Unsure = "zip"},
				{.Name = "in a group with words inside it", .Arch = LaidAnew(Name + InGroup(Mail + Titled(Zip) + LangField) + VatField), .Sellers = Seen, .Ours = "name email phone [More] zip lang vat", .Unsure = "More, zip"},
				{.Name = "both in a group with words inside it", .Arch = LaidAnew(Name + InGroup(Mail + Titled(Zip + LangField)) + VatField), .Sellers = "name [More] lang vat", .Ours = "name email phone [More] zip lang vat", .Unsure = "zip"},
				{.Name = "a heading", .Arch = LaidAnew(Name + InGroup(R"(<separator string="Reach"/>)" + Mail + LangField) + VatField), .Sellers = Seen, .Ours = "name [Reach] email phone lang vat", .Unsure = "Reach"},
				{.Name = "it got words", .Arch = LaidAnew(Name + Titled(Mail + Zip + LangField) + VatField), .Sellers = "name [More] lang vat", .Ours = "name [More] email phone zip lang vat", .Unsure = "zip"},
				{.Name = "it got words, and nothing that everybody saw", .Arch = LaidAnew(Name + Titled(Mail + Zip) + LangField + VatField), .Sellers = Seen, .Ours = "name [More] email phone zip lang vat", .Unsure = ""},
				{.Name = "a group round what it held", .Arch = LaidAnew(Name + InGroup(InGroup(Mail) + Zip + LangField) + VatField), .Sellers = Seen, .Ours = "name email phone zip lang vat", .Unsure = "zip"},
				{.Name = "a group round it", .Arch = LaidAnew(InGroup(Name + InGroup(Mail + Zip + LangField)) + VatField), .Sellers = Seen, .Ours = "name email phone zip lang vat", .Unsure = "zip"},
				{.Name = "what it held is in the group before it", .Arch = LaidAnew(InGroup(NameField + Mail) + InGroup(Zip + LangField) + VatField), .Sellers = Seen, .Ours = "name email phone zip lang vat", .Unsure = "zip"},
				// Nobody can tell which of the two is the one that was kept.
				{.Name = "what it held is in two groups", .Arch = LaidAnew(InGroup(std::string(NameField) + MailField + Zip) + InGroup(PhoneField + std::string(CityField)) + LangField + VatField), .Sellers = Seen, .Ours = "name email zip phone city lang vat", .Unsure = "zip, city"},
				{.Name = "a new group beside it", .Arch = LaidAnew(Name + InGroup(Zip) + InGroup(Mail) + LangField + VatField), .Sellers = "name zip lang vat", .Ours = "name zip email phone lang vat", .Unsure = ""},
				{.Name = "a new group with words that has its number", .Arch = LaidAnew(Name + Titled(Zip) + InGroup(Mail + LangField) + VatField), .Sellers = "name [More] zip lang vat", .Ours = "name [More] zip email phone lang vat", .Unsure = ""},
				{.Name = "a new one in the group that has its number", .Arch = LaidAnew(NewGroup + InGroup(NameField + Zip) + InGroup(Mail + LangField) + VatField), .Sellers = "[New] city name zip lang vat", .Ours = "[New] city name zip email phone lang vat", .Unsure = ""},
				{.Name = "a group round it and the one with the new one", .Arch = LaidAnew(InGroup(InGroup(NameField + Zip) + InGroup(Mail)) + LangField + VatField), .Sellers = "name zip lang vat", .Ours = "name zip email phone lang vat", .Unsure = ""},
				{.Name = "it got words, and what it held is in the group before it", .Arch = LaidAnew(InGroup(NameField + Mail) + Titled(Zip + LangField) + VatField), .Sellers = "name [More] lang vat", .Ours = "name email phone [More] zip lang vat", .Unsure = "zip"},
				{.Name = "a tab in its place", .Arch = LaidAnew(Name + R"(<notebook><page string="More">)" + Mail + Zip + LangField + "</page></notebook>" + VatField), .Sellers = "name [More] lang vat", .Ours = "name [More] email phone zip lang vat", .Unsure = "zip"},
				{.Name = "a part of another kind in its place", .Arch = LaidAnew(Name + "<div>" + Mail + Zip + LangField + "</div>" + VatField), .Sellers = Seen, .Ours = "name email phone zip lang vat", .Unsure = "zip"},
				{.Name = "what it held is in the group before it, one field in a group of its own", .Arch = LaidAnew(InGroup(NameField + InGroup(MailField) + PhoneField + Zip) + LangField + VatField), .Sellers = Seen, .Ours = "name email phone zip lang vat", .Unsure = "zip"},
			};
			CheckEachCase(World, Cases);
		});

		Run("studio: of two kept groups without name or words each hides what is new in it, from those it is kept from", []
		{
			const FCardWorld World(InGroup(NameField) + InGroup(MailField) + InGroup(PhoneField) + LangField + VatField);
			const std::string Both = LaidAnew(NewGroup + InGroup(NameField) + InGroup(std::string(MailField) + ZipField + LangField) + InGroup(std::string(PhoneField) + R"(<field name="street"/>)" + VatField));
			const FJsonDoc First = PrivateKept();
			World.Arrange(FJsonDoc::array({First, KeepTo(ElementAt("group", "", 3), SystemRole())}));
			const std::vector<FCase> Cases{
				{.Name = "to the same role", .Arch = Both, .Sellers = "[New] city name lang vat", .Ours = "[New] city name email zip lang phone street vat", .Unsure = "zip, street"},
				{.Name = "what one held is in the other", .Arch = LaidAnew(InGroup(NameField) + InGroup(ZipField) + InGroup(std::string(PhoneField) + MailField) + LangField + VatField), .Sellers = "name lang vat", .Ours = "name zip phone email lang vat", .Unsure = "zip"},
			};
			CheckEachCase(World, Cases);
			MakeNight();
			World.Arrange(FJsonDoc::array({First, KeepTo(ElementAt("group", "", 3), NightRole())}), 1);
			CheckEachCase(World, {{.Name = "to two", .Arch = Both, .Sellers = "[New] city name lang vat", .Ours = "[New] city name email zip lang vat", .Unsure = "zip, street"}});
		});

		Run("studio: what came into a kept group without name or words beside what everybody saw stays hidden where it goes then, until somebody publishes", []
		{
			const FFrameCard World;
			const std::string Whole = InGroup(NameField) + InGroup(Mailed);
			const std::string Rest = std::string(LangField) + VatField;
			const st_id Theirs = FCardWorld::AddView(World.Screen, LaidAnew(InGroup(NameField) + InGroup(std::string(Mailed) + ZipField + LangField) + VatField));
			CHECK_EQ(NamedIn(Notices()), "zip");
			FCardWorld::Rewrite(Theirs, LaidAnew(Whole + Rest + ZipField));
			CHECK_EQ(World.Both(), "name lang vat / name email phone lang vat zip");
			CHECK_EQ(NamedIn(Notices()), "zip");
			World.Arrange(FJsonDoc::array({PrivateKept()}), 1);
			CHECK_EQ(World.Both(), "name lang vat zip / name email phone lang vat zip");
			CHECK_EQ(Notices(), std::string());
			// Once it went again it is forgotten, and what is new later is there for everybody.
			FCardWorld::Rewrite(Theirs, LaidAnew(InGroup(NameField) + InGroup(std::string(Mailed) + CityField + LangField) + VatField));
			CHECK_EQ(World.Shown(World.Seller), "name lang vat");
			FCardWorld::Rewrite(Theirs, LaidAnew(Whole + Rest));
			CHECK_EQ(Notices(), std::string());
			FCardWorld::Rewrite(Theirs, LaidAnew(Whole + Rest + CityField));
			CHECK_EQ(World.Both(), "name lang vat city / name email phone lang vat city");
		});

		Run("studio: what is new in a group that takes the place of a kept one with a name stays hidden, also beside what everybody saw before", []
		{
			const FCardWorld World(ReachCard());
			World.Arrange(ReachKept());
			const auto With = [](const std::string& Group, const std::string& Fields)
			{ return LaidAnew(R"(<group name="top"><field name="name"/><field name="kind"/></group><group)" + Group + ">" + Mailed + Fields + R"(</group><group string="Open"><field name="vat"/></group>)"); };
			const std::string Added = std::string(CityField) + LangField;
			for (const auto& [Name, Group, Words] : {std::tuple{"called otherwise", R"( name="contact" string="Contact")", "[Contact] "}, {"without a name", "", ""}})
			{
				const st_id Theirs = FCardWorld::AddView(World.Screen, With(Group, Added));
				CHECK_EQ(Name + World.Both(), Name + ("name kind " + std::string(Words)) + "lang [Open] vat / name kind " + Words + "email phone city lang [Open] vat");
				CheckNotSent(World, Name, "");
				CHECK_EQ(Name + NamedIn(Notices()), Name + std::string("city"));
				FCardWorld::TakeAway("ir.ui.view", Theirs);
				CHECK_EQ(Name + Notices(), std::string(Name));
				CHECK_EQ(World.Both(), "name kind [Open] vat lang / name kind email phone [Open] vat lang");
			}
		});

		Run("studio: on a printed document too what is new in a kept group without name or words stays hidden beside what everybody saw before", []
		{
			const FStudioWorld World;
			const auto Slip = [](const std::string& Kept, const std::string& Outside)
			{ return R"(<document string="Slip">)" + InGroup(NameField) + InGroup(Kept) + Outside + "</document>"; };
			const auto Each = [](const std::vector<const char*>& Fields)
			{
				FJsonDoc Out = FJsonDoc::array();
				for (const char* const Field : Fields)
				{
					Out.push_back(KeepTo(FieldAt(Field), SystemRole()));
				}
				return Out;
			};
			const st_id View = FStudioWorld::AddOf("document", 0, Slip(Mailed, LangField));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({PrivateKept()}), 0, "", View), 1);
			const auto After = [&](const std::string& Arch)
			{
				FCardWorld::Rewrite(View, Arch);
				const FJsonDoc Work = World.WorkOf(World.Admin, View);
				CHECK_EQ(NamedIn(Notices()), NamedIn(Work["unsure"].get<std::string>()));
				return Work;
			};
			const FJsonDoc Both = After(Slip(std::string(Mailed) + CityField + LangField, ""));
			CHECK_EQ(Both["content"], Each({"email", "phone", "city"}));
			CHECK_EQ(NamedIn(Both["unsure"].get<std::string>()), "city");
			CHECK_EQ(After(Slip(Mailed, LangField))["content"], FJsonDoc::array({PrivateKept()}));
			CHECK_EQ(After(Slip(std::string(Mailed) + ZipField, LangField))["content"], FJsonDoc::array({PrivateKept()}));
			CHECK_EQ(After(Slip(Mailed, LangField))["content"], FJsonDoc::array({PrivateKept()}));
			CHECK_EQ(After(Slip(std::string(Mailed) + LangField, ""))["content"], Each({"email", "phone"}));
		});

		Run("studio: on a card of a board too what is new in a kept part without words stays hidden beside what everybody saw before", []
		{
			const FStudioWorld World;
			const auto Board = [](const std::string& Kept, const std::string& Outside)
			{ return "<kanban><card><div>" + Kept + "</div>" + NameField + Outside + "</card></kanban>"; };
			const st_id View = FStudioWorld::AddOf("kanban", 0, Board(Mailed, LangField));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(ElementAt("div"), SystemRole())}), 0, "", View), 1);
			FCardWorld::Rewrite(View, Board(std::string(Mailed) + ZipField + LangField, ""));
			const std::string Arch = World.ScreenOf(World.Seller, "res.partner", "kanban");
			CHECK(Has(Arch, "\"name\"") && Has(Arch, "\"lang\"") && !Has(Arch, "\"email\"") && !Has(Arch, "\"zip\""));
			CHECK_EQ(NamedIn(Notices()), "zip");
		});
	}

	void KeptFramePlaceTests()
	{
		Run("studio: what is new in a kept group without name or words stays hidden also where each field in it is kept by its own name", []
		{
			const FCardWorld World(InGroup(NameField) + InGroup(Mailed) + LangField + VatField);
			World.Arrange(FJsonDoc::array({KeepTo(FieldAt("email"), SystemRole()), KeepTo(FieldAt("phone"), SystemRole()), PrivateKept()}));
			CheckEachCase(World, {{.Name = "a group before it", .Arch = LaidAnew(InGroup(NameField) + NewGroup + InGroup(std::string(Mailed) + ZipField) + LangField + VatField), .Sellers = "name [New] city lang vat", .Ours = "name [New] city email phone zip lang vat", .Unsure = "zip"}});
		});

		Run("studio: where a kept group with a name goes and leaves its fields in the group round it, what is new beside them is open, but not in a tab that has them", []
		{
			const std::string Open = R"(<group name="open"><field name="name"/>)";
			const FCardWorld World(InGroup(R"(<group name="reach">)" + std::string(Mailed) + "</group>" + Open + "</group>") + LangField + VatField);
			World.Arrange(ReachKept());
			const st_id Theirs = FCardWorld::AddView(World.Screen, LaidAnew(InGroup(Mailed + Open + ZipField + "</group>") + LangField + VatField));
			CHECK_EQ(World.Both(), "name zip lang vat / email phone name zip lang vat");
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CheckEachCase(World, {{.Name = "a tab", .Arch = LaidAnew(InGroup(Open + "</group>") + R"(<notebook><page name="contact" string="More">)" + Mailed + ZipField + LangField + "</page></notebook>" + VatField), .Sellers = "name [More] lang vat", .Ours = "name [More] email phone zip lang vat", .Unsure = "zip"}});
		});

		Run("studio: what came into a kept group while something else is missing is kept as that group was, and to nothing more once that is back", []
		{
			const FCardWorld World(InGroup(NameField) + InGroup(Mailed) + LangField + VatField);
			MakeNight();
			World.Arrange(FJsonDoc::array({PrivateKept(), KeepTo(FieldAt("vat"), NightRole())}));
			const std::string Whole = InGroup(NameField) + InGroup(Mailed + InGroup(ZipField)) + LangField;
			const st_id Theirs = FCardWorld::AddView(World.Screen, LaidAnew(Whole));
			CHECK_EQ(World.Both(), "name lang / name email phone lang");
			FCardWorld::Rewrite(Theirs, LaidAnew(Whole + VatField));
			CHECK_EQ(World.Both(), "name lang / name email phone zip lang");
		});

		Run("studio: what came into a kept group that got words while a field of it is missing stays hidden once that is back", []
		{
			const FFrameCard World;
			const st_id Theirs = FCardWorld::AddView(World.Screen, LaidAnew(InGroup(NameField) + R"(<group string="More">)" + MailField + ZipField + LangField + "</group>" + VatField));
			FCardWorld::Rewrite(Theirs, LaidAnew(InGroup(NameField) + InGroup(Mailed) + ZipField + LangField + VatField));
			CHECK_EQ(World.Both(), "name lang vat / name email phone zip lang vat");
			CHECK_EQ(NamedIn(Notices()), "zip");
		});

		Run("studio: a field an earlier version kept to another role is kept as the group too where it comes back into one", []
		{
			const FCardWorld World(InGroup(NameField) + InGroup(std::string(Mailed) + ZipField) + LangField);
			MakeNight();
			World.Arrange(FJsonDoc::array({KeepTo(ElementAt("group", "", 2), NightRole())}));
			const st_id Theirs = FCardWorld::AddView(World.Screen, LaidAnew(InGroup(NameField) + InGroup(Mailed) + LangField));
			World.Arrange(FJsonDoc::array({PrivateKept()}), 1);
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(World.WorkOf(World.Ada, World.Screen)["content"], FJsonDoc::array({PrivateKept(), KeepTo(FieldAt("zip"), NightRole())}));
			CHECK_EQ(NamedIn(Notices()), "zip");
		});

		Run("studio: a field an earlier version kept to another role is kept to that alone where it comes back beside a kept heading", []
		{
			const std::string Heading = R"(<separator string="Reach"/>)";
			const FCardWorld World(InGroup(NameField) + InGroup(Heading + ZipField) + LangField);
			MakeNight();
			const FJsonDoc Before = KeepTo(FieldAt("zip"), NightRole());
			const FJsonDoc Kept = KeepTo(ElementAt("separator", "", 1), SystemRole());
			World.Arrange(FJsonDoc::array({Before}));
			const st_id Theirs = FCardWorld::AddView(World.Screen, LaidAnew(InGroup(NameField) + InGroup(Heading) + LangField));
			World.Arrange(FJsonDoc::array({Kept}), 1);
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(World.WorkOf(World.Ada, World.Screen)["content"], FJsonDoc::array({Kept, Before}));
		});

		Run("studio: on a printed document what was taken off before a kept group is not told as new in it", []
		{
			const FStudioWorld World;
			const auto Slip = [](const std::string& Kept, const std::string& Outside)
			{ return R"(<document string="Slip">)" + InGroup(CityField) + InGroup(Kept) + Outside + "</document>"; };
			const st_id View = FStudioWorld::AddOf("document", 0, Slip(Mailed, LangField));
			const FJsonDoc Taken{{"do", "remove"}, {"what", ElementAt("group", "", 1)}};
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({PrivateKept(), Taken}), 0, "", View), 1);
			FCardWorld::Rewrite(View, Slip(std::string(Mailed) + LangField, ""));
			CHECK_EQ(World.WorkOf(World.Admin, View)["content"], FJsonDoc::array({KeepTo(FieldAt("email"), SystemRole()), KeepTo(FieldAt("phone"), SystemRole()), Taken}));
			CHECK_EQ(NamedIn(Notices()), "");
		});

		Run("studio: what is new in a group that is hidden from everybody is hidden too, and not in the next one where that group is gone", []
		{
			const FCardWorld World(InGroup(NameField) + InGroup(Mailed) + InGroup(VatField) + LangField);
			World.Arrange(FJsonDoc::array({SetAttribute(ElementAt("group", "", 2), "invisible", "1")}));
			const st_id Theirs = FCardWorld::AddView(World.Screen, LaidAnew(InGroup(NameField) + InGroup(std::string(Mailed) + ZipField + LangField) + InGroup(VatField)));
			CHECK_EQ(World.Both(), "name lang vat / name lang vat");
			CHECK_EQ(NamedIn(Notices()), "zip");
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			RunWhatIsDue(); // which forgets what went again
			FCardWorld::AddView(World.Screen, LaidAnew(InGroup(NameField) + InGroup(std::string(VatField) + ZipField) + LangField));
			CHECK_EQ(World.Both(), "name vat zip lang / name vat zip lang");
		});
	}

	void ChangedScreenDraftTests()
	{
		Run("studio: a draft is not kept over a screen an app has changed since it was opened, and what was kept before is read anew", []
		{
			const FCardWorld World;
			const FJsonDoc Kept = FJsonDoc::array({PrivateKept()});
			const FJsonDoc Moved = FJsonDoc::array({KeepTo(ElementAt("group", "", 3), SystemRole())});
			const FJsonDoc New = World.MarkOf(World.Ada, World.Screen);
			CHECK_EQ(World.Keep(World.Admin, Kept.dump(), 0, World.Screen).Error(), std::string());
			const FJsonDoc Old = World.MarkOf(World.Admin, World.Screen);
			const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace(AtTop, "before", NewGroup));
			const auto Sent = [&](const Server::FHeaders& Who, const FJsonDoc& Mark)
			{ return FCardWorld::Ask(Who, "keep_draft", FJsonDoc::array({World.Screen, Kept.dump(), 0, Mark})).Body["result"]; };
			CHECK(Sent(World.Ada, New) == FJsonDoc("") && Sent(World.Admin, Old) == FJsonDoc(""));
			CHECK_EQ(World.Ask(World.Admin, "drop_draft", FJsonDoc::array({World.Screen, Old})).Body["result"], false);
			CHECK_EQ(World.WorkOf(World.Admin, World.Screen)["draft"]["content"], Moved);
			// It is published as it is to be read now, though nobody opened it again; and what was published before is read so too.
			CHECK_EQ(World.PublishDraft(World.Admin, 0, "", World.Screen).Error(), std::string());
			CHECK_EQ(World.Shown(World.Seller), "[New] city " + OpenOfCard());
			CHECK_EQ(World.WorkOf(World.Ada, World.Screen)["content"], Moved);
			World.Arrange(FJsonDoc::array(), 1);
			FCardWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(World.Shown(World.Seller), AllOfCard());
			CHECK_EQ(FJsonDoc::parse(World.Ask(World.Admin, "content_of", FJsonDoc::array({World.Screen, 1})).Body["result"].get<std::string>()), Kept);
			CHECK(Sent(World.Ada, New) != FJsonDoc("")); // the screen is what it was
		});

		Run("studio: a draft kept in the moment an app changes the screen waits for that and is refused, or is read anew by it", []
		{
			const FCardWorld World;
			const st_id Ada = UserCalled("ada");
			const std::string Kept = FJsonDoc::array({PrivateKept()}).dump();
			const std::string Old = World.MarkOf(World.Ada, World.Screen).get<std::string>();
			const auto Changes = [&](const FEnv& Env)
			{ return FCardWorld::MakeView(Env.Sudo(), World.Screen, AtPlace(AtTop, "before", NewGroup)); };
			CHECK_EQ(AnswerBehind(Administrator(), Ada, Changes, [&](const FEnv& Theirs)
			{ return std::string(KeepWork(Theirs["studio.screen"], World.Screen, Kept, 0, Old)); }),
			         std::string());
			CHECK_EQ(World.VersionCount(), 0);
			const std::string Mark = World.MarkOf(World.Ada, World.Screen).get<std::string>();
			const std::string Moved = FJsonDoc::array({KeepTo(ElementAt("group", "", 3), SystemRole())}).dump();
			const std::string Told = AnswerBehind(Ada, Administrator(), [&](const FEnv& Mine)
			{ CHECK(!KeepWork(Mine["studio.screen"], World.Screen, Moved, 0, Mark).empty()); }, [&](const FEnv& Theirs)
			{ return std::string(Changes(Theirs) != 0 ? "made" : ""); });
			CHECK_EQ(Told, "made");
			CHECK_EQ(World.WorkOf(World.Ada, World.Screen)["draft"]["content"], FJsonDoc::array({KeepTo(ElementAt("group", "", 4), SystemRole())}));
		});

		Run("studio: a draft is published as it is to be read at that moment, also after a change nobody was told of", []
		{
			// The number the kept group had is another group's afterwards, or nothing's: three are left.
			for (const int Added : {1, 2})
			{
				const FCardWorld World;
				const st_id Theirs = FCardWorld::AddView(World.Screen, AtPlace(AtTop, "before", Added == 1 ? std::string(NewGroup) : std::string(NewGroup) + NewGroup));
				CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({KeepTo(ElementAt("group", "", 2 + Added), SystemRole())}).dump(), 0, World.Screen).Error(), std::string());
				PutRaw("ir_ui_view", Theirs, "active", false); // as when an app is switched off
				CHECK_EQ(World.PublishDraft(World.Admin, 0, "", World.Screen).Error(), std::string());
				CHECK_EQ(World.Both(), OpenOfCard() + " / " + AllOfCard());
			}
		});

		Run("studio: a draft with a change that has no place is kept, unless it keeps a part by its number", []
		{
			const FCardWorld World;
			const FJsonDoc Lost = SetAttribute(FieldAt("nowhere"), "string", "x");
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({Lost, KeepTo(FieldAt("vat"), SystemRole())}).dump(), 0, World.Screen).Error(), std::string());
			RunWhatIsDue();
			CHECK_EQ(World.WorkOf(World.Admin, World.Screen)["draft"]["content"].size(), size_t{2}); // the scheduled action leaves it whole
			for (const FJsonDoc& One : {PrivateKept(), SetAttribute(ElementAt("group", "", 2), "invisible", "1"), FJsonDoc{{"do", "remove"}, {"what", ElementAt("filter", "", 2)}}})
			{
				const FRemote Refused = World.Keep(World.Admin, FJsonDoc::array({Lost, One}).dump(), 0, World.Screen);
				CHECK(Refused.Status == 422 && !Has(Refused.Error(), "no change Studio can make")); // it is one, but has no place
			}
		});

		Run("studio: whoever looks after the settings is told once, and no more once somebody published, or the screen or Studio is gone", []
		{
			const std::string Mail = AtPlace(Private, "replace", R"(<group string="Mail"><field name="email"/></group>)");
			for (const bool bScreenGoes : {false, true})
			{
				const FCardWorld World;
				World.Arrange(FJsonDoc::array({PrivateKept()}));
				const st_id Theirs = FCardWorld::AddView(World.Screen, Mail);
				CHECK_EQ(NoticeCount(), "1, 0");
				SeeToNotices();
				const st_id Tongue = FCardWorld::AddView(World.Screen, CallingIt(Lang, "Tongue"));
				CHECK_EQ(NoticeCount(), "1, 1"); // the same again
				FCardWorld::Rewrite(Theirs, AtPlace(Private, "replace", NewGroup));
				CHECK_EQ(NoticeCount() + ": " + NamedIn(Notices()), "1, 0: New, city");
				World.Arrange(World.WorkOf(World.Ada, World.Screen)["content"], 1);
				CHECK_EQ(NoticeCount(), "0, 0");
				CHECK_EQ(World.Shown(World.Seller), OpenOfCard());
				FCardWorld::Rewrite(Theirs, Mail);
				CHECK_EQ(NoticeCount(), "1, 0");
				std::string Why;
				if (bScreenGoes)
				{
					AsSystem([&](FEnv& Env)
					{
						Base::Unlink(Env["ir.ui.view"].Browse({World.Screen, Theirs, Tongue})); // all at once: what changes a screen holds on to it
						Env.Commit();
					});
				}
				else
				{
					CHECK(Host::Uninstall("studio", Why));
				}
				CHECK_EQ(Why, std::string());
				CHECK_EQ(NoticeCount(), "0, 0");
			}
		});
	}

	void LostPlaceTests()
	{
		// What an app adds to the card, which goes with it.
		constexpr const char* Theirs = R"(<group name="fine_print"><field name="zip"/><field name="country_id"/></group>)";

		Run("studio: whoever looks after the settings is told once what of a screen has no place any more, until it has one again or somebody publishes", []
		{
			const FCardWorld World;
			const std::string Adding = AtPlace(Lang, "after", Theirs);
			const st_id First = FCardWorld::AddView(World.Screen, Adding);
			World.Arrange(FJsonDoc::array({SetAttribute(FieldAt("zip"), "string", "Zip code"), SetAttribute(FieldAt("zip"), "string", "Post code"), MoveTo(FieldAt("phone"), "after", FieldAt("country_id")), SetAttribute(ElementAt("group", "fine_print"), "string", "Fine print"), SetAttribute(FieldAt("country_id"), "readonly", "1"), SetAttribute(FieldAt("lang"), "string", "Speaks")}));
			CHECK_EQ(NoticeCount(), "0, 0");
			FCardWorld::Rewrite(First, "active", false);
			CHECK_EQ(LostIn(Notices()), "Post code, Phone, Fine print, Country");
			CHECK_EQ(Notices().substr(0, Notices().find(':')), "Contact (form)");
			CHECK_EQ(LostIn(World.WorkOf(World.Ada, World.Screen)["unsure"].get<std::string>()), "Post code, Phone, Fine print, Country");
			SeeToNotices();
			FCardWorld::AddView(World.Screen, CallingIt("//field[@name='vat']", "Tax"));
			CHECK_EQ(NoticeCount(), "1, 1"); // the same again
			FCardWorld::Rewrite(First, "active", true);
			CHECK_EQ(NoticeCount(), "0, 0");
			FCardWorld::Rewrite(First, AtPlace(Lang, "after", R"(<field name="zip"/>)"));
			CHECK_EQ(NoticeCount() + ": " + LostIn(Notices()), "1, 0: Phone, Fine print, Country");
			World.Arrange(World.WorkOf(World.Ada, World.Screen)["content"], 1);
			CHECK_EQ(NoticeCount(), "0, 0");
			FCardWorld::Rewrite(First, Adding);
			CHECK_EQ(NoticeCount(), "0, 0");
		});

		Run("studio: of a draft alone nobody is told that some of it has no place any more but whoever opens it", []
		{
			const FCardWorld World;
			const st_id Added = FCardWorld::AddView(World.Screen, AtPlace(Lang, "after", Theirs));
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({SetAttribute(FieldAt("zip"), "string", "Post code")}).dump(), 0, World.Screen).Error(), std::string());
			FCardWorld::TakeAway("ir.ui.view", Added);
			CHECK_EQ(TellingActions(), "1, 0");
			CHECK_EQ(NoticeCount(), "0, 0");
			CHECK_EQ(LostIn(World.WorkOf(World.Admin, World.Screen)["unsure"].get<std::string>()), "Post code");
		});

		Run("studio: of every kind of screen it is said which one it is and what of it has no place any more", []
		{
			struct FLostCase
			{
				const char* Kind;
				std::string Arch, Adding; // the screen, and what an app that goes adds to it
				FJsonDoc Changes;
				std::string Told;
			};
			const auto At = [](const char* Path, const std::string& Element)
			{ return AtPlace(Path, "after", Element); };
			const std::string Zip = At("//field[@name='name']", R"(<field name="zip"/>)");
			const FJsonDoc SetZip = SetAttribute(FieldAt("zip"), "string", "Post code");
			const FJsonDoc OwnFilter = AddTo("filter", "studio_own", "after", ElementAt("filter", "taxed"));
			FJsonDoc OwnRules = OwnFilter;
			OwnRules["new"]["conditions"] = FJsonDoc::array({FJsonDoc::array({"email", "!=", ""})});
			const std::vector<FLostCase> Cases{
				{.Kind = "form", .Arch = R"(<form string="Card &amp; more"><group><field name="name"/></group></form>)", .Adding = At("//group", R"(<notebook name="tabs"><page name="more_of_it"><button name="action_new_order" type="object" string="Call"/></page></notebook><field name="child_ids"><list><field name="email"/></list></field>)"), .Changes = FJsonDoc::array({AddTo("page", "studio_tab", "inside", ElementAt("notebook", "tabs")), SetAttribute(ElementAt("page", "more_of_it"), "invisible", "1"), AddTo("group", "studio_group", "inside", ElementAt("page", "more_of_it")), AddTo("separator", "studio_words", "inside", ElementAt("page", "more_of_it")), AddTo("notebook", "studio_more", "inside", ElementAt("page", "more_of_it")), SetAttribute(ElementAt("list"), "invisible", "1"), MoveTo(ElementAt("button", "action_new_order"), "after", FieldAt("name"))}), .Told = "Card & more (form): a tab, More of it, a group, a heading, a part of the screen, a setting, a button"},
				{.Kind = "list", .Arch = R"(<list><field name="name"/></list>)", .Adding = Zip, .Changes = FJsonDoc::array({SetZip, MoveTo(FieldAt("zip"), "before", FieldAt("name"))}), .Told = "Contact (list): Post code"},
				{.Kind = "kanban", .Arch = R"(<kanban><card><field name="name"/></card></kanban>)", .Adding = Zip, .Changes = FJsonDoc::array({SetAttribute(FieldAt("zip"), "invisible", "1")}), .Told = "Contact (board): Zip"},
				{.Kind = "graph", .Arch = R"(<graph><field name="lang"/></graph>)", .Adding = At("//field[@name='lang']", R"(<field name="country_id"/>)"), .Changes = FJsonDoc::array({Without("country_id")}), .Told = "Contact (chart): Country"},
				{.Kind = "pivot", .Arch = R"(<pivot><field name="lang" type="row"/></pivot>)", .Adding = At("//field[@name='lang']", R"(<field name="country_id" type="col"/>)"), .Changes = FJsonDoc::array({SetAttribute(FieldAt("country_id"), "type", "row")}), .Told = "Contact (pivot table): Country"},
				{.Kind = "calendar", .Arch = R"(<calendar date_start="create_date"><field name="name"/></calendar>)", .Adding = Zip, .Changes = FJsonDoc::array({SetZip}), .Told = "Contact (calendar): Post code"},
				{.Kind = "gantt", .Arch = R"(<gantt date_start="create_date" date_stop="create_date"><field name="name"/></gantt>)", .Adding = Zip, .Changes = FJsonDoc::array({SetZip}), .Told = "Contact (timeline): Post code"},
				{.Kind = "search", .Arch = R"(<search><filter name="mail" string="Mail" domain="[('email', '!=', False)]"/></search>)", .Adding = At("//filter", R"(<filter name="taxed" string="Taxed" domain="[('vat', '!=', False)]"/>)"), .Changes = FJsonDoc::array({OwnRules}), .Told = "Contact (search): a filter"},
			};
			const FStudioWorld World;
			for (const FLostCase& Case : Cases)
			{
				const st_id Screen = FStudioWorld::AddOf(Case.Kind, 0, Case.Arch);
				const st_id Added = FStudioWorld::AddOf(Case.Kind, Screen, Case.Adding);
				CHECK_EQ(World.Publish(World.Admin, Case.Changes, 0, "", Screen), 1);
				FStudioWorld::TakeAway("ir.ui.view", Added);
				CHECK_EQ(Notices().substr(0, Notices().find(':') + 2) + LostIn(Notices()), Case.Told);
				FStudioWorld::TakeAway("ir.ui.view", Screen);
				CHECK_EQ(Case.Told + Notices(), Case.Told);
			}
		});

		Run("studio: of much that has no place any more ten things are named, each shortly, and what is kept to be safe is said before", []
		{
			std::string Fields;
			FJsonDoc Changes = FJsonDoc::array({SetAttribute(FieldAt("city"), "string", std::string(59, 'x') + "\xC3\xA9" + "y")});
			std::string Said = std::string(59, 'x');
			const std::vector<std::string> Names{"zip", "street", "street2", "country_id", "parent_id", "active", "type", "revenue", "tag_ids", "state_id"};
			for (const std::string& Name : Names)
			{
				Fields += "<field name=\"" + Name + "\"/>";
				Changes.push_back(SetAttribute(FieldAt(Name), "string", "The " + Name));
				Said += Name == Names.back() ? "" : ", The " + Name;
			}
			const FCardWorld World;
			const st_id Added = FCardWorld::AddView(World.Screen, AtPlace(Lang, "after", R"(<field name="city"/>)" + Fields));
			World.Arrange(Changes);
			FCardWorld::Rewrite(Added, AtPlace(Lang, "after", R"(<field name="state_id"/>)"));
			CHECK_EQ(LostIn(Notices()), Said);
			FCardWorld::TakeAway("ir.ui.view", Added);
			CHECK_EQ(LostIn(Notices()), Said + ", ...");
			const st_id Zip = FCardWorld::AddView(World.Screen, AtPlace(Lang, "after", R"(<field name="zip"/>)"));
			World.Arrange(FJsonDoc::array({PrivateKept(), SetAttribute(FieldAt("zip"), "string", "Post code")}), 1);
			FCardWorld::TakeAway("ir.ui.view", Zip);
			FCardWorld::AddView(World.Screen, AtPlace(Private, "replace", NewGroup));
			CHECK_EQ(NamedIn(Notices()) + " / " + LostIn(Notices()), "New, city / Post code");
		});
	}

	// A card on which two views of apps are arranged, and an address to which letters about notices go.
	struct FToldWorld : FCardWorld
	{
		st_id OfZip = 0, OfCity = 0;

		FToldWorld() noexcept(false)
		{
			OfZip = AddView(Screen, AtPlace(Lang, "after", ZipField));
			OfCity = AddView(Screen, AtPlace(Lang, "after", CityField));
			Arrange(FJsonDoc::array({SetAttribute(FieldAt("zip"), "string", "Post code"), SetAttribute(FieldAt("city"), "string", "Town")}));
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("notice_address", "it@house.example");
				Env.SetSetting("mail_from", "erp@house.example");
				// Without a server that sends for that address no letter is written. Nobody listens there: the letters stay.
				Base::Create(Env["ir.mail_server"], Env.Vals({{"name", "Ours"}, {"smtp_host", "127.0.0.1"}, {"smtp_port", 1}}));
				Env.Commit();
			});
			CHECK_EQ(NoticeCount(), "0, 0"); // from here on the scheduled action runs only when it is asked to
		}
		FToldWorld(const FToldWorld&) = delete;
		FToldWorld& operator=(const FToldWorld&) = delete;
		FToldWorld(FToldWorld&&) = delete;
		FToldWorld& operator=(FToldWorld&&) = delete;
		~FToldWorld() = default;

		// Writes both views in one transaction, one after the other, by somebody who works in this language.
		void WriteBoth(const std::string& First, const std::string& Second, const char* Language = "") const
		{
			AsSystem([&](FEnv& Env)
			{
				const FContextScope Scope = Env.WithContext({{"lang", Language}});
				Base::Write(Env["ir.ui.view"].Browse({OfZip}), Env.Vals({{"arch_db", First}}));
				Base::Write(Env["ir.ui.view"].Browse({OfCity}), Env.Vals({{"arch_db", Second}}));
				Env.Commit();
			});
		}
		// How many letters to that address there are, and how many notices there are and are seen to: "1 of 1, 0". A letter goes with
		// its notice.
		static std::string Told()
		{
			const std::string Count = NoticeCount();
			int64_t Letters = 0;
			AsSystem([&](FEnv& Env)
			{ Letters = Base::SearchCount(Env["mail.mail"], FDomain{{.Field = "email_to", .OperatorCode = ST_EQ, .Value = "it@house.example"}}); });
			return std::to_string(Letters) + " of " + Count;
		}
	};

	void TellingTests()
	{
		Run("studio: of what goes from one view to another in one update nobody is told, of what two views lose once", []
		{
			const FToldWorld World;
			const std::string Nothing = "<data/>";
			World.WriteBoth(Nothing, AtPlace(Lang, "after", std::string(CityField) + ZipField)); // for a moment the zip has no place
			CHECK_EQ(World.Told(), "0 of 0, 0");
			CHECK_EQ(World.Shown(World.Seller), AllOfCard() + " city zip");
			World.WriteBoth(Nothing, Nothing);
			CHECK_EQ(NoticesThere() + "; " + TellingActions(), "0, 0; 1, 1"); // not before it is saved
			CHECK_EQ(World.Told(), "1 of 1, 0");
			CHECK_EQ(LostIn(Notices()), "Post code, Town");
			SeeToNotices();
			FCardWorld::AddView(World.Screen, CallingIt("//field[@name='vat']", "Tax"));
			CHECK_EQ(World.Told(), "1 of 1, 1");
			World.WriteBoth(AtPlace(Lang, "after", ZipField), AtPlace(Lang, "after", CityField));
			CHECK_EQ(World.Told(), "0 of 0, 0");
		});

		Run("studio: of a screen that is itself at fault nobody is told anything until it is mended", []
		{
			const FToldWorld World;
			const std::string City = AtPlace(Lang, "after", CityField);
			World.WriteBoth("<data/>", City);
			PutRaw("ir_ui_view", World.OfCity, "arch_db", CallingIt("//field[@name='nowhere']", "x"));
			CHECK_EQ(World.Told(), "0 of 0, 0");
			PutRaw("ir_ui_view", World.OfCity, "arch_db", City);
			FCardWorld::AddView(World.Screen, CallingIt("//field[@name='vat']", "Tax"));
			CHECK_EQ(World.Told(), "1 of 1, 0");
			CHECK_EQ(LostIn(Notices()), "Post code");
		});

		Run("studio: what has no place any more is told once, in the same words, in whatever language the next change is made", []
		{
			AddFrench("Studio,CalledForm", "{0} (form)", "{0} (formulaire)");
			AddFrench("Studio,SomeLost", "This screen has changed since it was arranged in Studio, for example because an app was updated or removed. What was arranged there of this has no place on it any more: {0}. If that was meant to be, there is nothing to do. It comes back by itself with what it was about, unless somebody publishes the screen before. If something is missing now, arrange it in Studio again and publish the screen.", "Perdu : {0}.");
			const FToldWorld World;
			const std::string Nothing = "<data/>";
			World.WriteBoth(Nothing, Nothing, "fr");
			CHECK_EQ(World.Told(), "1 of 1, 0");
			const std::string Said = Notices();
			CHECK_EQ(Said.substr(0, Said.find(':')), "Contact (form)");
			CHECK_EQ(LostIn(Said), "Post code, Town");
			CHECK(Has(World.WorkOf(World.Ada, World.Screen)["unsure"].get<std::string>(), "Perdu")); // as whoever wrote the view reads it
			SeeToNotices();
			for (const char* Language : {"", "fr", "en_US"})
			{
				World.WriteBoth(Nothing, "<data><!-- " + std::string(Language) + " --></data>", Language);
				CHECK_EQ(World.Told(), "1 of 1, 1");
				CHECK_EQ(Notices(), Said);
			}
		});

		Run("studio: uninstalled, it leaves neither a notice nor the action that tells, also where that was asked to run", []
		{
			const FToldWorld World;
			CHECK_EQ(TellingActions(), "1, 0");
			World.WriteBoth("<data/>", AtPlace(Lang, "after", CityField));
			CHECK_EQ(World.Told(), "1 of 1, 0");
			World.WriteBoth("<data/>", "<data/>");
			CHECK_EQ(TellingActions(), "1, 1");
			std::string Why;
			CHECK(Host::Uninstall("studio", Why));
			CHECK_EQ(Why, std::string());
			CHECK_EQ(TellingActions(), "0, 0");
			CHECK_EQ(World.Told(), "0 of 0, 0");
		});
	}

	void UninstallTests()
	{
		Run("studio: uninstalled, it takes every layer along and the screens are as shipped", []
		{
			const FStudioWorld World;
			const std::string Contact = FStudioWorld::ScreenOf(World.Seller);
			const std::string Order = FStudioWorld::ScreenOf(World.Seller, "sale.order");
			const std::map<std::string, std::string> Views = FStudioWorld::ShippedViews();
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			CHECK_EQ(World.Publish(World.Ada, FJsonDoc::array({SetAttribute(FieldAt("partner_id"), "string", "Buyer")}), 0, "", World.OrderForm), 1);
			CHECK_EQ(World.Keep(World.Ada, "[]", 1).Error(), std::string());
			CHECK(World.LayerCount() == 2 && World.ScreenOf(World.Seller) != Contact && World.ScreenOf(World.Seller, "sale.order") != Order);
			std::string Why;
			CHECK(Host::Uninstall("studio", Why));
			CHECK_EQ(Why, std::string());
			CHECK_EQ(World.LayerCount(), 0);
			CHECK_EQ(World.ScreenOf(World.Seller), Contact);
			CHECK_EQ(World.ScreenOf(World.Seller, "sale.order"), Order);
			CHECK_EQ(Server::Handle("GET", "/studio", "").Status, 404);
			CHECK(Install({"studio"})); // it begins anew
			FJsonDoc Work = World.WorkOf(World.Admin);
			CHECK(Work["published"] == 0 && Work["draft"].is_null() && Work["history"] == FJsonDoc::array());
			const std::map<std::string, std::string> Again = FStudioWorld::ShippedViews();
			for (const auto& [View, Text] : Views)
			{
				CHECK(Again.contains(View) && Again.at(View) == Text);
			}
		});

		Run("studio: it is not uninstalled while other views inherit from what was made in it, and says which", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 0), 1);
			const st_id Layer = FStudioWorld::OnlyLayer().Id;
			const st_id First = FStudioWorld::AddLayer(Layer, CallingIt("//field[@name='vat']", "Tax"), "on Studio's");
			const st_id Second = FStudioWorld::AddLayer(First, CallingIt("//field[@name='lang']", "Tongue"), "on that one");
			const auto Refused = []
			{
				std::string Why;
				CHECK(!Host::Uninstall("studio", Why));
				return Why;
			};
			CHECK(Has(Refused(), "'on Studio's' (" + std::to_string(First) + "), 'on that one' (" + std::to_string(Second) + ")"));
			CHECK_EQ(World.OnlyLayer().Id, Layer);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).AttributeOf("email", "string"), "Write to");
			FStudioWorld::TakeAway("ir.ui.view", Second);
			FStudioWorld::TakeAway("ir.ui.view", First);
			const FRemote Made = FStudioWorld::Ask(World.Admin, "make_printed_document", FJsonDoc::array({"res.partner", "Card"}));
			CHECK_EQ(Made.Error(), std::string());
			const st_id Document = Made.Body["result"].get<st_id>();
			st_id OnDocument = 0;
			AsSystem([&](FEnv& Env) // one that is switched off counts too: the database asks for no more than the link
			{
				OnDocument = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "on the card"}, {"model", "res.partner"}, {"type", "document"}, {"mode", "extension"}, {"active", false}, {"inherit_id", FValue::Ref(Document)}, {"arch_db", "<data/>"}})).Id();
				Env.Commit();
			});
			CHECK(Has(Refused(), ": 'on the card' (" + std::to_string(OnDocument) + ")."));
			FStudioWorld::TakeAway("ir.ui.view", OnDocument);
			std::string Why;
			CHECK(Host::Uninstall("studio", Why));
			CHECK_EQ(Why, std::string());
		});

		Run("studio: an app whose screen was arranged can be uninstalled", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(FieldAt("partner_id"), "string", "Buyer")}), 0, "", World.OrderForm), 1);
			CHECK_EQ(World.Keep(World.Ada, "[]", 1, World.OrderForm).Error(), std::string());
			std::string Why;
			CHECK(Host::Uninstall("sale", Why)); // the model of the screen goes with it
			CHECK_EQ(Why, std::string());
			CHECK_EQ(World.LayerCount(), 1);
			CHECK_EQ(World.VersionCount(), 1);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Admin)).PlaceOf("phone"), "contact/-");
			CHECK(Host::Uninstall("stock", Why)); // which needs Contacts
			CHECK_EQ(World.LayerCount(), 1);
			CHECK(Host::Uninstall("contacts", Why)); // the screen goes, its model stays
			CHECK_EQ(Why, std::string());
			CHECK_EQ(World.LayerCount(), 0);
			CHECK_EQ(World.VersionCount(), 0);
			CHECK(Has(World.ScreenOf(World.Admin), "<form"));
		});

		Run("studio: a screen still opens when the app that added an arranged field to it is uninstalled", []
		{
			const FStudioWorld World;
			// The form is the contacts app's; what a customer brought in is on it because sale puts it there.
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({MoveTo(FieldAt("revenue"), "before", FieldAt("email")), SetAttribute(FieldAt("lang"), "string", "Speaks")}), 0), 1);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).PlaceOf("revenue"), "contact/-");
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			const FReadScreen Left(FStudioWorld::ScreenOf(World.Admin));
			CHECK(Left.Shows("email") && !Left.Shows("revenue"));
			CHECK_EQ(World.WorkOf(World.Admin)["published"], 1);
			// Of a draft, what still has its place and its role is left.
			const FJsonDoc Known = SetAttribute(FieldAt("lang"), "string", "Speaks");
			const FRemote Fitting = FStudioWorld::Ask(World.Admin, "fitting", FJsonDoc::array({World.Form, FJsonDoc::array({SetAttribute(FieldAt("revenue"), "string", "Brought in"), Known, KeepTo(FieldAt("vat"), {"sale.group_sale_salesman"})}).dump()}));
			CHECK_EQ(FJsonDoc::parse(Fitting.Body["result"].get<std::string>()), FJsonDoc::array({Known}));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 1), 2); // and can be put back as shipped
			CHECK(FReadScreen(World.ScreenOf(World.Admin)).AttributeOf("lang", "string").empty());
		});

		Run("studio: a draft is tried on its screen 200 times at the most, and what is undecided then is left out", []
		{
			const FStudioWorld World;
			// One that fits behind many that do not is the last to be tried: number 199 of 100 changes, number 201 of 101.
			const auto Kept = [&](size_t Misfits)
			{
				const FJsonDoc Known = SetAttribute(FieldAt("lang"), "string", "Speaks");
				FJsonDoc Changes(Misfits, MoveTo(FieldAt("nowhere"), "before", FieldAt("email")));
				Changes.push_back(Known);
				const FRemote Fitting = FStudioWorld::Ask(World.Admin, "fitting", FJsonDoc::array({World.Form, Changes.dump()}));
				CHECK_EQ(Fitting.Error(), std::string());
				return FJsonDoc::parse(Fitting.Body["result"].get<std::string>()) == FJsonDoc::array({Known});
			};
			CHECK(Kept(99));
			CHECK(!Kept(100));
		});

		Run("studio: what was arranged of an app's fields is there again when the app is back", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(FieldAt("revenue"), "string", "Brought in"), KeepTo(FieldAt("revenue"), {"base.group_system"}), SetAttribute(FieldAt("lang"), "string", "Speaks")}), 0), 1);
			CHECK(!FReadScreen(World.ScreenOf(World.Seller)).Shows("revenue"));
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Admin)).AttributeOf("lang", "string"), "Speaks");
			CHECK(Install({"sale"}, &Why));
			CHECK_EQ(Why, std::string());
			AsSystem([](FEnv& Env) // the role went with the app
			{
				const st_id Role = Env.Ref("sale.group_sale_salesman").Id();
				Base::Write(Base::Search(Env["res.users"], {{.Field = "login", .OperatorCode = ST_EQ, .Value = "sal"}}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const FReadScreen Back(FStudioWorld::ScreenOf(World.Admin));
			CHECK_EQ(Back.AttributeOf("revenue", "string"), "Brought in");
			CHECK_EQ(Back.AttributeOf("lang", "string"), "Speaks");
			CHECK(!FReadScreen(World.ScreenOf(LogIn("sal", SalPw))).Shows("revenue")); // still kept from the others
		});

		Run("studio: a column and a filter about an app's fields go with that app from screens it never touched, and come back with it", []
		{
			const FStudioWorld World;
			const st_id Search = FStudioWorld::ViewCalled("contacts.view_partner_search");
			const FJsonDoc Limit = FJsonDoc::parse(R"([["order_ids", "!=", false]])");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({NewFilter("studio_limit", Limit), NewFilter("studio_lang", "lang"), AddTo("field", "phone", "inside", ElementAt("search"))}), 0, "", Search), 1);
			CHECK(!FReadScreen(World.ScreenOf(World.Seller, "res.partner", "search")).Element("studio_limit", "filter").empty());
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			const FReadScreen Left(FStudioWorld::ScreenOf(World.Admin, "res.partner", "search"));
			CHECK(Left.Element("studio_limit", "filter").empty());
			CHECK(!Left.Element("studio_lang", "filter").empty() && Left.Shows("phone"));
			CHECK(Install({"sale"}, &Why));
			CHECK_EQ(Why, std::string());
			CHECK(!FReadScreen(World.ScreenOf(World.Admin, "res.partner", "search")).Element("studio_limit", "filter").empty());
		});

		Run("studio: an app with several views on an arranged screen takes nothing of the arrangement along", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			AsSystem([&](FEnv& Env) // a second view of the sale app's, which goes before the one with its field
			{
				const FRecordset Second = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "second"}, {"model", "res.partner"}, {"type", "form"}, {"inherit_id", FValue::Ref(World.Form)}, {"arch_db", CallingIt("//field[@name='lang']", "Tongue")}}));
				Base::Create(Env["ir.model.data"], Env.Vals({{"module", "sale"}, {"name", "second"}, {"model", "ir.ui.view"}, {"res_id", Second.Id()}}));
				Env.Commit();
			});
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Admin)).AttributeOf("lang", "string"), "Tongue");
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			const FReadScreen Left(FStudioWorld::ScreenOf(World.Admin));
			CHECK(Left.AttributeOf("lang", "string").empty() && !Left.Shows("revenue"));
			CHECK_EQ(Left.PlaceOf("phone"), "contact/-");
		});

		Run("studio: a screen made out of another one keeps opening when that one changes", []
		{
			const FStudioWorld World;
			const st_id Short = FStudioWorld::AddView(World.Form, CallingIt("//field[@name='lang']", "Tongue"), "primary", "res.partner", 1);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(FieldAt("revenue"), "string", "Brought in"), SetAttribute(FieldAt("phone"), "string", "Rings")}), 0, "", Short), 1);
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Admin)).AttributeOf("revenue", "string"), "Brought in");
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Admin)).AttributeOf("phone", "string"), "Rings");
		});

		Run("studio: publishing a screen leaves no screen made out of it that cannot be opened", []
		{
			const FStudioWorld World;
			const auto MadeOutOf = [&](st_id From, int Priority, const char* Place)
			{ return FStudioWorld::AddView(From, CallingIt(Place, "Changed"), "primary", "res.partner", Priority); };
			const FJsonDoc Corner = AddTo("group", "studio_corner", "after", FieldAt("email"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Corner}), 0), 1);
			// Arranged with what was arranged on the screen it is made of: what has no place without that is left out, the rest stays.
			const st_id Short = MadeOutOf(World.Form, 1, "//field[@name='lang']");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({MoveTo(FieldAt("phone"), "inside", ElementAt("group", "studio_corner")), SetAttribute(FieldAt("phone"), "string", "Rings")}), 0, "", Short), 1);
			CHECK(Has(FReadScreen(World.ScreenOf(World.Seller)).PlaceOf("phone"), "studio_corner"));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 1), 2);
			const FReadScreen Left(FStudioWorld::ScreenOf(World.Seller));
			CHECK(!Has(Left.PlaceOf("phone"), "studio_corner"));
			CHECK_EQ(Left.AttributeOf("phone", "string"), "Rings");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({Corner}), 2), 3);
			CHECK(Has(FReadScreen(World.ScreenOf(World.Seller)).PlaceOf("phone"), "studio_corner")); // it is back, and so is what was done with it
			// An app's screen, two steps away, cannot build on it: what was arranged comes after all that apps change.
			CHECK_ERROR("was not found", MadeOutOf(Short, 2, "//group[@name='studio_corner']"));
		});

		Run("studio: whoever arranges a screen sees the parts for roles that are not theirs too, with their numbers", []
		{
			const FStudioWorld World;
			FStudioWorld::AddView(World.Form, R"(<xpath expr="//field[@name='lang']" position="after"><separator name="for_sales" string="Sales" groups="sale.group_sale_salesman"/></xpath>)");
			CHECK(FReadScreen(World.ScreenOf(World.Ada)).Element("for_sales", "separator").empty());
			const FRemote Seen = FStudioWorld::Ask(World.Ada, "look", FJsonDoc::array({World.Form, "[]"}));
			CHECK_EQ(Seen.Status, 200);
			CHECK(!FReadScreen(Seen.Body["result"].get<std::string>()).Element("for_sales", "separator").empty());
		});

		Run("studio: the editor is shown a screen as people get it, with rules it can read", []
		{
			const FStudioWorld World;
			const FJsonDoc Rules = FJsonDoc::parse(R"([["name", "=", "S1"]])");
			const FRemote Seen = FStudioWorld::Ask(World.Ada, "look", FJsonDoc::array({FStudioWorld::ViewCalled("sale.view_order_search"), FJsonDoc::array({NewFilter("studio_rules", Rules)}).dump()}));
			CHECK_EQ(Seen.Error(), std::string());
			const FReadScreen Screen(Seen.Body["result"].get<std::string>());
			CHECK_EQ(Screen.AttributeOf("studio_rules", "domain-json", "filter"), Rules.dump());
		});

		Run("studio: views that inherit from each other in a circle are refused, not followed for ever", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 0), 1);
			const auto Inherit = [&](st_id View, st_id From)
			{ return On(World.Admin, "ir.ui.view", "write", {{"ids", {View}}, {"values", {{"inherit_id", From}}}}); };
			for (const st_id From : {World.Form, World.FormOfSale})
			{
				const FRemote Circle = Inherit(World.Form, From);
				CHECK_EQ(Circle.Status, 422);
				CHECK(Has(Circle.Error(), "circle"));
			}
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).PlaceOf("phone"), "contact/-");
		});
	}

	void AppsStudioTestsEach()
	{
		DraftTests();
		PublishTests();
		HistoryTests();
		ChangeTests();
		AddingTests();
		RefusalTests();
		AccessTests();
		LostRoleTests();
		ScreenTests();
		FittingTests();
		LostGroupTests();
		LostAppTests();
		KeptThingTests();
		CameSinceTests();
		KeptFrameTests();
		KeptFramePlaceTests();
		ChangedScreenDraftTests();
		LostPlaceTests();
		TellingTests();
		UninstallTests();
	}
} // namespace

extern const FArea AppsStudioTests;
constinit const FArea AppsStudioTests("studio", {}, AppsStudioTestsEach);
