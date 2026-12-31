// The website app as a library Strata mounts: its models, and its addresses. /site is for everybody and is answered as the
// public user, whoever asks, and so is the server's own address once the website is chosen as its front page (Settings);
// /api/website/draw shows an editor a page as it would be, and /api/website/pasted looks at one with something pasted in it.
#include "Addresses.h"
#include "Brought.h"
#include "Drawings.h"
#include "Drawn.h"
#include "EditorSide.h"
#include "Figures.h"
#include "IconTable.h"
#include "Icons.h"
#include "KeptSection.h"
#include "Languages.h"
#include "Messages.h"
#include "OwnWords.h"
#include "Page.h"
#include "PageDrawing.h"
#include "Part.h"
#include "Pasted.h"
#include "Picture.h"
#include "Removal.h"
#include "Render.h"
#include "Script.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"
#include "Stylesheet.h"
#include "studio/Documents.h"
#include "studio/Editor.h"
#include "website/Content.h"
#include "website/Theme.h"

#include <Strata/Base.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;

namespace
{
	// A page loads what this server has, and runs the website's own script and no other. What is no page loads and runs nothing.
	constexpr std::string_view Closed = "default-src 'none'; style-src 'self'; base-uri 'none'; frame-ancestors 'self'";
	constexpr std::string_view PagePolicy = "default-src 'none'; img-src 'self'; style-src 'self'; font-src 'self'; script-src 'self'; form-action 'self'; base-uri 'none'; frame-ancestors 'self'";
	constexpr std::string_view Sending = "; connect-src 'self'"; // a page that sends or fetches something later on does it here
	constexpr std::string_view ForGood = "public, max-age=31536000, immutable";

	void AnswerWith(FRouteReply& Reply, int Status, std::string_view ContentType, std::string_view Policy, std::string_view Kept, std::string Body)
	{
		Reply.Status = Status;
		Reply.ContentType = ContentType;
		Reply.Body = std::move(Body);
		Reply.Headers = {{"Content-Security-Policy", std::string(Policy)}, {"X-Frame-Options", "SAMEORIGIN"}, {"Referrer-Policy", "strict-origin-when-cross-origin"}, {"Cache-Control", std::string(Kept)}};
	}

	struct FAnswer
	{
		Website::FDrawnPage Page;
		bool bPrivate = false; // whether nobody may keep it, as it is one visitor's own
	};
	void AnswerPage(FRouteReply& Reply, int Status, FAnswer Answer)
	{
		AnswerWith(Reply, Status, "text/html; charset=utf-8", std::string(PagePolicy).append(Answer.Page.bAsks ? Sending : ""), Answer.bPrivate ? "no-store" : "no-cache", std::move(Answer.Page.Html));
	}

