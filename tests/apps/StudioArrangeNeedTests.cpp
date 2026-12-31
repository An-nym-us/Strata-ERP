// Studio: what is said of a field that has to be filled in when a screen is arranged further than hiding it: shown or typed in only
// at times, drawn so that nobody can type in it, where nothing new is made, and in rows that people type in only since then.
#include "StudioWorld.h"
#include "Harness.h"
#include "Strata/Model.h"
#include "worlds/LoginWorld.h"

#include <initializer_list>
#include <string>

using namespace Strata;
using namespace StudioTests;

// Something with lines; both have fields that have to be filled in, on their screens and not.
struct FTErrand : TModel<FTErrand>
{
	STRATA_MODEL_CLASS(FTErrand)
	static constexpr auto _name = "t.errand";
	static constexpr auto _description = "Errand";

	FChar Name = Char("name").Required();
	FChar Kind = Char("kind").Default("usual");
	FChar Reason = Char("reason").Required();
	FChar Place = Char("place").Required(); // taken from the kind as the form opens
	FSelection Stage = Selection("stage", {{"new", "New"}, {"done", "Done"}}).Required();
	FFloat Share = Float("share").Required();
	FOne2many StopIds = One2many("stop_ids", "t.errand.stop", "errand_id");

	STRATA_ONCHANGE("_onchange_kind", OnchangeKind, "kind")
	void OnchangeKind_Implementation()
	{
		Set("place", Get("kind"));
	}
};

struct FTErrandStop : TModel<FTErrandStop>
{
	STRATA_MODEL_CLASS(FTErrandStop)
	static constexpr auto _name = "t.errand.stop";
	static constexpr auto _description = "Stop";

	FMany2one ErrandId = Many2one("errand_id", "t.errand").Required();
	FChar Name = Char("name").Required();
	FChar Town = Char("town").Required(); // on no screen
	FChar Note = Char("note");            // the screen alone asks for it
};

STRATA_STATIC_APP(AppTerrands, "terrands", "1.0", "sale,studio")
{
	App.Register<FTErrand, FTErrandStop>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nerrand,Errand,model_t_errand,base.group_user,1,1,1,1\nstop,Stop,model_t_errand_stop,base.group_user,1,1,1,1\n");
	App.Data("views/errands.xml", R"(<odoo>
	<record id="view_form" model="ir.ui.view">
		<field name="name">t.errand.form</field><field name="model">t.errand</field>
		<field name="arch" type="xml"><form string="Errand"><group name="first"><field name="name"/><field name="kind"/></group><group name="second" invisible="kind == 'odd'"><field name="reason" string="Why"/></group><field name="place"/><field name="stage"/><field name="share"/><group name="table"><field name="stop_ids"><list editable="bottom"><field name="name"/><field name="note" required="1"/></list></field></group></form></field>
	</record>
	<record id="view_list" model="ir.ui.view">
		<field name="name">t.errand.list</field><field name="model">t.errand</field><field name="type">list</field>
		<field name="arch" type="xml"><list><field name="name"/><field name="kind"/><field name="stage"/><field name="share"/></list></field>
	</record>
</odoo>)");
}

namespace
{
	constexpr const char* Usual = R"([["kind", "=", "usual"]])";

	FJsonDoc List(std::initializer_list<FJsonDoc> Changes)
	{
		return FJsonDoc::array_t(Changes);
	}
	FJsonDoc Hidden(const FJsonDoc& What)
	{
		return SetAttribute(What, "invisible", "1");
	}
	FJsonDoc HiddenAtTimes(const std::string& Field)
	{
		return OnlyWhen(FieldAt(Field), "invisible", Usual);
	}
	FJsonDoc OneMore(const std::string& Field)
	{
		return AddTo("field", Field, "after", FieldAt("share"));
	}
	std::string Setting(const std::string& Place, const std::string& Attribute, const std::string& Value)
	{
		return "<xpath expr=\"" + Place + R"(" position="attributes"><attribute name=")" + Attribute + "\">" + Value + "</attribute></xpath>";
	}
	FJsonDoc TheForm()
	{
		return ElementAt("form");
	}
	FJsonDoc TheList()
	{
		return ElementAt("list");
	}

