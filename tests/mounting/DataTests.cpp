// What apps ship besides code: data files, upgrades, sequences, jobs, texts, views, menus and actions.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "base/models/ir_cron.h"
#include "base/models/ir_model.h"
#include "base/models/ir_sequence.h"
#include "base/models/ir_ui_menu.h"
#include "base/models/res_company.h"
#include "basics/PythonText.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "mounting/Apps.h"
#include "mounting/DataLoad.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <limits>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "TData"

struct FTSkill : TModel<FTSkill>
{
	STRATA_MODEL_CLASS(FTSkill)
	static constexpr auto _name = "t.skill";

	FChar Name = Char("name").Required();
};

struct FTMember : TModel<FTMember>
{
	STRATA_MODEL_CLASS(FTMember)
	static constexpr auto _name = "t.member";

	FChar Name = Char("name").Required();
	FChar Badge = Char("badge");
	FBoolean Active = Boolean("active").Default(true);
	FMany2one TeamId = Many2one("team_id", "t.team").OnDelete(Cascade);

	STRATA_METHOD("say_hello", SayHello)
	std::string SayHello_Implementation()
	{
		return "Hello from a member";
	}
};

struct FTTeam : TModel<FTTeam>
{
	STRATA_MODEL_CLASS(FTTeam)
	static constexpr auto _name = "t.team";
	static constexpr auto _description = "Team";
	static constexpr auto _order = "id";

	FChar Name = Char("name").Required().String("Team name").Help("What the team is called");
	FChar Code = Char("code");
	FInteger Size = Integer("size").Default(1);
	FBoolean Remote = Boolean("remote");
	FDate Founded = Date("founded");
	FFloat Budget = Float("budget");
	FSelection Kind = Selection("kind", {{"core", "Core"}, {"guest", "Guest"}}).Default("guest");
	FHtml Notes = Html("notes");
	TMany2one<FTTeam> ParentId = Many2one("parent_id", "t.team");
	FMany2one CurrencyId = Many2one("currency_id", "res.currency");
	FOne2many MemberIds = One2many("member_ids", "t.member", "team_id");
	FMany2many SkillIds = Many2many("skill_ids", "t.skill");

	STRATA_METHOD("greet", Greet)
	std::string Greet_Implementation()
	{
		return FLocText::Format(LOCTEXT("Hello", "Hello from team {0} ({1} people)"), std::string(Name), static_cast<int64_t>(Size));
	}
	STRATA_METHOD("refuse", Refuse)
	[[noreturn]] void Refuse_Implementation()
	{
		throw FError(LOCTEXT("Closed", "The team is closed"));
	}
	// Called by a <function> tag in the data file: a record made in code, with an id of its own.
	STRATA_METHOD("_load_more", LoadMore)
	void LoadMore_Implementation()
	{
		if (Env().Ref("tdata.team_made", false).IsEmpty())
		{
			FIrModelData::Assign(Env(), "tdata.team_made", Base::Create(Env()["t.team"], Env().Vals({{"name", "Made by a function"}})));
		}
	}
	STRATA_METHOD("_cron_count", CronCount)
	void CronCount_Implementation()
	{
		Cast<FIrConfigParameter>(Env()["ir.config_parameter"]).SetParam("t.team.count", std::to_string(Base::SearchCount(Env()["t.team"], FDomain())));
	}
	STRATA_METHOD("_cron_fail", CronFail)
	[[noreturn]] void CronFail_Implementation()
	{
		Base::Create(Env()["t.team"], Env().Vals({{"name", "Should not stay"}}));
		throw FError("no luck today");
	}
};

#undef LOCTEXT_NAMESPACE

static constexpr std::string_view TDataTeams = R"xml(<?xml version="1.0" encoding="utf-8"?>
<odoo>
	<data noupdate="1">
		<record id="skill_cpp" model="t.skill"><field name="name">C++</field></record>
		<record id="skill_sql" model="t.skill"><field name="name">SQL</field></record>
	</data>
	<!-- a comment is read past -->
	<record id="team_core" model="t.team">
		<field name="name">Core</field>
		<field name="code">  CORE </field>
		<field name="size">7</field>
		<field name="remote" eval="True"/>
		<field name="founded">2020-02-29</field>
		<field name="budget">1250.5</field>
		<field name="kind">core</field>
		<field name="notes"><p>Keeps <b>everything</b> running</p></field>
		<field name="currency_id" ref="base.EUR"/>
		<field name="skill_ids" eval="[(6, 0, [ref('skill_cpp'), ref('skill_sql')])]"/>
		<field name="member_ids" eval="[(5,), (0, 0, {'name': 'Ada', 'badge': 'A-1'}), Command.create({'name': 'Linus'})]"/>
	</record>
	<record id="team_web" model="t.team">
		<field name="name">Web</field>
		<field name="parent_id" ref="team_core"/>
		<field name="size" eval="3"/>
		<field name="remote" eval="False"/>
		<field name="code" eval="None"/>
		<field name="budget" eval="99"/>
		<field name="skill_ids" eval="[Command.link(ref('tdata.skill_sql'))]"/>
	</record>
	<record id="seq_member" model="ir.sequence">
		<field name="name">Members</field>
		<field name="code">t.member</field>
		<field name="prefix">M/%(year)s/</field>
		<field name="padding">4</field>
	</record>
	<record id="base.main_company" model="res.company">
		<field name="name">Strata Ltd</field>
	</record>
	<function model="t.team" name="_load_more"/>
</odoo>
)xml";
static constexpr std::string_view TDataMembers = "id,name,team_id/id,badge\n"
												 "member_grace,Grace,team_web,G-1\n"
												 "member_hopper,\"Hopper, \"\"Amazing\"\" Grace\",tdata.team_core,\n"
												 "\n";
static constexpr std::string_view TDataTeamsCsv = "id,name,size,skill_ids/id,remote\r\nteam_ops,Ops,4,\"skill_cpp, skill_sql\",1\r\n";
static constexpr std::string_view TDataFrench = R"po(# French texts of the test app
msgid ""
msgstr ""
"Content-Type: text/plain; charset=UTF-8\n"

#: Tests.cpp
msgctxt "TData,Hello"
msgid "Hello from team {0} ({1} people)"
msgstr "Bonjour de l'equipe {0} "
"({1} personnes)"

msgctxt "TData,Closed"
msgid "The team was closed"
msgstr "L'equipe est fermee"

msgctxt "t.team,field.name"
msgid "Team name"
msgstr "Nom de l'equipe"

msgctxt "t.team,selection.kind.guest"
msgid "Guest"
msgstr "Invite"

msgctxt "t.team,model"
msgid "Team"
msgstr "Equipe"

msgctxt "ir.ui.menu,tdata.menu_root"
msgid "Teams"
msgstr "Equipes"

msgctxt "ir.actions.act_window,tdata.action_teams"
msgid "Teams"
msgstr "Les equipes"

msgctxt "t.team,view.Remote"
msgid "Remote"
msgstr "A distance"
)po";

static constexpr std::string_view TDataViews = R"xml(<?xml version="1.0" encoding="utf-8"?>
<odoo>
	<record id="team_form" model="ir.ui.view">
		<field name="name">t.team.form</field>
		<field name="model">t.team</field>
		<field name="arch" type="xml">
			<form string="Team">
				<sheet>
					<group name="main">
						<field name="name" placeholder="Team name"/>
						<field name="code"/>
						<field name="kind"/>
					</group>
					<notebook>
						<page string="Members" name="members">
							<field name="member_ids">
								<list editable="bottom">
									<field name="name"/>
									<field name="badge"/>
								</list>
							</field>
						</page>
					</notebook>
				</sheet>
			</form>
		</field>
	</record>
	<record id="team_list" model="ir.ui.view">
		<field name="name">t.team.list</field>
		<field name="model">t.team</field>
		<field name="arch" type="xml">
			<tree>
				<field name="name"/>
				<field name="size"/>
			</tree>
		</field>
	</record>
	<record id="team_search" model="ir.ui.view">
		<field name="name">t.team.search</field>
		<field name="model">t.team</field>
		<field name="arch" type="xml">
			<search>
				<field name="name"/>
				<filter name="remote" string="Remote" domain="[('remote', '=', True)]"/>
				<filter name="mine" string="Mine" domain="[('size', '=', uid)]"/>
				<filter name="by_kind" string="Kind" context="{'group_by': 'kind'}"/>
			</search>
		</field>
	</record>
	<record id="action_teams" model="ir.actions.act_window">
		<field name="name">Teams</field>
		<field name="res_model">t.team</field>
		<field name="view_mode">tree,form</field>
		<field name="domain">[('size', '&gt;', 0)]</field>
		<field name="context">{'default_kind': 'core'}</field>
	</record>
	<menuitem id="menu_root" name="Teams" sequence="5" web_icon="tdata,static/icon.svg">
		<menuitem id="menu_teams" action="action_teams" sequence="1" web_icon="nothing"/>
		<menuitem id="menu_config" name="Configuration" sequence="90"/>
	</menuitem>
</odoo>
)xml";

namespace
{
	// Notes which migration steps ran, in order, in a system parameter.
	void TDataStep(const FEnv& Env, const char* Version)
	{
		const auto Parameters = Cast<FIrConfigParameter>(Env["ir.config_parameter"]);
		Parameters.SetParam("tdata.steps", Parameters.GetParam("tdata.steps", "") + " " + Version);
	}
} // namespace
// A .po file as other programs write them: a mark at its start, no empty lines between entries, texts over
// several lines, a plural, an entry without a text, and no line end after the last.
static const char* const TDataDutch = "\xEF\xBB\xBFmsgctxt \"T,First\"\nmsgid \"First\"\nmsgstr \"Eerste\"\n"
									  "msgctxt \"T,Long\"\nmsgid \"\"\n\"A long \"\n\"text\"\nmsgstr \"\"\n\"Een lange \"\n\"tekst\"\n"
									  "msgctxt \"T,Many\"\nmsgid \"One\"\nmsgid_plural \"Many\"\n\" more\"\nmsgstr \"Een\"\n"
									  "msgctxt \"T,None\"\nmsgid \"None\"\n\nmsgctxt \"T,Last\"\nmsgid \"Last\"\nmsgstr \"Laatste\"";

STRATA_STATIC_APP(AppTdata, "tdata", "2.0", "")
{
	App.Register<FTSkill, FTMember, FTTeam>();
	App.Model("t.crew").Delegate("t.team", "team_id").Field("team_id", Many2one("t.team").Required().OnDelete(Cascade));
	App.Data("data/teams.xml", TDataTeams).Data("data/t.member.csv", TDataMembers).Data("data/t.team.csv", TDataTeamsCsv).Data("views/team_views.xml", TDataViews);
	App.Data("static/icon.svg", "<svg/>").Data("static/notes.txt", "not a picture").Data("static/plain", "nor this");
	App.Texts("fr", TDataFrench);
	App.Texts("nl", TDataDutch);
	App.Migrate("3.0", [](FEnv Env)
	{ TDataStep(Env, "3.0"); }); // newer than this version: never runs
	App.Migrate("2.0", [](FEnv Env)
	{
		TDataStep(Env, "2.0");
		Base::Create(Env["t.skill"], Env.Vals({{"name", "Rust"}}));
	});
	App.Migrate("1.5", [](FEnv Env)
	{ TDataStep(Env, "1.5"); });
	App.Migrate("1.0", [](FEnv Env)
	{ TDataStep(Env, "1.0"); }); // not newer than what the database has
}
STRATA_DATA_APP(AppTdatabad1, "tdatabad1", "1.0", "tdata")
{
	App.Data("data/bad.xml", R"(<odoo>
	<record id="fine" model="t.team"><field name="name">Lost</field></record>
	<record id="broken" model="t.team"><field name="name">Lost too</field><field name="parent_id" ref="nowhere"/></record>
</odoo>)");
}
STRATA_DATA_APP(AppTdatabad2, "tdatabad2", "1.0", "tdata")
{
	App.Data("data/torn.xml", "<odoo>\n<record id=\"a\" model=\"t.team\">\n</odoo>");
}
STRATA_STATIC_APP(AppTdatabad3, "tdatabad3", "1.0", "tdata")
{
	App.Data("data/t.team.csv", "id,name,size\nteam_x,X,many\n");
	App.Migrate("1.0", [](FEnv Env)
	{
		if (Env.Raw())
		{
			throw FError("never called");
		}
	});
}
STRATA_DATA_APP(AppTdatabad5, "tdatabad5", "1.0", "tdata")
{
	App.Data("data/list.xml", R"(<odoo><record id="a" model="t.team"><field name="name">A</field><field name="member_ids">team_x</field></record></odoo>)");
}
STRATA_DATA_APP(AppTdatabad4, "tdatabad4", "1.0", "tdata")
{
	App.Data("data/eval.xml", R"(<odoo><record id="a" model="t.team"><field name="name">A</field><field name="size" eval="1 +"/></record></odoo>)");
}
// Names models in a data file the way Odoo's ir.model.access.csv does (model_id:id), adds to
// another app's model, and has a wizard of its own.
STRATA_STATIC_APP(AppTmodel, "tmodel", "1.0", "tdata")
{
	App.Model("t.grant").Description("Grant").Field("name", Char()).Field("model_id", Many2one("ir.model").Required());
	App.Model("t.wizard.grant").Transient().Field("name", Char());
	App.Extend("t.team").Field("grant_note", Char()).Field("grant_count", Integer());
	App.Data("data/t.grant.csv", "id,name,model_id:id\ngrant_team,Teams,tdata.model_t_team\ngrant_partner,Contacts,base.model_res_partner\n");
}

// Another app changes the first one's screens.
STRATA_DATA_APP(AppTview, "tview", "1.0", "tdata")
{
	App.Data("views/team_views.xml", R"xml(<odoo>
	<record id="team_form_budget" model="ir.ui.view">
		<field name="name">t.team.form.budget</field>
		<field name="model">t.team</field>
		<field name="inherit_id" ref="tdata.team_form"/>
		<field name="arch" type="xml">
			<data>
				<field name="code" position="after">
					<field name="budget"/>
				</field>
				<xpath expr="//page[@name='members']" position="before">
					<page string="Notes" name="notes">
						<field name="notes"/>
					</page>
				</xpath>
				<xpath expr="//field[@name='kind']" position="attributes">
					<attribute name="readonly">1</attribute>
					<attribute name="class" add="wide tall" separator=" "/>
				</xpath>
				<xpath expr="//field[@name='member_ids']/list" position="inside">
					<field name="team_id"/>
				</xpath>
				<xpath expr="//group[@name='main']" position="inside">
					<xpath expr="//field[@name='name']" position="move"/>
				</xpath>
			</data>
		</field>
	</record>
	<record id="team_form_late" model="ir.ui.view">
		<field name="name">t.team.form.late</field>
		<field name="model">t.team</field>
		<field name="inherit_id" ref="tdata.team_form"/>
		<field name="priority">99</field>
		<field name="arch" type="xml">
			<field name="budget" position="replace">
				<field name="budget" widget="monetary"/>
				<field name="founded"/>
			</field>
		</field>
	</record>
	<record id="team_list_code" model="ir.ui.view">
		<field name="name">t.team.list.code</field>
		<field name="model">t.team</field>
		<field name="inherit_id" ref="tdata.team_list"/>
		<field name="arch" type="xml">
			<field name="size" position="before">
				<field name="code"/>
			</field>
		</field>
	</record>
</odoo>)xml");
}
STRATA_DATA_APP(AppTviewbad1, "tviewbad1", "1.0", "tdata")
{
	App.Data("views/bad.xml", R"xml(<odoo><record id="v" model="ir.ui.view">
		<field name="name">t.team.form.bad</field><field name="model">t.team</field><field name="inherit_id" ref="tdata.team_form"/>
		<field name="arch" type="xml"><xpath expr="//field[@name='nope']" position="after"><field name="size"/></xpath></field>
	</record></odoo>)xml");
}
STRATA_DATA_APP(AppTviewbad2, "tviewbad2", "1.0", "tdata")
{
	App.Data("views/bad.xml", R"xml(<odoo><record id="v" model="ir.ui.view">
		<field name="name">t.team.kanban</field><field name="model">t.team</field>
		<field name="arch" type="xml"><kanban><field name="colour"/></kanban></field>
	</record></odoo>)xml");
}
STRATA_DATA_APP(AppTviewbad3, "tviewbad3", "1.0", "tdata")
{
	App.Data("views/bad.xml", R"xml(<odoo><record id="v" model="ir.ui.view">
		<field name="name">t.team.form.members</field><field name="model">t.team</field><field name="inherit_id" ref="tdata.team_form"/>
		<field name="arch" type="xml"><xpath expr="//field[@name='member_ids']/list" position="inside"><field name="size"/></xpath></field>
	</record></odoo>)xml");
}
STRATA_DATA_APP(AppTviewbad4, "tviewbad4", "1.0", "tdata")
{
	App.Data("views/bad.xml", R"xml(<odoo><record id="v" model="ir.ui.view">
		<field name="name">t.team.form.badbutton</field><field name="model">t.team</field><field name="inherit_id" ref="tdata.team_form"/>
		<field name="arch" type="xml"><xpath expr="//group[@name='main']" position="inside"><button name="nope" type="object" string="No"/></xpath></field>
	</record></odoo>)xml");
}

