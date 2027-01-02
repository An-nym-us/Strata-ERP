// Keeping parts of a screen from people while roles and apps go (KeptRoles.h).
#include "Changes.h"
#include "Checks.h"
#include "Conditions.h"
#include "FieldKinds.h"
#include "KeptRoles.h"
#include "KeptThings.h"
#include "Layer.h"
#include "Screen.h"
#include "Windows.h"
#include "studio/Documents.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr const char* Elsewhere = ""; // stands for the parts of the apps something may be in without a change that says so

	bool KeepsToRoles(const Studio::FDocument& Change)
	{
		return Studio::TextOf(Change, "do") == "roles";
	}

	// The list of roles in a change, empty where it names none.
	Studio::FDocument ListedRoles(const Studio::FDocument& Change)
	{
		const Studio::FDocument None = Studio::FDocument::array();
		return Studio::ListOf(Change, "roles", None);
	}

	// Whether two changes are about parts of the same kind and name, in the same table where they are columns. Their numbers are not
	// asked: a part without a name gets another one as soon as something of its kind comes or goes before it.
	bool IsSamePart(const Studio::FDocument& One, const Studio::FDocument& Other)
	{
		const Studio::FDocument Mine = Studio::PlaceOf(One, "what");
		const Studio::FDocument Theirs = Studio::PlaceOf(Other, "what");
		return std::ranges::all_of(std::array<const char*, 3>{{"tag", "name", "lines"}}, [&](const char* Key)
		{ return Studio::TextOf(Mine, Key) == Studio::TextOf(Theirs, Key); });
	}

	// Follows a list of changes: what each puts where, and which roles that asks for by what it is put into.
	// review: an element is known by its place. Of several alike, their places after a move may name another one than before it.
	class FPlacing
	{
	public:
		explicit FPlacing(const Studio::FDocument& InChanges)
			: Changes(InChanges), Steps(InChanges.size())
		{
			for (size_t At = 0; At < Changes.size(); ++At)
			{
				Read(At);
			}
		}
		FPlacing(const FPlacing&) = delete;
		FPlacing& operator=(const FPlacing&) = delete;
		FPlacing(FPlacing&&) = delete;
		FPlacing& operator=(FPlacing&&) = delete;
		~FPlacing() = default;

		// All that is kept to roles, each as a change that says so: what is named, and what is put into that.
		[[nodiscard]] Studio::FDocument Keeping() const
		{
			Studio::FDocument Out = Studio::FDocument::array();
			for (size_t At = 0; At < Steps.size(); ++At)
			{
				if (KeepsToRoles(Changes[At]))
				{
					Out.push_back(Changes[At]);
				}
				AppendRoles(At, Out);
			}
			return Out;
		}

		// Keeps what this change puts somewhere to the roles of what it is put into. Something new is not there without it.
		void AppendRoles(size_t At, Studio::FDocument& Out) const
		{
			if (const Studio::FDocument* const What = Studio::MemberOf(Changes[At], "what"))
			{
				for (const Studio::FDocument& Roles : Steps.at(At).Roles)
				{
					Out.push_back({{"do", "roles"}, {"what", *What}, {"roles", Roles}});
				}
			}
		}

		[[nodiscard]] Studio::FDocument WithRoles(const std::vector<bool>& Fits) const
		{
			Studio::FDocument Out = Studio::FDocument::array();
			std::vector<bool> Astray(Steps.size()); // what the change puts somewhere is not where it was meant to be
			std::vector<bool> Replaced(Steps.size());
			for (size_t At = 0; At < Steps.size(); ++At)
			{
				const FStep& Step = Steps.at(At);
				Astray.at(At) = !Fits.at(At) || (Step.Neighbour && Astray.at(*Step.Neighbour)) || (Step.NewHolder && Replaced.at(*Step.NewHolder));
				Replaced.at(At) = Astray.at(At) && !Step.Roles.empty();
				if (Replaced.at(At))
				{
					AppendRoles(At, Out);
				}
				else if (Fits.at(At) || KeepsToRoles(Changes[At]))
				{
					Out.push_back(Changes[At]);
				}
			}
			return Out;
		}

	private:
		struct FStep
		{
			std::vector<Studio::FDocument> Roles{}; // lists of them: of all that holds what this change puts there
			std::optional<size_t> Neighbour{};      // the change that put there what this one puts something beside
			std::optional<size_t> NewHolder{};      // the change that added what this one puts something into
		};
		struct FStanding
		{
			std::string Holder{}; // Elsewhere where no change says what it stands in
			size_t Step = 0;      // the change that put it there
		};

		const Studio::FDocument& Changes;
		std::vector<FStep> Steps;
		std::map<std::string, FStanding> Standing{}; // by KeyOf, as are the next two
		std::map<std::string, size_t> Added{};
		std::map<std::string, std::vector<Studio::FDocument>> RolesOn{};

		static std::string KeyOf(const Studio::FDocument& Element, int64_t Nth)
		{
			return Studio::TextOf(Element, "tag") + "|" + Studio::TextOf(Element, "name") + "|" + std::to_string(Nth);
		}
		static std::string KeyAt(const Studio::FDocument& Change, const char* Key)
		{
			const Studio::FDocument Place = Studio::PlaceOf(Change, Key);
			return KeyOf(Place, Studio::NumberOf(Place, "nth", 1));
		}

		void Read(size_t At)
		{
			const Studio::FDocument& Change = Changes[At];
			const std::string Doing = Studio::TextOf(Change, "do");
			if ((Doing == "add" || Doing == "move") && !Studio::TextOf(Studio::PlaceOf(Change, "at"), "lines").empty())
			{
				return; // a column stays in its table, and what that is kept to holds for it: a field of the form has the same name, not its roles
			}
			if (Doing == "add")
			{
				const std::string Element = KeyOf(Studio::PlaceOf(Change, "new"), 1);
				Added[Element] = At;
				Put(At, Element);
			}
			else if (Doing == "move")
			{
				Put(At, KeyAt(Change, "what"));
			}
			else if (Doing == "roles")
			{
				const std::string Element = KeyAt(Change, "what");
				const std::vector<Studio::FDocument> Roles(1, ListedRoles(Change));
				RolesOn[Element].push_back(Roles.front());
				AskWithin(Element, Roles);
				if (IsOfApp(Element) || std::ranges::any_of(Standing, [&](const auto& One)
				{ return IsOfApp(One.first) && IsWithin(One.first, Element); }))
				{
					KeepElsewhere(Element, Roles);
				}
			}
		}

		// Whether this is a part of an app's that others can be in.
		[[nodiscard]] bool IsOfApp(const std::string& Element) const
		{
			return !Added.contains(Element) && Studio::CanHold(std::string_view(Element).substr(0, Element.find('|')));
		}

		// Asks for the roles of a part of the apps of all that may be in it, though no change says so.
		void KeepElsewhere(const std::string& Part, const std::vector<Studio::FDocument>& Lists)
		{
			AddNew(RolesOn[Elsewhere], Lists);
			AskWithin(Elsewhere, Lists, Part);
		}

		void Put(size_t At, const std::string& Element)
		{
			const std::string Where = Studio::TextOf(Changes[At], "where");
			const std::string Target = KeyAt(Changes[At], "at");
			FStanding Now{.Holder = Elsewhere, .Step = At};
			if (Where == "before" || Where == "after")
			{
				if (const auto Beside = Standing.find(Target); Beside != Standing.end())
				{
					Now.Holder = Beside->second.Holder;
					Steps.at(At).Neighbour = Beside->second.Step;
				}
			}
			else
			{
				Now.Holder = Target;
				if (const auto Made = Added.find(Target); Made != Added.end())
				{
					Steps.at(At).NewHolder = Made->second;
				}
			}
			Standing[Element] = Now;
			std::vector<Studio::FDocument> Around;
			for (const std::string& Holder : HoldersOf(Element))
			{
				if (const auto Kept = RolesOn.find(Holder); Kept != RolesOn.end())
				{
					Around.insert(Around.end(), Kept->second.begin(), Kept->second.end());
				}
			}
			AddNew(Steps.at(At).Roles, Around);
			AskWithin(Element, Around);
			if (IsOfApp(Element))
			{
				KeepElsewhere(Element, Around);
			}
		}

		// All that an element stands in, the innermost first, and Elsewhere at the end: what that stands in no change says.
		// Changes without a place may say a circle, which ends too.
		[[nodiscard]] std::vector<std::string> HoldersOf(const std::string& Element) const
		{
			std::vector<std::string> Out;
			std::string Last = Element;
			for (auto Now = Standing.find(Last); Now != Standing.end() && Out.size() < Standing.size(); Now = Standing.find(Last))
			{
				Last = Now->second.Holder;
				Out.push_back(Last);
			}
			if (Last != Elsewhere)
			{
				Out.emplace_back(Elsewhere);
			}
			return Out;
		}

		[[nodiscard]] bool IsWithin(const std::string& Element, const std::string& Holder) const
		{
			return std::ranges::count(HoldersOf(Element), Holder) > 0;
		}

		static void AddNew(std::vector<Studio::FDocument>& Known, const std::vector<Studio::FDocument>& Lists)
		{
			for (const Studio::FDocument& Roles : Lists)
			{
				if (std::ranges::find(Known, Roles) == Known.end())
				{
					Known.push_back(Roles);
				}
			}
		}

		// `But`: the element that is kept to these roles itself.
		void AskWithin(const std::string& Holder, const std::vector<Studio::FDocument>& Lists, const std::string& But = "")
		{
			for (const auto& [Element, Where] : Standing)
			{
				if (!Lists.empty() && Element != But && IsWithin(Element, Holder))
				{
					AddNew(Steps.at(Where.Step).Roles, Lists);
				}
			}
		}
	};

	// review: a role something is hidden from counts as there, also once it is gone: a change that names a missing role is left out, and
	// without this one everybody would see the thing. What is to become of it is WithRolesNow's to say, which closes it
	bool IsRoleThere(const FEnv& System, const std::string& Role)
	{
		return Studio::NotRoleIn(Role).has_value() || !Studio::RoleCalled(System, Role).IsEmpty();
	}

	// What the parts are called that these changes keep to roles.
	std::set<std::string> NamesKept(const std::vector<Studio::FDocument>& Changes)
	{
		std::set<std::string> Out;
		for (const Studio::FDocument& Change : Changes)
		{
			Out.insert(Studio::TextOf(Studio::PlaceOf(Change, "what"), "name"));
		}
		return Out;
	}

	// All that a version of a screen, or none, keeps to roles, where that is now. `For`: the changes it is compared with. A version from
	// before gives columns their number among all fields of a name, and is asked which one it means where these are about that name.
	Studio::FDocument KeptIn(const FRecordset& Version, const Studio::FLook& Look, const std::vector<Studio::FDocument>& For)
	{
		const Studio::FDocument Had = Version.IsEmpty() ? Studio::FDocument::array() : Studio::WithLines(Look, Studio::Standing(Version)["content"], NamesKept(For));
		return FPlacing(Had).Keeping();
	}

	// Those of a list of changes that keep a part to a role which is not there.
	std::vector<Studio::FDocument> KeptToGone(const FEnv& System, const Studio::FDocument& Changes)
	{
		std::vector<Studio::FDocument> Out;
		std::ranges::copy_if(Changes, std::back_inserter(Out), [&](const Studio::FDocument& Change)
		{ return std::ranges::any_of(Studio::RolesNamed(Change), [&](const std::string& Role)
		  { return !IsRoleThere(System, Role); }); });
		return Out;
	}

	// The same without those whose part a version that was published kept to the same roles. Where there are any, each of the
	// `Changes` that is about a column says of which lines afterwards.
	std::vector<Studio::FDocument> KeptAnew(const FRecordset& View, const Studio::FLook& Look, Studio::FDocument& Changes)
	{
		std::vector<Studio::FDocument> New = KeptToGone(View.Env(), Changes);
		if (New.empty()) // untested (always so): it only spares reading the screen and the versions
		{
			return New;
		}
		Changes = Studio::WithLines(Look, Changes, NamesKept(New));
		New = KeptToGone(View.Env(), Changes);
		for (const FRecordset&& Version : Studio::PublishedOn(View))
		{
			const Studio::FDocument Kept = KeptIn(Version, Look, New);
			std::erase_if(New, [&](const Studio::FDocument& Change)
			{ return std::ranges::any_of(Kept, [&](const Studio::FDocument& Had)
			  { return IsSamePart(Had, Change) && ListedRoles(Had) == ListedRoles(Change); }); });
		}
		return New;
	}

	// The change with those of its roles that are there.
	Studio::FDocument WithRolesLeft(const FEnv& System, Studio::FDocument Change)
	{
		std::vector<std::string> There = Studio::RolesNamed(Change);
		std::erase_if(There, [&](const std::string& Role)
		{ return !IsRoleThere(System, Role); });
		Change["roles"] = There;
		return Change;
	}

	// The change with the roles `Published` keeps its part to, once for each list of them.
	std::vector<Studio::FDocument> AsPublished(const Studio::FDocument& Change, const Studio::FDocument& Published)
	{
		std::vector<Studio::FDocument> Out;
		for (const Studio::FDocument& Had : Published)
		{
			if (IsSamePart(Had, Change))
			{
				Out.push_back(Change);
				Out.back()["roles"] = ListedRoles(Had);
			}
		}
		return Out;
	}

	// Whether a switch of the settings answers for a role of this name, which everybody has then, or nobody, whoever holds the role. The
	// engine does not tell an app: such a switch is a field of the settings called as its role is, but for these two.
	// review: a switch of an app to come that is called otherwise than its role has to be added here
	bool IsOfSetting(const FEnv& System, const std::string& Name)
	{
		constexpr std::array<std::string_view, 2> CalledOtherwise{{"stock.group_production_lot", "stock.group_tracking_owner"}};
		return std::ranges::find(CalledOtherwise, Name) != CalledOtherwise.end() || System["res.config.settings"].HasField(std::string_view(Name).substr(Name.find('.') + 1));
	}

	// The names a role has in code, the oldest first.
	std::vector<std::string> CodeNamesOf(const FRecordset& Role)
	{
		constexpr uint32_t MostNames = 20;
		std::vector<std::string> Out;
		for (const FRecordset&& Named : Base::Search(Role.Env()["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Role.Id()}}.OrderBy("id").Limit(MostNames)))
		{
			Out.push_back(Studio::TextIn(Named, "module") + "." + Studio::TextIn(Named, "name"));
		}
		return Out;
	}

	// The name a view can hide something from this very role by; empty where there is none, and the thing is closed.
	std::string NameToHideBy(const FEnv& System, const Studio::FNotRole& Hidden)
	{
		const FRecordset Role = System["res.groups"].Browse({Hidden.Number}).Exists();
		if (Role.IsEmpty())
		{
			return "";
		}
		const std::vector<std::string> Names = CodeNamesOf(Role);
		const bool bOfSetting = std::ranges::any_of(Names, [&](const std::string& Name)
		{ return IsOfSetting(System, Name); });
		const auto Leading = std::ranges::find_if(Names, [&](const std::string& Name)
		{ return Studio::IsPlainName(Name) && Studio::RoleCalled(System, Name).Ids() == Role.Ids(); });
		return bOfSetting || Leading == Names.end() ? std::string() : *Leading;
	}

	// The role a change hides its part from; none for any other change.
	std::optional<Studio::FNotRole> HiddenBy(const Studio::FDocument& Change)
	{
		const std::vector<std::string> Roles = KeepsToRoles(Change) ? Studio::RolesNamed(Change) : std::vector<std::string>();
		return Roles.size() == 1 ? Studio::NotRoleIn(Roles.front()) : std::nullopt;
	}
} // namespace

// review: this is the only place where a word nobody holds becomes something people can pass. Whatever is in doubt is closed: no such role,
// another one under its name, no name, a name a setting answers for. The words of a person are escaped in a layer, so the text looked for
// is always an attribute Studio wrote (RoleSettingOf)
std::string Studio::WithRolesNow(const FEnv& System, const std::string& Layer)
{
	constexpr std::string_view Opening = R"(<attribute name="and_groups">)";
	std::string Out;
	size_t Done = 0;
	for (size_t At = Layer.find(Opening); At != std::string::npos; At = Layer.find(Opening, Done))
	{
		const size_t Begin = At + Opening.size();
		const size_t End = std::min(Layer.find('<', Begin), Layer.size());
		const std::string Asked = Layer.substr(Begin, End - Begin);
		const std::optional<FNotRole> Hidden = NotRoleIn(Asked);
		const std::string Name = Hidden ? NameToHideBy(System, *Hidden) : std::string();
		const std::string Turned = Name.empty() ? std::string("base.group_system") : "!" + Name;
		Out += Layer.substr(Done, Begin - Done) + (Hidden ? Turned : Asked);
		Done = End;
	}
	return Out + Layer.substr(Done);
}

Studio::FDocument Studio::ClosedIn(const FEnv& System, const FDocument& Changes)
{
	FDocument Out = FDocument::array();
	std::ranges::copy_if(Changes, std::back_inserter(Out), [&](const FDocument& Change)
	{
		const std::optional<FNotRole> Hidden = HiddenBy(Change);
		return Hidden && NameToHideBy(System, *Hidden).empty();
	});
	return Out;
}

bool Studio::IsHiddenFrom(const FDocument& Changes, const std::set<int64_t>& Roles)
{
	return std::ranges::any_of(Changes, [&](const FDocument& Change)
	{
		const std::optional<FNotRole> Hidden = HiddenBy(Change);
		return Hidden && Roles.contains(Hidden->Number);
	});
}

std::map<st_id, std::string> Studio::NotToHideFrom(const FEnv& System)
{
	std::map<st_id, std::string> Out;
	std::vector<st_id> Held = RolesThere(System, {"base.group_user"});
	for (size_t At = 0; At < Held.size(); ++At)
	{
		if (Out.emplace(Held.at(At), "everybody").second) // one that is met again is not followed again
		{
			const std::vector<st_id> Below = System["res.groups"].Browse({Held.at(At)}).Related("implied_ids").Ids();
			Held.insert(Held.end(), Below.begin(), Below.end());
		}
	}
	for (const FRecordset&& Named : Base::Search(System["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}}))
	{
		if (IsOfSetting(System, TextIn(Named, "module") + "." + TextIn(Named, "name")))
		{
			Out.insert_or_assign(Named.Get("res_id").AsInt(), "setting");
		}
	}
	for (const st_id Outside : RolesThere(System, {"base.group_public", "base.group_portal"}))
	{
		Out.insert_or_assign(Outside, "outside");
	}
	return Out;
}

void Studio::RequireHideable(const FRecordset& View, const FDocument& Changes)
{
	std::map<std::string, std::set<int64_t>> Hidden; // by the place
	std::set<int64_t> New;
	for (const FDocument& Change : Changes)
	{
		if (const std::optional<FNotRole> Role = HiddenBy(Change))
		{
			Hidden[PlaceOf(Change, "what").dump()].insert(Role->Number);
			New.insert(Role->Number);
		}
	}
	if (New.empty()) // untested (always so): it only spares reading what was published, and the roles
	{
		return;
	}
	if (std::ranges::any_of(Hidden, [](const auto& One) noexcept
	{ return One.second.size() > MostRoles; }))
	{
		throw FError(FLocText::Format(LOCTEXT("HiddenMost", "Something can be hidden from at most {0} roles."), MostRoles));
	}
	for (const FRecordset&& Version : PublishedOn(View, 1))
	{
		const FDocument Had = Parsed(Version.Get("content").AsStr());
		std::erase_if(New, [&](int64_t Role)
		{ return IsHiddenFrom(Had, {Role}); });
	}
	const std::map<st_id, std::string> Never = NotToHideFrom(View.Env());
	for (const int64_t Role : New)
	{
		const auto Found = Never.find(Role);
		if (Found == Never.end())
		{
			continue; // one that is gone by now is closed
		}
		if (Found->second == "outside")
		{
			RefuseChange();
		}
		const std::string Name = TextIn(View.Env()["res.groups"].Browse({Role}), "full_name");
		throw FError(Found->second == "everybody" ? FLocText::Format(LOCTEXT("HiddenFromAll", "Everybody who works here has the role {0}, so nobody would see this. Hide it instead."), Name)
		                                          : FLocText::Format(LOCTEXT("HiddenBySetting", "Whether people have the role {0} is a setting, so it cannot be hidden from them alone."), Name));
	}
}

std::string Studio::NameHiddenFrom(const FEnv& System, const FNotRole& Hidden)
{
	return NameToHideBy(System, Hidden).empty() ? std::string() : TextIn(System["res.groups"].Browse({Hidden.Number}), "full_name");
}

std::string Studio::MissingRole(const FRecordset& View, const FLook& Look, const FDocument& Changes)
{
	FDocument Asked = Changes;
	for (const FDocument& Change : KeptAnew(View, Look, Asked))
	{
		for (const std::string& Role : RolesNamed(Change))
		{
			if (!IsRoleThere(View.Env(), Role))
			{
				return Role;
			}
		}
	}
	return "";
}

Studio::FDocument Studio::WithRolesThere(const FRecordset& View, const FLook& Look, const FDocument& Asked)
{
	FDocument Changes = Asked;
	const std::vector<FDocument> New = KeptAnew(View, Look, Changes);
	// untested (always so): without any all changes stay as they are, and it only spares reading what was published
	const FDocument Published = New.empty() ? FDocument::array() : KeptIn(PublishedOn(View, 1), Look, New);
	const FPlacing Placing(Changes);
	FDocument Out = FDocument::array();
	const auto KeepAsPublished = [&](const FDocument& Change)
	{
		for (const FDocument& Kept : AsPublished(Change, Published))
		{
			if (std::ranges::find(Changes, Kept) == Changes.end()) // the same may be said of it already
			{
				Out.push_back(Kept);
			}
		}
	};
	// Whether these are the roles of a change that goes, as none of them is left.
	const auto AreGone = [&](const FDocument& Roles)
	{
		return std::ranges::any_of(New, [&](const FDocument& Change)
		{ return ListedRoles(Change) == Roles && ListedRoles(WithRolesLeft(View.Env(), Change)).empty(); });
	};
	for (size_t At = 0; At < Changes.size(); ++At)
	{
		const FDocument& Change = Changes[At];
		FDocument Within = FDocument::array(); // what is put into something that loses its roles
		Placing.AppendRoles(At, Within);
		for (const FDocument& Kept : Within)
		{
			if (AreGone(ListedRoles(Kept)))
			{
				KeepAsPublished(Kept);
			}
		}
		if (std::ranges::find(New, Change) == New.end())
		{
			Out.push_back(Change);
		}
		else if (AreGone(ListedRoles(Change)))
		{
			KeepAsPublished(Change);
		}
		else
		{
			Out.push_back(WithRolesLeft(View.Env(), Change));
		}
	}
	return Out;
}

Studio::FDocument Studio::WithRolesOfLost(const FDocument& Changes, const std::vector<bool>& Fits)
{
	return FPlacing(Changes).WithRoles(Fits);
}

#undef LOCTEXT_NAMESPACE
