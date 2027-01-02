// What a request may ask of a model's records: the actions there are, and running one by its name. Each takes the request's
// body and gives the answer's; what they refuse is thrown.
#pragma once
#include "server/ServerRequest.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{
	// The actions every model has, by name, besides its methods.
	std::vector<std::string> BuiltIn();
	bool IsBuiltIn(std::string_view Name);
	// Whether the action of this name is one of them that changes nothing, so that it may be asked of a database that is only
	// read from (WorkInRequest). No method is: what an app does in one is not known. Nor is what describes a model, its views and its
	// fields: a screen keeps those with the mark of when they last changed, which is the main database's.
	bool OnlyReads(std::string_view Name);

	// Runs an action: one of BuiltIn(), or "call/<method>".
	// Any action may come with "context": what travels with the work, as in Odoo
	// ({"active_test": false, "default_partner_id": 7, "date": "2026-01-31"}). One that changes records may come with "stamps",
	// the version of each of "ids" it is about: RequireAsRead() in AsRead.h.
	FJson RunActionInContext(FRequest& ClientRequest, FModelClass* Model, const std::string& Action, const FJson& In);

	// ---- ServerActions.cpp
	// Each answers POST /api/models/<model>/<action> for a signed-in person, as them: a model they are allowed nothing on is
	// answered as one that does not exist, and their rights and record rules decide which records and fields there are.

	// {"domain", "limit", "offset" or "from"/"until"/"last", "order", "active_test"?, "fields"?}: the ids of the records the
	// person may read that match, a page of them, with "more" when there are others; with "fields", their values too.
	FJson DoSearch(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// How many records a search would find, without fetching them.
	FJson DoCount(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {"ids", "fields"?}: the values of those records, of the fields the person may see; a record they may not read is refused.
	// With {"stamps": true} also the stamp of each, in the order of the ids, for what is done with them next (AsRead.h).
	FJson DoRead(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {}: {"id": ...}, sealed for the person: what one create may bring along as "save_id", so that its record is made once however
	// often it is asked. For whoever may create the model's records.
	FJson DoNewId(const FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {"values", "save_id"?}: makes a record and gives its "id"; given a list of values, makes them together, all or none, and
	// gives their "ids". For whoever may create the model's records. Where the record with that "save_id" is there, nothing is
	// made, whatever the values, and "kept_before": true stands beside its id. {"save_id"} alone only asks whether it is there:
	// an "id" of null says that it is not.
	FJson DoCreate(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// The same values for several records, or, as "each", its own for each of them: all of it or nothing.
	FJson DoWrite(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// Records put in the order given, by a whole number field that keeps it. `moved`, a record that was
	// dragged, gets its new values first: {"id": 7, "values": {"stage_id": 3}}, all of it or nothing.
	// The list may be the first part of a longer one, so the last keeps its number and those above get
	// lower ones, and only where the order is not already right: what comes after them, which was not
	// sent, stays after them. Two with the same number keep the order they have by the model's own.
	FJson DoResequence(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {"ids"}: deletes those records, for whoever may delete each of them; too many for one go are gone at once and taken
	// away by a background job, whose id is given as "job".
	FJson DoUnlink(const FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {"ids", "values"?}: a copy of each record, with the values given in place of its own; for whoever may read them and
	// create the model's records. Gives the new ids.
	FJson DoCopy(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {}: the values a new record would start with, of the fields the person may see; nothing is made.
	FJson DoDefaultGet(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {"name"?, "domain"?, "limit"?}: [id, display name] of the records whose name holds the text, among those the person may
	// read; what a field linking to the model offers as it is typed in.
	FJson DoNameSearch(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {"id"?, "values", "field"}: what a form holds after a field changed, and, when its onchange methods
	// warned, {"warning": {"title", "message", "type"}}: text for the person, deciding nothing.
	FJson DoOnchange(FRequest& ClientRequest, FModelClass* Model, const FJson& In);
	// {"id"?, "values"}: what saving a form of roles or access would take from the person saving it, asked while they fill
	// it in: {"warning": "..."}, empty when nothing. The save is made and taken back; other models are not asked.
	FJson DoCheckSave(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {"ids"}: those of the ids that are records the person may read; one deleted, or hidden from them, is left out alike.
	FJson DoExists(const FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// ---- ServerLinked.cpp

	// {"id", "links": ["sale.order.partner_id", ...]}: how many records link to this one, for each link the person may know of:
	// {"counts": {"sale.order.partner_id": {"count": 5, "more": false}}}. Only those they may read are counted, by the record
	// rules and in the companies they work in, archived ones left out as in any list; "more" says that there are others past
	// the thousand counted. A link that is none, and one kept from them, are left out alike.
	// With "windows": [12, ...], the numbers of window actions, also how many records each shows when it is opened for this one:
	// {"windows": {"12": {"count": 5, "more": false}}}, by the condition kept with the window, up to ten thousand. One that is not
	// there, that is not the person's, or whose condition cannot be worked out here is left out.
	FJson DoLinkedCounts(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// ---- ServerCall.cpp

	// Calls a method of the model, as an app declared it: {"result": what it gave back}; of one that gives values, the action
	// they are (AnsweredAction), or null.
	FJson DoCall(FRequest& ClientRequest, FModelClass* Model, const std::string& Name, const FJson& In);

	// ---- ServerAnsweredActions.cpp

	// The action `Values` say to open, which `Method` of an app gave back, checked and in the shape of ActionJson (ServerMenus.h)
	// with "defaults" and "res_ids" beside it: {"type": "ir.actions.act_window", "res_model" or "id", "view_mode", "target",
	// "res_id", "default_..."}, {"type": "ir.actions.act_url", "url", "target"} or {"type": "ir.actions.act_window_close"}.
	// Null for values that are no action, and for one that opens what the person may not read.
	FJson AnsweredAction(const FRequest& ClientRequest, const std::string& Method, const FValsObj& Values);

	// ---- ServerGroups.cpp

	// Totals of records by group, for lists, boards and charts.
	FJson DoReadGroup(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// ---- ServerSheets.cpp

	// The records named, or all those a search finds, as a file; see Exchange.h.
	FJson DoExport(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// "later": "Import into Contacts" has it run as a background job under that name, and gives {"job": id}: for files that take long.
	FJson DoImport(FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// {"ids": [...], "document": id}: the records as a PDF. {"keep": true}: added as a file of the person asking, for a message to
	// carry, instead of being sent whole.
	FJson DoPrint(const FRequest& ClientRequest, FModelClass* Model, const FJson& In);

	// ---- ServerBoundActions.cpp

	// {"action": id, "ids": [...]}: a server action of the model run on those records, as the person. {"result": what to show
	// next (an action, a text, or null)}.
	FJson DoRunAction(FRequest& ClientRequest, FModelClass* Model, const FJson& In);
	// The server actions the model's lists and forms offer the person in their Actions menu: [{"id", "name", "views"}].
	FJson BoundActions(const FRequest& ClientRequest, const FModelClass* Model);
	// What a menu entry or a result leading to a server, address or client action gives the client: {"model", "id", "name"}
	// and, by kind, "res_model"; "url" and "target"; or "tag" and "params". Null for one the person may not use, or of no such kind.
	FJson OtherActionJson(const FRequest& ClientRequest, const std::string& Kind, st_id Id);
} // namespace Strata::Server
