// What a dashboard is made of, and who is told of what in it. A dashboard gives nobody a right and tells nobody of anything: each
// tile is what the reader's own list or chart would be, asked by their own browser with their own rights, and one they could not
// ask for is not there for them, its title included.
#pragma once

#include "Documents.h"
#include "Entries.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Studio
{
	// The content of a version:
	//   {"name": "Sales", "place": "sale.menu_root", "roles": ["sale.group_sale_manager"],
	//    "items": [{"id": "k3f9", "type": "number", "col": 1, "span": 3, "row": 1, "rows": 2, "title": "Sold this month",
	//               "model": "sale.order", "rules": [["state", "=", "sale"]], "date": "date_order", "period": "month",
	//               "measure": "amount_total", "how": "sum", "tone": "success", "against": "before", "goal": "50000",
	//               "follows": [{"filter": "f3k9x2ab", "field": "date_order"}]}],
	//    "filters": [{"id": "f3k9x2ab", "kind": "date", "label": "When", "start": "month"}]}
	// "place": the app under which it stands in the menu, by the name of its top menu or its number; "" for an app of its own.
	// "under": the group of that app it stands in, {"menu": the same of a menu an app brought} or {"entry": "studio_ab12"} for a group made in
	// Studio (Entries.h, FMenuPlace), whose menu has another number after every publishing; left out: in the app itself. "after": what it
	// stands behind there, {"menu": ...} of an app's, of another dashboard or, on the home screen, of an app; "first": true for the beginning;
	// without both it is at the end. No reader is told of any of these.
	// "roles": who finds it, one of them being enough; none: everybody who is logged in. A tile can have roles as well.
	//
	// What is said of a number, a chart, a table and records alike: "model", "rules" (Conditions.h), and a "period" of the field "date". The
	// client turns a period into two moments on the person's own clock (editor/src/dashboards/periods.js); the server knows the words alone.
	// "follows": which field each filter means there, one of linked records as "order_id.date_order". "from": the window whose entry of the
	// menu it was made from, by its number, for its maker alone; one made before that was kept has none.
	//   number:  "measure", none for how many there are; "how" it is added up; "tone"; what it is compared with, "against" the time
	//            "before" or a "year" earlier; a "goal", as it was typed to the last digit; "less", where less is better
	//   chart:   "measure", "how"; "drawn"; a bar for each "by", of a date with its "part"; colours for each "then_by"; "order"
	//   table:   a line for each "by" and a column for each "across", dates with a "part" and an "across_part"; without "across" one column
	//            alone; one to three "values", numbers or "__count" for how many there are; "how" all of these are added up; "order" of the
	//            lines, "asc" for the smallest first or "name". What a table is high is "rows", as of any tile
	//   records: "fields", the columns; "sort", largest first with "down"; "most" of them
	//   sum:     a number worked out of the tile "first", and of the tile "second" or a "number" that was typed: "how" is "plus", "minus",
	//            "times", "divided" or "percent". The reader's browser works it out of what the two tiles show (editor/src/dashboards/sums.js);
	//            nothing here is ever run. "tone", "goal", "less" as of a number. It is made of numbers and sums, never of itself
	//   words:   "text", plain, of several lines
	// "model", the "by" of a chart, the "by" and the "values" of a table, the "fields" of a list, and the "first" and the "how" of a sum have
	// to be there; what else is left out says nothing.
	//
	// "filters": what a reader can choose for all tiles that follow. The server is never told what they chose: their own browser adds it to
	// questions they could ask anyway. "kind": "date" for a time, "link" for records of a "model", "choice" for one of a few, "text" for
	// a word. "start", what it begins with: a period, "me" for whoever is looking (of users alone), the key of a choice, none of a word.
	inline constexpr size_t LongestDashboard = 200000; // characters
	inline constexpr size_t MostTiles = 20, MostRules = 50, MostColumns = 5, MostFilters = 5;

	// What a tile is called where nothing better is known: as a person counts them.
	std::string NameOfTile(size_t Nth);

	// Reads it; what is none is refused, saying where and what. Whether what it names is there is another question.
	FDocument DashboardIn(std::string_view Content);

	// Whether somebody said where among the menus beside it a dashboard stands. Else it was put at the end, or elsewhere by hand.
	bool IsOrdered(const FDocument& Content);

	// The group of an app that `Under` names, also one that is switched off: a menu right below the app that opens nothing. None where it
	// is not there, and for the number of an entry made in Studio. `App`: its top menu, or none, under Sudo.
	Strata::FRecordset GroupIn(const Strata::FRecordset& App, const FMenuPlace& Under);

	// Whether whoever `Env` works for can put a dashboard into a group (GroupIn): they are sent it, or would be if it held something, as one
	// that was just made.
	bool IsGroupFor(const Strata::FEnv& Env, const Strata::FRecordset& Group);

	// Refuses a tile, a field to follow by, a role, an app and a group that are not there for whoever `Env` works for: gone, and not allowed, are told in the same
	// words. What stood just so in one of `Before` was chosen by somebody who may, and is not refused: an app may have gone, and
	// nobody could go on working then. `Before` is asked for only where something would be refused.
	void RequireOnDashboard(const Strata::FEnv& Env, const FDocument& Content, const std::function<std::vector<FDocument>()>& Before);

	// The ids of the tiles that could not be shown to whoever `Env` works for, and of the sums that are worked out of one of them.
	std::vector<std::string> TilesLost(const Strata::FEnv& Env, const FDocument& Content);

	// The names of the roles a dashboard, or a tile, is kept to.
	std::vector<std::string> RolesOf(const FDocument& Kept);

	// Whether whoever `Env` works for holds one of the roles something is kept to, or it is kept to none. One that is gone is held
	// by nobody.
	bool IsForReader(const Strata::FEnv& Env, const FDocument& Kept);

	// What they are told of a dashboard that is for them: {"name", "items", "filters"}, the tiles they could fill themselves, without the
	// roles, closed up where one is missing, with the ids of those alone that a sum of theirs is worked out of, and the filters
	// some of these follow by a field that is there for them.
	FDocument DashboardFor(const Strata::FEnv& Env, const FDocument& Content);
} // namespace Studio
