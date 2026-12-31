// The website app as a library Strata mounts: its models, and its addresses. /site is for everybody and is answered as the
// public user, whoever asks, and so is the server's own address once the website is chosen as its front page (Settings);
// /api/website/draw shows an editor a page as it would be, and /api/website/pasted looks at one with something pasted in it. Pages
// that are for some people alone are given to them under /api/website/page (OpeningRoutes.h).
#include "Addresses.h"
#include "Answers.h"
#include "Brought.h"
#include "Drawings.h"
#include "EditorSide.h"
#include "Figures.h"
#include "IconTable.h"
#include "Icons.h"
#include "KeptSection.h"
#include "Languages.h"
#include "MessageKeeping.h"
#include "MessageNotices.h"
#include "Messages.h"
#include "OpeningRoutes.h"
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
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Website"

using namespace Strata;

namespace
{
	using Website::AnswerJson;
	using Website::AnswerPage;
	using Website::AnswerTaking;
	using Website::AnswerWith;
	using Website::Closed;
	using Website::FAnswer;
	using Website::Refuse;

	constexpr std::string_view ForGood = "public, max-age=31536000, immutable";

	void LeadOn(FRouteReply& Reply, int Status, std::string Onward)
	{
		AnswerWith(Reply, Status, "text/plain; charset=utf-8", Closed, "no-cache", "");
		Reply.Headers.emplace_back("Location", std::move(Onward));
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

	// Takes what a visitor filled in. Who sends it may be anybody.
	void AnswerSend(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		AnswerTaking(Request, Reply, [&](const Studio::FDocument& Sent)
		{ return Sent.is_object() && Sent.contains("to") ? Website::TakeBrought(Env, Sent) : Website::TakeMessage(Env, Sent, Website::ESender::Visitor); });
	}

	// A piece drawn from the list a visitor's browser keeps.
	void AnswerPart(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		try
		{
			const std::optional<std::string> Html = Website::DrawFromKept(Env, Website::ReadSent(Request.Body));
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
		constexpr std::string_view Assets = "assets/";
		if (!Website::IsOnlyRead(Request, Reply))
		{
			return;
		}
		auto [Path, Query] = Website::AddressBehind(Request.Path, "/site");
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
			Website::AnswerTooLong(Reply);
		}
	}

	// What a page can be drawn and written with, for the editor to offer: signs, pictures of ours, letters, the website's
	// own words in each language it brings, what other apps bring, and whether letters can be sent. That is told to editors alone:
	// which apps there are is nobody else's business.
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
		Studio::FDocument Kit{{"icons", Website::IconNames()}, {"icon_lines", std::move(Lines)}, {"pictures", Website::DrawingNames()}, {"fonts", std::move(Fonts)}, {"own_words", Website::OwnWordsKnown()}, {"parts", Website::KitBrought(Website::KindsBrought(Env))}, {"addresses", std::move(Addresses)}, {"letters", Website::CanSendLetters(Env)}};
		// review: which roles there are is told only to who manages access rights; for others there is no such member at all
		if (Env.HasGroup("base.group_erp_manager"))
		{
			Kit.emplace("roles", Website::RolesToChoose(Env));
		}
		AnswerJson(Reply, 200, Kit);
	}

	// The page as its editor sees it. In the place of one that is too long stands why, between a header and a footer to pick: so
	// it can still be opened, and something be taken away from it.
	std::string DrawForEditor(const FEnv& Env, const Website::FAsked& Where, const Website::FArranged& Written, const std::string& Name)
	{
		std::set<std::string, std::less<>> Pictures = Website::PicturesOn(*Written.Content);
		Pictures.merge(Website::PicturesOn(*Written.Site));
		try
		{
			return Website::DrawIn(Env, Where, Written, {.Title = Name, .bForEditor = true, .PrivatePictures = {.Address = std::string(Website::OpenedPictureRoute).append("/0/"), .Keys = Website::PrivateKeysAmong(Env, Pictures)}}).Html;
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
		std::string Name{}, Path{}, Description{};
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
			return {.Name = std::move(Name)};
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
	App.Register<FWebsitePart, FWebsitePage, FWebsite, FWebsitePicture, FWebsiteForward, FWebsiteKeptSection, FWebsiteTemplate, FWebsiteMessage, FWebsiteMessageKeeping, FWebsiteRemoval, FWebsitePageVersion, FWebsiteVersion, FWebsiteSide>();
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
	App.Route(Website::OpenedPageRoute, ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ Website::AnswerOpenedPage(Env, Request, Reply); });
	App.Route(Website::OpenedPictureRoute, ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ Website::AnswerOpenedPicture(Env, Request, Reply); });
	App.Route(Website::PersonSendRoute, ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		AnswerSentWork(Request, Reply, [&]
		{ Website::AnswerSentByPerson(Env, Request, Reply); });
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
