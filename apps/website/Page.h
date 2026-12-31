// The website and its pages, and what an editor works on until it is published. Drafts, publishing and history are Studio's
// (studio.version); a page says who may arrange it, what it may hold and what publishing does.
#pragma once

#include "Content.h"
#include "MessageKeeping.h"

#include <Strata/BaseModels.h>
#include <Strata/Model.h>

#include <string>
#include <string_view>

struct FWebsitePage : Strata::TModel<FWebsitePage>
{
	STRATA_MODEL_CLASS(FWebsitePage)
	static constexpr auto _name = "website.page";
	static constexpr auto _description = "Website page";
	static constexpr auto _order = "path, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FChar Path = Char("path").String("Address").Copy(false).Help(R"(Where the page stands: "about-us", or "rides/spring". A new page without one gets it from its name, with a number behind it where that is taken; the page whose address is empty is the front page.)");
	Strata::FBoolean IsPublished = Boolean("is_published").String("Published").Default(false).Copy(false);
	// Only for the editors: it holds more than visitors are shown, such as translations of sentences that were taken away since and
	// what a section is called in the editor. Pages are drawn, and their forms taken, as the system (PublishedAt).
	Strata::FJson Content = Json("content").Required().Default(Website::EmptyContent).Groups("website.group_website_editor");
	Strata::FDatetime PublishAt = Datetime("publish_at").String("Goes public at").Copy(false).Help("A page published before this moment waits for it, and is then shown by itself.");
	Strata::FChar Description = Char("description").Help("A sentence or two that search engines and shared links show below the name.");
	Strata::FChar Picture = Char("picture").String("Sharing picture").Help("The website picture a shared link shows, as pages name it.");
	Strata::FBoolean IsUnlisted = Boolean("is_unlisted").String("Hidden from search engines").Default(false).Help("Whoever has its address still opens it. Nobody but the website's editors finds it in a list.");

	// Whom it is shown to. Opening.h decides who may open it; the rules below only say who finds it in a list.
	Strata::FSelection Opens = Selection("opens", {{"everybody", "Everybody"}, {"people", "People who log in"}, {"roles", "People with certain roles"}}).String("This page is for").Required().Default("everybody");
	Strata::FMany2many RoleIds = Many2many("role_ids", "res.groups").Relation("website_page_role_rel", "page_id", "group_id").String("Roles").Groups("base.group_erp_manager").Help("Whoever has one of these roles opens the page, and the website's editors do. With none left it is for the editors alone.");

	Strata::FConstraint PathUnique = Unique("path_uniq", {"path"}, "There is a page at this address already.");
	Strata::FRecordRule PublishedRule = Rule("website_page_published_rule", NSLOCTEXT("Website", "RulePublished", "Published pages"), Strata::FDomain{{.Field = "is_published", .OperatorCode = ST_EQ, .Value = true}, {.Field = "is_unlisted", .OperatorCode = ST_EQ, .Value = false}, {.Field = "opens", .OperatorCode = ST_EQ, .Value = "everybody"}}).OnFor({"base.group_public", "base.group_user"});
	Strata::FRecordRule PeopleRule = Rule("website_page_people_rule", NSLOCTEXT("Website", "RulePeople", "Published pages for people who log in"), Strata::FDomain{{.Field = "is_published", .OperatorCode = ST_EQ, .Value = true}, {.Field = "is_unlisted", .OperatorCode = ST_EQ, .Value = false}, {.Field = "opens", .OperatorCode = ST_EQ, .Value = "people"}}).OnFor({"base.group_user"});
	Strata::FRecordRule EditorRule = Rule("website_page_editor_rule", NSLOCTEXT("Website", "RuleEditor", "Every page"), Strata::FDomain()).OnFor({"website.group_website_editor"});

