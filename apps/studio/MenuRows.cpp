// Writing what an app is made of in Studio into the ERP's menus (Entries.h, WriteMenu), and taking it out again.
#include "Checks.h"
#include "Dashboard.h"
#include "Entries.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <span>

using namespace Strata;

namespace
{
	// The nearest menu above one that is none of `Going`; none where the way up leads round in a circle.
	FRecordset FirstAboveOutside(const FRecordset& Menu, const FRecordset& Going)
	{
		FRecordset Nearest = Menu.Browse({}), Passed = Menu;
		bool bRound = false;
		for (FRecordset Above = Menu.Related("parent_id"); !bRound && !Above.IsEmpty(); Above = Above.Related("parent_id"))
		{
			bRound = !(Above & Passed).IsEmpty();
			Nearest = Nearest.IsEmpty() && (Above & Going).IsEmpty() ? Above : Nearest;
			Nearest = bRound ? Menu.Browse({}) : Nearest;
			Passed = Passed | Above;
		}
		return Nearest;
	}

	// `Above`: one menu, or none.
	void PutUnder(const FRecordset& Menus, const FRecordset& Above)
	{
		Base::Write(Menus, Menus.Env().Vals({{"parent_id", Above.IsEmpty() ? FValue() : FValue::Ref(Above.Id())}}));
	}

	// Deletes rows of studio.entry and their menus, but for those of `Staying`.
	void DropRows(const FRecordset& Entries, const FRecordset& Staying)
	{
		const FRecordset Menus = Entries.Related("menu_id") - Staying;
		Base::Unlink(Entries); // first: a menu of Studio's that goes takes nothing more along then (FStudioMenu)
		Studio::DropMenus(Menus);
	}

