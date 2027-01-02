// The smart buttons of a form: which a model gets from the links other models have to it, how a view names, orders, hides and
// replaces them, and their counts, which are of what the reader may read and nothing else.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Host.h"
#include "Strata/Server.h"

#include <cstddef>
#include <string>
#include <vector>

#include <Strata/BaseModels.h>

using namespace Strata;
using Strata::Server::FHeaders;

// Boxes, and what links to them: things (two links, the first of which counts), labels (several boxes each), what no action
// opens, what only a manager may read, a secret link of something anybody may read, parts whose access is the box's, and the
// boxes themselves, which stand in one another.
STRATA_STATIC_APP(AppTlinked, "tlinked", "1.0", "sale")
{
	App.Model("tl.box").Field("name", Char()).Field("parent_id", Many2one("tl.box")).Field("part_ids", One2many("tl.part", "box_id")).Field("note", Char());
	App.Model("tl.flat").Field("name", Char());
	App.Model("tl.thing").Description("Thing").Field("name", Char()).Field("box_id", Many2one("tl.box")).Field("other_box_id", Many2one("tl.box")).Field("flat_id", Many2one("tl.flat")).Field("company_id", Many2one("res.company")).Field("active", Boolean().Default(true)).Rule("tl_thing_rule", NSLOCTEXT("Tests", "NotHidden", "Things that are not hidden"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "hidden"}}, EPerm::All, true);
	App.Model("tl.slip").Description("Slip").Field("thing_id", Many2one("tl.thing").Required().OnDelete(Cascade)).Field("box_id", Many2one("tl.box")); // a line of a thing
	App.Model("tl.label").Description("Label").Field("name", Char()).Field("box_ids", Many2many("tl.box"));
	App.Model("tl.quiet").Field("box_id", Many2one("tl.box"));
	App.Model("tl.secret").Description("Secret").Field("box_id", Many2one("tl.box"));
	App.Model("tl.veiled").Description("Veiled").Field("box_id", Many2one("tl.box").Groups("sale.group_sale_manager"));
	App.Model("tl.part").Attr("access_through", "box_id").Field("box_id", Many2one("tl.box").Required());
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "box,Boxes,model_tl_box,base.group_user,1,1,1,1\nflat,Flats,model_tl_flat,base.group_user,1,1,1,1\nthing,Things,model_tl_thing,base.group_user,1,1,1,1\n"
	                                         "label,Labels,model_tl_label,base.group_user,1,1,1,1\nquiet,Quiet,model_tl_quiet,base.group_user,1,1,1,1\n"
	                                         "secret,Secrets,model_tl_secret,sale.group_sale_manager,1,1,1,1\nveiled,Veiled,model_tl_veiled,base.group_user,1,1,1,1\nslip,Slips,model_tl_slip,base.group_user,1,1,1,1\n");
	App.Data("views/actions.xml", R"(<odoo>
		<record id="late" model="ir.actions.act_window"><field name="name">Late Things</field><field name="res_model">tl.thing</field><field name="domain">[('name', '=', 'late')]</field></record>
		<record id="things" model="ir.actions.act_window"><field name="name">All the Things</field><field name="res_model">tl.thing</field></record>
		<record id="of_one" model="ir.actions.act_window"><field name="name">Things of the Box</field><field name="res_model">tl.thing</field><field name="domain">[('box_id', 'child_of', active_id)]</field></record>
		<record id="labels" model="ir.actions.act_window"><field name="name">Some Labels</field><field name="res_model">tl.label</field><field name="domain">[('name', '=', 'x')]</field></record>
		<record id="secrets" model="ir.actions.act_window"><field name="name">Secrets</field><field name="res_model">tl.secret</field></record>
		<record id="veiled_list" model="ir.actions.act_window"><field name="name">Veiled</field><field name="res_model">tl.veiled</field></record>
		<record id="slips" model="ir.actions.act_window"><field name="name">Slips</field><field name="res_model">tl.slip</field></record>
		<record id="boxes" model="ir.actions.act_window"><field name="name">Boxes</field><field name="res_model">tl.box</field></record>
		<record id="parts" model="ir.actions.act_window"><field name="name">Parts</field><field name="res_model">tl.part</field></record>
		<record id="begin" model="ir.actions.act_window"><field name="name">Quiet</field><field name="res_model">tl.quiet</field><field name="target">new</field></record>
		<record id="mark" model="ir.actions.server"><field name="name">Mark</field><field name="model_id" ref="model_tl_box"/><field name="update_path">note</field><field name="value">"marked"</field></record>
	</odoo>)");
}

namespace
{
	struct FLinkedWorld : FLoginWorld
	{
		FHeaders AsSal, AsNia, AsAdmin;
		st_id Box = 0, Inner = 0;

		FLinkedWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "tlinked"})
		{
			AsSystem([&](FEnv& Env)
			{
				Box = Base::Create(Env["tl.box"], Env.Vals({{"name", "Box"}})).Id();
				Inner = Base::Create(Env["tl.box"], Env.Vals({{"name", "Inner"}, {"parent_id", FValue::Ref(Box)}})).Id();
				Env.Commit();
			});
			AsSal = LogIn("sal", SalPw);
			AsNia = LogIn("nia", NiaPw);
			AsAdmin = LogIn("admin", AdminPw);
		}
		FLinkedWorld(const FLinkedWorld&) = delete;
		FLinkedWorld& operator=(const FLinkedWorld&) = delete;
		FLinkedWorld(FLinkedWorld&&) = delete;
		FLinkedWorld& operator=(FLinkedWorld&&) = delete;
		~FLinkedWorld() = default;
		// Makes a form for a model, ahead of any other. Gives its number.
		[[nodiscard]] static st_id View(const char* Model, const std::string& Arch)
		{
			st_id Out = 0;
			AsSystem([&](FEnv& Env)
			{
				Out = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "linked"}, {"model", Model}, {"type", "form"}, {"arch", Arch}})).Id();
				Env.Commit();
			});
			return Out;
		}
		// The form as somebody gets it; the model's own when no view is named.
		[[nodiscard]] static std::string Form(const FHeaders& Who, const char* Model, st_id View = 0)
		{
			const FRemote Got = On(Who, Model, "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({View != 0 ? FJsonDoc(View) : FJsonDoc(false), "form"})})}});
			CHECK_EQ(Got.Status, 200);
			return Got.Status == 200 ? Got.Body["views"]["form"]["arch"].get<std::string>() : std::string();
		}
		// The names of a form's linked buttons, in their order.
		[[nodiscard]] static std::string Buttons(const std::string& Arch)
		{
			std::string Out;
			for (size_t At = Arch.find("type=\"linked\""); At != std::string::npos; At = Arch.find("type=\"linked\"", At + 1))
			{
				const size_t From = Arch.find("name=\"", At) + 6;
				Out += Arch.substr(From, Arch.find('"', From) - From) + " ";
			}
			return Out;
		}
		// One linked button of a form, as it is written.
		[[nodiscard]] static std::string Button(const std::string& Arch, const std::string& Name)
		{
			const size_t At = Arch.find("name=\"" + Name + "\"");
			const size_t From = At == std::string::npos ? At : Arch.rfind('<', At);
			return From == std::string::npos ? std::string() : Arch.substr(From, Arch.find('>', From) - From);
		}
		[[nodiscard]] static FRemote Counts(const FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& Links)
		{
			return On(Who, Model, "linked_counts", FJsonDoc{{"id", Id}, {"links", Links}});
		}
		// The counts alone, of an answer that has them.
		[[nodiscard]] static FJsonDoc AllCounts(const FHeaders& Who, const char* Model, st_id Id, const FJsonDoc& Links)
		{
			const FRemote Got = Counts(Who, Model, Id, Links);
			return Got.Body.at("counts");
		}
		// The count of one link alone; null where the answer has none.
		[[nodiscard]] static FJsonDoc CountOf(const FHeaders& Who, const char* Model, st_id Id, const char* Link)
		{
			const FJsonDoc Of = AllCounts(Who, Model, Id, FJsonDoc::array({Link}));
			return Of.contains(Link) ? Of.at(Link) : FJsonDoc();
		}
		// Things of a box, all of one name.
		static void Things(const char* Link, st_id Of, size_t Many, const char* Name = "a thing")
		{
			AsSystem([&](FEnv& Env)
			{
				Env["tl.thing"].CreateMany(std::vector<FVals>(Many, Env.Vals({{"name", Name}, {Link, FValue::Ref(Of)}})));
				Env.Commit();
			});
		}
		[[nodiscard]] static std::string IdOf(const char* Name)
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = std::to_string(Env.Ref(Name).Id()); });
			return Out;
		}
	};
	FJsonDoc ThingsOfBox()
	{
		return FJsonDoc::array({"tl.thing.box_id"});
	}

	FJsonDoc Counted(int Many, bool bMore = false)
	{
		return FJsonDoc{{"count", Many}, {"more", bMore}};
	}

	void WhichButtons()
	{
		Run("smart buttons: a model that links to another has one on its form by itself, unless nobody opens it or it is no record of its own", []
		{
			const FLinkedWorld World;
			const std::string Arch = FLinkedWorld::Form(World.AsSal, "tl.box");
			CHECK_EQ(FLinkedWorld::Buttons(Arch), "tl.thing.box_id tl.label.box_ids ");
			CHECK(Has(Arch, "name=\"button_box\""));
			const std::string Things = FLinkedWorld::Button(Arch, "tl.thing.box_id");
			CHECK(Has(Things, "string=\"All the Things\"") && Has(Things, "opens=\"" + FLinkedWorld::IdOf("tlinked.things") + "\"")); // not the action that shows some of them
			CHECK(Has(Things, "follows=\"child_of\"") && Has(Things, "link-string=\"Box\""));
			const std::string Labels = FLinkedWorld::Button(Arch, "tl.label.box_ids");
			CHECK(Has(Labels, "string=\"Label\"") && Has(Labels, "follows=\"in\"") && !Has(Labels, "opens=")); // its one action shows some of them
			CHECK(Has(FLinkedWorld::Button(FLinkedWorld::Form(World.AsSal, "tl.flat"), "tl.thing.flat_id"), "follows=\"=\""));
			CHECK_EQ(FLinkedWorld::Buttons(FLinkedWorld::Form(World.AsSal, "tl.thing")), "tl.slip.thing_id "); // a line has one where it is a line, not on what else it names
		});

		Run("smart buttons: what somebody may not read has none, and neither has a link they may not see", []
		{
			const FLinkedWorld World;
			const std::string Managers = FLinkedWorld::Buttons(FLinkedWorld::Form(World.AsAdmin, "tl.box"));
			CHECK(Has(Managers, "tl.secret.box_id") && Has(Managers, "tl.veiled.box_id"));
			const std::string Sals = FLinkedWorld::Form(World.AsSal, "tl.box");
			CHECK(!Has(Sals, "secret") && !Has(Sals, "eiled"));
		});

		Run("smart buttons: a view names, orders, hides and replaces them, and one that wants none of the others says so", []
		{
			const FLinkedWorld World;
			const std::string OfOne = FLinkedWorld::IdOf("tlinked.of_one");
			const auto With = [&](const std::string& Inside, const char* Attributes = "")
			{ return FLinkedWorld::Form(World.AsSal, "tl.box", FLinkedWorld::View("tl.box", "<form" + std::string(Attributes) + "><sheet><div name=\"button_box\">" + Inside + "</div><field name=\"name\"/></sheet></form>")); };
			const std::string Named = With(R"(<button type="linked" name="tl.label.box_ids" string="Tags" icon="list"/><button type="linked" name="tl.thing.other_box_id" action=")" + OfOne + R"("/>)");
			CHECK_EQ(FLinkedWorld::Buttons(Named), "tl.label.box_ids tl.thing.other_box_id ");
			CHECK(Has(FLinkedWorld::Button(Named, "tl.label.box_ids"), "string=\"Tags\""));
			const std::string Own = FLinkedWorld::Button(Named, "tl.thing.other_box_id"); // the action the view names opens them: nothing to narrow another by
			CHECK(Has(Own, "string=\"All the Things\"") && !Has(Own, "follows") && !Has(Own, "opens="));

			CHECK_EQ(FLinkedWorld::Buttons(With("<button type=\"linked\" name=\"tl.thing.box_id\" invisible=\"1\"/>")), "tl.label.box_ids ");
			CHECK_EQ(FLinkedWorld::Buttons(With("<button type=\"linked\" name=\"tl.thing.box_id\" invisible=\"True\"/>")), "tl.label.box_ids ");
			AsSystem([&](FEnv& Env) // whoever arranges the view is given the one taken away, and told which of them stand in no view
			{
				const std::string Whole(Base::GetView(Env["tl.box"], FLinkedWorld::View("tl.box", R"(<form><div name="button_box"><button type="linked" name="tl.thing.box_id" invisible="1"/></div></form>)"), "").Get("arch").AsStr());
				CHECK(Has(FLinkedWorld::Button(Whole, "tl.thing.box_id"), "invisible=\"1\"") && !Has(FLinkedWorld::Button(Whole, "tl.thing.box_id"), "made="));
				CHECK(Has(FLinkedWorld::Button(Whole, "tl.label.box_ids"), "made=\"1\""));
			});
			CHECK_EQ(FLinkedWorld::Buttons(With("<button type=\"linked\" name=\"tl.thing.box_id\" invisible=\"not name\"/>")), "tl.thing.box_id tl.label.box_ids ");
			CHECK_EQ(FLinkedWorld::Buttons(With("<button type=\"action\" name=\"" + OfOne + "\" string=\"Mine\"/>")), "tl.label.box_ids ");
			CHECK_EQ(FLinkedWorld::Buttons(With("<button type=\"linked\" name=\"tl.thing.box_id\"/>", " smart_buttons=\"0\"")), "tl.thing.box_id ");
			CHECK_EQ(FLinkedWorld::Buttons(With("", " smart_buttons=\"0\"")), "");
			// One kept for a role does not come back as another for who does not hold it.
			CHECK_EQ(FLinkedWorld::Buttons(With("<button type=\"linked\" name=\"tl.thing.box_id\" groups=\"sale.group_sale_manager\"/>")), "tl.label.box_ids ");
			CHECK_EQ(FLinkedWorld::Buttons(With("<button type=\"linked\" name=\"tl.secret.box_id\"/>")), "tl.thing.box_id tl.label.box_ids ");
		});

		Run("windows: one whose domain names a field kept from somebody is not there for them, by its number, in the menu or behind a button (789, 1069)", []
		{
			const FLinkedWorld World;
			const std::string Secrets = FLinkedWorld::IdOf("tlinked.secrets");
			const auto Window = [](const char* Domain, const char* Context = "")
			{
				st_id Out = 0;
				AsSystem([&](FEnv& Env)
				{
					Out = Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "Boxed"}, {"res_model", "tl.veiled"}, {"domain", Domain}, {"context", Context}})).Id();
					Base::Create(Env["ir.ui.menu"], Env.Vals({{"name", "To " + std::to_string(Out)}, {"action", "ir.actions.act_window," + std::to_string(Out)}}));
					Env.Commit();
				});
				return std::to_string(Out);
			};
			const auto Asked = [](const FHeaders& Who, const std::string& Id)
			{ return AskAs(Who, "GET", "/api/actions/" + Id); };
			const auto InMenu = [](const FHeaders& Who, const std::string& Id)
			{ return Has(AskAs(Who, "GET", "/api/menus").Body.dump(), "\"To " + Id + "\""); };
			const auto WithButton = [&](const FHeaders& Who, const std::string& Id)
			{
				const st_id Of = FLinkedWorld::View("tl.box", R"(<form><button type="action" name=")" + Id + R"(" string="Boxed ones"/><field name="name"/></form>)");
				return Has(FLinkedWorld::Form(Who, "tl.box", Of), "Boxed ones");
			};
			for (const char* Domain : {"[('box_id', '!=', False)]", "[('id', '>', 0), ('box_id.name', '=', 'x')]", R"(['|', ('name', '=', 'It\'s'), ["box_id", '=', 1]])"})
			{
				const std::string Id = Window(Domain);
				const FRemote Got = Asked(World.AsSal, Id);
				CHECK_EQ(Got.Status, 404);
				CHECK_EQ(Got.Error(), "there is no window action with id " + Id); // word for word what one that is gone answers
				CHECK(!InMenu(World.AsSal, Id) && !WithButton(World.AsSal, Id));
				CHECK_EQ(Asked(World.AsAdmin, Id).Body.at("domain_text"), Domain);
				CHECK(InMenu(World.AsAdmin, Id) && WithButton(World.AsAdmin, Id));
			}
			// One that names it elsewhere is there, without the name; as a value it is only a value.
			const std::string Named = Window("[('id', '!=', box_id), ('create_uid', '!=', 'box_id')]", "{'search_default_box_id': 1, 'group_by': 'box_id', 'default_name': 'x'}");
			const FJsonDoc Sals = Asked(World.AsSal, Named).Body;
			CHECK_EQ(Sals.at("domain_text"), "[('id', '!=', None), ('create_uid', '!=', 'box_id')]");
			CHECK_EQ(Sals.at("domain"), ParseJson(R"([["id", "!=", null], ["create_uid", "!=", "box_id"]])"));
			CHECK_EQ(Sals.at("context_text"), "{'': 1, 'group_by': '', 'default_name': 'x'}");
			CHECK_EQ(Sals.at("context"), ParseJson(R"({"": 1, "group_by": "", "default_name": "x"})"));
			CHECK(InMenu(World.AsSal, Named) && WithButton(World.AsSal, Named));
			CHECK_EQ(Asked(World.AsAdmin, Named).Body.at("context_text"), "{'search_default_box_id': 1, 'group_by': 'box_id', 'default_name': 'x'}");
			// A button to what somebody may not read at all, or to what is gone, is no button either.
			CHECK(!WithButton(World.AsSal, Secrets) && WithButton(World.AsAdmin, Secrets) && !WithButton(World.AsAdmin, "987654"));
			AsSystem([&](FEnv& Env) // the system is given every one
			{ CHECK(Has(std::string(Base::GetView(Env["tl.box"], FLinkedWorld::View("tl.box", "<form><button type=\"action\" name=\"987654\" string=\"Gone\"/></form>"), "").Get("arch").AsStr()), "Gone")); });
			// A smart button that names such a window opens the one there is for all of them.
			const st_id Smart = FLinkedWorld::View("tl.box", R"(<form><div name="button_box"><button type="linked" name="tl.thing.box_id" action=")" + Secrets + R"("/></div></form>)");
			const std::string Opens = "opens=\"" + FLinkedWorld::IdOf("tlinked.things") + "\"";
			const std::string His = FLinkedWorld::Button(FLinkedWorld::Form(World.AsSal, "tl.box", Smart), "tl.thing.box_id");
			CHECK(Has(His, Opens) && !Has(His, "action="));
			CHECK(Has(FLinkedWorld::Button(FLinkedWorld::Form(World.AsAdmin, "tl.box", Smart), "tl.thing.box_id"), "action=\"" + Secrets + "\""));
		});

		Run("windows: an app asks whether some are there for the user it works for (1070)", []
		{
			const FLinkedWorld World;
			st_id Kept = 0;
			const auto IdOfLogin = [](FEnv& Env, const char* Login)
			{ return Base::Search(Env["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_EQ, .Value = Login}}).Id(); };
			st_id Sal = 0;
			st_id Admin = 0;
			AsSystem([&](FEnv& Env)
			{
				Kept = Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "Boxed"}, {"res_model", "tl.veiled"}, {"domain", "[('box_id', '!=', False)]"}})).Id();
				Sal = IdOfLogin(Env, "sal");
				Admin = IdOfLogin(Env, "admin");
				Env.Commit();
			});
			const st_id Things = std::stoll(FLinkedWorld::IdOf("tlinked.things"));
			const st_id Secrets = std::stoll(FLinkedWorld::IdOf("tlinked.secrets"));
			const auto Ask = [](st_id User, const std::vector<st_id>& Windows, bool bSudo = false)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(User);
				const FEnv Env = FEnv(Handle.get()).Sudo(bSudo);
				return Base::IsWindowThere(Env["ir.actions.act_window"].Browse(Windows));
			};
			CHECK(Ask(Sal, {Things}) && !Ask(Sal, {Kept}) && !Ask(Sal, {Secrets}) && !Ask(Sal, {987654}) && !Ask(Sal, {}));
			CHECK(!Ask(Sal, {Things, Kept}) && !Ask(Sal, {Kept, Things})); // all of them, or no
			CHECK(Ask(Admin, {Things, Kept, Secrets}) && !Ask(Admin, {Things, 987654}));
			CHECK(Ask(Sal, {Things, Kept, Secrets}, true) && !Ask(Sal, {987654}, true));
			CHECK(On(World.AsSal, "ir.actions.act_window", "_is_window_there", FJsonDoc{{"ids", {Things}}}).Status >= 400); // for apps, not for requests
		});

		Run("smart buttons: the box is made where a form has none, and what a form lists has no button besides", []
		{
			const FLinkedWorld World;
			const auto Of = [&](const char* Arch)
			{ return FLinkedWorld::Form(World.AsSal, "tl.box", FLinkedWorld::View("tl.box", Arch)); };
			const std::string UnderHeader = Of("<form><header/><field name=\"name\"/></form>");
			CHECK(UnderHeader.find("button_box") > UnderHeader.find("<header") && UnderHeader.find("button_box") < UnderHeader.find("name=\"name\""));
			const std::string Bare = Of("<form><field name=\"name\"/></form>");
			CHECK(Bare.find("button_box") < Bare.find("name=\"name\""));
			const std::string InSheet = Of("<form><header/><sheet><field name=\"name\"/></sheet></form>");
			CHECK(InSheet.find("button_box") > InSheet.find("<sheet") && InSheet.find("button_box") < InSheet.find("name=\"name\""));
			const auto Contact = [&](const char* Arch)
			{ return Has(FLinkedWorld::Form(World.AsAdmin, "res.partner", FLinkedWorld::View("res.partner", Arch)), "res.partner.tag.partner_ids"); };
			CHECK(Contact("<form><field name=\"name\"/></form>") && !Contact("<form><field name=\"name\"/><field name=\"tag_ids\"/></form>"));
			CHECK_EQ(FLinkedWorld::Buttons(FLinkedWorld::Form(World.AsSal, "sale.order")), ""); // its lines are in it, and nothing else links to an order
		});

		Run("smart buttons: a view that names no such link, or puts one outside the button box, is not kept", []
		{
			const FLinkedWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Make = [&](const char* Name, const char* Box = "button_box")
				{ Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "wrong"}, {"model", "tl.box"}, {"type", "form"}, {"arch", "<form><div name=\"" + std::string(Box) + R"("><button type="linked" name=")" + Name + R"("/></div></form>)"}})); };
				for (const char* Name : {"tl.thing.gone_id", "tl.gone.box_id", "box_id", "", "tl.thing.name", "tl.thing.flat_id", "tl.box.part_ids", "tl.thing.", ".box_id"})
				{
					CHECK_ERROR("is no stored link to 'tl.box' for a smart button", Make(Name));
				}
				CHECK_ERROR("stands in no <div name=\"button_box\">", Make("tl.thing.box_id", "elsewhere"));
			});
		});
	}

	void CountTests()
	{
		Run("smart buttons: every count of a form comes in one answer, none and one and a thousand said as they are, one more as many", []
		{
			const FLinkedWorld World;
			const FRemote None = FLinkedWorld::Counts(World.AsSal, "tl.box", World.Box, {"tl.thing.box_id", "tl.label.box_ids"});
			CHECK_EQ(None.Status, 200);
			CHECK_EQ(None.Body["counts"], (FJsonDoc{{"tl.thing.box_id", Counted(0)}, {"tl.label.box_ids", Counted(0)}}));
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["tl.label"], Env.Vals({{"name", "both"}, {"box_ids", FValue::Ids({World.Box, World.Inner})}}));
				Env.Commit();
			});
			FLinkedWorld::Things("box_id", World.Box, 999);
			CHECK_EQ(FLinkedWorld::AllCounts(World.AsSal, "tl.box", World.Box, {"tl.thing.box_id", "tl.label.box_ids"}), (FJsonDoc{{"tl.thing.box_id", Counted(999)}, {"tl.label.box_ids", Counted(1)}}));
			FLinkedWorld::Things("box_id", World.Box, 1);
			CHECK_EQ(FLinkedWorld::CountOf(World.AsSal, "tl.box", World.Box, "tl.thing.box_id"), Counted(1000));
			FLinkedWorld::Things("box_id", World.Box, 1);
			CHECK_EQ(FLinkedWorld::CountOf(World.AsSal, "tl.box", World.Box, "tl.thing.box_id"), Counted(1000, true));
			const FJsonDoc Nothing = FJsonDoc::array();
			CHECK_EQ(FLinkedWorld::AllCounts(World.AsSal, "tl.box", World.Box, Nothing), FJsonDoc::object());
		});

		Run("smart buttons: records of what stands below in a tree count too, those beside it and archived ones do not", []
		{
			const FLinkedWorld World;
			FLinkedWorld::Things("box_id", World.Box, 2);
			FLinkedWorld::Things("box_id", World.Inner, 3);
			FLinkedWorld::Things("other_box_id", World.Box, 4);
			CHECK_EQ(FLinkedWorld::CountOf(World.AsSal, "tl.box", World.Box, "tl.thing.box_id"), Counted(5));
			CHECK_EQ(FLinkedWorld::CountOf(World.AsSal, "tl.box", World.Inner, "tl.thing.box_id"), Counted(3));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Base::Search(Env["tl.thing"], FDomain{{.Field = "box_id", .OperatorCode = ST_EQ, .Value = World.Inner}}.Limit(1)), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK_EQ(FLinkedWorld::CountOf(World.AsSal, "tl.box", World.Inner, "tl.thing.box_id"), Counted(2));
		});

		Run("smart buttons: a count is of what its reader may read: their rules, their companies, their orders", []
		{
			const FLinkedWorld World;
			FLinkedWorld::Things("box_id", World.Box, 2);
			FLinkedWorld::Things("box_id", World.Box, 3, "hidden");
			CHECK_EQ(FLinkedWorld::CountOf(World.AsSal, "tl.box", World.Box, "tl.thing.box_id"), Counted(2));
			CHECK_EQ(FLinkedWorld::CountOf(World.AsSal, "res.partner", World.Partner, "sale.order.partner_id"), Counted(1)); // his own, not sam's
			CHECK_EQ(FLinkedWorld::CountOf(World.AsAdmin, "res.partner", World.Partner, "sale.order.partner_id"), Counted(2));
			st_id Elsewhere = 0;
			AsSystem([&](FEnv& Env)
			{
				Elsewhere = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Env.Commit();
			});
			PutRaw("sale_order", World.Other, "company_id", FValue::Ref(Elsewhere)); // where the administrator does not work
			CHECK_EQ(FLinkedWorld::CountOf(World.AsAdmin, "res.partner", World.Partner, "sale.order.partner_id"), Counted(1));
		});

		Run("smart buttons: a link one may not know of is answered as one there is not, and so is everything about a hidden record", []
		{
			const FLinkedWorld World;
			const FJsonDoc Asked = {"tl.secret.box_id", "tl.veiled.box_id", "tl.gone.box_id", "tl.thing.name", "tl.thing.create_uid", "tl.thing.box_id", "x", ""};
			CHECK_EQ(FLinkedWorld::AllCounts(World.AsSal, "tl.box", World.Box, Asked), (FJsonDoc{{"tl.thing.box_id", Counted(0)}}));
			CHECK_EQ(FLinkedWorld::AllCounts(World.AsAdmin, "tl.box", World.Box, Asked).size(), 3U);
			CHECK_EQ(FLinkedWorld::AllCounts(World.AsSal, "res.users", World.Sal, {"sale.order.create_uid"}), FJsonDoc::object()); // no index: never counted

			const FRemote Hidden = FLinkedWorld::Counts(World.AsSal, "sale.order", World.Other, FJsonDoc::array());
			const FRemote Gone = FLinkedWorld::Counts(World.AsSal, "sale.order", 987654, FJsonDoc::array());
			CHECK_EQ(Hidden.Status, 403);
			CHECK_EQ(SaidOf(Hidden, World.Other), SaidOf(Gone, 987654));
			CHECK_EQ(FLinkedWorld::Counts(World.AsNia, "tl.box", World.Box, ThingsOfBox()).Status, 404); // no role: the model itself is not there
		});

		Run("smart buttons: a question that is none is refused in words, and a hundred links at once is the most", []
		{
			const FLinkedWorld World;
			for (const char* Body : {R"({})", R"({"id": 1})", R"({"links": []})", R"({"id": "1", "links": []})", R"({"id": 1, "links": "x"})", R"({"id": 1, "links": [], "more": 1})", R"({"id": true, "links": []})"})
			{
				CHECK_EQ(On(World.AsSal, "tl.box", "linked_counts", FJsonDoc::parse(Body)).Status, 400);
			}
			CHECK_EQ(FLinkedWorld::Counts(World.AsSal, "tl.box", World.Box, {7}).Status, 400);
			CHECK_EQ(FLinkedWorld::Counts(World.AsSal, "tl.box", World.Box, FJsonDoc(std::vector<std::string>(100, "tl.thing.box_id"))).Status, 200);
			CHECK_EQ(FLinkedWorld::Counts(World.AsSal, "tl.box", World.Box, FJsonDoc(std::vector<std::string>(101, "tl.thing.box_id"))).Status, 400);
		});
	}

	// A server action of a model, made by the administrator. Gives its number.
	st_id ServerAction(const FLinkedWorld& World, const char* Model, const char* Path, const std::vector<st_id>& Roles)
	{
		const FJsonDoc Found = On(World.AsAdmin, "ir.model", "search", {{"domain", FJsonDoc::array({FJsonDoc::array({"model", "=", Model})})}}).Body;
		const FJsonDoc Values{{"name", "Kept"}, {"model_id", Found.at("ids").at(0)}, {"update_path", Path}, {"value", "null"}, {"group_ids", Roles}};
		return On(World.AsAdmin, "ir.actions.server", "create", {{"values", Values}}).Body.value("id", st_id{0});
	}

	std::string RunButton(const std::string& Action)
	{
		return R"(<button type="action" string="Run" name="ir.actions.server,)" + Action + R"("/>)";
	}

	void KeptActionTests()
	{
		Run("buttons of kept actions: whoever may run the action gets the button, by the same question as its running, and one that goes takes its button along", []
		{
			const FLinkedWorld World;
			st_id Managers = 0;
			AsSystem([&](FEnv& Env)
			{ Managers = Env.Ref("sale.group_sale_manager").Id(); });
			const std::string Mark = FLinkedWorld::IdOf("tlinked.mark");
			const st_id Managed = ServerAction(World, "tl.box", "note", {Managers});
			const st_id Goes = ServerAction(World, "tl.box", "note", {});
			CHECK(Managed != 0 && Goes != 0);
			const st_id View = FLinkedWorld::View("tl.box", "<form><header>" + RunButton("tlinked.mark") + RunButton(std::to_string(Managed)) + RunButton(std::to_string(Goes)) + "</header><field name=\"name\"/></form>");
			const auto HasButton = [&](const FHeaders& Who, const std::string& Number)
			{ return Has(FLinkedWorld::Form(Who, "tl.box", View), "\"ir.actions.server," + Number + "\""); };
			CHECK(HasButton(World.AsSal, Mark)); // by its number, whatever the view calls it
			CHECK(HasButton(World.AsSal, std::to_string(Goes)) && !HasButton(World.AsSal, std::to_string(Managed)));
			CHECK(HasButton(World.AsAdmin, std::to_string(Managed)));
			const auto Ran = [&](const FHeaders& Who, st_id Action)
			{ return On(Who, "tl.box", "run_action", {{"action", Action}, {"ids", {World.Box}}}).Status; };
			CHECK_EQ(Ran(World.AsSal, Goes), 200);
			CHECK(Ran(World.AsSal, Managed) >= 400);
			CHECK_EQ(On(World.AsAdmin, "ir.actions.server", "unlink", {{"ids", {Goes}}}).Status, 200);
			CHECK(!HasButton(World.AsSal, std::to_string(Goes)) && HasButton(World.AsSal, Mark));

			const st_id Veiled = ServerAction(World, "tl.veiled", "box_id", {});
			const st_id OfVeiled = FLinkedWorld::View("tl.veiled", "<form><header>" + RunButton(std::to_string(Veiled)) + "</header></form>");
			CHECK(Has(FLinkedWorld::Form(World.AsAdmin, "tl.veiled", OfVeiled), "ir.actions.server"));
			CHECK(!Has(FLinkedWorld::Form(World.AsSal, "tl.veiled", OfVeiled), "ir.actions.server")); // it sets a field they do not see
		});

		Run("buttons of kept actions: a view that names none, or one of other records, is refused in words", []
		{
			const FLinkedWorld World;
			const st_id OfThings = ServerAction(World, "tl.thing", "name", {});
			const auto Refused = [&](const std::string& Inside)
			{ return On(World.AsAdmin, "ir.ui.view", "create", {{"values", {{"name", "wrong"}, {"model", "tl.box"}, {"type", "form"}, {"arch", "<form>" + Inside + "</form>"}}}}).Error(); };
			CHECK(Has(Refused(RunButton("987654")), "there is no server action '987654'"));
			CHECK(Has(Refused(RunButton("tlinked.gone")), "there is no server action 'tlinked.gone'"));
			CHECK(Has(Refused(RunButton(std::to_string(OfThings))), "for the records of 'tl.box'"));
			CHECK(Has(Refused(R"(<button type="action" name="ir.actions.report,1"/>)"), "is nothing a button runs"));
			CHECK_EQ(Refused("<field name=\"part_ids\"><list><field name=\"box_id\"/></list></field>" + RunButton("tlinked.mark")), "");
			CHECK(Has(Refused("<field name=\"part_ids\"><list>" + RunButton("tlinked.mark") + "<field name=\"box_id\"/></list></field>"), "for the records of 'tl.part'"));
			CHECK(Has(Refused(R"(<div name="button_box"><button type="action" name="ir.actions.server,tlinked.mark" counts="1"/></div>)"), "names a window by its number"));
			CHECK(Has(Refused(R"(<div name="button_box"><button type="action" name="987654" counts="1"/></div>)"), "there is no window"));
		});

		Run("counted windows: what a window shows for the record, as whoever asks, and nothing for one that is wrong or not theirs", []
		{
			const FLinkedWorld World;
			FLinkedWorld::Things("box_id", World.Box, 2);
			FLinkedWorld::Things("box_id", World.Inner, 1);
			FLinkedWorld::Things("other_box_id", World.Box, 1);
			FLinkedWorld::Things("box_id", World.Box, 1, "hidden"); // kept from them by a record rule
			FJsonDoc Made = FJsonDoc::array();
			for (const char* Domain : {"[('box_id', 'in', active_ids), ('name', '!=', 'active_id')]", "[('create_uid', '=', uid)]", "[('box_id', '=', no_such)]", "[('no_such', '=', 1)]", "[('box_id', '=', active_id)"})
			{
				AsSystem([&](FEnv& Env)
				{
					Made.push_back(Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "Counted"}, {"res_model", "tl.thing"}, {"domain", Domain}})).Id());
					Env.Commit();
				});
			}
			const st_id OfOne = std::stoll(FLinkedWorld::IdOf("tlinked.of_one"));
			const st_id Secrets = std::stoll(FLinkedWorld::IdOf("tlinked.secrets"));
			FJsonDoc Windows = Made;
			Windows.push_back(OfOne);
			Windows.push_back(Secrets);
			Windows.push_back(987654);
			const FRemote Got = On(World.AsSal, "tl.box", "linked_counts", FJsonDoc{{"id", World.Box}, {"links", ThingsOfBox()}, {"windows", Windows}});
			CHECK_EQ(Got.Status, 200);
			const FJsonDoc Wanted{{Made.at(0).dump(), Counted(2)}, {Made.at(1).dump(), Counted(0)}, {std::to_string(OfOne), Counted(3)}};
			CHECK_EQ(Got.Body.at("windows"), Wanted);
			CHECK_EQ(Got.Body.at("counts").at("tl.thing.box_id"), Counted(3));
			CHECK_EQ(On(World.AsSal, "tl.box", "linked_counts", FJsonDoc{{"id", World.Box}, {"links", FJsonDoc::array()}, {"windows", std::vector<st_id>(101, OfOne)}}).Status, 400);
		});
	}

	void ServerLinkedButtonsTestsEach()
	{
		WhichButtons();
		CountTests();
		KeptActionTests();
	}
} // namespace

extern const FArea ServerLinkedButtonsTests;
constinit const FArea ServerLinkedButtonsTests("smart buttons", {&AppTlinked}, ServerLinkedButtonsTestsEach);
