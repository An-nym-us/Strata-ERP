// Scheduled actions: a method run again and again, and the times one was asked to run besides its turns.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// class IrCron(models.Model):
	//     _name = 'ir.cron'
	//
	// A method to run again and again: `method` of `model`, called on the model
	// (no records), every `interval_number` `interval_type`. Odoo keeps Python
	// code here; Strata names a method. The server runs the jobs that are due.
	struct FIrCron : TModel<FIrCron>
	{
		STRATA_MODEL_CLASS(FIrCron)
		static constexpr auto _name = "ir.cron";
		static constexpr auto _description = "Scheduled Actions";
		static constexpr auto _order = "priority, id";

		FChar Name = Char("name").Required();
		FChar Model = Char("model").Required().Help("The model whose method is called, like 'sale.order'.");
		FChar Method = Char("method").Required().Help("The method to call, like '_cron_send_reminders': one an app made for this, whose name starts with _cron_. It takes nothing and is called on the model.");
		FInteger IntervalNumber = Integer("interval_number").String("Repeat every").Default(1).Required();
		FSelection IntervalType = Selection("interval_type", {{"minutes", "Minutes"}, {"hours", "Hours"}, {"days", "Days"}, {"weeks", "Weeks"}, {"months", "Months"}}).String("Interval Unit").Default("months").Required();
		FDatetime Nextcall = Datetime("nextcall").String("Next Execution Date").Required().DefaultFrom("_default_now");
		FDatetime Lastcall = Datetime("lastcall").String("Last Execution Date");
		FBoolean Active = Boolean("active").Default(true);
		FInteger Priority = Integer("priority").Default(5).Help("Jobs due at the same time run lowest number first.");
		FBoolean Listens = Boolean("listens").String("Mostly waits").Default(false).Help("It listens for something to happen. Such actions run beside the other work and hold none of it up; one at a time on each server.");
		FInteger FailureCount = Integer("failure_count").Default(0).Help("How many times in a row the job failed.");
		Strata::FText LastError = Text("last_error").Help("What went wrong the last time the job failed.");

		FConstraint IntervalPositive = Check("check_strictly_positive_interval", FDomain{{.Field = "interval_number", .OperatorCode = ST_GT, .Value = 0}}, "The interval number must be a strictly positive number.");
		// Ten years at the most in each unit: the next time is worked out in microseconds, which a larger number overflows.
		FConstraint IntervalInBounds = Check("interval_in_bounds",
		                                     FDomain{{.Field = "interval_type", .OperatorCode = ST_EQ, .Value = "minutes"}, {.Field = "interval_number", .OperatorCode = ST_LE, .Value = 5256000}} || FDomain{{.Field = "interval_type", .OperatorCode = ST_EQ, .Value = "hours"}, {.Field = "interval_number", .OperatorCode = ST_LE, .Value = 87600}} ||
		                                         FDomain{{.Field = "interval_type", .OperatorCode = ST_EQ, .Value = "days"}, {.Field = "interval_number", .OperatorCode = ST_LE, .Value = 3650}} || FDomain{{.Field = "interval_type", .OperatorCode = ST_EQ, .Value = "weeks"}, {.Field = "interval_number", .OperatorCode = ST_LE, .Value = 522}} ||
		                                         FDomain{{.Field = "interval_type", .OperatorCode = ST_EQ, .Value = "months"}, {.Field = "interval_number", .OperatorCode = ST_LE, .Value = 120}},
		                                     "A scheduled action repeats at least once in ten years.");

		// Only a method made for it, on a model there is: it is run as the system.
		STRATA_CONSTRAINS("_check_method", CheckMethod, "model", "method")
		void CheckMethod_Implementation(); // src/jobs/Schedule.cpp

		// Runs the action once more, at that moment: for work that came up and is not to wait for the next turn. Any number may
		// ask for the same; it runs once for all of them, and after one that is running already.
		STRATA_METHOD("_trigger", Trigger)
		void Trigger_Implementation(FValue At); // src/jobs/Schedule.cpp
	};

	// When a scheduled action was asked to run besides its turns. Rows are only added, so nobody waits for another to ask.
	struct FIrCronTrigger : TModel<FIrCronTrigger>
	{
		STRATA_MODEL_CLASS(FIrCronTrigger)
		static constexpr auto _name = "ir.cron.trigger";
		static constexpr auto _description = "Triggered Actions";
		static constexpr auto _rec_name = "cron_id";

		FMany2one CronId = Many2one("cron_id", "ir.cron").String("Scheduled Action").Required().Index().OnDelete(Cascade);
		FDatetime CallAt = Datetime("call_at").String("Call At").Required().Index();
	};

	namespace Base
	{
		inline constexpr TMethod<void(FValue)> CronTrigger{"_trigger"};
		// Has a scheduled action run once more, at that moment (ir.cron._trigger):
		//   Base::RunAt(Env().Ref("mail.ir_cron_mail_send"), Now())
		inline void RunAt(const FRecordset& Action, FDatetimeValue At)
		{
			CronTrigger(Action, FValue(At));
		}
	} // namespace Base

} // namespace Strata
