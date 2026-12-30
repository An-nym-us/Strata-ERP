// What people and apps do with jobs (ir.job): planning one, stopping it, having it tried again, putting it aside.
#include "Strata/Base.h"
#include "Strata/Model.h"

#include "jobs/Jobs.h"
#include "records/Environment.h"
#include <base/models/ir_job.h>
#include <base/models/ir_notice.h>
#include <base/models/ir_printer.h>

#include <json.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace Strata
{

	void FIrJob::TellFailed_Implementation()
	{
		for (const FRecordset& Job : *this)
		{
			const st_id Scheduled = Job.Related("cron_id").Id();
			const std::string JobName(Job.Get("name").AsStr());
			const std::string WentWrong(Job.Get("problem").AsStr());
			// A scheduled action that fails each time is one notice, counted again; a job started once is one of its own.
			const std::string Key = (Scheduled != 0) ? "ir.cron," + std::to_string(Scheduled) : "ir.job," + std::to_string(Job.Id());
			Base::NoteForOperator(Env(), "job", Key, FLocText::Format(NSLOCTEXT("Base", "NoticeJobFailed", "The background job \"{0}\" failed: {1}"), JobName, WentWrong));
		}
	}

	FRecordset FIrJob::Plan_Implementation(FRecordset Records, std::string_view What, std::string_view Title)
	{
		Core::FEnv* Owning = Core::Owner(Env().Raw());
		if (Owning->Who.Agent)
		{ // a job runs as the person alone: it would do what the agent may not, and go on after the agent was stopped (564)
			throw FAccessError("an agent does its work at once: nothing is left to run on after it");
		}
		const FEnv System = Env().Sudo();
		FVals Values = System.Vals({{"name", Title}, {"model_name", Core::CacheOf(Records.Raw().cache)->ModelClass->NameText}, {"method_name", What}, {"as_system", Env().IsSudo()}, {"lang", System.Hold(Env().Lang())}});
		Values.Set("record_ids", System.Hold(nlohmann::json(Records.Ids()).dump()));
		Values.Set("companies", System.Hold(nlohmann::json(Owning->Access.Companies()).dump()));
		if (!Owning->Who.bSystem)
		{
			Values.Set("user_id", FValue::Ref(Owning->Who.Uid));
		}
		Owning->AfterCommit.NoteJobPlanned(); // untested: only sooner, whoever runs jobs looks every few seconds anyway
		return Base::Create(System["ir.job"], Values);
	}

	FRecordset FIrJob::RequireOwn() const
	{
		CheckAccess(EPerm::Read); // the rules of this model: one's own, or Settings
		return Sudo();
	}

	bool FIrJob::Stop_Implementation()
	{
		for (const FRecordset&& Job : RequireOwn())
		{
			if (Job.Get("state").AsStr() == "running")
			{
				Core::Jobs::AskToStop(Job.Id());
			}
			else if (Job.Get("state").AsStr() == "waiting")
			{
				Base::Write(Job, Job.Env().Vals({{"state", "stopped"}, {"date_done", Now()}}));
			}
		}
		return true;
	}

	bool FIrJob::TryAgain_Implementation()
	{
		for (const FRecordset&& Job : RequireOwn())
		{
			const std::string_view Was = Job.Get("state").AsStr();
			const bool bOver = Was == "failed" || Was == "stopped";
			if (bOver && Job.Get("method_name").AsStr().starts_with("/") && !Core::Jobs::HasRoomToKeep(Job.Env(), Job.Related("user_id").Id(), 0, Job.Id()))
			{
				throw FError(Core::Jobs::TooManyKept());
			}
			if (bOver || Was == "waiting")
			{
				Base::Write(Job, Job.Env().Vals({{"state", "waiting"}, {"failures", 0}, {"settled", false}, {"nextcall", Now()}, {"problem", FValue()}}));
				Cast<FIrJob>(Job).TellSettled();
				Core::Owner(Env().Raw())->AfterCommit.NoteJobPlanned(); // untested: only sooner, as in Plan()
			}
		}
		return true;
	}

	bool FIrJob::PutAside_Implementation()
	{
		// Only one that failed: whoever keeps the row of one that runs keeps its server from saying that it lives (521).
		const FRecordset Own = RequireOwn().Filtered([](const FRecordset& Job)
		{ return Job.Get("state").AsStr() == "failed"; });
		Base::Write(Own, Own.Env().Vals({{"settled", true}}));
		Cast<FIrJob>(Own).TellSettled();
		return true;
	}

	void FIrJob::SettleCopy_Implementation()
	{
		// A delete that goes on in steps reaches nothing outside this database, and what it has not removed yet is hidden: it goes on.
		const FDomain Begun = FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "waiting"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "running"}};
		Base::Write(Base::Search(Sudo(), Begun && FDomain{{.Field = "saves_as_it_goes", .OperatorCode = ST_EQ, .Value = false}}), Env().Vals({{"state", "stopped"}, {"date_done", Now()}, {"problem", Env().Hold(NSLOCTEXT("Base", "JobOfTheOriginal", "It waited when this database was copied or backed up, and the database it comes from may have done it since. Try it again only if it has to be done here too.").ToString())}}));
		Cast<FIrPrinterJob>(Env()["ir.printer.job"]).SettleCopy(); // and so are the documents that waited for a printer
	}

	void FIrJob::NoteProgress_Implementation(int64_t Done, int64_t Total)
	{
		Core::Jobs::NoteProgress(Done, Total);
	}

	void FIrJob::ClearOld_Implementation()
	{
		const FDatetimeValue Week = Now().AddSeconds(-7.0 * 86400);
		const FDatetimeValue Quarter = Now().AddSeconds(-90.0 * 86400);
		const FDomain Over = FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "stopped"}};
		// One whose row somebody keeps goes the next time.
		Base::Unlink(TakeFree(Over && FDomain{{.Field = "date_done", .OperatorCode = ST_LT, .Value = Week}}));
		Base::Unlink(TakeFree(FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "failed"}, {.Field = "date_done", .OperatorCode = ST_LT, .Value = Quarter}}));
	}

} // namespace Strata
