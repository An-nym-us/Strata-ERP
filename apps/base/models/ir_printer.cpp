// What a printer's machine and its senders may do (ir_printer.h): only the machine's own account takes the documents sent to
// it, each for one of its stations at a time, and says they are printed, which deletes them; a sender's document waits as a
// job, no more than a printer keeps, until it is printed, taken back or a week old.
#include <base/models/ir_attachment.h>
#include <base/models/ir_printer.h>

#include "Strata/Base.h"
#include "records/Environment.h" // DatabaseNow

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace Strata
{

	namespace
	{
		// The station's account is the only one any printer's documents reach: the printer's own (`station_user_id`), or the one it
		// had when a document was sent to it (`account_id`). Asked of what is stored, under sudo, so that no rule or right of the
		// person changes the answer.
		void RefuseUnlessStation(const FRecordset& PrinterOrJob, const char* Account, st_id Uid)
		{
			if (PrinterOrJob.Sudo().Related(Account).Id() != Uid)
			{
				throw FAccessError(FLocText("Base", "PrinterStation", "Only the account of the machine that prints receives its documents."));
			}
		}

		// What a station that says no name is called.
		constexpr std::string_view NoName = "a station without a name";

		// By the database's clock, which is one for every server.
		FDatetimeValue SecondsFromNow(const FRecordset& Of, int64_t Seconds)
		{
			return Core::DatabaseNow(Of.Env()).AddSeconds(static_cast<double>(Seconds));
		}

		// The jobs that no station has now.
		FDomain HadByNobody(const FRecordset& Of)
		{
			return FDomain{{.Field = "claimed_until", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "claimed_until", .OperatorCode = ST_LE, .Value = SecondsFromNow(Of, 0)}};
		}

		// Refused when the printer has no place for one more document of this sender. What was put aside waits for no printer, and
		// takes no place. Certain only while the printer is locked.
		void RefuseWhenFull(const FRecordset& Printer, st_id Sender)
		{
			const FRecordset Jobs = Printer.Env().Sudo()["ir.printer.job"];
			const FDomain Waiting{{.Field = "printer_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Printer.Id())}, {.Field = "aside", .OperatorCode = ST_EQ, .Value = false}};
			if (Base::SearchCount(Jobs, Waiting) >= FIrPrinter::MostWaiting)
			{
				throw FError(FLocText("Base", "PrinterFull", "The printer has 50 documents waiting: send this again once it has printed some."));
			}
			if (Base::SearchCount(Jobs, Waiting && FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = FValue::Ref(Sender)}}) >= FIrPrinter::MostOfOneSender)
			{
				throw FError(FLocText("Base", "PrinterFullOfYours", "25 documents of the same sender wait for this printer: send this again once it has printed some."));
			}
		}

		// These jobs under sudo, their printers locked first (HeldBy says why); refused unless the user sent them or holds Settings.
		// Asked as the user first, as in HeldBy.
		FRecordset SentOrManaged(const FRecordset& Jobs)
		{
			Jobs.CheckAccess(EPerm::Read);
			const FRecordset Sent = Jobs.Sudo();
			const bool bManages = Jobs.Env().HasGroup("base.group_system");
			for (const FRecordset&& Job : Sent)
			{
				if (!bManages && Job.Related("create_uid").Id() != Jobs.Env().Uid())
				{
					throw FAccessError(FLocText("Base", "PrinterSender", "Only who sent a document to a printer, or an administrator, may do this."));
				}
			}
			Sent.Mapped("printer_id").LockForChange(); // of no job no printer
			return Sent;
		}

		// Whether a job, under sudo, is for an account its printer has no more: no station takes it.
		bool IsOfOtherAccount(const FRecordset& Job)
		{
			return Job.Related("account_id").Id() != Job.Related("printer_id").Related("station_user_id").Id();
		}

		void RefuseWhilePrinting(const FRecordset& Job)
		{
			if (!Job.Get("station").IsNull() && Job.Get("claimed_until").AsDatetime().Micros > SecondsFromNow(Job, 0).Micros)
			{
				throw FError(FLocText("Base", "PrinterPrintsIt", "It is being printed at this moment."));
			}
		}

		// These jobs under sudo; refused unless this station has them. One whose time is over and that nobody else took is still
		// its own: it did print it. Asked as the user first, so that one kept from them is answered for as one that is not there.
		// The printer is locked before anything is asked of its jobs, here as in ClaimJob and Queue: always the printer first and
		// then the job. Without it a station that asks again as its time ends, and another that takes the job in that moment,
		// would both be told that it is theirs. Whoever waited here read the jobs before: when another took one meanwhile that is
		// a clash with what was read, after which the request is done again, and refused.
		// The other way round only when a printer, its account or its company is deleted: the jobs go first and the printer after.
		// Meeting a station there is a deadlock, which PostgreSQL ends as a clash: one of the two is done again.
		// This one lock is all that keeps two stations from printing the same document
		FRecordset HeldBy(const FRecordset& Jobs, std::string_view Station)
		{
			Jobs.CheckAccess(EPerm::Read);
			const FRecordset Held = Jobs.Sudo();
			for (const FRecordset&& Job : Held)
			{
				RefuseUnlessStation(Job, "account_id", Jobs.Env().Uid());
			}
			Held.Mapped("printer_id").LockForChange(); // of no job no printer
			for (const FRecordset&& Job : Held)
			{
				if (Station.empty() || Job.Get("station").AsStr() != Station)
				{
					throw FError(FLocText("Base", "PrinterClaimed", "Another station has this document now."));
				}
			}
			return Held;
		}
	} // namespace

	void FIrPrinter::CheckStationCompany_Implementation()
	{
		for (const FRecordset&& Printer : Sudo()) // what is stored, not what the person saving may see of it
		{
			const FRecordset Station = Printer.Related("station_user_id");
			const FRecordset Company = Printer.Related("company_id");
			const std::vector<st_id> WorksIn = Station.Related("company_ids").Ids();
			if (std::ranges::find(WorksIn, Company.Id()) == WorksIn.end())
			{
				throw FError(FLocText::Format(NSLOCTEXT("Base", "PrinterStationCompany", "{0}: the printing account {1} does not work in {2}, so it would not receive what is sent to this printer. Add the company to the account, or choose another account."),
				                              std::string(Base::DisplayName(Printer)), std::string(Base::DisplayName(Station)), std::string(Base::DisplayName(Company))));
			}
		}
	}

	FRecordset FIrPrinter::ClaimJob_Implementation(std::string_view Station)
	{
		// As the user, before anything is read under sudo: a printer they may not see, one of a company the station's account does
		// not work in too, is answered for as one that is not there.
		CheckAccess(EPerm::Read);
		for (const FIrPrinter& Printer : *this)
		{
			RefuseUnlessStation(Printer, "station_user_id", Env().Uid());
		}
		if (Station.empty() || Station.size() > 64)
		{
			throw FError(FLocText("Base", "StationName", "A station says what it is called, in 64 characters at most."));
		}
		const FRecordset System = Sudo();
		// One station after the other looks for a job: the second finds the first one's taken.
		// untested: left out, the write below waits just the same, and whoever waited clashes and is done again: only slower
		System.LockForChange();
		Base::Write(System, Env().Vals({{"last_seen", Now()}}));
		const FRecordset Job = Base::Search(System.Env()["ir.printer.job"], (FDomain{{.Field = "printer_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}, {.Field = "account_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env().Uid())}, {.Field = "aside", .OperatorCode = ST_EQ, .Value = false}} && HadByNobody(System)).OrderBy("id").Limit(1));
		Base::Write(Job, Env().Vals({{"station", Env().Hold(std::string(Station))}, {"claimed_until", SecondsFromNow(System, FIrPrinterJob::ClaimSeconds)}}));
		return Job;
	}

	FRecordset FIrPrinter::TakeJobs_Implementation()
	{
		return ClaimJob(NoName);
	}

	FRecordset FIrPrinter::Queue_Implementation(std::string_view Called, std::string_view Bytes)
	{
		RefuseWhenFull(*this, Env().Uid());                          // untested: only spares a full printer's senders storing what is taken back below
		const FRecordset File = Base::AddFile(Env(), Called, Bytes); // before the printer is locked, as a store may be slow; refused, it is taken back
		Sudo().LockForChange();                                      // one sender after the other counts and adds
		RefuseWhenFull(*this, Env().Uid());
		return Base::Create(Env().Sudo()["ir.printer.job"], Env().Vals({{"printer_id", FValue::Ref(Id())}, {"name", FValue(Called)}, {"document_id", FValue::Ref(File.Id())}, {"account_id", FValue::Ref(Sudo().Related("station_user_id").Id())}}));
	}

	bool FIrPrinterJob::RenewClaim_Implementation(std::string_view StationName)
	{
		const FRecordset Held = HeldBy(*this, StationName);
		Base::Write(Held, Env().Vals({{"claimed_until", SecondsFromNow(Held, ClaimSeconds)}}));
		return true;
	}

	bool FIrPrinterJob::EndClaim_Implementation(std::string_view StationName, bool bPrinted)
	{
		const FRecordset Held = HeldBy(*this, StationName);
		if (bPrinted)
		{
			Base::Unlink(Held); // the owner, 2026-12-17: nothing of a printed document is kept, its PDF goes with it
		}
		else
		{
			Base::Write(Held, Env().Vals({{"station", FValue()}, {"claimed_until", SecondsFromNow(Held, SecondsAfterFailure)}}));
		}
		return true;
	}

	bool FIrPrinterJob::MarkPrinted_Implementation()
	{
		return EndClaim(NoName, true);
	}

	void FIrPrinterJob::ComputeOfOtherAccount_Implementation()
	{
		for (const FIrPrinterJob& Job : *this)
		{
			Job.OfOtherAccount = IsOfOtherAccount(Job.Sudo()); // access: that the account is another one is told, not which
		}
	}

	bool FIrPrinterJob::PrintAgain_Implementation()
	{
		for (const FRecordset&& Job : SentOrManaged(*this))
		{
			const bool bAside = Job.Get("aside").AsBool();
			if (bAside)
			{
				RefuseWhenFull(Job.Related("printer_id"), Job.Related("create_uid").Id());
			}
			if (IsOfOtherAccount(Job))
			{
				if (Job.Related("create_uid").Id() != Env().Uid())
				{
					throw FAccessError(FLocText("Base", "PrinterOtherAccount", "The printer has another account since this was sent: only its sender lets that one have it."));
				}
				RefuseWhilePrinting(Job);
				Base::Write(Job, Job.Env().Vals({{"account_id", FValue::Ref(Job.Related("printer_id").Related("station_user_id").Id())}, {"station", FValue()}, {"claimed_until", FValue()}, {"waits_since", Now()}}));
			}
			if (bAside)
			{
				Base::Write(Job, Job.Env().Vals({{"aside", false}, {"waits_since", Now()}}));
			}
		}
		return true;
	}

	bool FIrPrinterJob::TakeBack_Implementation()
	{
		const FRecordset Sent = SentOrManaged(*this);
		for (const FRecordset&& Job : Sent)
		{
			RefuseWhilePrinting(Job);
		}
		Base::Unlink(Sent);
		return true;
	}

	void FIrPrinterJob::SettleCopy_Implementation()
	{
		Base::Write(Base::Search(Sudo(), FDomain{{.Field = "aside", .OperatorCode = ST_EQ, .Value = false}}), Env().Vals({{"aside", true}, {"waits_since", Now()}, {"station", FValue()}, {"claimed_until", FValue()}}));
	}

	void FIrPrinterJob::ClearOld_Implementation()
	{
		const FRecordset System = Sudo();
		// Taken, not found: one a station takes at this moment is passed over.
		Base::Unlink(System.TakeFree(FDomain{{.Field = "waits_since", .OperatorCode = ST_LT, .Value = Now().AddSeconds(-static_cast<double>(SecondsKept))}} && HadByNobody(System)));
	}

} // namespace Strata
