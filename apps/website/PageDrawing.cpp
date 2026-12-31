// Drawing a page with what its language and other apps bring to it, and looking at how long that gets (PageDrawing.h).
#include "PageDrawing.h"
#include "Addresses.h"
#include "Content.h"
#include "FirstPage.h"
#include "Opening.h"
#include "OwnWords.h"
#include "Page.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;
using Studio::FDocument;

namespace
{
	// Draws the pieces of other apps, those of the page before those of the footer, and says so of the page: one that says
	// something else for every "?" behind its address is not for search engines to collect.
	Website::FBroughtDrawn DrawPieces(const FEnv& Env, const Website::FArranged& Written, const Website::FArranged& Read, const Website::FAsked& Asked, Website::FPageFrame& Frame)
	{
		std::vector<Website::FBroughtItem> Items;
		const auto Take = [&Items](const FDocument& From, const FDocument& To)
		{
			const std::vector<const FDocument*> Before = Website::BroughtIn(From);
			const std::vector<const FDocument*> After = Website::BroughtIn(To);
			for (size_t Nth = 0; Nth < Before.size(); ++Nth) // a page in another language has the same pieces in the same order
			{
				Items.push_back({.Written = Before.at(Nth), .Read = After.at(Nth)});
			}
		};
		Take(Website::MemberOf(*Written.Content, "sections"), Website::MemberOf(*Read.Content, "sections"));
		Frame.bUnlisted = Frame.bUnlisted || (!Items.empty() && !Asked.Query.empty());
		Take(Website::MemberOf(*Written.Site, "footer"), Website::MemberOf(*Read.Site, "footer"));
		return Items.empty() ? Website::FBroughtDrawn() : Website::DrawBrought(Env, Items, *Read.Site, (*Written.Kinds)(), Asked, Frame.PrivatePictures);
	}

	// The page as DrawIn says it, from what is written for whoever reads it.
	Website::FDrawnPage DrawArranged(const FEnv& Env, const Website::FAsked& Asked, const Website::FArranged& Written, Website::FPageFrame Frame)
	{
		const FDocument& Content = *Written.Content;
		const FDocument& Site = *Written.Site;
		const std::string& Language = Asked.Language;
		const std::vector<Website::FLanguage> Languages = Website::LanguagesOf(Site);
		// Who is led on by the language of their browser is so from the page as it was written, and to a translation there is.
		const bool bWelcomes = !Frame.bMissing && !Frame.bForEditor && !Frame.bForPeople && Language.empty() && Website::TextIn(Website::MemberOf(Site, "first_visit")) != Website::FirstVisits.at(1);
		const std::set<std::string, std::less<>> Translated = bWelcomes ? Website::TranslatedInto(Content) : std::set<std::string, std::less<>>(); // untested (always so): asked for every page the answer is the same, only later
		Frame.Path = Website::PathOf({.Language = Language, .Path = Asked.Path});
		for (size_t Nth = 0; Nth < Languages.size() && Languages.size() > 1; ++Nth)
		{
			const Website::FLanguage& One = Languages.at(Nth);
			const std::string Code = Nth == 0 ? std::string() : One.Code; // as addresses say it
			Frame.Languages.push_back({.Code = One.Code, .Name = One.Name, .Address = Website::AddressOf({.Language = Code, .Path = Frame.bMissing ? std::string() : Asked.Path}), .bHere = Code == Language, .bWelcomes = bWelcomes && (Nth == 0 || Translated.contains(One.Code))});
		}
		Frame.Language = Asked.Read;
		Frame.Front = Website::AddressOf({.Language = Language, .Path = {}});
		Frame.Title = Website::TranslatedText(Content, Language, Frame.Title);
		Frame.Description = Website::TranslatedText(Content, Language, Frame.Description);
		Frame.Signs = Website::SignsBrought(Env, Asked);
		const FDocument ContentRead = Website::InLanguage(Content, Language);
		const FDocument SiteRead = Website::InLanguage(Site, Language);
		const Website::FBroughtDrawn Pieces = DrawPieces(Env, Written, {.Content = &ContentRead, .Site = &SiteRead, .Kinds = Written.Kinds}, Asked, Frame);
		Frame.Brought = &Pieces;
		return Website::DrawPage(ContentRead, SiteRead, Frame);
	}

