// Views that are changed by what may not fit: layers, whose changes are left out one by one and may only narrow for whom a
// part is; changes written optional="1"; the second list of roles (and_groups); the view with its roles (Base::WholeView);
// and what the operator is told of it (src/mounting/LeftOutOfViews.cpp).
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "worlds/FixedText.h"
#include "worlds/XmlMemory.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

STRATA_STATIC_APP(AppTlay, "tlay", "1.0", "base")
{
	App.Model("t.lay").Field("name", Char()).Field("code", Char()).Field("budget", Integer()).Field("size", Integer()).Field("partner_id", Many2one("res.partner")).Field("secret", Char().Groups("base.group_partner_manager")).Field("fee", Integer().Groups("base.group_partner_manager"));
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nlay,Lay,model_t_lay,base.group_user,1,1,1,1\n");
}
// Adds a field a layer can lean on, and goes again.
STRATA_STATIC_APP(AppTlayadds, "tlayadds", "1.0", "tlay")
{
	App.Extend("t.lay").Field("extra", Char());
}
STRATA_EMPTY_APP(AppTlayplain, "tlayplain", "1.0", "tlay")

namespace
{
	const char* const Managers = "base.group_partner_manager";
	const char* const Importers = "base.group_allow_import";
	constexpr FFixedText Main = R"(<group name="main"><field name="name"/><field name="code"/></group>)";
	constexpr FFixedText Money = R"(<group name="money" groups="base.group_partner_manager"><field name="budget"/></group>)";

	// One form with a part for some, and three people: without either role, with the first, with both.
	struct FLayWorld
	{
		st_id Form = 0, Clerk = 0, Boss = 0, Both = 0;

