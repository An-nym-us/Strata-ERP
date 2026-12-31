// Deleting pages (FWebsitePage::AskRemoval): a window says first what on the website leads to them, since visitors would find
// nothing there any more, and takes them out of the menu as well where that is wanted. Taking one down does that too.
#pragma once

#include <Strata/BaseModels.h>
#include <Strata/Model.h>
#include <studio/Documents.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

namespace Website
{
	// The menu without the entries whose link `Leaves` says yes to, and what those are called. An entry that opens to others leads
	// nowhere itself, and goes once none of them is left.
	struct FMenuLeft
	{
		Studio::FDocument Menu = Studio::FDocument::array();
		std::vector<std::string> Gone{};
	};
	FMenuLeft MenuWithout(const Studio::FDocument& Menu, const std::function<bool(std::string_view)>& Leaves);

	// Takes the entries that lead to these pages out of the menu everybody sees, as publishing it does, so that the history
	// tells it: `Note`, with their names in the place of {0}. And out of the caller's own draft, which stays a draft.
	void TakeOutOfMenu(const Strata::FRecordset& Pages, const Strata::FLocText& Note);
} // namespace Website

// The question, as it was when it was asked. The server makes it; whoever asked reads it and answers.
struct FWebsiteRemoval : Strata::TModel<FWebsiteRemoval>
{
	STRATA_MODEL_CLASS(FWebsiteRemoval)
	static constexpr auto _name = "website.removal";
	static constexpr auto _description = "Deleting pages of the website";
	static constexpr bool _transient = true;

	Strata::FMany2many PageIds = Many2many("page_ids", "website.page").String("Pages").Readonly();
	Strata::FText LedFrom = Text("led_from").String("What leads there").Readonly().Help("Each in a line of its own.");
	Strata::FBoolean IsInMenu = Boolean("is_in_menu").String("In the menu").Readonly();
	Strata::FBoolean LeavesMenu = Boolean("leaves_menu").String("Take it out of the menu too").Default(true).Help("The menu changes for everybody at once. The history of the website tells it.");

	Strata::FRecordRule OwnRule = Rule("website_removal_own_rule", LOCTEXT("RuleOwnRemovals", "What the user was asked before deleting pages"), Strata::FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).Global();

	// Deletes them, as the user, and says so.
	STRATA_METHOD("delete_pages", DeletePages)
	std::string DeletePages_Implementation();
};

#undef LOCTEXT_NAMESPACE
