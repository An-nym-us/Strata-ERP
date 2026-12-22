// Background jobs: which job is next, running it as the person who started it, and what is written down of it.
#include "jobs/Jobs.h"
#include "access/Access.h"

#include "Strata/Host.h"
#include <base/models/ir_job.h>
#include "jobs/RunningJobs.h"
#include "records/EnvParts.h"
#include "storage/Clashes.h"

#include <json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>

namespace Strata::Core::Jobs
{
	namespace
	{

		// How long after a failure the job has its next try, in seconds; the last counts for all that follow.
		constexpr std::array<int, 4> Waits = {60, 300, 1800, 7200};
		// A job whose server has not been heard of for this long is taken by another.
		constexpr int LostAfterSeconds = 120;

		std::atomic<FRequestRunner> GRunner{nullptr};

		std::string TextOf(const FRecordset& Record, const char* Field)
		{
			const FValue Value = Record.Get(Field);
			return Value.IsNull() ? std::string() : std::string(Value.AsStr());
		}

		std::vector<st_id> IdsIn(const std::string& Json)
		{
			// not fuzzed: a list of ids the server wrote itself
			return Json.empty() ? std::vector<st_id>() : nlohmann::json::parse(Json).get<std::vector<st_id>>();
		}

		// The job is over, or waits for its next try: what `Values` says, and that nobody runs it.
		void WriteEnd(const FRecordset& Job, FVals Values)
		{
			Values.Set("date_done", Now());
			Values.Set("stopping", false);
			Base::Write(Job, Values);
		}

		// A scheduled action keeps when it last ran and how often in a row it failed.
		void NoteOnAction(const Strata::FEnv& Env, st_id Cron, const std::string& Problem)
		{
			const FRecordset Action = Env["ir.cron"].Browse({Cron});
			FVals Values = Env.Vals({{"lastcall", Now()}, {"failure_count", Problem.empty() ? int64_t(0) : Action.Get("failure_count").AsInt() + 1}});
			if (!Problem.empty())
			{
				Values.Set("last_error", Problem);
			}
			Base::Write(Action, Values);
		}

		// Keeps the job's row to this transaction, and says whether this server still runs it: the same take, still running. Not
		// so when another server took it over, or when its end was saved though the answer to that commit was lost (problem 292).
		bool IsStillOurs(const FSystemEnv& System, const FTaken& Taken)
		{
			Owner(System.Env.Raw())->Store().LockRow("ir_job", Taken.Id);
			const FRecordset Job = Base::Search(System.Env["ir.job"], FDomain{{"id", ST_EQ, Taken.Id}, {"takes", ST_EQ, Taken.Takes}, {"state", ST_EQ, "running"}});
			return !Job.IsEmpty();
		}

		// The job has failed for good. If it was removing records in steps (ir.deletion), what it had not removed is there
		// again, with the same save that says it failed: nothing stays hidden that nobody is going to remove.
		void ShowWhatWasNotDeleted(const FRecordset& Job)
		{
			Base::Unlink(Base::Search(Job.Env()["ir.deletion"], FDomain{{"job_id", ST_EQ, FValue::Ref(Job.Id())}}));
		}

		// Failed for good, or to be tried again after a while; nothing when the job is no longer this server's.
		void WriteFailure(const FTaken& Taken, const std::string& Problem, bool bNoUse)
		{
			const FSystemEnv System;
			if (!IsStillOurs(System, Taken))
			{
				return;
			}
			const FRecordset Job = System.Job(Taken.Id);
			const int64_t Failures = Job.Get("failures").AsInt() + 1;
			const bool bOver = bNoUse || Failures >= Job.Get("most_tries").AsInt();
			const size_t Wait = std::min<size_t>(static_cast<size_t>(Failures), Waits.size()) - 1;
			WriteEnd(Job, System.Env.Vals({{"state", bOver ? "failed" : "waiting"}, {"problem", Problem}, {"failures", Failures}, {"nextcall", Now().AddSeconds(Waits[Wait])}}));
			if (Taken.Cron)
			{
				NoteOnAction(System.Env, Taken.Cron, Problem);
			}
			if (bOver)
			{
				ShowWhatWasNotDeleted(Job);
			}
			System.Env.Commit();
			if (bOver)
			{
				Cast<FIrJob>(Job).TellFailed();
				System.Env.Commit();
			}
		}

		// The earlier good runs of a scheduled action say nothing the last one does not: only that is kept.
		void ForgetEarlierRuns(const Strata::FEnv& Env, const FTaken& Taken)
		{
			Base::Unlink(Base::Search(Env["ir.job"], FDomain{{"cron_id", ST_EQ, FValue::Ref(Taken.Cron)}, {"state", ST_EQ, "done"}, {"id", ST_NE, Taken.Id}}));
		}

