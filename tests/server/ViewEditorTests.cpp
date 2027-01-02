// A screen's XML changed from debug mode (src/server/ServerViewEditor.cpp, src/views/OwnChanges.cpp): who may, what is said to be
// wrong and at which line, what nobody may write into a screen, what an app's update leaves of it, and the ways back.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "views/OwnChanges.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using Server::FHeaders;

STRATA_STATIC_APP(AppTedit, "tedit", "1.0", "base")
{
	App.Model("t.edit").Field("name", Char()).Field("code", Char()).Field("size", Integer()).Field("day", Date()).Field("secret", Char().Groups("base.group_public")).Field("secret_day", Date().Groups("base.group_public")).Field("partner_id", Many2one("res.partner")).Field("line_ids", One2many("t.edit.line", "edit_id"));
	App.Model("t.edit.line").Field("name", Char()).Field("hidden", Char().Groups("base.group_public")).Field("edit_id", Many2one("t.edit")).Field("secret_id", Many2one("t.edit").Groups("base.group_public"));
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nedit,Edit,model_t_edit,base.group_user,1,1,1,1\nline,Line,model_t_edit_line,base.group_user,1,1,1,1\n");
	App.Data("views/views.xml", R"(<odoo>
		<record id="form" model="ir.ui.view"><field name="name">t.edit.form</field><field name="model">t.edit</field><field name="arch" type="xml">
			<form><sheet><group name="main"><field name="name"/><field name="secret"/></group></sheet></form>
		</field></record>
		<record id="form_code" model="ir.ui.view"><field name="name">t.edit.form.code</field><field name="model">t.edit</field><field name="inherit_id" ref="form"/><field name="arch" type="xml">
			<field name="name" position="after"><field name="code"/></field>
		</field></record>
		<record id="search" model="ir.ui.view"><field name="name">t.edit.search</field><field name="model">t.edit</field><field name="arch" type="xml">
			<search><field name="name"/><filter name="secret" string="By a kept day" date="secret_day"/></search>
		</field></record>
	</odoo>)");
}
// The next version of the app: its form has one field more, and nobody else's change is touched.
STRATA_STATIC_APP(AppTeditnext, "teditnext", "1.0", "tedit")
{
	App.Data("views/views.xml", R"(<odoo><record id="form_size" model="ir.ui.view"><field name="name">t.edit.form.size</field><field name="model">t.edit</field><field name="inherit_id" ref="tedit.form"/><field name="arch" type="xml">
		<field name="name" position="before"><field name="size"/></field>
	</field></record></odoo>)");
}

namespace
{
	// A change that shows the size behind the name.
	std::string AfterName()
	{
		return "<field name=\"name\" position=\"after\">\n  <field name=\"size\"/>\n</field>";
	}

	// What some work is refused with; empty when it is not.
	std::string Refusal(const std::function<void()>& Work)
	{
		try
		{
			Work();
		}
		catch (const FError& Problem)
		{
			return Problem.what();
		}
		return {};
	}

	struct FEditWorld : FLoginWorld
	{
		FHeaders Root = LogIn("admin", AdminPw);
		FHeaders Clerk = LogIn("sal", SalPw);
		st_id Form = 0;

		explicit FEditWorld(const FStrings& Apps = {"sale", "tedit"}) noexcept(false)
			: FLoginWorld(true, Apps)
		{
			AsSystem([&](FEnv& Env)
			{ Form = Env.Ref("tedit.form").Id(); });
		}
		FEditWorld(const FEditWorld&) = delete;
		FEditWorld& operator=(const FEditWorld&) = delete;
		FEditWorld(FEditWorld&&) = delete;
		FEditWorld& operator=(FEditWorld&&) = delete;
		~FEditWorld() = default;

