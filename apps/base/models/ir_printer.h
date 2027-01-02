// Printing straight on another machine: a printer is a browser left open there, logged in with the machine's own account,
// on the Print Station screen. Whoever may use the printer prints a document on it from the Print menu: the server makes the
// PDF with the sender's rights, as for a download, and keeps it as a job; the station takes one job after the other, each for
// itself alone, prints it in the browser's silent printing mode (Chrome started with --kiosk-printing), and says so (ir_printer.cpp).
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// A machine that prints what is sent to it, for the people of one company or those named.
	struct FIrPrinter : TModel<FIrPrinter>
	{
		STRATA_MODEL_CLASS(FIrPrinter)
		static constexpr auto _name = "ir.printer";
		static constexpr auto _description = "Printer";
		static constexpr auto _order = "name, id";

		// The most documents a printer keeps waiting: whoever sends more is told to wait, so nobody fills the store through it.
		static constexpr int64_t MostWaiting = 50;
		// And of one sender: nobody alone shuts the others out.
		static constexpr int64_t MostOfOneSender = 25;

		FChar Name = Char("name").Required();
		FMany2one CompanyId = Many2one("company_id", "res.company").String("Company").Required().Index().OnDelete(Cascade).DefaultFrom("_default_company");
		FMany2one StationUserId = Many2one("station_user_id", "res.users")
		                              .String("Printing account")
		                              .Required()
		                              .OnDelete(Cascade)
		                              .Index()
		                              .Help("The account logged in on the Print Station screen of the machine that prints. It works in the printer's company. Only it receives the documents.");
		FMany2many UserIds = Many2many("user_ids", "res.users")
		                         .Relation("ir_printer_res_users_rel", "printer_id", "user_id")
		                         .String("Who may print on it")
		                         .Help("Nobody named: everyone of its company.");
		FDatetime LastSeen = Datetime("last_seen").String("Last asked for work").Readonly();
		FBoolean Active = Boolean("active").Default(true);

		FRecordRule CompanyRule = Rule("ir_printer_company_rule", FLocText("Base", "RulePrinterCompany", "Printers of the companies the user works in"),
		                               FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = UserCompanies}})
		                              .Global();
		FRecordRule UsedRule =
			Rule("ir_printer_used_rule", FLocText("Base", "RulePrinterUsed", "Printers the user may print on, and the one their machine is"),
		         FDomain{{.Field = "user_ids", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "user_ids", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}} || FDomain{{.Field = "station_user_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}})
				.OnFor({"base.group_user"});
		FRecordRule AllRule = Rule("ir_printer_all_rule", FLocText("Base", "RulePrinterAll", "Every printer"), FDomain()).OnFor({"base.group_system"});

		STRATA_METHOD("_default_company", DefaultCompany)
		FValue DefaultCompany_Implementation()
		{
			const FRecordset Company = Env().Company();
			return Company.IsEmpty() ? FValue() : FValue::Ref(Company.Id());
		}

		// An account that does not work in the printer's company is not shown the printer, and would never receive a document. Asked
		// when either is chosen: a printer that is so already, of before 2026-12-22 or as its account left the company, stays.
		STRATA_CONSTRAINS("_check_station_company", CheckStationCompany, "company_id", "station_user_id")
		void CheckStationCompany_Implementation();

		// The oldest document waiting for these printers that no station has, now `Station`'s; none when nothing waits. Asked by
		// the printers' own account alone, which works in their company, under a name each opened page makes up for itself, as two
		// may be open at once. One sent while the printer had another account waits until its sender says that this one may have it (print_again). Notes when it asked, which the senders see as the printer being on.
		STRATA_METHOD("claim_job", ClaimJob)
		FRecordset ClaimJob_Implementation(std::string_view Station);
		// The same for a station of before 2026-12-22, which says no name.
		STRATA_METHOD("take_jobs", TakeJobs)
		FRecordset TakeJobs_Implementation();

		// A document made for the sender, kept as a job of this printer; refused when too many wait.
		STRATA_METHOD("_queue", Queue)
		FRecordset Queue_Implementation(std::string_view Called, std::string_view Bytes);
	};

	// A document waiting for a printer: who sent it (create_uid), its PDF, and which station has it. Deleted once it is printed,
	// when it is taken back, and when nobody printed it for a week.
	struct FIrPrinterJob : TModel<FIrPrinterJob>
	{
		STRATA_MODEL_CLASS(FIrPrinterJob)
		static constexpr auto _name = "ir.printer.job";
		static constexpr auto _description = "Document sent to a printer";
		static constexpr auto _order = "id desc";

		// How long a station has a document it took or asked for again, in seconds; then it is lost and another takes it.
		// Note: the station asks again just before it prints, so two minutes are for the printing alone, which takes seconds.
		// What is left: a document prints twice when its station printed it and could not say so within them, though it says so
		// again and again until it is heard: it was closed in that moment or had no network for so long, or the browser's print
		// window (never there with --kiosk-printing) stood open longer.
		// The other way round, a document that is never printed, is worse: nobody would know.
		static constexpr int64_t ClaimSeconds = 120;
		// How long one that did not print waits, so that those after it have their turn.
		static constexpr int64_t SecondsAfterFailure = 60;
		// How long one waits at the most, so that no PDF stays for good: a week, so that a printer that is off over a holiday prints.
		static constexpr int64_t SecondsKept = int64_t{7} * 86400;

		FMany2one PrinterId = Many2one("printer_id", "ir.printer").String("Printer").Required().Index().OnDelete(Cascade).Readonly();
		FChar Name = Char("name").String("Document").Required().Readonly();
		FMany2one Document = File("document_id").String("PDF").Readonly().Copy(false);
		// The printer's account when it was sent. Whoever is made the printer's account later neither takes nor opens it: a Settings
		// administrator, who may change a printer, could else open what waits. None in one sent before this was kept: its sender's alone.
		FMany2one AccountId = Many2one("account_id", "res.users").String("Printing account").Secret();
		FChar Station = Char("station").Secret();                                           // the name of the station that has it; none: nobody has
		FDatetime ClaimedUntil = Datetime("claimed_until").String("Kept until").Readonly(); // by the database's clock; until then no station takes it
		FDatetime WaitsSince = Datetime("waits_since").String("Waiting since").Required().DefaultFrom("_default_now").Readonly();
		FBoolean Aside = Boolean("aside").String("Put aside").Default(false).Readonly().Help("It waited when this database was copied or backed up, and the database it comes from may have printed it since. It prints here only once somebody says so (Print again).");

		FBoolean OfOtherAccount = Boolean("of_other_account").String("For the account before").Compute("_compute_of_other_account").Depends({"account_id", "printer_id.station_user_id"}).Help("The printer has another account since this was sent, and does not print it. Its sender has it printed there with Print again.");

		FRecordRule OwnRule = Rule("ir_printer_job_own_rule", FLocText("Base", "RulePrinterJobOwn", "Documents the user sent, and those sent to their machine"),
		                           FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}} || FDomain{{.Field = "printer_id.station_user_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}})
		                          .OnFor({"base.group_user"});
		FRecordRule AllRule = Rule("ir_printer_job_all_rule", FLocText("Base", "RulePrinterJobAll", "Every document sent to a printer of the companies the user works in"), FDomain{{.Field = "printer_id.company_id", .OperatorCode = ST_IN, .Value = UserCompanies}}).OnFor({"base.group_system"});

		// The station called so goes on having them, from now on for as long as when it took them. Refused when another has them.
		STRATA_METHOD("renew_claim", RenewClaim)
		bool RenewClaim_Implementation(std::string_view StationName);
		// Said by the station that has them, by its name: printed, and the jobs and their PDFs are deleted, or not, and they wait a minute.
		STRATA_METHOD("end_claim", EndClaim)
		bool EndClaim_Implementation(std::string_view StationName, bool bPrinted);
		// The same as printed, for a station that says no name (take_jobs).
		STRATA_METHOD("mark_printed", MarkPrinted)
		bool MarkPrinted_Implementation();

		STRATA_METHOD("_compute_of_other_account", ComputeOfOtherAccount)
		void ComputeOfOtherAccount_Implementation();

		// Said by who sent them, or by a Settings administrator. Has documents that were put aside wait for their printer again.
		// Where the printer has another account since, its sender alone says so, who then lets that account have the document (786).
		STRATA_METHOD("print_again", PrintAgain)
		bool PrintAgain_Implementation();
		// Takes documents back that did not print yet; refused while a station has one.
		STRATA_METHOD("take_back", TakeBack)
		bool TakeBack_Implementation();

		// What waited in the database this one was copied from is put aside (FIrJob's method of this name says when).
		STRATA_METHOD("_settle_copy", SettleCopy)
		void SettleCopy_Implementation();
		// Those nobody printed for a week go, with their PDFs. Run by the server once an hour.
		STRATA_METHOD("_cron_clear", ClearOld)
		void ClearOld_Implementation();
	};

	namespace Base
	{
		inline constexpr TMethod<FRecordset(std::string_view, std::string_view)> PrinterQueue{"_queue"};
		// Sends a document, made with the rights of whoever `Printer` was found for, to that printer; the job made.
		inline FRecordset SendToPrinter(const FRecordset& Printer, std::string_view Name, std::string_view Bytes)
		{
			return PrinterQueue(Printer, Name, Bytes);
		}
		// Whether somebody may fetch the PDF of a job: who sent it, with whose rights it was made, and the account the
		// printer had then. A Settings administrator sees that it waits, not what is on it (529).
		// review: never of the account the printer has now, which whoever administers may change
		inline bool MayFetchPrinted(const FRecordset& Job, st_id Uid)
		{
			const FRecordset System = Job.Sudo();
			return System.Related("create_uid").Id() == Uid || System.Related("account_id").Id() == Uid;
		}
	} // namespace Base

} // namespace Strata
