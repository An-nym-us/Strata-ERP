// The project app's models, with Odoo's names: projects, their tasks, the stages tasks go
// through (a board's columns) and tags. Other apps include this to use them and to add to them.
#pragma once
#include <contacts/Contacts.h>
#include <mail/Mail.h>

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Project"

namespace Project
{
	// What a task's state can be; the first character says whether it is over (Odoo's CLOSED_STATES).
	inline constexpr std::string_view InProgress = "01_in_progress", Waiting = "04_waiting_normal", Done = "1_done", Cancelled = "1_canceled";
	inline bool IsClosedState(std::string_view State) noexcept
	{
		return State == Done || State == Cancelled;
	}

	// The fields of a model that say from when until when a record is planned, and those that keep what was planned first.
	struct FPlanFields
	{
		const char *Begin, *End, *FirstBegin, *FirstEnd;
	};
	inline constexpr FPlanFields TaskPlan{.Begin = "planned_date_begin", .End = "date_deadline", .FirstBegin = "first_date_begin", .FirstEnd = "first_date_deadline"};
	inline constexpr FPlanFields ProjectPlan{.Begin = "date_start", .End = "date", .FirstBegin = "first_date_start", .FirstEnd = "first_date"};

	// Notes the first plan of every record that has both its dates and no first plan yet: what a later move is held against,
	// so a move leaves it as it is. `bAnew`: the dates of now take the place of the one there was. Only this writes those
	// fields; from outside they are read-only. They are kept aside: who changed a record last, and when, stays as it was.
	inline void KeepFirstPlan(const Strata::FRecordset& Records, const FPlanFields& Plan, bool bAnew = false)
	{
		for (uint32_t Index = 0; Index < Records.Num(); ++Index)
		{
			const Strata::FRecordset Record = Records[Index].Sudo(); // whoever just gave it its dates may have given it away with them
			const Strata::FValue Begin = Record.Get(Plan.Begin);
			const Strata::FValue End = Record.Get(Plan.End);
			if (!Begin.IsNull() && !End.IsNull() && (bAnew || Record.Get(Plan.FirstBegin).IsNull()))
			{
				Strata::Base::Write(Record, Record.Env().Vals({{Plan.FirstBegin, Begin}, {Plan.FirstEnd, End}}));
			}
		}
	}

	// The records from before there were first plans get their dates of today as theirs. By the thousand, so that a
	// table of millions is never held whole.
	inline void KeepFirstPlanOfAll(const Strata::FRecordset& Model, const FPlanFields& Plan)
	{
		Strata::FDomain Without{{.Field = Plan.Begin, .OperatorCode = ST_NE, .Value = Strata::FValue()}, {.Field = Plan.End, .OperatorCode = ST_NE, .Value = Strata::FValue()}, {.Field = Plan.FirstBegin, .OperatorCode = ST_EQ, .Value = Strata::FValue()}};
		// Each batch begins after the last one: the rows changed before it, kept twice until the transaction ends, are not gone
		// through again, which made every batch slower than the one before (958).
		Model.ForEachBatch(Without.WithArchived(), 5000, [&Plan](const Strata::FRecordset& Some)
		{ KeepFirstPlan(Some, Plan); });
	}
} // namespace Project

// class ProjectTags(models.Model):
//     _name = 'project.tags'
struct FProjectTags : Strata::TModel<FProjectTags>
{
	STRATA_MODEL_CLASS(FProjectTags)
	static constexpr auto _name = "project.tags";
	static constexpr auto _description = "Project Tags";
	static constexpr auto _order = "name";

	Strata::FChar Name = Char("name").Required();
	Strata::FInteger Color = Integer("color").String("Color").Default(0).Help("The color the tag is drawn in.");
};

// class ProjectTaskType(models.Model):
//     _name = 'project.task.type'
//
// A stage: one column of the board of every project it belongs to.
struct FProjectTaskType : Strata::TModel<FProjectTaskType>
{
	STRATA_MODEL_CLASS(FProjectTaskType)
	static constexpr auto _name = "project.task.type";
	static constexpr auto _description = "Task Stage";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FInteger Sequence = Integer("sequence").Default(1);
	Strata::FBoolean Fold = Boolean("fold").String("Folded in Kanban").Default(false).Help("The column starts closed on the board.");
	Strata::FMany2many ProjectIds = Many2many("project_ids", "project.project").String("Projects");
	Strata::FBoolean Active = Boolean("active").Default(true);
};

