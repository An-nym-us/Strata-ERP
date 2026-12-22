// The background jobs (ir.job): taking one, running it, writing down what came of it. Which threads do that is
// the server's business (ServerJobs.cpp); tests and scripts run them one after another (Host::RunDueJobs).
#pragma once
#include "records/Environment.h"

#include <functional>
#include <optional>
#include <string>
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
	};

	// Trying the job again is of no use: it fails for good at once.
	struct FNoUse : FError
	{
		using FError::FError;
	};

	// Writes the job's end with the work's own transaction and saves both: either all of it is there or nothing.
	// Throws when another server has taken the job over.
	using FFinish = std::function<void(FEnv* Env, const std::string& Result)>;
	// Runs a job that is a request a client made (its method starts with "/"). The server sets it.
	using FRequestRunner = void (*)(const FTaken& Job, const FFinish& Finish);
	void SetRequestRunner(FRequestRunner Runner);

	// Makes a job out of every scheduled action that is due, unless the one before it is not over yet.
	void PlanDueActions(std::string& Problems);
	// Whether somebody asked for an action to run at a moment that has come (ir.cron._trigger).
	bool HasDueTrigger();
	// The job whose turn it is, taken by this server; none when nothing waits. `bListens`: one of those that mostly wait for
	// something to happen (ir.cron's "listens"), which have a thread of their own; without it either kind. None either while the
	// jobs are interrupted: one would only be given back, and taken again at once.
	std::optional<FTaken> TakeNext(std::optional<bool> bListens = std::nullopt);
	void RunTaken(const FTaken& Job, std::string& Problems);
	// Writes down how far the jobs running here are and that they live; passes on that somebody wants one stopped. To be
	// called every few seconds: a job nobody has heard of for two minutes is taken by the next server that looks.
	void Beat();
	// For as long as this is on, the jobs running here give up at their next step and wait for another turn: the server
	// stops, or its apps are to be changed.
	void Interrupt(bool bNow);
	bool IsInterrupted();

	// How far the job that runs on this thread is; nothing outside of one. Throws when it is to stop.
	void NoteProgress(int64_t Done, int64_t Total);
	// The job that runs on this thread fails for good when it fails now, as with FNoUse, which does not come through a
	// method of a model: the exception is another one on the far side.
	void NoteNoUse();

} // namespace Strata::Core::Jobs
