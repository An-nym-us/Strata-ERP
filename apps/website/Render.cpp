// A page of the website as HTML, from its content and what all pages share (Render.h). How it looks is the stylesheet's
// (Stylesheet.cpp): there is no style in what is written here, only classes, and no script but the website's own.
#include "Render.h"
#include "Drawings.h"
#include "Languages.h"
#include "Markup.h"
#include "Script.h"
#include "Stylesheet.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/Theme.h"

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <string_view>
#include <utility>

using Studio::Escaped;
using Studio::FDocument;

std::string Website::TagAround(std::string_view Tag, std::string_view Text, std::string_view Class)
{
	return Text.empty() ? std::string() : std::format("<{0}{1}>{2}</{0}>", Tag, Attribute("class", Class), Escaped(Text));
}

std::string Website::TextWithBreaks(std::string_view Text)
{
	std::string Out;
	for (const char Letter : Escaped(Text))
	{
		Out += Letter == '\n' ? std::string("<br>") : std::string(1, Letter);
	}
	return Out;
}

std::string Website::DrawRuns(const FDocument& Runs)
{
	std::string Out;
	for (const FDocument& Run : Runs)
	{
		std::string Words = TextWithBreaks(TextAt(Run, "t"));
		for (const auto& [Key, Tag] : {std::pair{"m", "mark"}, std::pair{"i", "em"}, std::pair{"b", "strong"}})
		{
			if (FlagAt(Run, Key))
			{
				Words = std::format("<{0}>{1}</{0}>", Tag, Words);
			}
		}
		const std::string Link = LinkTo(TextAt(Run, "to"));
		Out += Link.empty() ? Words : std::format("<a{}>{}</a>", Link, Words);
	}
	return Out;
}

std::string Website::DrawFramed(const FFramed& Picture, const FDrawing& On)
{
	const std::string Address = PictureAddress(Picture.Name, On.Theme);
	const std::string Link = LinkTo(Picture.Link);
	if (Address.empty())
	{
		return "";
	}
	return std::format(R"(<{0} class="frame{1}{2}"{3}{4}><img src="{5}" alt="{6}" loading="lazy"></{0}>)", Link.empty() ? "span" : "a", Picture.Class.empty() ? "" : " ", Picture.Class, Link, Picture.bLarge && Link.empty() ? " data-large" : "", Address, Escaped(Picture.Alt));
}

namespace
{
	// "pt_BR" as browsers write it, "pt-BR".
	std::string WebLanguage(std::string Code)
	{
		std::ranges::replace(Code, '_', '-');
		return Code;
	}
	// Whether a language is written from the right: Arabic, Persian, Hebrew, Urdu.
	bool IsFromTheRight(std::string_view Language)
	{
		constexpr auto FromTheRight = std::to_array<std::string_view>({"ar", "fa", "he", "ur"});
		return Website::IsAmong(FromTheRight, Language.substr(0, Language.find('-')));
	}

	// What search engines read of a page, and what a link to it shows where it is shared. Addresses are whole ones there, so
	// the own address must be known.
	std::string DrawForOthers(const Website::FPageFrame& Frame, const Website::FTheme& Theme)
	{
		const auto Said = [](std::string_view Key, std::string_view Name, std::string_view What)
		{ return What.empty() ? std::string() : std::format(R"(<meta {}="{}" content="{}">)", Key, Name, Escaped(What)); };
		std::string Out = Said("name", "description", Frame.Description) + Said("name", "robots", Frame.bUnlisted ? "noindex" : "");
		Out += Said("property", "og:type", "website") + Said("property", "og:title", Frame.Title) + Said("property", "og:description", Frame.Description);
		if (!Frame.OwnAddress.empty())
		{
			const std::string Here = Frame.OwnAddress + Website::AddressOf({.Language = {}, .Path = Frame.Path});
			const std::string Picture = Website::PictureAddress(Frame.Picture, Theme);
			Out += Said("property", "og:url", Here) + Said("property", "og:image", Picture.empty() ? "" : Frame.OwnAddress + Picture) + std::format(R"(<link rel="canonical" href="{}">)", Escaped(Here));
			for (const Website::FPageLanguage& One : Frame.Languages)
			{
				Out += std::format(R"(<link rel="alternate" hreflang="{}" href="{}">)", Escaped(WebLanguage(One.Code)), Escaped(Frame.OwnAddress + One.Address));
			}
		}
		return Out;
	}

	// What a browser shows beside the page's name: the picture beside the website's own, or a drawing of ours where it has none. A page
	// that names none is asked for /favicon.ico, which is not there.
	std::string TabPicture(const FDocument& Site, const Website::FTheme& Theme)
	{
		const std::string Own = Website::PictureAddress(Website::TextAt(Website::MemberOf(Site, "header"), "art"), Theme);
		return Own.empty() ? Website::PictureAddress("hills", Theme) : Own;
	}
} // namespace

std::string Website::DrawPage(const FDocument& Content, const FDocument& Site, const FPageFrame& Frame)
{
	const FDrawing On{.Theme = ThemeFrom(MemberOf(Site, "theme")), .bForEditor = Frame.bForEditor, .Page = &Content, .Path = Frame.Path, .Languages = Frame.Languages, .Front = Frame.Front};
	const std::string Language = Frame.Language.empty() ? std::string("en") : WebLanguage(Frame.Language);
	const FDocument& Footer = MemberOf(Site, "footer");
	const std::string_view Under = Footer.is_array() && !Footer.empty() ? ChoiceAt(Footer.front(), "background", Backgrounds) : Backgrounds.front();
	return std::format(R"(<!doctype html>
<html lang="{}"{}><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>{}</title>{}<link rel="icon" href="{}"><link rel="stylesheet" href="/site/assets/theme/{}.css?{}"><link rel="stylesheet" href="/site/assets/site.css?{}">{}</head>
<body{}>{}
<main>
{}</main>
{}</body></html>
)",
	                   Escaped(Language),
	                   IsFromTheRight(Language) ? " dir=\"rtl\"" : "",
	                   Escaped(Frame.Title),
	                   Frame.bForEditor || Frame.bMissing ? std::string() : DrawForOthers(Frame, On.Theme),
	                   TabPicture(Site, On.Theme),
	                   ThemeInAddress(On.Theme),
	                   VersionOf(ThemeStylesheet(On.Theme)),
	                   VersionOf(Stylesheet()),
	                   Frame.bForEditor ? std::string() : std::format(R"(<script src="/site/assets/site.js?{}" defer></script>)", VersionOf(Script())),
	                   Frame.bForEditor ? " class=\"arranged\"" : "",
	                   DrawHeader(Site, On),
	                   DrawSections(MemberOf(Content, "sections"), Under, On),
	                   DrawFooter(Site, On));
}
