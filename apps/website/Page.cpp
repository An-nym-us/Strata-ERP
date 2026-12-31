// The website and its pages (Page.h): their addresses, who may arrange them, and what publishing one does.
#include "Page.h"
#include "Addresses.h"
#include "Brought.h"
#include "Drawings.h"
#include "FirstPage.h"
#include "FormRules.h"
#include "Languages.h"
#include "MessageNotices.h"
#include "Messages.h"
#include "Opening.h"
#include "PageChanges.h"
#include "PageDrawing.h"
#include "PageTold.h"
#include "Picture.h"
#include "Removal.h"
#include "Strata/Model.h"
#include "studio/Documents.h"
#include "website/Content.h"

#include <Strata/Base.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;

namespace
{
	constexpr size_t LongestFromName = 80;      // characters of an address made from a name
	constexpr size_t LongestName = 1000;        // bytes; it stands in the menu, the heading of the window and the shared links
	constexpr size_t LongestDescription = 1000; // bytes; search engines show the first 160 letters or so

	// Refuses who may not arrange this record of the website, and one that is not there.
	void RequireEditorOf(const FRecordset& Thing, const FLocText& Missing)
	{
		Website::RequireEditorRole(Thing.Env());
		if (Thing.Exists().IsEmpty())
		{
			throw FMissingError(Missing);
		}
		Thing.CheckAccess(EPerm::Write);
	}

	// What everybody sees is written by the methods of this file, after they looked at who asks.
	// review: only the content and the mark are refused: whether the path, name, description and picture of a published page may go live at once
	void RequirePublishing(const FEnv& Env, const FVals& Vals)
	{
		if (!Env.IsSudo() && (Vals.Has("content") || Vals.Get("is_published").AsBool()))
		{
			throw FAccessError(LOCTEXT("OnlyPublishing", "What a page holds is changed in Studio and published there."));
		}
	}

	bool IsForRoles(const FRecordset& Page)
	{
		return Page.Get("opens").AsStr() == Website::ForRoles;
	}

	// Whether these values keep one of these pages to roles, or open one again that was.
	bool SaysRoles(const FRecordset& Pages, const FVals& Vals)
	{
		bool bChanges = Vals.Get("opens").AsStr() == Website::ForRoles;
		for (const FRecordset&& Page : Pages)
		{
			bChanges = bChanges || IsForRoles(Page);
		}
		return Vals.Has("role_ids") || (Vals.Has("opens") && bChanges);
	}
	// Refuses who may not say which roles a page is for, where something of that is to be written.
	void RequireRoleKeeper(const FEnv& Env, bool bOfRoles)
	{
		if (bOfRoles && !Env.IsSudo() && !Env.HasGroup("base.group_erp_manager"))
		{
			throw FAccessError(LOCTEXT("OnlyRoleKeepers", "Only who manages access rights keeps a page to roles, or opens it again."));
		}
	}

	// After these values were written: a page that is for roles has some, where somebody said so just now; any other has none.
	// `Asked`: who wrote them. A page whose roles were all deleted since goes on without one: it is for the editors alone.
	void SettleRoles(const FRecordset& Pages, bool bAsked)
	{
		const std::vector<st_id> None;
		for (const FRecordset&& Page : Pages.Sudo()) // access: only whether there are roles, after RequireRoleKeeper
		{
			const bool bNone = Page.Related("role_ids").IsEmpty();
			if (IsForRoles(Page) && bNone && bAsked)
			{
				throw FValidationError(LOCTEXT("NoRole", "Choose at least one role."));
			}
			if (!IsForRoles(Page) && !bNone)
			{
				Base::Write(Page, Page.Env().Vals({{"role_ids", FValue::Ids(None)}}));
			}
		}
	}

	// Refuses to let the assistant work on a page that is for some people alone: it would be told what the page says.
	void RequirePageForEverybody(const FRecordset& Page)
	{
		if (Page.Get("opens").AsStr() != Website::ForEverybody)
		{
			throw FUserError(LOCTEXT("NoAssistant", "The assistant does not work on private pages."));
		}
	}