	// Puts the entries of one app into its menu. A number in the menu decides the order, and where two are the same, which row was
	// made first. An entry of Studio's therefore takes the number of the shipped one it stands behind, and Studio's rows are dealt
	// out to its entries in the order they stand in: which row an entry has means nothing, no address names it.
	class FMenuWriter
	{
	public:
		FMenuWriter(const FRecordset& InApp, const FRecordset& InRoot, const Studio::FAppContent& InContent)
			: System(InApp.Env()), App(InApp), Root(InRoot), Content(InContent), Rows(Base::Search(System["studio.entry"], FDomain{{.Field = "app_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(App.Id())}}))
		{
			ReadShipped();
			for (const Studio::FEntry& Entry : Content.Entries)
			{
				if (CanStand(Entry))
				{
					Place(Entry);
				}
			}
		}
		FMenuWriter(const FMenuWriter&) = delete;
		FMenuWriter& operator=(const FMenuWriter&) = delete;
		FMenuWriter(FMenuWriter&&) = delete;
		FMenuWriter& operator=(FMenuWriter&&) = delete;
		~FMenuWriter() = default;

		void Write()
		{
			const FRecordset Copies = Studio::CopiesOf(Rows);
			for (const FRecordset&& Row : Rows)
			{
				const std::string Name = Studio::TextIn(Row, "name");
				CopyOf[Name] = Row.Get("action_id").AsInt();
			}
			// A row older than a shipped menu could not stand behind that one.
			const FRecordset Usable = Rows.Filtered([&](const FRecordset& Row)
			{ return Row.Related("menu_id").Id() > NewestShipped; });
			Free = Usable.Sorted([](const FRecordset& Row)
			{ return Row.Related("menu_id").Id(); });
			FRecordset Unused = Rows - Usable;
			const std::map<st_id, std::string> ByHand = PutByHand();
			WriteBelow(KeyOf(Root.Id()), Root.Id());
			for (const auto& [Menu, Name] : ByHand)
			{
				const auto Above = MenuOf.find(Name);
				Base::Write(System["ir.ui.menu"].Browse({Menu}), System.Vals({{"parent_id", FValue::Ref(Above == MenuOf.end() ? Root.Id() : Above->second)}}));
			}
			for (; Taken < Free.Num(); ++Taken)
			{
				Unused = Unused | Free[Taken];
			}
			DropRows(Unused, Root);
			Base::Unlink((Copies - Copies.Browse(std::vector<st_id>(Used.begin(), Used.end()))).Exists());
		}

	private:
		// One line of the menu as it is to be: a shipped one, or one of Studio's.
		struct FLine
		{
			st_id Shipped = 0;
			int64_t Sequence = 0;
			const Studio::FEntry* Entry = nullptr;
			bool bGoesByOthers = false; // a dashboard that says what it stands after: its number is worked out from those of the others
		};

		const FEnv System;
		const FRecordset App, Root;
		const Studio::FAppContent& Content;
		const FRecordset Rows;
		std::map<std::string, std::vector<FLine>> Below{}; // by KeyOf of a shipped menu, or the name of an entry
		std::set<st_id> Holding{};                         // shipped ones that can hold entries
		std::set<std::string> Standing{};                  // entries of Studio's that have their place
		st_id NewestShipped = 0;
		FRecordset Free{}; // rows of studio.entry to deal out, in the order of their menus
		uint32_t Taken = 0;
		std::map<std::string, st_id> MenuOf{};   // the menu each entry has now
		std::map<std::string, int64_t> CopyOf{}; // the window made for each entry before
		std::set<st_id> Used{};                  // those that are still wanted

		// The menus somebody put under an entry of Studio's by hand, with the name of that entry: they stay with it whichever row it
		// gets, and stand in the app itself once it is gone.
		std::map<st_id, std::string> PutByHand() const
		{
			std::map<st_id, std::string> Out;
			const FRecordset Ours = Rows.Related("menu_id");
			for (const FRecordset&& Row : Rows)
			{
				for (const st_id Menu : (Base::Search(Ours, FDomain{{.Field = "parent_id", .OperatorCode = ST_EQ, .Value = Row.Get("menu_id")}}.WithArchived()) - Ours).Ids())
				{
					Out[Menu] = Studio::TextIn(Row, "name");
				}
			}
			return Out;
		}

		static std::string KeyOf(st_id Menu)
		{
			return std::to_string(Menu);
		}

		void ReadShipped()
		{
			const FRecordset Shipped = Studio::MenusBelow(Root) - Root - Rows.Related("menu_id");
			const FRecordset GoingByOthers = Studio::OrderedDashboardsAt(Shipped).Related("menu_id");
			for (const FRecordset&& Menu : Base::Search(System["ir.ui.menu"], FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Shipped)}}.OrderBy("sequence, id")))
			{
				const st_id Above = Menu.Related("parent_id").Id();
				Below[KeyOf(Above)].push_back({Menu.Id(), Menu.Get("sequence").AsInt(), nullptr, GoingByOthers.Contains(Menu.Id())});
				if (Above == Root.Id() && Studio::TextIn(Menu, "action").empty())
				{
					Holding.insert(Menu.Id());
				}
			}
			for (const st_id Menu : Shipped.Ids())
			{
				NewestShipped = std::max(NewestShipped, Menu);
			}
		}

		// Whether an entry can be in the menu now. One that is kept to roles which are all gone would be there for everybody.
		bool CanStand(const Studio::FEntry& Entry) const
		{
			if (!Entry.Roles.empty() && Studio::RolesThere(System, Entry.Roles).empty())
			{
				return false;
			}
			try
			{
				return Studio::IsThere(System, Entry);
			}
			catch (const FError&)
			{ // a field its rules ask for went with its app
				return false;
			}
		}

		st_id ShippedCalled(const Studio::FMenuPlace& Place) const
		{
			const FRecordset Found = Place.Entry.empty() ? Studio::RecordCalled(System, "ir.ui.menu", Place.Menu) : Root.Browse({});
			return Found.IsEmpty() ? 0 : Found.Id();
		}

		// Puts an entry where it says, or at the end of the app where what it stood under is gone. What stood under an entry that is
		// kept to a role that is gone stays away with it.
		void Place(const Studio::FEntry& Entry)
		{
			std::string Above = KeyOf(Root.Id());
			bool bLost = false;
			if (Entry.Under && !Entry.Under->Entry.empty())
			{
				if (!Standing.contains(Entry.Under->Entry))
				{
					return;
				}
				Above = Entry.Under->Entry;
			}
			else if (Entry.Under)
			{
				const st_id Shipped = ShippedCalled(*Entry.Under);
				bLost = !Holding.contains(Shipped);
				Above = bLost ? Above : KeyOf(Shipped);
			}
			std::vector<FLine>& Beside = Below[Above];
			auto At = Entry.After || bLost ? Beside.end() : Beside.begin();
			if (Entry.After && !bLost)
			{
				const st_id Shipped = ShippedCalled(*Entry.After);
				const auto Found = std::ranges::find_if(Beside, [&](const FLine& Line) noexcept
				{ return Line.Entry ? Line.Entry->Name == Entry.After->Entry : Line.Shipped == Shipped; });
				At = Found == Beside.end() ? Found : Found + 1;
			}
			Beside.insert(At, {0, 0, &Entry, false});
			Standing.insert(Entry.Name);
		}

		void WriteBelow(const std::string& Above, st_id Parent)
		{
			const std::vector<FLine>& Lines = Below[Above];
			// Entries do not begin before a dashboard that goes by the others, nor follow one that is at the beginning or at the end: it goes by
			// them as well, and both would go further with every publishing. One that stands after a menu is right behind it, by 0 or 1.
			const auto First = std::ranges::find_if(Lines, [](const FLine& Line) noexcept
			{ return !Line.Entry && !Line.bGoesByOthers; });
			int64_t Sequence = First == Lines.end() ? 0 : First->Sequence - 1;
			for (const FLine& Line : Lines)
			{
				const bool bFollowed = !Line.bGoesByOthers || Line.Sequence == Sequence || Line.Sequence == Sequence + 1;
				Sequence = Line.Entry || !bFollowed ? Sequence : Line.Sequence;
				const st_id Menu = Line.Entry ? WriteEntry(*Line.Entry, Parent, Sequence) : Line.Shipped;
				WriteBelow(Line.Entry ? Line.Entry->Name : KeyOf(Menu), Menu);
			}
		}

		// Writes one entry into the next row that is free, or a new one. Gives the number of its menu.
		st_id WriteEntry(const Studio::FEntry& Entry, st_id Parent, int64_t Sequence)
		{
			const int64_t Copy = Entry.Kind == "records" ? KeepCopy(Entry) : 0;
			const int64_t Opened = Entry.Kind == "screen" ? Studio::WindowCalled(System, Entry.Action).Id() : Copy;
			const FRecordset Row = Taken < Free.Num() ? Free[Taken++] : Free.Browse({});
			const FVals Wanted = System.Vals({{"name", Entry.Label},
			                                  {"parent_id", FValue::Ref(Parent)},
			                                  {"sequence", Sequence},
			                                  {"action", Opened ? FValue(std::string(Studio::WindowModel) + "," + std::to_string(Opened)) : FValue()},
			                                  {"active", true}});
			const st_id Menu = Studio::KeepWithRoles(Row.Related("menu_id"), Wanted, std::array<std::string_view, 5>{{"name", "parent_id", "sequence", "action", "active"}}, Studio::RolesThere(System, Entry.Roles));
			MenuOf[Entry.Name] = Menu;
			const FVals Kept = System.Vals({{"app_id", FValue::Ref(App.Id())}, {"name", Entry.Name}, {"menu_id", FValue::Ref(Menu)}, {"action_id", Copy}});
			if (Row.IsEmpty())
			{
				Base::Create(Row, Kept);
			}
			else
			{
				Studio::WriteWhatDiffers(Row, Kept, std::array<std::string_view, 2>{{"name", "action_id"}});
			}
			return Menu;
		}

		// Whether an entry is kept to roles, by itself or with what it stands in: a group, a shipped menu, the app.
		bool IsKeptToRoles(const Studio::FEntry& Entry) const
		{
			const FRecordset Shipped = Entry.Under && Entry.Under->Entry.empty() ? Studio::RecordCalled(System, "ir.ui.menu", Entry.Under->Menu) : Root;
			if (!(Root | Shipped).Related("group_ids").IsEmpty())
			{
				return true;
			}
			const auto Group = Entry.Under ? std::ranges::find(Content.Entries, Entry.Under->Entry, &Studio::FEntry::Name) : Content.Entries.end();
			return !Entry.Roles.empty() || !Content.About.Roles.empty() || (Group != Content.Entries.end() && !Group->Roles.empty());
		}

		// The window of an entry with rules of its own, written anew after the app's. It keeps its number as long as the entry is
		// there: people have its address. A window has no roles: it is told to all who may read its records and see what its condition
		// names, so the label of an entry that is kept to some is not its name.
		int64_t KeepCopy(const Studio::FEntry& Entry)
		{
			const FRecordset Window = Studio::WindowCalled(System, Entry.Action);
			const auto Had = CopyOf.find(Entry.Name);
			const std::string Name = IsKeptToRoles(Entry) ? Studio::TextIn(Window, "name") : Entry.Label;
			const int64_t Copy = Studio::KeepWindow(System, Had == CopyOf.end() ? 0 : Had->second, Studio::WindowLike(Window, Name, Studio::DomainOf(Window, Entry), Studio::TextIn(Window, "context")));
			Used.insert(Copy);
			return Copy;
		}
	};