		// review: the end of a job is saved together with its work, and only by the server that took it last
		void Finish(const FTaken& Taken, FEnv* Env, const std::string& Result)
		{
			static const st_name JobName = MakePermanentName("ir.job");
			const FRecordset Job = ModelOf(Env, JobName).Sudo().Browse({Taken.Id});
			FRunningJob& Here = *FRunningJob::OnThisThread();
			IStore& Store = Env->Store();
			Store.LockRow("ir_job", Taken.Id);
			// access: the host's own question, of the one job this server is running
			const std::vector<std::vector<FVal>> Rows = Store.Read("ir_job", {Taken.Id}, {"takes"});
			if (Rows[0].empty() || Rows[0][0].IntValue != Taken.Takes) // empty: the job was deleted meanwhile
			{
				Here.MarkLost();
				throw FError("another server has taken this job over");
			}
			const Strata::FEnv Work = Job.Env();
			WriteEnd(Job, Work.Vals({{"state", "done"}, {"problem", FValue()}, {"given", FValue()}, {"result", Result.empty() ? FValue() : FValue(Work.Hold(Result))}, {"done_count", Here.DoneCount()}, {"total_count", Here.TotalCount()}}));
			if (Taken.Cron)
			{
				NoteOnAction(Work, Taken.Cron, "");
				ForgetEarlierRuns(Work, Taken);
			}
			Env->Commit();
		}

		// Calls a method of an app, as the person who asked for it.
		void CallMethod(const FTaken& Taken, const FFinish& End)
		{
			const Host::FEnvPtr Handle = Taken.User ? Host::NewEnvAs(Taken.User) : Host::NewEnv();
			FEnv* Env = Owner(Handle.get());
			if (!Taken.Companies.empty()) // none: all of theirs
			{
				WorkIn(Env, Taken.Companies, true);
			}
			const Strata::FEnv Own(Handle.get());
			const Strata::FEnv Work = Taken.bAsSystem ? Own.Sudo() : Own;
			const FContextScope Lang = Work.WithContext({{"lang", Taken.Lang.empty() ? FValue() : FValue(Work.Hold(Taken.Lang))}});
			Work[Taken.Model].Browse(Taken.Records.data(), static_cast<uint32_t>(Taken.Records.size())).CallDynamic(Taken.Method);
			End(Env, "");
		}

		// Whoever started it may have been archived since: their work does not go on without them.
		void RequireActive(const FTaken& Taken)
		{
			const FSystemEnv System;
			if (Taken.User && !System.Env["res.users"].Browse({Taken.User}).Get("active").AsBool())
			{
				throw FNoUse(FLocText("Base", "JobOfArchivedUser", "Whoever started this does not work here any more."));
			}
		}

		// Does what the job is for; whatever does it ends it with Finish().
		void DoWork(const FTaken& Taken)
		{
			RequireActive(Taken);
			const FFinish End = [&Taken](FEnv* Env, const std::string& Result)
			{ Finish(Taken, Env, Result); };
			const FRequestRunner RunRequest = GRunner;
			if (Taken.Method[0] != '/')
			{
				CallMethod(Taken, End);
			}
			else if (RunRequest)
			{
				RunRequest(Taken, End);
			}
			else
			{
				throw FNoUse("only a server runs this");
			}
		}

		// It did not end well: stopped by somebody, given up because the server goes, taken over, or failed.
		void EndBadly(const FTaken& Taken, const FRunningJob& Here, const std::string& Why, bool bNoUse, std::string& Problems)
		{
			if (Here.IsLost())
			{
				return; // the job is another server's now
			}
			if (Here.HasGivenUp())
			{
				const FSystemEnv System;
				if (IsStillOurs(System, Taken))
				{
					WriteEnd(System.Job(Taken.Id), System.Env.Vals({{"state", Here.IsToStop() ? "stopped" : "waiting"}}));
				}
				System.Env.Commit();
				return;
			}
			Problems += (Problems.empty() ? "" : "\n") + std::string(Taken.Cron ? "scheduled job '" : "job '") + Taken.Name + "': " + Why;
			WriteFailure(Taken, Why, bNoUse);
		}

		// Jobs that wait and whose time has come, and those whose server was lost.
		FDomain MayBeTaken(const FSystemEnv& System)
		{
			const FDomain Ready{{"state", ST_EQ, "waiting"}, {"nextcall", ST_LE, Now()}};
			const FDomain Lost{{"state", ST_EQ, "running"}, {"seen_at", ST_LT, System.DatabaseNow().AddSeconds(-LostAfterSeconds)}};
			return Ready || Lost;
		}

