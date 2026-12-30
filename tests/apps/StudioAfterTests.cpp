// Studio: what other views change on a screen after what was arranged. Places are counted without it, the editor is shown it step
// by step, and how a screen is written can be looked at.
#include "StudioWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/BaseModels.h"
#include "Strata/Model.h"
#include "worlds/EveryWorld.h"

#include <pugixml.hpp>

#include <map>
#include <string>

using namespace Strata;
using namespace StudioTests;

namespace
{
	int GViewsChecked = 0; // how often views were looked over because they were written
} // namespace

struct FTViewCount : TExtend<FTViewCount, FIrUiView>
{
	STRATA_MODEL_CLASS(FTViewCount)
	STRATA_METHOD("_check_xml", OnCheckXml)
	void OnCheckXml_Implementation(FSuper Super)
	{
		++GViewsChecked;
		Super();
	}
};
STRATA_STATIC_APP(AppTviewcount, "tviewcount", "1.0", "studio")
{
	App.Register<FTViewCount>();
}

namespace
{
	std::string LabelOf(const FJsonDoc& Step, const char* Field)
	{
		return FReadScreen(Step["arch"].get<std::string>()).AttributeOf(Field, "string");
	}

	// What the views that come after these changes make of the screen, one after the other.
	FJsonDoc StepsAfter(const FStudioWorld& World, const FJsonDoc& Changes, st_id View = 0)
	{
		return World.Told("after", Changes, View).at("views");
	}

	// The names of the views that come after these changes, in order.
	std::string NamesAfter(const FStudioWorld& World, const FJsonDoc& Changes, st_id View = 0)
	{
		std::string Out;
		for (const FJsonDoc& Step : StepsAfter(World, Changes, View))
		{
			Out += (Out.empty() ? "" : ", ") + Step["name"].get<std::string>();
		}
		return Out;
	}

