// The buttons an administrator puts on a form in Studio (apps/studio, Buttons.h): what one may say, what it opens for whom, the
// windows made for those that open linked records, and what is left of them when an app, a screen or Studio goes.
#include "StudioWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	constexpr const char* Orders = "sale.action_orders";
	constexpr const char* NotThere = "What this button is to open is not there.";

	FJsonDoc OpenWork(const FJsonDoc& Action = Orders)
	{
		return {{"does", "open"}, {"action", Action}};
	}
	FJsonDoc LinkedWork(const FJsonDoc& Action = Orders, const std::string& Field = "partner_id")
	{
		return {{"does", "linked"}, {"action", Action}, {"field", Field}};
	}
	FJsonDoc AddButton(const std::string& Name, const FJsonDoc& Work, const FJsonDoc& Place = ElementAt("box"))
	{
		FJsonDoc Out = AddTo("button", Name, "inside", Place);
		Out["new"].update(Work);
		return Out;
	}
	FJsonDoc Called(const std::string& Name, const std::string& Words)
	{
		return SetAttribute(ElementAt("button", Name), "string", Words);
	}
	// One button in the box of the contact form, with its words.
	FJsonDoc OneButton(const FJsonDoc& Work, const std::string& Words = "Theirs")
	{
		return FJsonDoc::array({AddButton("studio_a", Work), Called("studio_a", Words)});
	}
	FJsonDoc AddBox(const char* Where, const FJsonDoc& Target)
	{
		return {{"do", "add"}, {"new", {{"tag", "box"}}}, {"where", Where}, {"at", Target}};
	}

	// What a button of a screen says, by the name that lasts.
	std::string SaidBy(const std::string& Arch, const std::string& Button, const char* Attribute)
	{
		pugi::xml_document Document;
		CHECK(Document.load_buffer(Arch.data(), Arch.size()));
		return Document.select_node(("//button[@id='" + Button + "']").c_str()).node().attribute(Attribute).value();
	}
	// The window a button opens for whoever asks.
	FRemote Opened(const Server::FHeaders& Who, const std::string& Arch, const std::string& Button = "studio_a")
	{
		return AskAs(Who, "GET", "/api/actions/" + SaidBy(Arch, Button, "name"), nullptr);
	}
	// How many windows there are, and how many of them are kept for buttons.
	std::string WindowCount()
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = std::to_string(Base::SearchCount(Env["ir.actions.act_window"], FDomain())) + " " + std::to_string(Base::SearchCount(Env["studio.button"], FDomain())); });
		return Out;
	}
	// The same after `More` buttons that need a window were published.
	std::string WithMore(const std::string& Count, int More)
	{
		const size_t Blank = Count.find(' ');
		return std::to_string(std::stoi(Count.substr(0, Blank)) + More) + " " + std::to_string(std::stoi(Count.substr(Blank + 1)) + More);
	}
	void WriteWindow(const char* Name, const char* Field, const char* Value)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env.Ref(Name), Env.Vals({{Field, Value}}));
			Env.Commit();
		});
	}
	FJsonDoc Fitting(const FStudioWorld& World, const Server::FHeaders& Who, const FJsonDoc& Changes)
	{
		const FRemote Got = FStudioWorld::Ask(Who, "fitting", FJsonDoc::array({World.Form, Changes.dump()}));
		CHECK_EQ(Got.Error(), std::string());
		return FJsonDoc::parse(Got.Body["result"].get<std::string>());
	}
	// What somebody is told of a window their buttons can open, by the name its app gave it; null where it is not among them.
	FJsonDoc OfferedTo(const FStudioWorld& World, const Server::FHeaders& Who, const std::string& Key)
	{
		const FRemote Got = FStudioWorld::Ask(Who, "screens_to_open", FJsonDoc::array({World.Form}));
		CHECK_EQ(Got.Error(), std::string());
		const FJsonDoc All = FJsonDoc::parse(Got.Body["result"].get<std::string>());
		const auto Found = std::ranges::find_if(All, [&](const FJsonDoc& One)
		{ return One["key"] == Key; });
		return Found == All.end() ? FJsonDoc() : *Found;
	}
	// A form of contacts with this in it, of no app.
	st_id FormWith(const std::string& Inside)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{
			Out = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "of nobody"}, {"model", "res.partner"}, {"type", "form"}, {"priority", 90}, {"arch_db", "<form>" + Inside + "</form>"}})).Id();
			Env.Commit();
		});
		return Out;
	}

	void SayingTests()
	{
		Run("studio buttons: a button says what it does and nothing else", []
		{
			const FStudioWorld World;
			const auto With = [](FJsonDoc Work, const char* Member, const FJsonDoc& Value)
			{
				Work[Member] = Value;
				return Work;
			};
			FJsonDoc NoAction = OpenWork();
			FJsonDoc NoField = LinkedWork();
			NoAction.erase("action");
			NoField.erase("field");
			const std::vector<FJsonDoc> Wrong{
				NoAction, NoField, With(OpenWork(), "does", "run"), With(OpenWork(), "does", ""), With(OpenWork(), "does", 5), With(OpenWork(), "field", "partner_id"), With(OpenWork(), "main", 1), With(OpenWork(), "ask", 5),
				With(OpenWork(), "type", "object"), With(LinkedWork(), "main", true), With(LinkedWork(), "field", "partner_id') or ('1"), With(LinkedWork(), "domain", "[]"), OpenWork("sale.action'orders"), OpenWork(""), OpenWork(1.5), OpenWork(nullptr), OpenWork(FJsonDoc::array({1}))};
			for (const FJsonDoc& Work : Wrong)
			{
				CHECK_EQ(Work.dump() + " " + std::to_string(World.Keep(World.Admin, OneButton(Work).dump()).Status), Work.dump() + " 422");
			}
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({AddButton("orders", OpenWork())}).dump()).Status, 422);                                      // no name of Studio's
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({AddButton("studio_a", OpenWork()), AddButton("studio_a", OpenWork())}).dump()).Status, 422); // two of one name
			CHECK_EQ(World.VersionCount(), 0);
			CHECK_EQ(World.Keep(World.Admin, OneButton(With(With(OpenWork(), "main", false), "ask", "")).dump()).Error(), std::string());
		});

		Run("studio buttons: its question has 300 characters at the most, its words 60, and a screen 20 buttons", []
		{
			const FStudioWorld World;
			const auto Asking = [](size_t Letters)
			{
				FJsonDoc Work = OpenWork();
				std::string Question;
				for (size_t Index = 0; Index < Letters; ++Index)
				{
					Question += "\xC3\xA9"; // counted are characters, not bytes
				}
				Work["ask"] = Question;
				return OneButton(Work).dump();
			};
			CHECK_EQ(World.Keep(World.Admin, Asking(300)).Error(), std::string());
			CHECK(Has(World.Keep(World.Admin, Asking(301)).Error(), "at most 300 characters"));
			FJsonDoc TwoLines = OpenWork();
			TwoLines["ask"] = "Really?\nReally?";
			CHECK_EQ(World.Keep(World.Admin, OneButton(TwoLines).dump()).Status, 422);

			FJsonDoc Many = FJsonDoc::array();
			for (int Index = 0; Index < 20; ++Index)
			{
				Many.push_back(AddButton("studio_" + std::to_string(Index), OpenWork()));
			}
			CHECK_EQ(World.Keep(World.Admin, Many.dump()).Error(), std::string());
			Many.push_back(AddButton("studio_20", OpenWork()));
			CHECK(Has(World.Keep(World.Admin, Many.dump()).Error(), "At most 20 buttons"));

			// Words are asked for when it is published: while they are typed there are none for a moment.
			for (const std::string& Words : {std::string(), std::string("  "), std::string(61, 'x')})
			{
				CHECK_EQ(World.Keep(World.Admin, OneButton(OpenWork(), Words).dump()).Error(), std::string());
				CHECK(Has(World.PublishDraft(World.Admin, 0).Error(), "Give the button words of its own"));
			}
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({AddButton("studio_a", OpenWork())}).dump()).Error(), std::string());
			CHECK_EQ(World.PublishDraft(World.Admin, 0).Status, 422);
			CHECK_EQ(World.Publish(World.Admin, OneButton(OpenWork(), std::string(60, 'x')), 0), 1);
		});

		Run("studio buttons: one that asks first is not published without its question", []
		{
			const FStudioWorld World;
			for (const char* Question : {"", "  "})
			{
				FJsonDoc Work = OpenWork();
				Work["ask"] = Question;
				CHECK_EQ(World.Keep(World.Admin, OneButton(Work).dump()).Error(), std::string()); // while it is typed
				CHECK(Has(World.PublishDraft(World.Admin, 0).Error(), "Write the question"));
			}
			CHECK_EQ(World.LayerCount(), 0);
		});

		Run("studio buttons: a draft that is kept with a button can be published, up to the last change there may be", []
		{
			const FStudioWorld World;
			FJsonDoc Many = OneButton(OpenWork());
			while (Many.size() < 999)
			{
				Many.push_back(SetAttribute(FieldAt("email"), "string", "x"));
			}
			CHECK_EQ(World.Publish(World.Admin, Many, 0), 1); // what says where the button leads is the thousandth
			Many.push_back(Many.back());
			CHECK_EQ(World.Keep(World.Admin, Many.dump(), 1).Status, 422);
		});

		Run("studio buttons: only a form has buttons", []
		{
			const FStudioWorld World;
			const st_id List = FStudioWorld::ViewCalled("contacts.view_partner_list");
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({AddButton("studio_a", OpenWork(), ElementAt("list"))}).dump(), 0, List).Status, 422);
			CHECK_EQ(World.Keep(World.Admin, "[]", 0, List).Error(), std::string());
		});
	}

	void PlaceTests()
	{
		Run("studio buttons: the bar comes before all there is on a form, and the box before all there is on its sheet", []
		{
			const FStudioWorld World;
			const st_id Bare = FormWith(R"(<sheet><h1><field name="name"/></h1><field name="email"/></sheet>)");
			const FJsonDoc Bar = AddTo("header", "studio_bar", "first", ElementAt("form"));
			const FRemote Got = FStudioWorld::Ask(World.Admin, "look", FJsonDoc::array({Bare, FJsonDoc::array({Bar, AddButton("studio_a", OpenWork(), ElementAt("header", "studio_bar")), AddBox("first", ElementAt("sheet")), AddButton("studio_b", LinkedWork())}).dump()}));
			CHECK_EQ(Got.Error(), std::string());
			const std::string Arch = Got.Body["result"].get<std::string>();
			pugi::xml_document Document;
			CHECK(Document.load_buffer(Arch.data(), Arch.size()));
			const pugi::xml_node Form = Document.document_element();
			const pugi::xml_node Sheet = Form.child("sheet");
			CHECK_EQ(std::string(Form.first_child().name()), std::string("header"));
			CHECK_EQ(std::string(Form.first_child().first_child().attribute("name").value()), std::string("studio_a"));
			CHECK_EQ(std::string(Sheet.first_child().attribute("class").value()), std::string("oe_button_box"));
			CHECK_EQ(std::string(Sheet.first_child().first_child().attribute("name").value()), std::string("studio_b"));
			CHECK_EQ(std::string(Sheet.last_child().attribute("name").value()), std::string("email"));

			// Where there is nothing yet, nothing is first.
			const st_id Empty = FormWith("");
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({Bar}).dump(), 0, Empty).Error(), std::string());
			CHECK_EQ(World.Ask(World.Admin, "look", FJsonDoc::array({Empty, FJsonDoc::array({Bar}).dump()})).Status, 422);
			CHECK_EQ(World.Ask(World.Admin, "look", FJsonDoc::array({Empty, FJsonDoc::array({AddTo("header", "studio_bar", "inside", ElementAt("form"))}).dump()})).Error(), std::string());
		});

		Run("studio buttons: a bar and a box stand nowhere else, and nothing else is put first", []
		{
			const FStudioWorld World;
			FJsonDoc NamedBox = AddBox("first", ElementAt("sheet"));
			NamedBox["new"]["name"] = "studio_box";
			for (const FJsonDoc& Change : {AddTo("header", "studio_bar", "first", ElementAt("sheet")), AddTo("header", "studio_bar", "before", ElementAt("sheet")), AddTo("header", "bar", "first", ElementAt("form")), AddTo("header", "studio_'", "first", ElementAt("form")), AddBox("first", ElementAt("group", "main")),
			                               AddBox("after", FieldAt("name")), NamedBox, AddTo("group", "studio_group", "first", ElementAt("sheet")), MoveTo(FieldAt("phone"), "first", ElementAt("sheet"))})
			{
				CHECK_EQ(Change.dump() + " " + std::to_string(World.Keep(World.Admin, FJsonDoc::array({Change}).dump()).Status), Change.dump() + " 422");
			}
		});

		Run("studio buttons: a button stands in the form's own bar or box, and never on the form of a line", []
		{
			const FStudioWorld World;
			const st_id Bare = FormWith(R"(<header><field name="type"/></header><sheet><div name="button_box"/><group name="who"><field name="email"/></group><field name="child_ids"><list><field name="name"/></list><form><header><field name="type"/></header><field name="name"/></form></field></sheet>)");
			const auto Beside = [](const FJsonDoc& Place)
			{
				FJsonDoc Out = AddButton("studio_a", OpenWork(), Place);
				Out["where"] = "before";
				return Out;
			};
			const auto LookAt = [&](const FJsonDoc& Changes)
			{ return FStudioWorld::Ask(World.Admin, "look", FJsonDoc::array({Bare, Changes.dump()})).Error(); };
			const FJsonDoc InBar = AddButton("studio_a", OpenWork(), ElementAt("header"));
			for (const FJsonDoc& Changes : {FJsonDoc::array({InBar}), FJsonDoc::array({Beside(FieldAt("type"))}), FJsonDoc::array({AddButton("studio_a", OpenWork())})})
			{
				CHECK_EQ(Changes.dump() + LookAt(Changes), Changes.dump());
			}
			for (FJsonDoc Changes : {FJsonDoc::array({AddButton("studio_a", OpenWork(), ElementAt("group", "who"))}), FJsonDoc::array({AddButton("studio_a", OpenWork(), ElementAt("sheet"))}), FJsonDoc::array({Beside(FieldAt("email"))}), FJsonDoc::array({AddButton("studio_a", OpenWork(), ElementAt("list"))}),
			                         FJsonDoc::array({AddButton("studio_a", OpenWork(), ElementAt("form", "", 2))}), FJsonDoc::array({AddButton("studio_a", OpenWork(), ElementAt("header", "", 2))}), FJsonDoc::array({InBar, MoveTo(ElementAt("button", "studio_a"), "inside", ElementAt("group", "who"))})})
			{
				CHECK_EQ(Changes.dump() + LookAt(Changes), Changes.dump() + "This is no change Studio can make.");
				Changes.push_back(Called("studio_a", "All"));
				CHECK_EQ(World.Keep(World.Admin, Changes.dump(), 0, Bare).Error(), std::string());
				CHECK_EQ(World.PublishDraft(World.Admin, 0, "", Bare).Error(), std::string("This is no change Studio can make."));
			}
			CHECK_EQ(World.LayerCount(), 0);
			// Of a draft that has such a one it is left out, and the rest stays.
			const FRemote Left = FStudioWorld::Ask(World.Admin, "fitting", FJsonDoc::array({Bare, FJsonDoc::array({InBar, AddButton("studio_b", OpenWork(), ElementAt("header", "", 2))}).dump()}));
			CHECK_EQ(FJsonDoc::parse(Left.Body["result"].get<std::string>()), FJsonDoc::array({InBar}));
		});

		Run("studio buttons: on a screen made out of this one a button is known by its lasting name, whatever it opens by now", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, OneButton(OpenWork()), 0), 1);
			const st_id Short = FStudioWorld::AddView(World.Form, CallingIt("//field[@name='lang']", "Tongue"), "primary", "res.partner", 1); // people get this one now
			CHECK_EQ(SaidBy(World.ScreenOf(World.Seller), "studio_a", "name"), std::to_string(World.ViewCalled(Orders)));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(ElementAt("button", "studio_a"), {"base.group_system"})}), 0, "", Short), 1);
			CHECK(!Has(World.ScreenOf(World.Seller), "studio_a"));
			CHECK_EQ(World.Publish(World.Admin, OneButton(OpenWork(Partners)), 1), 2);
			CHECK_EQ(SaidBy(World.ScreenOf(World.Admin), "studio_a", "name"), std::to_string(World.ViewCalled(Partners)));
			CHECK(!Has(World.ScreenOf(World.Seller), "studio_a"));
		});
	}

	void OpeningTests()
	{
		Run("studio buttons: one that opens linked records opens those of the record alone, and new ones belong to it", []
		{
			const FStudioWorld World;
			const std::string Before = WindowCount();
			FJsonDoc Work = LinkedWork();
			Work["ask"] = "Leave \"this\" & go?";
			CHECK_EQ(World.Keep(World.Admin, OneButton(Work).dump()).Error(), std::string());
			CHECK_EQ(SaidBy(World.Look(OneButton(Work)), "studio_a", "name"), std::string("studio_a")); // tried only, it leads nowhere
			CHECK_EQ(WindowCount(), Before);
			CHECK_EQ(World.PublishDraft(World.Admin, 0).Error(), std::string());
			CHECK_EQ(WindowCount(), WithMore(Before, 1));

			const std::string Arch = FStudioWorld::ScreenOf(World.Seller);
			CHECK_EQ(SaidBy(Arch, "studio_a", "type") + " " + SaidBy(Arch, "studio_a", "class") + " " + SaidBy(Arch, "studio_a", "string"), std::string("action oe_stat_button Theirs"));
			CHECK_EQ(SaidBy(Arch, "studio_a", "confirm"), std::string("Leave \"this\" & go?"));
			const FJsonDoc Window = Opened(World.Seller, Arch).Body;
			CHECK_EQ(Window["domain_text"], "[('state', '=', 'sale'), ('partner_id', '=', active_id)]");
			CHECK_EQ(Window["context_text"], "{'default_partner_id': active_id}");
			const FJsonDoc Shipped = AskAs(World.Seller, "GET", "/api/actions/" + std::to_string(FStudioWorld::ViewCalled(Orders)), nullptr).Body;
			for (const char* Same : {"name", "res_model", "view_mode", "limit", "help", "search_view_id"})
			{
				CHECK_EQ(Window[Same], Shipped[Same]);
			}
			CHECK_EQ(Shipped["domain_text"], "[('state', '=', 'sale')]"); // the app's own is as it was
		});

		Run("studio buttons: one that opens a window opens the app's own, and the main one stands out", []
		{
			const FStudioWorld World;
			const std::string Before = WindowCount();
			FJsonDoc Main = OpenWork();
			Main["main"] = true;
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({AddButton("studio_a", Main), Called("studio_a", "All"), AddButton("studio_b", OpenWork(World.ViewCalled(Orders))), Called("studio_b", "Again")}), 0), 1);
			CHECK_EQ(WindowCount(), Before);
			const std::string Arch = FStudioWorld::ScreenOf(World.Seller);
			const std::string Number = std::to_string(FStudioWorld::ViewCalled(Orders));
			CHECK_EQ(SaidBy(Arch, "studio_a", "name") + " " + SaidBy(Arch, "studio_a", "class"), Number + " btn-primary");
			CHECK_EQ(SaidBy(Arch, "studio_b", "name") + " " + SaidBy(Arch, "studio_b", "class"), Number + " ");
		});

		Run("studio buttons: the XML that is shown is the one that is stored, and says where a number is still to come", []
		{
			const FStudioWorld World;
			const std::string Before = WindowCount();
			FJsonDoc Changes = OneButton(LinkedWork());
			Changes.push_back(AddButton("studio_b", OpenWork()));
			Changes.push_back(Called("studio_b", "All"));
			const std::string Number = std::to_string(FStudioWorld::ViewCalled(Orders));
			const FJsonDoc Draft = World.Told("written", Changes);
			CHECK_EQ(Draft["numbered"], false);
			const std::string Whole = Draft["whole"].get<std::string>();
			CHECK_EQ(SaidBy(Whole, "studio_a", "name") + " " + SaidBy(Whole, "studio_b", "name"), "studio_a " + Number); // an app's own window is known
			CHECK_EQ(WindowCount(), Before);
			CHECK_EQ(World.Publish(World.Admin, Changes, 0), 1);
			const FJsonDoc Made = World.Told("written", Changes);
			CHECK_EQ(Made["numbered"], true);
			CHECK_EQ(Made["studio"].get<std::string>(), World.OnlyLayer().Arch);
			CHECK_EQ(SaidBy(Made["whole"].get<std::string>(), "studio_a", "name"), SaidBy(World.ScreenOf(World.Admin), "studio_a", "name"));
			CHECK_EQ(World.Told("written", EmailCalled("Mail"))["numbered"], true);
		});

		Run("studio buttons: what the window asks and starts with already stays beside the link, but for its searches", []
		{
			const FStudioWorld World;
			WriteWindow(Orders, "domain", " [('name', '!=', '] [ \\' '), ] ");
			WriteWindow(Orders, "context", "{'note': 'x', 'search_default_mine': 1, \"search_default_late\": 1}");
			CHECK_EQ(World.Publish(World.Admin, OneButton(LinkedWork()), 0), 1);
			const FJsonDoc Window = Opened(World.Admin, FStudioWorld::ScreenOf(World.Admin)).Body;
			CHECK_EQ(Window["domain_text"], "[('name', '!=', '] [ \\' '), ('partner_id', '=', active_id)]");
			CHECK_EQ(Window["context_text"], "{'note': 'x', 'search_default_mine': 1, \"search_default_late\": 1, 'default_partner_id': active_id, 'search_default_mine': 0, 'search_default_late': 0}");
		});

		Run("studio buttons: the window of a button stays the same one, goes with it, and is there again with an old version", []
		{
			const FStudioWorld World;
			const std::string Before = WindowCount();
			CHECK_EQ(World.Publish(World.Admin, OneButton(LinkedWork()), 0), 1);
			const std::string Number = SaidBy(FStudioWorld::ScreenOf(World.Seller), "studio_a", "name");
			CHECK_EQ(World.Publish(World.Admin, OneButton(LinkedWork(), "Their orders"), 1), 2);
			CHECK_EQ(SaidBy(World.ScreenOf(World.Seller), "studio_a", "name"), Number);
			CHECK_EQ(WindowCount(), WithMore(Before, 1));
			CHECK_EQ(World.Publish(World.Admin, OneButton(OpenWork()), 2), 3); // now it opens all of them
			CHECK_EQ(WindowCount(), Before);
			const FRemote Old = FStudioWorld::Ask(World.Admin, "content_of", FJsonDoc::array({World.Form, 1}));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::parse(Old.Body["result"].get<std::string>()), 3), 4);
			CHECK_EQ(Opened(World.Seller, World.ScreenOf(World.Seller)).Body["domain_text"], "[('state', '=', 'sale'), ('partner_id', '=', active_id)]");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 4), 5);
			CHECK_EQ(WindowCount(), Before);
		});
	}

	void RightTests()
	{
		Run("studio buttons: who may not read what a button opens is told the same as when it is not there", []
		{
			const FStudioWorld World;
			// Ada looks after the settings and does not sell.
			for (const FJsonDoc& Work : {OpenWork(), LinkedWork(), OpenWork("sale.nothing"), OpenWork(987654321), OpenWork("sale.view_order_form")})
			{
				CHECK_EQ(World.Keep(World.Ada, OneButton(Work).dump()).Error(), std::string(NotThere));
			}
			CHECK_EQ(World.Ask(World.Ada, "look", FJsonDoc::array({World.Form, OneButton(OpenWork()).dump()})).Error(), std::string(NotThere));
			CHECK_EQ(World.Keep(World.Admin, OneButton(OpenWork()).dump()).Error(), std::string());
		});

		Run("studio buttons: one that is published stays when somebody arranges the rest who could not have made it", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, OneButton(LinkedWork()), 0), 1);
			FJsonDoc More = OneButton(LinkedWork(), "Renamed");
			More.push_back(SetAttribute(FieldAt("email"), "string", "Write to"));
			CHECK_EQ(World.Publish(World.Ada, More, 1), 2);
			CHECK_EQ(Opened(World.Seller, World.ScreenOf(World.Seller)).Status, 200);
			// But it does what it did: another deed, or the same by another name, is one of hers.
			CHECK_EQ(World.Keep(World.Ada, OneButton(OpenWork()).dump(), 2).Error(), std::string(NotThere));
			FJsonDoc Second = OneButton(LinkedWork());
			Second.push_back(AddButton("studio_b", LinkedWork()));
			CHECK_EQ(World.Keep(World.Ada, Second.dump(), 2).Error(), std::string(NotThere));
			CHECK_EQ(Fitting(World, World.Ada, Second), OneButton(LinkedWork())); // of a draft of hers only that is left out
		});

		Run("studio buttons: an app's own button to linked records opens what it did when somebody renames it who may not read them", []
		{
			const FStudioWorld World;
			constexpr const char* Theirs = "sale.order.partner_id";
			const auto Says = [](const Server::FHeaders& Who)
			{
				const FReadScreen Screen(FStudioWorld::ScreenOf(Who));
				return Screen.AttributeOf(Theirs, "string", "button") + " " + Screen.AttributeOf(Theirs, "action", "button");
			};
			const std::string Window = std::to_string(FStudioWorld::ViewCalled("sale.action_partner_orders"));
			CHECK_EQ(Says(World.Admin), "Orders " + Window);
			CHECK_EQ(World.Publish(World.Ada, FJsonDoc::array({Called(Theirs, "Sold")}), 0), 1);
			CHECK_EQ(Says(World.Admin) + ", " + Says(World.Seller), "Sold " + Window + ", Sold " + Window);
			CHECK(FReadScreen(FStudioWorld::ScreenOf(World.Ada)).Element(Theirs, "button").empty());
		});

		Run("studio buttons: one to a window whose condition names what is kept from somebody is not there for them, and stays when they arrange the rest", []
		{
			const FStudioWorld World;
			KeepPartnersToSellers();
			const auto Shows = [](const Server::FHeaders& Who)
			{ return Has(FStudioWorld::ScreenOf(Who), "studio_a"); };
			CHECK_EQ(World.Publish(World.Admin, OneButton(OpenWork(Partners)), 0), 1);
			CHECK(Shows(World.Admin) && Shows(World.Seller) && !Shows(World.Ada));
			FJsonDoc More = OneButton(OpenWork(Partners));
			More.push_back(SetAttribute(FieldAt("email"), "string", "Write to"));
			CHECK_EQ(World.Publish(World.Ada, More, 1), 2);
			CHECK_EQ(FReadScreen(FStudioWorld::ScreenOf(World.Seller)).AttributeOf("email", "string"), std::string("Write to"));
			CHECK(Shows(World.Seller) && !Shows(World.Ada));
			// A new one of hers is refused as one that opens nothing.
			for (const FJsonDoc& Work : {OpenWork(Partners), LinkedWork(Partners, "parent_id")})
			{
				FJsonDoc Second = More;
				Second.push_back(AddButton("studio_b", Work));
				CHECK_EQ(World.Keep(World.Ada, Second.dump(), 2).Error(), std::string(NotThere));
				CHECK_EQ(World.Keep(World.Admin, Second.dump(), 2).Error(), std::string());
			}
		});

		Run("studio buttons: an editor that was open before a newer version came goes on with the button it has", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, OneButton(LinkedWork()), 0), 1);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 1), 2);
			FJsonDoc Hers = OneButton(LinkedWork());
			Hers.push_back(SetAttribute(FieldAt("email"), "string", "Write to"));
			CHECK_EQ(World.Ask(World.Ada, "look", FJsonDoc::array({World.Form, Hers.dump()})).Error(), std::string());
			CHECK_EQ(World.Keep(World.Ada, Hers.dump(), 1).Error(), std::string());
			CHECK_EQ(World.PublishDraft(World.Ada, 1).Status, 422); // somebody published meanwhile, which she is told first
			CHECK_EQ(World.PublishDraft(World.Ada, 2).Error(), std::string());
			CHECK_EQ(Opened(World.Seller, World.ScreenOf(World.Seller)).Status, 200);
			// What is only in somebody's draft, or on another screen, nobody has published here.
			FJsonDoc Other = OneButton(LinkedWork());
			Other[0]["new"]["name"] = "studio_b";
			CHECK_EQ(World.Keep(World.Admin, Other.dump(), 3).Error(), std::string());
			CHECK_EQ(World.Keep(World.Ada, Other.dump(), 3).Error(), std::string(NotThere));
			const st_id Bare = FormWith(R"(<div name="button_box"/><field name="name"/>)");
			CHECK_EQ(World.Keep(World.Ada, OneButton(LinkedWork()).dump(), 0, Bare).Error(), std::string(NotThere));
		});

		Run("studio buttons: only a stored link to the screen's own records leads to linked ones, and no window that is about a record", []
		{
			const FStudioWorld World;
			for (const FJsonDoc& Work : {LinkedWork(Orders, "user_id"), LinkedWork(Orders, "name"), LinkedWork(Orders, "nowhere"), LinkedWork("sale.action_partner_orders"), OpenWork("sale.action_partner_orders"), LinkedWork(Partners, "child_ids")})
			{
				CHECK_EQ(Work.dump() + " " + World.Keep(World.Admin, OneButton(Work).dump()).Error(), Work.dump() + " " + NotThere);
			}
			CHECK_EQ(World.Keep(World.Admin, OneButton(LinkedWork(Partners, "parent_id")).dump()).Error(), std::string());
			// Who made a record is asked of no index.
			const st_id Users = FStudioWorld::ViewCalled("base.view_users_form");
			CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({AddBox("inside", ElementAt("form")), AddButton("studio_a", LinkedWork(Orders, "create_uid"))}).dump(), 0, Users).Error(), std::string(NotThere));
			// Nothing can be put into a condition that is no plain list.
			WriteWindow(Orders, "domain", "[('name', '!=', False)] + []");
			CHECK_EQ(World.Keep(World.Admin, OneButton(LinkedWork()).dump()).Error(), std::string(NotThere));
			CHECK_EQ(World.Keep(World.Admin, OneButton(OpenWork()).dump()).Error(), std::string());
		});

		Run("studio buttons: offered is what stands in the menus and the person may read, by the name its app gave it", []
		{
			const FStudioWorld World;
			const FJsonDoc Told = OfferedTo(World, World.Admin, Orders);
			CHECK_EQ(Told["action"], World.ViewCalled(Orders));
			CHECK_EQ(Told["model"], "sale.order");
			CHECK(Has(Told["links"].dump(), "\"partner_id\"") && !Has(Told["links"].dump(), "\"user_id\""));
			CHECK(!OfferedTo(World, World.Admin, Partners).is_null() && !OfferedTo(World, World.Ada, Partners).is_null());
			CHECK(OfferedTo(World, World.Admin, "sale.action_partner_orders").is_null()); // in no menu, and about one record
			CHECK(OfferedTo(World, World.Ada, Orders).is_null());
			// Nor is one she may read the records of, whose condition names what is kept from her.
			KeepPartnersToSellers();
			CHECK(!OfferedTo(World, World.Admin, Partners).is_null() && OfferedTo(World, World.Ada, Partners).is_null());
			CHECK_EQ(World.Ask(World.Seller, "screens_to_open", FJsonDoc::array({World.Form})).Status, 404);
		});
	}

	void LeavingTests()
	{
		Run("studio buttons: one whose app goes is off the screen by itself, and back with the app", []
		{
			const FStudioWorld World;
			FJsonDoc Changes = OneButton(LinkedWork());
			Changes.push_back(SetAttribute(FieldAt("email"), "string", "Write to"));
			CHECK_EQ(World.Publish(World.Admin, Changes, 0), 1);
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			const std::string Without = FStudioWorld::ScreenOf(World.Admin);
			CHECK(!Has(Without, "studio_a"));
			CHECK_EQ(FReadScreen(Without).AttributeOf("email", "string"), std::string("Write to"));
			CHECK(Has(WindowCount(), " 0"));
			CHECK(Install({"sale"}));
			AsSystem([](FEnv& Env) // the role went with the app
			{
				const st_id Role = Env.Ref("sale.group_sale_salesman").Id();
				Base::Write(Base::Search(Env["res.users"], {{.Field = "login", .OperatorCode = ST_EQ, .Value = "sal"}}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const Server::FHeaders Seller = LogIn("sal", SalPw);
			CHECK_EQ(Opened(Seller, World.ScreenOf(Seller)).Body["domain_text"], "[('state', '=', 'sale'), ('partner_id', '=', active_id)]");
		});

		Run("studio buttons: what an app changes of its window is in the window of a button too, and one that was lost is made again", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, OneButton(LinkedWork()), 0), 1);
			const std::string Number = SaidBy(FStudioWorld::ScreenOf(World.Seller), "studio_a", "name");
			WriteWindow(Orders, "domain", "[('state', '=', 'sale')]");
			FStudioWorld::AddView(World.Form, CallingIt("//field[@name='phone']", "Call")); // the screens are fitted when an app changes one
			const FJsonDoc Window = Opened(World.Seller, FStudioWorld::ScreenOf(World.Seller)).Body;
			CHECK_EQ(std::to_string(Window["id"].get<int64_t>()), Number);
			CHECK_EQ(Window["domain_text"], "[('state', '=', 'sale'), ('partner_id', '=', active_id)]");

			FStudioWorld::TakeAway("ir.actions.act_window", std::stoll(Number));
			FStudioWorld::AddView(World.Form, CallingIt("//field[@name='vat']", "Tax"));
			const std::string Arch = FStudioWorld::ScreenOf(World.Seller);
			CHECK(SaidBy(Arch, "studio_a", "name") != Number);
			CHECK_EQ(Opened(World.Seller, Arch).Status, 200);
		});

		Run("studio buttons: a button whose window is gone is told of by its words", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, OneButton(LinkedWork()), 0), 1);
			FStudioWorld::TakeAway("ir.actions.act_window", FStudioWorld::ViewCalled(Orders));
			FStudioWorld::AddView(World.Form, CallingIt("//field[@name='vat']", "Tax"));
			CHECK_EQ(SaidBy(FStudioWorld::ScreenOf(World.Seller), "studio_a", "name"), std::string());
			CHECK_EQ(LostIn(Notices()), "Theirs");
		});

		Run("studio buttons: no window is left of a screen that goes, nor of Studio", []
		{
			const FStudioWorld World;
			const std::string Before = WindowCount();
			const st_id Bare = FormWith("<sheet><field name=\"name\"/></sheet>");
			const FJsonDoc Changes = FJsonDoc::array({AddBox("first", ElementAt("sheet")), AddButton("studio_a", LinkedWork()), Called("studio_a", "Theirs")});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", Bare), 1);
			CHECK_EQ(World.Publish(World.Admin, OneButton(LinkedWork()), 0), 1);
			CHECK_EQ(WindowCount(), WithMore(Before, 2));
			FStudioWorld::TakeAway("ir.ui.view", Bare);
			CHECK_EQ(WindowCount(), WithMore(Before, 1));
			std::string Why;
			CHECK(Host::Uninstall("studio", Why));
			CHECK_EQ(Why, std::string());
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(std::to_string(Base::SearchCount(Env["ir.actions.act_window"], FDomain())) + " 0", Before); });
		});
	}

	void AppsStudioButtonTestsEach()
	{
		SayingTests();
		PlaceTests();
		OpeningTests();
		RightTests();
		LeavingTests();
	}
} // namespace

extern const FArea AppsStudioButtonTests;
constinit const FArea AppsStudioButtonTests("studio buttons", {}, AppsStudioButtonTestsEach);
