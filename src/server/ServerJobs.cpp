// The threads that run background jobs, and the requests that are carried out as one.
#include "basics/AppsChanged.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "basics/FairTurns.h"
#include "basics/JobBell.h"
#include "basics/KeptToTheEnd.h"
#include "basics/MemoryLimits.h"
#include "basics/OutsideText.h"
#include "basics/WithoutThrowing.h"
#include "basics/WorkMeasure.h"
#include "jobs/Jobs.h"
#include "jobs/RunningJobs.h"
#include "login/Auth.h"
#include "login/PasswordLinks.h"
#include "mounting/AppsTurn.h"
#include "records/Connections.h"
#include "records/CurrentClasses.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "server/Gate.h"
#include "server/ServerInput.h"
#include "server/ServerJobs.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "server/ServerSheets.h"
#include "storage/Store.h"
#include <base/models/ir_job.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace Strata::Server
{
	using Core::Jobs::FTaken;

	void TryJob(const std::function<void(std::string&)>& Job)
	{
		std::string Problems;
		try
		{
			Core::DoWithCurrentClasses([&]
			{
				Problems.clear(); // of a try before this one
				Job(Problems);
			}, TakeUpClasses, 2);
		}
		catch (const std::exception& Exception)
		{
			Problems = Exception.what();
		}
		if (!Problems.empty() && !Core::IsOtherClasses(Problems)) // why they could not be taken up is said there, once (FollowInTurn)
		{
			std::cerr << "[strata error] " << Problems << "\n";
		}
	}

	void TryJobInside(const std::function<void(std::string&)>& Job)
	{
		TryJob([&Job](std::string& Problems)
		{
			const FInside Inside(Gate());
			if (!Core::IsLeftBehind())
			{
				Job(Problems);
			}
		});
	}

	namespace
	{
		// Takes the change up once the requests at work have ended. Gives why it could not, "" when it could; `bBusy`: they did not end.
		std::string FollowAlone(bool& bBusy)
		{
			std::string Why;
			try
			{
				const FAlone Alone(Gate());
				Host::FollowStoredApps(Why); // what it met is in Why
			}
			catch (const FProblem& Busy)
			{
				bBusy = true;
				Why = Busy.what();
			}
			return Why;
		}

		// One thread follows at a time; the others wait, and then find that the change is taken up.
		std::timed_mutex& Following()
		{
			static Core::TKeptToTheEnd<std::timed_mutex> const One;
			return *One;
		}

		struct FFollowed
		{
			bool bOther = false;     // the database still is worked with other classes than this server has
			bool bSoonAgain = false; // the next look is better soon
		};
		// One look and what it leads to, by whoever holds Following(). `bWaits`: a change that is about to end is waited for, as
		// nobody can be answered before it is taken up (FollowStoredApps waits for the turn, and not for long).
		// review: from when it is known that the change cannot be taken up nobody is let in, also while another server goes on changing
		// the apps; until somebody looks, each transaction finds out by itself (FTransaction), and comes here through TakeUpClasses
		FFollowed FollowInTurn(std::string& Problems, bool bWaits)
		{
			static Core::TKeptToTheEnd<std::string> const LastSaid;
			std::string& Said = *LastSaid; // what the last look met: words
			const Core::FAppsLook Look = Core::LookAtStoredApps();
			std::string Why = Look.WhyNot;
			FFollowed Out{.bOther = Look.bOther, .bSoonAgain = Look.bTurnHeld};
			if (Look.CanFollow() || (bWaits && Look.bOther && Look.WhyNot.empty()))
			{
				Why = FollowAlone(Out.bSoonAgain);
				Out.bOther = !Why.empty() || Core::LookAtStoredApps().bOther; // it may have been another server's turn: nothing is known then
			}
			if (!Why.empty() || !Out.bOther)
			{
				Core::NoteLeftBehind(Out.bOther);
			}
			if (!Why.empty() && Why != Said)
			{
				Problems = "nobody is answered from the database until this server can take up the change of apps that another server made: " + Why;
			}
			Said = std::move(Why);
			return Out;
		}
	} // namespace

	bool FollowOtherServers(std::string& Problems)
	{
		const std::scoped_lock<std::timed_mutex> Lock(Following());
		return FollowInTurn(Problems, false).bSoonAgain;
	}

	// review: many at once. Each asks the database once when it is its turn here, one after the other, on a connection beyond
	// those that requests share; none of them holds anything of its own request meanwhile
	void TakeUpClasses()
	{
		const std::unique_lock<std::timed_mutex> Lock(Following(), std::chrono::milliseconds(GatePatience));
		bool bOther = true;
		if (Lock.owns_lock())
		{
			std::string Problems;
			try
			{
				bOther = FollowInTurn(Problems, true).bOther;
			}
			catch (const std::exception& Exception)
			{
				Problems = "the classes another server made could not be taken up: " + Core::ForLog(Exception);
			}
			if (!Problems.empty())
			{
				std::cerr << "[strata error] " << Problems << "\n";
			}
		}
		if (bOther)
		{
			Core::AppsChanged::HeardFromAnother(); // the planner looks again at its next second
			throw FProblem(503, std::string(Core::OtherClassesWords()), "busy");
		}
	}

	namespace
	{

		// How many seconds pass between two rounds of the hourly work.
		constexpr int64_t FollowAppsAfter = 30; // seconds, when no other server said it changed the apps
		std::atomic<int64_t>& HourlyWorkAfter() noexcept
		{
			static std::atomic<int64_t> Seconds{3600};
			return Seconds;
		}
		std::atomic<int64_t>& LookAgainAfter() noexcept
		{
			static std::atomic<int64_t> Seconds{5};
			return Seconds;
		}
		std::atomic<FJobThreads::FWork>& BeforeEachBeat() noexcept
		{
			static std::atomic<FJobThreads::FWork> Work = nullptr;
			return Work;
		}

		// Does the work in a transaction of the system's own, and commits it (FSwarm::FInTransaction).
		void InSystemTransaction(const std::function<void(Core::IStore&)>& Work)
		{
			// access: the list of servers alone, which no model reaches; nobody asked for it. So no classes say anything of it
			const Core::Jobs::FSystemEnv System(Core::Jobs::FSystemEnv::EClasses::Any);
			Work(Core::Owner(System.Env.Raw())->Store());
			System.Env.Commit();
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
			if (Job.Given.empty())
			{
				throw Core::Jobs::FNoUse(NSLOCTEXT("Base", "GivenLetGo", "What was sent with this was let go of to make room for newer ones: start it anew.").ToString());
			}
			const Core::FWorkMeasure Measure; // a file it makes counts as an answer does; how long it may take is a job's own (WorkLimit)
			Core::Auth::FWho Who;
			// review: what of the first request does not come along: roles and companies changed since, a key or an agent with narrower rights
			Who.Uid = Job.User;
			Who.Companies = Job.Companies;
			FRequest ClientRequest(Who);
			ClientRequest.LimitAsJob();
			try
			{
				const Strata::FEnv Env(ClientRequest.Env()->Raw());
				const FContextScope Lang = Env.WithContext({{"lang", Job.Lang.empty() ? FValue() : FValue(Env.Hold(Job.Lang))}});
				const FJson In = ReadBody(Job.Given, true); // written by this server when it took the job in, and counted as the request it was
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
				ClientRequest.AskBeforeLosingAccess(); // nobody is there to be asked: the job fails, says so, and saves nothing
				Finish(ClientRequest.Env(), Result.dump());
			}
			catch (const FProblem& Problem)
			{ // what was asked cannot be done: not later either
				throw Core::Jobs::FNoUse(Problem.what());
			}
			catch (const Core::FTooLargeToRead& Problem)
			{ // nor is it any smaller later
				throw Core::Jobs::FNoUse(Problem.what());
			}
			catch (const FError& Problem)
			{ // the file is made by a method of ir.attachment, through which only the words of an error come
				if (Problem.what() == std::string_view(Core::FStoreFull().what()))
				{
					Core::Jobs::NoteNoUse(); // somebody has to make room first: they are told now, not after five tries (785)
				}
				throw;
			}
		}

	} // namespace

	FJson KeepForLater(const FRequest& ClientRequest, FModelClass* Model, const char* Path, const std::string& Name, const FJson& In)
	{
		Core::Jobs::SetRequestRunner(RunKeptRequest);
		const Strata::FEnv Env(ClientRequest.Env()->Raw());
		const std::string Given = In.dump();
		const auto Bytes = NumberAs<int64_t>(Given.size());
		// access: counts what this person has kept, nobody else's
		if (!Core::Jobs::HasRoomToKeep(Env.Sudo(), ClientRequest.Env()->Who.Uid, Bytes))
		{
			RefuseRequest(429, Core::Jobs::TooManyKept());
		}
		const FRecordset Job = Cast<FIrJob>(Env["ir.job"]).Plan(ClientRequest.All(Model), Path, Name).Sudo(); // access: the one just made for them
		Base::Write(Job, Job.Env().Vals({{"given", Job.Env().Hold(Given)}, {"given_bytes", Bytes}}));
		return FJson{{"job", Job.Id()}};
	}

	void FJobThreads::SetHourlyWorkAfter(int64_t Seconds) noexcept
	{
		HourlyWorkAfter() = Seconds;
	}

	void FJobThreads::SetLookAgainAfter(int64_t Seconds) noexcept
	{
		LookAgainAfter() = Seconds;
	}

	void FJobThreads::SetBeforeEachBeat(FWork Work) noexcept
	{
		BeforeEachBeat() = Work;
	}

	FJobThreads::FJobThreads(int EverySeconds, int Workers, std::function<void()> Hourly)
	{
		Core::Jobs::SetRequestRunner(RunKeptRequest);
		Core::SetClassesFollower(TakeUpClasses); // whatever else this program does: requests are answered in it now
		Core::Jobs::LimitEach(std::max(2, Workers) - 1);
		Planner = Begin("planning the jobs", bStop, [this, EverySeconds, EachHour = std::move(Hourly)]
		{ Plan(EverySeconds, EachHour); });
		Beating = Begin("keeping the running jobs alive", bJobsEnded, [this]
		{ KeepJobsAlive(); });
		for (int Worker = 0; Worker < Workers; ++Worker)
		{
			Working.push_back(Begin("doing the jobs", bStop, [this]
			{ Work(false); }));
		}
		if (Workers > 0)
		{
			Working.push_back(Begin("doing the jobs of the server", bStop, [this]
			{ Work(true); }));
		}
	}

	std::thread FJobThreads::Begin(const char* Doing, const bool& bOver, std::function<void()> Work)
	{
		return std::thread(Core::ForLastingThread(Doing, std::move(Work), [this, &bOver](std::chrono::milliseconds Rest)
		{ return Pause(Rest, bOver); }));
	}

	void FJobThreads::End(std::thread& Thread) noexcept
	{
		Core::WithoutThrowing("waking the threads of the jobs", Core::JobBell::RingHere); // these alone: telling other servers may ask for memory, which nobody could be told is missing here
		Core::WithoutThrowing("ending a thread of the jobs", [&Thread]
		{ Thread.join(); });
	}

	// A running job may take long to come to its next step. Another server is the Dom meanwhile, and leaves the job to this one,
	// which goes on saying that it lives.
	FJobThreads::~FJobThreads()
	{
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			bStop = true;
			Core::WithoutThrowing("breaking the running jobs off", [] // in one step: the beat asks for bStop before it says anything else (KeepJobsAlive)
			{ Core::Jobs::Interrupt(true); });
		}
		Stopped.notify_all(); // untested: without it a stop only waits out the rest of the second the planner pauses
		End(Planner);
		Core::WithoutThrowing("leaving the servers of the database", [this]
		{ Swarm.Leave(InSystemTransaction); });
		for (std::thread& Thread : Working)
		{
			End(Thread);
		}
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			bJobsEnded = true;
		}
		Stopped.notify_all(); // untested: as above
		End(Beating);
		Core::WithoutThrowing("leaving the jobs to whoever comes next", []
		{
			Core::Jobs::Interrupt(false);
			Core::Jobs::LimitEach(Core::FTurnRules::NoBound);
			Core::SetClassesFollower({});
		});
	}

	bool FJobThreads::Pause(std::chrono::milliseconds Rest, const bool& bOver)
	{
		std::unique_lock<std::mutex> Lock(Mutex);
		return Stopped.wait_for(Lock, Rest, [&bOver]() noexcept
		{ return bOver; });
	}

	void FJobThreads::KeepJobsAlive()
	{
		const Core::FWithoutHurry Patient;
		while (!Pause(std::chrono::seconds(1), bJobsEnded))
		{
			if (const FWork Before = BeforeEachBeat())
			{
				Before();
			}
			// Whoever changes the apps waits for the running work to end: a long job starts over after it. Said here, as the
			// planner may itself be waiting for that change. One begun with classes that are not the database's any more starts
			// over as well, here or on a server that has them (531).
			const bool bApps = IsChangeWaiting() || Core::IsLeftBehind();
			{ // a stop that was asked for meanwhile is not taken back
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Core::Jobs::Interrupt(bStop || bApps);
			}
			TryJob([](std::string&)
			{ Core::Jobs::Beat(); });
		}
	}

	void FJobThreads::Plan(int EverySeconds, const std::function<void()>& Hourly)
	{
		const Core::FWithoutHurry Patient;
		using FClock = std::chrono::steady_clock;
		FClock::time_point Planned = FClock::now();
		FClock::time_point Cleaned = Planned;
		FClock::time_point Followed = Planned;
		bool bFollowSoon = false;
		while (!Pause(std::chrono::seconds(1), bStop))
		{
			const FClock::time_point Moment = FClock::now();
			TryJobInside([](std::string&)
			{ Core::Auth::SendForgotLinks(); });
			// Here, and by no other thread: a server that cannot plan, as it changes its apps, was left behind or hangs, is not to say
			// that it lives, and loses its place: were it the Dom, nobody would plan.
			TryJobInside([this](std::string&)
			{ Swarm.Beat(InSystemTransaction); });
			bool bAsked = false;
			TryJobInside([&bAsked](std::string&)
			{ bAsked = Core::Jobs::HasDueTrigger(); });
			if (bAsked || Moment - Planned >= std::chrono::seconds(EverySeconds)) // untested (>= as >): a moment later does not matter
			{
				bool bSub = false;
				TryJobInside([this, &bSub](std::string& Problems)
				{ bSub = !Core::Jobs::PlanDueActions(Problems, &Swarm); });
				if (!bSub) // a Sub stays due: should it be the Dom at its next second, it plans then
				{
					Planned = Moment;
					Core::JobBell::Ring();
				}
			}
			// Another server of the database changed its apps: at once when it said so, within a while when it could not (318).
			// This is the server's own planning thread, which no test drives; FollowOtherServers and the word through Redis are tested by themselves.
			if (Core::AppsChanged::TakeHeard() || bFollowSoon || Moment - Followed >= std::chrono::seconds(FollowAppsAfter)) // untested (always so; without; >= as >): as above
			{
				Followed = Moment;                                // untested: as above
				TryJob([&bFollowSoon](std::string& Problems)      // untested: as above
				{ bFollowSoon = FollowOtherServers(Problems); }); // untested: as above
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
		const Core::FWithoutHurry Patient; // a job that found no connection in a minute would be a job that failed
		while (!Pause(std::chrono::milliseconds(0), bStop))
		{
			bool bTook = false;
			TryJobInside([&bTook, bListens](std::string& Problems)
			{
				const std::optional<FTaken> Job = Core::Jobs::TakeNext(bListens);
				bTook = Job.has_value();
				if (Job)
				{
					Core::Jobs::RunTaken(*Job, Problems);
				}
			});
			Core::GiveFreedBack(); // what the job took is gone by now
			if (!bTook)            // untested (never so): without the wait the thread only asks again at once
			{
				Core::JobBell::Wait(std::chrono::seconds(LookAgainAfter())); // untested: as above
			}
		}
	}

} // namespace Strata::Server
