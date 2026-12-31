// Who may open a page of the website, and what of the menu and the links goes by that (Opening.h).
#include "Opening.h"
#include "Addresses.h"
#include "Brought.h"
#include "Content.h"
#include "Languages.h"
#include "PageDrawing.h"
#include "Removal.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using Studio::FDocument;

namespace
{
	// Whether this person holds one of these roles. The server is asked by the role's name, as it knows in which companies a role
	// counts; and the role must be the person's own, or one that theirs is built on, as the server may answer with a setting.
	bool HoldsOneOf(const FEnv& Env, const FRecordset& Roles)
	{
		// access: only the roles of the person who asks
		const std::vector<st_id> Own = Website::RolesReached(Env, Env.User().Related("group_ids").Ids(), "implied_ids");
		for (const FRecordset&& Role : Roles)
		{
			const std::vector<std::string> Names = Website::NamesOfRole(Role);
			if (std::ranges::find(Own, Role.Id()) != Own.end() && std::ranges::any_of(Names, [&](const std::string& Name)
			{ return Env.HasGroup(Name); }))
			{
				return true;
			}
		}
		return false;
	}

	// The page at an address behind "/site/", or the one that stood there once; none where none did.
	FRecordset PageLedTo(const FEnv& Env, std::string_view Path)
	{
		const FRecordset Pages = Env.Sudo()["website.page"]; // access: MayOpen is asked before anything of it is given out
		if (!Website::IsPagePath(Path))
		{
			return Pages.Browse({}); // what is no address is not looked for
		}
		const FRecordset Here = Base::Search(Pages, FDomain{{.Field = "path", .OperatorCode = ST_EQ, .Value = Path}}.Limit(1));
		return Here.IsEmpty() ? Website::PageMovedFrom(Env, Path) : Here;
	}

	// "/site/team?of=1#who" becomes "/site/team?of=1&login#who".
	std::string WithLogin(std::string_view Link)
	{
		const size_t Part = std::min(Link.find('#'), Link.size());
		const std::string_view Address = Link.substr(0, Part);
		const size_t Mark = std::min(Address.find('?'), Address.size());
		const std::string Asked = std::string("&").append(Address.substr(std::min(Mark + 1, Address.size()))).append("&");
		if (HasPart(Asked, "&login&") || HasPart(Asked, "&login="))
		{
			return std::string(Link);
		}
		const std::string_view Joined = Mark == Address.size() ? "?" : "&";
		return std::string(Address).append(Address.ends_with('?') ? std::string_view() : Joined).append("login").append(Link.substr(Part));
	}
} // namespace

bool Website::IsEditor(const FEnv& Env)
{
	return Env.HasGroup("website.group_website_editor");
}

FDomain Website::PagesForEverybody()
{
	return {{.Field = "is_published", .OperatorCode = ST_EQ, .Value = true}, {.Field = "opens", .OperatorCode = ST_EQ, .Value = ForEverybody}};
}

FDomain Website::PrivatePages()
{
	return {{.Field = "opens", .OperatorCode = ST_NE, .Value = ForEverybody}};
}

bool Website::IsAnyPrivate(const FEnv& Env)
{
	const FDomain Published = PrivatePages() && FDomain{{.Field = "is_published", .OperatorCode = ST_EQ, .Value = true}};
	return Base::SearchCount(Env.Sudo()["website.page"], Published) > 0; // access: only whether there is one, never which
}

// review: everything that keeps a private page from somebody goes through here. It is asked with the person's own rights, whatever
// the caller works with: the system is said to have every role.
bool Website::MayOpen(const FEnv& Asking, const FRecordset& Page)
{
	const FEnv Env = Asking.Sudo(false);
	const FRecordset Stored = Env.Sudo()["website.page"].Browse({Page.Id()}); // access: only whom the page is for
	const std::string Opens(Stored.Get("opens").AsStr());
	if (!Stored.Get("is_published").AsBool()) // for editors too: they have the preview
	{
		return false;
	}
	if (Opens == ForEverybody || IsEditor(Env))
	{
		return true;
	}
	if (Opens == ForPeople)
	{
		return Env.HasGroup("base.group_user");
	}
	return Opens == ForRoles && HoldsOneOf(Env, Stored.Related("role_ids"));
}

// review: whoever may not open the page gets the same as where there is none
FRecordset Website::OpenedAt(const FEnv& Env, std::string_view Path)
{
	const FRecordset Page = PageLedTo(Env, Path);
	return Page.IsEmpty() || MayOpen(Env, Page) ? Page : Page.Browse({});
}