		// Asks the editor about the form, or, with `More`, about what that says.
		[[nodiscard]] FRemote Ask(const std::string& What, const FJsonDoc& More = FJsonDoc::object()) const
		{
			return AskOf(Root, What, More);
		}
		static FRemote AskOf(const FHeaders& Who, const std::string& What, const FJsonDoc& More)
		{
			FJsonDoc Body{{"model", "t.edit"}, {"view_type", "form"}};
			Body.update(More);
			return AskAs(Who, "POST", "/api/debug/view" + What, Body);
		}
		[[nodiscard]] FRemote Try(const std::string& Arch, FJsonDoc More = FJsonDoc::object()) const
		{
			More["arch"] = Arch;
			return Ask("/try", More);
		}
		// Saves on what the screen is now.
		[[nodiscard]] FRemote Save(const std::string& Arch, FJsonDoc More = FJsonDoc::object()) const
		{
			const int64_t Version = Ask("", More).Body.at("version").get<int64_t>();
			More["version"] = Version;
			More["arch"] = Arch;
			return Ask("/save", More);
		}
		// The one thing wrong with a text: "line: why"; all of them where they are several.
		[[nodiscard]] std::string Wrong(const std::string& Arch, const FJsonDoc& More = FJsonDoc::object()) const
		{
			const FRemote Got = Try(Arch, More);
			CHECK_EQ(Got.Status, 200);
			CHECK(!Got.Body.contains("arch") && !Got.Body.contains("whole")); // nothing is drawn of what has faults
			CHECK_EQ(Save(Arch, More).Status, 422);
			const FJsonDoc& Faults = Got.Body.at("faults");
			return Faults.size() == 1 ? std::to_string(Faults.at(0).at("line").get<int>()) + ": " + Faults.at(0).at("why").get<std::string>() : Faults.dump();
		}
		// The screen somebody gets.
		static std::string Seen(const FHeaders& Who, const std::string& Model = "t.edit", const FJsonDoc& Context = FJsonDoc::object())
		{
			return On(Who, Model, "get_views", FJsonDoc{{"views", {{false, "form"}}}, {"context", Context}}).Body.at("views").at("form").at("arch");
		}
		static size_t OwnViews()
		{
			size_t Many = 0;
			AsSystem([&](FEnv& Env)
			{ Many = Base::Search(Env["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "strata.own_changes"}}.WithArchived()).Num(); });
			return Many;
		}
	};

	void WhoMayTests()
	{
		Run("view editor: a screen's XML is asked about, tried and changed by Settings alone, and by no program of its own rights", []
		{
			const FEditWorld World;
			for (const FHeaders& Who : {World.Clerk, LogIn("nia", NiaPw), LogIn("eva", EvaPw)})
			{
				CHECK_EQ(FEditWorld::AskOf(Who, "", FJsonDoc::object()).Status, 403);
				CHECK_EQ(FEditWorld::AskOf(Who, "/try", FJsonDoc{{"arch", ""}}).Status, 403);
				CHECK_EQ(FEditWorld::AskOf(Who, "/save", FJsonDoc{{"arch", AfterName()}, {"version", 0}}).Status, 403);
			}
			CHECK_EQ(FEditWorld::OwnViews(), 0U);
			CHECK_EQ(World.Ask("").Status, 200);
			CHECK_EQ(AskAs(World.Root, "GET", "/api/debug/view").Status, 405);
			CHECK_EQ(AskAs(World.Root, "GET", "/api/debug/view/save").Status, 405);
			CHECK_EQ(World.Ask("/other").Status, 404);
			CHECK_EQ(World.Ask("/try/more").Status, 404);
		});
		Run("view editor: what is asked wrongly is refused, and a view of another model is not one of this", []
		{
			const FEditWorld World;
			st_id Other = 0;
			AsSystem([&](FEnv& Env)
			{ Other = Env.Ref("base.view_users_form").Id(); });
			for (const FJsonDoc& Wrong : {FJsonDoc{{"model", 1}}, FJsonDoc{{"view_type", 1}}, FJsonDoc{{"view_id", 0}}, FJsonDoc{{"view_id", Other}}, FJsonDoc{{"view_id", 999999}}, FJsonDoc{{"what", 1}}, FJsonDoc{{"arch", ""}}})
			{
				CHECK_EQ(World.Ask("", Wrong).Status, 400);
			}
			CHECK_EQ(World.Ask("/try").Status, 400);
			CHECK_EQ(World.Ask("/try", FJsonDoc{{"arch", 1}}).Status, 400);
			CHECK_EQ(World.Ask("/try", FJsonDoc{{"arch", ""}, {"version", 0}}).Status, 400);
			CHECK_EQ(World.Ask("/save", FJsonDoc{{"arch", AfterName()}}).Status, 400);
			CHECK_EQ(World.Ask("/save", FJsonDoc{{"arch", AfterName()}, {"version", "0"}}).Status, 400);
			CHECK_EQ(World.Ask("", FJsonDoc{{"model", "no.such"}}).Status, 404);
			CHECK_EQ(World.Ask("", FJsonDoc{{"view_id", World.Form}}).Status, 200);
			CHECK_EQ(FEditWorld::OwnViews(), 0U);
		});
	}

	void KeepingTests()
	{
		Run("view editor: a change is tried without keeping anything, kept beside the app's views, seen by everybody at once and taken back", []
		{
			const FEditWorld World;
			const FJsonDoc Before = World.Ask("").Body;
			CHECK(Before.at("id") == World.Form && IsBlank(Before.at("arch")) && Before.at("version") == 0 && Before.at("history").empty() && Before.at("faults").empty());
			CHECK_EQ(Before.at("whole"), Before.at("shipped"));
			const FRemote Tried = World.Try(AfterName());
			CHECK(Tried.Status == 200 && Tried.Body.at("faults").empty() && Has(Tried.Body.at("arch").get<std::string>(), "size") && Has(Tried.Body.at("whole").get<std::string>(), "strata-from=\"own:2\""));
			CHECK(!Has(Tried.Body.at("arch").get<std::string>(), "strata-")); // the marks are the editor's
			CHECK(!Has(FEditWorld::Seen(World.Clerk), "size") && FEditWorld::OwnViews() == 0);

			const FRemote Saved = World.Save(AfterName());
			CHECK_EQ(Saved.Status, 200);
			CHECK(Saved.Body.at("arch") == AfterName() && Saved.Body.at("history").size() == 1 && Saved.Body.at("version") == Saved.Body.at("history").at(0).at("id"));
			CHECK(Saved.Body.at("shipped") == Before.at("shipped") && Has(Saved.Body.at("whole").get<std::string>(), "size"));
			CHECK_EQ(Saved.Body.at("history").at(0).at("create_uid").at("name"), "Administrator");
			CHECK(Has(FEditWorld::Seen(World.Clerk), "size"));
			CHECK_EQ(FEditWorld::Seen(World.Clerk).find("strata-"), std::string::npos);
			AsSystem([&](FEnv& Env)
			{ CHECK(!Has(std::string(Env["ir.ui.view"].Browse({World.Form}).Get("arch_db").AsStr()), "size")); }); // the app's own text is as it was

			// Changed again it is the same view; the same text once more is no change.
			const std::string Other = R"(<field name="code" position="attributes"><attribute name="string">Number</attribute></field>)";
			CHECK_EQ(World.Save(Other).Status, 200);
			CHECK(FEditWorld::OwnViews() == 1 && !Has(FEditWorld::Seen(World.Clerk), "size") && Has(FEditWorld::Seen(World.Clerk), "Number"));
			CHECK_EQ(World.Save(Other).Body.at("history").size(), 2U);

			const FRemote Back = World.Save("");
			CHECK(Back.Status == 200 && IsBlank(Back.Body.at("arch")) && Back.Body.at("whole") == Before.at("whole") && Back.Body.at("history").size() == 3 && IsBlank(Back.Body.at("history").at(0).at("arch")));
			CHECK(FEditWorld::OwnViews() == 0 && !Has(FEditWorld::Seen(World.Clerk), "Number"));
			CHECK_EQ(World.Save("<data/>").Status, 200); // nothing changed in it either
			CHECK_EQ(FEditWorld::OwnViews(), 0U);
		});
		Run("view editor: each part of the whole says which app's view wrote it, on which line, and what changed it since", []
		{
			const FEditWorld World;
			CHECK_EQ(World.Save("<field name=\"code\" position=\"attributes\">\n<attribute name=\"string\">Number</attribute></field>\n<field name=\"partner_id\" position=\"move\"/>").Status, 422);
			CHECK_EQ(World.Save("<field name=\"code\" position=\"attributes\">\n<attribute name=\"string\">Number</attribute></field>\n<group name=\"main\" position=\"after\">\n<field name=\"name\" position=\"move\"/></group>").Status, 200);
			const FJsonDoc Now = World.Ask("").Body;
			const std::string Whole = Now.at("whole");
			st_id Added = 0;
			AsSystem([&](FEnv& Env)
			{ Added = Env.Ref("tedit.form_code").Id(); });
			CHECK(Has(Whole, "<field name=\"code\" strata-from=\"" + std::to_string(Added) + ":"));
			CHECK(Has(Whole, "strata-changed=\"own:2\" string=\"Number\"") || Has(Whole, "string=\"Number\" strata-changed=\"own:2\""));
			CHECK(Has(Whole, "strata-changed=\"own:4\"")); // what was moved
			CHECK(Has(Whole, "<form strata-from=\"" + std::to_string(World.Form) + ":"));
			CHECK_EQ(Now.at("views").at(std::to_string(Added)), (FJsonDoc{{"name", "t.edit.form.code"}, {"app", "tedit"}}));
			CHECK_EQ(Now.at("views").size(), 2U);
			CHECK_EQ(Now.at("name"), "t.edit.form");
		});
		Run("view editor: who opened the screen before somebody else changed it is told who that was, and changes nothing", []
		{
			const FEditWorld World;
			CHECK_EQ(World.Save(AfterName()).Status, 200);
			const FRemote Late = World.Ask("/save", FJsonDoc{{"arch", ""}, {"version", 0}});
			CHECK_EQ(Late.Status, 409);
			CHECK_EQ(Late.Body.at("error").at("details").at("who").at("name"), "Administrator");
			CHECK(Has(FEditWorld::Seen(World.Clerk), "size"));
			// The first change of all, made twice from the same start.
			const int64_t Version = World.Ask("").Body.at("version");
			CHECK_EQ(World.Ask("/save", FJsonDoc{{"arch", ""}, {"version", Version}}).Status, 200);
			CHECK_EQ(World.Ask("/save", FJsonDoc{{"arch", ""}, {"version", Version}}).Status, 409);
		});
		Run("view editor: an app's update arrives under the changes, and one that no longer fits is left out and told at its line", []
		{
			const FEditWorld World;
			const std::string Mine = "<field name=\"code\" position=\"attributes\"><attribute name=\"string\">Number</attribute></field>\n<field name=\"name\" position=\"after\"><field name=\"day\"/></field>";
			CHECK_EQ(World.Save(Mine).Status, 200);
			CHECK(Install({"teditnext"}));
			CHECK(Has(FEditWorld::Seen(World.Clerk), "size") && Has(FEditWorld::Seen(World.Clerk), "Number"));
			CHECK(Has(World.Ask("").Body.at("shipped").get<std::string>(), "size"));
			AsSystem([&](FEnv& Env) { // the next version has no code on the form
				Base::Unlink(Env.Ref("tedit.form_code"));
				Env.Commit();
			});
			const std::string Seen = FEditWorld::Seen(World.Clerk);
			CHECK(!Has(Seen, "Number") && Has(Seen, "day"));
			const FJsonDoc Now = World.Ask("").Body;
			CHECK(Now.at("arch") == Mine && Now.at("faults").size() == 1 && Now.at("faults").at(0).at("line") == 1 && Has(Now.at("whole").get<std::string>(), "day"));
		});
		Run("view editor: a screen Strata makes from the fields is changed as well, until an app brings one of its own", []
		{
			const FEditWorld World;
			const FJsonDoc Line{{"model", "t.edit.line"}};
			CHECK(World.Ask("", Line).Body.at("id").is_null());
			const std::string Named = R"(<field name="name" position="attributes"><attribute name="string">Called</attribute></field>)";
			CHECK_EQ(World.Save(Named, Line).Status, 200);
			CHECK(Has(FEditWorld::Seen(World.Clerk, "t.edit.line"), "Called"));
			CHECK(!Has(FEditWorld::Seen(World.Clerk), "Called")); // of this model alone
			CHECK(!Has(On(World.Clerk, "t.edit.line", "get_views", FJsonDoc{{"views", {{false, "list"}}}}).Body.at("views").at("list").at("arch").get<std::string>(), "Called"));
			CHECK_EQ(World.Save(Named + "\n<field name=\"no_such\" position=\"after\"/>", Line).Body.at("error").at("details").at("faults").at(0).at("line"), 2);
			AsSystem([&](FEnv& Env)
			{
				CHECK(!Has(Core::ListOwnChanges(Env).at(0), "not in use"));
				Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "line"}, {"model", "t.edit.line"}, {"type", "form"}, {"arch_db", "<form><field name=\"name\"/></form>"}}));
				Env.Commit();
				CHECK(Has(Core::ListOwnChanges(Env).at(0), "not in use"));
			});
			CHECK(!Has(FEditWorld::Seen(World.Clerk, "t.edit.line"), "Called"));
			CHECK_EQ(World.Ask("", Line).Body.at("arch"), "");
		});
	}

