// Background jobs: which job is next, running it as the person who started it, and what is written down of it.
#include "jobs/Jobs.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "access/Access.h"
#include "basics/Crypto.h"
#include "basics/FairTurns.h"
#include "basics/HeldMemory.h"
#include "basics/KeptToTheEnd.h"
#include "basics/OutsideJson.h"
#include "basics/OutsideText.h"
#include "basics/ProcessorLimit.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include "Strata/Host.h"
#include "jobs/RunningJobs.h"
#include "records/CurrentClasses.h"
#include "records/EnvParts.h"
#include "records/SavedWork.h"
#include "storage/Clashes.h"
#include <base/models/ir_job.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core::Jobs
{
	const char* FNoUse::what() const noexcept
	{
		return FError::what();
	}

	namespace
	{

		// How long after a failure the job has its next try, in seconds; the last counts for all that follow.
		constexpr std::array<int, 4> Waits = {{60, 300, 1800, 7200}};
		// A job whose server has not been heard of for this long is taken by another.
		constexpr int LostAfterSeconds = 120;

		std::atomic<FRequestRunner> GRunner{nullptr};
		std::atomic<int64_t> GMostWork{0};               // LimitWork, in milliseconds
		std::atomic<int> GMostEach{FTurnRules::NoBound}; // LimitEach

		// The places at work that people's jobs have on this server, by the person.
		FFairTurns& Places()
		{
			static TKeptToTheEnd<FFairTurns> const Turns([]() noexcept
			{ return FTurnRules{.MostEach = GMostEach.load()}; });
			return *Turns; // counts and who waits: memory alone
		}
		// A place for one more job of this person, held for as long as `Place` is. False when they have as many as they may.
		bool TakePlace(st_id Person, std::shared_ptr<void>& Place)
		{
			if (Person == 0)
			{
				return true; // the server's own work
			}
			if (Places().Take(Person, std::chrono::milliseconds::zero()) != ECame::Mine)
			{
				return false;
			}
			Place = std::shared_ptr<void>(&Places(), [Person](void*)
			{ Places().Leave(Person); });
			return true;
		}

		std::string TextOf(const FRecordset& Record, const char* Field)
		{
			const FValue Value = Record.Get(Field);
			return Value.IsNull() ? std::string() : std::string(Value.AsStr());
		}

		// The job is over, or waits for its next try: what `Values` says, and that nobody runs it.
		void WriteEnd(const FRecordset& Job, FVals Values)
		{
			Values.Set("date_done", Now());
			Values.Set("stopping", false);
			Base::Write(Job, Values);
		}

		// A scheduled action keeps when it last ran and how often in a row it failed. While somebody changes the action, in a
		// save that stays open, the job ends without that.
		void NoteOnAction(const Strata::FEnv& Env, st_id Cron, const std::string& Problem)
		{
			const FContextScope ArchivedToo = Env.WithContext({{"active_test", false}});
			if (KeepRow(Env["ir.cron"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Cron}}) != EKept::Mine)
			{
				return;
			}
			const FRecordset Action = Env["ir.cron"].Browse({Cron});
			FVals Values = Env.Vals({{"lastcall", Now()}, {"failure_count", Problem.empty() ? int64_t{0} : Action.Get("failure_count").AsInt() + 1}});
			if (!Problem.empty())
			{
				Values.Set("last_error", Problem);
			}
			Base::Write(Action, Values);
		}

		// Keeps the job's row to this transaction while this server still runs it: the same take, still running. Gone when
		// another server took it over, or when its end was saved though the answer to that commit was lost (problem 292).
		EKept KeepWhileOurs(const FRecordset& Jobs, const FTaken& Taken)
		{
			return KeepRow(Jobs, FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Taken.Id}, {.Field = "takes", .OperatorCode = ST_EQ, .Value = Taken.Takes}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "running"}});
		}

		// The job has failed for good. If it was removing records in steps (ir.deletion), what it had not removed is there
		// again, with the same save that says it failed: nothing stays hidden that nobody is going to remove.
		void ShowWhatWasNotDeleted(const FRecordset& Job)
		{
			Base::Unlink(Base::Search(Job.Env()["ir.deletion"], FDomain{{.Field = "job_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Job.Id())}}));
		}

		// Failed for good, or to be tried again after a while; nothing when the job is no longer this server's. Where somebody
		// keeps its row all the while it stays as it is: nobody says any more that it lives, so it is taken again as a lost one.
		void WriteFailure(const FTaken& Taken, const std::string& Problem, bool bNoUse)
		{
			const FSystemEnv System(FSystemEnv::EClasses::Any);
			if (KeepWhileOurs(System.Env["ir.job"], Taken) != EKept::Mine)
			{
				return;
			}
			const FRecordset Job = System.Job(Taken.Id);
			const int64_t Failures = Job.Get("failures").AsInt() + 1;
			const bool bOver = bNoUse || Failures >= Job.Get("most_tries").AsInt();
			const size_t Wait = std::min(NumberAs<size_t>(Failures), Waits.size()) - 1;
			WriteEnd(Job, System.Env.Vals({{"state", bOver ? "failed" : "waiting"}, {"problem", Problem}, {"failures", Failures}, {"nextcall", Now().AddSeconds(Waits.at(Wait))}}));
			if (Taken.Cron != 0)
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
			Base::Unlink(Base::Search(Env["ir.job"], FDomain{{.Field = "cron_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Taken.Cron)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}, {.Field = "id", .OperatorCode = ST_NE, .Value = Taken.Id}}));
		}

	} // namespace

	void WriteDone(const FTaken& Taken, FEnv& Env, const std::string& Result)
	{
		static const st_name JobName = MakePermanentName("ir.job");
		const FRecordset Job = ModelOf(&Env, JobName).Sudo().Browse({Taken.Id});
		FRunningJob& Here = *FRunningJob::OnThisThread();
		const EKept Kept = KeepWhileOurs(Job, Taken);
		if (Kept == EKept::Gone) // also when the job was deleted meanwhile
		{
			Here.MarkLost();
			throw FError("another server has taken this job over");
		}
		if (Kept == EKept::Held)
		{
			throw FError(std::string(RefusalWords("55P03")));
		}
		const Strata::FEnv Work = Job.Env();
		WriteEnd(Job, Work.Vals({{"state", "done"}, {"problem", FValue()}, {"given", FValue()}, {"given_bytes", static_cast<int64_t>(Result.size())}, {"result", Result.empty() ? FValue() : FValue(Work.Hold(Result))}, {"done_count", Here.DoneCount()}, {"total_count", Here.TotalCount()}}));
		if (Taken.Cron != 0)
		{
			NoteOnAction(Work, Taken.Cron, "");
			ForgetEarlierRuns(Work, Taken);
		}
	}

	namespace
	{
		// The end of a job is saved together with its work, and only by the server that took it last
		void Finish(const FTaken& Taken, FEnv* Env, const std::string& Result)
		{
			WriteDone(Taken, RequirePointed(Env), Result);
			RequirePointed(Env).Commit();
		}

		// Calls a method of an app, as the person who asked for it.
		void CallMethod(const FTaken& Taken, const FFinish& End)
		{
			const Host::FEnvPtr Handle = (Taken.User != 0) ? Host::NewEnvAs(Taken.User) : Host::NewEnv();
			FEnv* Env = Owner(Handle.get());
			Env->Transaction.LimitTime(NumberAs<int>(WorkLimit().count()));
			if (!Taken.Companies.empty()) // none: all of theirs
			{
				WorkIn(Env, Taken.Companies, true);
			}
			const Strata::FEnv Own(Handle.get());
			// review: whether every place that plans a job under sudo means it, and whether only the server can make or change the row that says so
			const Strata::FEnv Work = Taken.bAsSystem ? Own.Sudo() : Own;
			const FContextScope Lang = Work.WithContext({{"lang", Taken.Lang.empty() ? FValue() : FValue(Work.Hold(Taken.Lang))}});
			Work[Taken.Model].Browse(Taken.Records.data(), NumberAs<uint32_t>(Taken.Records.size())).CallDynamic(Taken.Method);
			End(Env, "");
		}

		// Whoever started it may have been archived since: their work does not go on without them.
		void RequireActive(const FTaken& Taken)
		{
			const FSystemEnv System;
			if ((Taken.User != 0) && !System.Env["res.users"].Browse({Taken.User}).Get("active").AsBool())
			{
				throw FNoUse(FLocText("Base", "JobOfArchivedUser", "Whoever started this does not work here any more."));
			}
		}

		// Does what the job is for; whatever does it ends it with Finish().
		void DoWork(const FTaken& Taken)
		{
			RequireActive(Taken);
			if ((Taken.Cron != 0) && !MayBeScheduled(Taken.Method)) // an action from before ir.cron asked this
			{
				throw FNoUse(NotSchedulable());
			}
			const FFinish End = [&Taken](FEnv* Env, const std::string& Result)
			{ Finish(Taken, Env, Result); };
			const FRequestRunner RunRequest = GRunner;
			if (!Taken.Method.starts_with('/'))
			{
				CallMethod(Taken, End);
			}
			else if (RunRequest != nullptr)
			{
				RunRequest(Taken, End);
			}
			else
			{
				throw FNoUse("only a server runs this");
			}
		}

		// Why a job failed. Whoever started it reads why it was refused; of what broke only the log tells more (463).
		struct FReason
		{
			std::string Shown, Logged;

			explicit FReason(const std::exception& Why)
				: Shown(Detail::IsFault(&Why) ? FLocText("Base", "JobBroke", "It could not be carried out. The server's log says why.").ToString() : PlainText(Why.what(), EReader::Page)), Logged(ForLog(Why))
			{
			}
		};

		// It did not end well: stopped by somebody, given up because the server goes, taken over, or failed.
		void EndBadly(const FTaken& Taken, const FRunningJob& Here, const FReason& Why, bool bNoUse, std::string& Problems)
		{
			if (Here.IsLost())
			{
				return; // the job is another server's now
			}
			if (Here.HasGivenUp())
			{
				const FSystemEnv System(FSystemEnv::EClasses::Any);
				if (KeepWhileOurs(System.Env["ir.job"], Taken) == EKept::Mine)
				{
					WriteEnd(System.Job(Taken.Id), System.Env.Vals({{"state", Here.IsToStop() ? "stopped" : "waiting"}}));
				}
				System.Env.Commit();
				return;
			}
			Problems += (Problems.empty() ? "" : "\n") + std::string((Taken.Cron != 0) ? "scheduled job '" : "job '") + PlainText(Taken.Name, EReader::Log) + "': " + Why.Logged;
			WriteFailure(Taken, Why.Shown, bNoUse);
		}

		// Whether a job that says nothing was lost, asked by somebody whose own question waited this long. Not for a few seconds
		// after a long wait: whoever changes the classes keeps every server waiting, those too that are to say that their jobs live,
		// and these say it a moment after it.
		// untested: nothing waits in a test for as long as a server may say nothing
		// review: somebody who comes to ask only in the last seconds of such a wait does not notice it
		bool IsSilenceTelling(std::chrono::steady_clock::duration Waited)
		{
			constexpr std::chrono::seconds LongWait{10};
			static constinit std::atomic<int64_t> LongWaitEnded{-3600}; // in seconds of this clock: long ago
			const auto Seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
			if (Waited > LongWait)
			{
				LongWaitEnded = Seconds;
			}
			return Seconds - LongWaitEnded > LongWait.count();
		}

		// Jobs that wait and whose time has come, and those whose server was lost.
		FDomain MayBeTaken(const FSystemEnv& System)
		{
			const auto Asked = std::chrono::steady_clock::now();
			const FDatetimeValue There = System.DatabaseNow();
			const FDomain Ready{{.Field = "state", .OperatorCode = ST_EQ, .Value = "waiting"}, {.Field = "nextcall", .OperatorCode = ST_LE, .Value = Now()}};
			const FDomain Lost{{.Field = "state", .OperatorCode = ST_EQ, .Value = "running"}, {.Field = "seen_at", .OperatorCode = ST_LT, .Value = There.AddSeconds(-LostAfterSeconds)}};
			return IsSilenceTelling(std::chrono::steady_clock::now() - Asked) ? Ready || Lost : Ready;
		}

		// Whose jobs there are among those that may be taken, in the order they get their turn: the server's own work (0) first,
		// which is little and what everybody waits for (letters, scheduled actions), then whoever's last job began the longest
		// ago. So one person's many jobs wait for each other and not everybody else for them (545).
		std::vector<st_id> OwnersInTurn(const FDomain& Kind)
		{
			const FSystemEnv System;
			const FRecordset Jobs = System.Env["ir.job"];
			struct FOwner
			{
				int64_t LastBegan = 0, WaitsSince = 0;
				st_id Id = 0;
				auto operator<=>(const FOwner&) const = default;
			};
			const auto MomentIn = [](const FValue& Moment) // 0: none
			{ return Moment.IsNull() ? int64_t{0} : Moment.AsDatetime().Micros; };
			std::map<st_id, FOwner> Owners;
			std::vector<st_id> People;
			for (const std::vector<FValue>& Row : Jobs.ReadGroup(Kind && MayBeTaken(System), {"user_id"}, {"nextcall:min"}))
			{
				const st_id Id = Row.at(0).IsNull() ? 0 : Row.at(0).AsInt();
				Owners[Id] = {.LastBegan = 0, .WaitsSince = MomentIn(Row.at(1)), .Id = Id};
				if (Id != 0)
				{
					People.push_back(Id);
				}
			}
			for (const std::vector<FValue>& Row : Jobs.ReadGroup(FDomain{{.Field = "user_id", .OperatorCode = ST_IN, .Value = FValue::Ids(People)}}, {"user_id"}, {"date_started:max"}))
			{
				Owners.at(Row.at(0).AsInt()).LastBegan = MomentIn(Row.at(1));
			}
			std::set<FOwner> InTurn;
			for (const auto& [Id, Owner] : Owners)
			{
				InTurn.insert((Id != 0) ? Owner : FOwner{});
			}
			std::vector<st_id> Out;
			std::ranges::transform(InTurn, std::back_inserter(Out), &FOwner::Id);
			return Out;
		}

		// Takes a job whose row this transaction keeps. None when it is given up: its server was lost too often, or what it is to work
		// on cannot be read (it does not run on nothing, nor in all companies instead).
		std::optional<FTaken> Take(const FSystemEnv& System, const FRecordset& Job)
		{
			const st_id Id = Job.Id();
			const bool bLost = Job.Get("state").AsStr() == "running";
			const int64_t Takes = Job.Get("takes").AsInt() + 1;
			const int64_t Failures = Job.Get("failures").AsInt() + static_cast<int64_t>(bLost);
			const std::optional<std::vector<st_id>> Records = KeptList<st_id>(TextOf(Job, "record_ids"));
			const std::optional<std::vector<st_id>> Companies = KeptList<st_id>(TextOf(Job, "companies"));
			const bool bReadable = Records.has_value() && Companies.has_value();
			const bool bGivenUp = !bReadable || (bLost && Failures >= Job.Get("most_tries").AsInt()); // it may be what stops the servers
			FVals Values = System.Env.Vals({{"state", "running"}, {"failures", Failures}, {"date_started", Now()}, {"seen_at", System.DatabaseNow()}, {"takes", Takes}, {"done_count", 0}, {"total_count", 0}});
			if (bGivenUp)
			{
				// With its end, for ClearOld, and a new take, so that the server that ran it last, should it come back, cannot
				// save it as done once everybody was told it failed (F42).
				Values = System.Env.Vals({{"state", "failed"}, {"failures", Failures}, {"takes", Takes}, {"date_done", Now()}, {"problem", bReadable ? "The server stopped each time while it ran." : "What it was to work on cannot be read."}});
			}
			Base::Write(Job, Values);
			if (bGivenUp)
			{
				ShowWhatWasNotDeleted(Job);
				const FBesideWork Ended; // it is not taken again, whoever looks for the next one once more
				System.Env.Commit();
				System.GoOnWithAnyClasses(); // that it failed is saved, and nobody would say it later
				Cast<FIrJob>(Job).TellFailed();
				System.Env.Commit();
				return std::nullopt;
			}
			// All read before it is saved that the job runs: another transaction could be refused, and nobody would run it until it is taken for lost.
			FTaken Taken{.Id = Id, .User = Job.Related("user_id").Id(), .Cron = Job.Related("cron_id").Id(), .Takes = Takes, .bAsSystem = Job.Get("as_system").AsBool(), .Name = TextOf(Job, "name"), .Model = TextOf(Job, "model_name"), .Method = TextOf(Job, "method_name"), .Lang = TextOf(Job, "lang"), .Given = TextOf(Job, "given"), .Records = Records.value_or(std::vector<st_id>()), .Companies = Companies.value_or(std::vector<st_id>())};
			System.Env.Commit();
			return Taken;
		}

		// The next job of this person, or of the server's own (0).
		// review: found and kept in one step (TakeFree): a job whose row somebody else keeps is passed over, neither waited for
		// (521) nor taken as it was before they had it (248)
		std::optional<FTaken> TakeOneOf(st_id Owner, const FDomain& Kind)
		{
			std::optional<FTaken> Taken;
			while (true)
			{
				const FSystemEnv System;
				const FDomain Theirs{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = (Owner != 0) ? FValue::Ref(Owner) : FValue()}};
				const FRecordset Job = System.Env["ir.job"].TakeFree((Kind && Theirs && MayBeTaken(System)).OrderBy("nextcall, id").Limit(1));
				if (Job.IsEmpty())
				{
					return Taken;
				}
				Taken = Take(System, Job);
				if (Taken)
				{
					return Taken;
				}
			}
		}

	} // namespace

	void SetRequestRunner(FRequestRunner Runner) noexcept
	{
		GRunner = Runner;
	}

	void LimitWork(std::chrono::milliseconds Most) noexcept
	{
		GMostWork = Most.count();
	}

	std::chrono::milliseconds WorkLimit() noexcept
	{
		return std::chrono::milliseconds(GMostWork.load());
	}

	std::string NotSchedulable()
	{
		return NSLOCTEXT("Base", "NotSchedulable", "A scheduled action calls a method that an app made for it: one the model has, whose name starts with _cron_.").ToString();
	}

	std::string TooManyKept()
	{
		return NSLOCTEXT("Base", "TooManyKept", "Too much of yours is waiting to be done in the background: go on when some of it is over.").ToString();
	}

	void LimitEach(int Most) noexcept
	{
		GMostEach = Most;
	}

	namespace
	{
		// These jobs, which are over, let go of what was sent with them and of what came of them. One that was done says so: nobody
		// may have looked at its result yet.
		void LetGo(const FRecordset& Over)
		{
			const Strata::FEnv System = Over.Env();
			const FRecordset Done = Over.Filtered([](const FRecordset& Job)
			{ return Job.Get("state").AsStr() == "done"; });
			Base::Write(Done, System.Vals({{"problem", System.Hold(NSLOCTEXT("Base", "ResultLetGo", "What came of this, like the lines that were left out, was let go of to make room for newer ones. What it saved is saved.").ToString())}}));
			Base::Write(Over, System.Vals({{"given", FValue()}, {"result", FValue()}, {"given_bytes", 0}}));
		}
	} // namespace

	// review: counted where it is asked for alone, under a name that only one request of the person has at a time; what goes
	// here goes from jobs that are over, the oldest first, and never from the one that is to be done again (`Again`). What came
	// of a job may be longer than what was sent with it, so the sum may pass the most until the next is kept
	bool HasRoomToKeep(const Strata::FEnv& System, st_id Person, int64_t Bytes, st_id Again)
	{
		System.LockKey("ir.job kept for " + std::to_string(Person));
		const FDomain Kept{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Person)}, {.Field = "method_name", .OperatorCode = ST_EQ_LIKE, .Value = "/%"}};
		const FDomain ToDo = FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "waiting"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "running"}};
		const FRecordset Jobs = System["ir.job"];
		if (Base::SearchCount(Jobs, Kept && ToDo) >= MostKeptRequests)
		{
			return false;
		}
		const FValue Sum = Jobs.ReadGroup(Kept, {}, {"given_bytes:sum"}).at(0).at(0);
		int64_t TooMany = Bytes + (Sum.IsNull() ? 0 : Sum.AsInt()) - MostKeptBytes;
		if (TooMany <= 0)
		{
			return true;
		}
		std::vector<st_id> Forgotten;
		const FDomain Over = FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "failed"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "stopped"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}};
		for (const FRecordset&& Job : Base::Search(Jobs, (Kept && Over && FDomain{{.Field = "id", .OperatorCode = ST_NE, .Value = Again}} && FDomain{{.Field = "given_bytes", .OperatorCode = ST_GT, .Value = 0}}).OrderBy("id")))
		{
			TooMany -= Job.Get("given_bytes").AsInt();
			Forgotten.push_back(Job.Id());
			if (TooMany <= 0)
			{
				LetGo(Jobs.Browse(Forgotten.data(), NumberAs<uint32_t>(Forgotten.size())));
				return true;
			}
		}
		return false;
	}

	FRecordset KeepRequest(const FRecordset& Records, std::string_view Path, std::string_view Name, const std::string& Given)
	{
		const Strata::FEnv Env = Records.Env();
		FRecordset Job = Env["ir.job"]; // none yet
		const auto Bytes = NumberAs<int64_t>(Given.size());
		// access: counts what this person has kept, nobody else's
		if (HasRoomToKeep(Env.Sudo(), RequirePointed(Owner(Env.Raw())).Who.Uid, Bytes))
		{
			Job = Cast<FIrJob>(Job).Plan(Records, Path, Name).Sudo(); // access: the one just made for them
			Base::Write(Job, Job.Env().Vals({{"given", Job.Env().Hold(Given)}, {"given_bytes", Bytes}}));
		}
		return Job;
	}

	std::optional<FTaken> TakeNext(std::optional<bool> bListens)
	{
		std::optional<FTaken> Taken;
		if (IsInterrupted())
		{
			return Taken;
		}
		const FDomain Kind = bListens ? FDomain{{.Field = "listens", .OperatorCode = ST_EQ, .Value = *bListens}} : FDomain();
		for (const st_id Owner : OwnersInTurn(Kind))
		{
			std::shared_ptr<void> Place;
			if (!TakePlace(Owner, Place))
			{
				continue;
			}
			Taken = TakeOneOf(Owner, Kind);
			if (Taken)
			{
				Taken->Place = std::move(Place);
				return Taken;
			}
		}
		return Taken;
	}

	void RunTaken(const FTaken& Taken, std::string& Problems)
	{
		const auto Here = std::make_shared<FRunningJob>(Taken.Id, Taken.Takes);
		std::optional<FReason> Why;
		bool bNoUse = false;
		std::optional<FProcessorLimit> Limit(std::in_place, WorkLimit());
		std::optional<FWholeWork> Whole(std::in_place);
		try
		{
			const FRunningJob::FTurn Turn(Here);
			// Each time in an environment of its own, so on what is stored now. What a job did outside the database before it
			// clashed is done again with it, as it is after any failure: a method that reaches outside saves first that it is
			// about to (FMailMail::SendDue), and finds that when it is run again.
			// One that somebody wants stopped, or a server that has something else to do first, does not begin, nor begin again.
			DoAgainOnClash([&Taken]
			{
				const FHeldMemory Memory; // of each try, as a request's
				NoteProgress(0, 0);
				DoWork(Taken);
			});
		}
		catch (const FNoUse& Exception)
		{
			Why.emplace(Exception);
			bNoUse = true;
		}
		catch (const std::exception& Exception)
		{
			Why.emplace(Exception);
			bNoUse = Here->IsOfNoUse();
		}
		Crypto::ForgetLastDigest();
		bNoUse = bNoUse || Limit->WasReached();
		Limit.reset(); // what is written down of its end is not the job's own work
		// review: a job that saves as it goes ends badly here, also where it would find what it had done if it were run again
		if (Why && Whole->HasOtherClasses())
		{
			Here->EndForOtherClasses(Whole->HasSaved());
			bNoUse = Here->IsOfNoUse();
			Why.emplace(FError(Whole->HasSaved() ? SavedInPart : std::string(OtherClassesWords())));
		}
		Whole.reset(); // nor is it a part of its whole
		if (Why)
		{
			EndBadly(Taken, *Here, *Why, bNoUse, Problems);
		}
	}

} // namespace Strata::Core::Jobs

namespace Strata::Host
{

	// Each step is a whole of its own: what one action or job saved does not keep the next from being tried once more.
	int RunDueJobs(std::string& ErrorText)
	{
		int Ran = 0;
		try
		{
			std::string Problems;
			Core::AskWithCurrentClasses([&Problems]
			{
				Problems.clear(); // of a try that is done again
				Core::Jobs::PlanDueActions(Problems);
			});
			ErrorText += Problems;
			while (true)
			{
				std::optional<Core::Jobs::FTaken> Job;
				Core::AskWithCurrentClasses([&Job]
				{ Job = Core::Jobs::TakeNext(); });
				if (!Job)
				{
					break;
				}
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