	// "About us!" becomes "about-us": what an address cannot hold parts words.
	std::string PathFromName(std::string_view Name)
	{
		std::string Out;
		for (const char Letter : Name)
		{
			const char Small = NumberCutTo<char>(std::tolower(NumberCutTo<unsigned char>(Letter)));
			if (Small != '-' && Website::IsPagePath({&Small, 1}) && Out.size() < LongestFromName)
			{
				Out += Small;
			}
			else if (!Out.empty() && Out.back() != '-')
			{
				Out += '-';
			}
		}
		if (!Out.empty() && Out.back() == '-')
		{
			Out.pop_back();
		}
		return Out.empty() ? "page" : Out;
	}
	// This address, or the first of "about-us-2", "about-us-3" that a page can have and none has.
	std::string FreePath(const FEnv& Env, const std::string& Wanted)
	{
		const Studio::FDocument Site = Website::PublishedSite(Env);
		std::string Path = Wanted;
		for (int Number = 2; !Website::IsPagePath(Path) || !Website::PlaceOf(Site, Path).Language.empty() || Base::SearchCount(Env.Sudo()["website.page"], {{.Field = "path", .OperatorCode = ST_EQ, .Value = Path}}) > 0; ++Number)
		{
			Path = Wanted + "-" + std::to_string(Number);
		}
		return Path;
	}

