// Entries of menus made in Studio (Entries.h): reading them, asking whether what they open is there, and finding what is gone. The
// rows of the menu are written in MenuRows.cpp.
#include "Changes.h"
#include "Checks.h"
#include "Conditions.h"
#include "Entries.h"
#include "FieldKinds.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <initializer_list>
#include <map>
#include <tuple>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr uint32_t MostVersions = 100; // looked through for an entry, as many as the history tells of
	constexpr size_t LongestPicture = 40;  // characters of the name of a drawing

	std::vector<std::string> RolesIn(const Studio::FDocument& Document)
	{
		const Studio::FDocument None = Studio::FDocument::array();
		const Studio::FDocument& Listed = Studio::ListOf(Document, "roles", None);
		if (Listed.size() > Studio::MostRoles) // each is a question to the database
		{
			throw FError(FLocText::Format(LOCTEXT("RolesMost", "Choose at most {0} roles."), Studio::MostRoles));
		}
		std::vector<std::string> Out;
		for (const Studio::FDocument& One : Listed)
		{
			if (!One.is_string() || !Studio::IsPlainName(One.get<std::string>()))
			{
				Studio::RefuseChange();
			}
			Out.push_back(One.get<std::string>());
		}
		return Out;
	}

	bool IsLasting(const std::string& Name)
	{
		return Name.starts_with("studio_") && Studio::IsPlainName(Name) && Name.size() <= Studio::LongestLabel;
	}

	std::optional<Studio::FMenuPlace> PlaceIn(const Studio::FDocument& Entry, const char* Key)
	{
		const Studio::FDocument* const Place = Studio::MemberOf(Entry, Key);
		if (!Place)
		{
			return std::nullopt;
		}
		Studio::RequireOnly(*Place, {"entry", "menu"});
		const Studio::FDocument* const Menu = Studio::MemberOf(*Place, "menu");
		Studio::FMenuPlace Out{Studio::TextOf(*Place, "entry"), Menu ? *Menu : Studio::FDocument()};
		if (Menu ? !Out.Entry.empty() || !Studio::IsReference(*Menu) : Out.Entry.empty())
		{
			Studio::RefuseChange();
		}
		return Out;
	}

	void ReadOpens(const Studio::FDocument& Written, Studio::FEntry& Out)
	{
		Out.Opens = Written;
		Out.Kind = Studio::TextOf(Written, "kind");
		const bool bRecords = Out.Kind == "records";
		if (Out.Kind == "group")
		{
			Studio::RequireOnly(Written, {"kind"});
			return;
		}
		if (!bRecords && Out.Kind != "screen")
		{
			Studio::RefuseChange();
		}
		Studio::RequireOnly(Written, {"kind", "action", bRecords ? "conditions" : "kind"});
		const Studio::FDocument* const Action = Studio::MemberOf(Written, "action");
		if (!Action || !Studio::IsReference(*Action))
		{
			Studio::RefuseChange();
		}
		Out.Action = *Action;
		if (bRecords)
		{
			const Studio::FDocument None = Studio::FDocument::array();
			Out.Conditions = Studio::ListOf(Written, "conditions", None);
			Studio::ConditionsText(Out.Conditions); // refuses what is no whole condition, and none
		}
	}

	// Reads one entry; `Before`: those that stand before it in the list.
	Studio::FEntry EntryIn(const Studio::FDocument& Written, const std::vector<Studio::FEntry>& Before)
	{
		Studio::RequireOnly(Written, {"name", "label", "under", "after", "opens", "roles"});
		Studio::FEntry Out;
		Out.Name = Studio::TextOf(Written, "name");
		Out.Label = Studio::TextOf(Written, "label");
		Out.Under = PlaceIn(Written, "under");
		Out.After = PlaceIn(Written, "after");
		Out.Roles = RolesIn(Written);
		const Studio::FDocument* const Opens = Studio::MemberOf(Written, "opens");
		ReadOpens(Opens ? *Opens : Studio::FDocument::object(), Out);
		const auto Called = [&](const std::string& Name)
		{ return std::ranges::find(Before, Name, &Studio::FEntry::Name); };
		if (!IsLasting(Out.Name) || Called(Out.Name) != Before.end() || (Out.After && !Out.After->Entry.empty() && Called(Out.After->Entry) == Before.end()))
		{
			Studio::RefuseChange();
		}
		if (Out.Under && !Out.Under->Entry.empty())
		{
			const auto Above = Called(Out.Under->Entry);
			if (Above == Before.end() || Above->Kind != "group" || Above->Under || Out.Kind == "group")
			{
				Studio::RefuseChange();
			}
		}
		if (!Studio::IsOneLine(Out.Label, Studio::LongestEntry))
		{
			throw FError(FLocText::Format(LOCTEXT("EntryLong", "An entry is called something of at most {0} characters, on one line."), Studio::LongestEntry));
		}
		return Out;
	}

	Studio::FAppAbout AboutIn(const Studio::FDocument& Written)
	{
		Studio::RequireOnly(Written, {"name", "picture", "roles"});
		Studio::FAppAbout Out{Studio::TextOf(Written, "name"), Studio::TextOf(Written, "picture"), RolesIn(Written)};
		if (!Out.Picture.empty() && (!Out.Picture.starts_with("app-") || !Studio::IsPlainName(Out.Picture) || Out.Picture.size() > LongestPicture))
		{
			Studio::RefuseChange();
		}
		if (!Studio::IsOneLine(Out.Name, Studio::LongestEntry))
		{
			throw FError(FLocText::Format(LOCTEXT("AppLong", "An app has a name of at most {0} characters, on one line."), Studio::LongestEntry));
		}
		return Out;
	}

	// Whether a version of the app that was published is so.
	template <class FTest>
	bool WasEverSo(const FRecordset& App, FTest&& IsSo)
	{
		// untested (without the order and the limit): they only bound what is read
		const FRecordset Versions = Base::Search(App.Env()["studio.app.version"], FDomain{{.Field = "app_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(App.Id())}, {.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}}.OrderBy("number desc").Limit(MostVersions));
		return std::ranges::any_of(Versions.Ids(), [&](st_id Version)
		{ return IsSo(Studio::ContentIn(Studio::Parsed(Versions.Browse({Version}).Get("content").AsStr()), App.Get("is_own").AsBool())); });
	}

	// Whether an entry was published opening the same for the same roles.
	bool WasPublished(const FRecordset& App, const Studio::FEntry& Entry)
	{
		return WasEverSo(App, [&](const Studio::FAppContent& Had)
		{ return std::ranges::any_of(Had.Entries, [&](const Studio::FEntry& One)
		  { return std::tie(One.Name, One.Opens, One.Roles) == std::tie(Entry.Name, Entry.Opens, Entry.Roles); }); });
	}

	void RequireEntry(const FEnv& Env, const Studio::FEntry& Entry)
	{
		Studio::RequireRoles(Env, Entry.Roles);
		if (!Studio::IsThere(Env, Entry))
		{
			throw FError(FLocText::Format(LOCTEXT("EntryOpensNothing", "What '{0}' is to open is not there."), Entry.Label));
		}
	}

	// Whether an arrangement with this entry is taken (RequireThere).
	bool MayStay(const FEnv& Env, const FRecordset& App, const Studio::FEntry& Entry)
	{
		try
		{
			RequireEntry(Env, Entry);
			return true;
		}
		catch (const FError&)
		{
			return WasPublished(App, Entry);
		}
	}
} // namespace

Studio::FAppContent Studio::ContentIn(const FDocument& Content, bool bOwn)
{
	Studio::RequireOnly(Content, {bOwn ? "about" : "entries", "entries"});
	const FDocument None = FDocument::array();
	const FDocument& Listed = ListOf(Content, "entries", None);
	if (Listed.size() > MostEntries)
	{
		throw FError(FLocText::Format(LOCTEXT("EntriesMost", "At most {0} entries can be added to an app."), MostEntries));
	}
	FAppContent Out;
	if (bOwn)
	{
		const FDocument* const About = MemberOf(Content, "about");
		Out.About = AboutIn(About ? *About : FDocument());
	}
	for (const FDocument& One : Listed)
	{
		Out.Entries.push_back(EntryIn(One, Out.Entries));
	}
	return Out;
}

bool Studio::IsThere(const FEnv& Env, const FEntry& Entry)
{
	if (Entry.Kind == "group")
	{
		return true;
	}
	const FRecordset Window = WindowCalled(Env.Sudo(), Entry.Action);
	if (!IsWindowFor(Env, Window) || !IsOfNoRecord(Window))
	{
		return false;
	}
	if (Entry.Kind == "records")
	{
		const std::string Model = TextIn(Window, "res_model");
		RequireSearchable(Env[Model], FieldsIn(Entry.Conditions));
		return !DomainOf(Window, Entry).empty();
	}
	return true;
}

std::string Studio::DomainOf(const FRecordset& Window, const FEntry& Entry)
{
	const std::string Written = ConditionsText(Entry.Conditions);
	return WithMore(TextIn(Window, "domain"), "[]", Written.substr(1, Written.size() - 2)); // beside those the app has for it
}

void Studio::RequireThere(const FEnv& Env, const FRecordset& App, const FAppContent& Content)
{
	try
	{
		RequireRoles(Env, Content.About.Roles);
	}
	catch (const FError&)
	{
		if (!WasEverSo(App, [&](const FAppContent& Had)
		{ return Had.About.Roles == Content.About.Roles; }))
		{
			throw;
		}
	}
	for (const FEntry& Entry : Content.Entries)
	{
		try
		{
			RequireEntry(Env, Entry);
		}
		catch (const FError&)
		{
			if (!WasPublished(App, Entry))
			{
				throw;
			}
		}
	}
}

Studio::FDocument Studio::WithoutGone(const FEnv& Env, const FRecordset& App, const FDocument& Content)
{
	const FAppContent Read = ContentIn(Content, App.Get("is_own").AsBool());
	FDocument Kept = FDocument::array();
	std::map<std::string, FDocument> StoodAfter; // of each entry that is left out: what stood after it stands there
	for (size_t At = 0; At < Read.Entries.size(); ++At)
	{
		const FEntry& Entry = Read.Entries[At];
		FDocument One = Content["entries"][At];
		if (const auto Gone = Entry.After ? StoodAfter.find(Entry.After->Entry) : StoodAfter.end(); Gone != StoodAfter.end())
		{
			One.erase("after");
			One.update(Gone->second);
		}
		// What stood in a group that is left out may have been for its role alone, so it goes too. What people had before it was
		// put in there takes the place of the group.
		const auto Group = Entry.Under ? StoodAfter.find(Entry.Under->Entry) : StoodAfter.end();
		const bool bGroupGone = Group != StoodAfter.end();
		if (bGroupGone)
		{
			One.erase("under");
			if (!One.contains("after"))
			{
				One.update(Group->second);
			}
		}
		if (bGroupGone ? !WasPublished(App, Entry) : !MayStay(Env, App, Entry))
		{
			StoodAfter[Entry.Name] = One.contains("after") ? FDocument{{"after", One["after"]}} : FDocument::object();
			continue;
		}
		if (bGroupGone)
		{
			Group->second = FDocument{{"after", FDocument{{"entry", Entry.Name}}}};
		}
		Kept.push_back(std::move(One));
	}
	FDocument Out = Content;
	Out["entries"] = std::move(Kept);
	return Out;
}

void Studio::RequireEntryLabels(const FAppContent& Content, bool bOwn)
{
	if (bOwn && !HasLetter(Content.About.Name, IsSeen))
	{
		throw FError(LOCTEXT("AppNameless", "Give the app a name."));
	}
	for (const FEntry& Entry : Content.Entries)
	{
		if (!HasLetter(Entry.Label, IsSeen))
		{
			throw FError(LOCTEXT("EntryNameless", "Every entry of the menu needs a name."));
		}
	}
}

#undef LOCTEXT_NAMESPACE