// class Project(models.Model):
//     _name = 'project.project'
struct FProject : Strata::TModel<FProject>
{
	STRATA_MODEL_CLASS(FProject)
	static constexpr auto _name = "project.project";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _description = "Project";
	static constexpr auto _order = "sequence, name, id";

	Strata::FChar Name = Char("name").Required().TextIndex().Tracking();
	Strata::FHtml Description = Html("description");
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FInteger Sequence = Integer("sequence").Default(10);
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Customer").CheckCompany().Tracking();
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Help("Left empty, the project is shared by every company.");
	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("Project Manager").DefaultFrom("_default_user").Tracking().Assigns();
	Strata::FDate DateStart = Date("date_start").String("Start Date").Tracking();
	Strata::FDate ExpirationDate = Date("date").String("Expiration Date").Tracking();
	Strata::FDate FirstDateStart = Date("first_date_start").String("First Planned Start").Readonly().Copy(false).Aside().Help("When the project was to start by its first plan.");
	Strata::FDate FirstDate = Date("first_date").String("First Planned End").Readonly().Copy(false).Aside().Help("When the project was to end by its first plan.");
	Strata::FInteger Color = Integer("color").Default(0);
	Strata::FMany2many TagIds = Many2many("tag_ids", "project.tags").String("Tags");
	// Odoo invites followers; here the invited are named on the project itself.
	Strata::FSelection PrivacyVisibility = Selection("privacy_visibility", {{"followers", "Invited users only"}, {"employees", "All project users"}})
	                                           .String("Visibility")
	                                           .Required()
	                                           .Default("employees")
	                                           .Tracking()
	                                           .Help("Who sees the project and its tasks. Someone a task is assigned to always sees that task.");
	Strata::FMany2many MemberIds = Many2many("member_ids", "res.users").String("Invited Users");
	Strata::FMany2many TypeIds = Many2many("type_ids", "project.task.type").String("Tasks Stages");
	Strata::FOne2many TaskIds = One2many("task_ids", "project.task", "project_id").String("Tasks");
	Strata::FInteger TaskCount = Integer("task_count").String("Task Count").Compute("_compute_task_count");
	Strata::FInteger OpenTaskCount = Integer("open_task_count").String("Open Task Count").Compute("_compute_task_count");
	Strata::FFloat TaskCompletion = Float("task_completion_percentage").String("Tasks Closed (%)").Compute("_compute_task_count");
	Strata::FBoolean AllTasksClosed = Boolean("all_tasks_closed").String("All Tasks Closed").Compute("_compute_task_count").Search("_search_all_tasks_closed").Help("It has tasks, and each of those you may see is done or cancelled.");

