// What an app is made of in Studio: its name and picture where it was made here, and the entries put into its menu. An entry is a
// way to a screen there is. It never gives anybody a right: who may not read what it opens is not sent it by the server.
#pragma once

#include "Documents.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <optional>
#include <string>
#include <vector>

namespace Studio
{
	inline constexpr size_t LongestEntry = 60;     // characters of an entry's label, and of an app's name
	inline constexpr size_t MostEntries = 200;     // of Studio's in one app
	inline constexpr int64_t MostOfAllApps = 1000; // of Studio's together: the menus go to everybody who opens the ERP

	// Where an entry stands: under or after this one of the menu, one of Studio's by its lasting name, or a shipped one by the
	// name its app gave it, which it has again when the app is back, else by its number.
	struct FMenuPlace
	{
		std::string Entry;
		FDocument Menu;
	};

	// The place an entry, or a dashboard, names as its "under" or its "after"; none where it is left out. Refuses what is no place.
	std::optional<FMenuPlace> MenuPlaceIn(const FDocument& Written, const char* Key);

	struct FEntry
	{
		std::string Name{}; // "studio_ab12", given by the editor
		std::string Label{};
		std::optional<FMenuPlace> Under{}; // the app itself where it is left out
		std::optional<FMenuPlace> After{}; // before all others where it is left out, at the end where that one is gone
		std::string Kind{};                // "screen", "records" or "group"
		FDocument Action{};                // the window, by its name or its number
		FDocument Conditions{};            // of "records": which of them alone (Conditions.h)
		FDocument Opens{};                 // these three as they were sent, to compare
		std::vector<std::string> Roles{};  // one of them is enough; none: everybody who may read what it opens
	};

	struct FAppAbout
	{
		std::string Name{};
		std::string Picture{}; // the drawing in static/ without its ending, "app-bike"; empty for the first letter of the name
		std::vector<std::string> Roles{};
	};

	// The content of a version:
	//   {"about": {"name": "Rentals", "picture": "app-bike", "roles": []},                 only of an app made here
	//    "entries": [{"name": "studio_ab12", "label": "Late orders", "under": {"menu": "sale.menu_orders"}, "after": {"entry": "studio_k3f9"},
	//                 "opens": {"kind": "records", "action": "sale.action_orders", "conditions": [["state", "=", "sale"]]}, "roles": []}]}
	// "under", "after" and "roles" may be left out. An entry of Studio's that "under" or "after" name stands earlier in the list, so
	// there is no circle. The menu has two steps, as people are shown it: an entry stands in the bar, or under one of the bar that
	// opens nothing itself.
	struct FAppContent
	{
		FAppAbout About{};
		std::vector<FEntry> Entries{};
	};

	// Reads it; anything but these members is refused.
	FAppContent ContentIn(const FDocument& Content, bool bOwn);

	// Whether what an entry opens is there for whoever `Env` works for (IsWindowFor); under Sudo whether it is there alone. Throws
	// where they cannot search its records so: a field that is kept from them is refused in the words of one that is not there.
	bool IsThere(const Strata::FEnv& Env, const FEntry& Entry);

	// The condition of a window with those of an entry of the kind "records" beside it; empty where nothing can be put into it.
	std::string DomainOf(const Strata::FRecordset& Window, const FEntry& Entry);

	// In all that follows, `App` is one record of studio.app under Sudo.

	// Refuses the first entry that opens what is not there for whoever `Env` works for, and the first role that is not there: gone,
	// and not allowed, are told in the same words. What was published just so was chosen by somebody who may, and waits in the
	// arrangement until it is back where an app took it along: it is not asked about.
	void RequireThere(const Strata::FEnv& Env, const Strata::FRecordset& App, const FAppContent& Content);

	// The content without the entries that would be refused so, and without the new ones that stood in a group among them. What
	// stood after one of them stands where it stood.
	FDocument WithoutGone(const Strata::FEnv& Env, const Strata::FRecordset& App, const FDocument& Content);

	// Refuses an entry that says nothing, and an app without a name.
	void RequireEntryLabels(const FAppContent& Content, bool bOwn);

	// Makes the menu so, changing what differs and deleting what is in it no more. What an entry needs may be gone by now: such a
	// one is left out until it is back. No row of an app's own is ever written.
	void WriteMenu(const Strata::FRecordset& App, const FAppContent& Content);

	// These menus and all below them, also those switched off.
	Strata::FRecordset MenusBelow(const Strata::FRecordset& Menus);

	// The rows of studio.entry that have one of these menus. Which entry has which menu changes with every publishing.
	Strata::FRecordset EntriesAt(const Strata::FRecordset& Menus);

	// Deletes rows of studio.entry with their menus and the windows made for them; the menus of `Staying` are somebody else's to delete.
	void DropEntries(const Strata::FRecordset& Entries, const Strata::FRecordset& Staying);
	// Deletes menus, also those that somebody put below one another in a circle. What somebody put under them by hand moves up.
	void DropMenus(const Strata::FRecordset& Menus);
} // namespace Studio
