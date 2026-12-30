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
	    .Field("t_part_id", Many2one("res.partner").Groups(Kept))
	    .Field("t_after_ids", Many2many("res.partner").Relation("t_named_rel", "after_id", "before_id").Groups(Kept))
	    .Field("t_before_ids", Many2many("res.partner").Relation("t_named_rel", "before_id", "after_id").Groups(Kept));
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
