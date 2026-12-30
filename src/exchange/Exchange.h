// Strata: records as files and back. Export writes the records a search finds as an Excel workbook or
// a CSV file; import makes and changes records from the rows of one. What a person may see and do is
// what it is everywhere else: export reads as them, import creates and writes as them.
#pragma once
#include "records/Environment.h"

#include <json.hpp>

#include <functional>

namespace Strata::Server::Exchange
{
	using FJson = nlohmann::ordered_json; // keeps fields in the order they were declared

	// A request that is not put together as these functions ask.
	struct FMalformed : FError
	{
		FMalformed() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	using FProgress = std::function<void(int64_t Done, int64_t Total)>; // told as it goes how many lines are behind it

	// A file of records: what it is called, what is in it, and how many lines it has under the heads.
	struct FExportedFile
	{
		std::string Name, Bytes;
		int64_t Rows = 0;
	};
	// {"fields": ["name", "partner_id/city"], "format": "xlsx" or "csv", "compatible": true}: a file of
	// these records. "compatible" heads the columns with the fields' own names, as an import takes them. For
	// holders of base.group_allow_export. `Progress` is told how many of the records are written.
	FExportedFile ExportFile(Core::FEnv* Env, const Core::FModelClass* Model, const FRecordset& Records, const FJson& In, const FProgress& Progress = nullptr);
	// The same, as {"name", "data" (base64), "rows"}.
	FJson Export(Core::FEnv* Env, const Core::FModelClass* Model, const FRecordset& Records, const FJson& In);

	// Turns {"field": value} as a client sends it into values to save, with the same checks.
	using FValuesOf = std::function<FVals(const Core::FModelClass*, const FJson&)>;
	// {"fields": ["name", "partner_id/id", null], "rows": [["Ada", "base.main_partner", "left out"]], each a
	// text, or a number, which is read the same whatever "decimal" says,
	// "mode": "test", "save" or "good", "dates": "iso", "dmy" or "mdy", "decimal": "." or ",",
	// "tracking": true}. "test" saves nothing and says what would go wrong; "save" saves all of it or
	// nothing; "good" saves the rows that can be saved. Gives {"saved", "created", "updated", "ids",
	// "failed": [rows], "problems": [{"row", "column", "message", "warning"}], "more_problems"}.
	// `Progress` is told how many of the rows are done.
	// Holders of base.group_allow_import only (the owner, 2026-12-16): many records at once are a role of their own.
	FJson Import(Core::FEnv* Env, Core::FModelClass* Model, const FJson& In, const FValuesOf& Values, const FProgress& Progress = nullptr);
	// Refuses whoever does not hold base.group_allow_import; before an import is kept for later too.
	void RequireImportRole(Core::FEnv* Env);

	// {"data": base64, "sheet", "separator"}: a file a person chose, as {"sheets", "sheet", "separator", "rows"}:
	// texts, and numbers where a workbook holds numbers.
	FJson ReadFile(const FJson& In);
	// {"name", "rows": [[...]], "format"}: rows a client has, as a file.
	FJson MakeFile(const FJson& In);
} // namespace Strata::Server::Exchange