	// What a page holds and whether it is published change by publishing and taking down alone, so that the history tells it.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// A copy has a name and an address of its own, holds the same for the same people, and is not published.
	STRATA_METHOD("copy", OnCopy)
	Strata::FRecordset OnCopy_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	// What only this page showed to everybody may be for some people alone from now on (SortPictures).
	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(Strata::FSuper Super);
	STRATA_CONSTRAINS("_check_front_opens", CheckFrontOpens, "opens", "path")
	void CheckFrontOpens_Implementation();
	// A page is kept to few roles, and to none that a setting could answer for.
	STRATA_CONSTRAINS("_check_roles", CheckRoles, "role_ids")
	void CheckRoles_Implementation();
	STRATA_CONSTRAINS("_check_path", CheckPath, "path")
	void CheckPath_Implementation();
	// Whatever writes it, a page holds only what it can show.
	STRATA_CONSTRAINS("_check_page_content", CheckPageContent, "content")
	void CheckPageContent_Implementation();

	STRATA_CONSTRAINS("_check_shared_as", CheckSharedAs, "name", "description", "picture")
	void CheckSharedAs_Implementation();

	// Shows the pages whose moment has come. Run by "Website: show pages at their time".
	STRATA_METHOD("_cron_publish", PublishDue)
	void PublishDue_Implementation();
	// Not published any more, nor waiting to be. What it holds and its history stay. With `leaves_menu` in the context nothing in the
	// menu leads there any more either (Removal.h).
	STRATA_METHOD("take_down", TakeDown)
	bool TakeDown_Implementation();

	// Opens this page in Studio, where it is arranged.
	STRATA_METHOD("edit_page", EditPage)
	Strata::FVals EditPage_Implementation();

	// The window that says what leads to these pages, and deletes them (Removal.h).
	STRATA_METHOD("ask_removal", AskRemoval)
	Strata::FVals AskRemoval_Implementation();

	// This page is the front page from now on; the one that was gets an address from its name.
	STRATA_METHOD("make_front_page", MakeFrontPage)
	bool MakeFrontPage_Implementation();

	// Who can be told when a form of this page is sent (MessageNotices.h), or, asked of no page, a form in the footer all pages share:
	// [{"id", "name"}], for the website's editors alone.
	STRATA_METHOD("form_people", FormPeople)
	std::string FormPeople_Implementation();

	// "Home", not published, where there is no page at all (data/website_first.xml).
	STRATA_METHOD("_make_first_page", MakeFirstPage)
	void MakeFirstPage_Implementation();
};

// What every page shares: how the website looks, its header with the menu, and its footer. There is one, made with the app.
struct FWebsite : Strata::TModel<FWebsite>
{
	STRATA_MODEL_CLASS(FWebsite)
	static constexpr auto _name = "website";
	static constexpr auto _description = "Website";

	Strata::FChar Name = Char("name").Required();
	Strata::FJson Content = Json("content").Required();
	Strata::FSelection KeepMessages = Selection("keep_messages", Website::KeepingTimes).String("Messages that are done are kept").Required().Default("never").Help("Chosen in the menu of the website, under \"How long are messages kept?\".");

	// The content changes by publishing alone, so that the history tells it.
	STRATA_METHOD("create", OnCreate)
	Strata::FRecordset OnCreate_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(Strata::FSuper Super, Strata::FVals Vals);
	STRATA_CONSTRAINS("_check_site_content", CheckSiteContent, "content")
	void CheckSiteContent_Implementation();

	// The website, with the first page's own look, where there is none yet (data/website_first.xml).
	STRATA_METHOD("_make_website", MakeWebsite)
	void MakeWebsite_Implementation();
};

struct FWebsitePageVersion : Strata::TModel<FWebsitePageVersion>
{
	STRATA_MODEL_CLASS(FWebsitePageVersion)
	static constexpr auto _name = "website.page.version";
	static constexpr auto _description = "Version of a website page";
	static constexpr auto _inherit = "studio.version";
	static constexpr auto _order = "number desc, id desc";
	static constexpr auto _rec_name = "number";
	static constexpr bool _by_code = true;

