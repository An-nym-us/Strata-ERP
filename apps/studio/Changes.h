// A person's changes to a screen, turned into the view that inherits from it.
#pragma once

#include "Documents.h"

#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Studio
{
	// Changes are a list, applied in order, each to the screen as those before it left it:
	//   {"do": "move", "what": <place>, "where": "before" | "after" | "inside", "at": <place>}
	//   {"do": "add", "new": {"tag": "group", "name": "studio_k3f9"}, "where": ..., "at": <place>}
	//       a field of the screen's model, or an empty group, tabs, tab or heading, whose name begins with studio_. A new filter of a search says
	//       more: "conditions": [["state", "=", "sale"]] (Conditions.h) or "group_by": "date_order:month". So does a button of a
	//       form: what it does, "open", "linked", "prints" or "letter" (Buttons.h). It stands in the bar at the top or in the box of
	//       smart buttons, one that prints or writes in the bar alone, and one that writes needs the messages on the form
	//       (RequireButtonPlaces). One that "counts" is a smart button the engine makes by itself, named here so that it can be arranged
	//       like any other: its name is the link it counts, "sale.order.partner_id", and its place is in the box. The editor gives
	//       a form without one the bar,
	//       {"tag": "header", "name": "studio_..."} in a form, or the box, {"tag": "box"} in a form or its sheet. An app may bring its
	//       own later, so two are not refused. For these alone "where" may be "first" as well: before all that is in there
	//   {"do": "set", "what": <place>, "attribute": "string", "value": "Our words"}     an empty value takes the attribute away
	//   {"do": "remove", "what": <place>}      a field or a filter: a chart is not drawn from it, a search does not offer it. On
	//       other screens the editor hides it instead, so that what an app hangs on it still finds it
	//   {"do": "move", "what": {"tag": "chatter", "nth": 1}, "where": "inside", "at": <tab>}     the messages and activities of the record go
	//       from beside the form into a tab, which the editor makes for them; or with "remove" off the form. Nothing else is done to them
	//       here, and they stay where a button of Studio's writes a letter, which it does among them
	//   {"do": "roles", "what": <place>, "roles": ["sale.group_sale_manager"]}           one at least, beside those the app
	//       asks for. Whatever is moved out of the element afterwards keeps them, so an arrangement says its roles last
	//   {"do": "roles", "what": <place>, "roles": ["studio.not.41.own.trainees"]}         hides the thing from who holds a role, and the
	//       roles built on it, even if another of theirs shows it: the number of the role, and the key it had, which is only for words
	//       (NotRoleIn). Alone in its list: one change for each role. Nobody holds a role of that name, so whatever forgets to turn it
	//       into one (WithRolesNow in KeptRoles.h) hides the thing from everybody
	// A <place> names an element: {"tag": "field", "name": "email", "nth": 1}, the nth such element, counted from 1; one
	// without a name is the nth of its kind. Counted is every one there is, also inside a field (a list of lines). What is kept to
	// roles or hidden can be an app's own HTML too, which nobody picks: Studio does so after an app moved it (KeptThings.h). The tag
	// "box" is the box of smart buttons. A button of Studio's goes by its lasting name, also where a published one opens a window.
	// The columns of the lines within a form, and the list they are in, go by the field that holds the lines, so that another table an
	// app puts before it changes nothing:
	//   {"tag": "field", "name": "product_id", "lines": "order_line", "nth": 1}        a column
	//   {"tag": "list", "lines": "order_line", "nth": 1}                               the list, to set what can be done in it
	//   {"tag": "button", "name": "action_done", "lines": "order_line", "nth": 1}      a button in the lines, or at the top of their list
	// A new column is put "inside" such a list, or beside a column of it; a column never leaves its list. Lines within lines have no place.
	//
	// "set" says words, what a chart is drawn from, and what stands in Settings of Changes.cpp: how a field looks ("widget"), whether
	// people type in the rows ("editable"), whether "New" is there ("create"), whether a field on a card is "bold", whether a pivot table
	// counts the records beside what it adds up ("display_quantity"), and that a click on a number or a bar opens nothing ("disable_linking").
	//   {"do": "set", "what": {"tag": "field", "name": "sequence", "nth": 1}, "attribute": "widget", "value": "handle"}     people put the rows
	//       in order by dragging them, by this column: in a list or in the lines on a form, and only by a stored whole number of this name
	//   {"do": "add", "new": {"tag": "group", "name": "studio_steps"}, "where": "after", "at": <bar at the top>}     a second row of steps, for
	//       a field that is put into it and looks like steps ("widget": "statusbar"). One at the most
	// Of a button it says three things more:
	//   {"do": "set", "what": <button>, "attribute": "help", "value": "Asks the warehouse"}     what is seen when the mouse rests on it:
	//       one line of at most 200 characters. An empty one shows none where the app has one
	//   {"do": "set", "what": <button>, "attribute": "icon", "value": "truck"}     its picture, one of those the client draws; only in
	//       the box of smart buttons (LooksOutOfPlace in Buttons.h). An empty one takes away what the app says of it
	//   {"do": "set", "what": <button>, "attribute": "main", "value": "1"}     it stands out from the others, "0": it does not; only in
	//       the bar at the top. No attribute of that name is written: the class btn-primary comes, or that and oe_highlight go
	// For what is so only at times there is:
	//   {"do": "when", "what": <place>, "attribute": "invisible" | "required" | "readonly",
	//    "rules": [["state", "in", ["cancel"]], ["amount", ">", 5]], "any": false, "beside": true}
	//       "invisible" says when the thing is SHOWN, the other two when the field is so. One to five rules about fields of the same
	//       records (on a column: of the line), which all have to hold, or one of them where "any" is true. What the app says there goes on
	//       to count beside it, unless "beside" is false. The kinds of rules for each kind of field are in ScreenRules.cpp:
	//       "in" and "not in" for choices and links to one record, "=" with true or false for a yes or no, "=" and "!=" for a line of
	//       text, those and < <= > >= for numbers, days and moments, and ["name", "!=", false] for what is filled in, "=" for what is not
	//   {"do": "bar", "what": {"tag": "kanban", "nth": 1}, "field": "state", "tones": {"done": "success"}, "sum": "amount"}
	//       the bar over the columns of a board: a choice, a colour for each of its values (success, warning, danger, info), and a
	//       number that is added up, which may be left out. "field": "" takes the app's own bar away. One at the most
	// These tidy a screen and protect nothing: a client works them out, and nothing but this screen keeps to them.
	//
	// What a search finds, and what a link offers (Filters.h):
	//   {"do": "rules", "what": {"tag": "filter", "name": "late", "nth": 1}, "conditions": [["state", "=", "sale"]]}     other conditions
	//       for a filter of an app that has some and goes by no date. Its name, its roles, its place and its words stay. A later one
	//       takes the place of an earlier one; a filter of Studio's own is added with other conditions instead
	//   {"do": "add", "new": {"tag": "filter", "name": "studio_k3f9", "date": "date_order", "months": [-2, 0], "years": [-2, 0]}, ...}
	//       a filter by a day the records keep: the months and the years it offers, from the first to the last, counted from now, none
	//       more than 24 away
	//   {"do": "add", "new": {"tag": "separator", "name": "studio_s1"}, ...}     in a search a line between filters: of those on the same
	//       side of it any one is enough, across it both must hold. An app's own line can be moved, and not taken off
	//   {"do": "limit", "what": <field>, "conditions": [["active", "=", true]]}     of a link, or links shown as tags: which records it
	//       offers, beside what the app says there. One to twenty rules about the linked records. It protects nothing, and is refused
	//       until the engine holds it (bLimitsHold in Conditions.h)
	//
	// Of a printed document (a view of the kind "document") the parts are "document", "title", "group", "field", "list" (of a table)
	// and "p" (words), and those of WrittenParts: headings, lists, a line and the end of a page. What can be done with them is another list,
	// in PaperChanges.cpp. "move" and "roles" are as above, "remove" takes every part but the whole, "set" takes what stands in Settings
	// there: of the whole "address" and its paper, of a part its heading, how it is written, its size, side and colours, of a column its
	// width and its sum, of a list the order and the grouping of the lines. Of a sheet of labels they are "labels" ("4x12"), "paper" (of a
	// roll, "57x32") and "copies" (the whole number of the record that says how many), and of a field there "class" ("large"). Beside them:
	//   {"do": "add", "new": {"tag": "p", "name": "studio_k3f9", "text": "Thank you.", "as": "h2"}, ...}     words; "as": what else than a
	//       paragraph they are, "h1", "h2", "h3", or "ul" and "ol" with a point for each line
	//   {"do": "add", "new": {"tag": "p", "name": "studio_k3f9", "runs": [{"text": "Dear "}, {"field": "partner_id", "bold": true}]}, ...}
	//       words that do not all look the same, and fields between them: "bold", "italic" and "underlined" are true or not said, beside them
	//       "size", "color" and "ground"; a field can be written ("widget") as "monetary" or "date"
	//   {"do": "add", "new": {"tag": "hr" | "pagebreak", "name": "studio_k3f9"}, ...}     a line, and the end of a page
	//   {"do": "add", "new": {"tag": "group", "name": "studio_k3f9", "kind": "facts" | "totals"}, ...}
	//   {"do": "add", "new": {"tag": "field", "name": "line_ids", "columns": ["product_id", "quantity"]}, ...}     a table
	//   {"do": "say", "what": <p>, "text" or "runs": ..., "looks": {"align": "right"}, "rules": [...]}     other words in its place;
	//       "looks" and "rules": how it looked, and the condition it had
	//   {"do": "when", "what": <place>, "rules": [["state", "=", "sale"]]}     printed only then (PrintRulesText); no rules: always
	//   {"do": "set", "what": {"tag": "document", "nth": 1}, "attribute": "menu", "value": "0"}     a document made in Studio is not offered
	//       in the Print menu (IsOffered in Paper.h). It is no change of the view: PutInPlace sees to it
	// A field can be one of a linked record there, one link away ("partner_id.vat"; RequireLinkedFields in Paper.h). Columns go by their
	// number, and no place says "lines".
	inline constexpr std::string_view PaperKind = "document";

	inline constexpr size_t MostChanges = 1000; // an element of a view holds no more than this, and each change is one within <data>

	// What a button leads to, as a view says it.
	struct FLead
	{
		std::string Type;     // "action": it opens a window; "print": it prints a document; "email": it gets a letter ready
		int64_t Number = 0;   // of that window or document, or of the text the letter begins with
		int64_t Document = 0; // that goes with a letter; none for 0
	};
	using FLeads = std::map<std::string, FLead>;

	// The XML of the inheriting view that makes these changes, empty for none. A change that is not one of the above is refused.
	// `Kind`: of the view that is changed ("form", "document"), which decides which of them there are.
	// `Leads`: what each new button leads to, by the button's name (WriteActions in Buttons.h). It is said last, so that every
	// change finds the button by its name; without it, to try or to look at the screen, the button does nothing.
	std::string LayerOf(const FDocument& Changes, std::string_view Kind, const FLeads& Leads = {});

	[[noreturn]] void RefuseChange();

	// Refuses a document that says anything else than these.
	void RequireOnly(const FDocument& Document, std::initializer_list<std::string_view> Known);

	// The place a change names under `Key`; a change without one is refused.
	FDocument PlaceOf(const FDocument& Change, const char* Key);

	// Whether something can be put into an element of this kind.
	bool CanHold(std::string_view Tag);

	// Whether an element of this kind can be kept to roles: all but those a screen, or the list inside a field, begins with, and the
	// title of a document, without which the others would have a paper that has no name.
	bool CanBeKept(std::string_view Tag);

	// A role something is hidden from: its number counts, and the key it had is only for words.
	struct FNotRole
	{
		int64_t Number = 0;
		std::string Key{};
	};
	// The role "studio.not.41.own.trainees" stands for; none for the name of a role. One that begins so and is not whole is refused.
	std::optional<FNotRole> NotRoleIn(const std::string& Role);

	// Every role a change names. One that hides something from a role names that alone: beside others it would say two things at once.
	std::vector<std::string> RolesNamed(const FDocument& Change);

	// The field a model built on studio.version named; refused when it named none. It is not in Version.cpp: there a compiler
	// sees that the method that names none never returns, and another refuses a method that says so and gives a text.
	std::string_view NamedField(std::string_view Field);
} // namespace Studio