	struct FErrandWorld : FStudioWorld
	{
		st_id Errand = ViewCalled("terrands.view_form"), Errands = ViewCalled("terrands.view_list");

		FErrandWorld()
			: FStudioWorld({"sale", "studio", "terrands"})
		{
		}
		FErrandWorld(const FErrandWorld&) = delete;
		FErrandWorld& operator=(const FErrandWorld&) = delete;
		FErrandWorld(FErrandWorld&&) = delete;
		FErrandWorld& operator=(FErrandWorld&&) = delete;
		~FErrandWorld() = default;

		// What is said of these changes: "sometimes name", "required name!" where it stops publishing, "required name for 1" with the
		// number of roles that can still fill it in.
		[[nodiscard]] std::string Said(const FJsonDoc& Changes, st_id View) const
		{
			std::string Out;
			for (const FJsonDoc& Need : Told("needed_by", Changes, View))
			{
				const size_t Roles = Need.contains("roles") ? Need["roles"].size() : 0;
				Out += (Out.empty() ? "" : "; ") + Need["why"].get<std::string>() + " " + Need["field"].get<std::string>() + (Need["stops"] == true ? "!" : "") + (Roles == 0 ? "" : " for " + std::to_string(Roles));
			}
			return Out;
		}
		[[nodiscard]] std::string OnForm(std::initializer_list<FJsonDoc> Changes) const
		{
			return Said(List(Changes), Errand);
		}
		[[nodiscard]] std::string OnList(std::initializer_list<FJsonDoc> Changes) const
		{
			return Said(List(Changes), Errands);
		}
		// An app changes an attribute of the screen.
		static void AppSets(st_id View, const std::string& Place, const std::string& Attribute, const std::string& Value)
		{
			AsSystem([&](FEnv& Env)
			{
				MakeView(Env, View, Setting(Place, Attribute, Value), std::string(Env["ir.ui.view"].Browse({View}).Get("type").AsStr()).c_str(), 99, "extension", "t.errand");
				Env.Commit();
			});
		}
	};

