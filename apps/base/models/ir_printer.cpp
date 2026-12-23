// What a printer's machine and its senders may do (ir_printer.h): only the machine's own account takes the documents sent to
// it, each for one of its stations at a time, and says they are printed, which deletes them; a sender's document waits as a
// job, and no more than a printer keeps.
#include <base/models/ir_printer.h>
#include <base/models/ir_attachment.h>

#include "records/Environment.h" // DatabaseNow

#include <algorithm>

namespace Strata
{

	namespace
	{
		// review: the station's account is the only one any printer's documents reach. Asked of the stored printer, under sudo,
		// so that no rule or right of the person changes the answer.
		void RefuseUnlessStation(const FRecordset& Printer, st_id Uid)
		{
			if (Printer.Sudo().Related("station_user_id").Id() != Uid)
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

		// These jobs under sudo; refused unless this station has them. One whose time is over and that nobody else took is still
		// its own: it did print it. Asked as the user first, so that one kept from them is answered for as one that is not there.
		// The printer is locked before anything is asked of its jobs, here as in ClaimJob and Queue: always the printer first and
		// then the job. Without it a station that asks again as its time ends, and another that takes the job in that moment,
		// would both be told that it is theirs. Whoever waited here read the jobs before: when another took one meanwhile that is
		// a clash with what was read, after which the request is done again, and refused.
		// The other way round only when a printer, its account or its company is deleted: the jobs go first and the printer after.
		// Meeting a station there is a deadlock, which PostgreSQL ends as a clash: one of the two is done again.
		// review: this one lock is all that keeps two stations from printing the same document
		FRecordset HeldBy(const FRecordset& Jobs, std::string_view Station)
		{
			Jobs.CheckAccess(EPerm::Read);
			const FRecordset Held = Jobs.Sudo();
			for (const FRecordset Job : Held)
			{
				RefuseUnlessStation(Job.Related("printer_id"), Jobs.Env().Uid());
			}
			Held.Mapped("printer_id").LockForChange(); // of no job no printer
			for (const FRecordset Job : Held)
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
		for (const FRecordset Printer : Sudo()) // what is stored, not what the person saving may see of it
		{
			const FRecordset Station = Printer.Related("station_user_id"), Company = Printer.Related("company_id");
			const std::vector<st_id> WorksIn = Station.Related("company_ids").Ids();
			if (std::find(WorksIn.begin(), WorksIn.end(), Company.Id()) == WorksIn.end())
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
		for (FIrPrinter& Printer : *this)
		{
			RefuseUnlessStation(Printer, Env().Uid());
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
		const FDomain Free = FDomain{{"claimed_until", ST_EQ, FValue()}} || FDomain{{"claimed_until", ST_LE, SecondsFromNow(System, 0)}};
		const FRecordset Job = Base::Search(System.Env()["ir.printer.job"], (FDomain{{"printer_id", ST_IN, FValue::Ids(*this)}} && Free).OrderBy("id").Limit(1));
		Base::Write(Job, Env().Vals({{"station", Env().Hold(std::string(Station))}, {"claimed_until", SecondsFromNow(System, FIrPrinterJob::ClaimSeconds)}}));
		return Job;
	}

	FRecordset FIrPrinter::TakeJobs_Implementation()
	{
		return ClaimJob(NoName);
	}

	FRecordset FIrPrinter::Queue_Implementation(std::string_view Called, std::string_view Bytes)
	{
		const FRecordset Waiting = Env().Sudo()["ir.printer.job"];
		const auto RefuseWhenFull = [&]
		{
			if (Base::SearchCount(Waiting, FDomain{{"printer_id", ST_EQ, FValue::Ref(Id())}}) >= MostWaiting)
			{
				throw FError(FLocText("Base", "PrinterFull", "The printer has 50 documents waiting: send this again once it has printed some."));
			}
		};
		RefuseWhenFull();                                            // untested: only spares a full printer's senders storing what is taken back below
		const FRecordset File = Base::AddFile(Env(), Called, Bytes); // before the printer is locked, as a store may be slow; refused, it is taken back
		Sudo().LockForChange();                                      // one sender after the other counts and adds
		RefuseWhenFull();
		return Base::Create(Waiting, Env().Vals({{"printer_id", FValue::Ref(Id())}, {"name", FValue(Called)}, {"document_id", FValue::Ref(File.Id())}}));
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

} // namespace Strata
