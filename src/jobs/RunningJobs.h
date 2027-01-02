// The jobs that run on this server's threads: how far each is, and whether it is to stop.
#pragma once
#include "Strata/Host.h"
#include "records/Environment.h"

#include <Strata/Sdk.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>

namespace Strata::Core::Jobs
{

	// An environment of the system's own, for what is written down of a job beside the job's own work. No statement of it
	// takes longer than a minute: a thread that runs jobs waits for nobody's row for good (521).
	struct FSystemEnv
	{
		// With which classes it works: those the database is worked with now, or any. What is said of a job that runs (that it
		// lives, that it ended badly) goes on with any: kept back, the job would be taken for lost and done a second time.
		enum class EClasses : uint8_t
		{
			Current,
			Any
		};

		explicit FSystemEnv(EClasses With = EClasses::Current)
		{
			if (With == EClasses::Any)
			{
				GoOnWithAnyClasses();
			}
		}
		FSystemEnv(const FSystemEnv&) = delete;
		FSystemEnv& operator=(const FSystemEnv&) = delete;
		FSystemEnv(FSystemEnv&&) = delete;
		FSystemEnv& operator=(FSystemEnv&&) = delete;
		~FSystemEnv() = default;

		static Host::FEnvPtr Open();

		Host::FEnvPtr Handle = Open();
		Strata::FEnv Env{Handle.get()};
		// From its next transaction on (EClasses::Any).
		void GoOnWithAnyClasses() const;
		// The time by the database's clock: whether a job is lost is judged by one clock for every server (problem 299).
		[[nodiscard]] FDatetimeValue DatabaseNow() const;
		[[nodiscard]] FRecordset Job(st_id Id) const
		{
			return Env["ir.job"].Browse({Id});
		}
	};

	// How long KeepRow waits; changed by tests.
	extern std::atomic<int> GRowPatienceMs;
	enum class EKept : uint8_t
	{
		Mine,
		Gone, // there is none like that, or not any more
		Held  // somebody else keeps it, for longer than is waited for
	};
	// Keeps the one record that meets `Which` to this work. Whoever has it now is waited for a while, never for as long as
	// they like: a person's open batch may last for minutes, and the thread that waits runs everybody's jobs (521).
	EKept KeepRow(const FRecordset& Model, const FDomain& Which);

	// A job that runs on a thread of this server.
	class FRunningJob
	{
	public:
		// `InTakes`: which taking of the job this is (FTaken::Takes); a later one is another server's.
		FRunningJob(st_id InId, int64_t InTakes) noexcept
			: Id(InId), Takes(InTakes)
		{
		}
		FRunningJob(const FRunningJob&) = delete;
		FRunningJob& operator=(const FRunningJob&) = delete;
		FRunningJob(FRunningJob&&) = delete;
		FRunningJob& operator=(FRunningJob&&) = delete;
		~FRunningJob() = default;

		// The job this thread runs; none outside of one.
		static FRunningJob* OnThisThread() noexcept;

		int64_t DoneCount() const noexcept
		{
			return Done;
		}
		int64_t TotalCount() const noexcept
		{
			return Total;
		}
		// Whether somebody wants it stopped.
		bool IsToStop() const noexcept
		{
			return bStop;
		}
		// Whether it stopped halfway, for that or because the server has something else to do first.
		bool HasGivenUp() const noexcept
		{
			return bGaveUp;
		}
		// It met classes that are not the database's any more: with nothing of it saved it waits again, and no failure is
		// counted; else it has failed, and is not tried again.
		void EndForOtherClasses(bool bSaved) noexcept
		{
			bGaveUp = !bSaved;
			bNoUse = bSaved;
		}
		// Whether another server runs it now.
		bool IsLost() const noexcept
		{
			return bLost;
		}
		void MarkLost() noexcept
		{
			bLost = true;
		}
		// Whether another try would only be refused again.
		bool IsOfNoUse() const noexcept
		{
			return bNoUse;
		}
		void MarkNoUse() noexcept
		{
			bNoUse = true;
		}
		// It changes the apps or the classes itself, which is why all that run here are to end.
		void GoOnThroughInterrupts() noexcept
		{
			bGoesOn = true;
		}

		// How far it is. Throws when it is to stop; `bInterrupted`: all that run here are.
		void NoteProgress(int64_t InDone, int64_t InTotal, bool bInterrupted);
		using FClock = std::chrono::steady_clock; // not the time of day, which somebody may set back (605)
		// Writes down how far it is where that is news, and that it lives; learns whether somebody wants it stopped. Nothing
		// when its row went or is another server's now: its end finds that out (problem 293). When somebody keeps the row, the
		// next beat tries again.
		void Beat(FClock::time_point Moment);

		// The job is this thread's, and one of those Beat() speaks for, for as long as this lives.
		class FTurn
		{
		public:
			explicit FTurn(const std::shared_ptr<FRunningJob>& Job);
			~FTurn();
			FTurn(const FTurn&) = delete;
			FTurn& operator=(const FTurn&) = delete;
			FTurn(FTurn&&) = delete;
			FTurn& operator=(FTurn&&) = delete;

		private:
			const std::shared_ptr<FRunningJob> Job;
		};

	private:
		static constexpr std::chrono::seconds SeenEvery{30};

		const st_id Id;
		const int64_t Takes;
		std::atomic<int64_t> Done{0}, Total{0};
		std::atomic<bool> bStop{false};
		bool bGaveUp = false;
		bool bLost = false;
		bool bNoUse = false;
		bool bGoesOn = false;
		int64_t Written = 0;                        // what Beat() last saved: how far,
		std::optional<FClock::time_point> SeenAt{}; // and when; nothing yet
	};

} // namespace Strata::Core::Jobs