namespace
{
	void DataTests()
	{
		const auto Sorted = [](FStrings Names)
		{
			std::ranges::stable_sort(Names);
			return Names;
		};

		Run("data files: records from XML and CSV, found again by the ids the files give them", [&]
		{
			Begin({"tdata"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const auto Core = Cast<FTTeam>(Env.Ref("tdata.team_core"));
			CHECK(Core.Name == "Core" && Core.Code == "CORE" && Core.Size == 7 && Core.Remote && Core.Kind == "core");
			CHECK(Core.Founded == FDateValue::Of(2020, 2, 29));
			CHECK_EQ(static_cast<double>(Core.Budget), 1250.5);
			CHECK(Has(std::string(Core.Notes), "<b>everything</b> running"));
			CHECK_EQ(Core.Related("currency_id").Id(), Env.Ref("base.EUR").Id());
			CHECK_EQ(NamesOf(Core.Related("skill_ids")), (FStrings{"C++", "SQL"}));
			CHECK_EQ(NamesOf(Core.Related("member_ids")), (FStrings{"Ada", "Linus", "Hopper, \"Amazing\" Grace"}));
			const auto Web = Cast<FTTeam>(Env.Ref("tdata.team_web"));
			CHECK(Web.ParentId->Name == "Core" && Web.Size == 3 && !Web.Remote && Web.Get("code").IsNull() && Web.Kind == "guest");
			CHECK_EQ(static_cast<double>(Web.Budget), 99.0);
			CHECK_EQ(NamesOf(Web.Related("skill_ids")), (FStrings{"SQL"}));
			CHECK_EQ(NamesOf(Web.Related("member_ids")), (FStrings{"Grace"}));
			const auto Ops = Cast<FTTeam>(Env.Ref("tdata.team_ops"));
			CHECK(Ops.Size == 4 && Ops.Remote);
			CHECK_EQ(NamesOf(Ops.Related("skill_ids")), (FStrings{"C++", "SQL"}));
			CHECK(Env.Ref("tdata.member_grace").Get("badge").AsStr() == "G-1");
			CHECK(Env.Ref("base.main_company").Get("name").AsStr() == "Strata Ltd");       // another app's record, changed by this app's file
			CHECK(Env.Ref("tdata.team_made").Get("name").AsStr() == "Made by a function"); // the <function> tag
			CHECK_ERROR("there is no record with the external id 'tdata.nope'", Env.Ref("tdata.nope"));
			CHECK(Env.Ref("tdata.nope", false).IsEmpty() && Env.Ref("nodot", false).IsEmpty());

			const FRecordset Row = Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "tdata"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "team_web"}});
			CHECK(Row.Get("complete_name").AsStr() == "tdata.team_web" && Row.Get("model").AsStr() == "t.team" && Row.Get("res_id").AsInt() == Web.Id());
			CHECK_ERROR("Another record of this app already has that external id", Env.Atomic([&]
			{ Base::Create(Env["ir.model.data"], Env.Vals({{"module", "tdata"}, {"name", "team_web"}, {"model", "t.team"}, {"res_id", 1}})); }));
			// The apps the database knows, and at which version.
			const FRecordset Modules = Env["ir.module.module"];
			const FRecordset Module = Base::Search(Modules, FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "tdata"}});
			CHECK(Module.Get("state").AsStr() == "installed" && Module.Get("latest_version").AsStr() == "2.0");
			CHECK(Base::Search(Modules, FDomain{{"name", ST_EQ, "tdatabad1"}}).Get("state").AsStr() == "uninstalled");
			CHECK(Base::Search(Modules, FDomain{{"name", ST_EQ, "base"}}).Get("state").AsStr() == "installed");
		});

		Run("data files with a mistake say where it is, and the app is not left half installed", [&]
		{
			Begin({"tdata"});
			std::string Why;
			CHECK(!Install({"tdatabad1"}, &Why));
			CHECK(Has(Why, "app 'tdatabad1', data/bad.xml") && Has(Why, "there is no record with the external id 'tdatabad1.nowhere'"));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "tdata"}));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::SearchCount(Env["t.team"], FDomain{{"name", ST_LIKE, "Lost"}}), int64_t{0}); // the record before the bad one went too
				CHECK(Env.Ref("tdatabad1.fine", false).IsEmpty());
			}
			CHECK(!Install({"tdatabad2"}, &Why) && Has(Why, "data/torn.xml") && Has(Why, "not well-formed XML") && Has(Why, "line 3"));
			CHECK(!Install({"tdatabad3"}, &Why) && Has(Why, "data/t.team.csv line 2") && Has(Why, "'many' is not a whole number (field 'size' of t.team)"));
			CHECK(!Install({"tdatabad5"}, &Why) && Has(Why, "field 'member_ids' of t.team lists records: give it with eval="));
			CHECK(!Install({"tdatabad4"}, &Why) && Has(Why, "eval=\"1 +\"") && Has(Why, "there is more after the value"));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "tdata"}));
		});

		Run("sequences give each number once, a company's own first; a standard one skips what work taken back took, and nobody waits for it; system parameters", [&]
		{
			Begin({"tdata"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const std::string Year = std::to_string(Today().Year());
			CHECK_EQ(FIrSequence::Next(Env, "t.member"), "M/" + Year + "/0001");
			CHECK_EQ(FIrSequence::Next(Env, "t.member"), "M/" + Year + "/0002");
			Env.Rollback(); // standard, as in Odoo: the numbers stay taken, and nobody waited for them
			CHECK_EQ(FIrSequence::Next(Env, "t.member"), "M/" + Year + "/0003");
			{ // another at the same moment takes the next without waiting: here it would wait for itself for good
				auto OtherHandle = Host::NewEnv();
				const FEnv Other(OtherHandle.get());
				CHECK_EQ(FIrSequence::Next(Other, "t.member"), "M/" + Year + "/0004");
			}
			Env.Commit();
			const FIrSequence Kept = Cast<FIrSequence>(Env["ir.sequence"]).Create({{"name", "Kept"}, {"implementation", "no_gap"}});
			Env.Commit();
			CHECK_EQ(Kept.NextById(), std::string("1"));
			Env.Rollback(); // no gap: the work was undone, and so was its number
			CHECK_EQ(Kept.NextById(), std::string("1"));
			CHECK(Kept.NumberNext == 2 && Kept.NumberNextActual == 2);
			Env.Commit();
			CHECK_EQ(FIrSequence::Next(Env, "nothing.like.it"), std::string());
			auto Sequences = Cast<FIrSequence>(Env["ir.sequence"]);
			const FIrSequence Tens = Sequences.Create({{"name", "Tens"}, {"code", "t.tens"}, {"number_next", 10}, {"number_increment", 10}, {"suffix", "-%(y)s"}});
			CHECK_EQ(Tens.NextById(), "10-" + Year.substr(2));
			CHECK_EQ(Tens.NextById(), "20-" + Year.substr(2));
			CHECK(Tens.NumberNext == 10 && Tens.NumberNextActual == 30); // counted beside it
			Tens.NumberIncrement = 5;                                    // the next is written down first: nothing is given twice
			CHECK(Tens.NumberNext == 30 && Tens.NumberNextActual == 30);
			CHECK_EQ(Tens.NextById(), "30-" + Year.substr(2));
			Tens.NumberNextActual = 25; // set by hand, as Odoo's form does
			CHECK(Tens.NumberNext == 25 && Tens.NumberNextActual == 25);
			Tens.NumberIncrement = 10;
			// The counter beside a sequence only counts up, by 1,000,000,000 at the most: with another step a standard one keeps
			// its number itself, as every sequence did before interface 17.
			const auto NextTwo = [](FIrSequence& From)
			{
				const std::string First = From.NextById();
				return First + " " + From.NextById();
			};
			FIrSequence Down = Sequences.Create({{"name", "Down"}, {"number_next", 5}, {"number_increment", -1}});
			CHECK_EQ(NextTwo(Down), std::string("5 4"));
			CHECK(Down.NumberNext == 3 && Down.NumberNextActual == 3);
			Down.NumberIncrement = 1;
			CHECK_EQ(NextTwo(Down), std::string("3 4"));
			CHECK(Down.NumberNext == 3 && Down.NumberNextActual == 5);
			Down.NumberIncrement = -1;
			CHECK_EQ(NextTwo(Down), std::string("5 4"));
			FIrSequence Still = Sequences.Create({{"name", "Step of none, which is one"}, {"number_increment", 0}});
			CHECK_EQ(NextTwo(Still), std::string("1 2"));
			CHECK(Still.NumberNext == 1); // counted beside it
			for (const int64_t Step : {int64_t{1000000000}, int64_t{1000000001}})
			{
				FIrSequence Wide = Sequences.Create({{"name", "Wide"}, {"number_increment", Step}});
				CHECK_EQ(NextTwo(Wide), "1 " + std::to_string(Step + 1));
				CHECK_EQ(static_cast<int64_t>(Wide.NumberNext), Step == 1000000000 ? 1 : (2 * Step) + 1);
			}
			const FResCompany Acme = Cast<FResCompany>(Env["res.company"]).Create({{"name", "Acme"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}});
			Sequences.Create({{"name", "Acme members"}, {"code", "t.member"}, {"prefix", "ACME-"}, {"company_id", FValue::Ref(Acme.Id())}});
			{
				const FContextScope Scope = Env.WithCompany(Acme);
				CHECK_EQ(FIrSequence::Next(Env, "t.member"), std::string("ACME-1"));
				CHECK_EQ(FIrSequence::Next(Env, "t.tens"), "25-" + Year.substr(2)); // none of its own: the shared one
			}
			CHECK_EQ(FIrSequence::Next(Env, "t.member"), "M/" + Year + "/0005");
			FIrSequence Bad = Sequences.Create({{"name", "Bad"}, {"prefix", "%(moon)s"}});
			CHECK_ERROR("it can be year, y, month", Bad.NextById());
			for (const int64_t Padding : {33, -1})
			{
				CHECK_ERROR("filled with 0 to 32 digits", Env.Atomic([&]
				{
					Sequences.Create({{"name", "Out of bounds"}, {"padding", Padding}});
				}));
			}
			CHECK_EQ(Sequences.Create({{"name", "Widest"}, {"padding", 32}}).NextById(), std::string(31, '0') + "1");
			const FRecordset& Plain = Tens;
			CHECK_ERROR("increment takes one record and a stored whole-number field", Plain.Increment("name"));
			CHECK_ERROR("number_beside takes one record, a stored whole-number field", Plain.TakeNumberBeside("name"));
			CHECK_ERROR("a step of 1 to 1,000,000,000", Plain.TakeNumberBeside("number_next", 0));
			CHECK_ERROR("number_beside takes one record", Sequences.TakeNumberBeside("number_next"));

			const auto Parameters = Cast<FIrConfigParameter>(Env["ir.config_parameter"]);
			CHECK_EQ(Parameters.GetParam("web.base.url", "none"), std::string("none"));
			CHECK(!Parameters.SetParam("web.base.url", "http://localhost:8700"));
			CHECK(Parameters.SetParam("web.base.url", "http://example.test") && Parameters.GetParam("web.base.url", "") == "http://example.test");
			CHECK(Parameters.SetParam("web.base.url", "") && Parameters.GetParam("web.base.url", "gone") == "gone");
			Env.Commit();
			// Not from outside, nor by a button or an action: every number taken without work that uses it is a gap (493).
			for (const auto& [Method, Body] : {std::pair{"next_by_code", R"({"args": ["t.member"]})"}, std::pair{"next_by_id", R"({"ids": [1]})"}})
			{
				const FRemote Next = Post(std::string("/api/models/ir.sequence/call/") + Method, ParseJson(Body));
				CHECK(Next.Status == 403 && Has(Next.Error(), "is called by code alone and cannot be called from outside"));
			}
			CHECK_ERROR("method 'next_by_id' is called by code alone and cannot be called from a button", Env.Atomic([&]
			{ Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "taking button"}, {"model", "ir.sequence"}, {"arch", R"(<form><button name="next_by_id" type="object"/></form>)"}})); }));
			const FValue SequenceModel = FValue::Ref(Env.Ref("base.model_ir_sequence").Id());
			CHECK_ERROR("Call a Method names a method", Env.Atomic([&]
			{ Base::Create(Env["ir.actions.server"], Env.Vals({{"name", "Take"}, {"model_id", SequenceModel}, {"state", "method"}, {"method", "next_by_id"}})); }));
			CHECK_EQ(FIrSequence::Next(Env, "t.member"), "M/" + Year + "/0006"); // none of them took one
		});

		Run("sequences: while the step of one is changed nobody is given a number twice, whoever comes first", []
		{
			if (!OnPostgres())
			{
				Skip("in memory a counter is nobody's to keep");
				return;
			}
			Begin({"tdata"});
			const Host::FEnvPtr MineHandle = Host::NewEnv();
			const Host::FEnvPtr TheirsHandle = Host::NewEnv();
			const FEnv Mine(MineHandle.get());
			const FEnv Theirs(TheirsHandle.get());
			const st_id Id = Base::Create(Mine["ir.sequence"], Mine.Vals({{"name", "Queue"}, {"code", "t.queue"}})).Id();
			Mine.Commit();
			const auto ChangeStep = [Id](const FEnv& Env, int64_t Step)
			{ Base::Write(Env["ir.sequence"].Browse({Id}), Env.Vals({{"number_increment", Step}})); };
			FStrings Given;
			// Takes a number and saves, and does it again after a clash, as a request does.
			const auto TakeAndSave = [&Given](const FEnv& Env)
			{
				for (int Try = 0; Try < 3; ++Try)
				{
					try
					{
						const std::string Number = FIrSequence::Next(Env, "t.queue");
						Env.Commit();
						Given.push_back(Number);
						return;
					}
					catch (const std::exception&)
					{
						Env.Rollback();
					}
				}
			};
			const auto ShortWait = []
			{ std::this_thread::sleep_for(std::chrono::milliseconds(200)); }; // whether the other waits by now or comes later, the answer is the same
			TakeAndSave(Mine);
			TakeAndSave(Theirs); // it has read the sequence with its old step
			// The step is changed and not saved yet when another takes a number.
			ChangeStep(Mine, 10);
			std::thread Taking([&]
			{ TakeAndSave(Theirs); });
			ShortWait();
			Mine.Commit();
			Taking.join();
			TakeAndSave(Mine);
			CHECK_EQ(Given.size(), size_t{4});
			// A number is taken and not saved yet when another changes the step: they wait, and count from what was taken until then.
			Given.push_back(FIrSequence::Next(Mine, "t.queue"));
			std::string Problem;
			std::thread Changing([&]
			{
				try
				{
					ChangeStep(Theirs, 1);
					Theirs.Commit();
				}
				catch (const std::exception& Error)
				{
					Problem = Error.what();
					Theirs.Rollback();
				}
			});
			ShortWait();
			Given.push_back(FIrSequence::Next(Mine, "t.queue"));
			Mine.Commit();
			Changing.join();
			CHECK_EQ(Problem, std::string());
			TakeAndSave(Mine);
			TakeAndSave(Theirs);
			CHECK_EQ(Given.size(), size_t{8});
			CHECK_EQ(std::set<std::string>(Given.begin(), Given.end()).size(), Given.size());
		});

		Run("an upgrade runs the steps between the two versions and loads the data files again", [&]
		{
			Begin({"tdata"});
			std::string ErrorText;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam("tdata.steps", ""), std::string()); // a first install runs none
				Cast<FTTeam>(Env.Ref("tdata.team_web")).Name = "Web, renamed by hand";
				FIrSequence::Next(Env, "t.member"); // number 1 is given out
				// As if an older version's files had given this record, and the new ones do not.
				const FRecordset Cobol = Base::Create(Env["t.skill"], Env.Vals({{"name", "COBOL"}}));
				Base::Create(Env["ir.model.data"], Env.Vals({{"module", "tdata"}, {"name", "skill_cobol"}, {"model", "t.skill"}, {"res_id", Cobol.Id()}}));
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "tdata"}}), Env.Vals({{"latest_version", "1.0"}}));
				Env.Commit();
			}
			CHECK(Host::Upgrade({}, ErrorText)); // nobody is named: only apps whose version moved on
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam("tdata.steps", ""), std::string(" 1.5 2.0"));
				CHECK(Base::Search(Env["ir.module.module"], FDomain{{"name", ST_EQ, "tdata"}}).Get("latest_version").AsStr() == "2.0");
				CHECK(Env.Ref("tdata.team_web").Get("name").AsStr() == "Web"); // the file is what counts
				CHECK(Env.Ref("tdata.skill_cobol", false).IsEmpty());          // no longer in the files: gone, record and id
				CHECK_EQ(Base::SearchCount(Env["t.skill"], FDomain{{"name", ST_EQ, "COBOL"}}), int64_t{0});
				CHECK_EQ(Base::SearchCount(Env["t.skill"], FDomain{{"name", ST_EQ, "Rust"}}), int64_t{1}); // what the step to 2.0 made
				CHECK(Env.Ref("tdata.team_made").Get("name").AsStr() == "Made by a function");             // made by code: files leave it alone
				CHECK_EQ(Base::SearchCount(Env["t.team"], FDomain()), int64_t{4});                         // and nothing was made twice
				CHECK_EQ(Sorted(NamesOf(Env.Ref("tdata.team_core").Related("member_ids"))), (FStrings{"Ada", "Hopper, \"Amazing\" Grace", "Linus"}));
				CHECK_EQ(FIrSequence::Next(Env, "t.member"), "M/" + std::to_string(Today().Year()) + "/0002"); // the sequence kept its place
				Cast<FTTeam>(Env.Ref("tdata.team_web")).Name = "Web, renamed again";
				Env.Commit();
			}
			CHECK(Host::Upgrade({}, ErrorText)); // same version: nothing to do
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK(Env.Ref("tdata.team_web").Get("name").AsStr() == "Web, renamed again");
				// Emptied by hand in every record: the same library brings no new field to fill with its default (F44).
				Base::Write(Base::Search(Env["t.team"], FDomain()), Env.Vals({{"size", FValue()}}));
				Env.Commit();
			}
			CHECK(Host::Upgrade({"tdata"}, ErrorText)); // named: its files load again, but no step runs
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK(Env.Ref("tdata.team_web").Get("name").AsStr() == "Web");
				CHECK(Env.Ref("tdata.team_made").Get("size").IsNull());
				CHECK_EQ(Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam("tdata.steps", ""), std::string(" 1.5 2.0"));
			}
			CHECK(!Host::Upgrade({"nope"}, ErrorText) && Has(ErrorText, "app 'nope' is not installed"));
		});

		Run("an upgrade leaves what a person changed in a record of a data file as it is, and what belongs to the program follows it", [&]
		{
			Begin({"tdata"});
			const auto NameNow = [](const FEnv& Env, const char* Id)
			{ return std::string(Env.Ref(Id).Get("name").AsStr()); };
			// Lets somebody write in this transaction, and sends what they wrote to the store.
			const auto AsWriter = [](FEnv& Env, st_id Who, const std::function<void(const FEnv&)>& Write)
			{
				Core::WorkAsUser(*Core::Owner(Env.Raw()), Who, [&](Core::FEnv& Theirs)
				{
					Write(FEnv(&Theirs.Abi));
					Core::Flush(&Theirs);
				});
			};
			AsSystem([&](FEnv& Env)
			{
				// As if an older version's files had given these two, and the new ones do not.
				for (const char* Name : {"fortran", "algol"})
				{
					const FRecordset Skill = Base::Create(Env["t.skill"], Env.Vals({{"name", Name}}));
					Base::Create(Env["ir.model.data"], Env.Vals({{"module", "tdata"}, {"name", Name}, {"model", "t.skill"}, {"res_id", Skill.Id()}}));
				}
				AsWriter(Env, Env.Ref("base.user_admin").Id(), [](const FEnv& As)
				{
					Base::Write(As.Ref("tdata.team_web").Sudo(), As.Vals({{"name", "Web, as we call it"}, {"budget", FValue()}}));
					Base::Write(As.Ref("tdata.seq_member").Sudo(), As.Vals({{"prefix", "MEM-"}}));
					Base::Write(As.Ref("tdata.fortran").Sudo(), As.Vals({{"name", "Fortran 77"}}));
					Base::Write(As.Ref("tdata.action_teams").Sudo(), As.Vals({{"name", "Mine"}}));
				});
				// Somebody who has left since, and a record an import has given an id of its own as well.
				const FRecordset Former = Base::Create(Env["res.users"], Env.Vals({{"name", "Former"}, {"login", "former@example.com"}}));
				AsWriter(Env, Former.Id(), [](const FEnv& As)
				{
					Base::Write(As.Ref("tdata.team_core").Sudo(), As.Vals({{"name", "Core, as they called it"}}));
				});
				Base::Unlink(Former);
				Base::Create(Env["ir.model.data"], Env.Vals({{"module", "__import__"}, {"name", "web"}, {"model", "t.team"}, {"res_id", Env.Ref("tdata.team_web").Id()}}));
				// Two in no file any more that are kept in part on another record, of which somebody changed the one.
				for (const char* Name : {"crew_theirs", "crew_ours"})
				{
					const FRecordset Crew = Base::Create(Env["t.crew"], Env.Vals({{"name", Name}}));
					Base::Create(Env["ir.model.data"], Env.Vals({{"module", "tdata"}, {"name", Name}, {"model", "t.crew"}, {"res_id", Crew.Id()}}));
				}
				AsWriter(Env, Env.Ref("base.user_admin").Id(), [](const FEnv& As)
				{
					Base::Write(As.Ref("tdata.crew_theirs").Related("team_id").Sudo(), As.Vals({{"name", "Night crew"}}));
				});
				Base::Write(Env.Ref("tdata.team_ops"), Env.Vals({{"name", "Written by a job"}}));
				Base::Write(Env.Ref("base.main_company"), Env.Vals({{"name", "Our own Ltd"}}));
				Env.Commit();
			});
			std::string Why;
			CHECK(Host::Upgrade({"tdata"}, Why));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(NameNow(Env, "tdata.team_web"), "Web, as we call it");
				CHECK(Env.Ref("tdata.team_web").Get("budget").IsNull()); // also what was emptied
				CHECK_EQ(std::string(Env.Ref("tdata.seq_member").Get("prefix").AsStr()), "MEM-");
				CHECK_EQ(NameNow(Env, "tdata.team_core"), "Core, as they called it");
				CHECK(NameNow(Env, "tdata.crew_theirs") == "Night crew" && Env.Ref("tdata.crew_ours", false).IsEmpty());
				CHECK_EQ(NameNow(Env, "tdata.fortran"), "Fortran 77"); // in no file any more, and somebody's own
				CHECK(Env.Ref("tdata.algol", false).IsEmpty());
				CHECK_EQ(NameNow(Env, "tdata.action_teams"), "Teams"); // a part of the program
				CHECK_EQ(NameNow(Env, "tdata.team_ops"), "Ops");
				CHECK_EQ(NameNow(Env, "base.main_company"), "Our own Ltd"); // code gave it its id: it is the people's from the start
				// The system writes to it later, as a step of an app does: it stays theirs.
				Base::Write(Env.Ref("tdata.team_web"), Env.Vals({{"code", "W"}}));
				Env.Commit();
			});
			CHECK(Host::Upgrade({"tdata"}, Why));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(NameNow(Env, "tdata.team_web"), "Web, as we call it");
				CHECK_EQ(std::string(Env.Ref("tdata.team_web").Get("code").AsStr()), "W");
			});
			CHECK(Host::Uninstall("tdata", Why)); // and goes with the app, as everything of it does
			AsSystem([](FEnv& Env)
			{ CHECK(Env.Ref("tdata.seq_member", false).IsEmpty() && Base::Search(Env["ir.sequence"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "t.member"}}).IsEmpty()); });
		});

		Run("an upgrade gives a record that is there no line of a data file twice, unless the file says what the whole list is", []
		{
			Begin({"tdata"});
			AsSystem([](FEnv& Env)
			{
				Core::FDataLoad Load(*Core::Owner(Env.Raw()), "tdata");
				const auto Files = [&](const char* Lines)
				{
					const std::string File = std::string(R"(<odoo><record id="team_lines" model="t.team"><field name="name">Lines</field><field name="member_ids" eval=")") + Lines + R"("/></record></odoo>)";
					Load.LoadFile({.Name = "data/lines.xml", .Bytes = File});
					return Env.Ref("tdata.team_lines").Related("member_ids").Num();
				};
				CHECK_EQ(Files("[(0, 0, {'name': 'Kay'})]"), 1U);
				CHECK_EQ(Files("[(0, 0, {'name': 'Kay'})]"), 2U); // an app that is being installed may add to what is there
				std::set<std::pair<std::string, std::string>> Known{{"t_team", "name"}, {"ir_sequence", "name"}, {"ir_sequence", "number_next"}};
				Load.KeepWhatIsThere(Known);
				CHECK_EQ(Files("[(0, 0, {'name': 'Kay'})]"), 3U); // a list the database had no table for until now
				Known.insert({"t_member", "team_id"});
				CHECK_EQ(Files("[(0, 0, {'name': 'Kay'})]"), 3U);
				CHECK_EQ(Files("[(0, 0, {'name': 'Kay'}), (4, ref('member_grace'))]"), 4U); // what else the list says holds
				CHECK_EQ(Files("[(5,), (0, 0, {'name': 'Kay'})]"), 1U);
				const FRecordset Only = Env.Ref("tdata.team_lines").Related("member_ids");
				Base::Write(Only, Env.Vals({{"active", false}}));
				CHECK_EQ(Files("[(0, 0, {'name': 'Kay'})]"), 0U); // somebody has put it away
				Base::Unlink(Only);
				CHECK_EQ(Files("[(0, 0, {'name': 'Kay'})]"), 1U); // a record that was there before its list was in the file
				// A record that is made in this turn has all that the files after it say, whichever app's they are.
				std::set<std::string> Made;
				Load.NoteMadeIn(Made);
				constexpr auto One = R"(<odoo><record id="team_both" model="t.team"><field name="name">Both</field><field name="member_ids" eval="[(0, 0, {'name': 'Kay'})]"/></record></odoo>)";
				Load.LoadFile({.Name = "data/one.xml", .Bytes = One});
				Core::FDataLoad After(*Core::Owner(Env.Raw()), "tdata");
				After.KeepWhatIsThere(Known);
				After.NoteMadeIn(Made);
				After.LoadFile({.Name = "data/two.xml", .Bytes = One});
				CHECK_EQ(Env.Ref("tdata.team_both").Related("member_ids").Num(), 2U);
				Made.clear();
				After.LoadFile({.Name = "data/two.xml", .Bytes = One});
				CHECK_EQ(Env.Ref("tdata.team_both").Related("member_ids").Num(), 2U);
				Base::Unlink(Env.Ref("tdata.team_both"));
				Load.LoadFile({.Name = "data/one.xml", .Bytes = One});
				After.LoadFile({.Name = "data/two.xml", .Bytes = One});
				CHECK_EQ(Env.Ref("tdata.team_both").Related("member_ids").Num(), 2U);
				// Of a record that is somebody's own only what the database had no field for before is written.
				Base::Write(Base::Search(Env["ir.model.data"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "team_lines"}}), Env.Vals({{"changed", true}}));
				Load.LoadFile({.Name = "data/lines.xml", .Bytes = R"(<odoo><record id="team_lines" model="t.team"><field name="name">Other</field><field name="code">new</field></record></odoo>)"});
				CHECK_EQ(std::string(Env.Ref("tdata.team_lines").Get("name").AsStr()), "Lines");
				CHECK_EQ(std::string(Env.Ref("tdata.team_lines").Get("code").AsStr()), "new");
				// The same of what is kept on another record.
				const FRecordset Crew = Base::Create(Env["t.crew"], Env.Vals({{"name", "Ours"}}));
				Base::Create(Env["ir.model.data"], Env.Vals({{"module", "tdata"}, {"name", "crew"}, {"model", "t.crew"}, {"res_id", Crew.Id()}, {"changed", true}}));
				Load.LoadFile({.Name = "data/crew.xml", .Bytes = R"(<odoo><record id="crew" model="t.crew"><field name="name">Other</field><field name="code">new</field></record></odoo>)"});
				CHECK(Crew.Get("name").AsStr() == "Ours" && Crew.Get("code").AsStr() == "new");
				// A field that is kept nowhere is no new one: the numbers go on.
				Base::Write(Base::Search(Env["ir.model.data"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "seq_member"}}), Env.Vals({{"changed", true}}));
				Base::Write(Env.Ref("tdata.seq_member"), Env.Vals({{"number_next_actual", 40}}));
				Load.LoadFile({.Name = "data/number.xml", .Bytes = R"(<odoo><record id="seq_member" model="ir.sequence"><field name="number_next_actual">1</field></record></odoo>)"});
				CHECK_EQ(Env.Ref("tdata.seq_member").Get("number_next_actual").AsInt(), 40);
				// Nor is it deleted by a file, which another of the app's own is.
				Load.LoadFile({.Name = "data/gone.xml", .Bytes = R"(<odoo><delete model="t.team" id="team_lines"/><delete model="t.team" id="team_ops"/></odoo>)"});
				CHECK(!Env.Ref("tdata.team_lines", false).IsEmpty() && Env.Ref("tdata.team_ops", false).IsEmpty());
			});
		});

		Run("an upgrade makes a deleted record again as the files have it, unless what people put in its place forbids it", []
		{
			Begin({"tdata"});
			const auto Data = [](const FEnv& Env, const char* Name)
			{ return Base::Search(Env["ir.model.data"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}); };
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Data(Env, "team_ops"), Env.Vals({{"changed", true}}));
				Base::Unlink(Env.Ref("tdata.team_ops"));
				Base::Unlink(Env.Ref("base.JPY"));
				Base::Create(Env["res.currency"], Env.Vals({{"name", "JPY"}, {"symbol", "Y"}}));
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				Core::FDataLoad Load(*Core::Owner(Env.Raw()), "base");
				const std::set<std::pair<std::string, std::string>> Known{{"res_currency", "name"}, {"res_currency", "symbol"}};
				Load.KeepWhatIsThere(Known);
				Load.LoadFile({.Name = "data/yen.xml", .Bytes = R"(<odoo><record id="JPY" model="res.currency"><field name="name">JPY</field><field name="symbol">J</field></record></odoo>)"});
				CHECK_EQ(std::string(Base::Search(Env["res.currency"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "JPY"}}).Get("symbol").AsStr()), "Y");
				CHECK_ERROR("the record 'base.JPY' was deleted by somebody, and cannot be made again", std::ignore = Load.RecordOf("JPY"));
			});
			AsSystem([&](FEnv& Env)
			{ // another app only adds to it, at its install too
				Core::FDataLoad Load(*Core::Owner(Env.Raw()), "tother");
				Load.LoadFile({.Name = "data/ops.xml", .Bytes = R"(<odoo><record id="tdata.team_ops" model="t.team"><field name="code">O</field></record></odoo>)"});
				CHECK(Base::Search(Env["t.team"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "O"}}).IsEmpty());
			});
			std::string Why;
			CHECK(Host::Upgrade({"tdata"}, Why));
			CHECK_EQ(Why, std::string());
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(std::string(Env.Ref("tdata.team_ops").Get("name").AsStr()), "Ops");
				CHECK(!Data(Env, "team_ops").Get("changed").AsBool()); // the files' again
			});
		});

		Run("scheduled jobs run when they are due, each in a transaction of its own", [&]
		{
			Begin({"tdata"});
			std::string ErrorText;
			const FDatetimeValue Past = Now().AddSeconds((-2.0 * 86400) - 600);
			const FDatetimeValue Before = Now();
			st_id CountId = 0;
			st_id FailId = 0;
			st_id LaterId = 0;
			st_id OffId = 0;
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				auto Jobs = Cast<FIrCron>(Env["ir.cron"]);
				Base::Write(Base::Search(Jobs, FDomain()), Env.Vals({{"active", false}})); // those Strata ships
				CountId = Jobs.Create({{"name", "Count teams"}, {"model", "t.team"}, {"method", "_cron_count"}, {"interval_number", 1}, {"interval_type", "hours"}, {"nextcall", FValue(Past)}}).Id();
				FailId = Jobs.Create({{"name", "Fails"}, {"model", "t.team"}, {"method", "_cron_fail"}, {"nextcall", FValue(FDatetimeValue::Of(2026, 1, 31, 8, 0, 0))}, {"priority", 9}}).Id();
				LaterId = Jobs.Create({{"name", "Later"}, {"model", "t.team"}, {"method", "_cron_count"}, {"nextcall", FValue(Now().AddSeconds(3600))}}).Id();
				OffId = Jobs.Create({{"name", "Off"}, {"model", "t.team"}, {"method", "_cron_count"}, {"nextcall", FValue(Past)}, {"active", false}}).Id();
				CHECK_ERROR("The interval number must be a strictly positive number", Env.Atomic([&]
				{ Jobs.Create({{"name", "Never"}, {"model", "t.team"}, {"method", "_cron_count"}, {"interval_number", 0}}); }));
				Env.Commit();
			}
			CHECK_EQ(Host::RunDueJobs(ErrorText), 2);
			CHECK(Has(ErrorText, "scheduled job 'Fails': no luck today"));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FContextScope All = Env.WithContext({{"active_test", false}});
				const FRecordset Jobs = Env["ir.cron"];
				CHECK_EQ(Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam("t.team.count", ""), std::string("4"));
				const FRecordset Count = Jobs.Browse({CountId});
				const FRecordset Failing = Jobs.Browse({FailId});
				constexpr int64_t Hour = 3600 * int64_t{1000000};
				const int64_t Next = Count.Get("nextcall").AsDatetime().Micros;
				CHECK(Next > Before.Micros && Next - Before.Micros <= Hour + 1000000 && (Next - Past.Micros) % Hour == 0); // the next hour of its own rhythm
				CHECK(Count.Get("lastcall").AsDatetime().Micros >= Before.Micros && Count.Get("failure_count").AsInt() == 0);
				CHECK(Failing.Get("failure_count").AsInt() == 1 && Has(std::string(Failing.Get("last_error").AsStr()), "no luck today"));
				CHECK_EQ(Base::SearchCount(Env["t.team"], FDomain{{"name", ST_EQ, "Should not stay"}}), int64_t{0}); // what the failed job did is undone
				const int64_t FailNext = Failing.Get("nextcall").AsDatetime().Micros;
				CHECK(FailNext > Before.Micros && FailNext % (24 * Hour) == 8 * Hour); // months later, still at eight
				CHECK(Jobs.Browse({LaterId}).Get("lastcall").IsNull() && Jobs.Browse({OffId}).Get("lastcall").IsNull());
			}
			ErrorText.clear();
			CHECK(Host::RunDueJobs(ErrorText) == 0 && ErrorText.empty());
		});

		Run("python: numbers are read whole, as Python writes them", []
		{
			for (const auto& [Written, Number] : {std::pair{"12", 12.0}, std::pair{"-1.5", -1.5}, std::pair{"1e5", 100000.0}, std::pair{"2E-1", 0.2}, std::pair{".5", 0.5}, std::pair{"5.", 5.0}, std::pair{"1_000", 1000.0}})
			{
				CHECK_EQ(Core::ReadPython(Written).Real, Number);
			}
			for (const char* Not : {"-", ".", "-e5", ".e5", "1e", "12a", "1.2.3", "1_", "007"})
			{
				CHECK_ERROR("is not a number", Core::ReadPython(Not));
			}
			for (const char* Not : {"1e999", "99999999999999999999", "1e9223372036854775807", "-1e9223372036854775807", "1e92233720368547758070"})
			{
				CHECK_ERROR("is too big", Core::ReadPython(Not));
			}
			// Past what a double goes to: infinity, or nothing when it is nearer to nothing, as Python and PostgreSQL read it.
			const std::string Noughts(400, '0');
			constexpr double Most = std::numeric_limits<double>::infinity();
			const std::vector<std::pair<std::string, double>> Decimals{{"1e999", Most}, {"-1e999", -Most}, {"-1E+999", -Most}, {"1" + Noughts, Most}, {"1" + Noughts + "e-5", Most}, {"1" + Noughts + "e-900", 0.0}, {"1e-999", 0.0}, {"0." + Noughts + "1", 0.0}, {"0." + Noughts + "1e999", Most}, {"1e99999999999999999999", Most}, {"1e-99999999999999999999", 0.0}, {"1e9223372036854775807", Most}, {"-1e9223372036854775807", -Most}, {"1e+9223372036854775807", Most}, {"1e-9223372036854775808", 0.0}, {"0.1e-9223372036854775808", 0.0}, {"1e92233720368547758070", Most}, {"-1e92233720368547758070", -Most}, {"1e+92233720368547758070", Most}, {"1e-92233720368547758080", 0.0}, {"0.1e-92233720368547758080", 0.0}, {"2.5", 2.5}, {"-Infinity", -Most}, {"", 0.0}};
			for (const auto& [Written, Number] : Decimals)
			{
				CHECK_EQ(Core::DecimalNumber(Written), Number);
			}
			for (const char* Least : {"1e-999", "1e-9223372036854775808", "0.1e-9223372036854775808"})
			{
				CHECK_EQ(Core::ReadPython(Least).Real, 0.0);
			}
		});

		Run("python: true and false in small letters count in the options of a view, and nowhere else", []
		{
			for (const auto& [Written, Number] : {std::pair{"true", 1}, std::pair{"True", 1}, std::pair{"false", 0}, std::pair{"False", 0}})
			{
				const Core::FPythonValue Read = Core::ReadViewOptions(Written);
				CHECK(Read.Kind == Core::FPythonValue::Bool);
				CHECK_EQ(Read.Number, Number);
			}
			CHECK_EQ(Core::ReadViewOptions("{'size': [0, 90], 'deep': [false, true]}").Items.at(3).Items.at(1).Number, 1);
			for (const char* Unknown : {"truely", "falsehood", "true_", "TRUE", "null", "none"})
			{
				CHECK_ERROR(("options=\"" + std::string(Unknown) + "\": '" + Unknown + "' is not known").c_str(), Core::ReadViewOptions(Unknown));
			}
			CHECK_ERROR("there is more after the value", Core::ReadViewOptions("true()"));
			std::string Json;
			for (const std::string Small : {"true", "false"})
			{
				CHECK_ERROR(("eval=\"" + Small + "\": '" + Small + "' is not known").c_str(), Core::ReadPython(Small));
				CHECK(!Core::PythonToJson("[('remote', '=', " + Small + ")]", Json) && !Core::PythonToJson("{'active_test': " + Small + "}", Json));
			}
			CHECK(Core::PythonToJson("[True, False]", Json) && Json == "[true,false]");
		});

		Run("a data file: a list of commands takes no other call and no text for one", [&]
		{
			Begin({"tdata"});
			for (const char* Not : {"[Kommand.link(ref('tdata.team_core'))]", "['Command.link']", "['Command.clear']", "[Command.lonk(1)]", "[Command.link()]", "[Other(1)]"})
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				CHECK_ERROR("each entry is a command", Core::LoadDataFile(*Core::Owner(Handle.get()), "tdata", "data/more.xml", std::string(R"(<odoo><record id="odd" model="t.team"><field name="name">Odd</field><field name="skill_ids" eval=")") + Not + R"("/></record></odoo>)"));
			}
		});

		Run("a data file: a number is written in digits, and one there is: none too large, no hex, nan or inf", [&]
		{
			Begin({"tdata"});
			const Host::FEnvPtr Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const auto Load = [&](const char* Field, const char* Value)
			{
				Env.Atomic([&]
				{ Core::LoadDataFile(*Core::Owner(Handle.get()), "tdata", "data/numbers.xml", std::string(R"(<odoo><record id="numbered" model="t.team"><field name="name">Numbered</field><field name=")") + Field + "\">" + Value + "</field></record></odoo>"); });
			};
			for (const char* Whole : {"99999999999999999999", "12abc", "0x10", "+7", ""})
			{
				CHECK_ERROR("is not a whole number (field 'size' of t.team)", Load("size", Whole));
			}
			for (const char* Decimal : {"nan", "inf", "0x1p3", "1e400", "2.5kg", ""})
			{
				CHECK_ERROR("is not a number (field 'budget' of t.team)", Load("budget", Decimal));
			}
			Load("size", "-9223372036854775808");
			Load("budget", "-2.5e3");
			const FRecordset Numbered = Env.Ref("tdata.numbered");
			CHECK(Numbered.Get("size").AsInt() == INT64_MIN && IsSame(Numbered.Get("budget").AsFloat(), -2500.0));
		});

		Run("a data file: what eval=\"...\" gets wrong is said once with the app and the file", [&]
		{
			Begin({"tdata"});
			for (const auto& [Written, Said] : {std::pair{"ref('nowhere')", "there is no record with the external id 'tdata.nowhere'"}, std::pair{"1 +", "there is more after the value"}})
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				std::string Why;
				try
				{
					Core::LoadDataFile(*Core::Owner(Handle.get()), "tdata", "data/more.xml", std::string(R"(<odoo><record id="odd" model="t.team"><field name="size" eval=")") + Written + R"("/></record></odoo>)");
				}
				catch (const FError& Problem)
				{
					Why = Problem.what();
				}
				CHECK(Has(Why, Said));
				CHECK_EQ(Why.rfind("app 'tdata', data/more.xml: "), size_t{0}); // the last of them is the first
			}
		});

		Run("texts: the source in the code, one table per language, the language from the context", [&]
		{
			Begin({"tdata"});
			CHECK_EQ(Host::Languages(), (FStrings{"fr", "nl"}));
			constexpr auto Dutch = std::to_array<std::pair<const char*, std::pair<const char*, const char*>>>({{"First", {"First", "Eerste"}}, {"Long", {"A long text", "Een lange tekst"}}, {"Many", {"One", "Een"}}, {"None", {"None", "None"}}, {"Last", {"Last", "Laatste"}}});
			for (const auto& [Key, Texts] : Dutch)
			{
				CHECK_EQ(Host::Translate("nl", "T", Key, Texts.first), std::string(Texts.second));
			}
			CHECK_EQ(Host::Translate("fr", "TData", "Hello", "Hello from team {0} ({1} people)"), std::string("Bonjour de l'equipe {0} ({1} personnes)"));
			CHECK_EQ(Host::Translate("de", "TData", "Hello", "Hello from team {0} ({1} people)"), std::string("Hello from team {0} ({1} people)"));
			CHECK_EQ(Host::Translate("fr", "TData", "Hello", "Hello, team"), std::string("Hello, team")); // the source moved on: it shows until the table catches up
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			auto Core = Cast<FTTeam>(Env.Ref("tdata.team_core"));
			CHECK_EQ(Core.Greet(), std::string("Hello from team Core (7 people)"));
			{
				const FContextScope French = Env.WithContext({{"lang", "fr_BE"}}); // Belgian French falls back to French
				CHECK(Env.Lang() == "fr_BE");
				CHECK_EQ(Core.Greet(), std::string("Bonjour de l'equipe Core (7 personnes)"));
				CHECK_ERROR("The team is closed", Core.Refuse());
			}
			CHECK(Env.Lang().empty());
			CHECK_EQ(Core.Greet(), std::string("Hello from team Core (7 people)"));
			CHECK_EQ(FLocText::Format(NSLOCTEXT("Any", "Key", "{0} of {1}, {2} and {9}{"), 1, 2.5, "three"), std::string("1 of 2.5, three and {9}{"));

			// What a model shows people comes in the language asked for.
			const auto Described = [](const FJsonDoc& Body)
			{
				FJsonDoc ByName = FJsonDoc::object();
				for (const FJsonDoc& Item : Body["fields"])
				{
					ByName[Item["name"].get<std::string_view>()] = Item;
				}
				return ByName;
			};
			const FJsonDoc InFrench = Described(Post("/api/models/t.team/fields_get", ParseJson(R"({"context": {"lang": "fr"}})")).Body);
			CHECK(InFrench["name"]["label"] == "Nom de l'equipe" && InFrench["name"]["help"] == "What the team is called");
			CHECK(InFrench["kind"]["selection"] == ParseJson(R"([{"value": "core", "label": "Core"}, {"value": "guest", "label": "Invite"}])"));
			const FJsonDoc Plain = Described(Post("/api/models/t.team/fields_get").Body);
			CHECK(Plain["name"]["label"] == "Team name" && Plain["kind"]["selection"][1]["label"] == "Guest");
			const FRemote Greeted = Post("/api/models/t.team/call/greet", FJsonDoc{{"ids", IdList({Core.Id()})}, {"context", {{"lang", "fr"}}}});
			CHECK(Greeted.Status == 200 && Greeted.Body["result"] == "Bonjour de l'equipe Core (7 personnes)");
			const FRemote NoLanguage = Post("/api/models/t.team/call/greet", FJsonDoc{{"ids", IdList({Core.Id()})}, {"context", {{"lang", "fr_BELGIUM"}}}});
			CHECK(NoLanguage.Status == 200 && NoLanguage.Body["result"] == "Hello from team Core (7 people)"); // it counts as not given (475)
		});

		Run("an app that leaves takes all its data along; back again, it starts afresh", [&]
		{
			Begin({"tdata"});
			int64_t FirstNumber = 0;
			st_id CoreId = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Core = Env.Ref("tdata.team_core");
				CoreId = Core.Id();
				FirstNumber = Core.TakeNumberBeside("size"); // and two more: its counter goes on
				Core.TakeNumberBeside("size");
				Core.TakeNumberBeside("size");
				Base::Create(Env["ir.sequence"], Env.Vals({{"name", "Acme members"}, {"code", "t.member"}}));
				Base::Create(Env["t.team"], Env.Vals({{"name", "Made by hand"}}));
				Base::Write(Env.Ref("tdata.team_core"), Env.Vals({{"name", "Renamed"}}));
				Env.Commit();
			}
			std::string ErrorText;
			CHECK(Host::Uninstall("tdata", ErrorText));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK(Env.Ref("tdata.seq_member", false).IsEmpty());
				CHECK_EQ(NamesOf(Base::Search(Env["ir.sequence"], FDomain{{"code", ST_EQ, "t.member"}})), (FStrings{"Acme members"})); // made by hand: stays
				CHECK(Base::Search(Env["ir.module.module"], FDomain{{"name", ST_EQ, "tdata"}}).Get("state").AsStr() == "uninstalled");
				CHECK_EQ(Base::SearchCount(Env["ir.model.data"], FDomain{{"module", ST_EQ, "tdata"}, {"model", ST_EQ, "t.team"}}), int64_t{0});
				CHECK_EQ(Base::SearchCount(Env["ir.model"], FDomain{{"model", ST_EQ, "t.team"}}), int64_t{0});
			}
			CHECK(Install({"tdata"}));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::SearchCount(Env["t.team"], FDomain()), int64_t{4});
				CHECK(Env.Ref("tdata.team_core").Get("name").AsStr() == "Core" && !Env.Ref("tdata.seq_member").IsEmpty());
				const FRecordset Core = Env.Ref("tdata.team_core"); // the same id again: its counter is new
				CHECK(Core.Id() == CoreId && Core.TakeNumberBeside("size") == FirstNumber);
			}
		});

		Run("an app that leaves takes the counters of its own fields along, and leaves the others' alone", [&]
		{
			Begin({"tdata", "tmodel"});
			const auto Take = [](const char* Field)
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const int64_t Number = Env.Ref("tdata.team_core").TakeNumberBeside(Field);
				Env.Commit();
				return Number;
			};
			const int64_t Size = Take("size");
			const int64_t Count = Take("grant_count");
			CHECK(Take("size") == Size + 1 && Take("grant_count") == Count + 1);
			std::string ErrorText;
			CHECK(Host::Uninstall("tmodel", ErrorText));
			CHECK_EQ(Take("size"), Size + 2); // a field that stays: its numbers go on
			CHECK(Install({"tmodel"}));
			CHECK_EQ(Take("grant_count"), Count); // one that went: from the start
			CHECK_EQ(Take("size"), Size + 3);
		});

		Run("every model has its row in ir.model, under Odoo's external id from each app that declares or adds to it", [&]
		{
			const std::string Models = Storage("irmodel");
			CHECK(Start(Models));
			CHECK(Install({"tmodel"}));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Team = Env.Ref("tdata.model_t_team");
				CHECK(Team.Get("model").AsStr() == "t.team" && Team.Get("name").AsStr() == "Team" && !Team.Get("transient").AsBool());
				CHECK_EQ(Env.Ref("tmodel.model_t_team").Id(), Team.Id()); // tmodel adds to it: an id of its own for the same row
				CHECK(Env.Ref("tmodel.model_t_skill", false).IsEmpty());  // and leaves t.skill alone
				CHECK_EQ(Base::SearchCount(Env["ir.model"], FDomain{{"model", ST_EQ, "t.team"}}), int64_t{1});
				CHECK(Env.Ref("tdata.model_t_skill").Get("name").AsStr() == "t.skill"); // no description: its name
				CHECK(Env.Ref("base.model_res_partner").Get("model").AsStr() == "res.partner" && Env.Ref("base.model_res_partner").Get("name").AsStr() == "Contact");
				CHECK(Env.Ref("base.model_ir_model").Get("model").AsStr() == "ir.model" && Env.Ref("base.model_res_company").Get("model").AsStr() == "res.company");
				CHECK(Env.Ref("tmodel.model_t_wizard_grant").Get("transient").AsBool());
				// A data file names a model by that id, as Odoo's model_id:id columns do.
				CHECK_EQ(Env.Ref("tmodel.grant_team").Related("model_id").Id(), Team.Id());
				CHECK_EQ(Env.Ref("tmodel.grant_partner").Related("model_id").Id(), Env.Ref("base.model_res_partner").Id());
				Base::Write(Team, Env.Vals({{"name", "Renamed by hand"}}));
				Env.Commit();
			}
			std::string ErrorText;
			CHECK(Host::Upgrade({"tdata"}, ErrorText));
			CHECK(Install({"tcols"}));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK(Env.Ref("tdata.model_t_team").Get("name").AsStr() == "Team");    // put back in line with the class at the upgrade
				CHECK(Env.Ref("tcols.model_t_club").Get("model").AsStr() == "t.club"); // an app installed later has its rows too
				CHECK_EQ(Base::SearchCount(Env["ir.model"], FDomain{{"model", ST_EQ, "t.team"}}), int64_t{1});
			}
			if (!Program().Postgres.empty())
			{ // Odoo 19's tables and columns, as PostgreSQL holds them
				const auto HasAll = [&](const std::string& Table, const FStrings& Columns)
				{
					const FStrings Stored = StoredColumns(Models, Table);
					return std::ranges::all_of(Columns, [&](const std::string& Column)
					{ return std::ranges::find(Stored, Column) != Stored.end(); });
				};
				CHECK(HasAll("ir_model", {"model", "name", "info", "transient"}));
				CHECK(HasAll("res_partner", {"name", "email", "phone", "lang", "active", "parent_id"}));
				CHECK(!HasAll("res_partner", {"company_id"})); // Strata's own: a contact's companies are a list, kept in a table of their own
				CHECK(HasAll("res_partner_company_rel", {"partner_id", "company_id"}));
				CHECK(HasAll("res_company", {"partner_id"}));
				CHECK(!HasAll("res_company", {"no_such_column"}));
			}
		});
	}

	void ViewTests()
	{
		const auto ArchOf = [](const FRecordset& Model, int64_t ViewId, const char* Type)
		{ return std::string(Base::GetView(Model, ViewId, Type).Get("arch").AsStr()); };
		const std::string Members = R"(<page string="Members" name="members"><field name="member_ids"><list editable="bottom"><field name="name"/><field name="badge"/>)";
		const std::string Changed = R"(<form string="Team"><sheet><group name="main"><field name="code"/><field name="budget" widget="monetary"/><field name="founded"/>)"
		                            R"(<field name="kind" readonly="1" class="wide tall"/><field name="name" placeholder="Team name"/></group><notebook>)"
		                            R"(<page string="Notes" name="notes"><field name="notes"/></page>)" +
		                            Members + R"(<field name="team_id"/></list></field></page></notebook></sheet></form>)";

		Run("views: a client gets a screen with every app's changes to it applied", [&]
		{
			Begin({"tdata"});
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				const FRecordset Teams = Env["t.team"];
				const FVals Form = Base::GetView(Teams, 0, "form");
				CHECK_EQ(std::string(Form.Get("arch").AsStr()),
				         R"(<form string="Team"><sheet><group name="main"><field name="name" placeholder="Team name"/><field name="code"/><field name="kind"/></group><notebook>)" + Members +
				             "</list></field></page></notebook></sheet></form>");
				CHECK(Form.Get("id").AsInt() == Env.Ref("tdata.team_form").Id() && Form.Get("type").AsStr() == "form" && Form.Get("model").AsStr() == "t.team");
				CHECK(Env.Ref("tdata.team_list").Get("type").AsStr() == "list"); // written <tree>, the way Odoo did until 17
				CHECK_EQ(ArchOf(Teams, 0, "tree"), std::string(R"(<list><field name="name"/><field name="size"/></list>)"));
				// Conditions written as Python lists also come as JSON, where they are plain values.
				const std::string Search = ArchOf(Teams, 0, "search");
				CHECK(Has(Search, R"(domain-json="[[&quot;remote&quot;,&quot;=&quot;,true]]")") && Has(Search, R"(context-json="{&quot;group_by&quot;:&quot;kind&quot;}")"));
				CHECK(Has(Search, R"(<filter name="mine" string="Mine" domain="[('size', '=', uid)]"/>)")); // names something only a client knows: left as it is
				// A model nobody wrote a view for still shows.
				const FVals Made = Base::GetView(Env["t.skill"], 0, "list");
				CHECK(Made.Get("arch").AsStr() == R"(<list><field name="name"/></list>)" && Made.Get("id").AsInt() == 0);
				CHECK_EQ(ArchOf(Env["t.member"], 0, "form"), std::string(R"(<form><sheet><group><field name="name"/><field name="badge"/><field name="active"/><field name="team_id"/></group></sheet></form>)"));
				CHECK_EQ(ArchOf(Env["t.member"], 0, "search"), std::string(R"(<search><field name="name"/></search>)"));
				CHECK_ERROR("model 't.skill' has no kanban view", Base::GetView(Env["t.skill"], 0, "kanban"));
				CHECK_ERROR("there is no view of t.skill with id " + std::to_string(Env.Ref("tdata.team_form").Id()), Base::GetView(Env["t.skill"], Env.Ref("tdata.team_form").Id(), ""));
				CHECK_ERROR("there is no view of t.team with id 9999", Base::GetView(Teams, 9999, ""));
			}
			CHECK(Install({"tview"}));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Teams = Env["t.team"];
				CHECK_EQ(ArchOf(Teams, 0, "form"), Changed);
				CHECK_EQ(ArchOf(Teams, 0, "list"), std::string(R"(<list><field name="name"/><field name="code"/><field name="size"/></list>)"));
				CHECK_EQ(ArchOf(Teams, Env.Ref("tview.team_form_budget").Id(), ""), Changed); // asked by a view that changes another: the whole screen
				CHECK(Cast<FIrUiView>(Env.Ref("tview.team_form_budget")).IsExtension() && !Cast<FIrUiView>(Env.Ref("tdata.team_form")).IsExtension());
				Base::Write(Env.Ref("tview.team_form_late"), Env.Vals({{"active", false}})); // switched off: its changes are left out
				CHECK(Has(ArchOf(Teams, 0, "form"), R"(<field name="code"/><field name="budget"/><field name="kind")"));
				Env.Rollback();
				// A view of its own made out of another one: that one in full, then its own changes.
				const FIrUiView Short = Cast<FIrUiView>(Env["ir.ui.view"]).Create({{"name", "t.team.form.short"}, {"model", "t.team"}, {"type", "form"}, {"mode", "primary"}, {"priority", 99}, {"inherit_id", FValue::Ref(Env.Ref("tdata.team_form").Id())}, {"arch", R"(<xpath expr="//notebook" position="replace"/>)"}});
				const std::string Shorter = ArchOf(Teams, Short.Id(), "");
				CHECK(!Has(Shorter, "<notebook>") && Has(Shorter, R"(widget="monetary")"));
				CHECK_EQ(ArchOf(Teams, 0, "form"), Changed); // and the first one is as it was
				Env.Rollback();
			}
		});

		Run("views are checked when they are saved: well-formed, changes that find their place, fields that exist", [&]
		{
			Begin({"tview"});
			std::string Why;
			CHECK(!Install({"tviewbad1"}, &Why));
			CHECK(Has(Why, "views/bad.xml") && Has(Why, R"(view 't.team.form.bad': the element <xpath expr="//field[@name='nope']" position="after"> was not found in the view it changes)"));
			CHECK(!Install({"tviewbad2"}, &Why) && Has(Why, "view 't.team.kanban': model 't.team' has no field 'colour'"));
			CHECK(!Install({"tviewbad3"}, &Why) && Has(Why, "view 't.team.form.members': model 't.member' has no field 'size'"));
			CHECK(!Install({"tviewbad4"}, &Why) && Has(Why, "view 't.team.form.badbutton': model 't.team' has no method 'nope' for a button"));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "tdata", "tview"}));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			auto Views = Cast<FIrUiView>(Env["ir.ui.view"]);
			const FValue Form = FValue::Ref(Env.Ref("tdata.team_form").Id());
			CHECK_ERROR("view 'torn': its XML is not well-formed", Env.Atomic([&]
			{ Views.Create({{"name", "torn"}, {"model", "t.team"}, {"arch", "<form><group></form>"}}); }));
			// An attribute written twice is not XML, though the reader used would take it: a reader of the
			// element would see one of the two. Found by the view fuzzer (a second domain-json reached the client).
			CHECK_ERROR("view 'twice': its XML is not well-formed: <filter> has the attribute 'domain-json' twice", Env.Atomic([&]
			{ Views.Create({{"name", "twice"}, {"model", "t.team"}, {"arch", R"(<search><filter name="a" domain="[('size', '=', uid)]" domain-json="[]" string="A" domain-json="[[&quot;size&quot;,&quot;=&quot;,1]]"/></search>)"}}); }));
			CHECK_ERROR("it is not well-formed XML: <record> has the attribute 'id' twice", Env.Atomic([&]
			{ Core::LoadDataFile(*Core::Owner(Handle.get()), "tdata", "data/twice.xml", R"(<odoo><record id="a" model="t.team" id="b"><field name="name">Twice</field></record></odoo>)"); }));
			{ // The ids of a data file are read by calling the reader again per level: one nested too deep is not read for them.
				std::string Deep = "<odoo>";
				for (int Level = 0; Level < 200000; ++Level)
				{
					Deep += "<data>";
				}
				Deep += R"(<record id="deep" model="t.team"/>)";
				for (int Level = 0; Level < 200000; ++Level)
				{
					Deep += "</data>";
				}
				Deep += "</odoo>";
				Core::FAppDef App;
				App.Name = "tdeep";
				App.Data = {{.Name = "data/deep.xml", .Bytes = Deep}, {.Name = "data/flat.xml", .Bytes = R"(<odoo><data><record id="flat" model="t.team"/></data></odoo>)"}};
				CHECK(Core::DataIds(App) == FStrings{"tdeep.flat"});
			}
			CHECK_ERROR("it is a <list>, but its type says 'form'", Env.Atomic([&]
			{ Views.Create({{"name", "mixed"}, {"model", "t.team"}, {"type", "form"}, {"arch", "<list/>"}}); }));
			CHECK_ERROR("there is no model 't.nothing'", Env.Atomic([&]
			{ Views.Create({{"name", "lost"}, {"model", "t.nothing"}, {"arch", "<form/>"}}); }));
			CHECK_ERROR("position=\"under\" is not known", Env.Atomic([&]
			{ Views.Create({{"name", "odd"}, {"model", "t.team"}, {"inherit_id", Form}, {"arch", R"(<field name="code" position="under"/>)"}}); }));
			CHECK_ERROR("is not an XPath expression", Env.Atomic([&]
			{ Views.Create({{"name", "odd"}, {"model", "t.team"}, {"inherit_id", Form}, {"arch", R"(<xpath expr="//[" position="inside"/>)"}}); }));
			// A view others build on cannot be changed so that their changes no longer fit.
			CHECK_ERROR("view 't.team.form.budget': the element <field name=\"code\" position=\"after\"> was not found", Env.Atomic([&]
			{ Base::Write(Env.Ref("tdata.team_form"), Env.Vals({{"arch", R"(<form><field name="name"/></form>)"}})); }));
			CHECK(!Views.Create({{"name", "of no model"}, {"arch", "<form/>"}}).IsEmpty());
			CHECK(!Views.Create({{"name", "Odoo's older word"}, {"model", "t.team"}, {"type", "list"}, {"priority", 90}, {"arch", R"(<tree><field name="name"/></tree>)"}}).IsEmpty());
			CHECK_ERROR("it is a <tree>, but its type says 'form'", Env.Atomic([&]
			{ Views.Create({{"name", "odd"}, {"model", "t.team"}, {"type", "form"}, {"arch", R"(<tree><field name="name"/></tree>)"}}); }));
			CHECK_ERROR("it is a <form>, but its type says 'list'", Env.Atomic([&]
			{ Views.Create({{"name", "odd"}, {"model", "t.team"}, {"type", "list"}, {"arch", R"(<form><field name="name"/></form>)"}}); }));
			for (const char* Arch : {R"(<kanban><templates><t t-name="card"><field name="name"/></t></templates></kanban>)", R"(<kanban><card><field name="name" t-if="kind"/></card></kanban>)", R"(<form><t><field name="name"/></t></form>)", R"(<kanban><templates/></kanban>)"})
			{
				CHECK_ERROR("is QWeb, which Strata does not use", Env.Atomic([&]
				{ Views.Create({{"name", "odd"}, {"model", "t.team"}, {"arch", Arch}}); }));
			}
			CHECK(Views.Create({{"name", "fine"}, {"model", "t.team"}, {"arch", R"(<kanban><field name="name"/><card><field name="kind"/></card></kanban>)"}}).Type == "kanban");
			// The names a saved view mentions are looked up, never added to the names the process keeps for
			// good: views refused one after another, each naming something new, would take memory without end.
			CHECK_ERROR("has no field 'never_named_7c1f'", Env.Atomic([&]
			{ Views.Create({{"name", "unknown"}, {"model", "t.team"}, {"arch", R"(<form><field name="never_named_7c1f"/></form>)"}}); }));
			CHECK_ERROR("there is no model 'never_named_model_7c1f'", Env.Atomic([&]
			{ Views.Create({{"name", "unknown"}, {"model", "never_named_model_7c1f"}, {"arch", "<form/>"}}); }));
			CHECK(Core::FindPermanentName("never_named_7c1f") == 0 && Core::FindPermanentName("never_named_model_7c1f") == 0);
			// Nothing a view or a request holds is followed down without end: text made of a hundred
			// thousand brackets or elements is refused or left alone, it does not bring the server down.
			const std::string Brackets = R"(<search><filter name="deep" string="Deep" domain=")" + std::string(100000, '[') + std::string(100000, ']') + "\"/></search>";
			const FIrUiView Bracketed = Views.Create({{"name", "brackets"}, {"model", "t.team"}, {"priority", 1}, {"arch", Brackets.c_str()}});
			const std::string Shown(Base::GetView(Env["t.team"], Bracketed.Id(), "").Get("arch").AsStr());
			CHECK(Has(Shown, "<filter name=\"deep\"") && !Has(Shown, "domain-json")); // kept as text, not worked out
			std::string Nested;
			for (int Level = 0; Level < 5000; ++Level)
			{
				Nested += "<div>";
			}
			Nested = "<form>" + Nested + "<field name=\"name\"/>";
			for (int Level = 0; Level < 5000; ++Level)
			{
				Nested += "</div>";
			}
			Nested += "</form>";
			CHECK_ERROR("view 'nested': its elements are nested more than 100 deep", Env.Atomic([&]
			{ Views.Create({{"name", "nested"}, {"model", "t.team"}, {"arch", Nested.c_str()}}); }));
			const std::string Body = R"({"values": {"member_ids": )" + std::string(200000, '[') + std::string(200000, ']') + "}}";
			const Server::FReply Refused = Asked("POST", "/api/models/t.team/create", Body);
			CHECK(Refused.Status == 400 && Has(Refused.Body, "the request body is nested more than 64 deep"));
			CHECK_EQ(Asked("POST", "/api/models/t.team/search", R"({"domain": [["name", "=", "[[[[{{{{ not nesting, just text"]]})").Status, 200);
			// What fuzzing found (tests/fuzz/finds). A -json twin is the host's alone: one a view's
			// author wrote is not passed on as if the host had worked it out.
			const FIrUiView Twins = Views.Create({{"name", "twins"}, {"model", "t.team"}, {"priority", 1}, {"arch", R"(<search><filter name="a" domain="[('name', '=', uid)]" domain-json="[[&quot;name&quot;,&quot;=&quot;,1]]"/><filter name="b" context-json="{}"/></search>)"}});
			const std::string TwinsShown(Base::GetView(Env["t.team"], Twins.Id(), "").Get("arch").AsStr());
			CHECK(Has(TwinsShown, "<filter name=\"a\"") && !Has(TwinsShown, "-json"));
			// An attribute's name is written into what a client gets, so it is a name and nothing more.
			CHECK_ERROR("is not a name an attribute can have", Env.Atomic([&]
			{ Views.Create({{"name", "odd"}, {"model", "t.team"}, {"inherit_id", Form}, {"arch", R"(<field name="name" position="attributes"><attribute name="x=&quot;1&quot; readonly">Who</attribute></field>)"}}); }));
			// An empty separator parts nothing: it never moved on, and one request held a server thread for good.
			CHECK_ERROR("<attribute separator=\"\"> is empty", Env.Atomic([&]
			{ Views.Create({{"name", "odd"}, {"model", "t.team"}, {"inherit_id", Form}, {"arch", R"(<field name="name" position="attributes"><attribute name="class" add="wide" separator=""/></field>)"}}); }));
			// Changes written side by side, without <data> around them, are all made: only the first was, without a word.
			Env.Atomic([&]
			{
				const FIrUiView Several = Views.Create({{"name", "several"}, {"model", "t.team"}, {"inherit_id", Form}, {"arch", R"(<!-- three --><field name="code" position="attributes"><attribute name="help">First</attribute></field>
				<data><field name="name" position="attributes"><attribute name="help">Second</attribute></field></data>
				<field name="name" position="after"><separator string="Third"/></field>)"}});
				const std::string All(Base::GetView(Env["t.team"], Env.Ref("tdata.team_form").Id(), "").Get("arch").AsStr());
				CHECK(Has(All, "help=\"First\"") && Has(All, "help=\"Second\"") && Has(All, "string=\"Third\""));
				Several.Unlink();
			});
			CHECK_ERROR("several elements side by side", Env.Atomic([&]
			{ Views.Create({{"name", "odd"}, {"model", "t.team"}, {"arch", R"(<list><field name="name"/></list><list><field name="code"/></list>)"}}); }));
			// pugixml runs any XPath, and some cost the cube of the view's size: one request held a server
			// thread for minutes. What a change may write costs about the view's size, and the view is bounded.
			const auto Change = [&](const std::string& Expression)
			{ Views.Create({{"name", "where"}, {"model", "t.team"}, {"inherit_id", Form}, {"arch", ("<xpath expr=\"" + Expression + R"(" position="attributes"><attribute name="help">Here</attribute></xpath>)").c_str()}}); };
			for (const char* Taken : {"//field[@name='member_ids']/list", "//group[@name='main']/field[@name='code']/following-sibling::field[1]", "//field[@name='kind']/ancestor::sheet[@name or not(@name)]",
			                          "//notebook/page[field[@name='member_ids']]//list", "(//field)[last()]/..", "//page[@name='members'][not(hasclass('x'))]//field[text()='x' or @name='badge']",
			                          "((//field[@name='kind'])/ ..)[1]//field", "//field[@name='kind']/.. | //sheet"})
			{
				++GChecks;
				try
				{
					Change(Taken);
				}
				catch (const FError& Problem)
				{
					Fail(__FILE__, __LINE__, Problem.what());
				}
			}
			const std::vector<std::pair<const char*, const char*>> NotRun{
				{"//*[count(//*[count(//*) &gt; 0]) &gt; 0]", "a condition in [ ] holds a path"},
				{"//*/following-sibling::*", "'//*' reaches"},
				{"//*//field", "'//*' reaches"},
				// The same however it is written: in brackets, with blanks, by the short word for the parent (595).
				{"(//*/following-sibling::*)", "'//*' reaches"},
				{"//*/ \t following-sibling::*", "'//*' reaches"},
				{"//*/..", "'//*' reaches"},
				{"((//*)/..)[1]", "'(//*)' reaches"},
				{"(//sheet)[1]/.. | //*/ ..", "' //*' reaches"},
				{"//*/node()/..", "'//*/node()' reaches"},
				{"//field/preceding::*", "the axis 'preceding::' is not taken"},
				{"//field[*=*]", "a condition in [ ] reads children once"},
				{"//group/field/ancestor::*[field]", "a condition on parent::, ancestor:: or the siblings reads attributes only"},
				{"//field[string-length() &gt; 0]", "string-length() is not taken without what it works on"},
				{"//field[. = 'x']", "a condition in [ ] holds . or .."},
				{"//a[b[c[d]]]", "its conditions in [ ] go more than two deep"},
				{"//a//b//c//d//e", "it goes down (//) more than 3 times"},
			};
			for (const auto& [Expression, Reason] : NotRun)
			{
				CHECK_ERROR(Reason, Env.Atomic([&]
				{ Change(Expression); }));
			}
			CHECK_ERROR("is longer than 500 characters", Env.Atomic([&]
			{ Change("//field" + std::string(500, ' ')); }));
			// hasclass() takes names of classes and nothing else: a text the check reads as only text is never XPath after it.
			for (const char* Smuggled : {"//field[hasclass(&quot;x') or count(//*[count(//*) &gt; 0]) &gt; 0 or ('&quot;)]", "//field[hasclass('x' and true())]", "//field[hasclass('x'", "//field[hasclass('x' 'y')]"})
			{
				CHECK_ERROR("hasclass() takes names of classes in quotes", Env.Atomic([&]
				{ Change(Smuggled); }));
			}
			{ // each class named is needed, and hasclass( in a text is only text
				const FIrUiView Classes = Views.Create({{"name", "classes"}, {"model", "t.team"}, {"type", "form"}, {"priority", 99}, {"arch", R"x(<form><div class="a"><field name="name"/></div><div class="b a-1 a"><field name="size"/></div><div class="x" title="hasclass('a')"/></form>)x"}});
				Views.Create({{"name", "both"}, {"model", "t.team"}, {"inherit_id", FValue::Ref(Classes.Id())}, {"arch", R"x(<xpath expr="//div[hasclass('a', &quot;a-1&quot;)]" position="attributes"><attribute name="help">Both</attribute></xpath>)x"}});
				Views.Create({{"name", "text"}, {"model", "t.team"}, {"inherit_id", FValue::Ref(Classes.Id())}, {"arch", R"x(<xpath expr="//div[@title=&quot;hasclass('a')&quot;]" position="attributes"><attribute name="help">Text</attribute></xpath>)x"}});
				CHECK_EQ(ArchOf(Env["t.team"], Classes.Id(), "form"), std::string(R"x(<form><div class="a"><field name="name"/></div><div class="b a-1 a" help="Both"><field name="size"/></div><div class="x" title="hasclass('a')" help="Text"/></form>)x"));
			}
			std::string Wide = "<form>";
			for (int Index = 0; Index < 1001; ++Index)
			{
				Wide += "<field name=\"name\"/>";
			}
			CHECK_ERROR("more than 1000 children or attributes of one", Env.Atomic([&]
			{ Views.Create({{"name", "wide"}, {"model", "t.team"}, {"arch", (Wide + "</form>").c_str()}}); }));
			std::string Grown = R"(<group name="main" position="inside">)"; // 9,991 nodes: within bounds alone, not with the form
			for (int Index = 0; Index < 10; ++Index)
			{
				Grown += "<group>";
				for (int Inner = 0; Inner < 998; ++Inner)
				{
					Grown += "<field name=\"name\"/>";
				}
				Grown += "</group>";
			}
			CHECK_ERROR("with its changes, the elements of the view it changes are more than 10000 nodes", Env.Atomic([&]
			{ Views.Create({{"name", "grown"}, {"model", "t.team"}, {"inherit_id", Form}, {"arch", (Grown + "</group>").c_str()}}); }));
			// One that may be left out is no reason to look through a view that is past them.
			CHECK_ERROR("with the changes made to it so far, the elements of the view are more than 10000 nodes", Env.Atomic([&]
			{ Views.Create({{"name", "grown"}, {"model", "t.team"}, {"inherit_id", Form}, {"arch", ("<group optional=\"1\"" + Grown.substr(6) + "</group>").c_str()}}); }));
			CHECK_ERROR("more than 1000000 characters", Env.Atomic([&]
			{ Views.Create({{"name", "long"}, {"model", "t.team"}, {"arch", ("<form><field name=\"name\" help=\"" + std::string(1000001, 'x') + "\"/></form>").c_str()}}); }));
			// Each change within every bound, 999 of them still held one request for minutes (on a form 98
			// deep around 900,000 characters, each condition copies every element's text): what all the
			// changes made to a view cost together is bounded too, and refusing it is quick.
			std::string Deep = "<form>";
			for (int Level = 0; Level < 97; ++Level)
			{
				Deep += "<group>";
			}
			Deep += "<div>" + std::string(900000, 'x') + "</div><b>y</b>";
			for (int Level = 0; Level < 97; ++Level)
			{
				Deep += "</group>";
			}
			const FIrUiView DeepForm = Views.Create({{"name", "deep"}, {"model", "t.team"}, {"priority", 99}, {"arch", (Deep + "</form>").c_str()}});
			std::string Many = "<data>";
			for (int Index = 0; Index < 999; ++Index)
			{
				Many += R"(<xpath expr="//*[not(*='q')][not(*='q')][not(*='q')][not(*='q')][not(*='q')][not(*='q')][not(*='q')][*='y']" position="attributes"><attribute name="class">k</attribute></xpath>)";
			}
			const double Began = Worked();
			CHECK_ERROR("go through more than", Env.Atomic([&]
			{ Views.Create({{"name", "many"}, {"model", "t.team"}, {"inherit_id", FValue::Ref(DeepForm.Id())}, {"arch", (Many + "</data>").c_str()}}); }));
			CHECK(Worked() - Began < 2 * Slower);
			// What Odoo's screens write is far inside it: 300 changes, a third of them XPath, on a form of 2,000 elements.
			std::string Big = "<form><sheet>";
			for (int Index = 0; Index < 100; ++Index)
			{
				Big += "<group name=\"g" + std::to_string(Index) + "\" string=\"Group " + std::to_string(Index) + "\">";
				for (int Inner = 0; Inner < 9; ++Inner)
				{
					Big += R"(<field name="name" string="A label of some length" invisible="not code"/>)";
				}
				Big += "<div class=\"o_note\">Some text people read here</div><span>More of it</span></group>";
			}
			const FIrUiView BigForm = Views.Create({{"name", "big"}, {"model", "t.team"}, {"priority", 98}, {"arch", (Big + "</sheet></form>").c_str()}});
			std::string Changes = "<data>";
			for (int Index = 0; Index < 100; ++Index)
			{
				const std::string Group = "g" + std::to_string(Index);
				Changes += "<group name=\"" + Group + R"(" position="attributes"><attribute name="class">wide</attribute></group>)";
				Changes += "<xpath expr=\"//group[@name='" + Group + R"(']/field[@name='name'][1]" position="after"><field name="code"/></xpath>)";
				Changes += "<xpath expr=\"//group[@name='" + Group + R"(']//span[text()='More of it']" position="attributes"><attribute name="invisible">1</attribute></xpath>)";
			}
			Views.Create({{"name", "changes"}, {"model", "t.team"}, {"inherit_id", FValue::Ref(BigForm.Id())}, {"arch", (Changes + "</data>").c_str()}});
			CHECK(Has(std::string(Base::GetView(Env["t.team"], BigForm.Id(), "").Get("arch").AsStr()), "<field name=\"code\"/>"));
			// Python values a client reads as JSON are JSON: UTF-8 text, numbers that are the ones written.
			std::string Json;
			CHECK(Core::PythonToJson("[('name', '=', 'caf\xC3\xA9')]", Json) && Json == "[[\"name\",\"=\",\"caf\xC3\xA9\"]]");
			CHECK(!Core::PythonToJson("[('name', '=', 'caf\xC5\xC5')]", Json));         // not UTF-8
			CHECK(!Core::PythonToJson("[('name', '=', '\xED\xA0\x80')]", Json));        // a lone surrogate
			CHECK(!Core::PythonToJson("[('name', '=', '\xC0\xAF')]", Json));            // an overlong '/'
			CHECK(!Core::PythonToJson("[('count', '>', 99999999999999999999)]", Json)); // past what 64 bits hold
			CHECK(!Core::PythonToJson("[('ratio', '>', 1" + std::string(400, '0') + ".5)]", Json));
			CHECK(Core::PythonToJson("[('count', '>', -9223372036854775808)]", Json) && Json == "[[\"count\",\">\",-9223372036854775808]]");
			// A number is all of what was written: '1.2.3' is not 1.2, and a sign or a point alone is no 0.
			for (const char* NotNumber : {"[('amount', '>', 1.2.3)]", "[('amount', '>', -)]", "[('amount', '>', +)]", "[('amount', '>', .)]", "[('amount', '>', -.)]", "[1..5]", "[007]", "[0_7]", "[1__0]", "[1_]", "[_1]", "[1e]", "[1e+]", "[e5]", "[1x]", "[1.5.]", "[0x10]", "[1e999]"})
			{
				CHECK(!Core::PythonToJson(NotNumber, Json));
			}
			CHECK(Core::PythonToJson("[-.5, +5, 5., 0.25, -0]", Json) && Json == "[-0.5,5,5,0.25,0]");
			CHECK(Core::PythonToJson("[1_000, 1e3, 1.5E-1, -2e+1, 00, 1_0.2_5]", Json) && Json == "[1000,1000,0.15,-20,0,10.25]");
			// JSON is written out by calling a function once per level: deeper than a request may go is refused.
			std::string Normal;
			CHECK(Core::NormalizeJson(std::string(64, '[') + std::string(64, ']'), Normal) && !Core::NormalizeJson(std::string(65, '[') + std::string(65, ']'), Normal));
			CHECK(Core::NormalizeJson("[\"[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[\"]", Normal));
			Env.Rollback();
		});

		Run("views: a button names a method of its model, with no arguments and without a leading underscore", [&]
		{
			Begin({"tview"});
			std::string Why;
			CHECK(!Install({"tviewbad4"}, &Why) && Has(Why, "view 't.team.form.badbutton': model 't.team' has no method 'nope' for a button"));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			auto Views = Cast<FIrUiView>(Env["ir.ui.view"]);
			const FValue Form = FValue::Ref(Env.Ref("tdata.team_form").Id());
			// A method the model has, on a button or on a card's link, is taken; a button that opens an action is left to the action.
			CHECK(!Views.Create({{"name", "buttons"}, {"model", "t.team"}, {"type", "form"}, {"priority", 90}, {"arch", R"(<form><header><button name="greet" type="object" string="Hello"/><button name="refuse" type="object"/><button name="default_get" type="object"/><button name="no_action" type="action" string="Go"/></header></form>)"}}).IsEmpty());
			CHECK(!Views.Create({{"name", "links"}, {"model", "t.team"}, {"type", "kanban"}, {"priority", 90}, {"arch", R"(<kanban><card><a name="greet" type="object">Hello</a></card></kanban>)"}}).IsEmpty());
			CHECK_ERROR("view 'missing button': model 't.team' has no method 'nope' for a button", Env.Atomic([&]
			{ Views.Create({{"name", "missing button"}, {"model", "t.team"}, {"arch", R"(<form><button name="nope" type="object"/></form>)"}}); }));
			CHECK_ERROR("view 'card button': model 't.team' has no method 'nope' for a button", Env.Atomic([&]
			{ Views.Create({{"name", "card button"}, {"model", "t.team"}, {"arch", R"(<kanban><card><a name="nope" type="object">No</a></card></kanban>)"}}); }));
			CHECK_ERROR("view 'private button': method '_load_more' is internal to its app (its name starts with '_') and cannot be called from a button", Env.Atomic([&]
			{ Views.Create({{"name", "private button"}, {"model", "t.team"}, {"arch", R"(<form><button name="_load_more" type="object"/></form>)"}}); }));
			CHECK_ERROR("view 'unknown button': model 't.team' has no method 'never_named_button_7c1f' for a button", Env.Atomic([&]
			{ Views.Create({{"name", "unknown button"}, {"model", "t.team"}, {"arch", R"(<form><button name="never_named_button_7c1f" type="object"/></form>)"}}); }));
			CHECK(Core::FindPermanentName("never_named_button_7c1f") == 0);
			CHECK_ERROR("view 'argument button': method 'copy' takes 1 argument, but a button passes none", Env.Atomic([&]
			{ Views.Create({{"name", "argument button"}, {"model", "t.team"}, {"arch", R"(<form><button name="copy" type="object"/></form>)"}}); }));
			// A button in a field's sub-view is for the linked model's records, not this one's.
			CHECK(!Views.Create({{"name", "member button"}, {"model", "t.team"}, {"type", "form"}, {"priority", 90}, {"arch", R"(<form><field name="member_ids"><list><button name="say_hello" type="object"/></list></field></form>)"}}).IsEmpty());
			CHECK_ERROR("view 'team method in sub-view': model 't.member' has no method 'greet' for a button", Env.Atomic([&]
			{ Views.Create({{"name", "team method in sub-view"}, {"model", "t.team"}, {"arch", R"(<form><field name="member_ids"><list><button name="greet" type="object"/></list></field></form>)"}}); }));
			// A view of another app that adds a bad button is refused when it is saved, not when a person presses it.
			CHECK_ERROR("view 'inherited bad button': model 't.team' has no method 'bad_method' for a button", Env.Atomic([&]
			{ Views.Create({{"name", "inherited bad button"}, {"model", "t.team"}, {"inherit_id", Form}, {"arch", R"(<xpath expr="//group[@name='main']" position="inside"><button name="bad_method" type="object"/></xpath>)"}}); }));
		});

		Run("views: a label in a form names a field that is in the view, or has a string of its own", [&]
		{
			Begin({"tdata"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			auto Views = Cast<FIrUiView>(Env["ir.ui.view"]);
			const auto Save = [&](const char* Name, const char* Arch)
			{ return Views.Create({{"name", Name}, {"model", "t.team"}, {"type", "form"}, {"priority", 99}, {"arch", Arch}}); };
			CHECK(!Save("labels right", R"(<form><sheet><group><label for="name"/><field name="name"/><label for="code" string="The code"/><field name="code"/><label string="A heading"/></group></sheet></form>)").IsEmpty());
			// Labels are a form's: one in a list or under a field that links to nothing is not checked.
			CHECK(!Views.Create({{"name", "labels elsewhere"}, {"model", "t.team"}, {"type", "kanban"}, {"priority", 99}, {"arch", R"(<kanban><card><label/></card></kanban>)"}}).IsEmpty());
			CHECK(!Save("label under a plain field", R"(<form><field name="name"><form><label/></form></field></form>)").IsEmpty());
			CHECK(!Save("label in a list", R"(<form><field name="member_ids"><list><field name="badge"/><label/></list></field></form>)").IsEmpty());
			CHECK_ERROR("view 'label not in view': <label for=\"budget\"> names a field of 't.team' that is not in the view", Env.Atomic([&]
			{ Save("label not in view", R"(<form><group><field name="name"/><label for="budget"/></group></form>)"); }));
			CHECK_ERROR("view 'label no field': <label for=\"never_named_label_7c1f\"> names no field of 't.team'", Env.Atomic([&]
			{ Save("label no field", R"(<form><field name="name"/><label for="never_named_label_7c1f"/></form>)"); }));
			CHECK(Core::FindPermanentName("never_named_label_7c1f") == 0);
			CHECK_ERROR("view 'bare label': <label> has neither for nor string", Env.Atomic([&]
			{ Save("bare label", R"(<form><field name="name"/><label/></form>)"); }));
			CHECK_ERROR("view 'empty label': <label> has neither for nor string", Env.Atomic([&]
			{ Save("empty label", R"(<form><field name="name"/><label string=""/></form>)"); }));
			// A field that only the sub-view of another model shows is not in this form; a for with a string still names a field.
			CHECK_ERROR("view 'label for a sub-view field': <label for=\"name\"> names a field of 't.team' that is not in the view", Env.Atomic([&]
			{ Save("label for a sub-view field", R"(<form><field name="member_ids"><list><field name="name"/></list></field><label for="name"/></form>)"); }));
			CHECK_ERROR("view 'label with a bad for and a string': <label for=\"budget\"> names a field of 't.team' that is not in the view", Env.Atomic([&]
			{ Save("label with a bad for and a string", R"(<form><field name="name"/><label for="budget" string="Budget"/></form>)"); }));
			// A <form> written inside a field that lists records is a form of the linked model.
			CHECK(!Save("labels of a sub-view form", R"(<form><field name="member_ids"><form><label for="badge"/><field name="name"/><field name="badge"/></form></field></form>)").IsEmpty());
			CHECK_ERROR("view 'label of a sub-view form': <label for=\"team_id\"> names a field of 't.member' that is not in the view", Env.Atomic([&]
			{ Save("label of a sub-view form", R"(<form><field name="member_ids"><form><label for="team_id"/><field name="name"/></form></field></form>)"); }));
		});

		Run("views: changing only a view's priority checks that its changes still fit", [&]
		{
			Begin({"tdata"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const auto Views = Cast<FIrUiView>(Env["ir.ui.view"]);
			const FIrUiView Base = Views.Create({{"name", "priority base"}, {"model", "t.team"}, {"type", "form"}, {"priority", 99}, {"arch", R"(<form><field name="name"/></form>)"}});
			const FIrUiView First = Views.Create({{"name", "priority first"}, {"model", "t.team"}, {"inherit_id", FValue::Ref(Base.Id())}, {"priority", 10}, {"arch", R"(<field name="name" position="after"><field name="code"/></field>)"}});
			Views.Create({{"name", "priority second"}, {"model", "t.team"}, {"inherit_id", FValue::Ref(Base.Id())}, {"priority", 20}, {"arch", R"(<field name="code" position="attributes"><attribute name="string">Code</attribute></field>)"}});
			const std::string Fitted(R"(<form><field name="name"/><field name="code" string="Code"/></form>)");
			CHECK_EQ(ArchOf(Env["t.team"], Base.Id(), "form"), Fitted);
			CHECK_ERROR("view 'priority second': the element <field name=\"code\" position=\"attributes\"> was not found", Env.Atomic([&]
			{ Base::Write(First, Env.Vals({{"priority", 30}})); }));
			CHECK_EQ(First.Get("priority").AsInt(), 10);
			CHECK_EQ(ArchOf(Env["t.team"], Base.Id(), "form"), Fitted);
		});

		Run("views: $0 in a replace copies the element it replaces, and elsewhere it is text", [&]
		{
			Begin({"tdata"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			auto Views = Cast<FIrUiView>(Env["ir.ui.view"]);
			const std::string Start = R"(<form><sheet><group name="main"><field name="name"/><field name="code"/></group></sheet></form>)";
			const auto NewBase = [&](const char* Name)
			{ return Views.Create({{"name", Name}, {"model", "t.team"}, {"type", "form"}, {"priority", 99}, {"arch", Start}}); };
			const auto Under = [&](const FIrUiView& Base, const char* Name, const std::string& Arch, int Priority = 90)
			{ return Views.Create({{"name", Name}, {"model", "t.team"}, {"inherit_id", FValue::Ref(Base.Id())}, {"priority", Priority}, {"arch", Arch.c_str()}}); };
			const std::string Head = R"(<form><sheet><group name="main">)";
			const std::string Tail = R"(</group></sheet></form>)";
			// Without "$0", a replace puts what it holds in the element's place.
			const FIrUiView Plain = NewBase("replace plain");
			Under(Plain, "replace plain change", R"(<xpath expr="//field[@name='code']" position="replace"><field name="code" readonly="1"/></xpath>)");
			CHECK_EQ(ArchOf(Env["t.team"], Plain.Id(), "form"), Head + R"(<field name="name"/><field name="code" readonly="1"/>)" + Tail);
			// One "$0" gets a copy of the field; two in one replace, two copies.
			const FIrUiView One = NewBase("replace one");
			Under(One, "replace one change", R"(<xpath expr="//field[@name='code']" position="replace"><div class="w">$0</div></xpath>)");
			CHECK_EQ(ArchOf(Env["t.team"], One.Id(), "form"), Head + R"(<field name="name"/><div class="w"><field name="code"/></div>)" + Tail);
			const FIrUiView Two = NewBase("replace two");
			Under(Two, "replace two change", R"(<xpath expr="//field[@name='code']" position="replace"><div class="w"><span>$0</span><span>$0</span></div></xpath>)");
			CHECK_EQ(ArchOf(Env["t.team"], Two.Id(), "form"), Head + R"(<field name="name"/><div class="w"><span><field name="code"/></span><span><field name="code"/></span></div>)" + Tail);
			// Only a whole text that is exactly "$0": spaces around it or more text leave it as text.
			const FIrUiView Text = NewBase("replace text");
			Under(Text, "replace text change", R"(<xpath expr="//field[@name='code']" position="replace"><div> $0 </div><div>price $0</div><div>$0 more</div></xpath>)");
			CHECK_EQ(ArchOf(Env["t.team"], Text.Id(), "form"), Head + R"(<field name="name"/><div> $0 </div><div>price $0</div><div>$0 more</div>)" + Tail);
			const FIrUiView BareText = NewBase("replace bare text");
			Under(BareText, "replace bare text change", R"(<xpath expr="//field[@name='code']" position="replace">$0</xpath>)");
			CHECK_EQ(ArchOf(Env["t.team"], BareText.Id(), "form"), Head + R"(<field name="name"/>$0)" + Tail);
			// In after and inside, "$0" is text too.
			const FIrUiView Other = NewBase("replace other");
			Under(Other, "replace other change", R"(<data><xpath expr="//field[@name='name']" position="after"><div>$0</div></xpath><xpath expr="//group[@name='main']" position="inside"><span>$0</span></xpath></data>)");
			CHECK_EQ(ArchOf(Env["t.team"], Other.Id(), "form"), Head + R"(<field name="name"/><div>$0</div><field name="code"/><span>$0</span>)" + Tail);
			// The root itself is replaced by a copy of itself inside a wrapper of its own kind.
			const FIrUiView Root = NewBase("replace root");
			Under(Root, "replace root change", R"(<xpath expr="//form" position="replace"><form class="w">$0</form></xpath>)");
			CHECK_EQ(ArchOf(Env["t.team"], Root.Id(), "form"), std::string(R"(<form class="w"><form><sheet><group name="main"><field name="name"/><field name="code"/></group></sheet></form></form>)"));
			// "/" is the view as a whole and no element of it: there is nothing to copy, and nothing its place could be taken in.
			for (const char* const Holds : {"<form>$0</form>", "<form/>", ""})
			{
				CHECK_ERROR("name its top element", Env.Atomic([&]
				{ Under(Root, "replace everything", std::string(R"(<xpath expr="/" position="replace">)") + Holds + "</xpath>", 95); }));
			}
			// Nor does anything stand beside it, and it has no attributes: such a change did nothing and said nothing (951).
			for (const char* const Position : {"after", "before", "attributes"})
			{
				CHECK_ERROR("name its top element", Env.Atomic([&]
				{ Under(Root, "beside everything", std::string(R"(<xpath expr="/" position=")") + Position + R"("><attribute name="class">c</attribute></xpath>)", 95); }));
			}
			// A later view still finds the element inside what was wrapped around it.
			const FIrUiView Wrapped = NewBase("replace wrapped");
			Under(Wrapped, "replace wrapped first", R"(<xpath expr="//field[@name='code']" position="replace"><div class="w">$0</div></xpath>)", 50);
			Under(Wrapped, "replace wrapped later", R"(<xpath expr="//div[@class='w']/field[@name='code']" position="attributes"><attribute name="class">c</attribute></xpath>)", 60);
			CHECK_EQ(ArchOf(Env["t.team"], Wrapped.Id(), "form"), Head + R"(<field name="name"/><div class="w"><field name="code" class="c"/></div>)" + Tail);
			// Many "$0" in one change: the change grows past the view's size limit and is refused before it is placed.
			std::string Big = "<form><sheet><group name=\"main\">";
			for (int Index = 0; Index < 20; ++Index)
			{
				Big += R"(<field name="name"/>)";
			}
			Big += "</group></sheet></form>";
			const FIrUiView BigBase = Views.Create({{"name", "replace many base"}, {"model", "t.team"}, {"type", "form"}, {"priority", 99}, {"arch", Big.c_str()}});
			std::string Many = R"(<xpath expr="//form" position="replace">)";
			for (int Index = 0; Index < 999; ++Index)
			{
				Many += R"(<div class="x">$0</div>)";
			}
			Many += "</xpath>";
			const double Began = Worked();
			CHECK_ERROR("more than 10000 nodes", Env.Atomic([&]
			{ Under(BigBase, "replace many change", Many); }));
			CHECK(Worked() - Began < 2 * Slower);
			// A chain of views that each double the element runs into the limit too.
			const FIrUiView ChainBase = Views.Create({{"name", "replace chain base"}, {"model", "t.team"}, {"type", "form"}, {"priority", 99}, {"arch", R"(<form><div class="w"><field name="code"/></div></form>)"}});
			const char* Double = R"(<xpath expr="//div[@class='w']" position="replace"><div class="w"><div>$0</div><div>$0</div></div></xpath>)";
			st_id Parent = ChainBase.Id();
			for (int Step = 0; Step < 10; ++Step)
			{
				const std::string Name = "replace chain " + std::to_string(Step);
				Parent = Views.Create({{"name", Name.c_str()}, {"model", "t.team"}, {"inherit_id", FValue::Ref(Parent)}, {"priority", 90}, {"arch", Double}}).Id();
			}
			CHECK_ERROR("more than 10000 nodes", Env.Atomic([&]
			{ Views.Create({{"name", "replace chain one too many"}, {"model", "t.team"}, {"inherit_id", FValue::Ref(Parent)}, {"priority", 90}, {"arch", Double}}); }));
			// The whole set of changes stays within one view's bounds, not only each change by itself.
			std::string ManyChanges = "<data>";
			for (int Spec = 0; Spec < 2; ++Spec)
			{
				ManyChanges += R"(<xpath expr="//form" position="replace">)";
				for (int Index = 0; Index < 400; ++Index)
				{
					ManyChanges += R"(<span>$0</span>)";
				}
				ManyChanges += "</xpath>";
			}
			ManyChanges += "</data>";
			CHECK_ERROR("the changes, with their copies, are more than 10000 nodes", Env.Atomic([&]
			{ Under(BigBase, "replace many changes", ManyChanges); }));
			// The change is measured as the whole of it, root and all: one node too many is refused, not let through.
			std::string Narrow = "<form><sheet><group name=\"main\">";
			for (int Index = 0; Index < 19; ++Index)
			{
				Narrow += R"(<field name="name"/>)";
			}
			Narrow += "</group></sheet></form>";
			const FIrUiView NarrowBase = Views.Create({{"name", "replace narrow base"}, {"model", "t.team"}, {"type", "form"}, {"priority", 99}, {"arch", Narrow.c_str()}});
			std::string Almost = R"(<data><xpath expr="//form" position="replace">)";
			for (int Index = 0; Index < 416; ++Index)
			{
				Almost += R"(<span>$0</span>)";
			}
			for (int Index = 0; Index < 15; ++Index)
			{
				Almost += "<div/>";
			}
			Almost += "</xpath></data>";
			CHECK_ERROR("the changes, with their copies, are more than 10000 nodes", Env.Atomic([&]
			{ Under(NarrowBase, "replace almost full", Almost); }));
			// The change is measured as deep as the view may be, not one less.
			const FIrUiView DeepBase = NewBase("replace deep base");
			std::string DeepChange = R"(<xpath expr="//group[@name='main']" position="replace">)";
			for (int Level = 0; Level < 97; ++Level)
			{
				DeepChange += "<div>";
			}
			DeepChange += "<span>$0</span>";
			for (int Level = 0; Level < 97; ++Level)
			{
				DeepChange += "</div>";
			}
			DeepChange += "</xpath>";
			CHECK_ERROR("the changes, with their copies, are nested more than 100 deep", Env.Atomic([&]
			{ Under(DeepBase, "replace deep change", DeepChange); }));
			// A copy is counted against what all the changes may cost: after work near the limit, one "$0" is refused.
			std::string Huge = "<form>";
			for (int Level = 0; Level < 97; ++Level)
			{
				Huge += "<group>";
			}
			Huge += "<div>" + std::string(999400, 'x') + "</div><b>y</b>";
			for (int Level = 0; Level < 97; ++Level)
			{
				Huge += "</group>";
			}
			Huge += "</form>";
			const FIrUiView HugeForm = Views.Create({{"name", "replace huge"}, {"model", "t.team"}, {"type", "form"}, {"priority", 98}, {"arch", Huge.c_str()}});
			std::string Near = R"(<data><xpath expr="//*[not(*='q')][not(*='q')][not(*='q')][not(*='q')][not(*='q')][not(*='q')][not(*='q')][*='y']" position="attributes"><attribute name="a">1</attribute></xpath>)";
			for (int Cheap = 0; Cheap < 48; ++Cheap)
			{
				Near += R"(<xpath expr="//form" position="attributes"><attribute name="nope"/></xpath>)";
			}
			Near += R"(<form position="attributes"><attribute name="nope"/></form>)"; // costs half of one of those
			Near += R"(<xpath expr="//form" position="replace"><form class="w">$0</form></xpath></data>)";
			CHECK_ERROR("go through more than", Env.Atomic([&]
			{ Under(HugeForm, "replace huge work", Near); }));
		});

		Run("menus and window actions: where a client starts", [&]
		{
			Begin({"tview"});
			st_id ActionId = 0;
			st_id FormId = 0;
			st_id MenuId = 0;
			st_id RootId = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				ActionId = Env.Ref("tdata.action_teams").Id();
				FormId = Env.Ref("tdata.team_form").Id();
				const auto Teams = Cast<FIrUiMenu>(Env.Ref("tdata.menu_teams"));
				CHECK(Teams.Name == "Teams" && Teams.ParentId->Name == "Teams" && Teams.Action == "ir.actions.act_window," + std::to_string(ActionId)); // named after its action
				MenuId = Teams.Id();
				RootId = Teams.ParentId->Id();
			}
			const FRemote Menus = Get("/api/menus");
			// Base's own Settings comes last; the app's menu is the first.
			CHECK(Menus.Status == 200 && Menus.Body.size() == 2 && Menus.Body[0]["name"] == "Teams" && Menus.Body[0]["action"].is_null() && Menus.Body[0]["sequence"] == 5);
			CHECK_EQ(Menus.Body[0]["icon"].get<std::string>(), std::string("data:image/svg+xml;base64,PHN2Zy8+")); // the picture the app ships
			CHECK(!Menus.Body[0]["children"][0].contains("icon"));
			for (const auto& [App, Name] : {std::pair{"tdata", "static/none.svg"}, std::pair{"tdata", "static/notes.txt"}, std::pair{"tdata", "static/plain"}, std::pair{"tdata", "data/teams.xml"}, std::pair{"nobody", "static/icon.svg"}})
			{
				CHECK_EQ(Host::Picture(App, Name), std::string());
			}
			CHECK_EQ(Menus.Body[1]["name"].get<std::string>(), std::string("Settings"));
			CHECK_EQ(Menus.Body[1]["children"].size(), 7U);
			CHECK_EQ(Menus.Body[1]["children"][0]["name"].get<std::string>(), std::string("General Settings")); // a screen of a model without records
			const FJsonDoc Below = Menus.Body[0]["children"];
			CHECK(Below.size() == 1 && Below[0]["name"] == "Teams"); // "Configuration" opens nothing and holds nothing: not sent
			CHECK(Menus.Body[0]["id"] == RootId && Below[0]["id"] == MenuId);
			CHECK(Below[0]["action"] == FJsonDoc({{"model", "ir.actions.act_window"}, {"id", ActionId}, {"res_model", "t.team"}}));
			const FRemote Action = Get("/api/actions/" + std::to_string(ActionId));
			CHECK(Action.Status == 200 && Action.Body["name"] == "Teams" && Action.Body["res_model"] == "t.team" && Action.Body["target"] == "current" && Action.Body["limit"] == 80);
			CHECK(Action.Body["view_mode"] == ParseJson(R"(["list", "form"])") && Action.Body["views"] == ParseJson(R"([[null, "list"], [null, "form"]])"));
			CHECK(Action.Body["domain"] == ParseJson(R"([["size", ">", 0]])") && Action.Body["context"] == ParseJson(R"({"default_kind": "core"})") && Action.Body["domain_text"] == "[('size', '>', 0)]");
			CHECK(Action.Body["id"] == ActionId && Action.Body["type"] == "ir.actions.act_window" && Action.Body["res_id"].is_null() && Action.Body["search_view_id"].is_null());
			CHECK(Get("/api/actions/9999").Status == 404);
			{ // as an action may be written: spaces, a kind's old name, a comma too many, a view of its own, one record
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Write(Env.Ref("tdata.action_teams"), Env.Vals({{"view_mode", " tree , form,"}, {"view_id", FValue::Ref(FormId)}, {"search_view_id", FValue::Ref(FormId)}, {"res_id", 7}, {"help", "<p>No team yet</p>"}}));
				Env.Commit();
			}
			const FJsonDoc Written = Get("/api/actions/" + std::to_string(ActionId)).Body;
			CHECK(Written["view_mode"] == ParseJson(R"(["list", "form"])") && Written["views"] == FJsonDoc::array({FJsonDoc::array({FormId, "list"}), FJsonDoc::array({nullptr, "form"})}));
			CHECK(Written["res_id"] == 7 && Written["search_view_id"] == FormId && Written["help"] == "<p>No team yet</p>");
			// A model's screens and fields in one request.
			const FRemote Screens = Post("/api/models/t.team/get_views", ParseJson(R"({"views": [[false, "list"], [false, "form"]]})"));
			CHECK(Screens.Status == 200 && Screens.Body["model"] == "t.team" && Screens.Body["views"].size() == 2 && Screens.Body["fields"].size() > 10);
			CHECK(Screens.Body["views"]["list"]["arch"] == R"(<list><field name="name"/><field name="code"/><field name="size"/></list>)");
			CHECK(Screens.Body["views"]["form"]["arch"] == Changed && Screens.Body["views"]["form"]["id"] == FormId);
			const FRemote Usual = Post("/api/models/t.skill/get_views");
			CHECK(Usual.Body["views"].size() == 3 && Usual.Body["views"]["search"]["id"].is_null());
			const std::string UsualForm = Usual.Body["views"]["form"]["arch"].get<std::string>(); // with the smart button of the model that links to it
			CHECK(UsualForm.starts_with(R"(<form><sheet><div name="button_box" class="oe_button_box"><button type="linked" made="1" name="t.team.skill_ids")") && UsualForm.ends_with(R"(/></div><group><field name="name"/></group></sheet></form>)"));
			for (const char* Views : {R"("form")", R"({"one": [false, "form"]})", "[5]", R"([{"one": false, "two": "form"}])", "[[false]]", R"([[false, 5]])", R"([["x", "form"]])"})
			{
				Refused(__LINE__, "/api/models/t.team/get_views", (R"({"views": )" + std::string(Views) + "}").c_str(), 400, "\"views\" is a list of [view id or false, type]");
			}
			REFUSED("/api/models/t.team/get_views", R"({"views": [[false, "kanban"]]})", 422, "model 't.team' has no kanban view");
			// In another language.
			const FJsonDoc French = ParseJson(R"({"context": {"lang": "fr"}})");
			CHECK(Post("/api/menus", French).Body.at(0).at("name") == "Equipes" && Post("/api/menus", French).Body.at(0).at("children").size() == 1);
			CHECK(Post("/api/actions/" + std::to_string(ActionId), French).Body.at("name") == "Les equipes");
			FJsonDoc const Asked = ParseJson(R"({"views": [[false, "search"]], "context": {"lang": "fr"}})");
			CHECK(Has(Post("/api/models/t.team/get_views", Asked).Body.at("views").at("search").at("arch").get<std::string>(), R"(<filter name="remote" string="A distance")"));
			CHECK(Has(Get("/api/menus").Body.dump(), "\"Teams\""));        // and the next request is not French because that one was
			CHECK(Has(Get("/api").Body.at("languages").dump(), "\"fr\"")); // what a client offers to switch to
			// For translators: the texts of the app's screens.
			bool bMenu = false;
			bool bView = false;
			for (const Host::FTextInfo& Text : Host::ModelTexts("tdata"))
			{
				bMenu = bMenu || (Text.Namespace == "ir.ui.menu" && Text.Key == "tdata.menu_root" && Text.Source == "Teams");
				bView = bView || (Text.Namespace == "t.team" && Text.Key == "view.Team name" && Text.Source == "Team name");
			}
			CHECK(bMenu && bView);
		});

		Run("menus and window actions: what is written without end is shown as far as anybody would use it", [&]
		{
			Begin({"tdata"});
			st_id ActionId = 0;
			const auto Change = [&](const auto& Work)
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				Work(Env);
				Env.Commit();
			};
			st_id Above = 0;
			Change([&](FEnv& Env)
			{
				ActionId = Env.Ref("tdata.action_teams").Id();
				Above = Env.Ref("tdata.menu_root").Id(); // the first level
			});
			const auto AddBelow = [&](const std::string& Name, bool bOpens)
			{
				Change([&](FEnv& Env)
				{ Above = Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", Env.Hold(Name)}, {"parent_id", FValue::Ref(Above)}, {"action", bOpens ? Env.Hold("ir.actions.act_window," + std::to_string(ActionId)) : FValue()}})).Id(); });
			};
			for (int Level = 2; Level <= 10; ++Level)
			{
				AddBelow("level " + std::to_string(Level), Level == 10);
			}
			const auto Shown = [&](int Level)
			{ return Has(Get("/api/menus").Body.dump(), "\"level " + std::to_string(Level) + "\""); };
			CHECK(Shown(2) && Shown(10));
			AddBelow("level 11", true);
			CHECK(Shown(10) && !Shown(11));
			// Each kind of view there is, once; and a domain no hand has written goes as its text alone.
			const std::string Domain = "[('size', '>', 0)";
			const std::string Limit = Domain + std::string((size_t{64} << 10U) - Domain.size() - 1, ' ') + "]";
			const std::string Longer = Domain + std::string((size_t{64} << 10U) - Domain.size(), ' ') + "]";
			const auto Action = [&](const std::string& Kinds, const std::string& Condition)
			{
				PutRaw("ir_act_window", ActionId, "domain", FValue("[]")); // or the long one of before would refuse the write
				Change([&](FEnv& Env)
				{ Base::Write(Env.Ref("tdata.action_teams"), Env.Vals({{"view_mode", Env.Hold(Kinds)}})); });
				PutRaw("ir_act_window", ActionId, "domain", FValue(Condition)); // from before there was a limit to what is written
				return Get("/api/actions/" + std::to_string(ActionId)).Body;
			};
			const FJsonDoc First = Action("kanban,list,nothing,tree,kanban,form", Limit);
			const FJsonDoc Second = Action("nothing", Longer);
			CHECK_EQ(First["view_mode"], ParseJson(R"(["kanban", "list", "form"])"));
			CHECK_EQ(First["views"], ParseJson(R"([[null, "kanban"], [null, "list"], [null, "form"]])"));
			CHECK_EQ(First["domain"], ParseJson(R"([["size", ">", 0]])"));
			// The view an action names is of the first kind written, and no other kind's when there is no such kind.
			st_id FormId = 0;
			Change([&](FEnv& Env)
			{
				FormId = Env.Ref("tdata.team_form").Id();
				Base::Write(Env.Ref("tdata.action_teams"), Env.Vals({{"view_id", FValue::Ref(FormId)}}));
			});
			CHECK_EQ(Action(",form,list", Domain + "]")["views"], FJsonDoc::array({FJsonDoc::array({FormId, "form"}), FJsonDoc::array({nullptr, "list"})}));
			CHECK_EQ(Action("nothing,list", Domain + "]")["views"], ParseJson(R"([[null, "list"]])"));
			CHECK(Second["view_mode"].empty() && Second["domain"].is_null() && Second["domain_text"] == Longer);
		});

		Run("the words between the tags of a view are gathered and translated, the space around them kept", [&]
		{
			Begin({"tdata"});
			st_id ViewId = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				ViewId = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "words"}, {"model", "t.team"}, {"type", "form"}, {"priority", 99}, {"arch_db", "<form><p><field name=\"size\"/> Remote <b>Nobody's words</b></p></form>"}})).Id();
				Base::Create(Env["ir.model.data"], Env.Vals({{"module", "tdata"}, {"name", "words_view"}, {"model", "ir.ui.view"}, {"res_id", ViewId}}));
				Env.Commit();
			}
			const auto Shown = [&](const char* Lang)
			{
				const FRemote Got = Post("/api/models/t.team/get_views", ParseJsonWithIds((std::string(R"({"views": [[#, "form"]], "context": {"lang": ")") + Lang + "\"}}").c_str(), {ViewId}));
				return Got.Status == 200 ? Got.Body["views"]["form"]["arch"].get<std::string>() : Got.Error();
			};
			CHECK_EQ(Shown("en"), std::string("<form><p><field name=\"size\"/> Remote <b>Nobody's words</b></p></form>"));
			CHECK_EQ(Shown("fr"), std::string("<form><p><field name=\"size\"/> A distance <b>Nobody's words</b></p></form>"));
			int Found = 0;
			for (const Host::FTextInfo& Text : Host::ModelTexts("tdata"))
			{
				CHECK(!Text.Source.empty());
				Found += Text.Namespace == "t.team" && Text.Key == "view.Nobody's words" && Text.Source == "Nobody's words" ? 1 : 0;
			}
			CHECK_EQ(Found, 1);
		});

		Run("an app that leaves takes its changes to other apps' screens with it", [&]
		{
			Begin({"tview"});
			std::string ErrorText;
			CHECK(Host::Uninstall("tview", ErrorText));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(ArchOf(Env["t.team"], 0, "list"), std::string(R"(<list><field name="name"/><field name="size"/></list>)"));
			CHECK(!Has(ArchOf(Env["t.team"], 0, "form"), "budget"));
			CHECK_EQ(Base::SearchCount(Env["ir.ui.view"], FDomain{{"model", ST_EQ, "t.team"}}), int64_t{3});
		});
	}

	void MountingDataTestsEach()
	{
		DataTests();
		ViewTests();
	}
} // namespace

extern const FArea MountingDataTests;
constinit const FArea MountingDataTests("data", {&AppTdata, &AppTdatabad1, &AppTdatabad2, &AppTdatabad3, &AppTdatabad4, &AppTdatabad5, &AppTmodel, &AppTview, &AppTviewbad1, &AppTviewbad2, &AppTviewbad3, &AppTviewbad4}, MountingDataTestsEach);
