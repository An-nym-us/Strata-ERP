// The jobs that run on this server's threads (RunningJobs.h).
#include "jobs/RunningJobs.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "basics/JobBell.h"
#include "basics/KeptToTheEnd.h"
#include "basics/ProcessorLimit.h"
#include "basics/WithoutThrowing.h"
#include "jobs/Jobs.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace Strata::Core::Jobs
{
	std::atomic<int> GRowPatienceMs{10000};

	namespace
	{

		// All that run here. One this server lost and took again is there twice, as long as its first run goes on.
		class FRunningJobs
		{
		public:
			FRunningJobs() = default;
			FRunningJobs(const FRunningJobs&) = delete;
			FRunningJobs& operator=(const FRunningJobs&) = delete;
			FRunningJobs(FRunningJobs&&) = delete;
			FRunningJobs& operator=(FRunningJobs&&) = delete;
			~FRunningJobs() = delete; // kept to the program's end

			void Add(const std::shared_ptr<FRunningJob>& Job)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Jobs.insert(Job);
			}
			void Remove(const std::shared_ptr<FRunningJob>& Job)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Jobs.erase(Job);
			}
			std::vector<std::shared_ptr<FRunningJob>> All() const
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				return {Jobs.begin(), Jobs.end()};
			}

			// Whether that is news.
			bool Interrupt(bool bNow) noexcept
			{
				return bInterrupted.exchange(bNow) != bNow;
			}
			bool IsInterrupted() const noexcept
			{
				return bInterrupted;
			}

		private:
			mutable std::mutex Mutex{};
			std::set<std::shared_ptr<FRunningJob>> Jobs{};
			std::atomic<bool> bInterrupted{false}; // they are to give up
		};

		FRunningJobs& Running()
		{
			static Core::TKeptToTheEnd<FRunningJobs> const One;
			return *One; // a list: each job belongs to the thread that does it
		}

		thread_local FRunningJob* GHere = nullptr;

	} // namespace

	Host::FEnvPtr FSystemEnv::Open()
	{
		constexpr int LongestStatement = 60000; // milliseconds
		Host::FEnvPtr Opened = Host::NewEnv();
		Owner(Opened.get())->Transaction.LimitTime(LongestStatement);
		return Opened;
	}

	// review: what is written so is fields of ir.job, ir.cron and their messages, as they were named in the classes before; an
	// upgrade of the base app that renames one makes the writing fail, and the job is taken for lost as it was before
	void FSystemEnv::GoOnWithAnyClasses() const
	{
		Owner(Handle.get())->Transaction.GoOnWithAnyClasses();
	}

	FDatetimeValue FSystemEnv::DatabaseNow() const
	{
		return Core::DatabaseNow(Env);
	}

	// review: nothing here waits inside the database: the row is taken when it is free, or asked for again a moment later
	EKept KeepRow(const FRecordset& Model, const FDomain& Which)
	{
		using FClock = std::chrono::steady_clock;
		const FClock::time_point Until = FClock::now() + std::chrono::milliseconds(GRowPatienceMs.load());
		while (true)
		{
			if (!Model.TakeFree(Which).IsEmpty())
			{
				return EKept::Mine;
			}
			if (Base::Search(Model, Which).IsEmpty())
			{
				return EKept::Gone;
			}
			if (FClock::now() >= Until)
			{
				return EKept::Held;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(20)); // untested: without a pause it only asks more often
		}
	}

	FRunningJob* FRunningJob::OnThisThread() noexcept
	{
		return GHere;
	}

	FRunningJob::FTurn::FTurn(const std::shared_ptr<FRunningJob>& InJob)
		: Job(InJob)
	{
		Running().Add(Job);
		GHere = Job.get();
	}

	FRunningJob::FTurn::~FTurn()
	{
		GHere = nullptr;
		WithoutThrowing("noting that a job has ended", [this]
		{ Running().Remove(Job); });
	}

	void FRunningJob::NoteProgress(int64_t InDone, int64_t InTotal, bool bInterrupted)
	{
		Total = InTotal;
		Done = InDone;
		if (bStop || (bInterrupted && !bGoesOn))
		{
			bGaveUp = true;
			throw FError("stopped");
		}
	}

	// review: in a transaction of its own, so that a job whose row somebody keeps takes no other's sign of life with it (521),
	// and what is remembered of it is what was saved
	void FRunningJob::Beat(FClock::time_point Moment)
	{
		const FClock::time_point Asked = FClock::now();
		const FSystemEnv System(FSystemEnv::EClasses::Any);
		const FDomain Mine{{.Field = "id", .OperatorCode = ST_EQ, .Value = Id}, {.Field = "takes", .OperatorCode = ST_EQ, .Value = Takes}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "running"}};
		const FRecordset Jobs = System.Env["ir.job"];
		const FRecordset Job = Base::Search(Jobs, Mine);
		if (Job.IsEmpty())
		{
			return;
		}
		if (Job.Get("stopping").AsBool())
		{
			bStop = true;
		}
		const int64_t DoneSoFar = Done;
		// untested: that the first question waited, as while somebody else changes the classes: it is a beat that came late then
		const bool bLate = FClock::now() - Asked > SeenEvery;
		if ((DoneSoFar == Written && SeenAt && Moment - *SeenAt <= SeenEvery && !bLate) || Jobs.TakeFree(Mine).IsEmpty())
		{
			return;
		}
		Base::Write(Job, System.Env.Vals({{"done_count", DoneSoFar}, {"total_count", Total.load()}, {"seen_at", System.DatabaseNow()}}));
		System.Env.Commit();
		Written = DoneSoFar;
		SeenAt = Moment;
	}

	void Beat()
	{
		const FRunningJob::FClock::time_point Moment = FRunningJob::FClock::now();
		for (const std::shared_ptr<FRunningJob>& One : Running().All())
		{
			One->Beat(Moment);
		}
	}

	// review: saved at once and by itself, not with what else is done in the same request: whoever asks in a batch that stays
	// open would keep the row of a job that runs, which nobody could say of any more that it lives (521)
	void AskToStop(st_id Id)
	{
		const FSystemEnv System;
		// One that gave up since whoever asks looked, or that failed and has its next try later, waits: it is not over either.
		const FDomain ToDo = FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "running"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "waiting"}};
		const EKept Kept = KeepRow(System.Env["ir.job"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Id}} && ToDo);
		if (Kept == EKept::Held)
		{
			throw FError(std::string(RefusalWords("55P03")));
		}
		if (Kept == EKept::Mine) // else it is over
		{
			const FRecordset Job = System.Job(Id);
			const bool bRuns = Job.Get("state").AsStr() == "running";
			Base::Write(Job, bRuns ? System.Env.Vals({{"stopping", true}}) : System.Env.Vals({{"state", "stopped"}, {"stopping", false}, {"date_done", Now()}}));
			System.Env.Commit();
		}
	}

	void Interrupt(bool bNow)
	{
		if (Running().Interrupt(bNow)) // untested (always so): rung too often, the threads only look in vain
		{
			JobBell::RingHere(); // what waited meanwhile is taken at once (TakeNext)
		}
	}

	bool IsInterrupted()
	{
		return Running().IsInterrupted();
	}

	void GoOnThroughInterrupts() noexcept
	{
		FRunningJob::OnThisThread()->GoOnThroughInterrupts();
	}

	void NoteNoUse() noexcept
	{
		FRunningJob::OnThisThread()->MarkNoUse();
	}

	void NoteProgress(int64_t Done, int64_t Total)
	{
		FProcessorLimit::Check();
		if (FRunningJob* const Here = FRunningJob::OnThisThread())
		{
			Here->NoteProgress(Done, Total, Running().IsInterrupted());
		}
	}

} // namespace Strata::Core::Jobs
