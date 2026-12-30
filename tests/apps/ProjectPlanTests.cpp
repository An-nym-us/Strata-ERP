// The first plan of tasks and projects: noted by the server when a record first has both its dates, left alone by every
// later move, taken anew by a button; and what a Gantt chart asks when several records move at once.
#include "worlds/ProjectWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <string>
#include <tuple>
#include <vector>

using namespace Strata;

static constexpr TMethod<void()> PlanAnew{"action_plan_anew"};

namespace
{
	// A moment, or a day, as text; "-" for none.
	std::string DateText(const FValue& Value, bool bDay = false)
	{
		if (Value.IsNull())
		{
			return "-";
		}
		return bDay ? Value.AsDate().ToString() : Value.AsDatetime().ToString();
	}
	// The first plan of a record as "begin / end".
	std::string FirstPlan(const FEnv& Env, const char* Model, st_id Id)
	{
		const FRecordset Record = Env[Model].Browse({Id}).Sudo();
		const bool bTask = std::string_view(Model) == "project.task";
		return DateText(Record.Get(bTask ? "first_date_begin" : "first_date_start"), !bTask) + " / " + DateText(Record.Get(bTask ? "first_date_deadline" : "first_date"), !bTask);
	}
	std::string FirstOf(st_id Task)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = FirstPlan(Env, "project.task", Task); });
		return Out;
	}
	// Who changed a record last, and when, as "7 at 1000000" (microseconds).
	std::string LastChange(const char* Model, st_id Id)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Record = Env[Model].Browse({Id});
			Out = std::to_string(Record.Get("write_uid").AsInt()) + " at " + std::to_string(Record.Get("write_date").AsDatetime().Micros);
		});
		return Out;
	}
	// Ann changed these last.
	void ChangedByAnn(const FProjectWorld& World, const char* Model, const std::vector<st_id>& Ids)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(World.Ann);
		const FEnv Env(Handle.get());
		Base::Write(Env[Model].Browse(Ids), Env.Vals({{"name", "as Ann called it"}}));
		Env.Commit();
	}
} // namespace
static const char* const NoPlan = "- / -";

