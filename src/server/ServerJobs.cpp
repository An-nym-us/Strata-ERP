// The threads that run background jobs, and the requests that are carried out as one.
#include "basics/AppsChanged.h"
#include "Strata/Host.h"
#include "server/ServerJobs.h"
#include "basics/JobBell.h"
#include <base/models/ir_job.h>
#include "jobs/Jobs.h"
#include "login/PasswordLinks.h"
#include "records/Environment.h"
#include "server/Gate.h"
#include "server/ServerSheets.h"

#include <atomic>
#include <chrono>
#include <iostream>
#include <optional>

namespace Strata::Server
{
	using Core::Jobs::FTaken;

	void TryJob(const std::function<void(std::string&)>& Job)
	{
		std::string Problems;
		try
		{
			Job(Problems);
		}
		catch (const std::exception& Exception)
		{
			Problems = Exception.what();
		}
		if (!Problems.empty())
		{
			std::cerr << "[strata error] " << Problems << "\n";
		}
	}

	namespace
	{

		// How many seconds pass between two rounds of the hourly work.
		constexpr int64_t FollowAppsAfter = 30; // seconds, when no other server said it changed the apps
		std::atomic<int64_t>& HourlyWorkAfter()
		{
			static std::atomic<int64_t> Seconds{3600};
			return Seconds;
		}
		std::atomic<int64_t>& LookAgainAfter()
		{
			static std::atomic<int64_t> Seconds{5};
			return Seconds;
		}

		// The lines of an import that were not saved, under what the columns are called in the file: what a person needs to
		// put them right when the window they chose the file in is long gone.
		FJson LinesNotSaved(const FJson& In, const FJson& Result)
		{
			FJson Rows = FJson::array();
			for (const FJson& Row : Result["failed"])
			{
				Rows.push_back(In["rows"][Row.get<size_t>()]);
			}
			return FJson{{"heads", In.value("heads", FJson::array())}, {"rows", std::move(Rows)}};
		}

		// Carries out a request that was kept: as the person who made it, with every check it would have had then.
		void RunKeptRequest(const FTaken& Job, const Core::Jobs::FFinish& Finish)
		{
			Core::Auth::FWho Who;
			Who.Uid = Job.User;
			Who.Companies = Job.Companies;
			FRequest ClientRequest(Who);
			ClientRequest.LiftTimeLimit();
			try
			{
				const Strata::FEnv Env(ClientRequest.Env()->Raw());
				const FContextScope Lang = Env.WithContext({{"lang", Job.Lang.empty() ? FValue() : FValue(Env.Hold(Job.Lang))}});
				// not fuzzed: written by this server when it took the job in, from a request that ParseBody had read
				const FJson In = FJson::parse(Job.Given);
				FModelClass* const Model = FindModel(ClientRequest, Job.Model);
				if (Job.Method == "/export")
				{
					Finish(ClientRequest.Env(), ExportToFile(ClientRequest, Model, In, Core::Jobs::NoteProgress).dump());
					return;
				}
				FJson Result = ImportRows(ClientRequest, Model, In, Core::Jobs::NoteProgress);
				if (!Result["failed"].empty())
				{
					Result["lines"] = LinesNotSaved(In, Result);
				}
				Finish(ClientRequest.Env(), Result.dump());
			}
			catch (const FProblem& Problem)
			{ // what was asked cannot be done: not later either
				throw Core::Jobs::FNoUse(Problem.Message);
			}
		}

	} // namespace

	FJson KeepForLater(FRequest& ClientRequest, FModelClass* Model, const char* Path, const std::string& Name, const FJson& In)
	{
		if (ClientRequest.Env()->Who.Agent)
		{
			RefuseRequest(403, "an agent does its work at once: nothing is left to run on after it");
		}
		Core::Jobs::SetRequestRunner(RunKeptRequest);
		const Strata::FEnv Env(ClientRequest.Env()->Raw());
		const FRecordset Job = FRecordset(Cast<FIrJob>(Env["ir.job"]).Plan(ClientRequest.All(Model), Path, Name)).Sudo();
		Base::Write(Job, Job.Env().Vals({{"given", Job.Env().Hold(In.dump())}}));
		return FJson{{"job", Job.Id()}};
	}

	void FJobThreads::SetHourlyWorkAfter(int64_t Seconds)
	{
		HourlyWorkAfter() = Seconds;
	}