	// Instead of a page that is longer than one may be: what apps show on it can have grown since it was published.
	void AnswerTooLong(FRouteReply& Reply)
	{
		const std::string Said = Studio::Escaped(LOCTEXT("NotShownNow", "This page cannot be shown at the moment.").ToString());
		AnswerWith(Reply, 503, "text/html; charset=utf-8", Closed, "no-cache", std::format(R"(<!doctype html>
<html><head><meta charset="utf-8"><title>{0}</title></head><body><h1>{0}</h1></body></html>
)",
		                                                                                   Said));
	}

	void LeadOn(FRouteReply& Reply, int Status, std::string Onward)
	{
		AnswerWith(Reply, Status, "text/plain; charset=utf-8", Closed, "no-cache", "");
		Reply.Headers.emplace_back("Location", std::move(Onward));
	}

	// A reply is JSON where nobody says otherwise.
	void AnswerJson(FRouteReply& Reply, int Status, const Studio::FDocument& Document)
	{
		Reply.Status = Status;
		Reply.Body = Website::Written(Document);
	}

	void Refuse(FRouteReply& Reply, int Status, const std::string& Message)
	{
		AnswerJson(Reply, Status, {{"error", {{"message", Message}}}});
	}

	// What stands between these two in a name, which have no letter in common; empty for a name that is made otherwise.
	std::string_view Between(std::string_view Start, std::string_view Name, std::string_view End)
	{
		return Name.starts_with(Start) && Name.ends_with(End) ? Name.substr(Start.size(), Name.size() - Start.size() - End.size()) : std::string_view();
	}

	// A sign or a shape, which stands inside a page, as a file of its own: the editor shows it on a button.
	std::string SignInFile(std::string_view Name)
	{
		const std::string Drawn = Website::DrawIcon(Between("icon/", Name, ".svg")) + Website::DrawFigure(Between("figure/", Name, ".svg"));
		return Drawn.empty() ? Drawn : R"(<svg xmlns="http://www.w3.org/2000/svg")" + Drawn.substr(std::string_view("<svg").size());
	}

	// How long a file may be kept whose address says which version it is: for good only where that is the one given out. While
	// servers are upgraded one after the other, a page of a newer one asks for its files here as well.
	constexpr std::string_view KeptAs(std::string_view Asked, std::string_view Given) noexcept
	{
		return Asked == Given ? ForGood : "no-cache";
	}

	// What of the website is a file, by what stands behind /site/assets/: false where there is none. `Version`: what stands
	// behind the "?" there.
	bool AnswerAsset(const FEnv& Env, std::string_view Name, std::string_view Version, FRouteReply& Reply)
	{
		constexpr std::string_view Pictures = "picture/";
		Website::FTheme Theme;
		if (Name == "site.css")
		{
			AnswerWith(Reply, 200, "text/css; charset=utf-8", Closed, KeptAs(Version, Website::VersionOf(Website::Stylesheet())), std::string(Website::Stylesheet()));
		}
		else if (Name == "site.js")
		{
			AnswerWith(Reply, 200, "text/javascript; charset=utf-8", Closed, KeptAs(Version, Website::VersionOf(Website::Script())), std::string(Website::Script()));
		}
		else if (std::string Look = Name == "part.css" ? Website::LookBrought(Env) : std::string(); !Look.empty())
		{
			// An app that failed just now is missing in it, and a browser must not keep that under the address of the whole.
			const std::string_view Kept = KeptAs(Version, Website::VersionOf(Look));
			AnswerWith(Reply, 200, "text/css; charset=utf-8", Closed, Kept, std::move(Look));
		}
		else if (Website::ReadTheme(Between("theme/", Name, ".css"), Theme))
		{
			AnswerWith(Reply, 200, "text/css; charset=utf-8", Closed, KeptAs(Version, Website::VersionOfThemes()), Website::ThemeStylesheet(Theme));
		}
		else if (std::string Sign = SignInFile(Name); !Sign.empty())
		{
			AnswerWith(Reply, 200, "image/svg+xml", Closed, ForGood, std::move(Sign));
		}
		else if (const std::string_view Coloured = Between("art/", Name, ".svg"); !Coloured.empty())
		{
			const size_t Slash = std::min(Coloured.find('/'), Coloured.size() - 1);
			const std::string Drawn = Website::ReadColours(Coloured.substr(0, Slash), Theme) ? Website::DrawArt(Coloured.substr(Slash + 1), Theme) : std::string();
			if (Drawn.empty())
			{
				return false;
			}
			AnswerWith(Reply, 200, "image/svg+xml", Closed, ForGood, Drawn);
		}
		else if (Name.starts_with(Pictures))
		{
			const std::string_view Key = Name.substr(Pictures.size());
			Website::FPictureFile File = Website::PictureFile(Env, Key);
			if (File.Bytes.empty())
			{
				File = Website::PictureBrought(Env, Key);
			}
			if (File.Bytes.empty())
			{
				return false;
			}
			AnswerWith(Reply, 200, File.ContentType, Closed, ForGood, std::move(File.Bytes));
		}
		else
		{
			return false;
		}
		return true;
	}

	// The published page at this address, drawn.
	std::optional<FAnswer> PublishedPage(const FEnv& Env, const Studio::FDocument& Site, const Website::FAsked& Asked, Website::FKindsAsked& Kinds)
	{
		const FRecordset Page = Website::PublishedAt(Env, Asked.Path);
		if (Page.IsEmpty())
		{
			return std::nullopt;
		}
		const Studio::FDocument Content = Studio::Parsed(Page.Get("content").AsStr());
		return FAnswer{.Page = Website::DrawIn(Env, Asked, {.Content = &Content, .Site = &Site, .Kinds = &Kinds}, Website::FrameOf(Page))};
	}

	// The page of an app at this address, answered; false where there is none.
	bool AnswerBrought(const FEnv& Env, const Studio::FDocument& Site, const Website::FAsked& Asked, Website::FKindsAsked& Kinds, FRouteReply& Reply)
	{
		std::optional<Website::FBroughtPage> Page = Website::PageBrought(Env, Asked, Kinds);
		if (!Page)
		{
			return false;
		}
		if (!Page->Onward.empty())
		{
			LeadOn(Reply, 302, std::move(Page->Onward));
			return true;
		}
		AnswerPage(Reply, 200, {.Page = Website::DrawIn(Env, Asked, {.Content = &Page->Content, .Site = &Site, .Kinds = &Kinds}, {.Title = Page->Title, .OwnAddress = Website::OwnAddress(Env), .Description = Page->Description, .Picture = Page->Picture, .bUnlisted = Page->bUnlisted || Page->bPrivate}), .bPrivate = Page->bPrivate});
		return true;
	}

	// What a visitor's browser sent. What cannot be read is their mistake; any other failure while it is taken is one of ours.
	Studio::FDocument ReadSent(const std::string& Body)
	{
		try
		{
			return Studio::Received(Body);
		}
		catch (const FError& Problem)
		{
			throw FValidationError(Problem.what());
		}
	}

	// Takes what a visitor filled in. Who sends it may be anybody, so a refusal says no more than what is wrong with it.
	void AnswerSend(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		try
		{
			const Studio::FDocument Sent = ReadSent(Request.Body);
			const Website::FTaken Taken = Sent.is_object() && Sent.contains("to") ? Website::TakeBrought(Env, Sent) : Website::TakeMessage(Env, Sent);
			if (Taken.Status != 200)
			{
				Refuse(Reply, Taken.Status, Taken.What);
				return;
			}
			AnswerJson(Reply, 200, {{"thanks", Taken.What}, {"onward", Taken.Onward}});
		}
		catch (const Website::FAnswerRefused& Problem) // the page then shows which question it was
		{
			AnswerJson(Reply, 422, {{"error", {{"message", Problem.what()}, {"question", Problem.Question}}}});
		}
		catch (const FValidationError& Problem)
		{
			Refuse(Reply, 422, Problem.what());
		}
	}

	// A piece drawn from the list a visitor's browser keeps.
	void AnswerPart(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		try
		{
			const std::optional<std::string> Html = Website::DrawFromKept(Env, ReadSent(Request.Body));
			if (!Html)
			{
				Refuse(Reply, 404, LOCTEXT("NoPart", "There is no such piece.").ToString());
				return;
			}
			AnswerJson(Reply, 200, {{"html", *Html}});
		}
		catch (const FValidationError& Problem)
		{
			Refuse(Reply, 422, Problem.what());
		}
	}

	// What stands at an address behind /site/: the published page, else one of an app, else the way to where the page that
	// was there is now, else that there is none.
	void AnswerAt(const FEnv& Env, std::string_view Path, std::string_view Query, FRouteReply& Reply)
	{
		// review: read and built anew for each request without a login, a missing page's too: measure it at the largest size allowed
		const Studio::FDocument Site = Website::PublishedSite(Env);
		const Website::FPlace Place = Website::PlaceOf(Site, Path);
		const Website::FAsked Asked = Website::AskedOf(Env, Site, Place, Query);
		Website::FKindsAsked Kinds(Env);
		if (std::optional<FAnswer> Page = PublishedPage(Env, Site, Asked, Kinds))
		{
			AnswerPage(Reply, 200, std::move(*Page));
			return;
		}
		if (AnswerBrought(Env, Site, Asked, Kinds, Reply))
		{
			return;
		}
		if (std::string Onward = Website::IsPagePath(Place.Path) ? Website::ForwardedFrom(Env, Place) : std::string(); !Onward.empty())
		{
			LeadOn(Reply, 301, std::move(Onward));
			return;
		}
		AnswerPage(Reply, 404, {.Page = Website::MissingPage(Env, Site, Asked, Kinds)});
	}

	void AnswerSite(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		constexpr std::string_view Site = "/site";
		constexpr std::string_view Assets = "assets/";
		if (Request.Method != "GET" && Request.Method != "HEAD")
		{
			Refuse(Reply, 405, LOCTEXT("OnlyRead", "A page is only read here.").ToString());
			return;
		}
		const std::string_view Asked = Request.Path;
		const size_t Mark = std::min(Asked.find('?'), Asked.size());
		const std::string_view Query = Asked.substr(std::min(Mark + 1, Asked.size()));
		std::string_view Path = Asked.substr(0, Mark);
		Path.remove_prefix(Path == "/" ? 0U : Site.size()); // the server's own address, where the website is its front page
		Path.remove_prefix(Path.starts_with('/') ? 1U : 0U);
		if (Path.starts_with(Assets) && AnswerAsset(Env, Path.substr(Assets.size()), Query, Reply))
		{
			return;
		}
		if (std::string Map = Path == "sitemap.xml" ? Website::Sitemap(Env) : std::string(); !Map.empty())
		{
			AnswerWith(Reply, 200, "application/xml; charset=utf-8", Closed, "no-cache", std::move(Map));
			return;
		}
		Path.remove_suffix(Path.ends_with('/') ? 1U : 0U);
		try
		{
			AnswerAt(Env, Path, Query, Reply);
		}
		catch (const Website::FPageTooLong&)
		{
			AnswerTooLong(Reply);
		}
	}

	// What a page can be drawn and written with, for the editor to offer: signs, pictures of ours, letters, the website's
	// own words in each language it brings, and what other apps bring. Those are told to editors alone: which apps there are
	// is nobody else's business.
	void AnswerKit(const FEnv& Env, FRouteReply& Reply)
	{
		constexpr size_t MostAddresses = 2000; // that are offered for a link; any other can be typed
		Website::RequireEditorRole(Env);
		Studio::FDocument Fonts = Studio::FDocument::array();
		for (const Website::FLetters& Letters : Website::Fonts)
		{
			Fonts.push_back({Letters.Key, Letters.Family});
		}
		std::vector<std::string> Addresses = Website::AddressesBrought(Env);
		Addresses.resize(std::min(Addresses.size(), MostAddresses)); // untested: it only keeps the answer small
		Studio::FDocument Lines = Studio::FDocument::object();       // of each sign: the panel draws them itself, and asks for no file of any
		for (const Website::FSign& Sign : Website::Signs)
		{
			Lines.emplace(Sign.Name, Sign.Line);
		}
		AnswerJson(Reply, 200, {{"icons", Website::IconNames()}, {"icon_lines", std::move(Lines)}, {"pictures", Website::DrawingNames()}, {"fonts", std::move(Fonts)}, {"own_words", Website::OwnWordsKnown()}, {"parts", Website::KitBrought(Website::KindsBrought(Env))}, {"addresses", std::move(Addresses)}});
	}

	// The page as its editor sees it. In the place of one that is too long stands why, between a header and a footer to pick: so
	// it can still be opened, and something be taken away from it.
	std::string DrawForEditor(const FEnv& Env, const Website::FAsked& Where, const Website::FArranged& Written, const std::string& Name)
	{
		try
		{
			return Website::DrawIn(Env, Where, Written, {.Title = Name, .bForEditor = true}).Html;
		}
		catch (const Website::FPageTooLong& Problem)
		{
			Studio::FDocument Section = Studio::FDocument::object();
			Studio::FDocument Content = Section;
			Studio::FDocument Site = Section;
			Section["items"] = Studio::FDocument::array({{{"type", "title"}, {"size", "mid"}, {"col", 1}, {"span", Website::Columns}, {"row", 1}, {"rows", 1}, {"text", Studio::FDocument::array({{{"t", Problem.what()}}})}}});
			Content["sections"] = Studio::FDocument::array({Section});
			Site["theme"] = Website::MemberOf(*Written.Site, "theme");
			return Website::DrawPage(Content, Site, {.Title = Name, .Language = Where.Read, .bForEditor = true}).Html;
		}
	}

	constexpr size_t MostToDraw = (2 * Studio::LongestContent) + 1000; // a page, what all pages share, and which page it is

	// The page an editor has drawn, by what it says of itself.
	struct FDrawnFor
	{
		std::string Name, Path, Description;
		bool bIsThere = false; // whether it is a page of this website, and not one that is only thought of
	};

	// Which page is to be drawn, once the caller may arrange it. "page": 0 with a "name" is one that is not made yet, for whoever may make
	// one: it is told nothing, as all that is drawn is what they sent. The number has to be there, or a page would be drawn that nobody
	// asked for where it was forgotten.
	FDrawnFor RequireDrawable(const FEnv& Env, const Studio::FDocument& Asked)
	{
		const Studio::FDocument& Page = Website::MemberOf(Asked, "page");
		const int64_t Id = Page.is_number_integer() ? Page.get<int64_t>() : 0;
		if (Id == 0 && Page.is_number_integer())
		{
			Env["website.page"].CheckAccess(EPerm::Create);
			std::string Name(Website::TextIn(Website::MemberOf(Asked, "name")));
			Website::RequirePageName(Name);
			return {.Name = std::move(Name), .Path = {}, .Description = {}};
		}
		Cast<FWebsitePageVersion>(Env["website.page.version"]).RequireEditor(Id);
		const FRecordset Record = Env["website.page"].Browse({Id});
		return {.Name = std::string(Record.Get("name").AsStr()), .Path = std::string(Record.Get("path").AsStr()), .Description = std::string(Record.Get("description").AsStr()), .bIsThere = true};
	}

	// What of a page can be translated: what it is called and is about first, as the panel lists it.
	std::vector<std::string> WordsToTranslate(const FDrawnFor& Page, const Studio::FDocument& Content)
	{
		std::vector<std::string> Out = Website::WordsOf(Content);
		for (const std::string& Own : {Page.Description, Page.Name})
		{
			if (!Own.empty() && std::ranges::find(Out, Own) == Out.end())
			{
				Out.emplace(Out.begin(), Own);
			}
		}
		return Out;
	}

	// What an editor is working on, as it would look to everybody: a page, and what all pages share, as published where the
	// editor did not touch it. Nothing is kept. What apps bring is drawn with the rights of the editor, not those of a visitor:
	// an app leaves out by itself what is not published (Part.h, "editor").
	// review: nothing but the word of each app keeps the editor from seeing a record here that no visitor will see.
	void AnswerDraw(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		Website::RequireEditorRole(Env); // before anything is read
		const Studio::FDocument Asked = Studio::Received(Request.Body, MostToDraw);
		const FDrawnFor Page = RequireDrawable(Env, Asked);
		const Studio::FDocument& Content = Website::MemberOf(Asked, "content");
		Website::FKindsAsked Kinds(Env);
		Website::RequireContent(Content, Kinds());
		const Studio::FDocument& Drafted = Website::MemberOf(Asked, "site");
		if (!Drafted.is_null())
		{
			Website::RequireSite(Drafted, Kinds());
		}
		const std::string Language(Website::TextIn(Website::MemberOf(Asked, "language")));
		if (!Language.empty() && !Website::IsPlainId(Language))
		{ // it is written into every link of the page
			throw FValidationError(LOCTEXT("NoLanguage", "There is no such language."));
		}
		const Studio::FDocument Site = Drafted.is_null() ? Website::PublishedSite(Env) : Drafted;
		Website::FAsked Where = Website::AskedOf(Env, Site, {.Language = Language, .Path = Page.Path}, {});
		Where.bForEditor = true;
		Studio::FDocument Out{{"html", DrawForEditor(Env, Where, {.Content = &Content, .Site = &Site, .Kinds = &Kinds}, Page.Name)}};
		// The page hides one of an app, which the editor says. One that is not made yet has no address to do so at.
		Out["covers"] = Page.bIsThere && Website::PageBrought(Env, Where, Kinds).has_value();
		Studio::FDocument Unreadable = Studio::FDocument::object(); // which colours the editor says are none for this ground
		for (const auto& [Ground, Tint] : Website::UnreadableTints(Website::ThemeFrom(Website::MemberOf(Site, "theme"))))
		{
			Unreadable[std::string_view(Ground)].push_back(Tint);
		}
		Out["unreadable"] = std::move(Unreadable);
		if (!Language.empty())
		{
			Out["words"] = {{"page", WordsToTranslate(Page, Content)}, {"shared", Website::WordsOf(Site)}};
		}
		AnswerJson(Reply, 200, Out);
	}

	int StatusOf(const FError& Problem) noexcept
	{
		if (dynamic_cast<const FAccessError*>(&Problem) != nullptr)
		{
			return 403;
		}
		return (dynamic_cast<const FMissingError*>(&Problem) != nullptr) ? 404 : 422;
	}

	// Answers an editor, a refusal in words they can read.
	template <class WorkType>
	void AnswerOrRefuse(FRouteReply& Reply, const WorkType& Work)
	{
		try
		{
			Work();
		}
		catch (const FFault&) // a mistake of ours, not a refusal: the host says so
		{
			throw;
		}
		catch (const FError& Problem)
		{
			Refuse(Reply, StatusOf(Problem), Problem.what());
		}
	}

	// The same for what an editor sends to be looked at, which may be long: with POST alone.
	template <class WorkType>
	void AnswerSentWork(const FRouteRequest& Request, FRouteReply& Reply, const WorkType& Work)
	{
		if (Request.Method != "POST")
		{
			Refuse(Reply, 405, LOCTEXT("OnlyPost", "This is sent with POST.").ToString());
			return;
		}
		AnswerOrRefuse(Reply, Work);
	}
} // namespace

