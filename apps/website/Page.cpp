// The website and its pages (Page.h): their addresses, who may arrange them, and what publishing one does.
#include "Page.h"
#include "Addresses.h"
#include "Drawings.h"
#include "FirstPage.h"
#include "Languages.h"
#include "Strata/Model.h"
#include "studio/Documents.h"
#include "website/Content.h"

#include <Strata/Base.h>

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;

namespace
{
	constexpr size_t LongestFromName = 80;      // characters of an address made from a name
	constexpr size_t LongestName = 1000;        // bytes; it stands in the menu, the heading of the window and the shared links
	constexpr size_t LongestDescription = 1000; // bytes; search engines show the first 160 letters or so

	void RequireEditorRole(const FEnv& Env)
	{
		if (!Env.HasGroup("website.group_website_editor"))
		{
			throw FAccessError(LOCTEXT("OnlyEditors", "Only an editor of the website arranges its pages."));
		}
	}

	// Refuses who may not arrange this record of the website, and one that is not there.
	void RequireEditorOf(const FRecordset& Thing, const FLocText& Missing)
	{
		RequireEditorRole(Thing.Env());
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

	// Visitors see a page that is published. One that is to wait for its moment must not be among them.
	void RequireNotShown(const FRecordset& Pages, const FVals& Vals)
	{
		const bool bWaits = !Vals.Get("publish_at").IsNull();
		for (const FRecordset&& Page : Pages)
		{
			if (bWaits && Page.Get("is_published").AsBool())
			{
				throw FUserError(LOCTEXT("ShownAlready", "Visitors see this page already. Take it down first, then say when it goes public."));
			}
		}
	}
} // namespace

FRecordset FWebsitePage::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	CheckAccess(EPerm::Create); // first: addresses are looked after as the system
	RequirePublishing(Env(), Vals);
	if (!Env().IsSudo()) // said here, a default of the request's own (default_is_published) does not count
	{
		Vals.Set("is_published", false);
		Vals.Set("content", Website::EmptyContent);
	}
	if (Vals.Get("path").IsNull())
	{
		Vals.Set("path", FreePath(Env(), PathFromName(Vals.Get("name").AsStr())));
	}
	Website::ForgetForward(Env(), Vals.Get("path").AsStr());
	return Super(Vals);
}

// An address taken away is that of the front page: it is kept as "", which one page alone can have. The one a page had
// when it was published leads to it from now on.
bool FWebsitePage::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	CheckAccess(EPerm::Write); // first, as above
	RequirePublishing(Env(), Vals);
	if (Vals.Has("path") && Vals.Get("path").IsNull())
	{
		Vals.Set("path", "");
	}
	RequireNotShown(*this, Vals);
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
	return Super(Vals);
}

FRecordset FWebsitePage::OnCopy_Implementation(FSuper /*unused*/, FVals Vals)
{
	RequireEditorRole(Env());
	RequirePublishing(Env(), Vals);
	const FRecordset& Pages = *this;
	FRecordset Copies = Pages.Browse({});
	for (const FRecordset& Page : *this)
	{
		const std::string Called(Vals.Has("name") ? std::string(Vals.Get("name").AsStr()) : FLocText::Format(LOCTEXT("CopyOf", "{0} (copy)"), Page.Get("name").AsStr()));
		FVals Values = Env().Vals({{"name", Called}, {"content", Page.Get("content")}, {"path", Vals.Get("path")}}); // no address: one from its name
		for (const std::string_view Same : {"description", "picture", "is_unlisted"})
		{
			Values.Set(Same, Vals.Has(Same) ? Vals.Get(Same) : Page.Get(Same));
		}
		Copies = Copies | Browse({Base::Create(Env().Sudo()["website.page"], Values).Id()});
	}
	Copies.CheckAccess(EPerm::Create); // made as the system, asked for as the person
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

void FWebsitePage::CheckPageContent_Implementation()
{
	for (const FRecordset& Page : *this)
	{
		Website::RequireContent(Studio::Parsed(Page.Get("content").AsStr()));
	}
}

void FWebsitePage::CheckSharedAs_Implementation()
{
	for (const FRecordset& Page : *this)
	{
		if (Page.Get("name").AsStr().size() > LongestName)
		{
			throw FValidationError(LOCTEXT("LongName", "A page's name is a few words."));
		}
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
	RequireEditorRole(Env());
	return Write({{"is_published", false}, {"publish_at", FValue()}});
}

bool FWebsitePage::MakeFrontPage_Implementation()
{
	RequireEditorRole(Env());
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

void FWebsitePageVersion::CheckContent_Implementation(int64_t /*unused*/, std::string_view Arrangement)
{
	Website::RequireContent(Studio::Parsed(Arrangement));
}

void FWebsitePageVersion::PutInPlace_Implementation(int64_t Page, std::string_view Arrangement)
{
	const FRecordset Record = Env().Sudo()["website.page"].Browse({Page});
	const FValue Moment = Record.Get("publish_at");
	// untested (> as >=): no test publishes in the very microsecond
	const bool bWaits = Moment.AsDatetime().Micros > FDatetimeValue::Now().Micros; // no moment reads as one long past
	Base::Write(Record, Env().Vals({{"content", Arrangement}, {"is_published", !bWaits}, {"publish_at", bWaits ? Moment : FValue()}}));
}

std::string FWebsitePageVersion::StartingContent_Implementation(int64_t Page)
{
	return std::string(Env()["website.page"].Browse({Page}).Get("content").AsStr());
}

FRecordset FWebsite::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	RequirePublishing(Env(), Vals);
	return Super(Vals);
}

bool FWebsite::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequirePublishing(Env(), Vals);
	return Super(Vals);
}

void FWebsite::CheckSiteContent_Implementation()
{
	for (const FRecordset& Site : *this)
	{
		const Studio::FDocument Said = Studio::Parsed(Site.Get("content").AsStr());
		Website::RequireSite(Said);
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

void FWebsiteVersion::CheckContent_Implementation(int64_t /*unused*/, std::string_view Arrangement)
{
	Website::RequireSite(Studio::Parsed(Arrangement));
}

void FWebsiteVersion::PutInPlace_Implementation(int64_t Website, std::string_view Arrangement)
{
	Base::Write(Env().Sudo()["website"].Browse({Website}), Env().Vals({{"content", Arrangement}}));
}

std::string FWebsiteVersion::StartingContent_Implementation(int64_t Website)
{
	return std::string(Env()["website"].Browse({Website}).Get("content").AsStr());
}

Studio::FDocument Website::PublishedSite(const FEnv& Env)
{
	const FRecordset Site = Base::Search(Env.Sudo()["website"], FDomain().OrderBy("id").Limit(1));
	return Studio::Parsed(Site.IsEmpty() ? FirstSite() : Site.Get("content").AsStr());
}

#undef LOCTEXT_NAMESPACE