	Strata::TMany2one<FWebsitePage> PageId = Many2one("page_id", "website.page").String("Page").Required().OnDelete(Strata::Cascade).Index();

	Strata::FRecordRule OwnDraftsRule = Rule("website_page_version_own_drafts_rule", NSLOCTEXT("Website", "RuleOwnDrafts", "What is published, and one's own drafts"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"website.group_website_editor"});

	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation() noexcept(false);
	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(int64_t Page);
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t Page, std::string_view Arrangement);
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t Page, std::string_view Arrangement);
	STRATA_METHOD("_starting_content", StartingContent)
	std::string StartingContent_Implementation(int64_t Page);
	// Told and changed as PageTold.h and PageChanges.h say.
	STRATA_METHOD("_tell_assistant", TellAssistant)
	std::string TellAssistant_Implementation(int64_t Page, std::string_view Arrangement, std::string_view Part);
	STRATA_METHOD("_with_answer", WithAnswer)
	std::string WithAnswer_Implementation(int64_t Page, std::string_view Arrangement, std::string_view Answer, std::string_view Wish);
};

struct FWebsiteVersion : Strata::TModel<FWebsiteVersion>
{
	STRATA_MODEL_CLASS(FWebsiteVersion)
	static constexpr auto _name = "website.version";
	static constexpr auto _description = "Version of what every page shares";
	static constexpr auto _inherit = "studio.version";
	static constexpr auto _order = "number desc, id desc";
	static constexpr auto _rec_name = "number";
	static constexpr bool _by_code = true;

	Strata::TMany2one<FWebsite> WebsiteId = Many2one("website_id", "website").String("Website").Required().OnDelete(Strata::Cascade).Index();

	Strata::FRecordRule OwnDraftsRule = Rule("website_version_own_drafts_rule", NSLOCTEXT("Website", "RuleOwnDrafts", "What is published, and one's own drafts"), Strata::FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}} || Strata::FDomain{{.Field = "author_id", .OperatorCode = ST_EQ, .Value = ::Strata::UserId}}).OnFor({"website.group_website_editor"});

	STRATA_METHOD("_thing_field", ThingField)
	std::string_view ThingField_Implementation() noexcept(false);
	STRATA_METHOD("_require_editor", RequireEditor)
	void RequireEditor_Implementation(int64_t Website);
	STRATA_METHOD("_check_content", CheckContent)
	void CheckContent_Implementation(int64_t Website, std::string_view Arrangement);
	STRATA_METHOD("_put_in_place", PutInPlace)
	void PutInPlace_Implementation(int64_t Website, std::string_view Arrangement);
	STRATA_METHOD("_starting_content", StartingContent)
	std::string StartingContent_Implementation(int64_t Website);
};

namespace Website
{
	// Refuses who does not arrange the website.
	void RequireEditorRole(const Strata::FEnv& Env);
	// Refuses what no page can be called: nothing, and more than a few words.
	void RequirePageName(std::string_view Name);
	// Giving a page an address, publishing what all pages share (its languages have addresses too), naming a picture and deleting one
	// are done one after the other: whoever comes second waits here until the first is done, and sees what they did. So this comes
	// before anything is read that goes by it, and before a page is written. It is one name for all of that, as one request can do
	// several of these things: with a name for each, two requests could wait for each other. Whoever keeps a thing to themselves as
	// well (FStudioVersion::KeepToOneself) does that before this, never after.
	void HoldWebsite(const Strata::FEnv& Env);
	// What every page shares, as published; as it is in a new website where there is none.
	Studio::FDocument PublishedSite(const Strata::FEnv& Env);
	// The page everybody sees at this address, one hidden from search engines too, or none. Read as the system, as whoever has
	// the address opens it, while no list names it to them: nothing but this page may be told on.
	Strata::FRecordset PublishedAt(const Strata::FEnv& Env, std::string_view Path);
} // namespace Website
