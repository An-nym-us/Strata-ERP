// What a view says of how its screen behaves (src/views/AttributeChecks.cpp): the first order and the first groups of a list, the
// total under a column and its width, whether a card opens and a record is copied, the steps of a timeline, and how a link is
// searched. What is right is kept, and what is wrong is refused when the view is saved, by the name of the attribute.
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
			const std::string Tag = Arch.substr(1, Arch.find_first_of(" />") - 1);
			const std::string Type = Tag == "tree" ? "list" : Tag;
			Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "said"}, {"model", "t.said"}, {"type", Type}, {"priority", 99}, {"arch_db", Env.Hold(Arch)}}));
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

	private:
		Host::FEnvPtr Handle;
		FEnv Env;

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
			FVals Vals = Env.Vals({{"name", Of != 0 ? "changes" : "list"}, {"model", "t.said"}, {"type", "list"}, {"layer", bLayer}, {"arch_db", Env.Hold(Arch)}});
			if (Of != 0)
			{
				Vals.Set("inherit_id", FValue::Ref(Of));
			}
			Made = Base::Create(Env["ir.ui.view"], Vals).Id();
			Env.Commit();
		});
		return Made;
	}
	// The list as the administrator changes it on the screen itself, who may not see `secret`.
	Core::FScreenXml Tried(st_id List, const std::string& Changes)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(2);
		return Core::ScreenXmlFor(FEnv(Handle.get())["t.said"], {.ViewId = List, .Type = "list"}, {.bOwn = true, .Text = &Changes});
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

	void MountingViewAttributesTestsEach()
	{
		ListTests();
		ScreenTests();
		WhoAnswersTests();
	}
} // namespace

extern const FArea MountingViewAttributesTests;
constinit const FArea MountingViewAttributesTests("view attributes", {&AppTsaid, &AppTsaidadds}, MountingViewAttributesTestsEach);
