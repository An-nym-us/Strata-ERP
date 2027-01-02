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
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	constexpr const char* Orders = "sale.action_orders";
	constexpr const char* NotThere = "What this button is to open or print is not there.";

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

	// ---- help, a picture, and the main one ----

	constexpr const char* NoChange = "This is no change Studio can make.";
	constexpr const char* HelpTooLong = "The help of a button is one line of at most 200 characters.";

	// The buttons an app has on a form, which all do the same: the first two in the bar, the third in the box, the last in lines.
	FJsonDoc TheirButton(int Nth)
	{
		return ElementAt("button", "action_new_order", Nth);
	}
	st_id FormOfFour()
	{
		const auto Theirs = [](const std::string& Words, const std::string& More)
		{ return R"(<button name="action_new_order" type="object" string=")" + Words + "\" " + More + "/>"; };
		return FormWith("<header>" + Theirs("First", R"(class="mine btn-primary wide")") + Theirs("Second", R"(class="oe_highlight mine")") + R"(</header><sheet><div name="button_box" class="oe_button_box">)" + Theirs("Smart", R"(class="oe_stat_button" icon="fa-truck" help="Theirs")") + R"(</div><field name="name"/><field name="child_ids"><list><field name="name"/>)" + Theirs("Line", "") + "</list></field></sheet>");
	}
	FRemote LookedAt(const FStudioWorld& World, st_id View, const FJsonDoc& Change)
	{
		return FStudioWorld::Ask(World.Admin, "look", FJsonDoc::array({View, FJsonDoc::array({Change}).dump()}));
	}
	// What the button with these words says once this is changed, which must go well.
	std::string SaidWith(const FStudioWorld& World, st_id View, const FJsonDoc& Change, const std::string& Words, const char* Attribute)
	{
		const FRemote Got = LookedAt(World, View, Change);
		CHECK_EQ(Got.Error(), std::string());
		const std::string Arch = Got.Status == 200 ? Got.Body["result"].get<std::string>() : std::string("<form/>");
		pugi::xml_document Document;
		CHECK(Document.load_buffer(Arch.data(), Arch.size()));
		return Document.select_node(("//button[@string='" + Words + "']").c_str()).node().attribute(Attribute).value();
	}

	void LookTests()
	{
		Run("studio buttons: the help of a button is one line of 200 characters at the most, quoted as any words", []
		{
			const FStudioWorld World;
			const st_id View = FormOfFour();
			std::string Longest;
			for (int Index = 0; Index < 200; ++Index)
			{
				Longest += "\xC3\xBC"; // counted are characters, not bytes
			}
			const auto Helped = [&](int Nth, const char* Words, const std::string& Help)
			{ return SaidWith(World, View, SetAttribute(TheirButton(Nth), "help", Help), Words, "help"); };
			CHECK(Helped(1, "First", Longest) == Longest);
			CHECK_EQ(Helped(1, "First", R"("a" & <b> 'c')"), std::string(R"("a" & <b> 'c')"));
			CHECK_EQ(Helped(3, "Smart", ""), std::string()); // the app has one, and none is shown
			CHECK_EQ(Helped(4, "Line", "Of a line"), std::string("Of a line"));
			for (const std::string& Wrong : {Longest + "u", std::string("One\nTwo")})
			{
				const FJsonDoc Change = SetAttribute(TheirButton(1), "help", Wrong);
				CHECK_EQ(LookedAt(World, View, Change).Error(), std::string(HelpTooLong));
				CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({Change}).dump(), 0, View).Error(), std::string(HelpTooLong));
			}
			CHECK_EQ(LookedAt(World, View, SetAttribute(FieldAt("name"), "help", Longest + "u")).Error(), std::string()); // that of a field may be longer
		});

		Run("studio buttons: a picture is one of the list, for a button in the box alone", []
		{
			const FStudioWorld World;
			const st_id View = FormOfFour();
			CHECK_EQ(SaidWith(World, View, SetAttribute(TheirButton(3), "icon", "clock"), "Smart", "icon"), std::string("clock"));
			CHECK_EQ(SaidWith(World, View, SetAttribute(TheirButton(3), "icon", ""), "Smart", "icon"), std::string());
			for (const char* Icon : {"rocket", "fa-truck", "Truck", "truck clock", R"(x" onclick=")"})
			{
				CHECK_EQ(std::string(Icon) + ": " + LookedAt(World, View, SetAttribute(TheirButton(3), "icon", Icon)).Error(), std::string(Icon) + ": " + NoChange);
			}
			CHECK_EQ(LookedAt(World, View, SetAttribute(FieldAt("name"), "icon", "clock")).Error(), std::string(NoChange));
			for (const int Elsewhere : {1, 4})
			{
				const FJsonDoc Change = SetAttribute(TheirButton(Elsewhere), "icon", "clock");
				CHECK_EQ(LookedAt(World, View, Change).Error(), std::string(NoChange));
				CHECK_EQ(World.Keep(World.Admin, FJsonDoc::array({Change}).dump(), 0, View).Error(), std::string()); // a draft may be put right yet
				CHECK_EQ(World.PublishDraft(World.Admin, 0, "", View).Error(), std::string(NoChange));
			}
		});

		Run("studio buttons: the main one gets one class and any other loses two, and every other class an app wrote stays", []
		{
			const FStudioWorld World;
			const st_id View = FormOfFour();
			const auto ClassOf = [&](int Nth, const char* Words, const char* Main)
			{ return SaidWith(World, View, SetAttribute(TheirButton(Nth), "main", Main), Words, "class"); };
			CHECK_EQ(ClassOf(1, "First", "0"), std::string("mine wide"));
			CHECK_EQ(ClassOf(1, "First", "1"), std::string("mine btn-primary wide"));
			CHECK_EQ(ClassOf(2, "Second", "0"), std::string("mine"));
			CHECK_EQ(ClassOf(2, "Second", "1"), std::string("oe_highlight mine btn-primary"));
			CHECK_EQ(SaidWith(World, View, SetAttribute(TheirButton(1), "main", "0"), "First", "main"), std::string()); // it is no attribute
			for (const char* Wrong : {"", "2", "true"})
			{
				CHECK_EQ(std::string(Wrong) + ": " + LookedAt(World, View, SetAttribute(TheirButton(1), "main", Wrong)).Error(), std::string(Wrong) + ": " + NoChange);
			}
			for (const FJsonDoc& Elsewhere : {TheirButton(3), TheirButton(4), FieldAt("name")})
			{
				CHECK_EQ(LookedAt(World, View, SetAttribute(Elsewhere, "main", "1")).Error(), std::string(NoChange));
			}
		});

		Run("studio buttons: that a button is the main one goes once an app takes it out of the bar, and is back with it", []
		{
			const FStudioWorld World;
			const st_id View = FormOfFour();
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(TheirButton(1), "main", "0"), SetAttribute(TheirButton(1), "help", "Ours")}), 0, "", View), 1);
			const std::string Before = World.OnlyLayer().Arch;
			CHECK(Has(Before, "btn-primary") && Has(Before, "Ours"));
			const st_id Moving = FStudioWorld::AddView(View, R"(<xpath expr="//field[@name='name']" position="before"><xpath expr="//button[@string='First']" position="move"/></xpath>)");
			const std::string After = World.OnlyLayer().Arch;
			CHECK(!Has(After, "btn-primary") && Has(After, "Ours"));
			CHECK_EQ(LostIn(Notices()), std::string("a button"));
			FStudioWorld::TakeAway("ir.ui.view", Moving);
			CHECK_EQ(World.OnlyLayer().Arch, Before);
		});
	}

	// ---- one that prints ----

	constexpr const char* OrderPaper = "sale.document_order";

	FJsonDoc PrintWork(const FJsonDoc& Document = OrderPaper)
	{
		return {{"does", "prints"}, {"document", Document}};
	}
	// One in the bar of the order form, with its words.
	FJsonDoc Printing(const FJsonDoc& Work, const std::string& Words = "Print")
	{
		return FJsonDoc::array({AddButton("studio_a", Work, ElementAt("header")), Called("studio_a", Words)});
	}
	// A company that arranges the form of its orders.
	struct FPrintWorld : FStudioWorld
	{
		st_id Order = 0;
		st_id Paper = 0;

		FPrintWorld() noexcept(false)
			: Order(ViewCalled("sale.view_order_form")), Paper(ViewCalled(OrderPaper))
		{
		}
		FPrintWorld(const FPrintWorld&) = delete;
		FPrintWorld& operator=(const FPrintWorld&) = delete;
		FPrintWorld(FPrintWorld&&) = delete;
		FPrintWorld& operator=(FPrintWorld&&) = delete;
		~FPrintWorld() = default;

		// What an administrator is told who puts this button on the form.
		[[nodiscard]] std::string Said(const FJsonDoc& Changes, const Server::FHeaders& Who, st_id View = 0) const
		{
			return Ask(Who, "look", FJsonDoc::array({View == 0 ? Order : View, Changes.dump()})).Error();
		}
		// A document made in Studio that nobody can print yet.
		[[nodiscard]] st_id Made(const char* Name) const
		{
			const FRemote Got = Ask(Admin, "make_printed_document", FJsonDoc::array({"sale.order", Name, ""}));
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["result"].get<st_id>() : 0;
		}
		// The names of the documents a button of a screen can print, or of the "texts" for its letter, as this person is told.
		[[nodiscard]] std::string Choices(const Server::FHeaders& Who, st_id View, const char* Kind = "documents") const
		{
			const FRemote Got = Ask(Who, "button_choices", FJsonDoc::array({View}));
			CHECK_EQ(Got.Error(), std::string());
			const FJsonDoc Told = FJsonDoc::parse(Got.Body["result"].get<std::string>());
			std::string Out;
			for (const FJsonDoc& One : Told[Kind])
			{
				Out += One["key"].dump() + " " + One["name"].get<std::string>() + "\n";
			}
			return Out;
		}
		// What the seller's button does on the form as it is now, "print 12"; " " where there is none.
		[[nodiscard]] std::string Button() const
		{
			const std::string Arch = ScreenOf(Seller, "sale.order");
			return SaidBy(Arch, "studio_a", "type") + " " + SaidBy(Arch, "studio_a", "name");
		}
		// The name of the file the seller gets who presses it.
		[[nodiscard]] std::string PrintedBy(const std::string& Number) const
		{
			const FRemote Got = On(Seller, "sale.order", "print", FJsonDoc{{"ids", FJsonDoc::array({Own})}, {"document", std::stoll(Number)}});
			CHECK_EQ(Got.Error(), std::string());
			return Got.Status == 200 ? Got.Body["name"].get<std::string>() : std::string();
		}
	};
	// Takes a document out of the Print menu.
	void TakeOutOfMenu(st_id Document)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["ir.ui.view"].Browse({Document}), Env.Vals({{"active", false}}));
			Env.Commit();
		});
	}

	// A document of orders as another app brings it, or brings it again after it was gone.
	void BringSlip()
	{
		AsSystem([](FEnv& Env)
		{
			Base::Unlink(Base::Search(Env["ir.model.data"], {{.Field = "module", .OperatorCode = ST_EQ, .Value = "loyalty"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "slip"}}));
			const st_id View = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "slip"}, {"model", "sale.order"}, {"type", "document"}, {"arch_db", "<document string=\"Slip\"><title string=\"Slip\"/></document>"}})).Id();
			Base::Create(Env["ir.model.data"], Env.Vals({{"module", "loyalty"}, {"name", "slip"}, {"model", "ir.ui.view"}, {"res_id", View}}));
			Env.Commit();
		});
	}

	void PrintTests()
	{
		Run("studio buttons: one that prints says which document, and nothing of a screen", []
		{
			const FPrintWorld World;
			const auto With = [](const char* Member, const FJsonDoc& Value)
			{
				FJsonDoc Work = PrintWork();
				Work[Member] = Value;
				return Work;
			};
			for (const FJsonDoc& Work : {FJsonDoc{{"does", "prints"}}, FJsonDoc{{"does", "prints"}, {"action", Orders}}, With("action", Orders), With("field", "partner_id"), With("text", 1), With("document", nullptr), With("document", ""), With("document", "x\" or 1=1"), With("document", 1.5), With("main", 1)})
			{
				CHECK_EQ(Work.dump() + World.Said(Printing(Work), World.Admin), Work.dump() + NoChange);
			}
			CHECK_EQ(World.Said(Printing(With("main", true)), World.Admin), std::string());
			CHECK_EQ(World.Said(Printing(With("ask", "Print it?")), World.Admin), std::string());
			CHECK_EQ(World.Said(Printing(PrintWork(World.Paper)), World.Admin), std::string());
			FJsonDoc InBox = Printing(PrintWork());
			const FJsonDoc Box = ElementAt("box");
			InBox.at(0).at("at") = Box;
			CHECK_EQ(World.Said(InBox, World.Admin), std::string(NoChange)); // the bar alone
		});

		Run("studio buttons: one that prints is written in one place, as the client reads it", []
		{
			const FPrintWorld World;
			FJsonDoc Work = PrintWork();
			Work["main"] = true;
			Work["ask"] = "Print it?";
			CHECK_EQ(World.Publish(World.Admin, Printing(Work, "Pack <1>"), 0, "", World.Order), 1);
			const std::string Arch = FStudioWorld::ScreenOf(World.Seller, "sale.order");
			CHECK_EQ(World.Button(), "print " + std::to_string(World.Paper));
			CHECK_EQ(SaidBy(Arch, "studio_a", "string") + " " + SaidBy(Arch, "studio_a", "class") + " " + SaidBy(Arch, "studio_a", "confirm"), std::string("Pack <1> btn-primary Print it?"));
		});

		Run("studio buttons: one that prints gives the right document to somebody without Studio, also when it left the Print menu and an app came", []
		{
			const FPrintWorld World;
			CHECK_EQ(World.Publish(World.Admin, Printing(PrintWork()), 0, "", World.Order), 1);
			CHECK_EQ(World.PrintedBy(std::to_string(World.Paper)), std::string("Quotation O-own.pdf"));
			TakeOutOfMenu(World.Paper);
			CHECK(Install({"loyalty"}));
			CHECK_EQ(World.Button(), "print " + std::to_string(World.Paper));
			CHECK_EQ(World.PrintedBy(std::to_string(World.Paper)), std::string("Quotation O-own.pdf"));
			CHECK(Has(World.Choices(World.Admin, World.Order), "\"sale.document_order\" Quotation / Order\n")); // it can be chosen as well
		});

		Run("studio buttons: a document that is gone, of others, of another model or never published is told in the same words", []
		{
			const FPrintWorld World;
			const st_id Note = World.Made("Note");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(ElementAt("document"), "string", "Order")}), 0, "", World.Paper), 1); // a layer of the kind "document"
			for (const FJsonDoc& Document : {FJsonDoc("sale.nothing"), FJsonDoc(999999), FJsonDoc(0), FJsonDoc(Note), FJsonDoc(FStudioWorld::OnlyLayer().Id), FJsonDoc(World.Order), FJsonDoc("sale.view_order_form"), FJsonDoc(Orders)})
			{
				CHECK_EQ(Document.dump() + World.Said(Printing(PrintWork(Document)), World.Admin), Document.dump() + NotThere);
			}
			CHECK_EQ(World.Said(Printing(PrintWork()), World.Ada), std::string(NotThere)); // she may not read orders
			const st_id Contact = FormWith("<header/><field name=\"name\"/>");
			CHECK_EQ(World.Said(Printing(PrintWork()), World.Admin, Contact), std::string(NotThere));
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(ElementAt("document"), "string", "Slip")}), 0, "", Note), 1);
			CHECK_EQ(World.Said(Printing(PrintWork(Note)), World.Admin), std::string());
			TakeOutOfMenu(Note);
			CHECK_EQ(World.Said(Printing(PrintWork(Note)), World.Admin), std::string());
		});

		Run("studio buttons: what can be printed is told by the names people know, and to nobody who may not read the records", []
		{
			const FPrintWorld World;
			const std::string Shipped = "\"sale.document_order\" Quotation / Order\n";
			const st_id Note = World.Made("Note");
			CHECK_EQ(World.Choices(World.Admin, World.Order), Shipped); // nobody published the other
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(ElementAt("document"), "string", "Slip")}), 0, "", Note), 1);
			CHECK_EQ(World.Choices(World.Admin, World.Order), Shipped + std::to_string(Note) + " Slip\n");
			CHECK_EQ(World.Choices(World.Ada, World.Order), std::string());
			const std::string OfContacts = World.Choices(World.Admin, World.Form);
			CHECK(Has(OfContacts, " Contact Card\n") && !Has(OfContacts, "sale.document_order") && !Has(OfContacts, "Slip"));
			CHECK_EQ(World.Ask(World.Seller, "button_choices", FJsonDoc::array({World.Order})).Status, 404);
		});

		Run("studio buttons: when a document is deleted the button to it goes and all else stays", []
		{
			const FPrintWorld World;
			const st_id Note = World.Made("Note");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(ElementAt("document"), "string", "Slip")}), 0, "", Note), 1);
			FJsonDoc Changes = Printing(PrintWork(Note));
			Changes.push_back(SetAttribute(FieldAt("date_order"), "string", "Day"));
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", World.Order), 1);
			CHECK_EQ(World.PrintedBy(std::to_string(Note)), std::string("O-own.pdf"));
			CHECK_EQ(World.Ask(World.Admin, "drop_printed_document", FJsonDoc::array({Note})).Error(), std::string());
			CHECK_EQ(World.Button(), std::string(" "));
			CHECK_EQ(FReadScreen(FStudioWorld::ScreenOf(World.Seller, "sale.order")).AttributeOf("date_order", "string"), std::string("Day"));
			const std::string Told = Notices();
			CHECK(Has(Told, ": Print: what it prints is not there.\n") && !Has(Told, "has no place on it"));
		});

		Run("studio buttons: one that prints goes with the app of its document and comes back with it", []
		{
			const FPrintWorld World;
			BringSlip();
			CHECK_EQ(World.Publish(World.Admin, Printing(PrintWork("loyalty.slip")), 0, "", World.Order), 1);
			CHECK(World.Button().starts_with("print "));
			const st_id Slip = FStudioWorld::ViewCalled("loyalty.slip");
			FStudioWorld::TakeAway("ir.ui.view", Slip);
			CHECK_EQ(World.Button(), std::string(" "));
			BringSlip();
			FStudioWorld::AddView(World.Order, CallingIt("//field[@name='date_order']", "Day")); // the screens are fitted when an app changes one
			CHECK_EQ(World.Button(), "print " + std::to_string(FStudioWorld::ViewCalled("loyalty.slip")));
			CHECK(!Has(Notices(), "is not there"));
		});

		Run("studio buttons: a colleague who may not read what a button prints arranges the rest, and cannot let it print something else", []
		{
			const FPrintWorld World;
			CHECK_EQ(World.Publish(World.Admin, Printing(PrintWork()), 0, "", World.Order), 1);
			FJsonDoc More = Printing(PrintWork());
			More.push_back(SetAttribute(FieldAt("date_order"), "string", "Day"));
			CHECK_EQ(World.Publish(World.Ada, More, 1, "", World.Order), 2);
			CHECK_EQ(World.Button(), "print " + std::to_string(World.Paper));
			CHECK_EQ(World.Said(Printing(PrintWork(World.Paper)), World.Ada), std::string(NotThere)); // the same one, but said anew
			CHECK_EQ(World.Said(Printing(OpenWork()), World.Ada), std::string(NotThere));
		});
	}

	// ---- one that gets a letter ready ----

	constexpr const char* OrderText = "sale.email_order";
	constexpr const char* NeedsMessages = "A letter needs the messages on this form.";

	FJsonDoc LetterWork(const FJsonDoc& Text = OrderText, const FJsonDoc& Document = nullptr)
	{
		FJsonDoc Out{{"does", "letter"}, {"text", Text}};
		if (!Document.is_null())
		{
			Out["document"] = Document;
		}
		return Out;
	}
	// How many letters there are, sent or not.
	int64_t LetterCount()
	{
		int64_t Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Base::SearchCount(Env["mail.mail"], FDomain()); });
		return Out;
	}
	// A text of nobody's for these records, by its number.
	st_id TextFor(const char* Model)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{
			Out = Base::Create(Env["mail.template"], Env.Vals({{"name", "Ours"}, {"model", Model}, {"body", "Hello"}})).Id();
			Env.Commit();
		});
		return Out;
	}

	void LetterTests()
	{
		Run("studio buttons: one that writes says which text it begins with, and which document goes with it", []
		{
			const FPrintWorld World;
			const auto With = [](const char* Member, const FJsonDoc& Value)
			{
				FJsonDoc Work = LetterWork();
				Work[Member] = Value;
				return Work;
			};
			for (const FJsonDoc& Work : {FJsonDoc{{"does", "letter"}}, FJsonDoc{{"does", "letter"}, {"document", OrderPaper}}, With("action", Orders), With("field", "partner_id"), With("text", "x\" or 1=1"), With("text", nullptr), With("document", nullptr), With("document", ""), With("main", "1"), FJsonDoc{{"does", "sends"}, {"text", OrderText}}})
			{
				CHECK_EQ(Work.dump() + World.Said(Printing(Work), World.Admin), Work.dump() + NoChange);
			}
			CHECK_EQ(World.Said(Printing(With("main", true)), World.Admin), std::string());
			FJsonDoc InBox = Printing(LetterWork());
			const FJsonDoc Box = ElementAt("box");
			InBox.at(0).at("at") = Box;
			CHECK_EQ(World.Said(InBox, World.Admin), std::string(NoChange)); // the bar alone
		});

		Run("studio buttons: one that writes is there for somebody without Studio, fills in the text, and pressing it sends nothing", []
		{
			const FPrintWorld World;
			CHECK_EQ(World.Publish(World.Admin, Printing(LetterWork(OrderText, OrderPaper), "Write"), 0, "", World.Order), 1);
			const st_id Text = FStudioWorld::ViewCalled(OrderText);
			CHECK_EQ(World.Button(), "email " + std::to_string(Text));
			CHECK_EQ(SaidBy(FStudioWorld::ScreenOf(World.Seller, "sale.order"), "studio_a", "document"), std::to_string(World.Paper));
			const int64_t Before = LetterCount();
			const FRemote Pressed = On(World.Seller, "sale.order", "call/message_text", FJsonDoc{{"ids", FJsonDoc::array({World.Own})}, {"args", FJsonDoc::array({Text, FJsonDoc::array()})}});
			CHECK_EQ(Pressed.Error(), std::string());
			CHECK(Pressed.Status == 200 && Has(Pressed.Body["result"].get<std::string>(), "Thank you for your order O-own"));
			CHECK_EQ(LetterCount(), Before);
			// Without a document none is named.
			CHECK_EQ(World.Publish(World.Admin, Printing(LetterWork(), "Write"), 1, "", World.Order), 2);
			CHECK_EQ(World.Button() + SaidBy(FStudioWorld::ScreenOf(World.Seller, "sale.order"), "studio_a", "document"), "email " + std::to_string(Text));
		});

		Run("studio buttons: a text or a document of a letter that is gone, of others or of another model is told in the same words", []
		{
			const FPrintWorld World;
			const st_id Note = World.Made("Note");
			for (const FJsonDoc& Work : {LetterWork("sale.nothing"), LetterWork(999999), LetterWork(TextFor("res.partner")), LetterWork(OrderPaper), LetterWork(OrderText, "sale.nothing"), LetterWork(OrderText, Note), LetterWork(OrderText, World.Order)})
			{
				CHECK_EQ(Work.dump() + World.Said(Printing(Work), World.Admin), Work.dump() + NotThere);
			}
			CHECK_EQ(World.Said(Printing(LetterWork()), World.Ada), std::string(NotThere)); // she may not read orders
			CHECK_EQ(World.Said(Printing(LetterWork(TextFor("sale.order"))), World.Admin), std::string());
		});

		Run("studio buttons: a letter needs the messages on the form, as it is with the changes", []
		{
			const FPrintWorld World;
			const st_id Text = TextFor("res.partner");
			const st_id Without = FormWith("<header/><field name=\"name\"/>");
			CHECK_EQ(World.Said(Printing(LetterWork(Text)), World.Admin, Without), std::string(NeedsMessages));
			const st_id Inside = FormWith("<header/><sheet><field name=\"name\"/></sheet><chatter/>");
			CHECK_EQ(World.Said(Printing(LetterWork(Text)), World.Admin, Inside), std::string());
			for (const auto& [View, Why] : std::vector<std::pair<st_id, std::string>>{{Without, "messages"}, {Inside, ""}})
			{
				const FRemote Got = World.Ask(World.Admin, "button_choices", FJsonDoc::array({View}));
				const FJsonDoc Told = FJsonDoc::parse(Got.Body["result"].get<std::string>());
				CHECK_EQ(Told["letters"].get<std::string>(), Why);
			}
		});

		Run("studio buttons: the texts for a letter are told by name, and to nobody who may not read the records", []
		{
			const FPrintWorld World;
			const st_id Ours = TextFor("sale.order");
			CHECK_EQ(World.Choices(World.Admin, World.Order, "texts"), std::to_string(Ours) + " Ours\n\"sale.email_quotation\" Sales: send a quotation\n\"sale.email_order\" Sales: send an order\n");
			CHECK_EQ(World.Choices(World.Ada, World.Order, "texts"), std::string());
		});

		Run("studio buttons: without the app for letters there is none, and that is said", []
		{
			Begin({"studio"});
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"password", AdminPw}, {"must_change_password", false}}));
				Env.Commit();
			});
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const st_id View = FormWith("<header/><field name=\"name\"/>");
			const FRemote Told = FStudioWorld::Ask(Admin, "button_choices", FJsonDoc::array({View}));
			CHECK_EQ(Told.Error(), std::string());
			const FJsonDoc Choices = FJsonDoc::parse(Told.Body["result"].get<std::string>());
			CHECK_EQ(Choices["letters"], "mail");
			CHECK_EQ(Choices["texts"].size(), size_t{0});
			CHECK_EQ(FStudioWorld::Ask(Admin, "look", FJsonDoc::array({View, Printing(LetterWork(1)).dump()})).Error(), std::string(NotThere));
		});

		Run("studio buttons: one that writes goes with its document and is told of by its words, a colleague arranges the rest", []
		{
			const FPrintWorld World;
			const st_id Note = World.Made("Note");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(ElementAt("document"), "string", "Slip")}), 0, "", Note), 1);
			FJsonDoc Changes = Printing(LetterWork(OrderText, Note), "Write");
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", World.Order), 1);
			Changes.push_back(SetAttribute(FieldAt("date_order"), "string", "Day"));
			CHECK_EQ(World.Publish(World.Ada, Changes, 1, "", World.Order), 2);
			CHECK_EQ(World.Said(Printing(LetterWork(OrderText)), World.Ada), std::string(NotThere)); // without the document it is another one
			CHECK_EQ(World.Said(Printing(LetterWork("sale.email_quotation", Note)), World.Ada), std::string(NotThere));
			CHECK_EQ(World.Ask(World.Admin, "drop_printed_document", FJsonDoc::array({Note})).Error(), std::string());
			CHECK_EQ(World.Button(), std::string(" "));
			CHECK_EQ(FReadScreen(FStudioWorld::ScreenOf(World.Seller, "sale.order")).AttributeOf("date_order", "string"), std::string("Day"));
			CHECK(Has(Notices(), ": Write: the text or the document of its letter is not there.\n"));
		});

		Run("studio buttons: when the text of a letter is deleted the daily look at the screens takes its button away and tells of it", []
		{
			const FPrintWorld World;
			const st_id Text = TextFor("sale.order");
			CHECK_EQ(World.Publish(World.Admin, Printing(LetterWork(Text), "Write"), 0, "", World.Order), 1);
			CHECK_EQ(World.Button(), "email " + std::to_string(Text));
			FStudioWorld::TakeAway("mail.template", Text);
			AsSystem([](FEnv& Env)
			{
				Base::RunAt(Env.Ref("studio.ir_cron_tell_of_screens"), Now());
				Env.Commit();
			});
			CHECK(Has(Notices(), ": Write: the text or the document of its letter is not there.\n"));
			CHECK_EQ(World.Button(), std::string(" "));
		});
	}

	// ---- those the engine makes by itself ----

	constexpr const char* TheirOrders = "sale.order.partner_id";

	// Names one, so that something can be said of it.
	FJsonDoc Counted(const std::string& Name = TheirOrders, const FJsonDoc& Place = ElementAt("box"))
	{
		return AddButton(Name, FJsonDoc{{"does", "counts"}}, Place);
	}
	// A form of contacts with an empty box, into which the engine puts its own.
	st_id FormWithBox()
	{
		return FormWith(R"(<header/><sheet><div name="button_box" class="oe_button_box"/><field name="name"/></sheet>)");
	}
	// The smart buttons of a form in their order: each with its words, those the engine put there in brackets.
	std::string SmartOn(const std::string& Arch)
	{
		pugi::xml_document Document;
		CHECK(Document.load_buffer(Arch.data(), Arch.size()));
		std::string Out;
		for (const pugi::xpath_node& Found : Document.select_nodes("//div[@name='button_box']/button"))
		{
			const pugi::xml_node Button = Found.node();
			const std::string Name = Button.attribute("name").value();
			Out += Button.attribute("made").empty() ? Name + "=" + Button.attribute("string").value() + " " : "(" + Name + ") ";
		}
		return Out;
	}
	// The same of a view as somebody gets it who works with it.
	std::string SmartFor(const Server::FHeaders& Who, st_id View)
	{
		const FRemote Got = On(Who, "res.partner", "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({View, "form"})})}});
		CHECK_EQ(Got.Error(), std::string());
		return SmartOn(Got.Status == 200 ? Got.Body["views"]["form"]["arch"].get<std::string>() : std::string("<form/>"));
	}

	void CountedTests()
	{
		Run("studio buttons: one the engine makes by itself is named, and is then called otherwise, put first and hidden like any other", []
		{
			const FPrintWorld World;
			const st_id View = FormWithBox();
			CHECK(Has(SmartFor(World.Seller, View), "(sale.order.partner_id)"));
			FJsonDoc Changes = FJsonDoc::array({Counted(), SetAttribute(ElementAt("button", TheirOrders), "string", "Buys")});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", View), 1);
			const std::string Shown = SmartFor(World.Seller, View);
			CHECK(Shown.starts_with("sale.order.partner_id=Buys ") && !Has(Shown, "(sale.order.partner_id)"));
			Changes.push_back(SetAttribute(ElementAt("button", TheirOrders), "invisible", "1"));
			CHECK_EQ(World.Publish(World.Admin, Changes, 1, "", View), 2);
			CHECK(!Has(SmartFor(World.Seller, View), TheirOrders));
		});

		Run("studio buttons: one the engine makes is named once, in the box, for a link that is there and that whoever arranges may read", []
		{
			const FPrintWorld World;
			const st_id View = FormWithBox();
			const auto Said = [&](const FJsonDoc& Changes)
			{ return World.Said(Changes, World.Admin, View); };
			CHECK_EQ(Said(FJsonDoc::array({Counted()})), std::string());
			CHECK_EQ(Said(FJsonDoc::array({Counted(), Counted()})), std::string("This button is on the screen already."));
			for (const char* Gone : {"sale.order.nothing", "no.model.partner_id", "sale.order.name", "sale.order.line.order_id"})
			{
				CHECK_EQ(std::string(Gone) + ": " + Said(FJsonDoc::array({Counted(Gone)})), std::string(Gone) + ": " + NotThere);
			}
			CHECK(Has(Said(FJsonDoc::array({Counted(TheirOrders, ElementAt("header"))})), "stands in no"));
			CHECK_EQ(World.Said(FJsonDoc::array({Counted()}), World.Ada, View), std::string(NotThere)); // she may not read orders
			const auto IsTold = [&](const Server::FHeaders& Who)
			{
				const FRemote Got = World.Ask(Who, "button_choices", FJsonDoc::array({View}));
				CHECK_EQ(Got.Error(), std::string());
				const FJsonDoc Told = FJsonDoc::parse(Got.Body["result"].get<std::string>());
				return std::ranges::any_of(Told["linked"], [](const FJsonDoc& One)
				{ return One["name"] == TheirOrders; });
			};
			CHECK(IsTold(World.Admin));
			CHECK(!IsTold(World.Ada));
		});

		Run("studio buttons: one in the lines of a form gets words, help and roles like any other", []
		{
			const FStudioWorld World;
			const st_id View = FormOfFour();
			const FJsonDoc InLines{{"tag", "button"}, {"name", "action_new_order"}, {"lines", "child_ids"}, {"nth", 1}};
			CHECK_EQ(SaidWith(World, View, SetAttribute(InLines, "help", "Of a line"), "Line", "help"), std::string("Of a line"));
			CHECK_EQ(SaidWith(World, View, SetAttribute(InLines, "string", "Ours"), "Ours", "name"), std::string("action_new_order"));
			CHECK_EQ(LookedAt(World, View, KeepTo(InLines, {"base.group_system"})).Error(), std::string());
		});
	}

	void AppsStudioButtonTestsEach()
	{
		CountedTests();
		LetterTests();
		PrintTests();
		LookTests();
		SayingTests();
		PlaceTests();
		OpeningTests();
		RightTests();
		LeavingTests();
	}
} // namespace

extern const FArea AppsStudioButtonTests;
constinit const FArea AppsStudioButtonTests("studio buttons", {}, AppsStudioButtonTestsEach);
