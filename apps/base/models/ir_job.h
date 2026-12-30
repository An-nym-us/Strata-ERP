// Work done in the background, after the person who asked for it has gone on: Base::Later() in an app's code, a big
// import on a screen. The server takes the jobs one after another, tries a failed one again, and keeps what came of it.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// class IrJob(models.Model): what Odoo's community module queue_job keeps as 'queue.job'.
	//     _name = 'ir.job'
	// Everybody sees their own; only the server writes them.
	struct FIrJob : TModel<FIrJob>
	{
		STRATA_MODEL_CLASS(FIrJob)
		static constexpr auto _name = "ir.job";
		static constexpr auto _description = "Background Job";
		static constexpr auto _order = "id desc";
		static constexpr bool _by_code = true; // not even Settings: a row says what is run, and as whom

		FChar Name = Char("name").String("Job").Required().Help("What is done, in the words of whoever started it.");
		FMany2one UserId = Many2one("user_id", "res.users").String("Started by").Index().OnDelete(Cascade).Help("Nobody: the server's own work.");
		FSelection State = Selection("state", {{"waiting", "Waiting"}, {"running", "Running"}, {"done", "Done"}, {"failed", "Failed"}, {"stopped", "Stopped"}}).Default("waiting").Required().Index();
		FInteger DoneCount = Integer("done_count").String("Done so far").Default(0);
		FInteger TotalCount = Integer("total_count").String("Of").Default(0);
		// {"state", "done", "total"}: what a screen draws the job with, wherever it shows one.
		FJson Progress = Json("progress").Compute("_compute_progress").Depends({"state", "done_count", "total_count"});
		STRATA_METHOD("_compute_progress", ComputeProgress)
		void ComputeProgress_Implementation()
		{
			for (const FIrJob& Job : *this)
			{
				Job.Set("progress", Env().Hold(R"({"state":")" + std::string(Job.State.Get()) + R"(","done":)" + std::to_string(Job.DoneCount.Get()) + ",\"total\":" + std::to_string(Job.TotalCount.Get()) + "}"));
			}
		}
		Strata::FText Problem = Text("problem").String("What went wrong");
		FBoolean Settled = Boolean("settled").String("Put aside").Default(false).Help("Failed, and somebody has seen it: it shows no red mark any more.");
		FDatetime Nextcall = Datetime("nextcall").String("Not before").Required().DefaultFrom("_default_now").Index();
		FDatetime DateStarted = Datetime("date_started").String("Started");
		FDatetime DateDone = Datetime("date_done").String("Ended");
		FInteger Failures = Integer("failures").String("Failed tries").Default(0);
		FInteger MostTries = Integer("most_tries").String("Tries at the most").Default(5);

		// What to do: `method_name` of `model_name`, on these records. A method that starts with "/" is a request the client made, kept in `given`.
		FChar ModelName = Char("model_name").String("Model").Required().Groups("base.group_system");
		FChar MethodName = Char("method_name").String("Method").Required().Groups("base.group_system");
		FJson RecordIds = Json("record_ids").Secret();
		FJson Given = Json("given").Secret();
		FInteger GivenBytes = Integer("given_bytes").Default(0).Secret(); // how long that is, or `result` once it is done, for what one person may have kept
		FJson Companies = Json("companies").Secret();                     // those the person worked in
		FBoolean AsSystem = Boolean("as_system").Secret();
		FChar Lang = Char("lang").Secret();
		FBoolean Listens = Boolean("listens").String("Mostly waits").Default(false).Groups("base.group_system");
		FMany2one CronId = Many2one("cron_id", "ir.cron").String("Scheduled Action").Index().OnDelete(Cascade).Groups("base.group_system");
		FJson Result = Json("result").String("Result");
		// A delete in steps (ir.deletion): what was done before it stopped or failed stays done, and it goes on from there.
		FBoolean SavesAsItGoes = Boolean("saves_as_it_goes").String("Saves as it goes").Default(false);

		// Who runs it. `takes` goes up each time a server takes the job, and only who took it last may finish it.
		FInteger Takes = Integer("takes").Default(0).Secret();
		FDatetime SeenAt = Datetime("seen_at").Secret(); // when the server that runs it last said so
		FBoolean Stopping = Boolean("stopping").String("Asked to stop").Default(false);

		FRecordRule OwnRule = Rule("ir_job_own_rule", FLocText("Base", "RuleOwnJobs", "Background jobs the user started"), FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"base.group_user"});
		FRecordRule AllRule = Rule("ir_job_see_all", FLocText("Base", "RuleAllJobs", "Every background job"), FDomain()).OnFor({"base.group_system"});

		// Writes down a job: see Base::Later.
		STRATA_METHOD("_plan", Plan)
		FRecordset Plan_Implementation(FRecordset Records, std::string_view What, std::string_view Title); // src/jobs/JobMethods.cpp
		// Stops a job that waits, or asks one that runs to; that is said at once, whatever becomes of what else is being saved.
		STRATA_METHOD("stop", Stop)
		bool Stop_Implementation(); // src/jobs/JobMethods.cpp
		// Has a failed or stopped one start over.
		STRATA_METHOD("try_again", TryAgain)
		bool TryAgain_Implementation();
		// Takes the red mark off a failed one.
		STRATA_METHOD("put_aside", PutAside)
		bool PutAside_Implementation();

		// Called once when a job has failed for good; an app adds how people are told (mail does).
		STRATA_METHOD("_tell_failed", TellFailed)
		void TellFailed_Implementation(); // src/jobs/JobMethods.cpp: a notice to the operator
		// Called when it runs again or was put aside: nobody has to look at it any more.
		STRATA_METHOD("_tell_settled", TellSettled)
		void TellSettled_Implementation() noexcept(false)
		{
		}
		// Called once in a database made of another one's copy or backup, before anybody works in it: what waited there is the
		// other's to do. An app adds what waits in models of its own (mail does, its letters).
		STRATA_METHOD("_settle_copy", SettleCopy)
		void SettleCopy_Implementation(); // src/jobs/JobMethods.cpp
		// Says how far the job is that runs this code; outside of a job it does nothing. Throws when somebody stopped it.
		STRATA_METHOD("_note_progress", NoteProgress)
		void NoteProgress_Implementation(int64_t Done, int64_t Total); // src/jobs/JobMethods.cpp

		// Good ones are deleted after a week, failed ones after 90 days (the owner, 2026-12-13). Run by the server once a day.
		STRATA_METHOD("_cron_clear", ClearOld)
		void ClearOld_Implementation(); // src/jobs/JobMethods.cpp

	private:
		// The jobs as the system, once it is certain that they are the person's own or that they hold Settings.
		[[nodiscard]] FRecordset RequireOwn() const; // src/jobs/JobMethods.cpp
	};

	namespace Base
	{
		inline constexpr TMethod<FRecordset(FRecordset, std::string_view, std::string_view)> JobPlan{"_plan"};
		// Calls `Method` (it takes nothing) of these records in the background, as the same person in the same companies, once
		// what is being done now has been saved. `Name` says to people what is done: "Reminders for 300 orders".
		//   Base::Later(Orders, "_send_reminders", "Reminders");
		// The method starts over when it fails: what it did before the failure is undone.
		inline FRecordset Later(const FRecordset& Records, std::string_view Method, std::string_view Name)
		{
			return JobPlan(Records.Env()["ir.job"], Records, Method, Name);
		}
		inline constexpr TMethod<void(int64_t, int64_t)> JobNoteProgress{"_note_progress"};
		// Inside a method that runs as a job: how far it is, which the person who started it sees.
		inline void NoteProgress(const FEnv& Env, int64_t Done, int64_t Total)
		{
			JobNoteProgress(Env["ir.job"], Done, Total);
		}
	} // namespace Base

} // namespace Strata
