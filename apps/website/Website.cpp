// The website app as a library Strata mounts: its models, and its addresses. /site is for everybody and is answered as the
// public user, whoever asks, and so is the server's own address once the website is chosen as its front page (Settings);
// /api/website/draw shows an editor a page as it would be.
#include "Addresses.h"
#include "Drawings.h"
#include "EditorSide.h"
#include "FirstPage.h"
#include "Icons.h"
#include "KeptSection.h"
#include "Languages.h"
#include "Messages.h"
#include "Page.h"
#include "Picture.h"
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
	constexpr std::string_view Sending = "; connect-src 'self'"; // a page with a form on it sends it here
	constexpr std::string_view ForGood = "public, max-age=31536000, immutable";

	void AnswerWith(FRouteReply& Reply, int Status, std::string_view ContentType, std::string_view Policy, std::string_view Kept, std::string Body)
	{
		Reply.Status = Status;
		Reply.ContentType = ContentType;
		Reply.Body = std::move(Body);
		Reply.Headers = {{"Content-Security-Policy", std::string(Policy)}, {"X-Frame-Options", "SAMEORIGIN"}, {"Referrer-Policy", "strict-origin-when-cross-origin"}, {"Cache-Control", std::string(Kept)}};
	}

	// Every text on a page is escaped, so what stands in quotes here was written by the renderer.
	void AnswerPage(FRouteReply& Reply, int Status, std::string Html)
	{
		const bool bForms = Strata::HasPart(Html, "<form class=\"form\"");
		AnswerWith(Reply, Status, "text/html; charset=utf-8", std::string(PagePolicy).append(bForms ? Sending : ""), "no-cache", std::move(Html));
	}

	// A reply is JSON where nobody says otherwise.
	void AnswerJson(FRouteReply& Reply, int Status, const Studio::FDocument& Document)
	{
		Reply.Status = Status;
		Reply.Body = Document.dump(-1, ' ', false, Studio::FDocument::error_handler_t::replace);
	}

	void Refuse(FRouteReply& Reply, int Status, const std::string& Message)
	{
		AnswerJson(Reply, Status, {{"error", {{"message", Message}}}});
	}

	// A text whose address says which version of it is meant: kept for good only where that is the one given out. While servers
	// are upgraded one after the other, a page of a newer one asks for its files here as well.
	void AnswerVersioned(FRouteReply& Reply, std::string_view ContentType, std::string_view Version, std::string Text)
	{
		const std::string_view Kept = Version == Website::VersionOf(Text) ? ForGood : "no-cache";
		AnswerWith(Reply, 200, ContentType, Closed, Kept, std::move(Text));
	}

	// What of the website is a file, by what stands behind /site/assets/: false where there is none. `Version`: what stands
	// behind the "?" there.
	bool AnswerAsset(const FEnv& Env, std::string_view Name, std::string_view Version, FRouteReply& Reply)
	{
		constexpr std::string_view Themes = "theme/";
		constexpr std::string_view Style = ".css";
		constexpr std::string_view Drawings = "art/";
		constexpr std::string_view Icons = "icon/";
		constexpr std::string_view Drawing = ".svg";
		constexpr std::string_view Pictures = "picture/";
		Website::FTheme Theme;
		if (Name == "site.css")
		{
			AnswerVersioned(Reply, "text/css; charset=utf-8", Version, std::string(Website::Stylesheet()));
		}
		else if (Name == "site.js")
		{
			AnswerVersioned(Reply, "text/javascript; charset=utf-8", Version, std::string(Website::Script()));
		}
		else if (Name.starts_with(Themes) && Name.ends_with(Style) && Website::ReadTheme(Name.substr(Themes.size(), Name.size() - Themes.size() - Style.size()), Theme))
		{
			AnswerVersioned(Reply, "text/css; charset=utf-8", Version, Website::ThemeStylesheet(Theme));
		}
		else if (Name.starts_with(Icons) && Name.ends_with(Drawing) && Website::IsIcon(Name.substr(Icons.size(), Name.size() - Icons.size() - Drawing.size())))
		{
			const std::string Drawn = Website::DrawIcon(Name.substr(Icons.size(), Name.size() - Icons.size() - Drawing.size()));
			AnswerWith(Reply, 200, "image/svg+xml", Closed, ForGood, R"(<svg xmlns="http://www.w3.org/2000/svg")" + Drawn.substr(std::string_view("<svg").size()));
		}
		else if (Name.starts_with(Drawings) && Name.ends_with(Drawing))
		{
			Name = Name.substr(Drawings.size(), Name.size() - Drawings.size() - Drawing.size());
			const size_t Slash = std::min(Name.find('/'), Name.size() - 1);
			const std::string Drawn = Website::ReadColours(Name.substr(0, Slash), Theme) ? Website::DrawArt(Name.substr(Slash + 1), Theme) : std::string();
			if (Drawn.empty())
			{
				return false;
			}
			AnswerWith(Reply, 200, "image/svg+xml", Closed, ForGood, Drawn);
		}
		else if (Name.starts_with(Pictures))
		{
			Website::FPictureFile File = Website::PictureFile(Env, Name.substr(Pictures.size()));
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

	// The code of the language a page is drawn in, `Language` as DrawIn has it.
	std::string CodeOf(const FEnv& Env, const std::string& Language, const std::vector<Website::FLanguage>& Languages)
	{
		if (!Language.empty())
		{
			return Language;
		}
		return Languages.empty() ? Env.Lang() : Languages.front().Code;
	}

	// A page in one of the languages of the website: `Frame` says what the page is called and where it stands in the first
	// one, `Language` which it is drawn in, none for the first.
	std::string DrawIn(const FEnv& Env, const std::string& Language, const Studio::FDocument& Content, const Studio::FDocument& Site, Website::FPageFrame Frame)
	{
		const std::vector<Website::FLanguage> Languages = Website::LanguagesOf(Site);
		const std::string Path = std::exchange(Frame.Path, Website::PathOf({.Language = Language, .Path = Frame.Path}));
		for (size_t Nth = 0; Nth < Languages.size() && Languages.size() > 1; ++Nth)
		{
			const Website::FLanguage& One = Languages.at(Nth);
			Frame.Languages.push_back({.Code = One.Code, .Name = One.Name, .Address = Website::AddressOf({.Language = Nth == 0 ? std::string() : One.Code, .Path = Frame.bMissing ? std::string() : Path}), .bHere = Nth == 0 ? Language.empty() : One.Code == Language});
		}
		Frame.Language = CodeOf(Env, Language, Languages);
		Frame.Front = Website::AddressOf({.Language = Language, .Path = {}});
		Frame.Title = Website::TranslatedText(Content, Language, Frame.Title);
		Frame.Description = Website::TranslatedText(Content, Language, Frame.Description);
		return Website::DrawPage(Website::InLanguage(Content, Language), Website::InLanguage(Site, Language), Frame);
	}

	// The published page at this address, as the public user finds it.
	std::optional<std::string> PublishedPage(const FEnv& Env, const Studio::FDocument& Site, const Website::FPlace& Place)
	{
		if (!Website::IsPagePath(Place.Path)) // so no text that is no address reaches the search
		{
			return std::nullopt;
		}
		const FRecordset Page = Base::Search(Env["website.page"], FDomain{{.Field = "path", .OperatorCode = ST_EQ, .Value = Place.Path}, {.Field = "is_published", .OperatorCode = ST_EQ, .Value = true}}.Limit(1));
		if (Page.IsEmpty())
		{
			return std::nullopt;
		}
		return DrawIn(Env, Place.Language, Studio::Parsed(Page.Get("content").AsStr()), Site, {.Title = std::string(Page.Get("name").AsStr()), .Path = Place.Path, .OwnAddress = Website::OwnAddress(Env), .Description = std::string(Page.Get("description").AsStr()), .Picture = std::string(Page.Get("picture").AsStr()), .bUnlisted = Page.Get("is_unlisted").AsBool()});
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
			const Website::FTaken Taken = Website::TakeMessage(Env, ReadSent(Request.Body));
			if (Taken.Status != 200)
			{
				Refuse(Reply, Taken.Status, Taken.What);
				return;
			}
			AnswerJson(Reply, 200, {{"thanks", Taken.What}, {"onward", Taken.Onward}});
		}
		catch (const FValidationError& Problem)
		{
			Refuse(Reply, 422, Problem.what());
		}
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
		std::string_view Path = Asked.substr(0, Mark);
		Path.remove_prefix(Path == "/" ? 0U : Site.size()); // the server's own address, where the website is its front page
		Path.remove_prefix(Path.starts_with('/') ? 1U : 0U);
		if (Path.starts_with(Assets) && AnswerAsset(Env, Path.substr(Assets.size()), Asked.substr(std::min(Mark + 1, Asked.size())), Reply))
		{
			return;
		}
		if (std::string Map = Path == "sitemap.xml" ? Website::Sitemap(Env) : std::string(); !Map.empty())
		{
			AnswerWith(Reply, 200, "application/xml; charset=utf-8", Closed, "no-cache", std::move(Map));
			return;
		}
		Path.remove_suffix(Path.ends_with('/') ? 1U : 0U);
		// review: read and built anew for each request without a login, a missing page's too: measure it at the largest size allowed
		const Studio::FDocument Shared = Website::PublishedSite(Env);
		const Website::FPlace Place = Website::PlaceOf(Shared, Path);
		std::optional<std::string> Page = PublishedPage(Env, Shared, Place);
		if (std::string Onward = Page || !Website::IsPagePath(Place.Path) ? std::string() : Website::ForwardedFrom(Env, Place); !Onward.empty())
		{
			AnswerWith(Reply, 301, "text/plain; charset=utf-8", Closed, "no-cache", "");
			Reply.Headers.emplace_back("Location", std::move(Onward));
			return;
		}
		const int Status = Page ? 200 : 404;
		AnswerPage(Reply, Status, Page ? std::move(*Page) : DrawIn(Env, Place.Language, Website::NoPage(), Shared, {.Title = LOCTEXT("NoPage", "There is no page here").ToString(), .Path = "assets", .bMissing = true}));
	}

	// What a page can be drawn and written with, for the editor to offer: signs, pictures of ours, and letters.
	void AnswerKit(FRouteReply& Reply)
	{
		Studio::FDocument Fonts = Studio::FDocument::array();
		for (const Website::FLetters& Letters : Website::Fonts)
		{
			Fonts.push_back({Letters.Key, Letters.Family});
		}
		AnswerJson(Reply, 200, {{"icons", Website::IconNames()}, {"pictures", Website::DrawingNames()}, {"fonts", std::move(Fonts)}});
	}

	constexpr size_t MostToDraw = (2 * Studio::LongestContent) + 1000; // a page, what all pages share, and which page it is

	// What an editor is working on, as everybody would see it: a page, and what all pages share, as published where the
	// editor did not touch it. Nothing is kept.
	void AnswerDraw(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		const Studio::FDocument Asked = Studio::Received(Request.Body, MostToDraw);
		const Studio::FDocument& Page = Website::MemberOf(Asked, "page");
		const int64_t Id = Page.is_number_integer() ? Page.get<int64_t>() : 0;
		Cast<FWebsitePageVersion>(Env["website.page.version"]).RequireEditor(Id);
		const Studio::FDocument& Content = Website::MemberOf(Asked, "content");
		Website::RequireContent(Content);
		const Studio::FDocument& Drafted = Website::MemberOf(Asked, "site");
		if (!Drafted.is_null())
		{
			Website::RequireSite(Drafted);
		}
		const std::string Language(Website::TextIn(Website::MemberOf(Asked, "language")));
		if (!Language.empty() && !Website::IsPlainId(Language))
		{ // it is written into every link of the page
			throw FValidationError(LOCTEXT("NoLanguage", "There is no such language."));
		}
		const FRecordset Record = Env["website.page"].Browse({Id});
		const Studio::FDocument Site = Drafted.is_null() ? Website::PublishedSite(Env) : Drafted;
		const std::string Name(Record.Get("name").AsStr());
		Studio::FDocument Out{{"html", DrawIn(Env, Language, Content, Site, {.Title = Name, .Path = std::string(Record.Get("path").AsStr()), .bForEditor = true})}};
		if (!Language.empty())
		{
			std::vector<std::string> OfPage = Website::WordsOf(Content);
			const std::string Description(Record.Get("description").AsStr());
			for (const std::string& Own : {Description, Name})
			{
				if (!Own.empty() && std::ranges::find(OfPage, Own) == OfPage.end())
				{
					OfPage.emplace(OfPage.begin(), Own);
				}
			}
			Out["words"] = {{"page", std::move(OfPage)}, {"shared", Website::WordsOf(Site)}};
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
} // namespace

STRATA_APP()
{
	App.Register<FWebsitePage, FWebsite, FWebsitePicture, FWebsiteForward, FWebsiteKeptSection, FWebsiteMessage, FWebsitePageVersion, FWebsiteVersion, FWebsiteSide>();
	App.Route(Website::EditorPrefix, ST_ROUTE_PUBLIC, [](FEnv, const FRouteRequest& Request, FRouteReply& Reply)
	{ Studio::AnswerFile(WebsiteEditorFiles(), Website::EditorPrefix, Request, Reply); });
	// Before the pages, whose address covers it, and where none of them can be. Ten forms in ten minutes from one sender.
	App.PublicRoute("/site/assets/send", FPublicRoute().AtMost(10, 600), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ Request.Method == "POST" ? AnswerSend(Env, Request, Reply) : AnswerSite(Env, Request, Reply); });
	App.PublicRoute("/site", FPublicRoute().AnswersFrontPage(), [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ AnswerSite(Env, Request, Reply); });
	App.Route("/robots.txt", ST_ROUTE_PUBLIC, [](FEnv Env, const FRouteRequest&, FRouteReply& Reply)
	{ AnswerWith(Reply, 200, "text/plain; charset=utf-8", Closed, "no-cache", Website::Robots(Env)); });
	App.Route("/api/website/kit", ST_ROUTE_USER, [](FEnv, const FRouteRequest&, FRouteReply& Reply)
	{ AnswerKit(Reply); });
	App.Route("/api/website/draw", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		if (Request.Method != "POST")
		{
			Refuse(Reply, 405, LOCTEXT("OnlyPost", "What to draw is sent with POST.").ToString());
			return;
		}
		try
		{
			AnswerDraw(Env, Request, Reply);
		}
		catch (const FFault&) // a mistake of ours, not a refusal: the host says so
		{
			throw;
		}
		catch (const FError& Problem)
		{
			Refuse(Reply, StatusOf(Problem), Problem.what());
		}
	});
}

#undef LOCTEXT_NAMESPACE
