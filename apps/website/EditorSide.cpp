// The website's side of Studio, for those who may arrange pages.
#include "EditorSide.h"
#include "Opening.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include <studio/Documents.h>

#define LOCTEXT_NAMESPACE "Website"

std::string FWebsiteSide::OnSides_Implementation(Strata::FSuper Super)
{
	Studio::FDocument Sides = Studio::Parsed(Super());
	if (Env().HasGroup("website.group_website_editor"))
	{
		const std::string Prefix(Website::EditorPrefix);
		Sides.push_back({{"key", "website"}, {"label", LOCTEXT("Website", "Website").ToString()}, {"icon", "site"}, {"module", Prefix + "/side.js"}, {"style", Prefix + "/side.css"}});
	}
	return Sides.dump();
}

// review: offers what a page takes (CheckRoles in Page.cpp): a role code can name, as the server is asked by that name whether
// somebody has it, and none that a switch of the settings answers for, which everybody has or nobody
// speed: one search for each role, when somebody who manages access rights opens the editor
Studio::FDocument Website::RolesToChoose(const Strata::FEnv& Env)
{
	const Strata::TListView<const std::string_view> Switches = RolesOfSwitches();
	Studio::FDocument Out = Studio::FDocument::array();
	// access: what the roles are called, which whoever manages access rights sees anyway (AnswerKit asks for that)
	for (const Strata::FRecordset&& Role : Strata::Base::Search(Env.Sudo()["res.groups"], Strata::FDomain{}.OrderBy("full_name, id")))
	{
		const std::vector<std::string> Names = NamesOfRole(Role);
		const bool bSwitch = std::ranges::any_of(Names, [&](const std::string& Called)
		{ return std::ranges::find(Switches, Called) != Switches.end(); });
		if (!Names.empty() && !bSwitch)
		{
			const std::string Name(Role.Get("full_name").AsStr());
			Out.push_back({{"key", Role.Id()}, {"name", Name}});
		}
	}
	return Out;
}

#undef LOCTEXT_NAMESPACE
