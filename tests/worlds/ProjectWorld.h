// The world the project app's tests start from: two projects, their stages and tasks, a manager and two users.
#pragma once

#include "worlds/LoginWorld.h"

// Two projects, one open to every project user and one to the people invited, with two stages;
// a manager and two users, of which Ann is invited to the closed one.
struct FProjectWorld
{
	st_id Boss = 0, Ann = 0, Ben = 0;
	st_id Open = 0, Closed = 0;
	st_id ToDo = 0, Done = 0;
	st_id OpenTask = 0, ClosedTask = 0, BensTask = 0, BensOwn = 0; // BensTask is in the closed project, BensOwn in none

	explicit FProjectWorld(const std::vector<std::string>& Apps = {"project"}) noexcept(false)
	{
		Begin(Apps);
		AsSystem([&](Strata::FEnv& Env)
		{
			const Strata::FRecordset User = Env.Ref("project.group_project_user");
			const Strata::FRecordset Manager = Env.Ref("project.group_project_manager");
			const auto Person = [&](const char* Login, const Strata::FRecordset& Role)
			{ return Strata::Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"group_ids", Strata::FValue::Ids(Role)}})).Id(); };
			Boss = Person("boss", Manager);
			Ann = Person("ann", User);
			Ben = Person("ben", User);
			const auto Stage = [&](const char* Name, int At)
			{ return Strata::Base::Create(Env["project.task.type"], Env.Vals({{"name", Name}, {"sequence", At}})).Id(); };
			Done = Stage("Done", 2);
			ToDo = Stage("To Do", 1);
			const auto Project = [&](const char* Name, const char* Who)
			{ return Strata::Base::Create(Env["project.project"], Env.Vals({{"name", Name}, {"privacy_visibility", Who}, {"member_ids", Strata::FValue::Ids({Ann})}, {"type_ids", Strata::FValue::Ids({ToDo, Done})}})).Id(); };
			Open = Project("Open", "employees");
			Closed = Project("Closed", "followers");
			OpenTask = Task(Env, "open", Open);
			ClosedTask = Task(Env, "closed", Closed);
			BensTask = Task(Env, "ben's", Closed, {Ben});
			BensOwn = Task(Env, "ben's own", 0, {Ben});
			Env.Commit();
		});
	}
	static st_id Task(const Strata::FEnv& Env, const char* Name, st_id Project, const std::vector<st_id>& Whose = {})
	{
		return Strata::Base::Create(Env["project.task"], Env.Vals({{"name", Name}, {"project_id", (Project != 0) ? Strata::FValue::Ref(Project) : Strata::FValue()}, {"user_ids", Strata::FValue::Ids(Whose)}})).Id();
	}
	// The records of a model that person finds.
	static std::vector<st_id> Finds(st_id Uid, const char* Model)
	{
		const Strata::Host::FEnvPtr Handle = Strata::Host::NewEnvAs(Uid);
		const Strata::FEnv Env(Handle.get());
		return Sorted(Strata::Base::Search(Env[Model], Strata::FDomain()).Ids());
	}
};