	Strata::FRecordRule CompanyRule = Rule("project_comp_rule", LOCTEXT("RuleCompany", "Projects of the companies the user works in, and those of none"),
	                                       Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}})
	                                      .Global();
	Strata::FRecordRule MembersRule = Rule("project_public_members_rule", LOCTEXT("RuleMembers", "Projects open to every project user, and those the user is invited to"),
	                                       Strata::FDomain{{.Field = "privacy_visibility", .OperatorCode = ST_EQ, .Value = "employees"}} || Strata::FDomain{{.Field = "member_ids", .OperatorCode = ST_EQ, .Value = Strata::UserId}})
	                                      .OnFor({"project.group_project_user"});
	Strata::FRecordRule AllRule = Rule("project_project_manager_rule", LOCTEXT("RuleAll", "Every project"), Strata::FDomain()).OnFor({"project.group_project_manager"});

	// A new project is its maker's; one the system makes is nobody's.
	STRATA_METHOD("_default_user", DefaultUser)
	Strata::FValue DefaultUser_Implementation()
	{
		return Env().Uid() > 1 ? Strata::FValue::Ref(Env().Uid()) : Strata::FValue();
	}

	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		const Strata::FRecordset Made = Super(Vals);
		Project::KeepFirstPlan(Made, Project::ProjectPlan);
		return Made;
	}

	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		const bool bDone = Super(Vals);
		if (Vals.Has("date_start") || Vals.Has("date")) // untested (always so): a write that changes neither finds nothing to note
		{
			Project::KeepFirstPlan(*this, Project::ProjectPlan);
		}
		return bDone;
	}

	// The dates of now become the first plan, of the project and of all its tasks, archived ones too: for whoever may change
	// the project, also where a task is one they do not see. Nothing of a task is told.
	// review: it writes, past the rules, tasks the manager may not see; only their own dates into their own first plan, and it answers nothing.
	STRATA_METHOD("action_plan_anew", ActionPlanAnew)
	void ActionPlanAnew_Implementation()
	{
		CheckAccess(Strata::EPerm::Write);
		Project::KeepFirstPlan(*this, Project::ProjectPlan, true);
		const Strata::FRecordset Tasks = Env().Sudo()["project.task"];
		Project::KeepFirstPlan(Strata::Base::Search(Tasks, Strata::FDomain{{.Field = "project_id", .OperatorCode = ST_IN, .Value = Strata::FValue::Ids(*this)}}.WithArchived()), Project::TaskPlan, true);
	}

	STRATA_METHOD("_compute_task_count", ComputeTaskCount)
	void ComputeTaskCount_Implementation()
	{
		std::map<st_id, std::pair<int64_t, int64_t>> Counts; // all, and those not over
		for (const std::vector<Strata::FValue>& Row : Env()["project.task"].ReadGroup(Strata::FDomain{{.Field = "project_id", .OperatorCode = ST_IN, .Value = Strata::FValue::Ids(*this)}}, {"project_id", "state"}, {"__count"}))
		{
			std::pair<int64_t, int64_t>& Count = Counts[Row.at(0).AsInt()];
			Count.first += Row.at(2).AsInt();
			Count.second += Project::IsClosedState(Row.at(1).AsStr()) ? 0 : Row.at(2).AsInt();
		}
		for (const FProject& Project : *this)
		{
			const auto [All, Open] = Counts[Project.Id()];
			Project.TaskCount = All;
			Project.OpenTaskCount = Open;
			Project.TaskCompletion = (All != 0) ? 100.0 * static_cast<double>(All - Open) / static_cast<double>(All) : 0.0;
			Project.AllTasksClosed = All > 0 && Open == 0;
		}
	}

	// The same as conditions on the tasks, so that the projects that are over are left out before any is read.
	STRATA_METHOD("_search_all_tasks_closed", SearchAllTasksClosed)
	Strata::FValue SearchAllTasksClosed_Implementation(int64_t Comparison, Strata::FValue Wanted)
	{
		if (Comparison != ST_EQ && Comparison != ST_NE)
		{
			throw Strata::FError(LOCTEXT("AllClosedOrNot", "Whether all tasks of a project are closed is a yes or no: compare it with = or !=."));
		}
		// Archived tasks are not counted, and "any" would find them.
		const Strata::FDomain Counted{{.Field = "active", .OperatorCode = ST_EQ, .Value = true}};
		const Strata::FDomain StillOpen = Counted && Strata::FDomain::NotIn("state", {Project::Done, Project::Cancelled});
		const Strata::FDomain AllDone = Strata::FDomain::SomeLinked("task_ids", Counted) && Strata::FDomain::NoLinked("task_ids", StillOpen);
		return Env().Hold((Comparison == ST_EQ) == Wanted.AsBool() ? AllDone : !AllDone);
	}
};

// class Task(models.Model):
//     _name = 'project.task'
struct FProjectTask : Strata::TModel<FProjectTask>
{
	STRATA_MODEL_CLASS(FProjectTask)
	static constexpr auto _name = "project.task";
	static constexpr auto _inherit = "mail.thread, mail.activity.mixin";
	static constexpr auto _description = "Task";
	static constexpr auto _order = "priority desc, sequence, date_deadline, id desc";

