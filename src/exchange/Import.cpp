// Records out of a file (Exchange.h): the rows are read as the fields of their columns, saved, and taken back again when only
// a test was asked for or something went wrong.
#include "access/Access.h"
#include "Strata/Sdk.h"
#include "basics/WorkMeasure.h"
#include "exchange/CellValues.h"
#include "exchange/Columns.h"
#include "exchange/Exchange.h"
#include "exchange/ImportParts.h"
#include "exchange/RecordReader.h"
#include "exchange/RecordSaver.h"
#include "exchange/RequestParts.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#define LOCTEXT_NAMESPACE "Exchange"

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;

	namespace
	{
		// The lines of the records that were not saved: each from its first to the one before the next record. `Lines`: how many there are.
		FJson FailedLines(const std::vector<FParsed>& Parsed, const FImportProblems& Problems, size_t Lines)
		{
			FJson Failed = FJson::array();
			for (size_t Index = 0; Index < Parsed.size(); ++Index)
			{
				const size_t First = Parsed.at(Index).Row;
				const size_t Next = Index + 1 < Parsed.size() ? Parsed.at(Index + 1).Row : Lines;
				for (size_t Row = First; Problems.HasFailed(First) && Row < Next; ++Row)
				{
					FWorkMeasure::CountAnswer(3 * sizeof(FJson));
					Failed.push_back(Row);
				}
			}
			return Failed;
		}
	} // namespace

	void RequireImportRole(Core::FEnv* Env)
	{
		if (!HasGroup(Env, "base.group_allow_import"))
		{
			throw FAccessError(LOCTEXT("MayNotImport", "You may not import records. Ask your administrator for the role 'Access to import feature'."));
		}
	}

	FJson Import(Core::FEnv* Env, FModelClass* Model, const FJson& In, const FValuesOf& Values, const FProgress& Progress)
	{
		RequireImportRole(Env);
		const std::string Mode = OneOf(In, "mode", {"test", "save", "good"});
		const std::vector<FColumn> Columns = ColumnsOf(Env, Model, ListOf(In, "fields", "a list of fields, one for each column, with null for a column to leave out"));
		const FImportRows Rows(In);
		if (!IsOperationAllowed(Env, Model, ST_PERM_WRITE))
		{
			RequireRight(Env, Model, ST_PERM_CREATE);
		}
		Core::FEnv& Asked = RequirePointed(Env);
		const Strata::FEnv Work(Asked.Raw());
		// As Odoo: nobody is told of records made by an import and nothing is noted in the history of
		// those it changes, unless the person asks for it (the owner, 2026-12-12: "Back to Odoo's way").
		const FContextScope Quietly = Work.WithContext({{"import_file", true}, {"tracking_disable", !FlagOf(In, "tracking")}});
		const std::string Dates = OneOf(In, "dates", {"iso", "dmy", "mdy"});
		const std::string Decimal = OneOf(In, "decimal", {".", ","});
		const FCellValues CellValues(Dates, Decimal, ClockOf(Env));
		FImportProblems Problems;
		const uint32_t Before = Asked.Savepoint(); // what is not kept goes back to here: a batch around it keeps its earlier calls (534)
		FWorkMeasure::FHeld Held;                  // for as long as the records are
		const std::vector<FParsed> Parsed = FRecordReader(Env, Rows, CellValues, Problems, Held).ReadAll(Model, Columns);

		FSaved Saved = FRecordSaver(Env, Model, Values, Problems).SaveAll(Parsed, Rows.Num(), Progress);
		const bool bKeep = Mode != "test" && !Saved.Ids.empty() && (Mode == "good" || !Problems.AnyFailed());
		Asked.SavepointEnd(Before, bKeep, true);
		Saved.Ids.resize(bKeep ? std::min<size_t>(Saved.Ids.size(), 1000) : 0); // for a client to show: not the whole list of a large file
		FJson Out = FJson::object();
		Out["saved"] = bKeep;
		Out["created"] = Saved.Created;
		Out["updated"] = Saved.Updated;
		Out["ids"] = Saved.Ids;
		Out["failed"] = FailedLines(Parsed, Problems, Rows.Num());
		Problems.PutInto(Out);
		return Out;
	}

} // namespace Strata::Server::Exchange

#undef LOCTEXT_NAMESPACE