	// Whether somebody ever published this page, so that visitors can have seen it.
	bool WasPublished(const FRecordset& Page)
	{
		return Base::SearchCount(Page.Env().Sudo()["website.page.version"], {{.Field = "page_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Page.Id())}, {.Field = "state", .OperatorCode = ST_NE, .Value = "draft"}}) > 0;
	}

	// A moment as somebody sent it; this one for what is none, which the field refuses.
	FDatetimeValue MomentIn(const FValue& Said)
	{
		FDatetimeValue Out = Said.AsDatetime();
		return !Said.IsText() || FDatetimeValue::Parse(Said.AsStr(), Out) ? Out : FDatetimeValue::Now();
	}

	// Visitors see a page that is published: one that is to wait for its moment must not be among them. And a moment that is past
	// is none to wait for, as the page would go public at once.
	void RequireCanWait(const FRecordset& Pages, const FVals& Vals)
	{
		constexpr int64_t ClocksDiffer = int64_t{2} * 60 * 1000000; // microseconds: the browser's clock is not the server's
		const FValue Moment = Vals.Get("publish_at");
		const bool bWaits = !Moment.IsNull();
		for (const FRecordset&& Page : Pages)
		{
			if (bWaits && Page.Get("is_published").AsBool())
			{
				throw FUserError(LOCTEXT("ShownAlready", "Visitors see this page already. Take it down first, then say when it goes public."));
			}
		}
		// untested (< as <=): no test meets the very microsecond
		if (bWaits && MomentIn(Moment).Micros < FDatetimeValue::Now().Micros - ClocksDiffer)
		{
			throw FUserError(LOCTEXT("PastMoment", "This time is past. Choose a later one."));
		}
	}

	// The picture for shared links in these values must be there, unless it was that before.
	void RequireSharedPicture(const FEnv& Env, const FVals& Vals, std::string_view Before)
	{
		if (const std::string Key(Website::StoredPictureKey(Vals.Get("picture").AsStr())); !Key.empty())
		{
			Website::RequirePictures(Env, {{Key, LOCTEXT("SharedLinks", "Shared links").ToString()}}, Before);
		}
	}

	// What the caller had of a thing until now: `Published`, and their own draft. `Link`: the field that leads to the thing. The
	// thing is kept to the caller first, by the name FStudioVersion::KeepToOneself has for it: publishing does so before it looks
	// at the pictures, and in another order two people could wait for each other.
	std::string HeldBefore(const FRecordset& Versions, std::string_view Link, int64_t Thing, std::string Published)
	{
		// untested (always so): only two requests in the same instant need it
		Versions.Env().LockKey("arranging " + Versions.Model() + " " + std::to_string(Thing));
		// access: the caller's own draft alone, after RequireEditor
		for (const FRecordset&& Draft : Base::Search(Versions.Env().Sudo()[Versions.Model()], FDomain{{.Field = Link, .OperatorCode = ST_EQ, .Value = FValue::Ref(Thing)}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}, {.Field = "author_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Versions.Env().Uid())}}))
		{
			Published.append(Draft.Get("content").AsStr());
		}
		return Published;
	}
} // namespace

FRecordset FWebsitePage::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	CheckAccess(EPerm::Create); // first: addresses are looked after as the system
	RequirePublishing(Env(), Vals);
	Website::HoldWebsite(Env());
	if (!Env().IsSudo()) // said here, a default of the request's own (default_is_published) does not count
	{
		Vals.Set("is_published", false);
		Vals.Set("content", Website::EmptyContent);
		RequireSharedPicture(Env(), Vals, {});
	}
	if (Vals.Get("path").IsNull())
	{
		Vals.Set("path", FreePath(Env(), PathFromName(Vals.Get("name").AsStr())));
	}
	Website::ForgetForward(Env(), Vals.Get("path").AsStr());
	const bool bRolesSaid = Vals.Has("role_ids");
	FRecordset Made = Super(Vals);
	RequireRoleKeeper(Env(), bRolesSaid || IsForRoles(Made.Sudo())); // as it was made: a default of the request's own counts too
	SettleRoles(Made, !Env().IsSudo());
	if (Made.Sudo().Get("is_published").AsBool())
	{
		Website::SortPictures(Env());
	}
	return Made;
}

// An address taken away is that of the front page: it is kept as "", which one page alone can have. The one a page had
// when it was published leads to it from now on.
bool FWebsitePage::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	CheckAccess(EPerm::Write); // first, as above
	RequirePublishing(Env(), Vals);
	const bool bSorts = Vals.Has("content") || Vals.Has("picture") || Vals.Has("opens") || Vals.Has("is_published");
	if (bSorts || Vals.Has("path"))
	{
		Website::HoldWebsite(Env());
	}
	RequireRoleKeeper(Env(), SaysRoles(*this, Vals));
	if (Vals.Has("path") && Vals.Get("path").IsNull())
	{
		Vals.Set("path", "");
	}
	RequireCanWait(*this, Vals);
	for (const FRecordset& Page : *this)
	{
		RequireSharedPicture(Env(), Vals, Page.Get("picture").AsStr());
	}
	if (Vals.Has("path"))
	{
		const std::string Next(Vals.Get("path").AsStr());
		for (const FRecordset& Page : *this)
		{
			const std::string Before(Page.Get("path").AsStr());
			if (WasPublished(Page))
			{
				Website::ForwardTo(Page, Before);
			}
		}
		Website::ForgetForward(Env(), Next); // that of a page which stays where it is, too
	}
	const bool bWritten = Super(Vals);
	if (Vals.Has("opens") || Vals.Has("role_ids"))
	{
		SettleRoles(*this, !Env().IsSudo());
		Website::KeepMessagesPrivate(*this);
	}
	if (bSorts)
	{
		Website::SortPictures(Env());
	}
	return bWritten;
}

bool FWebsitePage::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink); // first, as above
	Website::HoldWebsite(Env());
	const bool bGone = Super();
	Website::SortPictures(Env());
	return bGone;
}

FRecordset FWebsitePage::OnCopy_Implementation(FSuper /*unused*/, FVals Vals)
{
	Website::RequireEditorRole(Env());
	RequirePublishing(Env(), Vals);
	RequireSharedPicture(Env(), Vals, {});
	RequireRoleKeeper(Env(), SaysRoles(*this, Vals));
	const FRecordset& Pages = *this;
	FRecordset Copies = Pages.Browse({});
	for (const FRecordset& Page : *this)
	{
		const FRecordset Stored = Page.Sudo(); // access: whom the page is for, which its copy keeps, and nobody is told
		const std::string Called(Vals.Has("name") ? std::string(Vals.Get("name").AsStr()) : FLocText::Format(LOCTEXT("CopyOf", "{0} (copy)"), Page.Get("name").AsStr()));
		FVals Values = Env().Vals({{"name", Called}, {"content", Page.Get("content")}, {"path", Vals.Get("path")}}); // no address: one from its name
		for (const std::string_view Same : {"description", "picture", "is_unlisted", "opens", "role_ids"})
		{
			Values.Set(Same, Vals.Has(Same) ? Vals.Get(Same) : Stored.Get(Same));
		}
		Copies = Copies | Browse({Base::Create(Env().Sudo()["website.page"], Values).Id()});
	}
	Copies.CheckAccess(EPerm::Create); // made as the system, asked for as the person
	SettleRoles(Copies, !Env().IsSudo() && (Vals.Has("opens") || Vals.Has("role_ids")));
	return Copies;
}

void FWebsitePage::CheckPath_Implementation()
{
	for (const FRecordset& Page : *this)
	{
		if (!Website::IsPagePath(Page.Get("path").AsStr()))
		{
			throw FValidationError(LOCTEXT("BadPath", "An address is made of small letters, digits and \"-\", its parts joined by \"/\"; the first of them cannot be \"assets\"."));
		}
		if (const Website::FPlace Place = Website::PlaceOf(Website::PublishedSite(Env()), Page.Get("path").AsStr()); !Place.Language.empty())
		{
			throw FValidationError(FLocText::Format(LOCTEXT("PathOfLanguage", "Addresses that begin with \"{0}\" are those of the pages in that language."), Place.Language));
		}
	}
}

void FWebsitePage::CheckFrontOpens_Implementation()
{
	for (const FRecordset& Page : *this)
	{
		if (Page.Get("path").AsStr().empty() && Page.Get("opens").AsStr() != Website::ForEverybody)
		{
			throw FValidationError(LOCTEXT("PrivateFront", "The front page is for everybody. Make another page the front page first."));
		}
	}
}

void FWebsitePage::CheckRoles_Implementation()
{
	constexpr size_t MostRoles = 20;
	const TListView<const std::string_view> Switches = Website::RolesOfSwitches();
	for (const FRecordset&& Page : Sudo()) // access: only what the roles are called, which whoever may choose some knows
	{
		const FRecordset Roles = Page.Related("role_ids");
		if (Roles.Ids().size() > MostRoles)
		{
			throw FValidationError(FLocText::Format(LOCTEXT("ManyRoles", "Choose {0} roles at the most."), MostRoles));
		}
		for (const FRecordset&& Role : Roles)
		{
			const std::vector<std::string> Names = Website::NamesOfRole(Role);
			if (Names.empty() || std::ranges::any_of(Names, [&](const std::string& Called)
			{ return std::ranges::find(Switches, Called) != Switches.end(); }))
			{
				throw FValidationError(LOCTEXT("OddRole", "This role cannot be used here."));
			}
		}
	}
}

void FWebsitePage::CheckPageContent_Implementation()
{
	const Website::FBroughtKinds Kinds = Website::KindsBrought(Env());
	for (const FRecordset& Page : *this)
	{
		Website::RequireContent(Studio::Parsed(Page.Get("content").AsStr()), Kinds);
	}
}

void FWebsitePage::CheckSharedAs_Implementation()
{
	for (const FRecordset& Page : *this)
	{
		Website::RequirePageName(Page.Get("name").AsStr());
		if (Page.Get("description").AsStr().size() > LongestDescription)
		{
			throw FValidationError(LOCTEXT("LongDescription", "A description is a sentence or two."));
		}
		const std::string_view Shown = Page.Get("picture").AsStr();
		if (!Shown.empty() && Website::StoredPictureKey(Shown).empty())
		{
			throw FValidationError(LOCTEXT("NoSharingPicture", "A shared link shows one of the pictures you added."));
		}
	}
}

void FWebsitePage::PublishDue_Implementation()
{
	const FRecordset Due = Base::Search(Env().Sudo()["website.page"], FDomain{{.Field = "publish_at", .OperatorCode = ST_LE, .Value = FDatetimeValue::Now()}, {.Field = "is_published", .OperatorCode = ST_EQ, .Value = false}});
	for (const FRecordset&& Page : Due)
	{
		Base::Write(Page, Env().Vals({{"is_published", WasPublished(Page)}, {"publish_at", FValue()}})); // what nobody published stays unseen
	}
}

bool FWebsitePage::TakeDown_Implementation()
{
	Website::RequireEditorRole(Env());
	if (Env().Context("leaves_menu").AsBool())
	{
		Website::TakeOutOfMenu(*this, LOCTEXT("MenuNoteDown", "Taken out of the menu, as the page was taken down: {0}"));
	}
	return Write({{"is_published", false}, {"publish_at", FValue()}});
}

FVals FWebsitePage::EditPage_Implementation()
{
	Cast<FWebsitePageVersion>(Env()["website.page.version"]).RequireEditor(Id()); // as opening it there asks
	return Env().Vals({{"type", "ir.actions.act_url"}, {"url", Env().Hold("/studio#/website/" + std::to_string(Id()))}, {"target", "self"}});
}

bool FWebsitePage::MakeFrontPage_Implementation()
{
	Website::RequireEditorRole(Env());
	Website::HoldWebsite(Env());
	if (Get("opens").AsStr() != Website::ForEverybody)
	{
		throw FUserError(LOCTEXT("PrivateToFront", "The front page is for everybody. Show this page to everybody first."));
	}
	if (!Get("is_published").AsBool())
	{
		throw FUserError(LOCTEXT("PublishFirst", "Publish this page first. Visitors would find nothing at the front."));
	}
	for (const FRecordset& Front : Search({{.Field = "path", .OperatorCode = ST_EQ, .Value = ""}, {.Field = "id", .OperatorCode = ST_NE, .Value = Id()}}))
	{
		Base::Write(Front, Env().Vals({{"path", FreePath(Env(), PathFromName(Front.Get("name").AsStr()))}}));
	}
	return Write({{"path", ""}});
}

std::string FWebsitePage::FormPeople_Implementation()
{
	bool bForEverybody = true; // the footer is
	Website::RequireEditorRole(Env());
	if (!IsEmpty())
	{
		Cast<FWebsitePageVersion>(Env()["website.page.version"]).RequireEditor(Id());
		bForEverybody = Get("opens").AsStr() == Website::ForEverybody;
	}
	Studio::FDocument Out = Studio::FDocument::array();
	for (const FRecordset&& Person : Website::PeopleToTell(Env(), bForEverybody)) // access: the names of colleagues, and no address
	{
		Out.push_back({{"id", Person.Id()}, {"name", std::string(Person.Get("name").AsStr())}});
	}
	return Out.dump();
}

void FWebsitePage::MakeFirstPage_Implementation()
{
	if (SearchCount(FDomain()) == 0)
	{
		Base::Create(Sudo(), Env().Vals({{"name", LOCTEXT("Home", "Home").ToString()}, {"path", ""}, {"content", Website::FirstPage()}}));
	}
}

std::string_view FWebsitePageVersion::ThingField_Implementation() noexcept(false)
{
	return "page_id";
}

void FWebsitePageVersion::RequireEditor_Implementation(int64_t Page)
{
	RequireEditorOf(Env()["website.page"].Browse({Page}), LOCTEXT("NoSuchPage", "This page is not there."));
}

void FWebsitePageVersion::CheckContent_Implementation(int64_t Page, std::string_view Arrangement)
{
	const Website::FNamedPictures Named = Website::RequireContent(Studio::Parsed(Arrangement), Website::KindsBrought(Env()));
	Website::RequirePictures(Env(), Named, HeldBefore(*this, ThingField(), Page, StartingContent(Page)));
}

void FWebsitePageVersion::PutInPlace_Implementation(int64_t Page, std::string_view Arrangement)
{
	Website::HoldWebsite(Env()); // untested (always so): only two requests in the same instant need it; what all pages share is read from here on
	const Studio::FDocument Content = Studio::Parsed(Arrangement);
	const FRecordset Record = Env().Sudo()["website.page"].Browse({Page});
	Website::RequireWorkingForms(Content);
	Website::RequirePeopleToTell(Env(), Content, Studio::Parsed(Record.Get("content").AsStr()), Record.Get("opens").AsStr() == Website::ForEverybody);
	Website::RequireShortPage(Env(), Record, Content);
	Website::RequirePictures(Env(), Website::RequireContent(Content, Website::KindsBrought(Env())), Record.Get("content").AsStr());
	const FValue Moment = Record.Get("publish_at");
	// untested (> as >=): no test publishes in the very microsecond
	const bool bWaits = Moment.AsDatetime().Micros > FDatetimeValue::Now().Micros; // no moment reads as one long past
	Base::Write(Record, Env().Vals({{"content", Arrangement}, {"is_published", !bWaits}, {"publish_at", bWaits ? Moment : FValue()}}));
}

std::string FWebsitePageVersion::StartingContent_Implementation(int64_t Page)
{
	return std::string(Env()["website.page"].Browse({Page}).Get("content").AsStr());
}

std::string FWebsitePageVersion::TellAssistant_Implementation(int64_t Page, std::string_view Arrangement, std::string_view Part)
{
	RequireEditor(Page);
	RequirePageForEverybody(Env()["website.page"].Browse({Page}));
	return Website::TellOfPage(Env()["website.page"].Browse({Page}), Studio::Parsed(Arrangement), Part);
}

std::string FWebsitePageVersion::WithAnswer_Implementation(int64_t Page, std::string_view Arrangement, std::string_view Answer, std::string_view Wish)
{
	RequireEditor(Page);
	RequirePageForEverybody(Env()["website.page"].Browse({Page}));
	// What is refused is for the assistant to read, so it is said as the program says it: the person's language is told to nobody.
	const auto Scope = Env().WithContext({{"lang", FValue()}});
	const Studio::FDocument Before = Studio::Parsed(Arrangement);
	const Studio::FDocument After = Website::WithChanges(Before, Studio::Received(Answer, Website::LongestAnswer), Website::OfferedOn(Env(), Before, Wish), Website::KindsBrought(Env()));
	std::string Out = After == Before ? std::string() : After.dump();
	if (Out.size() > Studio::LongestContent) // as long as a person may send it, and no longer
	{
		throw FValidationError("the page would be too long");
	}
	return Out;
}

FRecordset FWebsite::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	RequirePublishing(Env(), Vals);
	Website::HoldWebsite(Env());
	FRecordset Made = Super(Vals);
	Website::SortPictures(Env());
	return Made;
}

bool FWebsite::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequirePublishing(Env(), Vals);
	const bool bSorts = Vals.Has("content");
	if (bSorts)
	{
		Website::HoldWebsite(Env());
	}
	const bool bWritten = Super(Vals);
	if (bSorts)
	{
		Website::SortPictures(Env());
	}
	return bWritten;
}