namespace
{
	void KeptTests()
	{
		Run("first plan: noted once a task has both its dates, and left alone by later moves", [&]
		{
			const FProjectWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Tasks = Env["project.task"];
				const FRecordset Task = Tasks.Browse({World.OpenTask});
				const auto First = [&](const FRecordset& Of)
				{ return FirstPlan(Env, "project.task", Of.Id()); };
				Base::Write(Task, Env.Vals({{"planned_date_begin", "2026-03-02 08:00:00"}}));
				CHECK_EQ(First(Task), std::string(NoPlan)); // one date is no plan
				Base::Write(Task, Env.Vals({{"date_deadline", "2026-03-04 16:00:00"}}));
				CHECK_EQ(First(Task), std::string("2026-03-02 08:00:00 / 2026-03-04 16:00:00"));
				Base::Write(Task, Env.Vals({{"planned_date_begin", "2026-03-09 08:00:00"}, {"date_deadline", "2026-03-11 16:00:00"}}));
				Base::Write(Task, Env.Vals({{"date_deadline", FValue()}}));
				Base::Write(Task, Env.Vals({{"date_deadline", "2026-03-12 16:00:00"}}));
				CHECK_EQ(First(Task), std::string("2026-03-02 08:00:00 / 2026-03-04 16:00:00"));
				// The other way round, and several at once: each by itself.
				Base::Write(Tasks.Browse({World.ClosedTask}), Env.Vals({{"date_deadline", "2026-04-02 10:00:00"}}));
				Base::Write(Tasks.Browse({World.OpenTask, World.ClosedTask, World.BensTask}), Env.Vals({{"planned_date_begin", "2026-04-01 10:00:00"}}));
				CHECK_EQ(First(Task), std::string("2026-03-02 08:00:00 / 2026-03-04 16:00:00"));
				CHECK_EQ(First(Tasks.Browse({World.ClosedTask})), std::string("2026-04-01 10:00:00 / 2026-04-02 10:00:00"));
				CHECK_EQ(First(Tasks.Browse({World.BensTask})), std::string(NoPlan));
				// A new one with both dates has it from the start; its copy has its own, not the old one.
				const FRecordset Made = Base::Create(Tasks, Env.Vals({{"name", "made"}, {"planned_date_begin", "2026-05-01 08:00:00"}, {"date_deadline", "2026-05-02 08:00:00"}}));
				CHECK_EQ(First(Made), std::string("2026-05-01 08:00:00 / 2026-05-02 08:00:00"));
				Base::Write(Made, Env.Vals({{"planned_date_begin", "2026-05-04 08:00:00"}, {"date_deadline", "2026-05-05 08:00:00"}}));
				CHECK_EQ(First(Base::Copy(Made, Env.Vals({}))), std::string("2026-05-04 08:00:00 / 2026-05-05 08:00:00"));
				CHECK_EQ(First(Made), std::string("2026-05-01 08:00:00 / 2026-05-02 08:00:00"));
			});
		});

		Run("first plan: a project has one of its days", [&]
		{
			const FProjectWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Project = Env["project.project"].Browse({World.Open});
				const auto First = [&](const FRecordset& Of)
				{ return FirstPlan(Env, "project.project", Of.Id()); };
				Base::Write(Project, Env.Vals({{"date", "2026-03-12"}}));
				CHECK_EQ(First(Project), std::string(NoPlan));
				Base::Write(Project, Env.Vals({{"date_start", "2026-03-02"}}));
				Base::Write(Project, Env.Vals({{"date", "2026-03-19"}}));
				CHECK_EQ(First(Project), std::string("2026-03-02 / 2026-03-12"));
				CHECK_EQ(First(Base::Create(Env["project.project"], Env.Vals({{"name", "New"}, {"date_start", "2026-06-01"}, {"date", "2026-06-02"}}))), std::string("2026-06-01 / 2026-06-02"));
				const FRecordset Begun = Base::Create(Env["project.project"], Env.Vals({{"name", "Begun"}, {"date_start", "2026-07-01"}}));
				CHECK_EQ(First(Begun), std::string(NoPlan));
				Base::Write(Begun, Env.Vals({{"date", "2026-07-02"}})); // its end alone, later
				CHECK_EQ(First(Begun), std::string("2026-07-01 / 2026-07-02"));
			});
		});

		Run("first plan: from outside it is read, and set on no way", [&]
		{
			const FProjectWorld World;
			for (const auto& [Model, Id, Field, Value, Label] : std::vector<std::tuple<std::string, st_id, const char*, const char*, const char*>>{
					 {"project.task", World.OpenTask, "first_date_begin", "2026-01-01 00:00:00", "'First Planned Start' on Task"},
					 {"project.task", World.OpenTask, "first_date_deadline", "2026-01-01 00:00:00", "'First Planned End' on Task"},
					 {"project.project", World.Open, "first_date_start", "2026-01-01", "'First Planned Start' on Project"},
					 {"project.project", World.Open, "first_date", "2026-01-01", "'First Planned End' on Project"}})
			{
				const std::string Says = std::string(Label) + " is read-only: it cannot be set from outside";
				const std::string Path = "/api/models/" + Model;
				const std::string Given = std::string(R"({"name": "x", ")") + Field + "\": \"" + Value + "\"}";
				const std::string Changed = "{\"ids\": [" + std::to_string(Id) + "], \"values\": " + Given + "}";
				const std::string Made = "{\"values\": " + Given + "}";
				REFUSED(Path + "/write", Changed.c_str(), 422, Says.c_str());
				REFUSED(Path + "/create", Made.c_str(), 422, Says.c_str());
			}
		});
	}

	void AnewTests()
	{
		Run("first plan: whoever may change the project takes the dates of now, for all its tasks", [&]
		{
			const FProjectWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["project.project"].Browse({World.Open, World.Closed}), Env.Vals({{"date_start", "2026-03-01"}, {"date", "2026-03-12"}}));
				Base::Write(Env["project.project"].Browse({World.Open, World.Closed}), Env.Vals({{"date", "2026-03-19"}}));
				Base::Write(Env["project.task"].Browse({World.BensOwn}), Env.Vals({{"project_id", FValue::Ref(World.Open)}, {"active", false}}));
				const FRecordset Tasks = Env["project.task"].Browse({World.OpenTask, World.BensOwn, World.ClosedTask});
				Base::Write(Tasks, Env.Vals({{"planned_date_begin", "2026-03-02 08:00:00"}, {"date_deadline", "2026-03-03 08:00:00"}}));
				Base::Write(Tasks, Env.Vals({{"planned_date_begin", "2026-03-05 08:00:00"}, {"date_deadline", "2026-03-06 08:00:00"}}));
				Env.Commit();
			});
			const auto Press = [&](st_id Who)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Who);
				const FEnv Env(Handle.get());
				PlanAnew(Env["project.project"].Browse({World.Open}));
				Env.Commit();
			};
			ChangedByAnn(World, "project.task", {World.OpenTask});
			const std::string Before = LastChange("project.task", World.OpenTask);
			const std::string OfProject = LastChange("project.project", World.Open);
			CHECK_EQ(Before.substr(0, Before.find(' ')), std::to_string(World.Ann));
			CHECK_ACCESS("project.project", Press(World.Ann)); // invited, but not one who manages projects
			CHECK_EQ(FirstOf(World.OpenTask), std::string("2026-03-02 08:00:00 / 2026-03-03 08:00:00"));
			Press(World.Boss);
			CHECK_EQ(LastChange("project.task", World.OpenTask), Before); // the first plan stands beside the task: Ann is still who changed it last
			CHECK_EQ(LastChange("project.project", World.Open), OfProject);
			CHECK_EQ(FirstOf(World.OpenTask), std::string("2026-03-05 08:00:00 / 2026-03-06 08:00:00"));
			CHECK_EQ(FirstOf(World.BensOwn), std::string("2026-03-05 08:00:00 / 2026-03-06 08:00:00"));    // archived
			CHECK_EQ(FirstOf(World.ClosedTask), std::string("2026-03-02 08:00:00 / 2026-03-03 08:00:00")); // another project's
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(FirstPlan(Env, "project.project", World.Open), std::string("2026-03-01 / 2026-03-19"));
				CHECK_EQ(FirstPlan(Env, "project.project", World.Closed), std::string("2026-03-01 / 2026-03-12"));
				// Dates that are gone leave the first plan there was.
				Base::Write(Env["project.task"].Browse({World.OpenTask}), Env.Vals({{"date_deadline", FValue()}}));
				PlanAnew(Env["project.project"].Browse({World.Open}));
				CHECK_EQ(FirstPlan(Env, "project.task", World.OpenTask), std::string("2026-03-05 08:00:00 / 2026-03-06 08:00:00"));
			});
		});

		Run("first plan: a manager of another company cannot take it anew", [&]
		{
			const FProjectWorld World;
			st_id Stranger = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Currency = Env.Ref("base.main_company").Get("currency_id").AsInt();
				const st_id South = Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Currency)}})).Id();
				Stranger = Base::Create(Env["res.users"], Env.Vals({{"name", "stranger"}, {"login", "stranger"}, {"group_ids", FValue::Ids(Env.Ref("project.group_project_manager"))}, {"company_id", FValue::Ref(South)}, {"company_ids", FValue::Ids({South})}})).Id();
				Base::Write(Env["project.project"].Browse({World.Open}), Env.Vals({{"company_id", FValue::Ref(Env.Ref("base.main_company").Id())}, {"date_start", "2026-03-01"}, {"date", "2026-03-12"}}));
				Base::Write(Env["project.project"].Browse({World.Open}), Env.Vals({{"date", "2026-03-19"}}));
				Env.Commit();
			});
			const Host::FEnvPtr Handle = Host::NewEnvAs(Stranger);
			const FEnv Env(Handle.get());
			CHECK_ACCESS("project.project", PlanAnew(Env["project.project"].Browse({World.Open})));
			CHECK_EQ(FirstPlan(Env, "project.project", World.Open), std::string("2026-03-01 / 2026-03-12"));
		});

		Run("first plan: a database from before gets the dates of the day it is upgraded, archived records too", [&]
		{
			const std::string Where = Program().Postgres.empty() ? std::string("memory:first-plan") : FreshSchema("firstplan");
			std::string Why;
			CHECK(Start(Where) && Install({"project"}));
			st_id Task = 0;
			st_id Archived = 0;
			st_id Undated = 0;
			st_id Project = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Made = [&](const char* Name, bool bActive)
				{ return Base::Create(Env["project.task"], Env.Vals({{"name", Name}, {"active", bActive}, {"planned_date_begin", "2026-03-02 08:00:00"}, {"date_deadline", "2026-03-03 08:00:00"}})).Id(); };
				Task = Made("one", true);
				Archived = Made("archived", false);
				Undated = Base::Create(Env["project.task"], Env.Vals({{"name", "undated"}, {"date_deadline", "2026-03-03 08:00:00"}})).Id();
				Project = Base::Create(Env["project.project"], Env.Vals({{"name", "Old"}, {"date_start", "2026-03-01"}, {"date", "2026-03-12"}})).Id();
				// As it was before there were first plans.
				Base::Write(Env["project.task"].Browse({Task, Archived}), Env.Vals({{"first_date_begin", FValue()}, {"first_date_deadline", FValue()}}));
				Base::Write(Env["project.project"].Browse({Project}), Env.Vals({{"first_date_start", FValue()}, {"first_date", FValue()}}));
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "project"}}), Env.Vals({{"latest_version", "1.0"}}));
				Env.Commit();
			});
			PutRaw("project_task", Task, "write_date", FValue(FDatetimeValue{1'000'000}));
			PutRaw("project_project", Project, "write_date", FValue(FDatetimeValue{1'000'000}));
			const std::string OfTask = LastChange("project.task", Task);
			const std::string OfProject = LastChange("project.project", Project);
			CHECK(Host::Close(Why) && Host::Open(Where, Why));
			CHECK_EQ(LastChange("project.task", Task), OfTask); // the upgrade is nobody's change
			CHECK_EQ(LastChange("project.project", Project), OfProject);
			CHECK_EQ(FirstOf(Task), std::string("2026-03-02 08:00:00 / 2026-03-03 08:00:00"));
			CHECK_EQ(FirstOf(Archived), std::string("2026-03-02 08:00:00 / 2026-03-03 08:00:00"));
			CHECK_EQ(FirstOf(Undated), std::string(NoPlan));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(FirstPlan(Env, "project.project", Project), std::string("2026-03-01 / 2026-03-12")); });
		});
	}

	void ShiftTests()
	{
		Run("gantt: tasks moved together are all moved or none, and a hidden one that waits is not told of", [&]
		{
			const FProjectWorld World;
			AsSystem([&](FEnv& Env)
			{
				const auto Dates = [&](st_id Task, const char* Begin, const char* End)
				{ Base::Write(Env["project.task"].Browse({Task}), Env.Vals({{"planned_date_begin", Begin}, {"date_deadline", End}})); };
				Dates(World.OpenTask, "2026-03-02 08:00:00", "2026-03-03 08:00:00");
				Dates(World.ClosedTask, "2026-03-04 08:00:00", "2026-03-05 08:00:00");
				Base::Write(Env["project.task"].Browse({World.ClosedTask}), Env.Vals({{"depend_on_ids", FValue::Ids({World.OpenTask})}}));
				Base::Write(Env["res.users"].Browse({World.Ann, World.Ben}), Env.Vals({{"password", "their own password"}, {"must_change_password", false}}));
				Env.Commit();
			});
			const Server::FHeaders Ann = LogIn("ann", "their own password");
			const Server::FHeaders Ben = LogIn("ben", "their own password");
			const auto Waiting = [&](const Server::FHeaders& Who)
			{ return On(Who, "project.task", "search", {{"domain", ParseJsonWithIds(R"([["id", "=", #]])", {World.OpenTask})}, {"fields", {"dependent_ids"}}}).Body.at("records").at(0).at("dependent_ids"); };
			CHECK_EQ(Waiting(Ann), ParseJsonWithIds("[#]", {World.ClosedTask}));
			CHECK_EQ(Waiting(Ben), FJsonDoc::array()); // the closed project is not his: not even that something waits
			const auto Shift = [&](const Server::FHeaders& Who, const char* OpenWas)
			{
				return On(Who, "project.task", "write", ParseJsonWithIds((std::string(R"({"each": [{"id": #, "values": {"date_deadline": "2026-03-06 08:00:00"}, "was": {"date_deadline": ")") + OpenWas + R"("}}, {"id": #, "values": {"planned_date_begin": "2026-03-07 08:00:00", "date_deadline": "2026-03-08 08:00:00"}}]})").c_str(), {World.OpenTask, World.ClosedTask}));
			};
			const auto Ends = [&](st_id Task)
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{ Out = DateText(Env["project.task"].Browse({Task}).Get("date_deadline")); });
				return Out;
			};
			CHECK(Shift(Ben, "2026-03-03 08:00:00").Status >= 400); // one of the two is not his to change
			CHECK_EQ(Ends(World.OpenTask), std::string("2026-03-03 08:00:00"));
			CHECK_EQ(Shift(Ann, "2026-03-01 08:00:00").Status, 409); // moved by somebody else since the chart was drawn
			CHECK_EQ(Ends(World.ClosedTask), std::string("2026-03-05 08:00:00"));
			CHECK_EQ(Shift(Ann, "2026-03-03 08:00:00").Status, 200);
			CHECK_EQ(Ends(World.OpenTask), std::string("2026-03-06 08:00:00"));
			CHECK_EQ(Ends(World.ClosedTask), std::string("2026-03-08 08:00:00"));
			CHECK_EQ(FirstOf(World.ClosedTask), std::string("2026-03-04 08:00:00 / 2026-03-05 08:00:00"));
		});

		Run("gantt: whether what waits moves along is each person's own choice, and on until they say otherwise", [&]
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto Along = [](const Server::FHeaders& Who)
			{ return AskAs(Who, "GET", "/api/session").Body.at("settings").at("gantt_moves_waiting"); };
			CHECK_EQ(Along(Sal), FJsonDoc(true));
			CHECK_EQ(On(Sal, "res.users.settings", "call/set_values", ParseJson(R"({"args": [{"gantt_moves_waiting": false}]})")).Status, 200);
			CHECK_EQ(Along(Sal), FJsonDoc(false));
			CHECK_EQ(Along(Eva), FJsonDoc(true));
		});
	}

	void OverTests()
	{
		Run("project: all tasks closed, by its value and by a search, as the person asking sees the tasks", [&]
		{
			const FProjectWorld World;
			const auto State = [&](st_id Task, const char* To)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["project.task"].Browse({Task}), Env.Vals({{"state", To}}));
					Env.Commit();
				});
			};
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["project.project"], Env.Vals({{"name", "Empty"}}));
				const st_id Put = Base::Create(Env["project.project"], Env.Vals({{"name", "Put away"}})).Id(); // its only task is done and archived: none counts
				Base::Write(Env["project.task"].Browse({FProjectWorld::Task(Env, "put away", Put)}), Env.Vals({{"state", "1_done"}, {"active", false}}));
				Base::Write(Env["project.task"].Browse({World.BensOwn}), Env.Vals({{"project_id", FValue::Ref(World.Open)}, {"active", false}})); // archived: open, but it does not count
				Env.Commit();
			});
			// The projects found by each way to ask, which must be those whose value says so.
			const auto Over = [&](st_id Who)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Who);
				const FEnv Env(Handle.get());
				const FRecordset Projects = Env["project.project"];
				const auto Found = [&](st_op Comparison, bool bWanted)
				{ return Sorted(Base::Search(Projects, FDomain{{.Field = "all_tasks_closed", .OperatorCode = Comparison, .Value = bWanted}}).Ids()); };
				std::vector<st_id> Closed;
				std::vector<st_id> Others;
				for (const st_id Id : Sorted(Base::Search(Projects, FDomain()).Ids()))
				{
					(Projects.Browse({Id}).Get("all_tasks_closed").AsBool() ? Closed : Others).push_back(Id);
				}
				CHECK_EQ(Found(ST_EQ, true), Closed);
				CHECK_EQ(Found(ST_NE, false), Closed);
				CHECK_EQ(Found(ST_EQ, false), Others);
				CHECK_EQ(Found(ST_NE, true), Others);
				return Closed;
			};
			CHECK_EQ(Over(World.Boss), std::vector<st_id>());
			State(World.OpenTask, "1_done");
			State(World.ClosedTask, "1_canceled");
			CHECK_EQ(Over(World.Boss), std::vector<st_id>{World.Open}); // Ben's task in the closed one is open; one without tasks is not over
			State(World.BensTask, "1_done");
			CHECK_EQ(Over(World.Boss), Sorted({World.Open, World.Closed}));
			CHECK_EQ(Over(World.Ben), std::vector<st_id>{World.Open});
			AsSystem([&](FEnv& Env)
			{ CHECK_ERROR("compare it with = or !=", Base::Search(Env["project.project"], FDomain{{"all_tasks_closed", ST_GT, true}})); });
			CHECK_EQ(Post("/api/models/project.project/search", ParseJson(R"({"domain": [["all_tasks_closed", "=", false]]})")).Status, 200);
		});
	}

	void AppsProjectPlanTestsEach()
	{
		KeptTests();
		AnewTests();
		ShiftTests();
		OverTests();
	}
} // namespace

extern const FArea AppsProjectPlanTests;
constinit const FArea AppsProjectPlanTests("project plan", {}, AppsProjectPlanTestsEach);
