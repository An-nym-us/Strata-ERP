// What was made in Studio, and taking all of it back (Shipped.h).
#include "Apps.h"
#include "Automation.h"
#include "Changes.h"
#include "Checks.h"
#include "Dashboard.h"
#include "Entries.h"
#include "Layer.h"
#include "Paper.h"
#include "Screen.h"
#include "ScreenWords.h"
#include "Shipped.h"
#include "Side.h"
#include "Windows.h"
#include "studio/Documents.h"
#include "studio/Version.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr size_t MostLines = 200;   // of one kind, for one request
	constexpr size_t MostAtOnce = 2000; // things taken back in one transaction
	constexpr std::string_view ScreenVersions = "studio.screen", AppVersions = "studio.app.version", ActionVersions = "studio.action.version";

	// One thing somebody made, or arranged.
	struct FMadeThing
	{
		FRecordset Thing{};   // under Sudo
		FRecordset Version{}; // what is published, else the caller's own draft; none where there is neither
		int64_t Number = 0;   // of what is published, 0 for nothing
		std::string State{};  // as made_here says it
	};

	// What is there and is to be taken back: a thing that is published and was not taken out of sight already.
	bool IsToBeTaken(const FMadeThing& Made) noexcept
	{
		return Made.Number > 0 && Made.State.empty();
	}

	// ---- what there is of each kind ----

	// The screens somebody arranged or has a draft for, without the documents that were made here.
	FRecordset ScreensArranged(const FEnv& System)
	{
		FRecordset Views = System["ir.ui.view"];
		for (const FRecordset&& Version : Base::Search(System[ScreenVersions], FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "past"}}))
		{
			Views = Views | Version.Related("view_id");
		}
		return Views.Filtered([](const FRecordset& View)
		{ return View.Get("key").AsStr() != Studio::DocumentKey; });
	}

	FRecordset DocumentsMade(const FEnv& System)
	{
		return Base::Search(System["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Studio::DocumentKey}}.WithArchived());
	}

	FRecordset AppsOf(const FEnv& System, bool bOwn)
	{
		return Base::Search(System["studio.app"], FDomain{{.Field = "is_own", .OperatorCode = ST_EQ, .Value = bOwn}});
	}
	FRecordset MenusArranged(const FEnv& System)
	{
		return AppsOf(System, false);
	}
	FRecordset AppsMade(const FEnv& System)
	{
		return AppsOf(System, true);
	}
	FRecordset DashboardsMade(const FEnv& System)
	{
		return Base::Search(System["studio.dashboard"], FDomain());
	}
	FRecordset AutomationsMade(const FEnv& System)
	{
		return Base::Search(System["studio.automation"], FDomain());
	}
	// The models somebody made entries in the menu "Actions" for, or has a draft of them.
	FRecordset ModelsWithActions(const FEnv& System)
	{
		FRecordset Models = System["ir.model"];
		for (const FRecordset&& Version : Base::Search(System[ActionVersions], FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "past"}}))
		{
			Models = Models | Version.Related("model_id");
		}
		return Models;
	}

	// ---- what people call it ----

	std::string NameOfScreen(const FMadeThing& Made)
	{
		return Studio::ScreenInWords(Made.Thing);
	}
	std::string NameOfDocument(const FMadeThing& Made)
	{
		return Studio::TitleOfDocument(Made.Thing);
	}
	std::string NameOfMenu(const FMadeThing& Made)
	{
		return Studio::TextIn(Made.Thing.Related("root_id"), "name");
	}
	std::string NameKept(const FMadeThing& Made)
	{
		return Studio::TextIn(Made.Thing, "name");
	}
	// Of an app or a dashboard: what nobody published yet is called what the draft says.
	std::string NameDrafted(const FMadeThing& Made)
	{
		if (Made.Number > 0 || Made.Version.IsEmpty())
		{
			return NameKept(Made);
		}
		const Studio::FDocument Content = Studio::Parsed(Made.Version.Get("content").AsStr());
		const Studio::FDocument* About = Studio::MemberOf(Content, "about");
		return Studio::TextOf(About == nullptr ? Content : *About, "name");
	}

	// ---- whether it is out of sight, though it is published ----

	std::string NeverOut(const FRecordset& /*unused*/)
	{
		return {};
	}
	std::string OutOfPrintMenu(const FRecordset& View)
	{
		return View.Get("active").AsBool() ? "" : "taken_down";
	}
	std::string AppDown(const FRecordset& App)
	{
		return App.Get("taken_down").AsBool() ? "taken_down" : "";
	}
	std::string DashboardDown(const FRecordset& Dashboard)
	{
		return Dashboard.Get("state").AsStr() == "taken_down" ? "taken_down" : "";
	}
	std::string SwitchedOff(const FRecordset& Automation)
	{
		return Automation.Get("is_on").AsBool() ? "" : "off";
	}

	// ---- taking it back: each gives the number of the version that came of it, 0 where none did ----

	int64_t PublishTakenBack(const FEnv& Env, std::string_view Versions, st_id Thing, const std::string& Content)
	{
		return Cast<FStudioVersion>(Env[Versions]).PublishAs(Thing, Content, LOCTEXT("AllTakenBack", "Everything taken back").ToString());
	}

	// A screen without changes, and a menu without entries.
	int64_t ShipAgain(const FEnv& Env, std::string_view Versions, const FRecordset& Thing)
	{
		return PublishTakenBack(Env, Versions, Thing.Id(), Cast<FStudioVersion>(Env[Versions]).StartingContent(Thing.Id()));
	}

	// The Print menu goes by whether the view of a document is active (Paper.h), and no change of a document says that: so the version
	// holds what was published, for the history, and publishing any other one puts the document back into the menu.
	int64_t TakeOutOfPrintMenu(const FEnv& Env, std::string_view Versions, const FRecordset& Document)
	{
		const int64_t Number = PublishTakenBack(Env, Versions, Document.Id(), Studio::Standing(Studio::PublishedOn(Document, 1)).at("content").dump());
		Base::Write(Document, Document.Env().Vals({{"active", false}})); // access: PublishAs asked whether the caller may arrange it
		return Number;
	}

	int64_t TakeAppDown(const FEnv& Env, std::string_view /*unused*/, const FRecordset& App)
	{
		Cast<FStudioApp>(Env["studio.app"]).TakeDown(App.Id());
		return 0;
	}
	int64_t TakeDashboardDown(const FEnv& Env, std::string_view /*unused*/, const FRecordset& Dashboard)
	{
		Cast<FStudioDashboard>(Env["studio.dashboard"]).TakeDown(Dashboard.Id());
		return 0;
	}
	int64_t SwitchOff(const FEnv& Env, std::string_view /*unused*/, const FRecordset& Automation)
	{
		Cast<FStudioAutomation>(Env["studio.automation"]).Switch(Automation.Id(), false);
		return 0;
	}

	// ---- the list of all kinds ----

	struct FMadeKind
	{
		std::string_view Key{};      // as made_here says it
		std::string_view Side{};     // of the editor (Side.h): where it is not shown to people, such things are neither listed nor taken back
		std::string_view Versions{}; // the model its versions are kept in
		bool bByPeople = false;      // whether the thing itself was made here, and is there before anything of it is published
		int WorkTurn = 0;            // when its things are taken back, the lowest first: what stands in something else goes before that
		FRecordset (*AllOf)(const FEnv& System) = nullptr;
		std::string (*SayName)(const FMadeThing& Made) = nullptr;
		std::string (*StateOf)(const FRecordset& Thing) = nullptr;
		int64_t (*TakeBack)(const FEnv& Env, std::string_view Versions, const FRecordset& Thing) = nullptr;
	};

	// In the order they are shown in, which is that of their turns as well (KeepEveryTurn).
	constexpr std::array<FMadeKind, 7> EveryKind{{
		{"screens", "screens", ScreenVersions, false, 6, ScreensArranged, NameOfScreen, NeverOut, ShipAgain},
		{"documents", "screens", ScreenVersions, true, 5, DocumentsMade, NameOfDocument, OutOfPrintMenu, TakeOutOfPrintMenu},
		{"menus", "apps", AppVersions, false, 3, MenusArranged, NameOfMenu, NeverOut, ShipAgain},
		{"apps", "apps", AppVersions, true, 2, AppsMade, NameDrafted, AppDown, TakeAppDown},
		{"dashboards", "dashboards", "studio.dashboard.version", true, 1, DashboardsMade, NameDrafted, DashboardDown, TakeDashboardDown},
		{"automations", "automations", "studio.automation.version", true, 4, AutomationsMade, NameKept, SwitchedOff, SwitchOff},
		{"actions", "screens", ActionVersions, false, 7, ModelsWithActions, NameKept, NeverOut, ShipAgain},
	}};

	// Those whose side is shown to whoever `Env` works for.
	std::vector<const FMadeKind*> KindsShown(const FEnv& Env)
	{
		std::set<std::string> Sides;
		for (const Studio::FDocument& Side : Studio::Parsed(Cast<FStudioSide>(Env["studio.side"]).Sides()))
		{
			Sides.insert(Studio::TextOf(Side, "key"));
		}
		std::vector<const FMadeKind*> Out;
		for (const FMadeKind& Kind : EveryKind)
		{
			if (Sides.contains(std::string(Kind.Side)))
			{
				Out.push_back(&Kind);
			}
		}
		return Out;
	}

	// ---- reading what there is ----

	struct FMadeGroup
	{
		const FMadeKind* Kind = nullptr;
		std::vector<FMadeThing> Things{};
	};

	struct FAllMade
	{
		std::vector<FMadeGroup> Groups{};
		int64_t Others = 0;      // begun by somebody else, and not published
		bool bForbidden = false; // whether something would have to be taken back that the caller may not arrange
		std::string Said{};      // everything that is published, for the mark
	};

	// Whether whoever `Env` works for may arrange a thing, as the model of its versions decides it.
	bool MayArrange(const FEnv& Env, std::string_view Versions, st_id Thing)
	{
		try
		{
			Cast<FStudioVersion>(Env[Versions]).RequireEditor(Thing);
			return true;
		}
		catch (const FError&)
		{
			return false;
		}
	}

	// What is known of the versions of one kind, by the thing each is of.
	struct FVersionsKnown
	{
		std::map<st_id, FRecordset> Published{}, Mine{};
		std::set<st_id> Begun{}; // by somebody else
	};

	// access: read as the system; what is told of them is asked for thing by thing (MayArrange), and of the drafts of others a number alone
	FVersionsKnown VersionsKnown(const FEnv& Env, std::string_view Versions)
	{
		FVersionsKnown Out;
		const std::string Link(Cast<FStudioVersion>(Env[Versions]).ThingField());
		for (const FRecordset&& Version : Base::Search(Env.Sudo()[Versions], FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "past"}}))
		{
			const st_id Thing = Version.Related(Link).Id();
			if (Version.Get("state").AsStr() == "published")
			{
				Out.Published.emplace(Thing, Version);
			}
			else if (Version.Related("author_id").Id() == Env.Uid())
			{
				Out.Mine.emplace(Thing, Version);
			}
			else
			{
				Out.Begun.insert(Thing);
			}
		}
		return Out;
	}

	// Whether what is published of an app's own screen or menu is as the app ships it: nothing is made there any more.
	bool IsAsShipped(const FEnv& Env, const FMadeKind& Kind, const FMadeThing& Made)
	{
		return !Kind.bByPeople && Studio::Parsed(Made.Version.Get("content").AsStr()) == Studio::Parsed(Cast<FStudioVersion>(Env[Kind.Versions]).StartingContent(Made.Thing.Id()));
	}

	// What is published, as far as the caller may arrange it. Gives whether that is so, or nothing is made there.
	void AddPublished(const FEnv& Env, const FRecordset& Thing, const FRecordset& Version, FMadeGroup& Group, FAllMade& All)
	{
		const FMadeKind& Kind = *Group.Kind;
		const FMadeThing Made{.Thing = Thing, .Version = Version, .Number = Version.Get("number").AsInt(), .State = Kind.StateOf(Thing)};
		All.Said += std::string(Kind.Key) + "," + std::to_string(Thing.Id()) + "," + std::to_string(Made.Number) + "," + Made.State + ";";
		if (IsAsShipped(Env, Kind, Made))
		{
			return;
		}
		if (MayArrange(Env, Kind.Versions, Thing.Id()))
		{
			Group.Things.push_back(Made);
		}
		else
		{
			All.bForbidden = All.bForbidden || IsToBeTaken(Made);
		}
	}

	// Everything there is, as whoever `Env` works for is told of it.
	FAllMade ReadAllMade(const FEnv& Env, const std::vector<const FMadeKind*>& Kinds)
	{
		FAllMade Out;
		for (const FMadeKind* Kind : Kinds)
		{
			FMadeGroup Group{.Kind = Kind};
			const FVersionsKnown Known = VersionsKnown(Env, Kind->Versions);
			for (const FRecordset&& Thing : Kind->AllOf(Env.Sudo()).Sorted([](const FRecordset& One)
			{ return One.Id(); }))
			{
				if (const auto Published = Known.Published.find(Thing.Id()); Published != Known.Published.end())
				{
					AddPublished(Env, Thing, Published->second, Group, Out);
					continue;
				}
				const auto Mine = Known.Mine.find(Thing.Id());
				const bool bMine = Mine != Known.Mine.end() || (Kind->bByPeople && Thing.Related("create_uid").Id() == Env.Uid());
				if (bMine && MayArrange(Env, Kind->Versions, Thing.Id()))
				{
					Group.Things.push_back({.Thing = Thing, .Version = Mine == Known.Mine.end() ? FRecordset() : Mine->second, .Number = 0, .State = "draft"});
				}
				Out.Others += !bMine && (Kind->bByPeople || Known.Begun.contains(Thing.Id())) ? 1 : 0;
			}
			Out.Groups.push_back(std::move(Group));
		}
		return Out;
	}

	// review: whether the mark tells every state that matters: it goes by the numbers and the states of what is published alone, so that
	// somebody who keeps a draft meanwhile, or changes the rights of a role, stops nobody
	std::string MarkOf(const FAllMade& All)
	{
		return Sha256Hex(All.Said);
	}

	std::vector<const FMadeThing*> ThingsToTake(const FMadeGroup& Group)
	{
		std::vector<const FMadeThing*> Out;
		for (const FMadeThing& Made : Group.Things)
		{
			if (IsToBeTaken(Made))
			{
				Out.push_back(&Made);
			}
		}
		return Out;
	}

	size_t CountToTake(const FAllMade& All)
	{
		size_t Out = 0;
		for (const FMadeGroup& Group : All.Groups)
		{
			Out += ThingsToTake(Group).size();
		}
		return Out;
	}

	// ---- where the editor opens a thing ----

	class FWaysToOpen
	{
	public:
		explicit FWaysToOpen(const FEnv& Env)
			: System(Env.Sudo()), Windows(Studio::OpenableWindows(Env))
		{
		}
		FWaysToOpen(const FWaysToOpen&) = delete;
		FWaysToOpen& operator=(const FWaysToOpen&) = delete;
		FWaysToOpen(FWaysToOpen&&) = delete;
		FWaysToOpen& operator=(FWaysToOpen&&) = delete;
		~FWaysToOpen() = default;

		// Empty for a screen that no window in the menus leads the caller to.
		std::string WayTo(const FMadeKind& Kind, const FRecordset& Thing)
		{
			const std::string Arranged = Kind.Versions == ScreenVersions ? WayToScreen(Thing) : std::to_string(Thing.Id());
			const std::string Found = Kind.Versions == ActionVersions ? WayToRecords(Studio::TextIn(Thing, "model")) : Arranged;
			return Found.empty() ? Found : std::string(Kind.Side) + "/" + Found;
		}

	private:
		const FEnv System;
		const std::vector<Studio::FOpenable> Windows;
		std::map<std::pair<std::string, std::string>, st_id> Usual{}; // by model and kind

		// The screen of this kind people are shown of a model where nothing else is said, as the engine finds it.
		st_id UsualScreen(const std::string& Model, const std::string& Type)
		{
			const auto [Known, bNew] = Usual.try_emplace({Model, Type}, 0);
			if (bNew)
			{
				const FRecordset Views = Base::Search(System["ir.ui.view"], FDomain{{.Field = "active", .OperatorCode = ST_EQ, .Value = true}, {.Field = "model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "type", .OperatorCode = ST_EQ, .Value = Type}}.OrderBy("priority, id"));
				for (const FRecordset&& View : Views)
				{
					Known->second = Known->second == 0 && !Cast<FIrUiView>(View).IsExtension() ? View.Id() : Known->second;
				}
			}
			return Known->second;
		}

		// The screen of this kind a window shows; 0 where it has none.
		st_id ShownBy(const FRecordset& Window, const std::string& Type)
		{
			const bool bSearch = Type == "search";
			if (!bSearch && !HasPart("," + Studio::TextIn(Window, "view_mode") + ",", "," + Type + ","))
			{
				return 0;
			}
			const FRecordset Named = Window.Related(bSearch ? "search_view_id" : "view_id");
			return !Named.IsEmpty() && Studio::TextIn(Named, "type") == Type ? Named.Id() : UsualScreen(Studio::TextIn(Window, "res_model"), Type);
		}

		// The list of some records, where the entries in their menu "Actions" are arranged.
		std::string WayToRecords(const std::string& Model)
		{
			for (const Studio::FOpenable& One : Windows)
			{
				if (Studio::TextIn(One.Window, "res_model") == Model && ShownBy(One.Window, "list") != 0)
				{
					return std::to_string(One.Window.Id()) + ".list";
				}
			}
			return {};
		}

		// "47" for a form, "47.list", and "47.paper.12" for a document (screens/side.js of the editor).
		std::string WayToScreen(const FRecordset& View)
		{
			const std::string Model = Studio::TextIn(View, "model"), Type = Studio::TextIn(View, "type");
			for (const Studio::FOpenable& One : Windows)
			{
				if (Studio::TextIn(One.Window, "res_model") != Model)
				{
					continue;
				}
				const std::string Window = std::to_string(One.Window.Id());
				if (Studio::IsPaper(View))
				{
					return Window + ".paper." + std::to_string(View.Id());
				}
				if (ShownBy(One.Window, Type) == View.Id())
				{
					return Type == "form" ? Window : Window + "." + Type;
				}
			}
			return {};
		}
	};

	// ---- telling of it ----

	// One line of a list. `Ways`: for where the editor opens it.
	Studio::FDocument LineOf(const FMadeKind& Kind, const FMadeThing& Made, FWaysToOpen& Ways)
	{
		const bool bScreen = Kind.Versions == ScreenVersions, bPublished = Made.Number > 0;
		const std::string Name = Kind.SayName(Made);
		const std::string Author = bPublished ? Studio::AuthorOf(Made.Version) : std::string();
		const std::string On = bPublished ? Made.Version.Get("published_on").AsDatetime().ToString() : std::string();
		const std::string Type = bScreen ? Studio::TextIn(Made.Thing, "type") : std::string();
		const std::string Opens = Ways.WayTo(Kind, Made.Thing);
		return {{bScreen ? "view" : "id", Made.Thing.Id()}, {"name", Name}, {"type", Type}, {"author", Author}, {"on", On}, {"versions", Made.Number}, {"state", Made.State}, {"opens", Opens}};
	}

	// The lines of a group, as many as are sent; null where there are none.
	Studio::FDocument LinesOf(const FMadeKind& Kind, const std::vector<const FMadeThing*>& Things, FWaysToOpen& Ways)
	{
		Studio::FDocument Lines = Studio::FDocument::array();
		for (size_t At = 0; At < std::min(Things.size(), MostLines); ++At)
		{
			Lines.push_back(LineOf(Kind, *Things.at(At), Ways));
		}
		return Lines.empty() ? Studio::FDocument() : Studio::FDocument{{"kind", Kind.Key}, {"things", Lines}, {"more", Things.size() - Lines.size()}};
	}

	// ---- what to look at before everything is taken back ----

	Studio::FDocument ToLookAt(const char* Why, const std::string& Name, const std::string& Words, bool bStops)
	{
		return {{"why", Why}, {"name", Name}, {"on", Words}, {"stops", bStops}};
	}

	// The views of Studio's making that would be taken out of use: the layers on what is arranged, and the documents.
	FRecordset ViewsToTake(const FEnv& System, const FAllMade& All)
	{
		FRecordset Views = System["ir.ui.view"], Documents = System["ir.ui.view"];
		for (const FMadeGroup& Group : All.Groups)
		{
			for (const FMadeThing* Made : Group.Kind->Versions == ScreenVersions ? ThingsToTake(Group) : std::vector<const FMadeThing*>())
			{
				Views = Views | Made->Thing;
				Documents = Group.Kind->bByPeople ? Documents | Made->Thing : Documents;
			}
		}
		return Studio::LayersOn(Views) | Documents;
	}

	// What of a screen was kept to roles or hidden by these changes, in words: more people see it once they are gone.
	std::string SeenByMore(const Studio::FDocument& Changes)
	{
		Studio::FDocument Hiding = Studio::FDocument::array();
		for (const Studio::FDocument& Change : Changes)
		{
			const std::string Does = Studio::TextOf(Change, "do");
			if (Does == "roles" || Does == "remove" || (Does == "set" && Studio::TextOf(Change, "attribute") == "invisible" && Studio::TextOf(Change, "value") == "1"))
			{
				Hiding.push_back(Change);
			}
		}
		return Studio::Listed(Studio::PartsInWords(Changes, Hiding));
	}

	// The menus somebody put into an app made here by hand, by name, as far as the caller is sent them; empty where there are none.
	// access: only what SentAmong gives is named
	std::vector<std::string> MenusOfOthers(const FEnv& Env, const FRecordset& Root)
	{
		const FRecordset Below = Studio::MenusBelow(Root);
		const FRecordset Others = Below - Root - Studio::EntriesAt(Below).Related("menu_id") - Studio::DashboardsAt(Below).Related("menu_id");
		std::vector<std::string> Names;
		for (const FRecordset&& Menu : Studio::SentAmong(Env, Root) & Others)
		{
			Names.push_back(Studio::TextIn(Menu, "name"));
		}
		return Names;
	}

	Studio::FDocument BeforeTaking(const FEnv& Env, const FAllMade& All)
	{
		Studio::FDocument Out = Studio::FDocument::array();
		if (All.bForbidden)
		{
			Out.push_back(ToLookAt("forbidden", "", "", true));
		}
		if (CountToTake(All) > MostAtOnce)
		{
			Out.push_back(ToLookAt("many", "", "", true));
		}
		if (const std::string Built = Studio::BuiltOn(ViewsToTake(Env.Sudo(), All)); !Built.empty())
		{
			Out.push_back(ToLookAt("built_on", Built, "", true));
		}
		for (const FMadeGroup& Group : All.Groups)
		{
			const bool bScreens = Group.Kind->Key == "screens", bApps = Group.Kind->Key == "apps";
			for (const FMadeThing* Made : bScreens || bApps ? ThingsToTake(Group) : std::vector<const FMadeThing*>())
			{
				const std::string Words = bScreens ? SeenByMore(Studio::Standing(Made->Version).at("content")) : Studio::Listed(MenusOfOthers(Env, Made->Thing.Related("root_id")));
				if (!Words.empty())
				{
					Out.push_back(ToLookAt(bScreens ? "seen" : "menu", Group.Kind->SayName(*Made), Words, false));
				}
			}
		}
		return Out;
	}

	// ---- taking all back ----

	// Waits until nobody else arranges anything that was made here. Before any of it is read (KeepToOneself), so that the things are
	// only searched for: what is made after that is not in the list the caller was shown, and stops them by its mark.
	// review: the order of the turns: screens, which have one together, then apps, dashboards, automations and the actions of each model,
	// each by its number. Nobody who keeps one of them waits for one before it: publishing an app, a dashboard or actions takes the turn
	// of no screen
	void KeepEveryTurn(const FEnv& Env, const std::vector<const FMadeKind*>& Kinds)
	{
		std::set<std::string_view> Kept;
		for (const FMadeKind* Kind : Kinds)
		{
			if (!Kept.insert(Kind->Versions).second)
			{
				continue;
			}
			FStudioVersion Versions = Cast<FStudioVersion>(Env[Kind->Versions]);
			if (Versions.TurnName(1) == Versions.TurnName(2))
			{
				Versions.KeepToOneself(1); // all such things take one turn
				continue;
			}
			std::set<st_id> Numbers;
			for (const FMadeKind* Other : Kinds)
			{
				const std::vector<st_id> Found = Other->Versions == Kind->Versions ? Other->AllOf(Env.Sudo()).Ids() : std::vector<st_id>();
				Numbers.insert(Found.begin(), Found.end());
			}
			for (const st_id Number : Numbers)
			{
				Versions.KeepToOneself(Number);
			}
		}
	}

	// Refuses what made_here says stops it, and a list that is an older one.
	void RequireTakable(const FEnv& Env, const FAllMade& All, std::string_view Mark)
	{
		if (MarkOf(All) != Mark)
		{
			throw FError(LOCTEXT("ChangedSinceListed", "Something was changed since this list was made. Look at it once more."));
		}
		if (All.bForbidden)
		{
			throw FError(LOCTEXT("NotAllYours", "Some of what was made here is not yours to change, so not everything can be taken back."));
		}
		if (CountToTake(All) > MostAtOnce)
		{
			throw FError(LOCTEXT("TooMuchAtOnce", "There is too much here to take back at once. Put the largest things back one by one."));
		}
		Studio::RequireNoneBuiltOn(ViewsToTake(Env.Sudo(), All));
	}

	// One thing to be taken back, and how many it is made out of.
	struct FOneToTake
	{
		const FMadeKind* Kind = nullptr;
		FMadeThing* Made = nullptr;
		int Steps = 0;
	};

	// All of them, in the order they go: kind by kind, and of the screens those that are made out of another one before that one.
	std::vector<FOneToTake> InTheirOrder(FAllMade& All)
	{
		std::vector<FOneToTake> Out;
		for (FMadeGroup& Group : All.Groups)
		{
			for (FMadeThing& Made : Group.Things)
			{
				if (IsToBeTaken(Made))
				{
					Out.push_back({.Kind = Group.Kind, .Made = &Made, .Steps = Group.Kind->Versions == ScreenVersions ? Studio::StepsBelow(Made.Thing) : 0});
				}
			}
		}
		std::ranges::stable_sort(Out, [](const FOneToTake& One, const FOneToTake& Other) noexcept
		{ return One.Kind->WorkTurn != Other.Kind->WorkTurn ? One.Kind->WorkTurn < Other.Kind->WorkTurn : One.Steps > Other.Steps; });
		return Out;
	}

	// Takes one back; a refusal says what is in the way.
	void TakeOne(const FEnv& Env, const FOneToTake& One)
	{
		const std::string Name = One.Kind->SayName(*One.Made);
		try
		{
			const int64_t Number = One.Kind->TakeBack(Env, One.Kind->Versions, One.Made->Thing);
			One.Made->Number = std::max(Number, One.Made->Number);
		}
		catch (const FFault&)
		{
			throw; // a mistake of the program's own
		}
		catch (const FError& Problem)
		{
			throw FError(FLocText::Format(LOCTEXT("InTheWay", "Nothing was taken back. \"{0}\" is in the way: {1}"), Name, std::string(Problem.what())));
		}
	}
} // namespace

std::string FStudioMade::MadeHere_Implementation()
{
	Studio::RequireSettings(Env());
	const FAllMade All = ReadAllMade(Env(), KindsShown(Env()));
	FWaysToOpen Ways(Env());
	Studio::FDocument Kinds = Studio::FDocument::array();
	for (const FMadeGroup& Group : All.Groups)
	{
		std::vector<const FMadeThing*> Things;
		for (const FMadeThing& Made : Group.Things)
		{
			Things.push_back(&Made);
		}
		if (const Studio::FDocument Lines = LinesOf(*Group.Kind, Things, Ways); !Lines.is_null())
		{
			Kinds.push_back(Lines);
		}
	}
	const Studio::FDocument Before = BeforeTaking(Env(), All);
	return Studio::FDocument{{"mark", MarkOf(All)}, {"kinds", Kinds}, {"others", All.Others}, {"before", Before}}.dump();
}

std::string FStudioMade::TakeAllBack_Implementation(std::string_view Mark)
{
	Studio::RequireSettings(Env());
	const std::vector<const FMadeKind*> Shown = KindsShown(Env());
	KeepEveryTurn(Env(), Shown);
	FAllMade All = ReadAllMade(Env(), Shown);
	RequireTakable(Env(), All, Mark);
	FWaysToOpen Ways(Env());
	std::map<const FMadeKind*, std::vector<const FMadeThing*>> Taken;
	size_t Count = 0;
	Env().Atomic([&]
	{
		for (const FOneToTake& One : InTheirOrder(All))
		{
			TakeOne(Env(), One);
			Taken[One.Kind].push_back(One.Made);
			++Count;
		}
	});
	Studio::FDocument Kinds = Studio::FDocument::array();
	for (const FMadeKind* Kind : Shown)
	{
		if (const Studio::FDocument Lines = LinesOf(*Kind, Taken[Kind], Ways); !Lines.is_null())
		{
			Kinds.push_back(Lines);
		}
	}
	return Studio::FDocument{{"kinds", Kinds}, {"count", Count}}.dump();
}

#undef LOCTEXT_NAMESPACE