		FLayWorld() noexcept(false)
		{
			Begin({"tlay"});
			AsSystem([&](FEnv& Env)
			{
				const auto Person = [&](const char* Login, const std::vector<const char*>& Roles)
				{
					std::vector<st_id> Held{Env.Ref("base.group_user").Id()};
					for (const char* Role : Roles)
					{
						Held.push_back(Env.Ref(Role).Id());
					}
					return Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"group_ids", FValue::Ids(Held)}})).Id();
				};
				Clerk = Person("clerk", {});
				Boss = Person("boss", {Managers});
				Both = Person("both", {Managers, Importers});
				Form = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "t.lay.form"}, {"model", "t.lay"}, {"type", "form"}, {"arch_db", "<form>" + Main + Money + "</form>"}})).Id();
				Env.Commit();
			});
		}

		// Writes the form anew.
		void Rewrite(const std::string& Arch) const
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["ir.ui.view"].Browse({Form}), Env.Vals({{"arch_db", Arch}}));
				Env.Commit();
			});
		}
		// A view that changes the form, or another; kept.
		st_id Change(const char* Name, const std::string& Arch, bool bLayer = true, int Priority = 50, st_id Of = 0) const
		{
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				Id = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", Name}, {"model", "t.lay"}, {"inherit_id", FValue::Ref(Of ? Of : Form)}, {"layer", bLayer}, {"priority", Priority}, {"arch_db", Arch}})).Id();
				Env.Commit();
			});
			return Id;
		}
		static void Forget(st_id View)
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["ir.ui.view"].Browse({View}));
				Env.Commit();
			});
		}
		[[nodiscard]] std::string Seen(st_id Who) const
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(Who);
			return std::string(Base::GetView(FEnv(Handle.get())["t.lay"], Form, "form").Get("arch").AsStr());
		}
		// Whether each of the three sees a part, as "clerk boss both".
		std::string SeenBy(const char* Part) const
		{
			std::string Out;
			for (const auto& [Who, Name] : {std::pair{Clerk, "clerk "}, std::pair{Boss, "boss "}, std::pair{Both, "both "}})
			{
				const std::string Arch = Seen(Who);
				CHECK(!Has(Arch, "groups")); // which roles there are is not theirs to read
				Out += Has(Arch, Part) ? Name : "";
			}
			return Out;
		}
		// The form with the roles of its parts.
		[[nodiscard]] std::string Whole() const
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = Base::WholeView(Env["t.lay"], Form, "form").Get("arch").AsStr(); });
			return Out;
		}
		[[nodiscard]] FJsonDoc LeftOut() const
		{
			FJsonDoc Out;
			AsSystem([&](FEnv& Env)
			{ Out = FJsonDoc::parse(Base::WholeView(Env["t.lay"], Form, "form").Get("left_out").AsStr()); });
			return Out;
		}
		// Why the only change left out was, after the view that holds it is taken away again.
		[[nodiscard]] std::string WhyNot(const std::string& Arch) const
		{
			const std::string Before = Whole();
			const st_id View = Change("tried", Arch);
			const FJsonDoc Left = LeftOut();
			CHECK_EQ(Left.size(), size_t{1});
			CHECK_EQ(Whole(), Before);
			Forget(View);
			return Left.empty() ? std::string() : Left[0]["why"].get<std::string>();
		}
		[[nodiscard]] static FStrings Notices()
		{
			FStrings Out;
			AsSystem([&](FEnv& Env)
			{ Out = NamesOf(Base::Search(Env["ir.notice"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "view"}})); });
			return Out;
		}
	};

	// The form, with a part so deep and long that a change which reads all of it costs most of what the changes of a view may.
	std::string FormCostlyToSearch()
	{
		std::string Deep = "<form>" + Main;
		std::string End;
		for (int Level = 0; Level < 97; ++Level)
		{
			Deep += "<group>";
			End += "</group>";
		}
		return Deep + "<div>" + std::string(900000, 'x') + "</div><b>y</b>" + End + "</form>";
	}

	void SpentTests()
	{
		Run("layers: once the work for a view is spent, the rest of every layer is left out and said once, and the screen is there", []
		{
			const FLayWorld World;
			World.Rewrite(FormCostlyToSearch());
			World.Change("later", R"(<field name="code" position="attributes"><attribute name="string">Later</attribute></field>)", true, 60);
			const std::string Fitting = R"(<field name="name" position="attributes"><attribute name="string">Called</attribute></field>)";
			std::string Costly;
			for (int Index = 0; Index < 50; ++Index)
			{
				Costly += R"(<xpath expr="//*[not(*='q')][not(*='q')][not(*='q')][not(*='q')][not(*='q')][not(*='q')][not(*='q')][*='y']" position="attributes"><attribute name="class">k</attribute></xpath>)";
			}
			const auto Left = [&](const std::string& Changes, bool bCalled)
			{
				const st_id Layer = World.Change("mine", "<data>" + Changes + "</data>");
				FJsonDoc Out;
				AsSystem([&](FEnv& Env)
				{
					const FVals Whole = Base::WholeView(Env["t.lay"], World.Form, "form");
					const std::string Arch(Whole.Get("arch").AsStr());
					CHECK_EQ(Has(Arch, R"(string="Called")"), bCalled);
					CHECK(Has(Arch, "<b>y</b>") && !Has(Arch, R"(string="Later")"));
					Out = FJsonDoc::parse(Whole.Get("left_out").AsStr());
				});
				FLayWorld::Forget(Layer);
				CHECK(!Out.empty() && Out.back()["name"] == "later" && Out.back()["change"] == -1 && Has(Out.back()["why"].get<std::string>(), "go through more than"));
				return Out;
			};
			// All at once: what was made before the work was spent is taken back.
			const FJsonDoc Whole = Left(Fitting + Costly, false);
			CHECK(Whole.size() == 2 && Whole[0]["change"] == 0 && Has(Whole[0]["why"].get<std::string>(), "this change and those after it: the changes made to the view"));
			// One by one, as the first does not fit: what was made before stays.
			const FJsonDoc Each = Left(R"(<field name="gone" position="after"/>)" + Fitting + Costly, true);
			CHECK(Each.size() == 3 && Each[0]["change"] == 0 && Has(Each[0]["why"].get<std::string>(), "was not found") && Each[1]["change"] >= 2 && Has(Each[1]["why"].get<std::string>(), "go through more than"));
		});
	}

	void MemoryTests()
	{
		Run("layers: without memory for all of a view nobody is given it, and never with what a layer or the roles hide", []
		{
			const FLayWorld World;
			std::string Condition = "fee"; // hidden from the clerk, and shorter than what stands in its place
			while (Condition.size() < 40000)
			{
				Condition += " or size";
			}
			World.Rewrite(R"(<form><field name="name" invisible=")" + Condition + "\"/>" + Main + Money + "</form>");
			World.Change("hides", R"(<field name="code" position="attributes"><attribute name="and_groups">base.group_partner_manager</attribute></field>)");
			World.Change("fits not", R"(<data><field name="code" position="after"><field name="size"/></field><field name="gone" position="after"/></data>)", true, 60);
			World.Change("may be left out", R"(<field name="gone" optional="1" position="after"><field name="size"/></field>)", false);
			const std::string Seen = World.Seen(World.Clerk);
			CHECK(Has(Seen, "invisible=\"None or size") && Has(Seen, R"(name="size")") && !Has(Seen, "code") && !Has(Seen, "budget"));
			CHECK(RefusedOrWhole<std::exception>([&]
			{ return World.Seen(World.Clerk); }) > 3);
		});
	}

	void LayerTests()
	{
		Run("layers: a change that no longer fits is left out alone, and the others of its layer are made", []
		{
			const FLayWorld World;
			const st_id Layer = World.Change("mine", R"(<data><field name="code" position="after"><field name="size"/></field><field name="gone" position="after"><field name="name"/></field><field name="code" position="after"><field name="never"/></field><field name="name" position="attributes"><attribute name="string">Called</attribute></field></data>)");
			CHECK_EQ(World.Whole(), R"(<form><group name="main"><field name="name" string="Called"/><field name="code"/><field name="size"/></group>)" + Money + "</form>");
			const FJsonDoc Left = World.LeftOut();
			CHECK_EQ(Left.size(), size_t{2});
			CHECK(Left[0]["view"] == Layer && Left[0]["name"] == "mine" && Left[0]["change"] == 1 && Left[0]["at"] == R"(<field name="gone" position="after">)" && Has(Left[0]["why"].get<std::string>(), "was not found in the view it changes"));
			CHECK(Left[1]["change"] == 2 && Has(Left[1]["why"].get<std::string>(), "model 't.lay' has no field 'never'"));
			CHECK(Has(World.Seen(World.Clerk), R"(string="Called")"));
		});

		Run("layers: whatever is wrong with one, the screen is there without it", []
		{
			const FLayWorld World;
			CHECK(Has(World.WhyNot(R"(<xpath expr="/form" position="replace"/>)"), "nothing would be left of the view"));
			CHECK(Has(World.WhyNot(R"(<xpath expr="/form" position="after"><form/></xpath>)"), "several elements side by side"));
			CHECK(Has(World.WhyNot(R"(<xpath expr="/form" position="replace"><list/></xpath>)"), "it is a <list>, but its type says 'form'"));
			CHECK(Has(World.WhyNot(R"(<xpath expr="//[" position="inside"/>)"), "is not an XPath expression"));
			CHECK(Has(World.WhyNot(R"(<field name="code" position="under"/>)"), "position=\"under\" is not known"));
			CHECK(Has(World.WhyNot(R"(<field name="code" position="after"><button name="nope" type="object"/></field>)"), "has no method 'nope'"));
			// What another program wrote into the table is not even XML: said once, of no change.
			const st_id Torn = World.Change("torn", R"(<field name="code" position="after"><field name="size"/></field>)");
			PutRaw("ir_ui_view", Torn, "arch_db", FValue("<data><field></data>"));
			CHECK_EQ(World.Whole(), "<form>" + Main + Money + "</form>");
			CHECK(World.LeftOut().size() == 1 && World.LeftOut()[0]["change"] == -1 && Has(World.LeftOut()[0]["why"].get<std::string>(), "not well-formed"));
			// The same in an app's own change is refused, as ever.
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("was not found in the view it changes", Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "loud"}, {"model", "t.lay"}, {"inherit_id", FValue::Ref(World.Form)}, {"arch_db", R"(<field name="gone" position="after"/>)"}}))); });
		});

		Run("layers: they come after what every app changes, whatever their priority, and so does what changes a layer", []
		{
			const FLayWorld World;
			const st_id First = World.Change("first", R"(<field name="code" position="replace"/>)", true, 1);
			World.Change("an app's", R"(<field name="code" position="after"><field name="size"/></field>)", false, 99); // leans on what the layer takes away
			CHECK_EQ(World.Whole(), R"(<form><group name="main"><field name="name"/><field name="size"/></group>)" + Money + "</form>");
			CHECK(World.LeftOut().empty());
			// By priority among themselves; what changes a layer is as forgiving as one.
			World.Change("second", R"(<field name="name" position="attributes"><attribute name="string">Second</attribute></field>)", true, 20);
			World.Change("third", R"(<field name="name" position="attributes"><attribute name="string">Third</attribute></field>)", true, 10);
			World.Change("of the first", R"(<field name="gone" position="replace"/>)", false, 5, First);
			CHECK(Has(World.Whole(), R"(string="Second")"));
			CHECK(World.LeftOut().size() == 1 && World.LeftOut()[0]["name"] == "of the first");
		});

		Run("layers: a view that stands on its own cannot be one", []
		{
			const FLayWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Made = [&](const FVals& More)
				{
					FVals Vals = Env.Vals({{"name", "alone"}, {"model", "t.lay"}, {"type", "form"}, {"layer", true}, {"priority", 99}});
					for (const char* Name : {"arch_db", "inherit_id", "mode"})
					{
						if (More.Has(Name))
						{
							Vals.Set(Name, More.Get(Name));
						}
					}
					Env.Atomic([&]
					{ Base::Create(Env["ir.ui.view"], Vals); });
				};
				CHECK_ERROR("a layer is changes to another view", Made(Env.Vals({{"arch_db", R"(<form><field name="name"/></form>)"}})));
				CHECK_ERROR("a layer is changes to another view", Made(Env.Vals({{"arch_db", R"(<field name="name" position="replace"/>)"}, {"inherit_id", FValue::Ref(World.Form)}, {"mode", "primary"}})));
			});
			CHECK_EQ(World.Whole(), "<form>" + Main + Money + "</form>");
		});
	}

	void FieldRoleTests()
	{
		Run("roles of a part: a layer moves no text and nothing out of a field, nor makes it another field's, as the view does not say for whom that is", []
		{
			const FLayWorld World;
			World.Rewrite("<form>" + Main + R"(<div groups="base.group_partner_manager">Remark</div><field name="secret"><b>Much</b><span>Bonus</span></field><label for="secret" string="Worth"/></form>)");
			const auto CheckHidden = [&]
			{
				for (const char* Part : {"Remark", "Bonus", "Worth"})
				{
					CHECK_EQ(World.SeenBy(Part), "boss both ");
				}
			};
			CheckHidden();
			const std::string Text = R"x(<group name="main" position="inside"><xpath expr="//div/text()" position="move"/></group>)x";
			const std::string Inner = R"(<group name="main" position="inside"><xpath expr="//field[@name='secret']/span" position="move"/></group>)";
			const std::string Label = R"(<label for="secret" position="attributes"><attribute name="for">name</attribute></label>)";
			const std::string Field = R"(<field name="secret" position="attributes"><attribute name="name">size</attribute></field>)";
			CHECK(Has(World.WhyNot(Text), "a layer moves elements only"));
			CHECK(Has(World.WhyNot(Inner), R"(a layer cannot move <span> out of <field name="secret">)"));
			CHECK(Has(World.WhyNot(Label), "a layer cannot change which field <label"));
			CHECK(Has(World.WhyNot(Field), "a layer cannot change which field <field"));
			// Inside the field, everything stays hidden with it.
			const st_id Within = World.Change("within", R"(<xpath expr="//field[@name='secret']/b" position="before"><xpath expr="//field[@name='secret']/span" position="move"/></xpath>)");
			CHECK(Has(World.Whole(), R"(<field name="secret"><span>Bonus</span><b>Much</b></field>)"));
			CheckHidden();
			FLayWorld::Forget(Within);
			// An app may do all of it: it says itself for whom its screens are.
			World.Change("an app's", "<data>" + Text + Inner + Label + Field + "</data>", false);
			for (const char* Part : {"Remark", "Bonus", "Worth", "Much"})
			{
				CHECK_EQ(World.SeenBy(Part), "clerk boss both ");
			}
		});

		Run("roles of a part: in the field of a link only views of the linked model are sent, and nothing else with its roles", []
		{
			const FLayWorld World;
			World.Change("mine", R"(<data><group name="main" position="inside"><field name="partner_id"><form string="Inner"><field name="name"/></form></field></group>)"
			                     R"(<field name="partner_id" position="inside"><xpath expr="//group[@name='money']" position="move"/></field></data>)");
			CHECK(World.LeftOut().empty() && Has(World.Whole(), "</form><group name=\"money\" groups="));
			CHECK_EQ(World.SeenBy("budget"), "");
			CHECK_EQ(World.SeenBy("Inner"), "clerk boss both ");
		});
	}

	void RoleTests()
	{
		Run("roles of a part: a layer asks for more of them and never for fewer", []
		{
			const FLayWorld World;
			CHECK_EQ(World.SeenBy("budget"), "boss both ");
			CHECK(Has(World.WhyNot(R"(<group name="money" position="attributes"><attribute name="groups"/></group>)"), "a layer cannot change the roles an element is for"));
			CHECK(Has(World.WhyNot(R"(<group name="money" position="attributes"><attribute name="groups" add="base.group_user"/></group>)"), "a layer cannot change the roles"));
			const std::string Narrower = R"(<group name="money" position="attributes"><attribute name="and_groups">base.group_allow_import</attribute></group>)";
			World.Change("narrower", Narrower);
			CHECK_EQ(World.SeenBy("budget"), "both ");
			CHECK(Has(World.WhyNot(R"(<group name="money" position="attributes"><attribute name="and_groups" remove="base.group_allow_import"/></group>)"), "add and remove would change one of those"));
			// Another layer's list is asked beside it, not instead; the same one twice is asked once.
			const st_id Again = World.Change("again", Narrower, true, 60);
			CHECK(Has(World.Whole(), R"(and_groups="base.group_allow_import">)"));
			CHECK_EQ(World.SeenBy("budget"), "both ");
			FLayWorld::Forget(Again);
			World.Change("others", R"(<group name="money" position="attributes"><attribute name="and_groups">!base.group_allow_import</attribute></group>)", true, 60);
			CHECK(Has(World.Whole(), R"(and_groups="base.group_allow_import;!base.group_allow_import">)"));
			CHECK_EQ(World.SeenBy("budget"), "");
		});

		Run("roles of a part: what a layer moves or puts in its place keeps them", []
		{
			const FLayWorld World;
			const std::string Moving = R"(<group name="main" position="inside"><xpath expr="//field[@name='budget']" position="move"/></group>)";
			const st_id Moved = World.Change("moved", Moving);
			CHECK(Has(World.Whole(), R"(<field name="code"/><field name="budget" and_groups="base.group_partner_manager"/></group>)"));
			CHECK_EQ(World.SeenBy("budget"), "boss both ");
			FLayWorld::Forget(Moved);
			for (const char* Placed : {R"(<field name="size"/>)", R"(<div><field name="size"/>$0</div>)", R"(<field name="size" groups="base.group_user"/>)"})
			{ // its place is for no one it was not for, whatever is written on what comes there
				const st_id Replaced = World.Change("replaced", std::string(R"(<group name="money" position="replace">)") + Placed + "</group>");
				CHECK_EQ(World.SeenBy("size"), "boss both ");
				FLayWorld::Forget(Replaced);
			}
			const st_id Wrapped = World.Change("wrapped", R"(<group name="money" position="replace"><div>$0</div></group>)");
			CHECK_EQ(World.SeenBy("budget"), "boss both ");
			FLayWorld::Forget(Wrapped);
			// Within the part nothing is left behind, so nothing is written.
			const st_id Within = World.Change("within", R"(<field name="budget" position="before"><field name="size"/></field><field name="size" position="before"><xpath expr="//field[@name='budget']" position="move"/></field>)");
			CHECK(Has(World.Whole(), R"(<group name="money" groups="base.group_partner_manager"><field name="budget"/><field name="size"/></group>)"));
			FLayWorld::Forget(Within);
			// An app says itself for whom its screens are: what it moves is for whom the new place is.
			World.Change("an app's", Moving, false);
			CHECK_EQ(World.SeenBy("budget"), "clerk boss both ");
		});

		Run("roles of a part: an app writes and_groups too, each list is asked, and not on the whole view", []
		{
			const FLayWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Written = [&](const std::string& Arch)
				{ Base::Write(Env["ir.ui.view"].Browse({World.Form}), Env.Vals({{"arch_db", Arch}})); };
				for (const char* Whole : {R"(<form and_groups="base.group_user"><field name="name"/></form>)", R"(<form groups="base.group_system"><field name="name"/></form>)"})
				{ // nor is one taken for a view of those roles (669)
					CHECK_ERROR("groups on the outermost element", Env.Atomic([&]
					{ Written(Whole); }));
				}
				Written(R"(<form><separator string="Two" groups="base.group_partner_manager" and_groups="base.group_allow_import"/><separator string="Lists" and_groups="base.group_user;base.group_partner_manager"/>)"
				        R"(<separator string="Either" and_groups="base.group_allow_import,base.group_partner_manager"/><separator string="Odd" groups="base.group_user;base.group_partner_manager"/><separator string="Empty" groups=""/><separator string="Blank" and_groups=""/><separator string="Comma" and_groups="base.group_user;,"/>)"
				        R"(<separator string="Lost" and_groups="base.group_user;!base.group_nobody_has"/><separator string="Beside" and_groups="base.group_user,! base.group_nobody_has"/><separator string="Shipped" groups="!base.group_nobody_has"/>)"
				        R"(<separator string="Switch" and_groups="!base.group_multi_company"/><separator string="Known" and_groups="!base.group_allow_import"/></form>)");
				Env.Commit();
			});
			CHECK_EQ(World.SeenBy("Two"), "both ");
			CHECK_EQ(World.SeenBy("Lists"), "boss both ");
			CHECK_EQ(World.SeenBy("Either"), "boss both ");
			CHECK_EQ(World.SeenBy("Shipped"), "clerk boss both "); // an app's own, for another app that is not there: for everybody, as in Odoo
			CHECK_EQ(World.SeenBy("Switch"), "clerk boss both ");  // a switch that is off is known all the same
			CHECK_EQ(World.SeenBy("Known"), "clerk boss ");
			for (const char* ForNobody : {"Odd", "Empty", "Blank", "Comma", "Lost", "Beside"}) // a list with a role nobody has, or with none; or that keeps out one nobody knows (1112)
			{
				CHECK_EQ(World.SeenBy(ForNobody), "");
			}
			for (const char* Carried : {"Empty", "Odd"}) // and what a layer puts in the place of one of them is for nobody either
			{
				const st_id Replaced = World.Change("replaced", std::string(R"(<separator string=")") + Carried + R"(" position="replace"><field name="size"/></separator>)");
				CHECK_EQ(World.SeenBy("size"), "");
				FLayWorld::Forget(Replaced);
			}
			const st_id Shut = World.Change("shut", R"(<separator string="Lists" position="attributes"><attribute name="and_groups"/></separator>)");
			CHECK_EQ(World.SeenBy("Lists"), "");
			FLayWorld::Forget(Shut);
			CHECK(Has(World.WhyNot(R"(<xpath expr="/form" position="attributes"><attribute name="and_groups">base.group_user</attribute></xpath>)"), "and_groups on the outermost element"));
		});
		Run("the view with its roles is given under Sudo() alone, and a typed call works as the records it is called on", []
		{
			const FLayWorld World;
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Clerk);
			const FEnv Env(Handle.get());
			const FRecordset Lays = Env["t.lay"];
			CHECK_ACCESS("given to the system alone", Base::WholeView(Lays, World.Form, "form"));
			const FVals Whole = Base::WholeView(Lays.Sudo(), World.Form, "form");
			CHECK(Has(std::string(Whole.Get("arch").AsStr()), Money) && Whole.Get("id").AsInt() == World.Form && Whole.Get("type").AsStr() == "form" && Whole.Get("model").AsStr() == "t.lay" && Whole.Get("left_out").AsStr() == "[]");
			CHECK_ACCESS("given to the system alone", Base::WholeView(Env.Sudo()["t.lay"].Sudo(false), World.Form, "form"));
			const auto SeesMoney = [&](const FRecordset& Asked)
			{ return Has(std::string(Base::GetView(Asked, World.Form, "form").Get("arch").AsStr()), "budget"); };
			CHECK(!SeesMoney(Lays) && SeesMoney(Lays.Sudo()));                                         // as the system, though a person asks
			CHECK(!SeesMoney(Lays.Sudo().Sudo(false)) && !SeesMoney(Env.Sudo()["t.lay"].Sudo(false))); // and as the person again, though the system asks
		});
	}

	void OptionalChangeTests()
	{
		Run("a change written optional=\"1\" is left out where what it writes of is not there, whole, and nothing else of it is forgiven", []
		{
			const FLayWorld World;
			World.Change("an app's", R"(<data><field name="gone" position="after" optional="1"><field name="size"/></field><field name="code" position="after" optional="1"><field name="never"/></field>)"
			                         R"(<group name="main" position="inside" optional="1"><field name="size"/><xpath expr="//field[@name='gone']" position="move"/></group><field name="name" position="after"><field name="size"/></field><field name="budget" position="replace" optional="1"><div>$0</div></field></data>)",
			             false);
			CHECK_EQ(World.Whole(), R"(<form><group name="main"><field name="name"/><field name="size"/><field name="code"/></group><group name="money" groups="base.group_partner_manager"><div><field name="budget"/></div></group></form>)");
			const FJsonDoc Left = World.LeftOut();
			CHECK(Left.size() == 3 && Left[0]["change"] == 0 && Left[1]["change"] == 1 && Left[2]["change"] == 2 && Has(Left[2]["why"].get<std::string>(), "the element to move"));
			AsSystem([&](FEnv& Env)
			{
				const auto Loud = [&](const char* Arch)
				{
					Env.Atomic([&]
					{ Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "loud"}, {"model", "t.lay"}, {"inherit_id", FValue::Ref(World.Form)}, {"priority", 90}, {"arch_db", Arch}})); });
				};
				CHECK_ERROR("position=\"under\" is not known", Loud(R"(<field name="code" position="under" optional="1"/>)"));
				CHECK_ERROR("that is not in the view", Loud(R"(<group name="money" position="replace" optional="1"><label for="budget"/></group>)"));
				CHECK_ERROR("was not found in the view it changes", Loud(R"(<field name="gone" position="after" optional="0"/>)"));
			});
		});

		Run("a change written optional=\"1\" is made though the view lacked something else before", []
		{
			const FLayWorld World;
			World.Change("an app's", R"(<field name="code" position="after" optional="1"><field name="size"/></field>)", false);
			PutRaw("ir_ui_view", World.Form, "arch_db", FValue(R"(<form><field name="never"/><field name="code"/></form>)"));
			CHECK_EQ(World.Whole(), R"(<form><field name="never"/><field name="code"/><field name="size"/></form>)");
			CHECK(World.LeftOut().empty());
		});

		Run("a column's optional=\"show\" still names the element a change is for", []
		{
			const FLayWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Views = Env["ir.ui.view"];
				const st_id List = Base::Create(Views, Env.Vals({{"name", "t.lay.list"}, {"model", "t.lay"}, {"type", "list"}, {"arch_db", R"(<list><field name="name"/><field name="code" optional="show"/></list>)"}})).Id();
				const auto After = [&](const char* Arch)
				{ Base::Create(Views, Env.Vals({{"name", "after"}, {"model", "t.lay"}, {"inherit_id", FValue::Ref(List)}, {"arch_db", Arch}})); };
				After(R"(<field name="code" optional="show" position="after"><field name="size"/></field>)");
				CHECK_EQ(std::string(Base::GetView(Env["t.lay"], List, "list").Get("arch").AsStr()), std::string(R"(<list><field name="name"/><field name="code" optional="show"/><field name="size"/></list>)"));
				CHECK_ERROR("was not found", Env.Atomic([&]
				{ After(R"(<field name="code" optional="hide" position="after"/>)"); }));
			});
		});
	}

	void NoticeTests()
	{
		Run("the operator is told once of a change that is left out, and no more when it fits again", []
		{
			const FLayWorld World;
			CHECK(Install({"tlayadds"}));
			World.Change("mine", R"(<field name="code" position="after"><field name="extra"/></field>)");
			World.Change("the app's", R"(<field name="gone" position="after" optional = '1'><field name="size"/></field>)", false); // with blanks, as XML allows (777)
			CHECK_EQ(World.Notices().size(), size_t{0}); // told at the next start or change of apps
			std::string Why;
			CHECK(Host::Uninstall("tlayadds", Why));
			FStrings Told = FLayWorld::Notices();
			CHECK_EQ(Told.size(), size_t{2});
			CHECK(Has(Show(Told), "The view 'mine' has changes that no longer fit and are left out of the screen: <field name=\"code\" position=\"after\">") && Has(Show(Told), "has no field 'extra'") && Has(Show(Told), "The view 'the app's' has changes"));
			AsSystem([](FEnv& Env) { // seen to: it stays seen to while nothing changes
				Base::Write(Base::Search(Env["ir.notice"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "view"}}), Env.Vals({{"done", true}}));
				Env.Commit();
			});
			CHECK(Install({"tlayplain"}));
			CHECK_EQ(World.Notices(), Told);
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["ir.notice"], FDomain{{"kind", ST_EQ, "view"}, {"done", ST_EQ, true}}), int64_t{2}); });
			CHECK(Install({"tlayadds"}));
			Told = FLayWorld::Notices();
			CHECK(Told.size() == 1 && Has(Told.at(0), "The view 'the app's'"));
		});
	}

	void MountingViewLayerTestsEach()
	{
		MemoryTests();
		LayerTests();
		SpentTests();
		RoleTests();
		FieldRoleTests();
		OptionalChangeTests();
		NoticeTests();
	}
} // namespace

extern const FArea MountingViewLayerTests;
constinit const FArea MountingViewLayerTests("view layers", {&AppTlay, &AppTlayadds, &AppTlayplain}, MountingViewLayerTestsEach);
