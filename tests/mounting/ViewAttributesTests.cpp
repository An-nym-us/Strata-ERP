// What a view says of how its screen behaves (src/views/AttributeChecks.cpp): the first order and the first groups of a list, the
// total under a column and its width, whether a card opens and a record is copied, the steps of a timeline, how a link is
// searched, a day chosen and a picture sized, which fields a look can draw, the ribbon of a form and the labels of a card. What is
// right is kept, and what is wrong is refused when the view is saved, by the name of the attribute.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "views/OwnChanges.h"
#include "views/ViewMarks.h"
#include "worlds/LoginWorld.h"

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

static constexpr TMethod<void()> CountTwice{"_t_count_twice"};

STRATA_STATIC_APP(AppTsaid, "tsaid", "1.0", "base")
{
	App.Model("t.said_line").Field("said_id", Many2one("t.said")).Field("size", Integer()).Field("twice", Integer().Compute(CountTwice)).Method(CountTwice, [](TCall<void()>&) {});
	App.Model("t.said")
		.Field("name", Char())
		.Field("size", Integer())
		.Field("weight", Float())
		.Field("twice", Integer().Compute(CountTwice))
		.Field("day", Date())
		.Field("moment", Datetime())
		.Field("story", Text())
		.Field("flag", Boolean())
		.Field("kind", Selection({{"one", "One"}, {"two", "Two"}}))
		.Field("owner_id", Many2one("res.partner"))
		.Field("tag_ids", Many2many("res.partner"))
		.Field("near_ids", Many2many("res.partner").Compute(CountTwice))
		.Field("line_ids", One2many("t.said_line", "said_id"))
		.Field("secret", Char().Groups("base.group_public"))
		.Method(CountTwice, [](TCall<void()>&) {});
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nsaid,Said,model_t_said,base.group_user,1,1,1,1\n");
}
// Adds a field a view can say something of, and goes again: what the view says is then wrong, and was kept before it was.
STRATA_STATIC_APP(AppTsaidadds, "tsaidadds", "1.0", "tsaid")
{
	App.Extend("t.said").Field("extra", Char());
}

namespace
{
	// The type a view is kept under, by its outermost element.
	std::string TypeOf(const std::string& Arch)
	{
		const std::string Tag = Arch.substr(1, Arch.find_first_of(" />") - 1);
		return Tag == "tree" ? "list" : Tag;
	}

	// Saves views of t.said, each in a step of its own that is taken back.
	class FSaying
	{
	public:
		FSaying() noexcept(false)
			: Handle(Host::NewEnv()), Env(Handle.get())
		{
		}
		FSaying(const FSaying&) = delete;
		FSaying& operator=(const FSaying&) = delete;
		FSaying(FSaying&&) = delete;
		FSaying& operator=(FSaying&&) = delete;
		~FSaying() = default;

