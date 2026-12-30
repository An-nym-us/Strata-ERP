// An app whose build changes while its version may stay, for the upgrade at start (tests/mounting/StartUpgradeTests.cpp), and
// one that needs it (FIXTURE_LEAF) and extends its model and its list. Each step has what the one before has, and:
//   1  a thing with a name, its list, the action that shows it and a menu; every load of the data files is counted
//   2  a note on the thing with a rule about it, its form, and a menu for notes under the first (the leaf: a menu of its own
//      under that one); a mood with a default, which the step to 1.1 sets, and a title worked out unless it is given, which
//      the data files give
//   3  as 2, and a data file that cannot be loaded, as it names a menu there is none of
//   4  as 2, and a data file whose loading says so in the server's log and waits until the server is ended
//   5  as 2, and the list shows the note in place of the name, which the leaf's part of that list hangs on
//   6  as 1, and the name is called label
//   7  as 1, and a field on the system parameters, which the server reads as it takes its turn to change the apps
//   8  as 1, and it takes its time: loading its data files, being installed (one hook ends the transaction before) and leaving
// The build gives the version, so that one step is built at several versions, and two steps at one.
#include "Strata/Base.h"

#include <Strata/BaseModels.h>

#if !FIXTURE_LEAF
#	include <string>
#	if FIXTURE_STEP == 4 || FIXTURE_STEP == 8
#		include <chrono>
#		include <thread>
#	endif
#	if FIXTURE_STEP == 4
#		include <iostream>
#	endif
#endif

using namespace Strata;

#if FIXTURE_LEAF
STRATA_APP()
{
	App.Model("shiftleaf.leaf").Field("name", Char());
	App.Extend("shifting.thing").Field("leaves", Integer()); // a part of its own in the other's model
	App.Data("views/leaf.xml", R"(<odoo>
<menuitem id="menu_leaf" name="Leaves" parent="shifting.menu_root"/>
<record id="thing_list_leaves" model="ir.ui.view"><field name="name">shifting.thing.list.leaves</field><field name="model">shifting.thing</field>
	<field name="inherit_id" ref="shifting.thing_list"/>
	<field name="arch" type="xml"><field name="name" position="after"><field name="leaves"/></field></field></record>
</odoo>)");
#	if FIXTURE_STEP >= 2
	App.Data("views/leaf_notes.xml", R"(<odoo><menuitem id="menu_leaf_notes" name="Leaf notes" parent="shifting.menu_notes"/></odoo>)");
#	endif
}
#else
static constexpr TMethod<void()> CountLoads{"count_loads"};
#	if FIXTURE_STEP == 4 || FIXTURE_STEP == 8
static constexpr TMethod<void()> PauseUpgrade{"pause_upgrade"};
#	endif
#	if FIXTURE_STEP >= 2 && FIXTURE_STEP <= 5
static constexpr TMethod<void()> ComputeTitle{"_compute_title"};
static constexpr TMethod<void()> GiveTitles{"give_titles"};
#	endif
#	if FIXTURE_STEP == 5
#		define FIXTURE_LISTED "note"
#	elif FIXTURE_STEP == 6
#		define FIXTURE_LISTED "label"
#		define FIXTURE_NAME "label", Char().RenamedFrom({"name"})
#	else
#		define FIXTURE_LISTED "name"
#	endif
#	ifndef FIXTURE_NAME
#		define FIXTURE_NAME "name", Char()
#	endif

#	if FIXTURE_STEP == 8
namespace
{
	// Work of two seconds and a half between two questions to the database.
	void TakeTime(const FEnv& Env)
	{
		Base::Search(Env["shifting.thing"], FDomain());
		std::this_thread::sleep_for(std::chrono::milliseconds(2500));
		Base::Search(Env["shifting.thing"], FDomain());
	}
} // namespace
#	endif

