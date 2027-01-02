// Exporting, importing and printing, and files turned into rows and back (ServerSheets.h).
#include "server/ServerSheets.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "basics/FairTurns.h"
#include "basics/KeptToTheEnd.h"
#include "basics/OutsideJson.h"
#include "basics/Values.h"
#include "documents/Print.h"
#include "exchange/Exchange.h"
#include "exchange/RequestParts.h"
#include "login/Auth.h"
#include "models/ModelClass.h"
#include "server/PersonsShare.h"
#include "server/ServerActions.h"
#include "server/ServerFiles.h"
#include "server/ServerInput.h"
#include "server/ServerJobs.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include <base/models/ir_attachment.h>
#include <base/models/ir_printer.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Strata::Server
{

	namespace
	{
		const FModelClass* PrinterModel(const FRequest& ClientRequest)
		{
			return ClientRequest.Env()->ModelRegistry->Get(FindPermanentName("ir.printer"));
		}

		// The printer of this id, as the person finds it: of their companies, and one they may print on. Any other is
		// answered as one that is not there.
		FRecordset PrinterFor(const FRequest& ClientRequest, const FJson& Given)
		{
			const int64_t Id = Core::WholeNumberIn(Given).value_or(0);
			if (Id <= 0)
			{
				RefuseRequest(400, R"("printer" is the id of one of the "printers" get_views gives)");
			}
			const Strata::FEnv Asking(ClientRequest.Env()->Raw());
			const FRecordset Found = Core::IsOperationAllowed(ClientRequest.Env(), PrinterModel(ClientRequest), ST_PERM_READ)
			                             ? Base::Search(Asking["ir.printer"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Id)}})
			                             : FRecordset();
			if (Found.IsEmpty())
			{
				RefuseRequest(404, "there is no printer " + std::to_string(Id));
			}
			return Found;
		}

		// Runs one of Exchange.h's functions; a request it calls malformed is answered as any other.
		template <class F>
		auto AnswerExchange(const F& Body) -> decltype(Body())
		{
			try
			{
				return Body();
			}
			catch (const Exchange::FMalformed& Exception)
			{
				RefuseRequest(400, Exception.what());
			}
		}

		// The records an export is of: those named ("ids"), or what the search finds, in its order. With `bSearch` false
		// the search is only checked, and none are given.
		FRecordset ExportedRecords(FRequest& ClientRequest, FModelClass* Model, const FJson& In, bool bSearch)
		{
			if (In.contains("ids"))
			{
				return RecordsFrom(ClientRequest, Model, In, true);
			}
			FDomain& Domain = DomainUnder(ClientRequest, Model, In, 0);
			OrderFrom(Domain, In);
			// untested (always so): searching when only checking is slower, not wrong
			return bSearch ? Base::Search(ClientRequest.All(Model), Domain) : ClientRequest.All(Model).Browse({});
		}

		// What a job that was asked for is to be called: "later", a text.
		std::string JobNameIn(const FJson& In, const char* Like)
		{
			if (!In["later"].is_string())
			{
				RefuseRequest(400, std::string(R"("later" is what the job is called, like ")") + Like + "\"");
			}
			return In["later"].get<std::string>();
		}

	} // namespace

	FJson DoExport(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids", "domain", "active_test", "order", "fields", "format", "compatible", "later"}, "export");
		if (!In.contains("later"))
		{
			return AnswerExchange([&]
			{ return Exchange::Export(ClientRequest.Env(), Model, ExportedRecords(ClientRequest, Model, In, true), In); });
		}
		const std::string Name = JobNameIn(In, "Export of Contacts");
		// What would refuse it later is refused now: the role, the fields, the format, the search; and one who holds too
		// many files already.
		AnswerExchange([&]
		{ return Exchange::ExportFile(ClientRequest.Env(), Model, ExportedRecords(ClientRequest, Model, In, false), In); });
		RefuseTooManyUnsaved(ClientRequest, 0);
		RequireRoomFor(ClientRequest, 1);
		return KeepForLater(ClientRequest, Model, "/export", Name, In);
	}

	FJson ExportToFile(FRequest& ClientRequest, FModelClass* Model, const FJson& In, const std::function<void(int64_t, int64_t)>& Progress)
	{
		RequireRoomFor(ClientRequest, 1); // untested: only spares the work, which is refused below all the same
		const Exchange::FExportedFile Made = AnswerExchange([&]
		{ return Exchange::ExportFile(ClientRequest.Env(), Model, ExportedRecords(ClientRequest, Model, In, true), In, Progress); });
		// Refused, and not only failed as in AddFile: the job is not done over again and again for the same end.
		RequireRoomFor(ClientRequest, Made.Bytes.size());
		// A file bigger than what the person may still hold unsaved fails the job after the work is done; checking
		// before cannot know the size, and no bytes are left behind. The limit is the administrator's (10 GB at first).
		RefuseTooManyUnsaved(ClientRequest, NumberAs<int64_t>(Made.Bytes.size()));
		const FRecordset File = Base::AddFile(Strata::FEnv(ClientRequest.Env()->Raw()), Made.Name, Made.Bytes);
		return FJson{{"file", FileJson(ClientRequest, File.Id())}, {"rows", Made.Rows}};
	}

	FJson DoPrint(const FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids", "document", "keep", "printer"}, "print");
		const std::optional<int64_t> Document = Core::WholeNumberIn(In.value("document", FJson()));
		if (!Document)
		{
			RefuseRequest(400, R"("document" is missing: the id of one of the "documents" get_views gives)");
		}
		const FRecordset Printer = In.contains("printer") ? PrinterFor(ClientRequest, In["printer"]) : FRecordset(); // before the work
		const Documents::FPrinted Made = Documents::Print(RecordsFrom(ClientRequest, Model, In, true), *Document);
		if (!Printer.IsEmpty())
		{
			const FRecordset Job = Base::SendToPrinter(Printer, Made.Name, Made.Bytes);
			return FJson{{"printer", std::string(Printer.Get("name").AsStr())}, {"job", Job.Id()}};
		}
		if (In.value("keep", FJson()) == true)
		{
			RefuseTooManyUnsaved(ClientRequest, NumberAs<int64_t>(Made.Bytes.size()));
			return FileJson(ClientRequest, Base::AddFile(Strata::FEnv(ClientRequest.Env()->Raw()), Made.Name, Made.Bytes).Id());
		}
		return Exchange::FileJson(Made.Name, Made.Bytes);
	}

	FJson DoImport(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"fields", "rows", "mode", "dates", "decimal", "tracking", "heads", "later"}, "import");
		if (!In.contains("later"))
		{
			return ImportRows(ClientRequest, Model, In, nullptr);
		}
		Exchange::RequireImportRole(ClientRequest.Env()); // before a job is made, as when it runs
		return KeepForLater(ClientRequest, Model, "/import", JobNameIn(In, "Import into Contacts"), In);
	}

	FJson ImportRows(FRequest& ClientRequest, FModelClass* Model, const FJson& In, const std::function<void(int64_t, int64_t)>& Progress)
	{
		return AnswerExchange([&]
		{
			const FRequest::FReadingFor Rows(ClientRequest, 0);
			return Exchange::Import(ClientRequest.Env(), Model, In, [&ClientRequest](const FModelClass* Of, const FJson& Values)
			{
				try
				{
					return ValsFrom(ClientRequest, Of, Values, "a row");
				}
				catch (const FProblem& Problem)
				{ // about this row, not about the request
					throw FError(Problem.what());
				}
			}, Progress);
		});
	}

	// Few wait, and for as long as others wait for their share (GSharePatienceMs): each holds a thread (500).
	Core::FFairTurns& SheetTurns()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{ return Core::FTurnRules{.Most = 1, .MostEach = 1, .MostWaiting = 8, .MostWaitingEach = 2}; });
		return *Turns; // counts and who waits: memory alone
	}

	namespace
	{
		// Whoever may import has a turn at it; anybody else is refused before their file is looked at.
		FHeldTurn TurnToRead(const Core::Auth::FWho& Who)
		{
			{
				const FRequest ClientRequest(Who); // ended before the turn is waited for: it has a connection of the database's
				Exchange::RequireImportRole(ClientRequest.Env());
			}
			FHeldTurn Turn = TakeTurn(SheetTurns(), Who.Uid); // no public demo reads one
			if (!Turn)
			{
				throw FProblem(503, "other files are being read already: try again in a moment", "busy");
			}
			return Turn;
		}
	} // namespace

	FReply AnswerSheets(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body)
	{
		if (!bPost)
		{
			RefuseRequest(405, "use POST for files");
		}
		const bool bRead = Parts.at(2) == "read";
		const FHeldTurn Turn = bRead ? TurnToRead(Who) : nullptr;
		const FJson In = ParseBody(Body);
		const FSpoken Language(In);
		bRead ? RefuseUnknownKeys(In, {"data", "sheet", "separator", "context"}, "read") : RefuseUnknownKeys(In, {"name", "rows", "format", "context"}, "write");
		return Reply(AnswerExchange([&]
		{ return bRead ? Exchange::ReadFile(In) : Exchange::MakeFile(In); }));
	}

	FJson PrintersFor(const FRequest& ClientRequest)
	{
		FJson Out = FJson::array();
		const Strata::FEnv Asking(ClientRequest.Env()->Raw());
		// Whoever opens a model with documents holds base.group_user today, which may read printers; this is for portal users.
		// untested (never so): no user who may open documents lacks the right to read printers yet
		if (!Core::IsOperationAllowed(ClientRequest.Env(), PrinterModel(ClientRequest), ST_PERM_READ))
		{
			return Out;
		}
		const FRecordset Printers = Base::Search(Asking["ir.printer"], FDomain{}.OrderBy("name, id").Limit(100));
		const FDatetimeValue Lately = Now().AddSeconds(-60); // the station asks every few seconds
		for (uint32_t Index = 0; Index < Printers.Num(); ++Index)
		{
			const FRecordset One = Printers[Index];
			const FValue LastAsked = One.Get("last_seen");
			Out.push_back({{"id", One.Id()}, {"name", std::string(One.Get("name").AsStr())}, {"on", !LastAsked.IsNull() && LastAsked.AsDatetime() >= Lately}});
		}
		return Out;
	}

} // namespace Strata::Server
