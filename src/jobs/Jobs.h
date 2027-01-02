// The background jobs (ir.job): taking one, running it, writing down what came of it. Which threads do that is
// the server's business (ServerJobs.cpp); tests and scripts run them one after another (Host::RunDueJobs).
#pragma once
#include "records/Environment.h"
#include "swarm/Swarm.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core::Jobs
{

	// A job this server has taken, with all it takes to run it.
	struct FTaken
	{
		st_id Id = 0, User = 0, Cron = 0; // User 0: the server's own work
		int64_t Takes = 0;                // which taking of the job this is: a later one makes this one's end void
		bool bAsSystem = false;
		std::string Name, Model, Method, Lang, Given;
		std::vector<st_id> Records, Companies;
		std::shared_ptr<void> Place = {}; // the person's place at work on this server (LimitEach), until the last of this goes
	};

	// Trying the job again is of no use: it fails for good at once.
	struct FNoUse : FError
	{
		FNoUse() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	// Writes the job's end with the work's own transaction and saves both: either all of it is there or nothing.
	// Throws when another server has taken the job over.
	using FFinish = std::function<void(FEnv* Env, const std::string& Result)>;
	// The same, but that whoever has the transaction saves it: for the job that runs on this thread.
	void WriteDone(const FTaken& Taken, FEnv& Env, const std::string& Result);
	// Runs a job that is a request a client made (its method starts with "/"). The server sets it.
	using FRequestRunner = void (*)(const FTaken& Job, const FFinish& Finish);
	void SetRequestRunner(FRequestRunner Runner) noexcept;

	// How many requests one person may have kept to be carried out as jobs, waiting and running, and how much what was sent
	// with them takes, with that of those that failed or were stopped, which can be tried again, and with what came of those that
	// are done: an import keeps the lines it left out.
	inline constexpr int64_t MostKeptRequests = 50, MostKeptBytes = int64_t{256} * 1024 * 1024;
	// Whether the person may have one more, of so many bytes. For its room the oldest that are over let go of what is
	// kept of them, but for `Again`, the one that is to be done again. Until `System` commits, the person's other requests to
	// keep one wait.
	bool HasRoomToKeep(const Strata::FEnv& System, st_id Person, int64_t Bytes, st_id Again = 0);
	// What is said when not.
	std::string TooManyKept();
	// Keeps what was asked for, `Given`, as a job of the person these records are for: there once their work is saved. None where
	// they have no room for one more.
	FRecordset KeepRequest(const FRecordset& Records, std::string_view Path, std::string_view Name, const std::string& Given);

	// Whether a method is one that an app made to be run by a scheduled action: its name says so. Any other name in a row of
	// ir.cron would run a method as the system that whoever wrote the row may not call themselves (464).
	constexpr bool MayBeScheduled(std::string_view Method) noexcept
	{
		return Method.starts_with("_cron_");
	}
	// What is said of any other.
	std::string NotSchedulable();

	// Makes a job out of every scheduled action that is due, unless the one before it is not over yet. `Swarm`: this server's
	// place among those of the database, of which the Dom alone plans; none for tests and scripts, which plan by themselves. False:
	// this server is a Sub. That is asked first, so a Sub may ask as often as it likes.
	bool PlanDueActions(std::string& Problems, const FSwarm* Swarm = nullptr);
	// Whether somebody asked for an action to run at a moment that has come (ir.cron._trigger).
	bool HasDueTrigger();
	// The job whose turn it is, taken by this server; none when nothing waits. `bListens`: one of those that mostly wait for
	// something to happen (ir.cron's "listens"), which have a thread of their own; without it either kind. None either while the
	// jobs are interrupted: one would only be given back, and taken again at once.
	std::optional<FTaken> TakeNext(std::optional<bool> bListens = std::nullopt);
	void RunTaken(const FTaken& Taken, std::string& Problems);
	// How many jobs of one person this server runs at the same time, so that one person's long ones leave a thread to everybody
	// else's. The server's own work is not counted.
	void LimitEach(int Most) noexcept;
	// How much processor time a job may use each time it is taken: one that needs more is stopped, and fails for good, as it
	// would need as much again. And how long the database may work on one statement of it: that may only have waited for
	// somebody, so the job is tried again as after any failure. 0: no limit.
	void LimitWork(std::chrono::milliseconds Most) noexcept;
	std::chrono::milliseconds WorkLimit() noexcept;
	// Writes down how far the jobs running here are and that they live; passes on that somebody wants one stopped. To be
	// called every few seconds: a job nobody has heard of for two minutes is taken by the next server that looks.
	void Beat();
	// Somebody wants a job stopped that ran when they looked: said where whoever runs it hears it with the next Beat. One that
	// waits by now is stopped at once.
	void AskToStop(st_id Id);
	// For as long as this is on, the jobs running here give up at their next step and wait for another turn: the server
	// stops, or its apps are to be changed.
	void Interrupt(bool bNow);
	bool IsInterrupted();

	// How far the job that runs on this thread is; nothing outside of one. Throws when it is to stop.
	void NoteProgress(int64_t Done, int64_t Total);
	// The job that runs on this thread is itself what the others are interrupted for: from now on it ends only when somebody stops it.
	void GoOnThroughInterrupts() noexcept;
	// The job that runs on this thread fails for good when it fails now, as with FNoUse, which does not come through a
	// method of a model: the exception is another one on the far side.
	void NoteNoUse() noexcept;

} // namespace Strata::Core::Jobs
