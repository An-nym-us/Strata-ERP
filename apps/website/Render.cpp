// A page of the website as HTML, from its content and what all pages share (Render.h). How it looks is the stylesheet's
// (Stylesheet.cpp): there is no style in what is written here, only classes, and no script but the website's own.
#include "Render.h"
#include "Drawings.h"
#include "Languages.h"
#include "Markup.h"
#include "OpeningRoutes.h"
#include "Script.h"
#include "Strata/Sdk.h"
#include "Stylesheet.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/OwnWords.h"
#include "website/Pieces.h"
#include "website/Theme.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using Studio::Escaped;
using Studio::FDocument;

Website::FPageTooLong::FPageTooLong()
	: FValidationError(NSLOCTEXT("Website", "LongPage", "This page gets too long to be shown. Take something away from it, or make two pages of it."))
{
}

const char* Website::FPageTooLong::what() const noexcept
{
	return FValidationError::what();
}

namespace
{
	std::string LinesOf(std::string_view Text)
	{
		std::string Out;
		for (const char Letter : Escaped(Text))
		{
			Out += Letter == '\n' ? std::string("<br>") : std::string(1, Letter);
		}
		return Out;
	}

	// One run of words with its looks. A size and a colour are outermost, so that the line under a link has the colour of its words.
	std::string DrawRun(const FDocument& Run, const Website::FDrawing& On)
	{
		std::string Words = LinesOf(Website::TextAt(Run, "t"));
		for (const auto& [Key, Tag] : {std::pair{"m", "mark"}, std::pair{"i", "em"}, std::pair{"b", "strong"}, std::pair{"s", "s"}, std::pair{"u", "u"}})
		{
			if (Website::FlagAt(Run, Key))
			{
				Words = std::format("<{0}>{1}</{0}>", Tag, Words);
			}
		}
		if (const std::string Link = Website::LinkOf(Run); !Link.empty())
		{
			Words = std::format("<a{}>{}{}</a>", Link, Words, Website::NewTabNote(Run, On));
		}
		const std::string_view Size = Website::ChoiceAt(Run, "size", Website::WordSteps);
		const std::string_view Colour = Website::ChoiceAt(Run, "colour", Website::WordColours);
		std::string Classes = Size.empty() ? std::string() : std::format("words-{}", Size);
		if (!Colour.empty())
		{
			Classes += std::format("{}in-{}", Classes.empty() ? "" : " ", Colour);
		}
		return Classes.empty() ? Words : std::format(R"(<span class="{}">{}</span>)", Classes, Words);
	}

	// The list a line with this beginning stands in, "" for words.
	std::string_view ListOf(std::string_view Beginning) noexcept
	{
		if (Beginning == "dot")
		{
			return "ul";
		}
		return Beginning == "number" ? "ol" : "";
	}
	// A line of a text that has lists: the list it stands in, what is written of it, and its words alone.
	struct FSaidLine
	{
		std::string_view List;
		std::string Html, Words;
	};
	std::vector<FSaidLine> SaidLinesOf(const FDocument& Runs, const Website::FDrawing& On)
	{
		std::vector<FSaidLine> Out;
		for (const FDocument& Run : Runs)
		{
			const std::string_view Beginning = Website::ChoiceAt(Run, "begins", Website::LineBeginnings);
			if (Out.empty() || !Beginning.empty())
			{
				Out.push_back({.List = ListOf(Beginning), .Html = {}, .Words = {}});
			}
			Out.back().Html += DrawRun(Run, On);
			Out.back().Words += Website::TextAt(Run, "t");
		}
		std::erase_if(Out, [](const FSaidLine& Line) noexcept
		{ return Line.Words.empty(); });
		return Out;
	}
	// The lines, each in its paragraph or list: lines of one kind that follow each other are one list.
	std::string DrawSaidLines(const FDocument& Runs, const Website::FDrawing& On)
	{
		std::string Out;
		std::string_view Open; // the list that is open
		for (const FSaidLine& Line : SaidLinesOf(Runs, On))
		{
			if (Line.List != Open)
			{
				Out += Open.empty() ? std::string() : std::format("</{}>", Open);
				Out += Line.List.empty() ? std::string() : std::format("<{}>", Line.List);
				Open = Line.List;
			}
			Out += std::format("<{0}>{1}</{0}>", Open.empty() ? "p" : "li", On.InOwnDirection(Line.Html, Line.Words));
		}
		return Open.empty() ? Out : std::format("{}</{}>", Out, Open);
	}
} // namespace