	// The languages pages stand in, each with the code that stands in addresses: none for the first.
	std::vector<Website::FLanguage> LanguagesInAddresses(const FDocument& Site)
	{
		std::vector<Website::FLanguage> Out = Website::LanguagesOf(Site);
		if (Out.empty())
		{
			Out.emplace_back();
		}
		Out.front().Code.clear();
		return Out;
	}

	// Whether a page gets longer in this language than so many bytes.
	bool IsTooLongIn(const Website::FLanguage& Language, const FEnv& Env, const FRecordset& Page, const Website::FArranged& Written, size_t Longest)
	{
		Website::FAsked Asked = Website::AskedOf(Env, *Written.Site, {.Language = Language.Code, .Path = std::string(Page.Get("path").AsStr())}, {});
		Asked.bForEditor = true; // apps are asked with the rights of one
		try
		{
			Website::FPageFrame Frame = Website::FrameOf(Page);
			Frame.Longest = Longest;
			Website::DrawIn(Env, Asked, Written, std::move(Frame));
			return false;
		}
		catch (const Website::FPageTooLong&)
		{
			return true;
		}
	}

	// The published pages that hold most, so many at the most.
	std::vector<st_id> LongestPages(const FRecordset& Pages, size_t Most)
	{
		std::vector<std::pair<size_t, st_id>> Sizes;
		for (const FRecordset&& Page : Base::Search(Pages, FDomain{{.Field = "is_published", .OperatorCode = ST_EQ, .Value = true}})) // speed: reads what every page holds
		{
			Sizes.emplace_back(Page.Get("content").AsStr().size(), Page.Id());
		}
		std::ranges::stable_sort(Sizes, std::greater<>());
		Sizes.resize(std::min(Sizes.size(), Most)); // untested: it only keeps the work small
		std::vector<st_id> Out;
		std::ranges::transform(Sizes, std::back_inserter(Out), &std::pair<size_t, st_id>::second);
		return Out;
	}
} // namespace

Website::FAsked Website::AskedOf(const FEnv& Env, const FDocument& Site, const FPlace& Place, std::string_view Query)
{
	constexpr size_t LongestQuery = 2000; // bytes; a longer one is none
	return {.Path = Place.Path, .Query = std::string(Query.size() <= LongestQuery ? Query : std::string_view()), .Language = Place.Language, .Read = LanguageRead(Site, Place.Language, Env.Lang())};
}

Website::FPageFrame Website::FrameOf(const FRecordset& Page)
{
	return {.Title = std::string(Page.Get("name").AsStr()), .OwnAddress = OwnAddress(Page.Env()), .Description = std::string(Page.Get("description").AsStr()), .Picture = std::string(Page.Get("picture").AsStr()), .bUnlisted = Page.Get("is_unlisted").AsBool()};
}

Website::FDrawnPage Website::DrawIn(const FEnv& Env, const FAsked& Asked, const FArranged& Written, FPageFrame Frame)
{
	if (Frame.bForEditor) // who arranges the website sees every entry and link as it was written
	{
		return DrawArranged(Env, Asked, Written, std::move(Frame));
	}
	const FPrivatePages Private(Env, *Written.Site);
	if (Private.IsEmpty())
	{
		return DrawArranged(Env, Asked, Written, std::move(Frame));
	}
	const FDocument Content = WithWaysIn(*Written.Content, Private);
	const FDocument Site = WithWaysIn(WithoutPrivateEntries(*Written.Site, Private), Private);
	return DrawArranged(Env, Asked, {.Content = &Content, .Site = &Site, .Kinds = Written.Kinds}, std::move(Frame));
}

