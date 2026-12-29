// Records as files and files as records: exporting, importing and printing for a request (Exchange.h and Print.h do the work).
#pragma once
#include "basics/FairTurns.h"
#include "server/ServerRequest.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Strata::Server
{
	// Does the import; `Progress` is told how many of the rows are done, and may throw to end it.
	FJson ImportRows(FRequest& ClientRequest, FModelClass* Model, const FJson& In, const std::function<void(int64_t, int64_t)>& Progress);
	// Does an export that was kept for later: the file is kept for whoever asked, on no record, and the answer says which it
	// is, {"file": {"id", "name", "kind", "size", "small"}, "rows"}. `Progress` is told how many of the records are written.
	FJson ExportToFile(FRequest& ClientRequest, FModelClass* Model, const FJson& In, const std::function<void(int64_t, int64_t)>& Progress);

	// POST /api/sheets/read, for holders of base.group_allow_import: turns a file into rows, one file at a time for the whole
	// server, as reading takes many times a file's size in memory. POST /api/sheets/write, for anybody: turns the rows a page
	// shows into a file (a pivot table, the lines of an import to put right). No record is asked for by either.
	FReply AnswerSheets(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body);
	// The turns at reading a file, by the reader's user id.
	Core::FFairTurns& SheetTurns();
	// The printers the person may print on, for the Print menu: [{"id", "name", "on"}]; "on" while its machine asked for work
	// in the last minute.
	FJson PrintersFor(const FRequest& ClientRequest);

} // namespace Strata::Server