std::string Website::TagAround(std::string_view Tag, std::string_view Text, const FDrawing& On, std::string_view Class, std::string_view Marks)
{
	if (Text.empty())
	{
		return {};
	}
	std::string Start = std::format("<{}{}", Tag, Attribute("class", Class));
	Start += Marks;
	return std::format("{}>{}</{}>", Start, On.Words(Text), Tag);
}

bool Website::OpensPage(std::string_view Address)
{
	return IsSafeLink(Address) && std::ranges::none_of(std::to_array<std::string_view>({"#", "mailto:", "tel:"}), [Address](std::string_view Start) noexcept
	{ return Address.starts_with(Start); });
}

std::string Website::LinkOf(const FDocument& Object)
{
	const std::string_view To = TextAt(Object, "to");
	return std::format("{}{}", LinkTo(To), FlagAt(Object, "new_tab") && OpensPage(To) ? InNewTab : std::string_view());
}

std::string Website::NewTabNote(const FDocument& Object, const FDrawing& On)
{
	// None for the editor: what stands in a marked element are its words alone, and nobody is read that page.
	const bool bNewTab = !On.bForEditor && FlagAt(Object, "new_tab") && OpensPage(TextAt(Object, "to"));
	return bNewTab ? std::format(R"(<span class="unseen"> ({})</span>)", On.Say(EOwnWord::NewTab)) : std::string();
}

std::string Website::InLine(size_t Nth, std::string_view Key)
{
	return std::format("list.{}.{}", Nth, Key);
}

std::string Website::LineMark(const FDrawing& On, size_t Nth)
{
	return EditMark(On, "data-line", std::format("list.{}", Nth));
}

std::string Website::MarkedWords(const FDrawing& On, std::string_view Name, std::string_view Path, std::string_view Text)
{
	return On.bForEditor ? std::format("<typed-words{}>{}</typed-words>", EditMark(On, Name, Path), On.Words(Text)) : On.Words(Text);
}

std::string Website::TextWithBreaks(std::string_view Text, const FDrawing& On)
{
	return On.InOwnDirection(LinesOf(Text), Text);
}

std::string Website::TextOfRuns(const FDocument& Runs)
{
	std::string Out;
	for (const FDocument& Run : Runs)
	{
		Out += TextAt(Run, "t");
	}
	return Out;
}

std::string Website::DrawRuns(const FDocument& Runs, const FDrawing& On)
{
	std::string Out;
	for (const FDocument& Run : Runs)
	{
		Out += DrawRun(Run, On);
	}
	return On.InOwnDirection(Out, TextOfRuns(Runs));
}

std::string Website::DrawSaid(std::string_view Tag, std::string_view Class, std::string_view Marks, const FDocument& Runs, const FDrawing& On)
{
	const bool bLists = std::ranges::any_of(Runs, [](const FDocument& Run)
	{ return !ChoiceAt(Run, "begins", LineBeginnings).empty(); });
	if (!bLists)
	{
		return std::format("<{0}{1}{2}>{3}</{0}>", Tag, Attribute("class", Class), Marks, DrawRuns(Runs, On));
	}
	// A paragraph cannot hold a list.
	return std::format(R"(<{0} class="said{1}{2}"{3}>{4}</{0}>)", Tag == "p" ? "div" : Tag, Class.empty() ? "" : " ", Class, Marks, DrawSaidLines(Runs, On));
}

