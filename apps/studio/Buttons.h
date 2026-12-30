// The buttons an administrator puts on a form. What one may do is a closed list: it opens a window there is, with all its records
// or with those that link to the one on screen. Whoever presses it opens it with their own rights.
#pragma once

#include "Documents.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// A window made for a button: the one an app has, with the records alone that link to the one on screen. Each is written anew
// from the app's whenever the screen is fitted, and goes with its button.
struct FStudioButton : Strata::TModel<FStudioButton>
{
	STRATA_MODEL_CLASS(FStudioButton)
	static constexpr auto _name = "studio.button";
	static constexpr auto _description = "Window of a button";
	static constexpr bool _by_code = true;

	Strata::TMany2one<Strata::FIrUiView> ViewId = Many2one("view_id", "ir.ui.view").String("Screen").Required().OnDelete(Strata::Cascade).Index();
	Strata::FChar Name = Char("name").Required().Help("The lasting name of the button on its screen.");
	Strata::FInteger ActionId = Integer("action_id").Required().Help("The window made for it, by its number.");

	Strata::FConstraint NameUnique = Unique("view_name_uniq", {"view_id", "name"}, "A button of that name is on this screen already.");
};

namespace Studio
{
	// A button as the changes of a screen say it (Changes.h):
	//   {"tag": "button", "name": "studio_k3f9", "does": "open", "action": "sale.action_orders", "main": true, "ask": "Really?"}
	//   {"tag": "button", "name": "studio_p2w7", "does": "linked", "action": 47, "field": "partner_id", "ask": "Really?"}
	// "main" and "ask" may be left out.
	struct FButton
	{
		std::string Name;
		FDocument Action;  // the window, by the name its app gave it, which it has again when the app is back; else by its number
		std::string Field; // of the records it opens: their link to the one on screen; empty where it opens all of them
		std::string Ask;   // what the person is asked before
		bool bAsks = false;
		bool bMain = false;
	};

	// Reads one button. Anything but these members is refused.
	FButton ButtonIn(const FDocument& New);

	// The buttons that changes add, in their order; refused where there are too many, or two of one name.
	std::vector<FButton> ButtonsIn(const FDocument& Changes);

	// In all that follows, `View` is a screen under Sudo.

	// Refuses buttons on what is no form, and the first that opens what is not there for whoever `Env` works for: gone, and not
	// allowed, are told in the same words. Under Sudo it asks alone whether all is there. One that was published as it is was
	// chosen by somebody who may, and is only asked whether it is there: a colleague can still arrange the rest of the screen,
	// also in an editor that was open before a newer version came without that button.
	void RequireButtons(const Strata::FEnv& Env, const Strata::FRecordset& View, const FDocument& Changes);

	// Refuses a new button that stands elsewhere than in a bar or a box of smart buttons, or on the form of the lines in a
	// field, where it would open what belongs to another record. `Arch`: the screen as the changes leave it.
	void RequireButtonPlaces(const std::string& Arch, const FDocument& Changes);

	// Refuses a new button that says nothing, as the client would show its name, and one that asks first and has no question.
	void RequireWords(const FDocument& Changes);

	// What buttons on this screen can open, of what is in the menus and there for whoever `Env` works for, as a JSON list of {"action": its number,
	// "key": the name its app gave it, or empty, "model": "sale.order", "links": ["partner_id"]}, the fields that link to the
	// records of the screen.
	FDocument OpenableFrom(const Strata::FEnv& Env, const Strata::FRecordset& View);

	// Makes what the buttons need, changes what differs and deletes what none needs any more. Gives the number of the window
	// each opens, by its name. The changes have passed RequireButtons.
	std::map<std::string, int64_t> WriteActions(const Strata::FRecordset& View, const FDocument& Changes);

	// The same as far as it is known without making anything: a button that opens linked records has a window once it is published.
	std::map<std::string, int64_t> KnownActions(const Strata::FRecordset& View, const FDocument& Changes);

	// The rows of studio.button of these screens, under Sudo.
	Strata::FRecordset ButtonsOn(const Strata::FRecordset& Views);

	// Deletes rows of studio.button, and the windows made for them.
	void DropButtons(const Strata::FRecordset& Buttons);
} // namespace Studio