		void Save(const std::string& Arch) const
		{
			Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "said"}, {"model", "t.said"}, {"type", Env.Hold(TypeOf(Arch))}, {"priority", 99}, {"arch_db", Env.Hold(Arch)}}));
		}
		// Every one of these is taken.
		void Takes(std::initializer_list<const char*> Archs) const
		{
			for (const char* Arch : Archs)
			{
				CHECK_EQ(Refusal(Arch), std::string());
			}
		}
		// Every one of these is refused, with a sentence that ends so.
		void Refuses(std::initializer_list<std::pair<const char*, const char*>> Wrong) const
		{
			for (const auto& [Arch, Why] : Wrong)
			{
				CHECK_EQ(Refusal(Arch), "view 'said': " + std::string(Why));
			}
		}
		// The options of a field are taken, every one of these.
		void TakesOptions(const std::string& Field, const FStrings& Options) const
		{
			for (const std::string& One : Options)
			{
				CHECK_EQ(Refusal(WithOptions(Field, One)), std::string());
			}
		}
		// An option of a field is refused with every one of these values, with a sentence that ends so.
		void RefusesOption(const std::string& Field, const std::string& Name, const FStrings& Values, const std::string& Why) const
		{
			for (const std::string& Value : Values)
			{
				CHECK_EQ(Refusal(WithOptions(Field, "'" + Name + "': " + Value)), "view 'said': '" + Name + "' in the options of '" + Field + "' " + Why);
			}
		}

	private:
		Host::FEnvPtr Handle;
		FEnv Env;

		static std::string WithOptions(const std::string& Field, const std::string& Options)
		{
			return "<form><field name=\"" + Field + "\" options=\"{" + Options + "}\"/></form>";
		}
		// Why a view is not taken; nothing where it is.
		std::string Refusal(const std::string& Arch) const
		{
			try
			{
				Env.Atomic([&]
				{ Save(Arch); });
			}
			catch (const FError& Problem)
			{
				return Problem.what();
			}
			return {};
		}
	};

	void ListTests()
	{
		Run("view attributes: the first order of a list names stored fields, each up or down", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.Takes({R"(<list default_order="name"><field name="name"/></list>)", R"(<tree default_order="day desc, name ASC,id"><field name="name"/></tree>)", R"(<list default_order=""><field name="name"/></list>)"});
			Views.Refuses({
				{R"(<list default_order="name, never_named_order_7c1f desc"><field name="name"/></list>)", "default_order=\"name, never_named_order_7c1f desc\" names no field of 't.said'"},
				{R"(<list default_order="name down"><field name="name"/></list>)", "default_order=\"name down\": the order of model 't.said' is written like \"name desc, id\"; 'name down' is not understood"},
				{R"(<list default_order="twice"><field name="name"/></list>)", "default_order=\"twice\": records cannot be ordered by 't.said.twice': it is not stored with the record"},
			});
		});

		Run("view attributes: a list is grouped at first by what the database groups by, a date by a part of it", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.Takes({R"(<list default_group_by="owner_id, day:quarter,moment:hour"><field name="name"/></list>)", R"(<list default_group_by="tag_ids"><field name="name"/></list>)", R"(<list default_group_by="day"><field name="name"/></list>)"});
			Views.Refuses({
				{R"(<list default_group_by="owner_id,gone"><field name="name"/></list>)", "default_group_by=\"owner_id,gone\" names no field of 't.said'"},
				{R"(<list default_group_by="twice"><field name="name"/></list>)", "default_group_by=\"twice\": records cannot be grouped by 'twice': it is not stored"},
				{R"(<list default_group_by="near_ids"><field name="name"/></list>)", "default_group_by=\"near_ids\": records cannot be grouped by 'near_ids': it is not stored"},
			});
			for (const std::string Wrong : {"day:hour", "day:", "name:month", "moment:decade"})
			{
				Views.Refuses({{("<list default_group_by=\"" + Wrong + "\"><field name=\"name\"/></list>").c_str(), ("default_group_by=\"" + Wrong + "\": a date is grouped by day, week, month, quarter or year, a moment by hour as well").c_str()}});
			}
		});

		Run("view attributes: a column has one total, of a stored number; the lines of a form of any number", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.Takes({R"(<list><field name="size" sum="Total"/><field name="weight" avg="On average"/></list>)", R"(<list><field name="name" sum=""/></list>)", R"(<form><field name="line_ids"><list><field name="size" avg="Mean"/><field name="twice" sum="All"/></list></field></form>)"});
			Views.Refuses({
				{R"(<list><field name="size" sum="All" avg="Mean"/></list>)", "sum=\"All\" and avg=\"Mean\" stand on one column, which has room for one total"},
				{R"(<list><field name="name" sum="All"/></list>)", "sum=\"All\": 'name' is no number"},
				{R"(<list><field name="day" avg="Mean"/></list>)", "avg=\"Mean\": 'day' is no number"},
				{R"(<list><field name="twice" sum="All"/></list>)", "sum=\"All\": 'twice' is not stored, and only a stored number can be added up"},
				{R"(<form><field name="line_ids"><list><field name="said_id" sum="All"/></list></field></form>)", "sum=\"All\": 'said_id' is no number"},
			});
		});

		Run("view attributes: the width of a column is a whole number of pixels", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.Takes({R"(<list><field name="name" width="1"/><field name="size" width="120px"/><field name="day" width=""/></list>)"});
			for (const std::string Wrong : {"0", "-5", "20%", "1.5", "px", "wide"})
			{
				Views.Refuses({{("<list><field name=\"name\" width=\"" + Wrong + "\"/></list>").c_str(), ("width=\"" + Wrong + "\" is no width: write a whole number of pixels, like 120 or 120px").c_str()}});
			}
		});

		Run("view attributes: the least and the greatest width of a column are whole pixels from 40 to 800", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			for (const std::string Limit : {"min_width", "max_width"})
			{
				for (const std::string Right : {"40", "800", "120px", ""})
				{
					Views.Takes({("<list><field name=\"name\" " + Limit + "=\"" + Right + "\"/></list>").c_str()});
				}
				for (const std::string Wrong : {"39", "801", "0", "-50", "20%", "120.5", "px", "wide", "120 px"})
				{
					const std::string Said = Limit + "=\"" + Wrong + "\"";
					const std::string Why = Said + " is no width to keep a column to: write whole pixels from 40 to 800, like 120 or 120px";
					Views.Refuses({{("<list><field name=\"name\" " + Said + "/></list>").c_str(), Why.c_str()}});
					Views.Refuses({{("<form><field name=\"line_ids\"><list><field name=\"size\" " + Said + "/></list></field></form>").c_str(), Why.c_str()}});
				}
			}
			Views.Takes({R"(<form><field name="name" min_width="1"/></form>)"}); // no column: nothing reads it there
		});

		Run("view attributes: the least width of a column is not over its greatest, and its own is between the two", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.Takes({R"(<list><field name="name" min_width="120" max_width="120px"/></list>)", R"(<list><field name="name" min_width="100" width="100" max_width="200"/><field name="size" width="200" min_width="100" max_width="200"/></list>)", R"(<list><field name="name" width="20" max_width="60"/><field name="size" width="900" min_width="60"/></list>)"});
			Views.Refuses({
				{R"(<list><field name="name" min_width="121" max_width="120"/></list>)", "min_width=\"121\" is more than max_width=\"120\""},
				{R"(<list><field name="name" min_width="100px" width="99"/></list>)", "min_width=\"100px\" is more than width=\"99\""},
				{R"(<list><field name="name" width="201" max_width="200"/></list>)", "width=\"201\" is more than max_width=\"200\""},
				{R"(<form><field name="line_ids"><list><field name="size" min_width="90" max_width="80"/></list></field></form>)", "min_width=\"90\" is more than max_width=\"80\""},
			});
		});
	}

	void ScreenTests()
	{
		Run("view attributes: copying a record and opening a card are said yes or no to", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.Takes({R"(<form duplicate="0"><field name="name"/></form>)", R"(<list duplicate="False"><field name="name"/></list>)", R"(<kanban can_open="1"><card><field name="name"/></card></kanban>)"});
			Views.Refuses({
				{R"(<form duplicate="no"><field name="name"/></form>)", "duplicate=\"no\" is neither yes nor no: write 1 or 0"},
				{R"(<list duplicate="2"><field name="name"/></list>)", "duplicate=\"2\" is neither yes nor no: write 1 or 0"},
				{R"(<form><field name="line_ids"><list duplicate="no"><field name="size"/></list></field></form>)", "duplicate=\"no\" is neither yes nor no: write 1 or 0"},
				{R"(<kanban can_open="never"><card><field name="name"/></card></kanban>)", "can_open=\"never\" is neither yes nor no: write 1 or 0"},
			});
		});

		Run("view attributes: a timeline is dragged by the steps there are for each scale", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			const std::string Steps = "'day' has the steps hour, hour:half and hour:quarter, 'week' and 'month' have day and day:half";
			Views.Takes({R"(<gantt date_start="moment" date_stop="moment" precision="{'day': 'hour:quarter', 'week': 'day:half', 'month': 'day'}"/>)", R"(<gantt date_start="moment" date_stop="moment" precision="{'day': 'hour:full', 'week': 'day:full'}"/>)", R"(<gantt date_start="moment" date_stop="moment" precision=""/>)"});
			for (const std::string Wrong : {"{'day': 'day'}", "{'week': 'hour'}", "{'month': 'week'}", "{'year': 'day'}", "{'day': 1}"})
			{
				Views.Refuses({{("<gantt date_start=\"moment\" date_stop=\"moment\" precision=\"" + Wrong + "\"/>").c_str(), ("precision=\"" + Wrong + "\": " + Steps).c_str()}});
			}
			Views.Refuses({{R"(<gantt date_start="moment" date_stop="moment" precision="['day']"/>)", "precision=\"['day']\" is not written as names and their values, like {'no_open': True}"}});
		});

		Run("view attributes: the options of a link are switches and a number of letters", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.Takes({R"(<form><field name="owner_id" options="{'no_create': True, 'no_quick_create': False, 'no_create_edit': 1, 'no_open': 0, 'search_threshold': 0}"/></form>)", R"(<form><field name="name" options="{'its_widgets_own': 'word'}"/></form>)", R"(<form><field name="name" options=""/></form>)"});
			Views.Refuses({
				{R"(<form><field name="owner_id" options="{'no_open': 'yes'}"/></form>)", "'no_open' in the options of 'owner_id' is True or False"},
				{R"(<form><field name="owner_id" options="{'no_create': 2}"/></form>)", "'no_create' in the options of 'owner_id' is True or False"},
				{R"(<form><field name="owner_id" options="{'no_create': -1}"/></form>)", "'no_create' in the options of 'owner_id' is True or False"},
				{R"(<form><field name="owner_id" options="{'search_threshold': -1}"/></form>)", "'search_threshold' in the options of 'owner_id' is a whole number of letters"},
				{R"(<form><field name="owner_id" options="{'search_threshold': '3'}"/></form>)", "'search_threshold' in the options of 'owner_id' is a whole number of letters"},
				{R"(<form><field name="owner_id" options="no_open"/></form>)", "options=\"no_open\": 'no_open' is not known. It can hold True, False, None, numbers, quoted texts, ref('id'), lists, and Command.create, update, delete, unlink, link, clear or set"},
				{R"(<form><field name="owner_id" options="['no_open']"/></form>)", "options=\"['no_open']\" is not written as names and their values, like {'no_open': True}"},
			});
			CHECK_ERROR("options", Views.Save(R"(<form><field name="owner_id" options="{'no_open': "/></form>)"));
			// Who may not see the field it names would get its name: refused until the server leaves it out for them.
			Views.Refuses({{R"(<form><field name="name" options="{'placeholder_field': 'size'}"/></form>)", "'placeholder_field' in the options of 'name' cannot be used yet: write placeholder=\"...\""}});
		});
	}

	// Keeps a view of t.said, or changes to the one `Of`, and gives its id.
	st_id Keep(const std::string& Arch, st_id Of = 0, bool bLayer = false)
	{
		st_id Made = 0;
		AsSystem([&](FEnv& Env)
		{
			FVals Vals = Env.Vals({{"name", Of != 0 ? "changes" : "screen"}, {"model", "t.said"}, {"layer", bLayer}, {"arch_db", Env.Hold(Arch)}});
			if (Of != 0)
			{
				Vals.Set("inherit_id", FValue::Ref(Of));
			}
			else
			{
				Vals.Set("type", Env.Hold(TypeOf(Arch)));
			}
			Made = Base::Create(Env["ir.ui.view"], Vals).Id();
			Env.Commit();
		});
		return Made;
	}
	// The screen as the administrator changes it on the screen itself, who may not see `secret`.
	Core::FScreenXml Tried(st_id Screen, const std::string& Changes, const char* Type = "list")
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(2);
		return Core::ScreenXmlFor(FEnv(Handle.get())["t.said"], {.ViewId = Screen, .Type = Type}, {.bOwn = true, .Text = &Changes});
	}
	std::string FaultOf(const Core::FScreenXml& Screen)
	{
		return Screen.Faults.empty() ? std::string() : std::to_string(Screen.Faults.front().Line) + ": " + Screen.Faults.front().Why;
	}
	std::string SetTo(const std::string& Attribute, const std::string& Value)
	{
		return "<list position=\"attributes\">\n<attribute name=\"" + Attribute + "\">" + Value + "</attribute></list>";
	}

	void WhoAnswersTests()
	{
		Run("view attributes: who changes something else of a list is not told the kept field an app orders and groups it by", []
		{
			Begin({"tsaid"});
			const st_id List = Keep(R"(<list default_order="secret desc" default_group_by="secret"><field name="name"/></list>)");
			const Core::FScreenXml Other = Tried(List, SetTo("create", "0"));
			CHECK_EQ(FaultOf(Other), "");
			CHECK(Has(Other.Whole, "create=\"0\"") && !Has(Other.Whole, "secret") && !Has(Other.Arch, "secret"));
			CHECK(!Has(Other.Whole, Core::AttributesBy) && !Has(Other.Arch, Core::AttributesBy));
			for (const std::string Attribute : {"default_order", "default_group_by"})
			{ // one they write themselves is refused as one nobody has is
				CHECK_EQ(FaultOf(Tried(List, SetTo(Attribute, "secret"))), "2: " + Attribute + "=\"secret\" names no field of 't.said'");
				CHECK_EQ(FaultOf(Tried(List, SetTo(Attribute, "never_named_9b2e"))), "2: " + Attribute + "=\"never_named_9b2e\" names no field of 't.said'");
				CHECK_EQ(FaultOf(Tried(List, SetTo(Attribute, "name"))), "");
			}
		});

		Run("view attributes: a view answers for what it wrote itself, also when it changes what another did", []
		{
			Begin({"tsaid"});
			const st_id List = Keep(R"(<list><field name="name"/><field name="size"/></list>)");
			CHECK_ERROR("width=\"20%\" is no width", Keep(R"(<field name="size" position="attributes"><attribute name="width">20%</attribute></field>)", List));
			CHECK_ERROR("default_order=\"gone\" names no field", Keep(SetTo("default_order", "gone"), List, true));
			CHECK_EQ(FaultOf(Tried(List, R"(<field name="size" position="attributes"><attribute name="width">wide</attribute></field>)")), "1: width=\"wide\" is no width: write a whole number of pixels, like 120 or 120px");
			CHECK(Keep(SetTo("default_order", "size desc"), List, true) != 0);
		});

		Run("view attributes: whoever writes one of a column's widths answers for how it stands beside the others", []
		{
			Begin({"tsaid"});
			const auto Setting = [](const std::string& Attribute, const std::string& Value)
			{ return "<field name=\"size\" position=\"attributes\"><attribute name=\"" + Attribute + "\">" + Value + "</attribute></field>"; };
			const st_id List = Keep(R"(<list><field name="name"/><field name="size" width="100" min_width="80" max_width="200"/></list>)");
			CHECK_EQ(FaultOf(Tried(List, Setting("min_width", "101"))), "1: min_width=\"101\" is more than width=\"100\"");
			CHECK_EQ(FaultOf(Tried(List, Setting("max_width", "79"))), "1: min_width=\"80\" is more than max_width=\"79\"");
			CHECK_EQ(FaultOf(Tried(List, Setting("width", "201"))), "1: width=\"201\" is more than max_width=\"200\"");
			CHECK_EQ(FaultOf(Tried(List, Setting("width", "200"))), "");
			// Kept from before there was a check: who changes something else of the column does not answer for it, nor is a width
			// that is none compared with one that is.
			PutRaw("ir_ui_view", List, "arch_db", R"(<list><field name="name"/><field name="size" min_width="wide" max_width="20"/></list>)");
			CHECK_EQ(FaultOf(Tried(List, Setting("string", "Size"))), "");
			CHECK_EQ(FaultOf(Tried(List, Setting("width", "10"))), "");
			CHECK_EQ(FaultOf(Tried(List, Setting("width", "21"))), "1: width=\"21\" is more than max_width=\"20\"");
		});

		Run("view attributes: a screen kept before what it says was wrong is shown and changed as before", []
		{
			Begin({"tsaid"});
			CHECK(Install({"tsaidadds"}));
			const st_id List = Keep(R"(<list default_order="extra"><field name="name"/></list>)");
			Keep(R"(<field name="name" position="after"><field name="size"/></field><list position="attributes"><attribute name="default_group_by">extra</attribute></list>)", List, true);
			Keep(R"(<field name="name" position="after"><field name="extra"/></field>)", List, true);
			std::string Why;
			CHECK(Host::Uninstall("tsaidadds", Why));
			const Core::FScreenXml Now = Tried(List, SetTo("create", "0"));
			CHECK_EQ(FaultOf(Now), "");
			CHECK(Has(Now.Arch, "name=\"size\"") && !Has(Now.Arch, "name=\"extra\"")); // the layer that names what is gone is left out alone
			CHECK(Keep(R"(<field name="name" position="after"><field name="day"/></field>)", List) != 0);
		});

		Run("view attributes: what was changed on the screen itself stays on it when what it says turns out wrong", []
		{
			Begin({"tsaid"});
			CHECK(Install({"tsaidadds"}));
			const st_id List = Keep(R"(<list><field name="name"/></list>)");
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "own"}, {"key", Core::OwnChangesKey}, {"layer", true}, {"mode", "extension"}, {"model", "t.said"}, {"type", "list"}, {"inherit_id", FValue::Ref(List)}, {"arch_db", R"(<list position="attributes"><attribute name="default_order">extra</attribute><attribute name="create">0</attribute></list>)"}}));
				Env.Commit();
			});
			std::string Why;
			CHECK(Host::Uninstall("tsaidadds", Why));
			const Host::FEnvPtr Handle = Host::NewEnvAs(2);
			const Core::FScreenXml Now = Core::ScreenXmlFor(FEnv(Handle.get())["t.said"], {.ViewId = List, .Type = "list"});
			CHECK_EQ(FaultOf(Now), "");
			CHECK(Has(Now.Arch, "create=\"0\""));
		});
	}

	void OptionTests()
	{
		Run("view attributes: the switches of a look are True or False, and a day shows its date or its time", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			for (const std::string Name : {"horizontal", "editable", "warn_future", "show_time", "show_date", "show_seconds", "numeric", "always_range"})
			{
				Views.TakesOptions("moment", {"'" + Name + "': True", "'" + Name + "': False", "'" + Name + "': true", "'" + Name + "': false", "'" + Name + "': 1", "'" + Name + "': 0"});
				Views.RefusesOption("moment", Name, {"'yes'", "'true'", "2", "-1", "None", "[True]"}, "is True or False");
			}
			Views.TakesOptions("moment", {"'show_date': True, 'show_time': False", "'show_date': 0, 'show_time': 1", "'show_date': False, 'show_time': False, 'show_time': True"});
			for (const char* Both : {"{'show_date': False, 'show_time': 0}", "{'show_date': false, 'show_time': false}", "{'show_time': False, 'show_seconds': True, 'show_date': False}"})
			{
				Views.Refuses({{("<list><field name=\"moment\" options=\"" + std::string(Both) + "\"/></list>").c_str(), "'show_date' and 'show_time' in the options of 'moment' are both off, and nothing would be shown"}});
			}
		});

		Run("view attributes: true and false in small letters are kept in options as written, and stay unknown in a domain, a context and the steps of a timeline", []
		{
			Begin({"tsaid"});
			const std::string Drawn = R"(<field name="kind" widget="radio" options="{'horizontal': true, 'editable': false, 'numeric': True}"/>)";
			CHECK(Has(Tried(Keep("<form>" + Drawn + "</form>"), "", "form").Arch, Drawn));
			const std::string Unknown = ". It can hold True, False, None, numbers, quoted texts, ref('id'), lists, and Command.create, update, delete, unlink, link, clear or set";
			const FSaying Views;
			for (const std::string Word : {"truely", "null", "TRUE"})
			{
				const std::string Options = "options=\"{'horizontal': " + Word + "}\"";
				Views.Refuses({{("<form><field name=\"kind\" " + Options + "/></form>").c_str(), (Options + ": '" + Word + "' is not known" + Unknown).c_str()}});
			}
			Views.Refuses({{R"(<gantt date_start="moment" date_stop="moment" precision="{'day': true}"/>)", ("precision=\"{'day': true}\": 'true' is not known" + Unknown).c_str()}});
			// What is no plain value is kept as text and not given as JSON: small letters are none there, big ones are.
			const std::string Asking = R"(<search><filter name="small" domain="[('flag', '=', true)]" context="{'active_test': false}"/><filter name="big" domain="[('flag', '=', True)]" context="{'active_test': False}"/></search>)";
			const std::string Shown = Tried(Keep(Asking), "", "search").Arch;
			CHECK(Has(Shown, R"(<filter name="small" domain="[('flag', '=', true)]" context="{'active_test': false}"/>)"));
			CHECK(Has(Shown, R"(domain-json="[[&quot;flag&quot;,&quot;=&quot;,true]]")") && Has(Shown, R"(context-json="{&quot;active_test&quot;:false}")"));
		});

		Run("view attributes: the days that can be chosen are today or real days, the first not after the last", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.TakesOptions("day", {"'min_date': 'today'", "'max_date': 'today', 'min_date': '2026-12-31'", "'min_date': '2026-03-01', 'max_date': '2026-03-01'", "'min_date': '2024-02-29', 'max_date': '2026-12-31'"});
			for (const char* Name : {"min_date", "max_date"})
			{
				Views.RefusesOption("day", Name, {"'2026-02-30'", "'31-12-2026'", "'tomorrow'", "''", "20261231", "today()", "None"}, "is 'today' or a day like 2026-12-31");
			}
			Views.RefusesOption("day", "min_date", {"'2026-03-02', 'max_date': '2026-03-01'"}, "is after 'max_date'");
		});

		Run("view attributes: a day is chosen by days, months or years, the finest not coarser than the coarsest", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.TakesOptions("day", {"'min_precision': 'years'", "'max_precision': 'days'", "'min_precision': 'months', 'max_precision': 'months'", "'min_precision': 'days', 'max_precision': 'years'", "'max_precision': 'decades'", "'min_precision': 'years', 'max_precision': 'decades'"});
			Views.RefusesOption("day", "min_precision", {"'day'", "'decades'", "''", "1", "days()"}, "is 'days', 'months' or 'years'");
			Views.RefusesOption("day", "max_precision", {"'day'", "'decade'", "''", "1", "decades()"}, "is 'days', 'months', 'years' or 'decades'");
			Views.RefusesOption("day", "min_precision", {"'months', 'max_precision': 'days'", "'years', 'max_precision': 'months'"}, "is coarser than 'max_precision'");
		});

		Run("view attributes: minutes, the highest number and the size of a picture keep to their limits", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.TakesOptions("moment", {"'rounding': 0", "'rounding': 1", "'rounding': 45", "'rounding': 60"});
			Views.RefusesOption("moment", "rounding", {"61", "72", "-1", "7", "25", "7.5", "'5'", "True"}, "is 0 or a number of minutes up to 60 that fills a day evenly, like 5, 15 or 30");
			Views.TakesOptions("size", {"'max_value': 1", "'max_value': 0.5"});
			Views.RefusesOption("size", "max_value", {"0", "-1", "-0.5", "True", "None", "'weight'"}, "is a number above 0; it cannot name a field yet");
			Views.TakesOptions("name", {"'size': [0, 90]", "'size': [90, 0]", "'size': (4000, 4000)"});
			Views.RefusesOption("name", "size", {"[90]", "[90, 90, 90]", "[]", "[0, 0]", "[-1, 90]", "[90, -1]", "[4001, 90]", "[90, 4001]", "['90', 90]", "[1.5, 90]", "{90: 90}", "90"}, "is a width and a height, like [0, 90]: whole numbers up to 4000, not both 0");
		});

		Run("view attributes: an option that names the other day would tell its name to who may not see it, and waits", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			for (const char* Name : {"start_date_field", "end_date_field"})
			{
				Views.RefusesOption("day", Name, {"'moment'", "''"}, "cannot be used yet: show the other day in a <field> of its own");
			}
		});
	}

	void LookTests()
	{
		Run("view attributes: a look draws the kinds of field it is made for, and no other", []
		{
			struct FLook
			{
				const char* Widget;
				FStrings Drawn;
				FStrings Refused;
			};
			Begin({"tsaid"});
			const FSaying Views;
			const std::vector<FLook> Looks{
				{.Widget = "url", .Drawn = {"name"}, .Refused = {"story", "size"}},
				{.Widget = "email", .Drawn = {"name"}, .Refused = {"story", "owner_id"}},
				{.Widget = "phone", .Drawn = {"name"}, .Refused = {"story", "size"}},
				{.Widget = "CopyClipboardChar", .Drawn = {"name", "story"}, .Refused = {"size"}},
				{.Widget = "CopyClipboardText", .Drawn = {"name", "story"}, .Refused = {"flag"}},
				{.Widget = "boolean_toggle", .Drawn = {"flag"}, .Refused = {"size", "kind"}},
				{.Widget = "percentage", .Drawn = {"size", "weight"}, .Refused = {"name"}},
				{.Widget = "progressbar", .Drawn = {"size", "weight"}, .Refused = {"day"}},
				{.Widget = "selection_badge", .Drawn = {"kind", "owner_id"}, .Refused = {"tag_ids", "name"}},
				{.Widget = "many2many_checkboxes", .Drawn = {"tag_ids"}, .Refused = {"line_ids", "owner_id"}},
				{.Widget = "daterange", .Drawn = {"day", "moment"}, .Refused = {"name"}},
				{.Widget = "badge", .Drawn = {"name", "kind", "size"}, .Refused = {}},
			};
			for (const FLook& Look : Looks)
			{
				const auto Drawing = [&Look](const std::string& Field)
				{ return "<form><field name=\"" + Field + "\" widget=\"" + Look.Widget + "\"/></form>"; };
				for (const std::string& Field : Look.Drawn)
				{
					Views.Takes({Drawing(Field).c_str()});
				}
				for (const std::string& Field : Look.Refused)
				{
					Views.Refuses({{Drawing(Field).c_str(), ("widget=\"" + std::string(Look.Widget) + "\" cannot draw the field '" + Field + "': it is of another kind").c_str()}});
				}
			}
		});

		Run("view attributes: a label on a card names a field that is on the board", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			Views.Takes({R"(<kanban><card><label for="name"/><field name="name"/><label string="A heading"/></card></kanban>)", R"(<form><field name="line_ids"><kanban><card><label for="size"/><field name="size"/></card></kanban></field></form>)"});
			Views.Refuses({
				{R"(<kanban><card><label for="size"/><field name="name"/></card></kanban>)", "<label for=\"size\"> names a field of 't.said' that is not in the view"},
				{R"(<kanban><card><div><label for="gone"/></div><field name="name"/></card></kanban>)", "<label for=\"gone\"> names no field of 't.said'"},
				{R"(<form><field name="line_ids"><kanban><card><label for="said_id"/><field name="size"/></card></kanban></field></form>)", "<label for=\"said_id\"> names a field of 't.said_line' that is not in the view"},
			});
			// Who may not see the field is not sent its label either.
			const st_id Board = Keep(R"(<kanban><card><label for="secret"/><field name="secret"/><label for="name"/><field name="name"/></card></kanban>)");
			CHECK_EQ(Tried(Board, "", "kanban").Arch, R"(<kanban><card><label for="name"/><field name="name"/></card></kanban>)");
		});
	}

	void RibbonTests()
	{
		Run("view attributes: a ribbon stands on a form, says something and has one of four colours", []
		{
			Begin({"tsaid"});
			const FSaying Views;
			for (const std::string Colour : {"text-bg-danger", "text-bg-warning", "text-bg-success", "text-bg-info", "bg-danger", "bg-warning", "bg-success", "bg-info", ""})
			{
				Views.Takes({("<form><sheet><widget name=\"web_ribbon\" title=\"Closed\" bg_color=\"" + Colour + "\"/><field name=\"name\"/></sheet></form>").c_str()});
			}
			Views.Takes({R"(<form><widget name="web_ribbon" title="Closed"/></form>)", R"(<list><widget name="another"/><field name="name"/></list>)", R"(<form><field name="line_ids"><form><widget name="web_ribbon" title="Closed"/><field name="size"/></form></field></form>)"});
			for (const std::string Colour : {"text-bg-primary", "danger", "text-text-bg-info", "red"})
			{
				Views.Refuses({{("<form><widget name=\"web_ribbon\" title=\"Closed\" bg_color=\"" + Colour + "\"/></form>").c_str(), ("bg_color=\"" + Colour + "\" is no colour of a ribbon: write text-bg-danger, text-bg-warning, text-bg-success or text-bg-info, each also without \"text-\"").c_str()}});
			}
			const char* const SaysNothing = "<widget name=\"web_ribbon\"> says nothing: write title=\"...\"";
			const char* const OnForm = "<widget name=\"web_ribbon\"> stands on a form only";
			Views.Refuses({
				{R"(<form><widget name="web_ribbon"/></form>)", SaysNothing},
				{R"(<form><widget name="web_ribbon" title=" " bg_color="bg-info"/></form>)", SaysNothing},
				{R"(<list><widget name="web_ribbon" title="Closed"/><field name="name"/></list>)", OnForm},
				{R"(<kanban><card><widget name="web_ribbon" title="Closed"/><field name="name"/></card></kanban>)", OnForm},
				{R"(<form><field name="line_ids"><list><widget name="web_ribbon" title="Closed"/><field name="size"/></list></field></form>)", OnForm},
			});
		});

		Run("view attributes: a ribbon is answered for by who wrote it, and its words are gathered for translators", []
		{
			Begin({"tsaid"});
			const st_id Form = Keep(R"(<form><widget name="web_ribbon" title="Laid away"/><field name="name"/></form>)");
			CHECK_ERROR("bg_color=\"red\" is no colour of a ribbon", Keep(R"(<widget name="web_ribbon" position="attributes"><attribute name="bg_color">red</attribute></widget>)", Form));
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.model.data"], Env.Vals({{"module", "tsaid"}, {"name", "said_form"}, {"model", "ir.ui.view"}, {"res_id", Form}}));
				Env.Commit();
			});
			int Found = 0;
			for (const Host::FTextInfo& Text : Host::ModelTexts("tsaid"))
			{
				Found += Text.Namespace == "t.said" && Text.Key == "view.Laid away" && Text.Source == "Laid away" ? 1 : 0;
			}
			CHECK_EQ(Found, 1);
			// One kept from before there was a check is shown, and changed beside it, as it was.
			PutRaw("ir_ui_view", Form, "arch_db", R"(<form><widget name="web_ribbon" bg_color="red"/><field name="name"/></form>)");
			const Core::FScreenXml Now = Tried(Form, R"(<field name="name" position="after"><field name="size"/></field>)", "form");
			CHECK_EQ(FaultOf(Now), "");
			CHECK(Has(Now.Arch, "bg_color=\"red\"") && Has(Now.Arch, "name=\"size\""));
			CHECK(Keep(R"(<field name="name" position="after"><field name="day"/></field>)", Form) != 0);
		});
	}

	void MountingViewAttributesTestsEach()
	{
		ListTests();
		ScreenTests();
		OptionTests();
		LookTests();
		RibbonTests();
		WhoAnswersTests();
	}
} // namespace

extern const FArea MountingViewAttributesTests;
constinit const FArea MountingViewAttributesTests("view attributes", {&AppTsaid, &AppTsaidadds}, MountingViewAttributesTestsEach);