	void AtTimesTests()
	{
		Run("studio: a field that has to be filled in and is there or typed in only at times is a warning, and stops nothing", []
		{
			const FErrandWorld World;
			const FJsonDoc Name = FieldAt("name");
			CHECK_EQ(World.Told("needed_by", List({HiddenAtTimes("name")}), World.Errand), List({FJsonDoc{{"why", "sometimes"}, {"field", "name"}, {"label", ""}, {"app", "terrands"}, {"stops", false}}}));
			CHECK_EQ(World.OnForm({OnlyWhen(Name, "readonly", Usual)}), std::string("sometimes name"));
			CHECK_EQ(World.OnForm({OnlyWhen(Name, "required", Usual)}), std::string());
			CHECK_EQ(World.OnForm({OnlyWhen(ElementAt("group", "first"), "invisible", Usual)}), std::string("sometimes name"));
			// One that starts with a value, and one the model fills in as the form opens, hidden or not.
			CHECK_EQ(World.OnForm({HiddenAtTimes("kind"), OnlyWhen(FieldAt("place"), "readonly", Usual)}), std::string());
			// Gone altogether is not at times as well.
			CHECK_EQ(World.OnForm({HiddenAtTimes("name"), Hidden(ElementAt("group", "first"))}), std::string("required name!"));
			CHECK_EQ(World.Publish(World.Admin, List({HiddenAtTimes("name")}), 0, "", World.Errand), 1);
		});

		Run("studio: what an app hides at times by itself is not told, and what is added to it is", []
		{
			const FErrandWorld World;
			const FJsonDoc Reason = FieldAt("reason");
			CHECK_EQ(World.OnForm({SetAttribute(Reason, "string", "Because")}), std::string());
			CHECK_EQ(World.Told("needed_by", List({HiddenAtTimes("reason")}), World.Errand)[0]["label"], "Why");
			CHECK_EQ(World.OnForm({MoveTo(FieldAt("name"), "after", Reason)}), std::string("sometimes name"));
			CHECK_EQ(World.OnForm({MoveTo(Reason, "after", FieldAt("name"))}), std::string());
			CHECK_EQ(World.OnForm({SetAttribute(FieldAt("name"), "readonly", "0")}), std::string()); // "never" written out hangs on no record
			// A place where it was only read is none that people lose, nor one that helps them.
			World.AddView(World.Errand, R"(<field name="reason" position="after"><field name="name" readonly="1"/></field>)", "extension", "t.errand");
			CHECK_EQ(World.OnForm({MoveTo(FieldAt("name"), "after", Reason)}), std::string("sometimes name"));
			CHECK_EQ(World.OnForm({HiddenAtTimes("name")}), std::string("sometimes name"));
		});

		Run("studio: a second place counts where it is there at all times", []
		{
			const FErrandWorld World;
			CHECK_EQ(World.OnForm({HiddenAtTimes("name"), OneMore("name")}), std::string());
			const FJsonDoc Second = ElementAt("field", "name", 2); // the third is a column of the lines
			CHECK_EQ(World.OnForm({HiddenAtTimes("name"), OneMore("name"), OnlyWhen(Second, "readonly", Usual)}), std::string("sometimes name"));
			CHECK_EQ(World.OnForm({HiddenAtTimes("name"), OneMore("name"), SetAttribute(Second, "readonly", "1")}), std::string("sometimes name"));
		});

		Run("studio: at times and for some roles are two things to say", []
		{
			const FErrandWorld World;
			const FJsonDoc ForOne = KeepTo(FieldAt("name"), {"base.group_system"});
			CHECK_EQ(World.OnForm({ForOne}), std::string("required name for 1"));
			CHECK_EQ(World.OnForm({HiddenAtTimes("name"), ForOne}), std::string("required name for 1; sometimes name"));
			// Those without the role have the other place, but only at times.
			CHECK_EQ(World.OnForm({ForOne, OneMore("name"), OnlyWhen(ElementAt("field", "name", 2), "invisible", Usual)}), std::string("sometimes name"));
		});

		Run("studio: of lines only what is in their table counts, as nobody adds one who does not have it", []
		{
			const FErrandWorld World;
			const FJsonDoc Stops = FieldAt("stop_ids");
			const FJsonDoc Column = ColumnAt("stop_ids", "name");
			CHECK_EQ(World.OnForm({OnlyWhen(Stops, "invisible", Usual)}), std::string());
			CHECK_EQ(World.OnForm({KeepTo(Stops, {"base.group_system"})}), std::string());
			CHECK_EQ(World.OnForm({OnlyWhen(Column, "readonly", R"([["name", "!=", false]])")}), std::string("sometimes stop_ids/name"));
			CHECK_EQ(World.OnForm({SetAttribute(Column, "optional", "show")}), std::string("sometimes stop_ids/name"));
			CHECK_EQ(World.OnForm({Hidden(Column)}), std::string("required stop_ids/name!"));
			CHECK_EQ(World.OnForm({Hidden(ColumnAt("stop_ids", "note"))}), std::string("asked_for stop_ids/note"));
		});
	}