	Strata::FChar Name = Char("name").String("Title").Required().Index().TextIndex().Tracking();
	Strata::FHtml Description = Html("description");
	Strata::FBoolean Active = Boolean("active").Default(true);
	Strata::FInteger Sequence = Integer("sequence").Default(10);
	Strata::FSelection Priority = Selection("priority", {{"0", "Low priority"}, {"1", "Medium priority"}, {"2", "High priority"}, {"3", "Urgent"}}).Default("0").Index().Tracking();
	Strata::TMany2one<FProject> ProjectId = Many2one("project_id", "project.project").String("Project").Index().OnDelete(Strata::Cascade).CheckCompany().Tracking();
	// speed: the two rules below read the project's row; company_id is kept on the task for the first.
	Strata::FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Related("project_id.company_id").Store().Index();
	Strata::TMany2one<FProjectTaskType> StageId = Many2one("stage_id", "project.task.type").String("Stage").Index().OnDelete(Strata::Restrict).GroupExpand("_read_group_stage_ids").Copy(false).Tracking();
	Strata::FSelection State = Selection("state", {{"01_in_progress", "In Progress"}, {"02_changes_requested", "Changes Requested"}, {"03_approved", "Approved"}, {"1_done", "Done"}, {"1_canceled", "Cancelled"}, {"04_waiting_normal", "Waiting"}})
	                               .String("State")
	                               .Required()
	                               .Default("01_in_progress")
	                               .Index()
	                               .Copy(false)
	                               .Tracking();
	Strata::FMany2many UserIds = Many2many("user_ids", "res.users").String("Assignees").Tracking().Assigns();
	Strata::FMany2many TagIds = Many2many("tag_ids", "project.tags").String("Tags");
	Strata::FMany2one DisplayedImageId = Image("displayed_image_id").String("Cover Image");
	Strata::FMany2one PartnerId = Many2one("partner_id", "res.partner").String("Customer").CheckCompany();
	Strata::FReference AboutId = Reference("about_id", {{"res.partner", "Contact"}, {"project.project", "Project"}}).String("About").Tracking().Help("What the task is about: a contact or a project.");
	Strata::FDatetime PlannedDateBegin = Datetime("planned_date_begin").String("Start Date").Index().Tracking();
	Strata::FDatetime DateDeadline = Datetime("date_deadline").String("Deadline").Index().Tracking();
	// What was planned the first time the task had both dates; the dates above are the plan of now.
	Strata::FDatetime FirstDateBegin = Datetime("first_date_begin").String("First Planned Start").Readonly().Copy(false).Aside().Help("When the task was to start by its first plan.");
	Strata::FDatetime FirstDateDeadline = Datetime("first_date_deadline").String("First Planned End").Readonly().Copy(false).Aside().Help("When the task was to end by its first plan.");
	Strata::FDatetime DateEnd = Datetime("date_end").String("Ending Date").Readonly().Copy(false).Help("When the task was done or cancelled.");
	Strata::FFloat AllocatedHours = Float("allocated_hours").String("Allocated Time").Default(0.0);
	Strata::FInteger Color = Integer("color").Default(0);
	Strata::FMany2one ParentId = Many2one("parent_id", "project.task").String("Parent Task").Index().OnDelete(Strata::Cascade);
	Strata::FOne2many ChildIds = One2many("child_ids", "project.task", "parent_id").String("Sub-tasks");
	// The two sides of one table: what must be done first, and what waits for this.
	Strata::FMany2many DependOnIds = Many2many("depend_on_ids", "project.task").Relation("task_dependencies_rel", "task_id", "depends_on_id").String("Blocked By").Copy(false);
	Strata::FMany2many DependentIds = Many2many("dependent_ids", "project.task").Relation("task_dependencies_rel", "depends_on_id", "task_id").String("Block").Copy(false);

