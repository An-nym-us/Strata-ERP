// The jobs that run on this server's threads (RunningJobs.h).
#include "jobs/RunningJobs.h"
#include "basics/JobBell.h"
#include "jobs/Jobs.h"

#include <map>
#include <mutex>
#include <vector>

namespace Strata::Core::Jobs
{
	namespace
	{

		// All that run here, by their ids.
		class FRunningJobs
		{
		public:
			void Add(st_id Id, const std::shared_ptr<FRunningJob>& Job)
			{
				const std::lock_guard Lock(Mutex);
				Jobs[Id] = Job;
			}
			void Remove(st_id Id)
			{
				const std::lock_guard Lock(Mutex);
				Jobs.erase(Id);
			}
			std::vector<std::shared_ptr<FRunningJob>> All() const
			{
				const std::lock_guard Lock(Mutex);
				std::vector<std::shared_ptr<FRunningJob>> Out;
				for (const auto& [Id, One] : Jobs)
				{
					Out.push_back(One);
				}
				return Out;
			}

			// Whether that is news.
			bool Interrupt(bool bNow)
			{
				return bInterrupted.exchange(bNow) != bNow;
			}
			bool IsInterrupted() const
			{
				return bInterrupted;
			}

		private:
			mutable std::mutex Mutex;
			std::map<st_id, std::shared_ptr<FRunningJob>> Jobs;
			std::atomic<bool> bInterrupted{false}; // they are to give up
		};

		FRunningJobs& Running()
		{
			static FRunningJobs One;
			return One;
		}

		thread_local FRunningJob* GHere = nullptr;

	} // namespace

	FDatetimeValue FSystemEnv::DatabaseNow() const
	{
		return Core::DatabaseNow(Env);
	}

	FRunningJob* FRunningJob::OnThisThread()
	{
		return GHere;
	}

	FRunningJob::FTurn::FTurn(const std::shared_ptr<FRunningJob>& Job)
		: Id(Job->Id)
	{
		Running().Add(Id, Job);
		GHere = Job.get();
	}

	FRunningJob::FTurn::~FTurn()
	{
		GHere = nullptr;
		Running().Remove(Id);
	}

	void FRunningJob::NoteProgress(int64_t InDone, int64_t InTotal, bool bInterrupted)
	{
		Total = InTotal;
		Done = InDone;
		if (bStop || bInterrupted)
		{
			bGaveUp = true;
			throw FError("stopped");
		}
	}

	void FRunningJob::Beat(const FSystemEnv& System, int64_t Moment)
	{
		const FRecordset Job = Base::Search(System.Env["ir.job"], FDomain{{"id", ST_EQ, Id}, {"takes", ST_EQ, Takes}, {"state", ST_EQ, "running"}});
		if (Job.IsEmpty())
		{
			return;
		}
		const int64_t DoneSoFar = Done;
		if (DoneSoFar != Written || Moment - SeenAt > SeenEverySeconds * 1000000LL)
		{
			Base::Write(Job, System.Env.Vals({{"done_count", DoneSoFar}, {"total_count", Total.load()}, {"seen_at", System.DatabaseNow()}}));
			Written = DoneSoFar;
			SeenAt = Moment;
		}
		if (Job.Get("stopping").AsBool())
		{
			bStop = true;
		}
	}

	void Beat()
	{
		const FSystemEnv System;
		const int64_t Moment = Now().Micros;
		for (const std::shared_ptr<FRunningJob>& One : Running().All())
		{
			One->Beat(System, Moment);
		}
		System.Env.Commit();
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

	void NoteNoUse()
	{
		FRunningJob::OnThisThread()->MarkNoUse();
	}

	void NoteProgress(int64_t Done, int64_t Total)
	{
		if (FRunningJob* const Here = FRunningJob::OnThisThread())
		{
			Here->NoteProgress(Done, Total, Running().IsInterrupted());
		}
	}

} // namespace Strata::Core::Jobs
