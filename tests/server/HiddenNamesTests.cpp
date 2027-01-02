// The names of fields that are not there for somebody, in the attributes of a screen that name one: where a calendar's records
// begin, what colors a board, what a tile counts (ROADMAP 1085). Conditions are WireTests.cpp's.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <map>
#include <string>

using namespace Strata;

// Fields of a contact kept for the sales roles, one of each kind a screen can be told to use.
STRATA_STATIC_APP(AppTnamed, "tnamed", "1.0", "sale")
{
	constexpr const char* Kept = "sale.group_sale_salesman";
	App.Extend("res.partner")
		.Field("t_from", Datetime().Groups(Kept))
		.Field("t_until", Datetime().Groups(Kept))
		.Field("t_hours", Float().Groups(Kept))
		.Field("t_whole", Boolean().Groups(Kept))
		.Field("t_shade", Integer().Groups(Kept))
		.Field("t_done", Integer()) // for everybody, beside how much there is to do
		.Field("t_part_id", Many2one("res.partner").Groups(Kept))
		.Field("t_parts", One2many("res.partner", "t_part_id")) // for everybody, though what leads back is not
		.Field("t_near_id", Many2one("res.country").Domain("[('t_rating', '>', t_shade), ('t_hours', '>', id)]"))
		.Field("t_order_id", Many2one("sale.order")) // for everybody, though the orders are not
		.Field("t_after_ids", Many2many("res.partner").Relation("t_named_rel", "after_id", "before_id").Groups(Kept))
		.Field("t_before_ids", Many2many("res.partner").Relation("t_named_rel", "before_id", "after_id").Groups(Kept));
	App.Extend("res.country")
		.Field("t_rating", Integer().Groups(Kept)) // no contact has a field of that name
		.Field("t_hours", Float());                // and this one is for everybody, unlike a contact's
}

namespace
{
	// A screen of contacts of each kind, as the server sends it to somebody.
	struct FNamedWorld : FLoginWorld
	{
		std::map<std::string, st_id> Views{};
		st_id Countries = 0, Contacts = 0;

		FNamedWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "tnamed"})
		{
			AsSystem([&](FEnv& Env)
			{
				const auto MakeWindow = [&](const char* Model)
				{ return Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "Counted"}, {"res_model", Model}})).Id(); };
				Countries = MakeWindow("res.country");
				Contacts = MakeWindow("res.partner");
				Env.Commit();
			});
		}
		FNamedWorld(const FNamedWorld&) = delete;
		FNamedWorld& operator=(const FNamedWorld&) = delete;
		FNamedWorld(FNamedWorld&&) = delete;
		FNamedWorld& operator=(FNamedWorld&&) = delete;
		~FNamedWorld() = default;
		void Draw(const char* Type, const std::string& Arch)
		{
			AsSystem([&](FEnv& Env)
			{
				Views[Type] = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "names"}, {"model", "res.partner"}, {"type", Type}, {"priority", 99}, {"arch_db", Env.Hold(Arch)}})).Id();
				Env.Commit();
			});
		}
		[[nodiscard]] std::string SentTo(const Server::FHeaders& Who, const char* Type) const
		{
			const FRemote Got = On(Who, "res.partner", "get_views", ParseJsonWithIds((std::string(R"({"views": [[#, ")") + Type + R"("]]})").c_str(), {Views.at(Type)}));
			return Got.Body.at("views").at(Type).at("arch").get<std::string>();
		}
	};

	void ServerHiddenNamesTestsEach()
	{
		Run("hidden names: a screen says no name of a field that is not there for whoever gets it, and all of them to who has it", []
		{
			FNamedWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const std::string Calendar = R"(<calendar date_start="create_date" date_stop="t_until" date_delay="t_hours" all_day="t_whole" color="t_shade" mode="week">)";
			const std::string Gantt = R"(<gantt date_start="t_from" date_stop="write_date" default_group_by="t_part_id, type" color="t_part_id" progress="t_hours" dependency_field="t_after_ids" dependency_inverted_field="t_before_ids" whole_field="t_part_id" done_field="t_until" first_date_start="t_from" first_date_stop="t_until">)";
			const std::string List = R"(<list default_order="t_shade desc, name desc,id">)";
			World.Draw("calendar", Calendar + R"(<field name="name"/></calendar>)");
			World.Draw("gantt", Gantt + R"(<field name="name"/></gantt>)");
			World.Draw("list", List + R"(<field name="name" color="3"/></list>)");
			CHECK(Has(World.SentTo(Eva, "calendar"), R"(<calendar date_start="create_date" mode="week">)"));
			CHECK(Has(World.SentTo(Eva, "gantt"), R"(<gantt date_stop="write_date" default_group_by="type">)"));
			CHECK(Has(World.SentTo(Eva, "list"), R"(<list default_order="name desc, id">)") && Has(World.SentTo(Eva, "list"), R"(color="3")"));
			CHECK(Has(World.SentTo(Sal, "calendar"), Calendar));
			CHECK(Has(World.SentTo(Sal, "gantt"), Gantt));
			CHECK(Has(World.SentTo(Sal, "list"), List));
		});
		Run("hidden names: what a link offers, gives or opens is of the records it leads to, and so are the names in it (1110)", []
		{
			FNamedWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const std::string Offered = R"(<field name="country_id" domain="[('t_rating', '=', 41), ('t_hours', '=', t_hours)]" context="{'default_t_rating': 42, 'default_t_hours': 1, 'by': 't_rating', 'of': 't_shade'}"/>)";
			const std::string Through = R"(<field name="parent_id" domain="[('country_id.t_rating', '=', 43), ('t_hours', '=', 5)]"/>)";
			const std::string Opens = R"(<button name=")" + std::to_string(World.Countries) + R"(" type="action" string="Open" options="{'count': 't_rating'}" context="{'search_default_t_rating': 44, 'default_t_hours': 2}"/>)";
			World.Draw("form", "<form>" + Opens + Offered + Through + R"(<field name="name"/></form>)");
			const std::string Seen = World.SentTo(Eva, "form");
			CHECK(!Has(Seen, "t_rating") && !Has(Seen, "t_shade"));
			CHECK(Has(Seen, R"(domain="[('', '=', 41), ('t_hours', '=', None)]" context="{'': 42, 'default_t_hours': 1, 'by': '', 'of': ''}")"));
			CHECK(Has(Seen, R"(domain="[('', '=', 43), ('', '=', 5)]")") && Has(Seen, R"(context="{'': 44, 'default_t_hours': 2}")"));
			const std::string All = World.SentTo(Sal, "form");
			CHECK(Has(All, "[('t_rating', '=', 41), ('t_hours', '=', t_hours)]") && Has(All, "'default_t_rating': 42") && Has(All, "'country_id.t_rating', '=', 43") && Has(All, "'search_default_t_rating': 44"));
			// after an "any" the fields are of the records its field leads to, however deep; and so they are after that again
			const std::string Any = R"(<field name="parent_id" domain="['|', ('country_id', 'any', [('t_rating', '=', 45), ('name', '=', 't_rating')]), ('name', '=', 'x')]")";
			const std::string Deep = R"( context="{'narrow': [('country_id', 'not any', [('t_rating', '=', 46)])]}"/>)";
			World.Draw("form", "<form>" + Any + Deep + "</form>");
			CHECK(Has(World.SentTo(Eva, "form"), R"(domain="['|', ('country_id', 'any', [('', '=', 45), ('name', '=', 't_rating')]), ('name', '=', 'x')]" context="{'narrow': [('country_id', 'not any', [('', '=', 46)])]}")"));
			CHECK(Has(World.SentTo(Sal, "form"), Any + Deep.substr(0, 30)));
			// what is left of the condition finds nothing: it is refused, and never offers every country
			CHECK(On(Eva, "res.country", "search", FJsonDoc::parse(R"({"domain": [["", "=", 41]]})")).Status >= 400);
		});
		Run("hidden names: of what stands inside a list of records in a screen only its own lists, forms and boards are sent (601)", []
		{
			FNamedWorld World;
			World.Draw("form", R"(<form><field name="t_parts"><list><field name="name"/></list><control groups="base.group_system"><field name="t_shade"/></control><field name="t_hours"/></field></form>)");
			for (const Server::FHeaders& Who : {LogIn("sal", SalPw), LogIn("eva", EvaPw)})
			{
				const std::string Sent = World.SentTo(Who, "form");
				CHECK(Has(Sent, R"(<list><field name="name"/></list></field>)"));
				CHECK(!Has(Sent, "group_system") && !Has(Sent, "control") && !Has(Sent, "t_shade") && !Has(Sent, "t_hours"));
			}
		});
		Run("hidden names: what a view asks beside the app of what a link offers goes whole for whoever lacks a field in it, and names fields of the linked records (1111)", []
		{
			FNamedWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto Drawn = [](const std::string& Field, const std::string& Limit)
			{ return "<field name=\"" + Field + R"(" domain="[('id', '&gt;', 1)]" and_domain=")" + Limit + "\"/>"; };
			const std::string Hidden = "[('t_rating', '=', 41)]";
			const std::string Below = "['|', ('name', '=', 'x'), ('country_id.t_rating', '=', 42)]";
			const std::string Within = "[('country_id', 'any', [('t_rating', '=', 43)])]";
			const std::string Shown = "[('name', '=', 't_rating'), ('country_id', 'any', [('name', '=', 'y')])]"; // a value names no field
			const auto Screen = [&](const std::string& Fields)
			{ World.Draw("form", "<form>" + Fields + "</form>"); };
			Screen(Drawn("country_id", Hidden) + Drawn("parent_id", Below));
			const std::string Seen = World.SentTo(Eva, "form");
			CHECK(!Has(Seen, "and_domain") && !Has(Seen, "t_rating") && Has(Seen, "('id', '>', 1)"));
			CHECK(Has(World.SentTo(Sal, "form"), Hidden) && Has(World.SentTo(Sal, "form"), Below));
			Screen(Drawn("parent_id", Within));
			CHECK(!Has(World.SentTo(Eva, "form"), "and_domain") && Has(World.SentTo(Sal, "form"), Within));
			Screen(Drawn("parent_id", Shown));
			CHECK(Has(World.SentTo(Eva, "form"), Shown));
			CHECK_ERROR("'type' is no field of 'res.country'", Screen(Drawn("country_id", "[('type', '=', 'x')]")));
			CHECK_ERROR("'country_id.type' is no field of 'res.partner'", Screen(Drawn("parent_id", "[('country_id.type', '=', 'x')]")));
			CHECK_ERROR("'name.type' is no field", Screen(Drawn("parent_id", "[('name.type', '=', 'x')]")));
			CHECK_ERROR("'type' is no field of 'res.country'", Screen(Drawn("parent_id", "[('country_id', 'not any', [('type', '=', 'x')])]")));
			CHECK_ERROR("for a field that links to other records", Screen(Drawn("name", Shown)));
			CHECK_ERROR("with plain values", Screen(Drawn("parent_id", "[('name', '=', name)]")));
			CHECK_ERROR("with plain values", Screen(Drawn("parent_id", "{'name': 1}")));
			CHECK_ERROR("is a list of conditions", Screen(Drawn("parent_id", "[('name', '=')]")));
			CHECK_ERROR("is a list of conditions", Screen(Drawn("parent_id", "[1]")));
		});
		Run("hidden names: a field that the options of another one name is named to nobody who may not see it, also where that one is a link", []
		{
			FNamedWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			World.Draw("form", R"(<form><field name="name" options="{'placeholder_field': 't_shade'}"/><field name="country_id" options="{'placeholder_field': 't_shade', 'no_open': True}"/><field name="email" options="{'placeholder_field': 'phone', 'fields': ['t_rating', 'country_id.t_rating']}"/><field name="create_date" options="{'end_date_field': 't_until'}"/><field name="t_done" options="{'max_value': 't_hours'}"/></form>)");
			const std::string Seen = World.SentTo(Eva, "form");
			CHECK(!Has(Seen, "t_shade") && !Has(Seen, "t_until") && !Has(Seen, "t_hours") && !Has(Seen, "country_id.t_rating") && Has(Seen, "'no_open': True") && Has(Seen, "'placeholder_field': 'phone'"));
			const std::string All = World.SentTo(Sal, "form");
			CHECK(Has(All, R"(options="{'placeholder_field': 't_shade'}")") && Has(All, R"(options="{'placeholder_field': 't_shade', 'no_open': True}")") && Has(All, R"(options="{'end_date_field': 't_until'}")") && Has(All, R"(options="{'max_value': 't_hours'}")"));
		});
		Run("hidden names: what a link may choose from is described without the names of fields that are not there for whoever asks (1133)", []
		{
			const FNamedWorld World;
			const auto DomainFor = [](const Server::FHeaders& Who)
			{
				const FRemote Got = On(Who, "res.partner", "fields_get");
				for (const FJsonDoc& Field : Got.Body.at("fields"))
				{
					if (Field.at("name") == "t_near_id")
					{
						return Field.at("domain").get<std::string>();
					}
				}
				return std::string("the field is missing");
			};
			CHECK_EQ(DomainFor(LogIn("sal", SalPw)), "[('t_rating', '>', t_shade), ('t_hours', '>', id)]");
			CHECK_EQ(DomainFor(LogIn("eva", EvaPw)), "[('', '>', None), ('t_hours', '>', id)]"); // hidden on contacts, a country's t_hours is for everybody
		});
		Run("hidden names: a view of another model is answered for as one that is not there, by its number too (507)", []
		{
			const FNamedWorld World;
			st_id OfRoles = 0;
			AsSystem([&](FEnv& Env)
			{
				OfRoles = Base::Create(Env["ir.ui.view"], Env.Vals({{"name", "told to nobody"}, {"model", "res.groups"}, {"type", "form"}, {"priority", 99}, {"arch_db", R"(<form><field name="name"/></form>)"}})).Id();
				Env.Commit();
			});
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto Told = [&](st_id View)
			{
				const FRemote Got = On(Eva, "res.partner", "get_views", ParseJsonWithIds(R"({"views": [[#, "form"]]})", {View}));
				CHECK_EQ(Got.Status, 422);
				std::string Words = Got.Body.at("error").at("message").get<std::string>();
				const std::string Number = std::to_string(View);
				const size_t At = Words.find(Number);
				CHECK(At != std::string::npos);
				return At == std::string::npos ? Words : Words.erase(At, Number.size());
			};
			const std::string Missing = Told(st_id{987654321});
			CHECK_EQ(Missing, std::string("there is no view of res.partner with id "));
			CHECK_EQ(Told(OfRoles), Missing);
		});
		Run("hidden names: a search through a link to records nobody but others may read says the same of a field they have and of one they do not (600)", []
		{
			const FNamedWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Asked = [](const Server::FHeaders& Who, const char* Condition)
			{ return On(Who, "res.partner", "search", FJsonDoc{{"domain", FJsonDoc::array({FJsonDoc::parse(Condition)})}}); };
			CHECK_EQ(Asked(Sal, R"(["t_order_id.state", "=", "sale"])").Status, 200);
			CHECK_EQ(Asked(Sal, R"(["t_order_id.no_such", "=", "sale"])").Status, 400);
			const FRemote Real = Asked(Eva, R"(["t_order_id.state", "=", "sale"])");
			CHECK_EQ(Real.Status, 403);
			for (const char* Condition : {R"(["t_order_id.no_such", "=", "sale"])", R"(["t_order_id", "any", [["state", "=", "sale"]]])", R"(["t_order_id", "any", [["no_such", "=", "sale"]]])"})
			{
				const FRemote Got = Asked(Eva, Condition);
				CHECK_EQ(Got.Status, 403);
				CHECK_EQ(Got.Body.at("error").at("message"), Real.Body.at("error").at("message"));
			}
		});
		Run("hidden names: a list says what leads back to its record only to whoever may see that field (653)", []
		{
			const FNamedWorld World;
			const auto OfList = [](const Server::FHeaders& Who)
			{
				const FRemote Got = AskAs(Who, "GET", "/api/models/res.partner");
				for (const FJsonDoc& Field : Got.Body.at("fields"))
				{
					if (Field.at("name") == "t_parts")
					{
						return Field;
					}
				}
				return FJsonDoc::object();
			};
			CHECK_EQ(OfList(LogIn("sal", SalPw)).at("inverse"), "t_part_id");
			const FJsonDoc Seen = OfList(LogIn("eva", EvaPw));
			CHECK(Seen.at("model") == "res.partner" && !Seen.contains("inverse"));
		});
		Run("hidden names: what counts or prints by a field that is not there for somebody goes whole", []
		{
			FNamedWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto Tile = [](st_id Window, const std::string& Rest)
			{ return R"(<tile string="T" action=")" + std::to_string(Window) + R"(" )" + Rest + "/>"; };
			const std::string OfCountry = Tile(World.Countries, R"(domain="[('t_shade', '=', 1)]")"); // countries have no such field: it tells of none
			const std::string OfName = Tile(World.Contacts, R"(domain="[('name', '=', 'x')]")");
			const std::string Hidden = Tile(World.Contacts, R"(domain="[('t_shade', '=', 2)]")") + Tile(World.Contacts, R"(of="[('t_shade', '=', 3)]")") + Tile(World.Contacts, R"(measure="t_hours:sum")") + Tile(st_id{999999}, "");
			const auto Sent = [](const std::string& Drawn, const std::string& Condition)
			{ return Drawn.substr(0, Drawn.size() - 2) + R"( domain-json=")" + Condition + R"("/>)"; }; // the server writes its condition out for the client
			World.Draw("kanban", R"(<kanban default_group_by="t_from:month" highlight_color="t_shade"><tiles>)" + OfCountry + Hidden + OfName + R"(</tiles><progressbar field="t_shade" colors="{}"/><progressbar field="type" sum_field="t_hours" colors="{}"/><field name="name"/></kanban>)");
			World.Draw("list", R"(<list><header><button name="7" type="print" string="All" records="t_after_ids"/><button name="7" type="print" string="Own"/></header><field name="name"/></list>)");
			CHECK_EQ(World.SentTo(Eva, "kanban"), "<kanban><tiles>" + Sent(OfCountry, R"([[&quot;t_shade&quot;,&quot;=&quot;,1]])") + Sent(OfName, R"([[&quot;name&quot;,&quot;=&quot;,&quot;x&quot;]])") + R"(</tiles><progressbar field="type" colors="{}"/><field name="name"/></kanban>)");
			CHECK(!Has(World.SentTo(Eva, "list"), "All") && Has(World.SentTo(Eva, "list"), "Own"));
			const std::string All = World.SentTo(Sal, "kanban");
			CHECK(Has(All, R"(default_group_by="t_from:month" highlight_color="t_shade")") && Has(All, "'t_shade', '=', 2") && Has(All, "'t_shade', '=', 3") && Has(All, R"(measure="t_hours:sum")"));
			CHECK(Has(All, R"(<progressbar field="t_shade")") && Has(All, R"(sum_field="t_hours")") && !Has(All, "999999"));
			CHECK(Has(World.SentTo(Sal, "list"), R"(records="t_after_ids")"));
		});
	}
} // namespace

extern const FArea ServerHiddenNamesTests;
constinit const FArea ServerHiddenNamesTests("hidden names", {&AppTnamed}, ServerHiddenNamesTestsEach);