TListView<const std::string_view> Website::RolesOfSwitches() noexcept
{
	static constexpr auto Roles = std::to_array<std::string_view>({"base.group_company_branches", "base.group_multi_company", "stock.group_lot_on_delivery_slip", "stock.group_production_lot", "stock.group_stock_multi_locations", "stock.group_stock_picking_batch", "stock.group_tracking_lot", "stock.group_tracking_owner", "stock.group_uom", "stock.group_warning_stock"});
	return Roles;
}

std::vector<std::string> Website::NamesOfRole(const FRecordset& Role)
{
	std::vector<std::string> Out;
	// access: only what a role is called in code
	for (const FRecordset&& Known : Base::Search(Role.Env().Sudo()["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Role.Id()}}))
	{
		Out.push_back(std::string(Known.Get("module").AsStr()).append(".").append(Known.Get("name").AsStr()));
	}
	return Out;
}

std::vector<st_id> Website::RolesReached(const FEnv& Env, std::vector<st_id> Roles, std::string_view Link)
{
	for (size_t At = 0; At < Roles.size(); ++At)
	{
		// access: only which roles are built on which
		for (const st_id Next : Env.Sudo()["res.groups"].Browse({Roles.at(At)}).Related(Link).Ids())
		{
			// untested (always so): a role is never built on itself, and one met twice would only be asked for twice
			if (std::ranges::find(Roles, Next) == Roles.end())
			{
				Roles.push_back(Next);
			}
		}
	}
	return Roles;
}

// speed: once for each page that is drawn for a reader: one search where no page is private
Website::FPrivatePages::FPrivatePages(FEnv Asking, const FDocument& SharedByAll)
	: Env(std::move(Asking)), Site(&SharedByAll)
{
	// access: only where private pages stand, and whether whoever asks may open each
	const FRecordset Private = Base::Search(Env.Sudo()["website.page"], PrivatePages());
	if (Private.IsEmpty())
	{
		return; // untested (always so): there are no old addresses of none
	}
	Own = Ascii::Lower(OwnAddress(Env));
	std::map<st_id, bool> May;
	for (const FRecordset&& Page : Private)
	{
		const bool bMay = MayOpen(Env, Page);
		May.emplace(Page.Id(), bMay);
		Paths.emplace(Page.Get("path").AsStr(), bMay);
	}
	for (const FRecordset&& Old : Base::Search(Env.Sudo()["website.forward"], FDomain{{.Field = "page_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Private)}}))
	{
		Paths.emplace(Old.Get("path").AsStr(), May.at(Old.Related("page_id").Id()));
	}
}

// speed: asks every app once for each link that leads to a private page
std::optional<bool> Website::FPrivatePages::MayFollow(std::string_view Link) const
{
	Link.remove_prefix(Ascii::Lower(Link.substr(0, Own.size())) == Own ? Own.size() : 0U);
	const auto Found = LeadsToPage(Link) ? Paths.find(PathBehind(*Site, Link)) : Paths.end();
	if (Found == Paths.end())
	{
		return std::nullopt;
	}
	FKindsAsked Kinds(Env);
	return PageBrought(Env, AskedOf(Env, *Site, {.Language = {}, .Path = Found->first}, {}), Kinds) ? std::nullopt : std::optional(Found->second);
}

bool Website::FPrivatePages::AreLedToBy(std::string_view Link) const
{
	return MayFollow(Link).has_value();
}

bool Website::FPrivatePages::KeepOut(std::string_view Link) const
{
	return !MayFollow(Link).value_or(true);
}

FDocument Website::WithoutPrivateEntries(FDocument Site, const FPrivatePages& Private)
{
	FMenuLeft Left = MenuWithout(MemberOf(Site, "menu"), [&](std::string_view Link)
	{ return Private.KeepOut(Link); });
	Site["menu"] = std::move(Left.Menu);
	return Site;
}

FDocument Website::WithWaysIn(FDocument Document, const FPrivatePages& Private)
{
	for (const char* const Part : {"sections", "header", "footer"})
	{
		if (Document.contains(Part))
		{
			ChangeLinks(Document.at(Part), [&](std::string_view Link)
			{ return Private.AreLedToBy(Link) ? WithLogin(Link) : std::string(Link); });
		}
	}
	return Document;
}