void FWebsite::CheckSiteContent_Implementation()
{
	const Website::FBroughtKinds Kinds = Website::KindsBrought(Env());
	for (const FRecordset& Site : *this)
	{
		const Studio::FDocument Said = Studio::Parsed(Site.Get("content").AsStr());
		Website::RequireSite(Said, Kinds);
		for (const FRecordset&& Page : Base::Search(Env().Sudo()["website.page"], FDomain()))
		{
			if (const Website::FPlace Place = Website::PlaceOf(Said, Page.Get("path").AsStr()); !Place.Language.empty())
			{
				throw FValidationError(FLocText::Format(LOCTEXT("LanguageOfPath", "The page \"{0}\" stands where the pages in \"{1}\" would. Give it another address first."), Page.Get("name").AsStr(), Place.Language));
			}
		}
	}
}

void FWebsite::MakeWebsite_Implementation()
{
	if (SearchCount(FDomain()) == 0)
	{
		Base::Create(Sudo(), Env().Vals({{"name", LOCTEXT("Website", "Website").ToString()}, {"content", Website::FirstSite()}}));
	}
}

std::string_view FWebsiteVersion::ThingField_Implementation() noexcept(false)
{
	return "website_id";
}

void FWebsiteVersion::RequireEditor_Implementation(int64_t Website)
{
	RequireEditorOf(Env()["website"].Browse({Website}), LOCTEXT("NoSuchWebsite", "This website is not there."));
}