Website::FDrawnPage Website::MissingPage(const FEnv& Env, const FDocument& Site, FAsked Asked, FKindsAsked& Kinds, size_t Longest)
{
	const FOwnWords Own(Site, Asked.Read);
	const FDocument Content = NoPage(Own, !Asked.Path.empty()); // where the front page itself is missing, a way there would lead back to this
	// review: asked of every address that can be a page's, never whether there is one: what is said here must tell nobody
	std::string Door = IsPagePath(Asked.Path) && IsAnyPrivate(Env) ? AddressOf({.Language = Asked.Language, .Path = Asked.Path}) : std::string();
	Asked.Path = "assets"; // where no page can be
	return DrawIn(Env, Asked, {.Content = &Content, .Site = &Site, .Kinds = &Kinds}, {.Title = Own.TextOf(EOwnWord::NoPage), .Door = std::move(Door), .bMissing = true, .Longest = Longest});
}

void Website::RequireShortPage(const FEnv& Env, const FRecordset& Page, const FDocument& Content)
{
	const FDocument Site = PublishedSite(Env);
	FKindsAsked Kinds(Env);
	const std::vector<FLanguage> Languages = LanguagesInAddresses(Site);
	const auto Where = std::ranges::find_if(Languages, [&](const FLanguage& One)
	{ return IsTooLongIn(One, Env, Page, {.Content = &Content, .Site = &Site, .Kinds = &Kinds}, LongestPage); });
	if (Where == Languages.end())
	{
		return;
	}
	if (Where->Code.empty())
	{
		throw FPageTooLong();
	}
	throw FValidationError(FLocText::Format(LOCTEXT("LongPageIn", "In \"{0}\" this page gets too long to be shown. Take something away from it, or make two pages of it."), Where->Name));
}

// review: a website can have a thousand pages, so what they share is looked at with the fifty that hold most. Pages of apps, and
// those that wait for their moment, are not looked at. One that gets too long all the same is answered with a short page
// (AnswerSite in Website.cpp).
void Website::RequireShortPages(const FEnv& Env, const FDocument& Site)
{
	constexpr size_t MostLookedAt = 50;
	FKindsAsked Kinds(Env);
	for (const FLanguage& One : LanguagesInAddresses(Site))
	{
		try
		{
			MissingPage(Env, Site, AskedOf(Env, Site, {.Language = One.Code, .Path = "assets"}, {}), Kinds, LongestPage); // untested: with the way to the front page it is longer by one button alone
		}
		catch (const FPageTooLong&)
		{
			throw FValidationError(LOCTEXT("LongShared", "The header, the menu or the footer gets too long to be shown. Take something away from it."));
		}
	}
	const FDocument Before = PublishedSite(Env);
	const FRecordset Pages = Env.Sudo()["website.page"];
	for (const st_id Id : LongestPages(Pages, MostLookedAt))
	{
		const FRecordset Page = Pages.Browse({Id});
		const FDocument Content = Studio::Parsed(Page.Get("content").AsStr());
		const FArranged Now{.Content = &Content, .Site = &Before, .Kinds = &Kinds}, With{.Content = &Content, .Site = &Site, .Kinds = &Kinds};
		// What was too long before is no reason to refuse this, unless visitors would not see the page any more that they see now: in
		// each language by itself. One that is new reads now as the first does.
		if (std::ranges::any_of(LanguagesInAddresses(Site), [&](const FLanguage& Language)
		{
			const auto IsLong = [&](const FArranged& Written, size_t Longest)
			{ return IsTooLongIn(Language, Env, Page, Written, Longest); };
			return IsLong(With, LongestPage) && (!IsLong(Now, LongestPage) || (IsLong(With, LongestShown) && !IsLong(Now, LongestShown)));
		}))
		{
			throw FValidationError(FLocText::Format(LOCTEXT("LongWithShared", "With this the page \"{0}\" gets too long to be shown. Take something away from the menu, the footer or the website's own words."), Page.Get("name").AsStr()));
		}
	}
}

#undef LOCTEXT_NAMESPACE
