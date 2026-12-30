// Menus and the windows they open: where a client starts.
#pragma once
#include "server/ServerRequest.h"

#include <map>
#include <string>

namespace Strata::Server
{
	// The menu, as a tree: [{"id", "name", "sequence", "action": {"model", "id", "res_model"} or null, "children": [...]}].
	// Only what is there for the person asking: an entry kept for roles they hold none of is left
	// out with everything under it, so is one that opens records they may not read, and so is one
	// that opens nothing and has nothing left under it. The menu itself is read as the system,
	// as views are: what a user gets of it is decided here, not by rights on ir.ui.menu.
	FJson MenusJson(const FRequest& ClientRequest);

	// A window action, ready for a client: its conditions and context as JSON, its kinds of view as a list. One that is gone and
	// one that opens what the person may not read are refused with the same words.
	FJson ActionJson(const FRequest& ClientRequest, const std::string& IdText);
	// The same, or null where ActionJson refuses.
	FJson WindowActionJson(const FRequest& ClientRequest, st_id Id);

	// The model of that name, if the person asking may read it, one without records (a settings screen) too; null for one that
	// is not there as for one they may not.
	const FModelClass* ReadableModel(const FRequest& ClientRequest, const std::string& Name);

	// The names of a model's records that came from data files, by record: "sale.menu_root". A menu, an action or a screen is
	// translated under that name (NamedIn).
	std::map<st_id, std::string> ExternalIds(const Strata::FEnv& Env, const char* Model);
	// `Source`, what the record with this id is called, in the language of the work.
	std::string NamedIn(const std::map<st_id, std::string>& Keys, const char* Model, st_id Id, const std::string& Source);
	// The picture in an app's files that "sale,static/icon.svg" names, as a data: address; empty when there is none.
	std::string PictureOf(const std::string& Written);

	// Puts the kinds of view a window action offers ("list,form") into it as the client reads them: "view_mode", the kinds in
	// order, and "views", [[view id or null, kind], ...]. `First`: the id of the view of the first kind, or null for the model's own.
	void PutViewKinds(FJson& Action, const std::string& Written, const FJson& First);
} // namespace Strata::Server