	void NothingNewTests()
	{
		Run("studio: where nothing new can be made nothing has to be filled in, and once it can again it stops as before", []
		{
			const FErrandWorld World;
			const FJsonDoc Without = Hidden(FieldAt("name"));
			const FJsonDoc Off = SetAttribute(TheForm(), "create", "0");
			CHECK_EQ(World.OnForm({Without}), std::string("required name!"));
			CHECK_EQ(World.OnForm({Without, Off}), std::string());
			CHECK_EQ(World.OnForm({HiddenAtTimes("name"), Off}), std::string());
			CHECK_EQ(World.Publish(World.Admin, List({Without, Off}), 0, "", World.Errand), 1);
			CHECK_EQ(World.OnForm({Without, SetAttribute(TheForm(), "edit", "0")}), std::string("required name!"));
			// An app has it off, and it is turned on.
			World.AppSets(World.Errand, "//form", "create", "0");
			CHECK_EQ(World.OnForm({Without}), std::string());
			CHECK_EQ(World.OnForm({Without, SetAttribute(TheForm(), "create", "")}), std::string("required name!"));
			CHECK_EQ(World.OnForm({SetAttribute(TheForm(), "create", "")}), std::string()); // a form has no rows
		});

		Run("studio: lines that nobody can add miss nothing, and those of an errand that is there already do", []
		{
			const FErrandWorld World;
			const FJsonDoc Without = Hidden(ColumnAt("stop_ids", "name"));
			const FJsonDoc Table = ListAt("stop_ids");
			const std::string Stops = "required stop_ids/name!";
			CHECK_EQ(World.OnForm({Without, SetAttribute(Table, "create", "0")}), std::string());
			CHECK_EQ(World.OnForm({Without, SetAttribute(Table, "edit", "0")}), std::string()); // the client adds none there either
			CHECK_EQ(World.OnForm({Without, SetAttribute(Table, "delete", "0")}), Stops);
			CHECK_EQ(World.OnForm({Without, SetAttribute(FieldAt("stop_ids"), "readonly", "1")}), std::string());
			CHECK_EQ(World.OnForm({Without, SetAttribute(TheForm(), "create", "0")}), Stops);
			CHECK_EQ(World.OnForm({Without, SetAttribute(TheForm(), "edit", "0")}), Stops);
			CHECK_EQ(World.OnForm({Without, SetAttribute(TheForm(), "create", "0"), SetAttribute(TheForm(), "edit", "0")}), std::string());
			CHECK_EQ(World.Publish(World.Admin, List({Without, SetAttribute(Table, "create", "0")}), 0, "", World.Errand), 1);
		});

		Run("studio: lines of an order that nobody can add any more can be published", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, List({SetAttribute(ListAt("line_ids"), "create", "0")}), 0, "", World.OrderForm), 1);
			CHECK_EQ(World.Told("needed_by", List({SetAttribute(ListAt("line_ids"), "create", "0")}), World.OrderForm), FJsonDoc::array());
		});
	}

	void RowsTests()
	{
		Run("studio: rows that people type in from now on tell of what has to be filled in and is no column", []
		{
			const FErrandWorld World;
			const FJsonDoc Typed = SetAttribute(TheList(), "editable", "bottom");
			const FJsonDoc Reason = AddTo("field", "reason", "after", FieldAt("name"));
			const FJsonDoc Place = AddTo("field", "place", "after", FieldAt("name"));
			CHECK_EQ(World.OnList({Hidden(FieldAt("name"))}), std::string());
			CHECK_EQ(World.OnList({Typed}), std::string("not_a_column reason; not_a_column place"));
			CHECK_EQ(World.Told("needed_by", List({Typed, Place}), World.Errands), List({FJsonDoc{{"why", "not_a_column"}, {"field", "reason"}, {"label", ""}, {"app", "terrands"}, {"stops", false}}}));
			CHECK_EQ(World.OnList({Typed, Reason, Place}), std::string());
			// A column that is hidden or only read is none to type in; one the model fills in is kept by the row though it is hidden.
			CHECK_EQ(World.OnList({Typed, Reason, Place, SetAttribute(FieldAt("name"), "readonly", "1"), Hidden(FieldAt("place"))}), std::string("not_a_column name"));
			CHECK_EQ(World.OnList({Typed, SetAttribute(TheList(), "create", "0")}), std::string());
			CHECK_EQ(World.OnList({Typed, SetAttribute(TheList(), "edit", "0")}), std::string("not_a_column reason; not_a_column place"));
			CHECK_EQ(World.Publish(World.Admin, List({Typed}), 0, "", World.Errands), 1);
		});

		Run("studio: rows an app has people type in already are not told of, unless new ones can be made only from now on", []
		{
			const FErrandWorld World;
			World.AppSets(World.Errands, "//list", "editable", "top");
			CHECK_EQ(World.OnList({SetAttribute(TheList(), "editable", "bottom")}), std::string());
			CHECK_EQ(World.OnList({Hidden(FieldAt("name"))}), std::string("required name!"));
			CHECK_EQ(World.OnList({Hidden(FieldAt("name")), SetAttribute(TheList(), "editable", "")}), std::string()); // new ones are made on the form again
			World.AppSets(World.Errands, "//list", "create", "0");
			// What was a column is missed as such, and once.
			CHECK_EQ(World.OnList({Hidden(FieldAt("name")), SetAttribute(TheList(), "create", "")}), std::string("required name!; not_a_column reason; not_a_column place"));
		});

		Run("studio: lines that are typed in from now on tell of what is no column, and not of what they are lines of", []
		{
			const FErrandWorld World;
			CHECK_EQ(World.OnForm({SetAttribute(ListAt("stop_ids"), "editable", "top")}), std::string());
			World.AppSets(World.Errand, "//field[@name='stop_ids']/list", "editable", "");
			CHECK_EQ(World.OnForm({Hidden(ColumnAt("stop_ids", "name"))}), std::string());
			CHECK_EQ(World.OnForm({SetAttribute(ListAt("stop_ids"), "editable", "top")}), std::string("not_a_column stop_ids/town"));
		});
	}

	void DrawnTests()
	{
		Run("studio: a field drawn as steps nobody can click, or as a share, cannot be filled in there", []
		{
			const FErrandWorld World;
			const FJsonDoc Steps = SetAttribute(FieldAt("stage"), "widget", "statusbar");
			CHECK_EQ(World.OnForm({Steps}), std::string("required stage!"));
			CHECK_EQ(World.OnForm({Steps, OneMore("stage")}), std::string());
			CHECK_EQ(World.OnForm({SetAttribute(FieldAt("stage"), "widget", "radio")}), std::string());
			CHECK_EQ(World.OnForm({SetAttribute(FieldAt("share"), "widget", "percentpie")}), std::string("required share!"));
			for (const auto& [Options, Told] : std::initializer_list<std::pair<const char*, const char*>>{{"{'clickable': '1'}", ""}, {"{'clickable': True}", ""}, {"{'clickable': '0'}", "required stage!"}, {"{'clickable': False}", "required stage!"}, {"{'clickable': ''}", "required stage!"}, {"{'other': '1'}", "required stage!"}, {"{'other': '0', 'clickable': '1'}", ""}, {"{'clickable': true}", ""}, {R"({"clickable": true})", ""}, {"{'clickable': false}", "required stage!"}, {"{'other': true, 'clickable': false}", "required stage!"}})
			{
				World.AppSets(World.Errand, "//field[@name='stage']", "options", Options);
				CHECK_EQ(Options + World.OnForm({Steps}), std::string(Options) + Told);
			}
		});
	}

	void AppsStudioArrangeNeedTestsEach()
	{
		AtTimesTests();
		NothingNewTests();
		RowsTests();
		DrawnTests();
	}
} // namespace

extern const FArea AppsStudioArrangeNeedTests;
constinit const FArea AppsStudioArrangeNeedTests("studio arranging needs", {&AppTerrands}, AppsStudioArrangeNeedTestsEach);
