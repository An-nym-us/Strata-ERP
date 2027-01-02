// The project_demo app, whole in one file: five sample projects with some two hundred tasks, made
// when it is set up, and fill_tasks(), which adds as many made-up tasks as one asks for:
//
//   POST /api/models/project.project/call/fill_tasks {"ids": [1], "args": [1000000]}
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <project/Project.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

namespace
{
	constexpr std::array<std::string_view, 12> Deeds{{"Draw", "Review", "Order", "Test", "Plan", "Measure", "Paint", "Replace", "Document", "Agree on", "Clean up", "Install"}};
	constexpr std::array<std::string_view, 14> Things{{"the entrance", "the cable plan", "spare parts", "the control panel", "the safety notes", "the roof beams", "the new website", "the price list",
	                                                   "the loading dock", "the training day", "the welding jig", "the paint line", "the customer survey", "the conveyor"}};

	// Makes tasks up, always the same ones for the same start, so that a test can say what is there.
	class FMaker
	{
	public:
		FMaker(const FRecordset& InProject, uint32_t Start)
			: Project(InProject), Dice(Start), Stages(InProject.Related("type_ids")), People(Base::Search(InProject.Env()["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_LIKE, .Value = "sample."}})), Tags(Base::Search(InProject.Env()["project.tags"], FDomain()))
		{
		}

		// One task: where it stands, whose it is and when it runs. Early stages hold more of them.
		FVals Task()
		{
			FVals Vals = Project.Env().Vals();
			Vals.Set("name", std::string(OneOf(Deeds)) + " " + std::string(OneOf(Things)));
			Vals.Set("project_id", FValue::Ref(Project.Id()));
			Vals.Set("priority", SomePriority());
			Vals.Set("allocated_hours", (static_cast<double>(RandomBelow(40)) + 1) / 2);
			const uint32_t At = Stages.IsEmpty() ? 0 : std::min(RandomBelow(Stages.Num()), RandomBelow(Stages.Num() + 1));
			const bool bLast = !Stages.IsEmpty() && At + 1 >= Stages.Num();
			if (!Stages.IsEmpty())
			{
				Vals.Set("stage_id", FValue::Ref(Stages.Id(At)));
			}
			Vals.Set("state", bLast ? Project::Done : SomeOpenState());
			// Every other one takes some hours of a working day, the rest some days.
			const int64_t Days = NumberAs<int64_t>(RandomBelow(60)) - (bLast ? 70 : 15);
			const int64_t Hours = RandomBelow(2) == 0 ? 1 + NumberAs<int64_t>(RandomBelow(5)) : 24 * (1 + NumberAs<int64_t>(RandomBelow(9)));
			const FDateValue Day = FDateValue::Today() + Days;
			const FDatetimeValue Begin = FDatetimeValue{Day.Days * 86400 * 1000000}.AddSeconds(((static_cast<double>(RandomBelow(7)) + 13) * 3600) + (static_cast<double>(RandomBelow(4)) * 900));
			Vals.Set("planned_date_begin", Begin);
			Vals.Set("date_deadline", Begin.AddSeconds(static_cast<double>(Hours) * 3600));
			if (!People.IsEmpty())
			{
				Vals.Set("user_ids", FValue::Ids(People[RandomBelow(People.Num())]));
			}
			if (!Tags.IsEmpty() && RandomBelow(2) == 0)
			{
				Vals.Set("tag_ids", FValue::Ids(Tags[RandomBelow(Tags.Num())]));
			}
			return Vals;
		}

	private:
		uint32_t RandomBelow(uint32_t Sides)
		{
			return Sides < 2 ? 0 : NumberAs<uint32_t>(Dice() % Sides);
		}
		std::string_view SomePriority()
		{
			if (RandomBelow(8) == 0)
			{
				return "3";
			}
			if (RandomBelow(4) == 0)
			{
				return "1";
			}
			return "0";
		}
		std::string_view SomeOpenState()
		{
			if (RandomBelow(12) == 0)
			{
				return "02_changes_requested";
			}
			if (RandomBelow(10) == 0)
			{
				return "03_approved";
			}
			return Project::InProgress;
		}
		template <size_t Count>
		std::string_view OneOf(const std::array<std::string_view, Count>& From)
		{
			return From.at(RandomBelow(NumberAs<uint32_t>(Count)));
		}
		FRecordset Project;
		std::minstd_rand Dice;
		FRecordset Stages, People, Tags;
	};
} // namespace

// class Project(models.Model):
//     _inherit = 'project.project'
struct FDemoProject : TExtend<FDemoProject, FProject>
{
	STRATA_MODEL_CLASS(FDemoProject)
	// Five projects, their stages, tags and people, and forty tasks each, some waiting for the one
	// before, a few words on them, and things to do for the administrator. Nothing where there are
	// projects already.
	STRATA_METHOD("_make_samples", MakeSamples)
	void MakeSamples_Implementation()
	{
		const FEnv Here = Env();
		const auto Make = [&Here](const char* Kind, const FVals& Values)
		{ return Base::Create(Here[Kind], Values); };
		if (Base::SearchCount(Here["project.project"], FDomain{{.Field = "active", .OperatorCode = ST_EQ, .Value = true}} || FDomain{{.Field = "active", .OperatorCode = ST_EQ, .Value = false}}) > 0)
		{
			return;
		}
		const auto Silent = Here.WithContext({{"tracking_disable", true}}); // nobody is told of what is made up
		int64_t Number = 0;
		for (const char* Called : {"Nadia Brooks", "Owen Castillo", "Priya Desai", "Marcus Holt"})
		{ // they have no password, so nobody can log in as one of them
			const std::string Login = "sample." + std::to_string(++Number);
			Make("res.users", Here.Vals({{"name", Called}, {"login", Login}, {"group_ids", FValue::Ids(Here.Ref("project.group_project_user"))}}));
		}
		Number = 0;
		for (const char* Called : {"Urgent repair", "Waiting for parts", "Customer visit", "Paperwork"})
		{
			++Number;
			Make("project.tags", Here.Vals({{"name", Called}, {"color", Number * 2}}));
		}
		std::vector<st_id> Columns;
		for (const char* Called : {"To Do", "In Progress", "Review", "Done"})
		{
			Columns.push_back(Make("project.task.type", Here.Vals({{"name", Called}, {"sequence", static_cast<int64_t>(Columns.size()) + 1}})).Id());
		}
		Number = 0;
		for (const char* Called : {"Plant Extension", "Website Renewal", "Paint Line Upgrade", "Safety Training", "Spring Maintenance"})
		{
			++Number;
			const FRecordset Project = Make("project.project", Here.Vals({{"name", Called}, {"color", Number}, {"sequence", Number}, {"type_ids", FValue::Ids(Columns)}, {"user_id", FValue::Ref(Here.Ref("base.user_admin").Id())}, {"date_start", FDateValue::Today()}, {"date", FDateValue::Today() + (30 + (Number * 15))}}));
			const FRecordset Tasks = MakeTasks(Project, 40, NumberAs<uint32_t>(Number));
			for (uint32_t At = 5; At < Tasks.Num(); At += 5)
			{ // it begins where the one before ends, and takes as long as it did
				const FDatetimeValue Begin = Tasks[At - 1].Get("date_deadline").AsDatetime();
				const double Length = static_cast<double>(Tasks[At].Get("date_deadline").AsDatetime().Micros - Tasks[At].Get("planned_date_begin").AsDatetime().Micros) / 1e6;
				Base::Write(Tasks[At], Here.Vals({{"depend_on_ids", FValue::Ids(Tasks[At - 1])}, {"planned_date_begin", Begin}, {"date_deadline", Begin.AddSeconds(Length)}}));
			}
			AddMessagesAndActivities(Tasks);
		}
	}

	// Adds this many made-up tasks to each of these projects, ten thousand at a time. Only a settings administrator may:
	// millions of tasks keep the database busy for everyone (S26).
	STRATA_METHOD("fill_tasks", FillTasks)
	void FillTasks_Implementation(int64_t Count)
	{
		if (!Env().IsSudo() && !Env().HasGroup("base.group_system"))
		{
			throw FAccessError("Only settings administrators fill projects with made-up tasks.");
		}
		CheckAccess(EPerm::Write);
		if (Count < 0 || Count > 10000000 / std::max<int64_t>(Num(), 1)) // divided: any number can be sent, and times the projects it could be past what a number holds
		{
			throw FError("between 0 and 10,000,000 tasks, for all the projects together");
		}
		for (uint32_t Index = 0; Index < Num(); ++Index)
		{
			for (int64_t Made = 0; Made < Count; Made += 10000)
			{
				MakeTasks((*this)[Index], std::min<int64_t>(Count - Made, 10000), NumberAs<uint32_t>(Made + 100));
			}
		}
	}
	STRATA_METHOD("fill_ten_thousand", FillTenThousand)
	void FillTenThousand_Implementation()
	{
		FillTasks_Implementation(10000);
	}

private:
	// A word or two from the people of the first tasks, and an activity on each for the administrator.
	static void AddMessagesAndActivities(const FRecordset& Tasks)
	{
		const FEnv Here = Tasks.Env();
		const FRecordset People = Base::Search(Here["res.users"], FDomain{{.Field = "login", .OperatorCode = ST_LIKE, .Value = "sample."}});
		constexpr std::array<const char*, 3> Kinds{{"mail.mail_activity_data_call", "mail.mail_activity_data_meeting", "mail.mail_activity_data_todo"}};
		constexpr std::array<const char*, 4> Abouts{{"Ask when the parts arrive", "Walk through the plan", "Check the measurements", "Agree on the dates"}};
		constexpr std::array<const char*, 4> Said{{"The supplier confirmed delivery for Thursday.", "I measured again: 12 mm more on the left side.", "Can somebody look at the drawing before we order?", "Done on my side, please review."}};
		for (uint32_t At = 0; At < 4; ++At)
		{
			const FValue Task = FValue::Ref(Tasks.Id(At));
			for (const uint32_t Line : {At, At + 1})
			{
				Base::Create(Here["project.task.message"], Here.Vals({{"res_id", Task}, {"kind", Line % 4 == 1 ? "note" : "comment"}, {"author_id", FValue::Ref(People.Id(Line % People.Num()))}, {"body", Said.at(Line % 4)}}));
			}
			Base::Create(Here["project.task.activity"], Here.Vals({{"res_id", Task}, {"activity_type_id", FValue::Ref(Here.Ref(Kinds.at(At % 3)).Id())}, {"summary", Abouts.at(At)}, {"date_deadline", FDateValue::Today() + ((NumberAs<int64_t>(At) * 2) - 1)}, {"user_id", FValue::Ref(Here.Ref("base.user_admin").Id())}}));
		}
	}

	static FRecordset MakeTasks(const FRecordset& Project, int64_t Count, uint32_t Start)
	{
		FMaker Maker(Project, Start);
		std::vector<FVals> Tasks;
		Tasks.reserve(NumberAs<size_t>(Count));
		for (int64_t Index = 0; Index < Count; ++Index)
		{
			Tasks.push_back(Maker.Task());
		}
		const auto Silent = Project.Env().WithContext({{"tracking_disable", true}});
		return Project.Env()["project.task"].CreateMany(Tasks);
	}
};

STRATA_APP()
{
	App.Register<FDemoProject>();
	// Once, and not from a data file, whose functions run at every upgrade: samples somebody deleted stay deleted.
	App.OnInstall([](FEnv Env)
	{ Env["project.project"].CallDynamic("_make_samples"); });
}