	// Changes the XML of a form on the screen itself, as an administrator does in debug mode.
	st_id ChangeXml(st_id Of, const std::string& Arch)
	{
		st_id Made = 0;
		AsSystem([&](FEnv& Env)
		{
			Made = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "changed here"}, {"key", FIrUiView::OwnChangesKey}, {"model", "res.partner"}, {"type", "form"}, {"mode", "extension"}, {"layer", true}, {"inherit_id", FValue::Ref(Of)}, {"arch_db", Arch}})).Id();
			Env.Commit();
		});
		return Made;
	}

	// Which of the groups of a screen holds this field, the first being 1; 0 for none.
	int GroupWith(const std::string& Arch, const std::string& Field)
	{
		pugi::xml_document Screen;
		CHECK(Screen.load_buffer(Arch.data(), Arch.size()));
		int Nth = 0;
		for (const pugi::xpath_node& Group : Screen.select_nodes("//group"))
		{
			++Nth;
			if (Group.node().find_child_by_attribute("field", "name", Field.c_str()))
			{
				return Nth;
			}
		}
		return 0;
	}

	void ChangedXmlTests()
	{
		Run("studio: a part is counted without what was changed in the XML, and the one that was picked is kept to the role", []
		{
			const FStudioWorld World;
			const st_id View = FStudioWorld::AddView(0, R"(<form><group><field name="email"/></group><group><field name="phone"/></group></form>)", "primary", "res.partner", 1);
			ChangeXml(View, R"(<group position="before"><group><field name="vat"/></group></group>)");
			const int Picked = GroupWith(World.Ask(World.Admin, "look", FJsonDoc::array({View, "[]"})).Body["result"].get<std::string>(), "email");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(ElementAt("group", "", Picked), {"base.group_system"})}), 0, "", View), 1);
			const FReadScreen Sellers(FStudioWorld::ScreenOf(World.Seller));
			CHECK(!Sellers.Shows("email"));
			CHECK(Sellers.Shows("phone") && Sellers.Shows("vat"));
			CHECK(FReadScreen(FStudioWorld::ScreenOf(World.Admin)).Shows("email"));
		});

		Run("studio: what was changed in the XML comes last of all, and what hangs on it nowhere", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 0), 1);
			const st_id Own = ChangeXml(World.Form, CallingIt("//field[@name='email']", "By hand"));
			FStudioWorld::AddView(Own, CallingIt("//field[@name='vat']", "Tax"));
			FStudioWorld::AddLayer(World.Form, CallingIt("//field[@name='email']", "Of an app"), "of an app");
			CHECK_EQ(NamesAfter(World, EmailCalled("Mail")), std::string("of an app, changed here"));
			const FJsonDoc Steps = StepsAfter(World, EmailCalled("Mail"));
			CHECK_EQ(LabelOf(Steps[0], "email") + ", " + LabelOf(Steps[1], "email"), std::string("Of an app, By hand"));
			CHECK_EQ(FReadScreen(World.Look(EmailCalled("Mail"))).AttributeOf("email", "string"), std::string("Mail"));
			const FReadScreen Shown(FStudioWorld::ScreenOf(World.Seller));
			CHECK_EQ(Shown.AttributeOf("email", "string") + Shown.AttributeOf("vat", "string"), std::string("By hand"));
		});
	}

	void LaterTests()
	{
		Run("studio: what comes after Studio's changes is not in the look, and is told one after the other", []
		{
			const FStudioWorld World;
			CHECK_EQ(StepsAfter(World, EmailCalled("Write to")), FJsonDoc::array());
			FStudioWorld::AddLayer(World.Form, CallingIt("//field[@name='email']", "Second"), "second", "res.partner", 1000002);
			FStudioWorld::AddLayer(World.Form, CallingIt("//field[@name='email']", "First"), "first");
			const std::map<std::string, std::string> Before = Everything::WholeDatabase();
			const FJsonDoc Steps = StepsAfter(World, EmailCalled("Write to"));
			CHECK_EQ(Steps.size(), 2);
			CHECK(Steps[0]["name"] == "first" && Steps[1]["name"] == "second" && Steps[0]["app"] == "");
			CHECK_EQ(LabelOf(Steps[0], "email"), std::string("First"));
			CHECK_EQ(LabelOf(Steps[1], "email"), std::string("Second"));
			CHECK_EQ(FReadScreen(World.Look(EmailCalled("Write to"))).AttributeOf("email", "string"), std::string("Write to"));
			CHECK_EQ(FReadScreen(World.Look(FJsonDoc::array())).AttributeOf("email", "string"), std::string());
			CHECK_EQ(Everything::Differences(Before, Everything::WholeDatabase()), std::string());
			CHECK_EQ(FReadScreen(World.ScreenOf(World.Seller)).AttributeOf("email", "string"), std::string("Second"));
		});

		Run("studio: the places changes name are counted without what comes later", []
		{
			const FStudioWorld World;
			FStudioWorld::AddLayer(World.Form, R"(<field name="email" position="before"><field name="phone" string="Of an app"/></field>)");
			const FJsonDoc Rings = FJsonDoc::array({SetAttribute(FieldAt("phone"), "string", "Rings")});
			CHECK_EQ(FReadScreen(World.Look(Rings)).PlaceOf("phone"), std::string("contact/email"));
			CHECK_EQ(World.Publish(World.Admin, Rings, 0), 1);
			pugi::xml_document Shown;
			CHECK(Shown.load_string(World.ScreenOf(World.Seller).c_str()));
			const pugi::xpath_node_set Phones = Shown.select_nodes("//field[@name='phone' and not(ancestor::field)]");
			CHECK_EQ(Phones.size(), 2);
			CHECK_EQ(std::string(Phones[0].node().attribute("string").value()), std::string("Of an app"));
			CHECK_EQ(std::string(Phones[1].node().attribute("string").value()), std::string("Rings"));
			// The second there is the later view's own making, and nothing Studio can change.
			CHECK_EQ(World.LookAt(FJsonDoc::array({SetAttribute(ElementAt("field", "phone", 2), "string", "x")}).dump()).Status, 422);
		});

		Run("studio: only layers come later, by their number and by what they hang on", []
		{
			const FStudioWorld World;
			const std::string Tax = CallingIt("//field[@name='vat']", "Tax");
			const st_id Early = FStudioWorld::AddView(World.Form, CallingIt("//field[@name='lang']", "Speaks"));
			const st_id High = FStudioWorld::AddView(World.Form, CallingIt("//field[@name='zip']", "Code"), "extension", "res.partner", 2000000);
			FStudioWorld::AddLayer(Early, Tax, "on an early change");
			FStudioWorld::AddLayer(World.Form, Tax, "a lower number", "res.partner", 999999);
			CHECK_EQ(NamesAfter(World, FJsonDoc::array()), std::string());
			const FReadScreen Seen(World.Look(FJsonDoc::array())); // an app's own change is before Studio's, whatever its number
			CHECK_EQ(Seen.AttributeOf("zip", "string") + Seen.AttributeOf("vat", "string"), std::string("CodeTax"));
			FStudioWorld::AddLayer(High, Tax, "on a late change", "res.partner", 5);
			const st_id Later = FStudioWorld::AddLayer(World.Form, Tax, "later");
			FStudioWorld::AddView(Later, R"(<xpath expr="//field[@name='vat']" position="attributes"><attribute name="placeholder">y</attribute></xpath>)");
			CHECK_EQ(NamesAfter(World, EmailCalled("Write to")), std::string("later, an app's, on a late change"));
		});

		Run("studio: with the number of Studio's own layer, what was made after it comes later", []
		{
			const FStudioWorld World;
			const std::string Tax = CallingIt("//field[@name='vat']", "Tax");
			FStudioWorld::AddLayer(World.Form, Tax, "made before", "res.partner", 1000000);
			CHECK_EQ(NamesAfter(World, EmailCalled("Write to")), std::string());
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 0), 1);
			FStudioWorld::AddLayer(World.Form, Tax, "made after", "res.partner", 1000000);
			CHECK_EQ(NamesAfter(World, EmailCalled("Write to")), std::string("made after"));
		});

		Run("studio: what hangs on Studio's own layer comes later, and all that was arranged can still be taken back", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 0), 1);
			FStudioWorld::AddLayer(FStudioWorld::OnlyLayer().Id, CallingIt("//field[@name='vat']", "Tax"), "on Studio's", "res.partner", 1);
			CHECK_EQ(NamesAfter(World, EmailCalled("Write to")), std::string("on Studio's"));
			CHECK_EQ(FReadScreen(World.Look(FJsonDoc::array())).AttributeOf("email", "string"), std::string());
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 1), 2);
			const FReadScreen Shown(FStudioWorld::ScreenOf(World.Seller));
			CHECK_EQ(Shown.AttributeOf("email", "string") + Shown.AttributeOf("vat", "string"), std::string("Tax"));
		});

		Run("studio: who sees the parts of a screen is told with what comes later, before it and after each", []
		{
			const FStudioWorld World;
			FStudioWorld::AddLayer(World.Form, R"(<field name="vat" position="attributes"><attribute name="and_groups">base.group_erp_manager</attribute></field>)", "first");
			FStudioWorld::AddLayer(World.Form, R"(<field name="phone" position="attributes"><attribute name="and_groups">base.group_erp_manager</attribute></field>)", "second");
			FStudioWorld::AddView(World.Form, R"(<field name="email" position="before"><field name="kind" groups=""/></field>)");
			const FJsonDoc Told = World.Told("after", FJsonDoc::array({KeepTo(FieldAt("vat"), {"base.group_system"}), KeepTo(FieldAt("email"), {"base.group_system"})}));
			const FJsonDoc& Roles = Told["roles"];
			const FJsonDoc& First = Told["views"][0]["roles"];
			const FJsonDoc& Second = Told["views"][1]["roles"];
			CHECK_EQ(Roles["field|email|1"], "base.group_system");
			CHECK_EQ(Roles["field|company_ids|1"], "base.group_multi_company"); // an app's own
			CHECK_EQ(Roles["field|vat|1"], "base.group_system");
			CHECK_EQ(First["field|vat|1"], "base.group_system;base.group_erp_manager");
			CHECK_EQ(First["field|email|1"], "base.group_system");
			CHECK(!Roles.contains("field|phone|1") && !First.contains("field|phone|1") && Second.contains("field|phone|1"));
			CHECK(!Roles.contains("field|kind|1") && Roles.contains("field|kind|2")); // no role at all is for nobody, and is said
		});

		Run("studio: arrangements are not fitted anew while something is only tried", []
		{
			const FStudioWorld World({"sale", "studio", "tviewcount"});
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 0), 1);
			FStudioWorld::AddLayer(World.Form, CallingIt("//field[@name='vat']", "Tax"));
			GViewsChecked = 0;
			World.Look(EmailCalled("Mail"));
			CHECK_EQ(GViewsChecked, 2); // what comes later was put aside, and the changes were put on: not once more for the published ones
		});

		Run("studio: ten later views are told apart, and the rest together", []
		{
			const FStudioWorld World;
			for (int Count = 1; Count <= 10; ++Count)
			{
				FStudioWorld::AddLayer(World.Form, CallingIt("//field[@name='email']", "Step " + std::to_string(Count)), "step " + std::to_string(Count));
			}
			const FJsonDoc Ten = StepsAfter(World, FJsonDoc::array());
			CHECK_EQ(Ten.size(), 10);
			CHECK_EQ(Ten[9]["name"], "step 10");
			FStudioWorld::AddLayer(World.Form, CallingIt("//field[@name='phone']", "Rings"), "step 11");
			FStudioWorld::AddLayer(World.Form, CallingIt("//field[@name='email']", "Last"), "step 12");
			const FJsonDoc Twelve = StepsAfter(World, FJsonDoc::array());
			CHECK_EQ(Twelve.size(), 11);
			CHECK_EQ(LabelOf(Twelve[9], "email"), std::string("Step 10"));
			CHECK_EQ(Twelve[10]["name"], "");
			CHECK_EQ(LabelOf(Twelve[10], "phone") + LabelOf(Twelve[10], "email"), std::string("RingsLast"));
		});
	}

	void WrittenTests()
	{
		Run("studio: how a screen is written can be looked at, with its roles and what has no place", []
		{
			const FStudioWorld World;
			FStudioWorld::AddLayer(World.Form, CallingIt("//field[@string='nowhere']", "x"), "lost");
			const std::map<std::string, std::string> Before = Everything::WholeDatabase();
			const FJsonDoc Written = World.Told("written", FJsonDoc::array({KeepTo(FieldAt("vat"), {"base.group_system"})}));
			const FReadScreen Whole(Written["whole"].get<std::string>());
			CHECK_EQ(Whole.AttributeOf("vat", "and_groups"), std::string("base.group_system"));
			CHECK_EQ(Whole.AttributeOf("company_ids", "groups"), std::string("base.group_multi_company"));
			CHECK(Has(Written["studio"].get<std::string>(), "base.group_system"));
			CHECK_EQ(Written["left_out"].size(), 1);
			const FJsonDoc Lost = Written["left_out"][0];
			CHECK(Lost["name"] == "lost" && Lost["app"] == "" && Has(Lost["at"].get<std::string>(), "nowhere") && !Lost["why"].get<std::string>().empty());
			const FJsonDoc Without = World.Told("written", FJsonDoc::array());
			CHECK_EQ(Without["studio"], "");
			CHECK_EQ(Everything::Differences(Before, Everything::WholeDatabase()), std::string());
		});

		Run("studio: a change of its own that has no place is told as Studio's where the XML is looked at", []
		{
			const FStudioWorld World;
			const FJsonDoc Written = World.Told("written", FJsonDoc::array({SetAttribute(FieldAt("gone"), "string", "x")}));
			CHECK_EQ(Written["left_out"].size(), 1);
			CHECK_EQ(Written["left_out"][0]["app"], "studio");
		});
	}

	void AppsStudioAfterTestsEach()
	{
		LaterTests();
		ChangedXmlTests();
		WrittenTests();
	}
} // namespace

extern const FArea AppsStudioAfterTests;
constinit const FArea AppsStudioAfterTests("studio after", {&AppTviewcount}, AppsStudioAfterTestsEach);
