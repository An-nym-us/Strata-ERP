// The XML of a screen changed from debug mode: looked at, tried without keeping anything, kept, taken back.
#pragma once
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <string>

namespace Strata::Server
{
	// The part after /api/debug/view: "" shows, "try" tries, "save" keeps. Each is asked with {"model", "view_type",
	// "view_id"?} and refused with 403 to anybody but Settings: debug mode is something a browser does, which the server cannot
	// tell from any other, so the right to change views is what counts here.
	//
	// Shown is {"id", "name", "type", "arch": the changes kept, "version", "whole": the screen as it is with where each part
	// was written, "shipped": the same without the changes, "views": those that have a part in it, "faults": the kept changes that no
	// longer fit, "history"}.
	// try {..., "arch"}: {"faults": [{"line", "column", "change", "why"}]}, or {"faults": [], "arch": the screen as the person
	// would get it, "whole"}.
	// save {..., "arch", "version"}: what showing it gives then. An empty "arch" takes the changes back. 422 with
	// {"faults"} where something is wrong: nothing of it is kept. 409 with {"who", "when"} when somebody else changed the
	// screen since "version".
	FJson AnswerViewEditor(FRequest& ClientRequest, const std::string& Asked, const FJson& In);
} // namespace Strata::Server