		// The job as it is now, if it may still be taken.
		std::optional<FTaken> Take(st_id Id)
		{
			const FSystemEnv System;
			// Nothing of the job is read before its row is this transaction's own: another may have taken it, or even finished it,
			// since it was found. Read earlier, it ran twice (problem 248).
			Owner(System.Env.Raw())->Store().LockRow("ir_job", Id);
			const FRecordset Job = Base::Search(System.Env["ir.job"], FDomain{{"id", ST_EQ, Id}} && MayBeTaken(System));
			if (Job.IsEmpty())
			{
				return std::nullopt;
			}
			const bool bLost = Job.Get("state").AsStr() == "running";
			const int64_t Takes = Job.Get("takes").AsInt() + 1;
			const int64_t Failures = Job.Get("failures").AsInt() + bLost;
			const bool bGivenUp = bLost && Failures >= Job.Get("most_tries").AsInt(); // it may be what stops the servers
			FVals Values = System.Env.Vals({{"state", "running"}, {"failures", Failures}, {"date_started", Now()}, {"seen_at", System.DatabaseNow()}, {"takes", Takes}, {"done_count", 0}, {"total_count", 0}});
			if (bGivenUp)
			{
				// With its end, for ClearOld, and a new take, so that the server that ran it last, should it come back, cannot
				// save it as done once everybody was told it failed (F42).
				Values = System.Env.Vals({{"state", "failed"}, {"failures", Failures}, {"takes", Takes}, {"date_done", Now()}, {"problem", "The server stopped each time while it ran."}});
			}
			Base::Write(Job, Values);
			if (bGivenUp)
			{
				ShowWhatWasNotDeleted(Job);
			}
			System.Env.Commit();
			if (bGivenUp)
			{
				Cast<FIrJob>(Job).TellFailed();
				System.Env.Commit();
				return std::nullopt;
			}
			return FTaken{Id, Job.Related("user_id").Id(), Job.Related("cron_id").Id(), Takes, Job.Get("as_system").AsBool(), TextOf(Job, "name"), TextOf(Job, "model_name"), TextOf(Job, "method_name"), TextOf(Job, "lang"), TextOf(Job, "given"), IdsIn(TextOf(Job, "record_ids")), IdsIn(TextOf(Job, "companies"))};
		}

	} // namespace

	void SetRequestRunner(FRequestRunner Runner)
	{
		GRunner = Runner;
	}

	std::optional<FTaken> TakeNext(std::optional<bool> bListens)
	{
		if (IsInterrupted())
		{
			return std::nullopt;
		}
		std::vector<st_id> Next;
		{
			const FSystemEnv System;
			const FDomain Kind = bListens ? FDomain{{"listens", ST_EQ, *bListens}} : FDomain();
			Next = Base::Search(System.Env["ir.job"], (Kind && MayBeTaken(System)).OrderBy("nextcall, id").Limit(20)).Ids();
		}
		for (const st_id Id : Next)
		{
			if (std::optional<FTaken> Taken = Take(Id))
			{
				return Taken;
			}
		}
		return std::nullopt;
	}

	void RunTaken(const FTaken& Taken, std::string& Problems)
	{
		const auto Here = std::make_shared<FRunningJob>(Taken.Id, Taken.Takes);
		std::string Why;
		bool bNoUse = false;
		try
		{
			const FRunningJob::FTurn Turn(Here);
			// Each time in an environment of its own, so on what is stored now. What a job did outside the database before it
			// clashed is done again with it, as it is after any failure: a method that reaches outside saves first that it is
			// about to (FMailMail::SendDue), and finds that when it is run again.
			// One that somebody wants stopped, or a server that has something else to do first, does not begin, nor begin again.
			DoAgainOnClash([&Taken]
			{
				NoteProgress(0, 0);
				DoWork(Taken);
			});
		}
		catch (const FNoUse& Exception)
		{
			Why = Exception.what();
			bNoUse = true;
		}
		catch (const std::exception& Exception)
		{
			Why = Exception.what();
			bNoUse = Here->IsOfNoUse();
		}
		if (!Why.empty())
		{
			EndBadly(Taken, *Here, Why, bNoUse, Problems);
		}
	}

} // namespace Strata::Core::Jobs

namespace Strata::Host
{

	int RunDueJobs(std::string& ErrorText)
	{
		int Ran = 0;
		try
		{
			Core::Jobs::PlanDueActions(ErrorText);
			while (const std::optional<Core::Jobs::FTaken> Job = Core::Jobs::TakeNext())
			{
				Core::Jobs::RunTaken(*Job, ErrorText);
				++Ran;
			}
		}
		catch (const std::exception& Exception)
		{ // the database went away, or an app could not be told that a job failed
			ErrorText += (ErrorText.empty() ? "" : "\n") + std::string(Exception.what());
		}
		return Ran;
	}

} // namespace Strata::Host
