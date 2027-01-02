// The scheduled actions (ir.cron): when each is due, and the job that is made of it then.
#include "Strata/Base.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "records/Environment.h"

#include "jobs/Jobs.h"
#include "jobs/RunningJobs.h"
#include "models/Registry.h"
#include "records/SavedWork.h"
#include "swarm/Swarm.h"
#include <base/models/ir_cron.h>
#include <base/models/ir_notice.h>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core::Jobs
{
	namespace
	{

		// A moment some calendar months later, on the same day of the month where there is one.
		FDatetimeValue AddMonths(FDatetimeValue Moment, int64_t Months)
		{
			const FDateValue Day{Moment.Micros / Detail::MicrosPerDay};
			const int64_t Rest = Moment.Micros - (Day.Days * Detail::MicrosPerDay);
			const int64_t YearBefore = Day.Year();
			const int64_t MonthBefore = Day.Month();
			const int64_t Month = (YearBefore * 12) + MonthBefore - 1 + Months;
			const int Year = NumberAs<int>(Month / 12);
			const int InYear = NumberAs<int>((Month % 12) + 1);
			const int64_t First = FDateValue::Of(Year, InYear, 1).Days;
			const int64_t Length = FDateValue::Of(InYear == 12 ? Year + 1 : Year, InYear == 12 ? 1 : InYear + 1, 1).Days - First;
			return FDatetimeValue{((First + std::min<int64_t>(Day.Day(), Length) - 1) * Detail::MicrosPerDay) + Rest};
		}

		// How long the unit of an action's rhythm is; a day, unless it is another. Months are counted by themselves (AddMonths).
		constexpr int64_t SecondsIn(std::string_view Unit) noexcept
		{
			if (Unit == "minutes")
			{
				return 60;
			}
			if (Unit == "hours")
			{
				return 3600;
			}
			return Unit == "weeks" ? 604800 : 86400;
		}

		// When a scheduled action runs next: the first time after now, in its own rhythm.
		FDatetimeValue NextTime(const FRecordset& Action)
		{
			const std::string Unit(Action.Get("interval_type").AsStr());
			const int64_t Every = Action.Get("interval_number").AsInt(); // more than 0, as ir.cron checks
			FDatetimeValue Next = Action.Get("nextcall").AsDatetime();
			const FDatetimeValue Moment = Now();
			if (Unit == "months")
			{
				Next = AddMonths(Next, Every);
				while (Next.Micros <= Moment.Micros)
				{
					Next = AddMonths(Next, Every);
				}
				return Next;
			}
			const int64_t Step = Every * SecondsIn(Unit) * 1000000;
			// untested (always so): a step of 0 is refused when stored (check_strictly_positive_interval)
			Next.Micros += (SafeDivide<int64_t>(Moment.Micros - Next.Micros, Step) + 1) * Step;
			return Next;
		}

		FRecordset TriggersOf(const Strata::FEnv& Env, const FDomain& Which)
		{
			return Base::Search(Env["ir.cron.trigger"], Which && FDomain{{.Field = "call_at", .OperatorCode = ST_LE, .Value = Now()}});
		}

		// Whether whoever works in this transaction plans: the Dom of several servers, which stays it until the transaction ends, or
		// a script.
		// review: nothing is asked or changed in such a transaction before this
		bool IsToPlan(const FSystemEnv& System, const FSwarm* Swarm)
		{
			return Swarm == nullptr || Swarm->HoldFirstPlace(Owner(System.Env.Raw())->Store());
		}

		// Makes the job of one action that is due. The row is kept to this server meanwhile. When it is somebody else's, another
		// server is planning it, or a person changes it in a save that stays open: it is left for the next look (521). False when
		// this server is a Sub: nothing was done.
		bool PlanAction(st_id Id, const FSwarm* Swarm)
		{
			const FSystemEnv System;
			if (!IsToPlan(System, Swarm))
			{
				return false;
			}
			const FRecordset Action = System.Env["ir.cron"].TakeFree(FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Id}});
			if (Action.IsEmpty())
			{
				return true;
			}
			const bool bTurn = Action.Get("nextcall").AsDatetime().Micros <= Now().Micros; // untested (<= as <): the same microsecond
			const FRecordset Triggers = TriggersOf(System.Env, FDomain{{.Field = "cron_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Id)}});
			const FRecordset Jobs = System.Env["ir.job"];
			const FRecordset Before = Base::Search(Jobs, FDomain{{.Field = "cron_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Id)}} && (FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "waiting"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "running"}}));
			// One that listens runs on beyond its turn on purpose.
			if (bTurn && !Before.IsEmpty() && !Action.Get("listens").AsBool())
			{
				Base::NoteForOperator(System.Env, "schedule", "ir.cron," + std::to_string(Id), FLocText::Format(NSLOCTEXT("Base", "NoticeTurnMissed", "The scheduled action \"{0}\" was due, but its run before had not ended: this turn was left out."), Action.Get("name").AsStr()));
			}
			if (Before.IsEmpty() && (bTurn || !Triggers.IsEmpty())) // untested (without "(bTurn || !Triggers.IsEmpty())"): another server was faster
			{
				Base::Create(Jobs, System.Env.Vals({{"name", Action.Get("name")}, {"model_name", Action.Get("model")}, {"method_name", Action.Get("method")}, {"cron_id", FValue::Ref(Id)}, {"listens", Action.Get("listens")}}));
			}
			if (Before.IsEmpty() || Before.Get("state").AsStr() == "waiting") // one that runs may be past what was asked for: once more after it
			{
				Base::Unlink(Triggers);
			}
			if (bTurn)
			{
				Base::Write(Action, System.Env.Vals({{"nextcall", NextTime(Action)}}));
			}
			const FBesideWork Planned; // the next look finds the action's job and its next turn together: nothing is planned twice
			System.Env.Commit();
			return true;
		}

	} // namespace

	bool HasDueTrigger()
	{
		const FSystemEnv System;
		return !TriggersOf(System.Env, FDomain().Limit(1)).IsEmpty();
	}

	bool PlanDueActions(std::string& Problems, const FSwarm* Swarm)
	{
		std::vector<st_id> Due;
		{
			const FSystemEnv System;
			if (!IsToPlan(System, Swarm))
			{
				return false;
			}
			if (System.Env.Setting("database_silent").AsBool())
			{ // a copy: what it would do, the database it was made of does
				return true;
			}
			std::vector<st_id> Asked; // kept until the search is done: a condition only points at its list
			const FRecordset Asking = TriggersOf(System.Env, FDomain());
			for (const FRecordset&& Trigger : Asking)
			{
				Asked.push_back(Trigger.Related("cron_id").Id());
			}
			const FDomain Wanted = FDomain{{.Field = "nextcall", .OperatorCode = ST_LE, .Value = Now()}} || FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Asked)}};
			Due = Base::Search(System.Env["ir.cron"], FDomain(Wanted).OrderBy("priority, id")).Ids();
		}
		for (const st_id Id : Due)
		{
			try
			{
				if (!PlanAction(Id, Swarm))
				{
					return false; // untested: another took the place within this very turn; the next action would be asked for in vain
				}
			}
			catch (const std::exception& Exception)
			{                                                                               // untested: the database went away in between
				Problems += (Problems.empty() ? "" : "\n") + std::string(Exception.what()); // untested: as above
			}
		}
		return true;
	}

} // namespace Strata::Core::Jobs

namespace Strata
{

	// review: a scheduled action runs as the system, whoever wrote it: it reaches no method that was not made for that (464)
	void FIrCron::CheckMethod_Implementation()
	{
		for (const FIrCron& Action : *this)
		{
			const st_name ModelName = Core::FindPermanentName(Action.Get("model").AsStr());
			const st_name MethodName = Core::FindPermanentName(Action.Get("method").AsStr());
			const Core::FModelClass* const Of = (ModelName != 0U) ? Core::Owner(Env().Raw())->ModelRegistry->Get(ModelName) : nullptr;
			if ((Of == nullptr) || !Core::Jobs::MayBeScheduled(Action.Get("method").AsStr()) || (MethodName == 0U) || !Of->Chains.Has(Core::MethodFind(MethodName)))
			{
				throw FError(Core::Jobs::NotSchedulable());
			}
		}
	}

	void FIrCron::Trigger_Implementation(FValue At)
	{
		EnsureOne();
		const FEnv System = Env().Sudo();
		Base::Create(System["ir.cron.trigger"], System.Vals({{"cron_id", FValue::Ref(Id())}, {"call_at", At}}));
	}

} // namespace Strata
