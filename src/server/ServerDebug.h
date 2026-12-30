// What debug mode asks the server (DEBUG-MODE.md): a screen's technical facts, for Settings, and one record's kept data,
// for whoever may read it.
#pragma once
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <string>
#include <vector>

namespace Strata::Server
{
	// POST /api/debug/screen {"model", "view_type", "view_id"?, "action_id"?}: the view as written, as finished and the
	// views that change it, the search view, the window action, and the model's access rights and record rules. Settings
	// only (base.group_system): others are refused with 403.
	// POST /api/debug/record {"model", "id"}: the record's id, who made and last changed it and when, and its values as
	// read with the person's own rights; its external id for Settings alone. A record the person may not read is 404.
	// POST /api/debug/view, /api/debug/view/try and /api/debug/view/save: ServerViewEditor.h.
	FReply AnswerDebug(const Core::Auth::FWho& Who, bool bPost, const std::vector<std::string>& Parts, const std::string& Body);

	// The text in a field of a record; "" of none.
	std::string TextIn(const FRecordset& Record, const char* Field);
	// The app a view comes from: the module of its external id, or none for one made on the screen.
	std::string AppOf(const Strata::FEnv& System, st_id View);
	// The text under `Key`, or none where there is no text.
	const std::string* TextUnder(const FJson& In, const char* Key);
	// A number under `Key` that names a record, if it is there.
	st_id IdUnder(const FJson& In, const char* Key, bool bRequired);
} // namespace Strata::Server