void FWebsiteVersion::CheckContent_Implementation(int64_t Website, std::string_view Arrangement)
{
	const Website::FNamedPictures Named = Website::RequireSite(Studio::Parsed(Arrangement), Website::KindsBrought(Env()));
	Website::RequirePictures(Env(), Named, HeldBefore(*this, ThingField(), Website, StartingContent(Website)));
}

void FWebsiteVersion::PutInPlace_Implementation(int64_t Website, std::string_view Arrangement)
{
	Website::HoldWebsite(Env()); // the pages are read from here on
	const Studio::FDocument Site = Studio::Parsed(Arrangement);
	const FRecordset Record = Env().Sudo()["website"].Browse({Website});
	Website::RequireWorkingForms(Site); // the footer has some as well
	Website::RequirePeopleToTell(Env(), Site, Studio::Parsed(Record.Get("content").AsStr()), true);
	Website::RequireShortPages(Env(), Site);
	Website::RequirePictures(Env(), Website::RequireSite(Site, Website::KindsBrought(Env())), Record.Get("content").AsStr());
	Base::Write(Record, Env().Vals({{"content", Arrangement}}));
}

std::string FWebsiteVersion::StartingContent_Implementation(int64_t Website)
{
	return std::string(Env()["website"].Browse({Website}).Get("content").AsStr());
}