STRATA_APP()
{
	App.Register<FWebsitePart, FWebsitePage, FWebsite, FWebsitePicture, FWebsiteForward, FWebsiteKeptSection, FWebsiteTemplate, FWebsiteMessage, FWebsiteRemoval, FWebsitePageVersion, FWebsiteVersion, FWebsiteSide>();
	App.Route(Website::EditorPrefix, ST_ROUTE_PUBLIC, [](FEnv, const FRouteRequest& Request, FRouteReply& Reply)
	{ Studio::AnswerFile(WebsiteEditorFiles(), Website::EditorPrefix, Request, Reply); });
	// Before the pages, whose address covers it, and where none of them can be. Ten forms in ten minutes from one sender.
	App.PublicRoute("/site/assets/send", FPublicRoute().AtMost(10, 600), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ Request.Method == "POST" ? AnswerSend(Env, Request, Reply) : AnswerSite(Env, Request, Reply); });
	// A visitor who changes a list asks for each piece of it again, and a whole office can be one sender.
	App.PublicRoute("/site/assets/part", FPublicRoute().AtMost(300, 600), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ Request.Method == "POST" ? AnswerPart(Env, Request, Reply) : AnswerSite(Env, Request, Reply); });
	App.PublicRoute("/site", FPublicRoute().AnswersFrontPage(), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ AnswerSite(Env, Request, Reply); });
	App.Route("/robots.txt", ST_ROUTE_PUBLIC, [](FEnv Env, const FRouteRequest&, FRouteReply& Reply)
	{ AnswerWith(Reply, 200, "text/plain; charset=utf-8", Closed, "no-cache", Website::Robots(Env)); });
	App.Route("/api/website/kit", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest&, FRouteReply& Reply)
	{
		AnswerOrRefuse(Reply, [&]
		{ AnswerKit(Env, Reply); });
	});
	App.Route("/api/website/draw", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		AnswerSentWork(Request, Reply, [&]
		{ AnswerDraw(Env, Request, Reply); });
	});
	App.Route("/api/website/pasted", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		AnswerSentWork(Request, Reply, [&]
		{
			Website::RequirePasted(Env, Request.Body);
			AnswerJson(Reply, 200, Studio::FDocument::object());
		});
	});
}

#undef LOCTEXT_NAMESPACE
