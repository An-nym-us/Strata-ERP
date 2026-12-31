// Who may open a page of the website. A page is for everybody, for people who log in, or for people with certain roles, and this
// is the one place that decides it. /site answers everybody alike and knows only the pages for everybody; a private page is
// given to the people it is for by a route of its own (OpeningRoutes.h).
#pragma once

#include <Strata/Sdk.h>
#include <studio/Documents.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	// Whom a page can be for (FWebsitePage::Opens).
	inline constexpr std::string_view ForEverybody = "everybody", ForPeople = "people", ForRoles = "roles";

	// Whether whoever asks arranges the website.
	bool IsEditor(const Strata::FEnv& Env);

	// Which pages everybody may read. Whoever lists or looks for pages for visitors begins with it.
	Strata::FDomain PagesForEverybody();
	// Which pages are for some people alone, whether published or not.
	Strata::FDomain PrivatePages();
	// Whether one of them is published, so that somebody can come for it.
	bool IsAnyPrivate(const Strata::FEnv& Env);

	// Whether whoever asks may open this page now, as the system too: only what the person themselves may do counts.
	bool MayOpen(const Strata::FEnv& Asking, const Strata::FRecordset& Page);
	// The published page this person may open at an address behind "/site/", an old one too; or none. It is read as the system.
	Strata::FRecordset OpenedAt(const Strata::FEnv& Env, std::string_view Path);

	// The roles a switch of the settings answers for: asked whether a person has one, the server says whether the switch is on
	// (FEnv::HasGroup). So a page is never kept to one of them.
	Strata::TListView<const std::string_view> RolesOfSwitches() noexcept;
	// What this role is called in code, "sale.group_sale_manager"; several where several files name it, none for one made by hand.
	std::vector<std::string> NamesOfRole(const Strata::FRecordset& Role);
	// These roles and every one that is reached from them by a link between roles: "implied_ids" for what they are built on,
	// "implied_by_ids" for what is built on them.
	std::vector<st_id> RolesReached(const Strata::FEnv& Env, std::vector<st_id> Roles, std::string_view Link);

	// The addresses of the private pages, old ones too, and whether whoever asks may open each; empty where no page is private.
	// A link leads to one also with the website's own address before it. Where an app has a page at such an address, that one
	// answers at /site, and links go on leading to it.
	class FPrivatePages
	{
	public:
		// `SharedByAll`: what all pages share, whose languages stand in links; it has to outlive this.
		FPrivatePages(Strata::FEnv Asking, const Studio::FDocument& SharedByAll);
		FPrivatePages(Strata::FEnv Asking, const Studio::FDocument&& SharedByAll) = delete;

		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return Paths.empty();
		}
		// Whether a link leads to one of them, in whatever language and to whatever part of it.
		[[nodiscard]] bool AreLedToBy(std::string_view Link) const;
		// Whether it leads to one that may not be opened.
		[[nodiscard]] bool KeepOut(std::string_view Link) const;

	private:
		// Whether the private page a link leads to may be opened; none where it leads to no such page.
		[[nodiscard]] std::optional<bool> MayFollow(std::string_view Link) const;

		Strata::FEnv Env;
		const Studio::FDocument* Site;
		std::string Own{}; // the website's own address in small letters, "https://example.com"
		std::map<std::string, bool, std::less<>> Paths{};
	};

	// What all pages share, its menu without the entries that lead to a page this reader may not open.
	Studio::FDocument WithoutPrivateEntries(Studio::FDocument Site, const FPrivatePages& Private);
	// A page, or what all pages share, with "?login" at each link to a private page in the sections, the button of the header and
	// the footer: who follows it is asked to log in, where a link without it only finds no page.
	Studio::FDocument WithWaysIn(Studio::FDocument Document, const FPrivatePages& Private);
} // namespace Website
