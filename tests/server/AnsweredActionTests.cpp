// What a method may answer with for the client to open next: which actions go through, as what, and for whom; and that a wrong
// one is a fault of its app, whose work is taken back.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

using namespace Strata;

// Methods of an order that answer with an action, each as an app might.
struct FAnsweringOrder : TModel<FAnsweringOrder>
{
	STRATA_MODEL_CLASS(FAnsweringOrder)
	static constexpr auto _inherit = "sale.order";

	FChar Kept = Char("t_kept").Groups("base.group_system"); // a field not everybody may know of

	// The action the test put in order in `note`, as the values it names: "type=ir.actions.act_url;url=/x". An "@" is this record's id.
	STRATA_METHOD("t_answer", Answer)
	FVals Answer_Implementation()
	{
		const std::string Words(Get("note").AsStr());
		Base::Write(*this, Env().Vals({{"name", "answered"}}));
		FVals Out = Env().Vals({});
		for (size_t At = 0; At < Words.size();)
		{
			const size_t End = std::min(Words.find(';', At), Words.size());
			const size_t Is = Words.find('=', At);
			const std::string Key = Words.substr(At, Is - At);
			const std::string Value = Words.substr(Is + 1, End - Is - 1);
			if (Key == "ids")
			{
				Out.Set("res_ids", FValue::Ids({Id()}));
			}
			else if (Value.starts_with('#')) // a number
			{
				Out.Set(Key, FValue(NumberAs<int64_t>(Value == "#@" ? Id() : std::stoll(Value.substr(1)))));
			}
			else
			{
				Out.Set(Key, Value == "null" ? FValue() : FValue(std::string_view(Value)));
			}
			At = End + 1;
		}
		return Out;
	}
};

STRATA_STATIC_APP(AppTanswered, "tanswered", "1.0", "sale")
{
	App.Register<FAnsweringOrder>();
}

