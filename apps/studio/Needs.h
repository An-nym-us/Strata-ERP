// Who needs what a person is about to hide, take off, keep to a role or call otherwise: asked before it happens, and once more
// when it is published. Nothing is forbidden for it, but what would leave a screen on which nothing new can be saved.
#pragma once

#include "Documents.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <string>
#include <string_view>

// An app that builds on what screens show (pages of a website, a printed form) extends this model and puts its own lines after
// what the others said.
struct FStudioNeed : Strata::TModel<FStudioNeed>
{
	STRATA_MODEL_CLASS(FStudioNeed)
	static constexpr auto _name = "studio.need";
	static constexpr auto _description = "What needs a part of a screen";
	static constexpr bool _abstract = true;

	// `Asked`, as JSON: {"view": its number, "model": "sale.order", "gone": ["note"], "kept": ["amount"], "renamed": ["email"]},
	// the fields nobody sees on the screen any more, those only some roles see now, and those called otherwise. Gives a JSON
	// list of {"app": its technical name, "what": a sentence for people who know no computers, "stops": true where nothing
	// could be saved or opened any more}. It is shown to administrators of the settings only, so names in it are no secret.
	STRATA_METHOD("_needed_by", NeededBy)
	std::string NeededBy_Implementation(std::string_view) // here, not in a .cpp: an app that extends this is a library of its own
	{
		return "[]";
	}
};

namespace Studio
{
	// Everything that needs what these changes take from the screen as the apps ship it, as a JSON list; those that stop
	// publishing say "stops": true. `Env`: whoever asks. `View`: under Sudo. "why" says which it is, and what else is said:
	//   required   "field", "label" (empty: the field's own), "stops"; "roles", names, where only those can still fill it in;
	//              "not_roles", names, where those cannot any more
	//   asked_for  the same of a field that only the screen asks for, always or for some records: an app may refuse without it, and
	//              nobody knows but the app, so it never stops
	//   sometimes  "field", "label": it always has to be filled in, and with these changes a person can only do so for some records
	//   not_a_column  the same of what cannot be filled in in the rows of a list, or of lines, that people type in only since these changes
	//   hangs_on   "app", "what": the name of a view that comes after Studio's changes, "fields": what of it loses its place
	//   made_of    the same, on another screen that is made out of this one: "screen"
	//   called     another "screen" still calls "field" by "label" (empty: the field's own)
	//   said       "app", "what": a line of another app's (studio.need)
	// A "screen" is {"kind": "list", "title": its own or that of a window that opens it for whoever asks, empty where neither has
	// one, "view": its technical name}. Labels and titles are in the language of whoever asks.
	FDocument NeedsOf(const Strata::FEnv& Env, const Strata::FRecordset& View, const FDocument& Changes);

	// Refuses changes with which nothing new could be saved on the screen any more, or that an app says it cannot do without.
	void RefuseWhatStops(const Strata::FRecordset& View, const FDocument& Changes);
} // namespace Studio