	// The top menu of an app made here, as it is to be. Kept to roles that are all gone it is switched off: it would be there for
	// everybody. So is that of an app that was taken down.
	FRecordset WriteTop(const FRecordset& App, const Studio::FAppAbout& About)
	{
		const FEnv System = App.Env();
		const std::vector<st_id> Roles = Studio::RolesThere(System, About.Roles);
		const FVals Wanted = System.Vals({{"name", About.Name}, {"web_icon", About.Picture.empty() ? FValue() : FValue("studio,static/" + About.Picture + ".svg")}, {"active", !App.Get("taken_down").AsBool() && (About.Roles.empty() || !Roles.empty())}});
		const st_id Top = Studio::KeepWithRoles(App.Related("root_id"), Wanted, std::array<std::string_view, 3>{{"name", "web_icon", "active"}}, Roles);
		const FVals Kept = System.Vals({{"root_id", FValue::Ref(Top)}, {"name", About.Name}, {"picture", About.Picture.empty() ? FValue() : FValue(About.Picture)}});
		Studio::WriteWhatDiffers(App, Kept, std::array<std::string_view, 3>{{"root_id", "name", "picture"}});
		return App.Related("root_id");
	}
} // namespace

void Studio::WriteMenu(const FRecordset& App, const FAppContent& Content)
{
	const FRecordset Root = App.Get("is_own").AsBool() ? WriteTop(App, Content.About) : App.Related("root_id");
	FMenuWriter(App, Root, Content).Write();
}

FRecordset Studio::MenusBelow(const FRecordset& Menus)
{
	return WithAllBelow(Menus, "parent_id");
}

FRecordset Studio::EntriesAt(const FRecordset& Menus)
{
	return Base::Search(Menus.Env()["studio.entry"], FDomain{{.Field = "menu_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Menus)}});
}

void Studio::DropEntries(const FRecordset& Entries, const FRecordset& Staying)
{
	const FRecordset Copies = CopiesOf(Entries);
	DropRows(Entries, Staying);
	Base::Unlink(Copies);
}

void Studio::DropMenus(const FRecordset& Menus)
{
	if (Menus.IsEmpty()) // deleting menus comes back here for the entries among them (FStudioMenu), and has to end
	{
		return;
	}
	for (const FRecordset&& Other : Base::Search(Menus, FDomain{{.Field = "parent_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Menus)}}.WithArchived()) - Menus)
	{
		PutUnder(Other, FirstAboveOutside(Other, Menus));
	}
	const FRecordset Inner = Menus.Filtered([&](const FRecordset& Menu)
	{ return !(Menu.Related("parent_id") & Menus).IsEmpty(); });
	PutUnder(Inner, Menus.Browse({})); // the database keeps a menu that others stand under
	Base::Unlink(Menus);
}