namespace
{
	// Sal's own order with `Words` as what its method answers, and what calling it gave.
	FRemote Answered(const FLoginWorld& World, const Server::FHeaders& Who, const std::string& Words)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["sale.order"].Browse({World.Own}), Env.Vals({{"name", "before"}, {"note", FValue(std::string_view(Words))}}));
			Env.Commit();
		});
		return On(Who, "sale.order", "call/t_answer", {{"ids", {World.Own}}});
	}

	std::string OrderName(st_id Order)
	{
		std::string Got;
		AsSystem([&](FEnv& Env)
		{ Got = std::string(Env["sale.order"].Browse({Order}).Get("name").AsStr()); });
		return Got;
	}

	void AnsweredActionTests()
	{
		Run("a method's answer: an action to open goes to the client checked and whole; values of another kind are not sent (649)", []
		{
			FLoginWorld const World(true, {"sale", "thide", "tanswered"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			CHECK(Answered(World, Sal, "").Body.at("result").is_null());
			CHECK(Answered(World, Sal, "type=form;arch=x").Body.at("result").is_null());
			CHECK(Answered(World, Sal, "res_model=sale.order").Body.at("result").is_null());
			CHECK_EQ(OrderName(World.Own), "answered"); // what the method did is kept
			CHECK_EQ(Answered(World, Sal, "type=ir.actions.act_window_close").Body.at("result"), ParseJson(R"({"type": "ir.actions.act_window_close"})"));

			// A form at once, for a new record with its defaults: a field hidden from the person is left out for them alone.
			const std::string Ask = "type=ir.actions.act_window;res_model=sale.order;view_mode=form;target=new;name=Return;default_name=R1;default_t_kept=secret;view_id=#7";
			const FJsonDoc New = Answered(World, Sal, Ask).Body.at("result");
			CHECK_EQ(New["type"], "ir.actions.act_window");
			CHECK_EQ(New["name"], "Return");
			CHECK_EQ(New["res_model"], "sale.order");
			CHECK_EQ(New["target"], "new");
			CHECK_EQ(New["view_mode"], ParseJson(R"(["form"])"));
			CHECK_EQ(New["views"], ParseJson(R"([[7, "form"]])"));
			CHECK_EQ(New["defaults"], ParseJson(R"({"default_name": "R1"})"));
			CHECK(New["id"].is_null() && New["res_id"].is_null() && New["res_ids"].is_null());
			CHECK_EQ(New["domain"], FJsonDoc::array());
			CHECK_EQ(New["context"], FJsonDoc::object());
			CHECK_EQ(Answered(World, Admin, Ask).Body.at("result").at("defaults"), ParseJson(R"({"default_name": "R1", "default_t_kept": "secret"})"));

			// The record it names, the records it names, and what is left out: the model's name, its list, in place of the screen.
			CHECK_EQ(Answered(World, Sal, "type=ir.actions.act_window;res_model=sale.order;view_mode=form;res_id=#@").Body.at("result").at("res_id"), World.Own);
			const FJsonDoc Bare = Answered(World, Sal, "type=ir.actions.act_window;res_model=sale.order;ids=;view_id=#9;res_id=null").Body.at("result");
			CHECK_EQ(Bare["res_ids"], IdList({World.Own}));
			CHECK_EQ(Bare["views"], ParseJson(R"([[9, "list"], [null, "form"]])"));
			CHECK_EQ(Bare["target"], "current");
			CHECK(Bare["name"].is_string() && Bare["name"] != FJsonDoc("") && Bare["res_id"].is_null());
			CHECK_EQ(Bare["said"], FJsonDoc({{"name", Bare["name"]}, {"view_mode", Bare["view_mode"]}, {"views", Bare["views"]}})); // there is no action to read them from

			CHECK_EQ(Answered(World, Sal, "type=ir.actions.act_url;url=/a/1").Body.at("result"), ParseJson(R"({"type": "ir.actions.act_url", "url": "/a/1", "target": "new"})"));
			for (const char* Target : {"new", "self", "download"})
			{
				CHECK_EQ(Answered(World, Sal, std::string("type=ir.actions.act_url;name=Go;url=https://strata.example/x;target=") + Target).Body.at("result").at("target"), Target);
			}
		});
		Run("a method's answer: a kept window action with what the method says in its place, from a server action too (649)", []
		{
			FLoginWorld World(true, {"sale", "thide", "tanswered"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			st_id Kept = 0;
			st_id Hidden = 0;
			st_id Abstract = 0;
			st_id Kindless = 0;
			st_id Orders = 0;
			AsSystem([&](FEnv& Env)
			{
				Orders = Env.Ref("sale.model_sale_order").Id();
				Kept = Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "Kept"}, {"res_model", "sale.order"}, {"view_mode", "kanban,list"}, {"context", "{'default_name': 'K'}"}, {"target", "new"}, {"domain", "[('id', '>', 0)]"}})).Id();
				Abstract = Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "No records"}, {"res_model", "mail.thread"}})).Id();
				Kindless = Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "No kinds"}, {"res_model", "sale.order"}, {"view_mode", ","}})).Id();
				Hidden = Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "Hidden"}, {"res_model", "ir.actions.server"}})).Id();
				Env.Commit();
			});
			const std::string Start = "type=ir.actions.act_window;id=#";
			const FJsonDoc Own = Answered(World, Sal, Start + std::to_string(Kept)).Body.at("result");
			FJsonDoc Same = AskAs(Sal, "GET", "/api/actions/" + std::to_string(Kept)).Body;
			Same["defaults"] = FJsonDoc::object();
			Same["res_ids"] = nullptr;
			Same["said"] = FJsonDoc::object(); // nothing in place of its own
			CHECK_EQ(Own, Same);
			const FJsonDoc Changed = Answered(World, Sal, Start + std::to_string(Kept) + ";name=Mine;view_mode=form;target=current;default_name=M;res_id=#5").Body.at("result");
			CHECK(Changed["name"] == "Mine" && Changed["target"] == "current" && Changed["res_id"] == 5 && Changed["id"] == Kept);
			CHECK_EQ(Changed["views"], ParseJson(R"([[null, "form"]])"));
			CHECK_EQ(Changed["defaults"], ParseJson(R"({"default_name": "M"})"));
			CHECK_EQ(Changed["domain"], Same["domain"]);
			CHECK_EQ(Changed["said"], ParseJson(R"({"name": "Mine", "view_mode": ["form"], "views": [[null, "form"]]})"));
			CHECK_EQ(Answered(World, Sal, Start + std::to_string(Kept) + ";view_id=#7").Body.at("result").at("said"), ParseJson(R"({"views": [[7, "kanban"], [null, "list"]]})"));

			// What opens a model the person may not read is nothing for them, as one that is gone: named by its id or by its model.
			CHECK_EQ(On(Sal, "ir.actions.server", "search").Status, 404);
			for (const std::string& Words : {Start + std::to_string(Hidden), Start + "987654", std::string("type=ir.actions.act_window;res_model=ir.actions.server")})
			{
				const FRemote Got = Answered(World, Sal, Words);
				CHECK_EQ(Got.Status, 200);
				CHECK_EQ(Got.Body, ParseJson(R"({"result": null})"));
			}
			CHECK_EQ(Answered(World, Admin, Start + std::to_string(Hidden)).Body.at("result").at("res_model"), "ir.actions.server");
			// A screen of a model that only others build on opens (Settings is one), but no record of it does; an action without kinds of view has no first one.
			CHECK_EQ(Answered(World, Admin, Start + std::to_string(Abstract)).Body.at("result").at("res_model"), "mail.thread");
			CHECK_EQ(AskAs(Admin, "GET", "/api/actions/" + std::to_string(Abstract)).Status, 200);
			CHECK_EQ(On(Admin, "mail.thread", "read", FJsonDoc{{"ids", {1}}}).Status, 422);
			CHECK_EQ(Answered(World, Sal, Start + std::to_string(Kindless) + ";view_id=#7").Body.at("result").at("views"), FJsonDoc::array());

			// A server action that calls the method passes its answer on.
			const st_id Runs = On(Admin, "ir.actions.server", "create", {{"values", {{"name", "Ask"}, {"model_id", Orders}, {"state", "method"}, {"method", "t_answer"}}}}).Body.value("id", st_id{0});
			Answered(World, Sal, Start + std::to_string(Kept) + ";name=From a menu");
			CHECK_EQ(On(Sal, "sale.order", "run_action", {{"action", Runs}, {"ids", {World.Own}}}).Body.at("result").at("name"), "From a menu");
			// Values a method of every model gives are a record's own, whatever they are called.
			CHECK(On(Admin, "ir.actions.act_window", "call/default_get").Body.at("result").is_null());
		});
		Run("a method's answer: a wrong action is the app's fault, says so to the operator alone, and nothing of the method stays (649)", []
		{
			FLoginWorld const World(true, {"sale", "thide", "tanswered"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const std::string Window = "type=ir.actions.act_window;res_model=sale.order;";
			const std::string Address = "type=ir.actions.act_url;";
			for (const std::string& Wrong : {
					 Window + "context=x", Window + "domain=x", Window + "views=x", Window + "url=/x", // keys it does not have
					 Window + "id=#1", Window + "target=main", Window + "name=#5", Window + "res_id=five", Window + "res_id=#0", Window + "view_id=x", Window + "res_ids=x", Window + "default_no_such=1",
					 std::string("type=ir.actions.act_window"), std::string("type=ir.actions.act_window;res_model=t.no_such"), std::string("type=ir.actions.act_window;res_model=mail.thread;default_message_ids=x"), std::string("type=ir.actions.act_window;id=x"),
					 Address + "url=javascript:alert(1)", Address + "url=//elsewhere.example", Address, Address + "url=/x;target=current", Address + "url=/x;res_id=#1", Address + "url=/x;default_name=x",
					 std::string("type=ir.actions.act_window_close;name=x"), std::string("type=ir.actions.act_window_close;default_name=x"),
					 std::string("type=ir.actions.server;id=#1"), std::string("type=ir.actions.client;tag=reload"), std::string("type=ir.actions.")})
			{
				const FRemote Got = Answered(World, Sal, Wrong);
				CHECK_EQ(Got.Status, 500);
				CHECK_EQ(Got.Error(), "the server could not carry out the request");
				CHECK_EQ(OrderName(World.Own), "before");
			}
		});
	}
} // namespace

extern const FArea ServerAnsweredActionTests;
constinit const FArea ServerAnsweredActionTests("answered actions", {&AppTanswered}, AnsweredActionTests);