std::string Website::DrawFramed(const FFramed& Picture, const FDrawing& On)
{
	const std::string Address = On.AddressOfPicture(Picture.Name);
	const std::string Link = LinkTo(Picture.Link);
	if (Address.empty())
	{
		return "";
	}
	const std::string_view Tab = Picture.bNewTab && OpensPage(Picture.Link) ? InNewTab : std::string_view();
	const std::string Mark = EditMark(On, "data-picture", Picture.Mark);
	return std::format(R"(<{0} class="frame{1}{2}"{3}{4}{5}{6}><img src="{7}" alt="{8}" loading="lazy"></{0}>)", Link.empty() ? "span" : "a", Picture.Class.empty() ? "" : " ", Picture.Class, Link, Tab, Picture.bLarge && Link.empty() ? " data-large" : "", Mark, Address, Escaped(Picture.Alt));
}

namespace
{
	// What search engines read of a page, and what a link to it shows where it is shared. Addresses are whole ones there, so
	// the own address must be known.
	std::string DrawForOthers(const Website::FPageFrame& Frame, const Website::FDrawing& On)
	{
		const auto Said = [](std::string_view Key, std::string_view Name, std::string_view What)
		{ return What.empty() ? std::string() : std::format(R"(<meta {}="{}" content="{}">)", Key, Name, Escaped(What)); };
		if (Frame.bForPeople)
		{
			return Said("name", "robots", "noindex");
		}
		std::string Out = Said("name", "description", Frame.Description) + Said("name", "robots", Frame.bUnlisted ? "noindex" : "");
		Out += Said("property", "og:type", "website") + Said("property", "og:title", Frame.Title) + Said("property", "og:description", Frame.Description);
		if (!Frame.OwnAddress.empty())
		{
			const std::string Here = Frame.OwnAddress + Website::AddressOf({.Language = {}, .Path = Frame.Path});
			const std::string Picture = On.AddressOfPicture(Frame.Picture);
			Out += Said("property", "og:url", Here) + Said("property", "og:image", Picture.empty() ? "" : Frame.OwnAddress + Picture) + std::format(R"(<link rel="canonical" href="{}">)", Escaped(Here));
			for (const Website::FPageLanguage& One : Frame.Languages)
			{
				Out += std::format(R"(<link rel="alternate" hreflang="{}" href="{}">)", Escaped(Website::WebLanguage(One.Code)), Escaped(Frame.OwnAddress + One.Address));
			}
			if (!Frame.Languages.empty()) // for who reads none of them: the page as it was written
			{
				Out += std::format(R"(<link rel="alternate" hreflang="x-default" href="{}">)", Escaped(Frame.OwnAddress + Frame.Languages.front().Address));
			}
		}
		return Out;
	}

	// What a browser shows beside the page's name: the picture chosen for it, else the one beside the website's own, else a drawing of
	// ours. A page that names none is asked for /favicon.ico, which is not there.
	std::string TabPicture(const FDocument& Site, const Website::FDrawing& On)
	{
		const FDocument& Header = Website::MemberOf(Site, "header");
		for (const std::string_view Name : {Website::TextAt(Header, "tab"), Website::TextAt(Header, "art")})
		{
			if (std::string Address = On.AddressOfPicture(Name); !Address.empty())
			{
				return Address;
			}
		}
		return On.AddressOfPicture("fields");
	}

	// Where the page of an address of the website is asked for by who logged in: "/api/website/page/team" for "/site/team".
	std::string AskedBehind(std::string_view Address)
	{
		constexpr std::string_view Before = "/site";
		return std::string(Website::OpenedPageRoute).append(Address.substr(std::min(Before.size(), Address.size())));
	}