void Website::RequireEditorRole(const FEnv& Env)
{
	if (!IsEditor(Env))
	{
		throw FAccessError(LOCTEXT("OnlyEditors", "Only an editor of the website arranges its pages."));
	}
}

void Website::RequirePageName(std::string_view Name)
{
	if (Name.empty() || Name.size() > LongestName)
	{
		throw FValidationError(LOCTEXT("LongName", "A page's name is a few words."));
	}
}

void Website::HoldWebsite(const FEnv& Env)
{
	Env.LockKey("website pages and pictures");
}

Studio::FDocument Website::PublishedSite(const FEnv& Env)
{
	const FRecordset Site = Base::Search(Env.Sudo()["website"], FDomain().OrderBy("id").Limit(1));
	return Studio::Parsed(Site.IsEmpty() ? FirstSite() : Site.Get("content").AsStr());
}

FRecordset Website::PublishedAt(const FEnv& Env, std::string_view Path)
{
	const FRecordset Pages = Env.Sudo()["website.page"];
	return IsPagePath(Path) ? Base::Search(Pages, (PagesForEverybody() && FDomain{{.Field = "path", .OperatorCode = ST_EQ, .Value = Path}}).Limit(1)) : Pages.Browse({}); // what is no address is not looked for
}

#undef LOCTEXT_NAMESPACE