	Strata::FRecordRule CompanyRule = Rule("task_comp_rule", LOCTEXT("RuleTaskCompany", "Tasks of the companies the user works in, and those of none"),
	                                       Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Strata::FValue()}} || Strata::FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}})
	                                      .Global();
	Strata::FRecordRule VisibleRule = Rule("task_visibility_rule", LOCTEXT("RuleTaskVisible", "Tasks of the projects the user sees, and those assigned to them"),
	                                       Strata::FDomain{{.Field = "project_id.privacy_visibility", .OperatorCode = ST_EQ, .Value = "employees"}} || Strata::FDomain{{.Field = "project_id.member_ids", .OperatorCode = ST_EQ, .Value = Strata::UserId}} ||
	                                           Strata::FDomain{{.Field = "user_ids", .OperatorCode = ST_EQ, .Value = Strata::UserId}})
	                                      .OnFor({"project.group_project_user"});
	// A task of no project is its assignees' own, an administrator's eyes included.
	Strata::FRecordRule AllRule = Rule("project_manager_all_project_tasks_rule", LOCTEXT("RuleTaskAll", "Every task of every project"), Strata::FDomain{{.Field = "project_id", .OperatorCode = ST_NE, .Value = Strata::FValue()}})
	                                  .OnFor({"project.group_project_manager"});

	// The columns of one project's board: its stages. A board of many projects has every stage of
	// every project the user may read, once each, in their order; a stage of no project is left to
	// its tasks.
	STRATA_METHOD("_read_group_stage_ids", ReadGroupStageIds)
	Strata::FRecordset ReadGroupStageIds_Implementation(Strata::FDomain Domain)
	{
		const Strata::FValue Project = Domain.Fixed("project_id");
		if (!Project.IsNull())
		{
			return Strata::Base::Search(Env()["project.task.type"], Strata::FDomain{{.Field = "project_ids", .OperatorCode = ST_EQ, .Value = Project}});
		}
		return Strata::Base::Search(Env()["project.task.type"], Strata::FDomain{{.Field = "project_ids", .OperatorCode = ST_NE, .Value = Strata::FValue()}});
	}

	// Odoo's _check_no_cyclic_dependencies and _check_parent_id.
	STRATA_CONSTRAINS("_check_no_cyclic_dependencies", CheckNoCycle, "depend_on_ids", "dependent_ids", "parent_id")
	void CheckNoCycle_Implementation()
	{
		for (const char* Link : {"depend_on_ids", "parent_id"})
		{
			for (uint32_t Index = 0; Index < Num(); ++Index)
			{
				std::set<st_id> Seen;
				for (Strata::FRecordset Next = (*this)[Index].Sudo().Mapped(Link); !Next.IsEmpty(); Next = Next.Mapped(Link))
				{
					const size_t Before = Seen.size();
					for (uint32_t At = 0; At < Next.Num(); ++At)
					{
						Seen.insert(Next.Id(At));
					}
					if (Seen.contains((*this)[Index].Id()))
					{
						throw Strata::FError(LOCTEXT("Cyclic", "Two tasks cannot depend on each other, nor can a task be part of itself."));
					}
					if (Seen.size() == Before) // untested (never so): such a circle was refused where it was made; this only keeps the walk from going round it
					{
						// untested: see above
						break; // a circle further on, refused where it was made
					}
				}
			}
		}
	}

	// A task starts in the first stage of its project. One of no project is seen by its assignees
	// alone, so it is its maker's unless it was given to somebody.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		if (!Vals.Get("project_id").IsNull() && !Vals.Has("stage_id"))
		{
			const Strata::FRecordset First = FirstStage(Vals.Get("project_id"));
			if (!First.IsEmpty()) // untested (always so): a link to the number 0 is no link
			{
				Vals.Set("stage_id", Strata::FValue::Ref(First.Id()));
			}
		}
		else if (Vals.Get("project_id").IsNull() && !Vals.Has("user_ids") && Env().Uid() > 1)
		{
			const st_id Maker = Env().Uid();
			Vals.Set("user_ids", Strata::FValue::Ids({Maker}));
		}
		const Strata::FRecordset Made = Super(Vals);
		UpdateStateAndEndingDate(Made, Vals);
		Project::KeepFirstPlan(Made, Project::TaskPlan);
		return Made;
	}

	// Odoo's rules of a task's state: in another stage it is in progress again, while something it
	// waits for is open it is waiting, and one that is over keeps when that was. In another
	// project it starts in that project's first stage.
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals)
	{
		if (!Mail::MayWriteAll(*this))
		{ // refused by the base model before anything of a task is read: one out of reach takes as long as one that is not there (492)
			return Super(Vals);
		}
		std::vector<st_id> Misfits;
		Strata::FRecordset Start;
		if (!Vals.Get("project_id").IsNull() && !Vals.Has("stage_id"))
		{
			const Strata::FRecordset First = FirstStage(Vals.Get("project_id"));
			for (const FProjectTask& Task : *this)
			{
				const Strata::FDomain Fits{{.Field = "id", .OperatorCode = ST_EQ, .Value = Task.Get("stage_id")}, {.Field = "project_ids", .OperatorCode = ST_EQ, .Value = Vals.Get("project_id")}};
				if (!First.IsEmpty() && Strata::Base::SearchCount(Env()["project.task.type"], Fits) == 0)
				{
					Misfits.push_back(Task.Id());
				}
			}
			Start = First;
		}
		const std::vector<st_id> Waited = Vals.Has("dependent_ids") ? Sudo().Mapped("dependent_ids").Ids() : std::vector<st_id>();
		const bool bDone = Super(Vals);
		if (Vals.Has("planned_date_begin") || Vals.Has("date_deadline")) // untested (always so): a write that changes neither finds nothing to note
		{
			Project::KeepFirstPlan(*this, Project::TaskPlan);
		}
		UpdateStateAndEndingDate(*this, Vals);
		SettleOnes(Env()["project.task"].Browse(Waited));
		if (!Misfits.empty())
		{ // only those whose stage the new project does not have
			Strata::Base::Write(Env()["project.task"].Browse(Misfits), Env().Vals({{"stage_id", Strata::FValue::Ref(Start.Id())}}));
		}
		return bDone;
	}

	// What waited for a task that is deleted waits for it no longer.
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super)
	{
		const std::vector<st_id> Waited = Sudo().Mapped("dependent_ids").Ids();
		const bool bDone = Super();
		SettleOnes(Env().Sudo()["project.task"].Browse(Waited).Exists());
		return bDone;
	}