	// The way in, below the words that there is no page. Its words for what the script finds out go along with it (ScriptOpening.h),
	// as only the server knows them in the language of the page.
	// review: it is the same at every address but for the address itself, so nobody learns from it where a private page is
	std::string DrawDoor(const Website::FPageFrame& Frame, const Website::FDrawing& On)
	{
		using Website::Attribute;
		using Website::EOwnWord;
		if (Frame.Door.empty())
		{
			return {};
		}
		On.bAsks = true;
		std::string Login = "/web#/s/website.open?to=";
		for (const char Letter : Frame.Door)
		{
			Login += Letter == '/' ? std::string("%2F") : std::string(1, Letter); // nothing else in an address needs it (IsPagePath)
		}
		const std::string Asks = Attribute("data-door", AskedBehind(Frame.Door)) + Attribute("data-login", Login);
		const std::string Words = Attribute("data-as", On.Own->TextOf(EOwnWord::NothingForYou)) + Attribute("data-other", On.Own->TextOf(EOwnWord::LogInAsOther)) + Attribute("data-later", On.Own->TextOf(EOwnWord::NotLookedUp));
		return std::format("<p class=\"door\"{}{}><span>{}</span> <a class=\"button line\"{}>{}</a></p>\n", Asks, Words, On.Say(EOwnWord::SomeForPeople), Attribute("href", Login), On.Say(EOwnWord::LogIn));
	}

	// What the body says of the page: that it is arranged, or, of a private one, where it came from and which address it is at.
	std::string MarksOfBody(const Website::FPageFrame& Frame)
	{
		if (Frame.bForPeople)
		{
			const std::string Here = Website::AddressOf({.Language = {}, .Path = Frame.Path});
			return Website::Attribute("data-behind", AskedBehind(Here)) + Website::Attribute("data-here", Here);
		}
		return Frame.bForEditor ? " class=\"arranged\"" : "";
	}
} // namespace

Website::FDrawnPage Website::DrawPage(const FDocument& Content, const FDocument& Site, const FPageFrame& Frame)
{
	const FOwnWords Own(Site, Frame.Language);
	const std::string Language = Frame.Language.empty() ? std::string("en") : WebLanguage(Frame.Language);
	const FDrawing On{.Theme = ThemeFrom(MemberOf(Site, "theme")), .bForEditor = Frame.bForEditor, .bForPeople = Frame.bForPeople, .bFromTheRight = IsFromTheRight(Language), .Page = &Content, .Path = Frame.Path, .Languages = Frame.Languages, .Front = Frame.Front, .Own = &Own, .Signs = Frame.Signs, .Brought = Frame.Brought, .PrivatePictures = &Frame.PrivatePictures, .Longest = Frame.Longest};
	const FDocument& Footer = MemberOf(Site, "footer");
	const std::string_view Under = Footer.is_array() && !Footer.empty() ? ChoiceAt(Footer.front(), "background", Backgrounds) : Backgrounds.front();
	const std::string_view Look = Frame.Brought != nullptr ? std::string_view(Frame.Brought->Look) : std::string_view();
	FDrawnPage Out;
	Out.Html = On.Done(std::format(R"(<!doctype html>
<html lang="{}"{}><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>{}</title>{}<link rel="icon" href="{}"><link rel="stylesheet" href="/site/assets/theme/{}.css?{}"><link rel="stylesheet" href="/site/assets/site.css?{}">{}</head>
<body{}>{}
<main>
{}</main>
{}</body></html>
)",
	                               Escaped(Language),
	                               On.bFromTheRight ? " dir=\"rtl\"" : "",
	                               Escaped(Frame.Title),
	                               Frame.bForEditor || Frame.bMissing ? std::string() : DrawForOthers(Frame, On),
	                               TabPicture(Site, On),
	                               ThemeInAddress(On.Theme),
	                               VersionOfThemes(),
	                               VersionOf(Stylesheet()),
	                               (Look.empty() ? std::string() : std::format(R"(<link rel="stylesheet" href="/site/assets/part.css?{}">)", Look)) + (Frame.bForEditor ? std::string() : std::format(R"(<script src="/site/assets/site.js?{}" defer></script>)", VersionOf(Script()))),
	                               MarksOfBody(Frame),
	                               DrawHeader(Site, On),
	                               DrawSections(MemberOf(Content, "sections"), Under, On) + DrawDoor(Frame, On),
	                               DrawFooter(Site, On)),
	                   0);
	Out.bAsks = On.bAsks || (Frame.Brought != nullptr && Frame.Brought->bAsks);
	return Out;
}
