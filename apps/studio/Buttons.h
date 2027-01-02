// The buttons an administrator puts on a form. What one may do is a closed list: it opens a window there is, with all its records
// or with those that link to the one on screen, prints the one on screen as a document there is, or gets a letter about it ready,
// which nobody but the person at the screen sends. Whoever presses it does so with their own rights.
#pragma once

#include "Changes.h"
#include "Documents.h"
#include "KeptThings.h"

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
	//   {"tag": "button", "name": "studio_t5r1", "does": "prints", "document": "sale.document_order", "main": true, "ask": "Really?"}
	//   {"tag": "button", "name": "studio_h8d4", "does": "letter", "text": "sale.email_order", "document": 31, "main": true, "ask": "Really?"}
	// "main" and "ask" may be left out, and of a letter the "document" that goes with it. One that prints or writes stands in the bar
	// at the top.
	struct FButton
	{
		std::string Name;
		std::string Does;
		FDocument Action;   // the window, by the name its app gave it, which it has again when the app is back; else by its number
		FDocument Document; // what it prints or sends along, named in the same way
		FDocument Text;     // the ready-made text a letter begins with, too
		std::string Field;  // of the records it opens: their link to the one on screen; empty where it opens all of them
		std::string Ask;    // what the person is asked before
		bool bAsks = false;
		bool bMain = false;
	};

	// Reads one button. Anything but these members is refused.
	FButton ButtonIn(const FDocument& New);

	// The buttons that changes add, in their order; refused where there are too many, or two of one name. Those that count are not among
	// them: they are the engine's.
	std::vector<FButton> ButtonsIn(const FDocument& Changes);

	// For every model that links to the records of a form the engine puts a smart button into its box by itself (views/LinkedButtons.cpp).
	// It is in no view, so a change names it before anything is said of it:
	//   {"tag": "button", "name": "sale.order.partner_id", "does": "counts"}
	// The name is the link: a model, a point and its field. The engine uses that one in place of its own, still counts, and still leaves
	// it out for whoever may not read the linked records. What is named stands before what the engine adds, so an editor names those
	// that stood before it as well.
	bool IsCounting(const FDocument& Change);

	// Reads the link of one; anything that is none is refused.
	std::string LinkedNameIn(const FDocument& New);

	// The links of all that changes name, in their order; refused where one is named twice, or where there are too many.
	std::vector<std::string> LinkedNames(const FDocument& Changes);

	// In all that follows, `View` is a screen under Sudo.

	// Refuses buttons on what is no form, and the first that opens or prints what is not there for whoever `Env` works for: gone, not
	// allowed, of other records and never published are told in the same words. Under Sudo it asks alone whether all is there. One
	// that was published as it is was chosen by somebody who may, and is only asked whether it is there: a colleague can still
	// arrange the rest of the screen, also in an editor that was open before a newer version came without that button. The same is
	// asked of the links of buttons that count.
	void RequireButtons(const Strata::FEnv& Env, const Strata::FRecordset& View, const FDocument& Changes);

	// Whether a link ("sale.order.partner_id") leads to the records of the screen, and whoever `Env` works for may read those that have it.
	bool IsLinkThere(const Strata::FEnv& Env, const Strata::FRecordset& View, const std::string& Name);

	// Whether one of the buttons among these changes prints one of these documents, or sends it along (views under Sudo).
	bool PrintsOneOf(const FDocument& Changes, const Strata::FRecordset& Documents);

	// The names of the buttons among these changes that do this ("prints", "letter") with what is not there.
	std::vector<std::string> LeadingNowhere(const Strata::FRecordset& View, const FDocument& Changes, std::string_view Does);

	// Refuses a new button that stands elsewhere than in a bar or a box of smart buttons, or on the form of the lines in a
	// field, where it would open what belongs to another record, and a letter where the form does not show the messages, among
	// which it is written. One that counts is there once, in the form's own box. `Arch`: the screen as the changes leave it.
	void RequireButtonPlaces(const std::string& Arch, const FDocument& Changes);

	// Whether these changes say something of a button that hangs on where it stands: its picture, or that it is the main one.
	bool SayLooks(const FDocument& Changes);

	// Those of them whose button stands elsewhere once all are made: a picture is for one in the box of smart buttons alone, and the main
	// button is one in the bar at the top. `Look`: the screen with other changes; it is asked once, and only where SayLooks.
	FDocument LooksOutOfPlace(const FLook& Look, const FDocument& Changes);

	// Refuses a new button that says nothing, as the client would show its name, and one that asks first and has no question.
	void RequireWords(const FDocument& Changes);

	// What buttons on this screen can open, of what is in the menus and there for whoever `Env` works for, as a JSON list of {"action": its number,
	// "key": the name its app gave it, or empty, "model": "sale.order", "links": ["partner_id"]}, the fields that link to the
	// records of the screen.
	FDocument OpenableFrom(const Strata::FEnv& Env, const Strata::FRecordset& View);

	// What buttons on this screen can print, of what is there for whoever `Env` works for, as a JSON list of {"key": the name its app
	// gave it, or its number, "name": as the Print menu says it}.
	FDocument PrintableFrom(const Strata::FEnv& Env, const Strata::FRecordset& View);

	// The texts a letter from this screen can begin with, in the same way: those for its records that `Env` may read.
	FDocument TextsFor(const Strata::FEnv& Env, const Strata::FRecordset& View);

	// The smart buttons the engine makes on a form by itself whose records `Env` may read, as a JSON list of {"name": the link, "action":
	// the window it opens, by the name its app gave it, or its number}. `Shipped`: the form's XML as the apps ship it.
	FDocument LinkedFrom(const Strata::FEnv& Env, const Strata::FRecordset& View, const std::string& Shipped);

	// Why no button of this screen can get a letter ready: "mail" where the app for it is not there, "messages" where the form shows
	// none, neither as it is published nor as `Drafted`, its XML with the draft of whoever arranges it; else empty.
	std::string WhyNoLetter(const Strata::FRecordset& View, const std::string& Drafted);

	// Makes what the buttons need, changes what differs and deletes what none needs any more. Gives what each leads to, by its
	// name. The changes have passed RequireButtons.
	FLeads WriteActions(const Strata::FRecordset& View, const FDocument& Changes);

	// The same as far as it is known without making anything: a button that opens linked records has a window once it is published.
	FLeads KnownActions(const Strata::FRecordset& View, const FDocument& Changes);

	// The rows of studio.button of these screens, under Sudo.
	Strata::FRecordset ButtonsOn(const Strata::FRecordset& Views);

	// Deletes rows of studio.button, and the windows made for them.
	void DropButtons(const Strata::FRecordset& Buttons);
} // namespace Studio