private:
	[[nodiscard]] Strata::FRecordset FirstStage(const Strata::FValue& Project) const
	{
		return Strata::Base::Search(Env()["project.task.type"], Strata::FDomain{{.Field = "project_ids", .OperatorCode = ST_EQ, .Value = Project}}.Limit(1));
	}

	// Brings the state and the ending date of these tasks in line with what was just written, then
	// the state of the tasks that wait for them. It ends there: whether a task is over is only ever
	// said by a person, so what settling changes on one never matters to the next.
	static void UpdateStateAndEndingDate(const Strata::FRecordset& Tasks, const Strata::FVals& Written)
	{
		const bool bState = Written.Has("state");
		const bool bStage = Written.Has("stage_id");
		const bool bBlocks = Written.Has("dependent_ids");
		if (bState || bStage || Written.Has("depend_on_ids")) // untested (always so): what is settled already stays as it is
		{
			SettleOnes(Tasks, bStage && !bState);
		}
		if (bState || bBlocks) // untested (always so): what is settled already stays as it is
		{
			SettleOnes(Tasks.Sudo().Mapped("dependent_ids"));
		}
	}

	// `bMoved`: they were just put in another stage, where a task is in progress again.
	static void SettleOnes(const Strata::FRecordset& Tasks, bool bMoved = false)
	{
		for (uint32_t Index = 0; Index < Tasks.Num(); ++Index)
		{
			const Strata::FRecordset Task = Tasks[Index].Sudo();
			const std::string Is(Task.Get("state").AsStr());
			std::string Becomes = Is;
			if (!Project::IsClosedState(Is))
			{
				const Strata::FRecordset Before = Task.Mapped("depend_on_ids");
				bool bWaits = false;
				for (uint32_t At = 0; At < Before.Num(); ++At)
				{
					bWaits = bWaits || !Project::IsClosedState(Before[At].Get("state").AsStr());
				}
				if (bWaits)
				{
					Becomes = Project::Waiting;
				}
				else if (Is == Project::Waiting || bMoved)
				{
					Becomes = Project::InProgress;
				}
			}
			const bool bOver = Project::IsClosedState(Becomes);
			Strata::FVals Values = Task.Env().Vals();
			if (Becomes != Is)
			{
				Values.Set("state", Becomes);
			}
			if (bOver == Task.Get("date_end").IsNull())
			{
				Values.Set("date_end", bOver ? Strata::FValue(Strata::FDatetimeValue::Now()) : Strata::FValue());
			}
			if (Values.Num() > 0) // untested: writing nothing changes nothing
			{
				Strata::Base::Write(Task, Values);
			}
		}
	}
};

#undef LOCTEXT_NAMESPACE