	void FaultTests()
	{
		Run("view editor: what is wrong is told in plain words at its line, and nothing of it is kept", []
		{
			const FEditWorld World;
			const std::string Good = AfterName() + "\n"; // three lines
			const std::vector<std::pair<std::string, std::string>> Texts{
				{"\n<field name=\"name\" position=\"after\">", "2: An element is opened and never closed"},
				{Good + R"(<group name="main" position="inside"><field name="day"></group>)", "4: This closes an element that is not the one opened last"},
				{Good + "<field name=name position=\"after\"/>", "4: An attribute is not written as"},
				{Good + R"(<field name="name" position="after">a < b</field>)", "4: An element does not begin as"},
				{Good + "<!-- so", "4: A comment is not closed"},
				{"<!-- nothing -->", "1: There is no element in the text"},
				{Good + R"(<field name="name" name="code" position="after"/>)", "4: <field> has the attribute 'name' twice"},
				{Good + "<form><field name=\"name\"/></form>", "4: This is a whole <form>"},
				{Good + R"(<field name="gone" position="after"/>)", R"(4: the element <field name="gone" position="after"> was not found)"},
				{Good + R"(<field name="name" position="beside"/>)", "4: position=\"beside\" is not known"},
				{Good + "<field name=\"name\" position=\"after\">\n<field name=\"day\"/>\n<field name=\"no_such\"/></field>", "6: model 't.edit' has no field 'no_such'"},
				{Good + "<field name=\"name\" position=\"after\">\n<field name=\"day\" widget=\"priority\"/></field>", "5: widget=\"priority\" cannot draw the field 'day'"},
				{Good + "<field name=\"name\" position=\"after\">\n<button type=\"object\" name=\"no_such\"/></field>", "5: model 't.edit' has no method 'no_such'"},
				{Good + "<field name=\"name\" position=\"after\">\n<label for=\"no_such\"/></field>", "5: <label for=\"no_such\"> names no field"},
				{Good + "<field name=\"name\" position=\"after\">\n\n<label/></field>", "6: <label> has neither for nor string"},
				{Good + R"(<xpath expr="//group[" position="after"/>)", "4: "},
				{Good + R"(<field name="name" position="attributes"><attribute name="groups">base.group_system</attribute></field>)", "4: a layer cannot change the roles"},
				{"<form position=\"replace\"/>", "1: nothing would be left of the view"},
			};
			for (const auto& [Text, Said] : Texts)
			{
				const std::string Told = World.Wrong(Text);
				CHECK_EQ(Told.substr(0, Said.size()), Said);
			}
			CHECK_EQ(FEditWorld::OwnViews(), 0U);
			const FJsonDoc Two = World.Try("<field name=\"no_such\" position=\"after\"/>\n" + Good + R"(<field name="name" position="after"><field name="nor_this"/></field>)").Body.at("faults");
			CHECK(Two.size() == 2 && Two.at(0).at("line") == 1 && Two.at(0).at("change") == 0 && Two.at(1).at("line") == 5 && Two.at(1).at("change") == 2);
			const FJsonDoc Column = World.Try("  <field name=name/>").Body.at("faults").at(0);
			CHECK(Column.at("line") == 1 && Column.at("column").get<int>() > 3);
		});
		Run("view editor: the texts are in the language of who asks", []
		{
			const FEditWorld World;
			AddFrench("Base,XmlTwice", "<{0}> has the attribute '{1}' twice.", "<{0}> a deux fois l'attribut '{1}'.");
			const std::string Twice = R"(<field name="name" name="code"/>)";
			CHECK_EQ(World.Try(Twice, FJsonDoc{{"context", {{"lang", "fr"}}}}).Body.at("faults").at(0).at("why"), "<field> a deux fois l'attribut 'name'.");
			CHECK_EQ(World.Try(Twice).Body.at("faults").at(0).at("why"), "<field> has the attribute 'name' twice.");
		});
		Run("view editor: a field kept from who changes the screen is to them one that does not exist", []
		{
			const FEditWorld World;
			CHECK(!Has(World.Ask("").Body.at("whole").get<std::string>(), "secret") && !Has(World.Ask("").Body.at("shipped").get<std::string>(), "secret"));
			const auto Renamed = [](std::string Text, std::string_view From, std::string_view To)
			{
				for (size_t At = 0; (At = Text.find(From, At)) != std::string::npos; At += To.size())
				{
					Text.replace(At, From.size(), To);
				}
				return Text;
			};
			const auto AsIfNot = [&](const std::string& Text, const FJsonDoc& More = FJsonDoc::object())
			{
				CHECK_EQ(World.Wrong(Text, More), Renamed(World.Wrong(Renamed(Text, "secret", "nobody"), More), "nobody", "secret"));
			};
			AsIfNot(R"(<field name="name" position="after"><field name="secret"/></field>)");
			AsIfNot(R"(<field name="name" position="after"><field name="secret" widget="priority"/></field>)");
			AsIfNot(R"(<field name="name" position="after"><label for="secret"/></field>)");
			AsIfNot(R"(<field name="secret" position="after"/>)"); // it is on the form, for others
			AsIfNot(R"(<xpath expr="//field[@name='secret']" position="after"><field name="day"/></xpath>)");
			AsIfNot(R"(<field name="name" position="after"><field name="secret" position="move"/></field>)");
			// Of several faults the first is the same one, whether it names what is kept or what is not there.
			AsIfNot(R"(<field name="name" position="after"><button type="object" name="no_such"/><field name="secret"/></field>)");
			AsIfNot(R"(<field name="name" position="after"><field name="secret"/><button type="object" name="no_such"/></field>)");
			// A search's day, and the filter of an app by a day that is kept.
			const FJsonDoc Search{{"view_type", "search"}};
			CHECK(!Has(World.Ask("", Search).Body.at("whole").get<std::string>(), "secret"));
			AsIfNot(R"(<search position="inside"><filter name="when" string="When" date="secret_day"/></search>)", Search);
			AsIfNot(R"(<filter name="secret" position="after"><separator/></filter>)", Search);
			CHECK(World.Try("<search position=\"inside\"><filter name=\"when\" string=\"When\" date=\"day\"/></search>", Search).Body.at("faults").empty());
			// A smart button by a link that is kept.
			AsIfNot(R"(<sheet position="before"><div name="button_box"><button type="linked" name="t.edit.line.secret_id" string="Lines"/></div></sheet>)");
			CHECK(World.Try("<sheet position=\"before\"><div name=\"button_box\"><button type=\"linked\" name=\"t.edit.line.edit_id\" string=\"Lines\"/></div></sheet>").Body.at("faults").empty());
			// Inside a list of another model, too.
			const auto InLine = [](const char* Name)
			{ return std::string(R"(<field name="name" position="after"><field name="line_ids"><list><field name=")") + Name + "\"/></list></field></field>"; };
			CHECK_EQ(World.Wrong(InLine("hidden")), "1: model 't.edit.line' has no field 'hidden'");
			CHECK_EQ(World.Wrong(InLine("no_such")), "1: model 't.edit.line' has no field 'no_such'");
			CHECK(World.Try(InLine("name")).Body.at("faults").empty());
		});
		Run("view editor: a calendar's dates and a document's address name no field that is kept from who writes them", []
		{
			const FEditWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "days"}, {"model", "t.edit"}, {"type", "calendar"}, {"arch_db", R"(<calendar date_start="day"><field name="name"/></calendar>)"}}));
				Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "paper"}, {"model", "t.edit"}, {"type", "document"}, {"arch_db", "<document><field name=\"name\"/></document>"}}));
				Env.Commit();
			});
			const auto Told = [&](const char* Type, const std::string& Attribute, const std::string& Field)
			{
				const FJsonDoc Faults = World.Try("<" + std::string(Type) + " position=\"attributes\">\n<attribute name=\"" + Attribute + "\">" + Field + "</attribute></" + Type + ">", FJsonDoc{{"view_type", Type}}).Body.at("faults");
				return Faults.empty() ? std::string() : std::to_string(Faults.at(0).at("line").get<int>()) + ": " + Faults.at(0).at("why").get<std::string>();
			};
			CHECK_EQ(Told("calendar", "date_stop", "secret_day"), "2: date_stop=\"secret_day\" names no field of 't.edit'");
			CHECK_EQ(Told("calendar", "date_stop", "no_such"), "2: date_stop=\"no_such\" names no field of 't.edit'");
			CHECK_EQ(Told("calendar", "date_stop", "day"), "");
			CHECK_EQ(Told("document", "address", "secret"), "2: address=\"secret\" names no link of 't.edit' to a contact");
			CHECK_EQ(Told("document", "address", "no_such"), "2: address=\"no_such\" names no link of 't.edit' to a contact");
			CHECK_EQ(Told("document", "address", "partner_id"), "");
		});
	}

	void SafetyTests()
	{
		Run("view editor: nothing that runs, draws or loads by itself gets into a screen, by the editor or past it", []
		{
			const FEditWorld World;
			const auto Inside = [](const std::string& What)
			{ return "<field name=\"name\" position=\"after\">\n" + What + "</field>"; };
			const std::vector<std::string> Texts{
				Inside("<script>alert(1)</script>"),
				Inside("<SCRIPT src=\"x\"/>"),
				Inside("<svg:script/>"),
				Inside("<style>p{}</style>"),
				Inside("<iframe/>"),
				Inside("<object/>"),
				Inside("<div onclick=\"alert(1)\"/>"),
				Inside("<div OnMouseOver=\"alert(1)\"/>"),
				Inside("<div style=\"position:fixed\"/>"),
				Inside("<a href=\"https://example.com\">x</a>"),
				Inside("<div xlink:href=\"x\"/>"),
				Inside("<div formaction=\"x\"/>"),
				Inside("<div class=\"javascript:alert(1)\"/>"),
				Inside("<div class=\" java&#10;script:alert(1)\"/>"),
				Inside("<div class=\"data:text/html,x\"/>"),
				Inside("<div strata-from=\"1:1\"/>"),
				"<field name=\"name\" position=\"attributes\">\n<attribute name=\"onclick\">alert(1)</attribute></field>",
				"<field name=\"name\" position=\"attributes\">\n<attribute name=\"style\" add=\"x\"/></field>",
				"<field name=\"name\" position=\"attributes\">\n<attribute name=\"class\">javascript:alert(1)</attribute></field>",
			};
			for (const std::string& Text : Texts)
			{
				const FJsonDoc Faults = World.Try(Text).Body.at("faults");
				CHECK(!Faults.empty() && Faults.at(0).at("line") == 2 && Has(Faults.at(0).at("why").get<std::string>(), "cannot be in a screen"));
				CHECK_EQ(World.Save(Text).Status, 422);
				// Written as a view like any other, past the editor.
				const FRemote Past = On(World.Root, "ir.ui.view", "create", FJsonDoc{{"values", {{"name", "past"}, {"key", "strata.own_changes"}, {"layer", true}, {"mode", "extension"}, {"model", "t.edit"}, {"type", "form"}, {"inherit_id", World.Form}, {"arch_db", Text}}}});
				CHECK(Past.Status == 422 && Has(Past.Error(), "line 2"));
			}
			CHECK_EQ(FEditWorld::OwnViews(), 0U);
			// What only looks like one of them is written as before.
			for (const char* Fine : {"<div class=\"one\"/>", R"(<button type="object" name="copy" string="on"/>)", R"(<field name="day" options="{'on_day': 1}" on_change="1"/>)"})
			{
				const FJsonDoc Faults = World.Try(Inside(Fine)).Body.at("faults");
				CHECK(Faults.empty() || !Has(Faults.dump(), "cannot be in a screen"));
			}
		});
		Run("view editor: a text is as long and as deep as it may be, and no more; a sign no text has is refused", []
		{
			const FEditWorld World;
			const std::string Long = AfterName() + "<!--" + std::string(100000 - AfterName().size() - 7, 'x') + "-->";
			CHECK_EQ(Long.size(), 100000U);
			CHECK(World.Try(Long).Body.at("faults").empty());
			CHECK(Has(World.Wrong(Long + " "), "1: The changes are longer than 100"));
			const auto Deep = [](int Many)
			{
				std::string Text = R"(<field name="name" position="after">)";
				for (int At = 0; At < Many; ++At)
				{
					Text += "<div>";
				}
				for (int At = 0; At < Many; ++At)
				{
					Text += "</div>";
				}
				return Text + "</field>";
			};
			CHECK(World.Try(Deep(90)).Body.at("faults").empty());
			CHECK(Has(World.Wrong(Deep(100)), "too much for one screen"));
			CHECK(Has(World.Wrong(Deep(98)), "nested more than 100 deep")); // fits by itself, and not in the form
			CHECK(Has(World.Wrong("<field name=\"name\"\n position=\"after\">\x01</field>"), "2: There is a sign here"));
		});
		Run("view editor: many faults are told, up to fifty", []
		{
			const FEditWorld World;
			std::string Text = R"(<field name="name" position="after">)";
			for (int At = 0; At < 60; ++At)
			{
				Text += "<img/>";
			}
			CHECK_EQ(World.Try(Text + "</field>").Body.at("faults").size(), 50U);
		});
	}

	void WayBackTests()
	{
		Run("view editor: Settings can ask for any screen without the changes, and nobody else can", []
		{
			const FEditWorld World;
			CHECK_EQ(World.Save("<form position=\"inside\"><group string=\"Mine\"/></form>\n<group name=\"main\" position=\"attributes\"><attribute name=\"and_groups\">base.group_public</attribute></group>").Status, 200);
			const FJsonDoc Without{{"without_own_changes", true}};
			CHECK(!Has(FEditWorld::Seen(World.Root), "name=\"name\"") && Has(FEditWorld::Seen(World.Root), "Mine"));
			CHECK(Has(FEditWorld::Seen(World.Root, "t.edit", Without), "name=\"name\"") && !Has(FEditWorld::Seen(World.Root, "t.edit", Without), "Mine"));
			CHECK(!Has(FEditWorld::Seen(World.Clerk, "t.edit", Without), "name=\"name\"") && Has(FEditWorld::Seen(World.Clerk, "t.edit", Without), "Mine"));
			CHECK_EQ(FEditWorld::Seen(World.Root, "t.edit", FJsonDoc{{"without_own_changes", false}}), FEditWorld::Seen(World.Root));
		});
		Run("view editor: whoever runs the server lists the changed screens and takes one back, or all", []
		{
			const FEditWorld World;
			AsSystem([&](FEnv& Env)
			{
				CHECK(Core::ListOwnChanges(Env).empty());
				CHECK_EQ(Core::TakeBackOwnChanges(Env, "all"), 0U);
			});
			CHECK_EQ(World.Save(AfterName()).Status, 200);
			CHECK_EQ(World.Save("<field name=\"name\" position=\"attributes\"><attribute name=\"string\">A</attribute></field><field name=\"name\" position=\"after\"/>", FJsonDoc{{"model", "t.edit.line"}}).Status, 200);
			// What somebody calls themselves tells the console of the server nothing; the name is not kept.
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"name", "Bell\x1b[2J\nBook"}}));
				const std::string Line = Core::ListOwnChanges(Env).at(0);
				CHECK(Has(Line, "last by Bell") && Has(Line, "Book at 20"));
				CHECK_EQ(Line.find_first_of("\x1b\n"), std::string::npos);
			});
			AsSystem([&](FEnv& Env)
			{
				const std::vector<std::string> Lines = Core::ListOwnChanges(Env);
				CHECK_EQ(Lines.size(), 2U);
				CHECK(Has(Lines.at(0), "t.edit  form  1 change, last by Administrator at 20") && Has(Lines.at(1), "t.edit.line  form  2 changes"));
				const std::string First = Lines.at(0).substr(0, Lines.at(0).find(' '));
				CHECK(Has(Refusal([&]
				{ Core::TakeBackOwnChanges(Env, First + "," + std::to_string(World.Form)); }),
				          "no screen is changed under the number " + std::to_string(World.Form)));
				CHECK(Has(Refusal([&]
				{ Core::TakeBackOwnChanges(Env, "x"); }),
				          "under the number x"));
				CHECK_EQ(Core::ListOwnChanges(Env).size(), 2U);
				Base::Write(Env["ir.ui.view"].Browse({std::stoll(First)}), Env.Vals({{"active", false}}));
				CHECK(Has(Core::ListOwnChanges(Env).at(0), "(switched off)"));
				CHECK_EQ(Core::TakeBackOwnChanges(Env, First + ", " + First), 1U);
				CHECK_EQ(Core::ListOwnChanges(Env).size(), 1U);
				CHECK_EQ(Core::TakeBackOwnChanges(Env, "all"), 1U);
				Env.Commit();
			});
			CHECK(!Has(FEditWorld::Seen(World.Clerk), "size"));
		});
		Run("view editor: changes that were switched off are written on when the screen is changed again", []
		{
			const FEditWorld World;
			CHECK_EQ(World.Save(AfterName()).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Base::Search(Env["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "strata.own_changes"}}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK(!Has(FEditWorld::Seen(World.Clerk), "size"));
			CHECK_EQ(World.Ask("").Body.at("arch"), ""); // which its history says too
			CHECK_EQ(World.Save(AfterName()).Status, 200);
			CHECK(Has(FEditWorld::Seen(World.Clerk), "size") && FEditWorld::OwnViews() == 1);
		});
		Run("view editor: the changes go with their screen and keep no app from going, and there is one set of them for a screen", []
		{
			const FEditWorld World;
			CHECK_EQ(World.Save(AfterName()).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const auto Make = [&](st_id Of, bool bLayer, const char* Model, const char* Mode)
				{
					return Refusal([&]
					{ Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "second"}, {"key", "strata.own_changes"}, {"model", Model}, {"type", "form"}, {"inherit_id", Of != 0 ? FValue::Ref(Of) : FValue()}, {"mode", Mode}, {"layer", bLayer}, {"arch_db", AfterName()}})); });
				};
				const st_id Extension = Env.Ref("tedit.form_code").Id();
				CHECK(Has(Make(World.Form, true, "t.edit", "extension"), "has changes of its own already"));
				CHECK(Has(Make(Extension, true, "t.edit", "extension"), "that stands on its own where there is one"));
				CHECK(Has(Make(World.Form, false, "t.edit", "extension"), "are a layer"));
				CHECK(Has(Make(0, true, "t.edit.line", "primary"), "are a layer"));
				CHECK(!Make(0, true, "", "extension").empty());
				CHECK_EQ(Make(0, true, "t.edit.line", "extension"), "");
				CHECK(Has(Make(0, true, "t.edit.line", "extension"), "has changes of its own already"));
				CHECK_EQ(Make(0, true, "t.edit", "extension"), ""); // of the screen made from the fields, which is another one
				CHECK(Has(Refusal([&]
				{ Base::Write(Env["ir.ui.view"].Browse({Extension}), Env.Vals({{"key", "strata.own_changes"}})); }),
				          "are a layer")); // one of an app's is not made into one by its key alone
				Env.Rollback();
				Base::Unlink(Env["ir.ui.view"].Browse({Extension}) | Env["ir.ui.view"].Browse({World.Form}));
				CHECK(Base::Search(Env["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "strata.own_changes"}}).IsEmpty());
				CHECK(Base::Search(Env["ir.ui.view.change"], FDomain()).IsEmpty());
			});
		});
		Run("view editor: what was done is noted however it was done, by nobody's hand, and read by Settings alone", []
		{
			const FEditWorld World;
			CHECK_EQ(World.Save(AfterName()).Status, 200);
			st_id Own = 0;
			AsSystem([&](FEnv& Env)
			{ Own = Base::Search(Env["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "strata.own_changes"}}).Id(); });
			CHECK_EQ(On(World.Root, "ir.ui.view", "write", FJsonDoc{{"ids", {Own}}, {"values", {{"priority", 3}}}}).Status, 200);
			CHECK_EQ(World.Ask("").Body.at("history").size(), 1U);
			CHECK_EQ(On(World.Root, "ir.ui.view", "write", FJsonDoc{{"ids", {Own}}, {"values", {{"arch", "<field name=\"name\" position=\"replace\"/>"}}}}).Status, 200);
			CHECK_EQ(World.Ask("").Body.at("history").size(), 2U);
			CHECK_EQ(World.Ask("").Body.at("arch"), "<field name=\"name\" position=\"replace\"/>");
			CHECK_EQ(On(World.Root, "ir.ui.view", "unlink", FJsonDoc{{"ids", {Own}}}).Status, 200);
			CHECK_EQ(World.Ask("").Body.at("history").size(), 3U);
			CHECK_EQ(On(World.Root, "ir.ui.view.change", "search", FJsonDoc::object()).Body.at("ids").size(), 3U);
			CHECK_EQ(On(World.Clerk, "ir.ui.view.change", "search", FJsonDoc::object()).Status, 404); // there is no such thing for others
			CHECK(On(World.Root, "ir.ui.view.change", "create", FJsonDoc{{"values", {{"model", "t.edit"}}}}).Status >= 400);
			// Any other view leaves no such note.
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.ui.view"].Browse({World.Form}), Env.Vals({{"arch_db", R"(<form><field name="name"/><field name="code"/></form>)"}}));
				CHECK_EQ(Base::Search(Env["ir.ui.view.change"], FDomain()).Num(), 3U);
			});
		});
		Run("view editor: a view made out of another has changes of its own, and shows those of the other", []
		{
			const FEditWorld World;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				Second = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "second"}, {"model", "t.edit"}, {"type", "form"}, {"mode", "primary"}, {"priority", 90}, {"inherit_id", FValue::Ref(World.Form)}, {"arch_db", R"(<field name="name" position="attributes"><attribute name="string">Second</attribute></field>)"}})).Id();
				Env.Commit();
			});
			CHECK_EQ(World.Save(AfterName()).Status, 200);
			const FJsonDoc Of{{"view_id", Second}};
			CHECK_EQ(World.Save("<field name=\"size\" position=\"after\"><field name=\"day\"/></field>", Of).Status, 200);
			const FJsonDoc Now = World.Ask("", Of).Body;
			CHECK(Has(Now.at("whole").get<std::string>(), "day") && Has(Now.at("whole").get<std::string>(), "size") && Now.at("faults").empty());
			CHECK(!Has(Now.at("shipped").get<std::string>(), "size"));
			CHECK(!Has(FEditWorld::Seen(World.Clerk), "day") && FEditWorld::OwnViews() == 2);
			CHECK_EQ(World.Save("", Of).Status, 200);
			CHECK(FEditWorld::OwnViews() == 1 && Has(FEditWorld::Seen(World.Clerk), "size"));
		});
	}

	void SeenAtOnceTests()
	{
		Run("view editor: open screens are told once that a screen was changed, and of nothing else", []
		{
			const FEditWorld World;
			std::string Mark = AskAs(World.Clerk, "GET", "/api").Body.at("screens");
			CHECK(!Mark.empty());
			const auto IsNew = [&]
			{
				const FRemote Got = AskAs(World.Clerk, "POST", "/api/live", FJsonDoc{{"screens", Mark}});
				CHECK_EQ(Got.Status, 200);
				Mark = Got.Body.at("screens");
				return Got.Body.at("screens_new").get<bool>();
			};
			CHECK(!IsNew());
			CHECK_EQ(World.Save(AfterName()).Status, 200);
			CHECK(IsNew());
			CHECK(!IsNew());
			CHECK_EQ(World.Save("").Status, 200);
			CHECK(IsNew());
			CHECK_EQ(On(World.Clerk, "t.edit", "create", FJsonDoc{{"values", {{"name", "one"}}}}).Status, 200);
			CHECK(!IsNew());
			AsSystem([&](FEnv& Env) { // any view, whoever changes it
				Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "added"}, {"model", "t.edit"}, {"inherit_id", FValue::Ref(World.Form)}, {"arch_db", AfterName()}}));
				Env.Commit();
			});
			CHECK(IsNew());
			// A mark of another server says nothing of what changed there: the views themselves are asked, and are the same.
			Mark = Mark.substr(0, Mark.find('@')) + "@of another server";
			CHECK(!IsNew());
			Mark = "none";
			CHECK(IsNew());
			CHECK(!IsNew());
			CHECK(!AskAs(World.Clerk, "POST", "/api/live", FJsonDoc::object()).Body.contains("screens"));
			CHECK_EQ(AskAs(World.Clerk, "POST", "/api/live", FJsonDoc{{"screens", 1}}).Status, 400);
			AsSystem([&](FEnv& Env)
			{
				Env.SetSetting("live_screens", false);
				Env.Commit();
			});
			CHECK_EQ(AskAs(World.Clerk, "GET", "/api").Body.at("screens"), "");
			CHECK(AskAs(World.Clerk, "POST", "/api/live", FJsonDoc{{"screens", Mark}}).Body.contains("off"));
		});
	}
	void ServerViewEditorTestsEach()
	{
		WhoMayTests();
		KeepingTests();
		FaultTests();
		SafetyTests();
		WayBackTests();
		SeenAtOnceTests();
	}
} // namespace

extern const FArea ServerViewEditorTests;
constinit const FArea ServerViewEditorTests("view editor", {&AppTedit, &AppTeditnext}, ServerViewEditorTestsEach);