	void FJobThreads::SetLookAgainAfter(int64_t Seconds)
	{
		LookAgainAfter() = Seconds;
	}

	FJobThreads::FJobThreads(int EverySeconds, int Workers, std::function<void()> Hourly)
	{
		Core::Jobs::SetRequestRunner(RunKeptRequest);
		Threads.emplace_back([this, EverySeconds, EachHour = std::move(Hourly)]
		{ Plan(EverySeconds, EachHour); });
		Threads.emplace_back([this] { // a thread of its own, which nothing slow shares: jobs whose server stays silent are taken over (problem 293)
			while (!Pause(1000))
			{
				// Whoever changes the apps waits for the running work to end: a long job starts over after it. Said here, as
				// the planner may itself be waiting for that change.
				Core::Jobs::Interrupt(IsChangeWaiting());
				TryJob([](std::string&)
				{ Core::Jobs::Beat(); });
			}
		});
		for (int Worker = 0; Worker < Workers; ++Worker)
		{
			Threads.emplace_back([this]
			{ Work(false); });
		}
		if (Workers > 0)
		{
			Threads.emplace_back([this]
			{ Work(true); });
		}
	}

	FJobThreads::~FJobThreads()
	{
		{
			const std::lock_guard Lock(Mutex);
			bStop = true;
		}
		Stopped.notify_all(); // untested: without it a stop only waits out the rest of the second the planner pauses
		Core::Jobs::Interrupt(true);
		for (std::thread& Thread : Threads)
		{
			Core::JobBell::Ring();
			Thread.join();
		}
		Core::Jobs::Interrupt(false);
	}

	bool FJobThreads::Pause(int Milliseconds)
	{
		std::unique_lock Lock(Mutex);
		return Stopped.wait_for(Lock, std::chrono::milliseconds(Milliseconds), [this]
		{ return bStop; });
	}

	void FJobThreads::Plan(int EverySeconds, const std::function<void()>& Hourly)
	{
		using FClock = std::chrono::steady_clock;
		FClock::time_point Planned = FClock::now(), Cleaned = Planned, Followed = Planned;
		while (!Pause(1000))
		{
			const FClock::time_point Moment = FClock::now();
			TryJob([](std::string&)
			{
				const FInside Inside;
				Core::Auth::SendForgotLinks();
			});
			bool bAsked = false;
			TryJob([&bAsked](std::string&)
			{
				const FInside Inside;
				bAsked = Core::Jobs::HasDueTrigger();
			});
			if (bAsked || Moment - Planned >= std::chrono::seconds(EverySeconds)) // untested (>= as >): a moment later does not matter
			{
				Planned = Moment;
				TryJob([](std::string& Problems)
				{
					const FInside Inside;
					Core::Jobs::PlanDueActions(Problems);
				});
				Core::JobBell::Ring();
			}
			// Another server of the database changed its apps: at once when it said so, within a while when it could not (318).
			// untested: this server's own planning thread, which no test drives; FollowStoredApps and the word through Redis are tested by themselves
			if (Core::AppsChanged::TakeHeard() || Moment - Followed >= std::chrono::seconds(FollowAppsAfter)) // untested: every 30 s, which no test waits for; FollowStoredApps is tested by itself
			{
				Followed = Moment; // untested: as above
				TryJob([](std::string& Problems)
				{
					std::string Why;
					if (!Host::FollowStoredApps(Why)) // untested: as above
					{
						Problems = // untested: as above
							"the change of apps that another server made was not taken up: " + Why;
					}
				});
			}
			if (Moment - Cleaned >= std::chrono::seconds(HourlyWorkAfter())) // untested (>= as >): a moment later does not matter
			{
				Cleaned = Moment;
				Hourly();
			}
		}
	}

	void FJobThreads::Work(bool bListens)
	{
		while (!Pause(0))
		{
			bool bTook = false;
			TryJob([&bTook, bListens](std::string& Problems)
			{
				const FInside Inside;
				const std::optional<FTaken> Job = Core::Jobs::TakeNext(bListens);
				bTook = Job.has_value();
				if (Job)
				{
					Core::Jobs::RunTaken(*Job, Problems);
				}
			});
			if (!bTook) // untested (never so): without the wait the thread only asks again at once
			{
				Core::JobBell::Wait(std::chrono::seconds(LookAgainAfter())); // untested: as above
			}
		}
	}

} // namespace Strata::Server