STRATA_APP()
{
	// How often the data files were loaded: once when it is installed, once each time it is brought up to date.
	App.Model("shifting.thing").Field(FIXTURE_NAME).Method(CountLoads, [](TCall<void()>& Self)
	{
		const FRecordset Counted = Base::Search(Self.Env()["ir.config_parameter"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "shifting.loads"}});
		if (Counted.IsEmpty())
		{
			Base::Create(Self.Env()["ir.config_parameter"], Self.Env().Vals({{"key", "shifting.loads"}, {"value", "1"}}));
		}
		else
		{
			Base::Write(Counted, Self.Env().Vals({{"value", std::to_string(std::stoi(std::string(Counted.Get("value").AsStr())) + 1)}}));
		}
	});
	App.Data("views/thing.xml", R"(<odoo>
<record id="thing_list" model="ir.ui.view"><field name="name">shifting.thing.list</field><field name="model">shifting.thing</field>
	<field name="arch" type="xml"><list><field name=")" FIXTURE_LISTED R"("/></list></field></record>
<record id="thing_action" model="ir.actions.act_window"><field name="name">Things</field><field name="res_model">shifting.thing</field></record>
<menuitem id="menu_root" name="Shifting" action="thing_action"/>
<function model="shifting.thing" name="count_loads"/>
</odoo>)");
	// Loaded after the list it changes, and hung on what that shows: while a step that shows another field is loaded, this one is still the step's before.
	App.Data("views/called.xml", R"(<odoo>
<record id="thing_list_called" model="ir.ui.view"><field name="name">shifting.thing.list.called</field><field name="model">shifting.thing</field>
	<field name="inherit_id" ref="thing_list"/>
	<field name="arch" type="xml"><field name=")" FIXTURE_LISTED R"(" position="attributes"><attribute name="string">Called</attribute></field></field></record>
</odoo>)");
#	if FIXTURE_STEP >= 2 && FIXTURE_STEP <= 5
	App.Extend("shifting.thing").Field("note", Char()).Check("noted", FDomain{{.Field = "note", .OperatorCode = ST_NE, .Value = "refused"}}, "Not that note");
	App.Extend("shifting.thing").Field("mood", Char().Default("calm")).Field("title", Char().Compute(ComputeTitle).Depends({"name"}).Stored().Readonly(false));
	App.Extend("shifting.thing").Method(ComputeTitle, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("title", "worked out");
		}
	});
	App.Extend("shifting.thing").Method(GiveTitles, [](TCall<void()>& Self)
	{ Base::Write(Base::Search(Self.Env()["shifting.thing"], FDomain()), Self.Env().Vals({{"title", "given"}})); });
	App.Migrate("1.1", [](FEnv Env)
	{ Base::Write(Base::Search(Env["shifting.thing"], FDomain()), Env.Vals({{"mood", "shifted"}})); });
	App.Data("views/titles.xml", R"(<odoo><function model="shifting.thing" name="give_titles"/></odoo>)");
	App.Data("views/notes.xml", R"(<odoo>
<record id="thing_form" model="ir.ui.view"><field name="name">shifting.thing.form</field><field name="model">shifting.thing</field>
	<field name="arch" type="xml"><form><field name="name"/><field name="note"/></form></field></record>
<menuitem id="menu_notes" name="Notes" parent="menu_root" action="thing_action"/>
</odoo>)");
#	endif
#	if FIXTURE_STEP == 3
	App.Data("views/broken.xml", R"(<odoo><menuitem id="menu_broken" name="Broken" parent="menu_nowhere"/></odoo>)");
#	endif
#	if FIXTURE_STEP == 4
	App.Extend("shifting.thing").Method(PauseUpgrade, [](TCall<void()>&)
	{
		std::cerr << "shifting: the upgrade waits here\n"
				  << std::flush;
		std::this_thread::sleep_for(std::chrono::hours(1));
	});
	App.Data("views/pause.xml", R"(<odoo><function model="shifting.thing" name="pause_upgrade"/></odoo>)");
#	endif
#	if FIXTURE_STEP == 7
	App.Extend("ir.config_parameter").Field("shift_note", Char());
#	endif
#	if FIXTURE_STEP == 8
	App.Extend("shifting.thing").Method(PauseUpgrade, [](TCall<void()>& Self)
	{ TakeTime(Self.Env()); });
	App.Data("views/pause.xml", R"(<odoo><function model="shifting.thing" name="pause_upgrade"/></odoo>)");
	App.OnInstall([](FEnv Env)
	{ Env.Commit(); });
	App.OnInstall([](FEnv Env)
	{ TakeTime(Env); });
	App.OnUninstall([](FEnv Env)
	{ TakeTime(Env); });
#	endif
}
#endif

void StrataAppFiles(Strata::FApp& /*unused*/) noexcept(false)
{
}
