// The inside of each kind of piece as HTML (Markup.h). How it looks is the stylesheet's; what moves is the script's
// (Script.cpp), and each piece says all it has to say without it.
#include "Icons.h"
#include "Markup.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/Pieces.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <format>
#include <string>
#include <utility>

#define LOCTEXT_NAMESPACE "Website"

using Studio::Escaped;
using Studio::FDocument;

namespace Website
{

	namespace
	{
		const FDocument& LinesOf(const FDocument& Item)
		{
			return MemberOf(Item, "list");
		}
		// The mark of a member whose words are typed where they stand: in runs, or as plain text.
		std::string TypingMark(const FDrawing& On, std::string_view Key)
		{
			return On.bForEditor ? Attribute("data-words", Key) : std::string();
		}
		std::string LabelMark(const FDrawing& On, std::string_view Key)
		{
			return On.bForEditor ? Attribute("data-label", Key) : std::string();
		}
		std::string AlignOf(const FDocument& Item)
		{
			return std::format("align-{}", ChoiceAt(Item, "align", Aligns));
		}

		// The heading, 1 the highest, a title of this size is.
		int LevelOf(std::string_view Size) noexcept
		{
			if (Size == "big")
			{
				return 1;
			}
			return Size == "mid" ? 2 : 3;
		}

		std::string DrawTitle(const FDocument& Item, const FDrawing& On)
		{
			const int Level = LevelOf(ChoiceAt(Item, "size", Sizes));
			return std::format(R"(<h{0} class="{1}"{2}{3}>{4}</h{0}>)", Level, AlignOf(Item), FlagAt(Item, "typed") ? " data-typed" : "", TypingMark(On, "text"), DrawRuns(MemberOf(Item, "text")));
		}

		std::string DrawWords(const FDocument& Item, const FDrawing& On)
		{
			return std::format(R"(<p class="{}"{}>{}</p>)", AlignOf(Item), TypingMark(On, "text"), DrawRuns(MemberOf(Item, "text")));
		}

		std::string DrawButton(const FDocument& Item, const FDrawing& On)
		{
			return std::format(R"(<a class="button {} {}"{}{}>{}</a>)", ChoiceAt(Item, "style", ButtonStyles), AlignOf(Item), LinkTo(TextAt(Item, "to")), LabelMark(On, "label"), Escaped(TextAt(Item, "label")));
		}

		std::string DrawPicture(const FDocument& Item, const FDrawing& On)
		{
			const std::string_view Hover = ChoiceAt(Item, "hover", Hovers);
			const std::string_view Filter = ChoiceAt(Item, "filter", Filters);
			const std::string_view Focus = ChoiceAt(Item, "focus", Focuses);
			std::string Class = std::format("shape-{}{}{}{}{}", ChoiceAt(Item, "shape", Shapes), Hover.empty() ? "" : " hover-", Hover, Filter.empty() ? "" : " filter-", Filter);
			Class += Focus == Focuses.front() ? std::string() : std::format(" focus-{}", Focus);
			Class += FlagAt(Item, "mirrored") ? " mirrored" : "";
			return std::format(R"(<figure class="picture">{}{}</figure>)", DrawFramed({.Name = TextAt(Item, "art"), .Alt = TextAt(Item, "alt"), .Class = Class, .Link = TextAt(Item, "to"), .bLarge = FlagAt(Item, "large")}, On), TagAround("figcaption", TextAt(Item, "below")));
		}

		// The link of a card is its title's, stretched over the whole of it by the stylesheet.
		std::string DrawCard(const FDocument& Item, const FDrawing& On)
		{
			const std::string Link = LinkTo(TextAt(Item, "to"));
			const std::string Title = Escaped(TextAt(Item, "title"));
			const std::string Icon = DrawIcon(TextAt(Item, "icon"));
			const std::string Sign = Icon.empty() ? TagAround("span", TextAt(Item, "mark"), "sign") : std::format(R"(<span class="sign">{}</span>)", Icon);
			return std::format(R"(<article class="card fill-{}">{}{}<h3{}>{}</h3><p{}>{}</p></article>)",
			                   ChoiceAt(Item, "fill", Fills),
			                   DrawFramed({.Name = TextAt(Item, "art"), .Alt = {}, .Class = "card-art"}, On),
			                   Sign,
			                   LabelMark(On, "title"),
			                   Link.empty() ? Title : std::format(R"(<a class="whole-card"{}>{}</a>)", Link, Title),
			                   TypingMark(On, "text"),
			                   DrawRuns(MemberOf(Item, "text")));
		}

		std::string DrawTicks(const FDocument& Item, const FDrawing& /*unused*/)
		{
			const std::string Icon = DrawIcon(IsIcon(TextAt(Item, "icon")) ? TextAt(Item, "icon") : "tick");
			std::string Out = R"(<ul class="ticks">)";
			for (const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<li>{}<span>{}</span></li>", Icon, Escaped(TextAt(Line, "title")));
			}
			return Out + "</ul>";
		}

		std::string DrawNumber(const FDocument& Item, const FDrawing& On)
		{
			constexpr int64_t Most = 999999999;
			return std::format(R"(<div class="number {}"><b>{}<span data-count>{}</span>{}</b><span{}>{}</span></div>)",
			                   AlignOf(Item),
			                   Escaped(TextAt(Item, "before")),
			                   NumberWithin(MemberOf(Item, "value"), 0, Most, 0),
			                   Escaped(TextAt(Item, "after")),
			                   LabelMark(On, "title"),
			                   Escaped(TextAt(Item, "title")));
		}

		std::string DrawBars(const FDocument& Item, const FDrawing& /*unused*/)
		{
			std::string Out = R"(<div class="bars">)";
			for (const FDocument& Line : LinesOf(Item))
			{
				const int64_t Share = NumberWithin(MemberOf(Line, "share"), 0, 100, 0);
				Out += std::format(R"(<label><span>{0}<b>{1}%</b></span><progress max="100" value="{1}">{1}%</progress></label>)", Escaped(TextAt(Line, "title")), Share);
			}
			return Out + "</div>";
		}

		std::string DrawQuote(const FDocument& Item, const FDrawing& On)
		{
			return std::format(R"(<figure class="quote"><blockquote{}>{}</blockquote><figcaption>{}<span{}>{}</span></figcaption></figure>)",
			                   TypingMark(On, "text"),
			                   DrawRuns(MemberOf(Item, "text")),
			                   DrawFramed({.Name = TextAt(Item, "art"), .Alt = {}, .Class = "face"}, On),
			                   LabelMark(On, "who"),
			                   Escaped(TextAt(Item, "who")));
		}

		std::string DrawPrice(const FDocument& Item, const FDrawing& On)
		{
			const std::string_view Label = TextAt(Item, "label");
			return std::format(R"(<article class="card price{}"><h3{}>{}</h3><p class="amount"><b{}>{}</b>{}</p>{}{}</article>)",
			                   FlagAt(Item, "best") ? " best" : "",
			                   LabelMark(On, "title"),
			                   Escaped(TextAt(Item, "title")),
			                   LabelMark(On, "price"),
			                   Escaped(TextAt(Item, "price")),
			                   TagAround("small", TextAt(Item, "per")),
			                   DrawTicks(Item, On),
			                   Label.empty() ? std::string() : std::format(R"(<a class="button {}"{}{}>{}</a>)", FlagAt(Item, "best") ? "spark" : "line", LinkTo(TextAt(Item, "to")), LabelMark(On, "label"), Escaped(Label)));
		}

		std::string DrawPairs(const FDocument& Item, const FDrawing& /*unused*/)
		{
			std::string Out = R"(<div class="pairs">)" + TagAround("h3", TextAt(Item, "heading")) + "<dl>";
			for (const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<div><dt>{}</dt><dd>{}</dd></div>", Escaped(TextAt(Line, "title")), Escaped(TextAt(Line, "value")));
			}
			return Out + "</dl></div>";
		}

		// What stands in a cell of a table: a "+" stands for yes, and a "-" for no.
		std::string DrawCell(std::string_view Text)
		{
			if (Text == "+")
			{
				return std::format(R"({}<span class="unseen">{}</span>)", DrawIcon("tick"), Escaped(LOCTEXT("Yes", "Yes").ToString()));
			}
			if (Text == "-")
			{
				return std::format(R"(<span aria-hidden="true">–</span><span class="unseen">{}</span>)", Escaped(LOCTEXT("No", "No").ToString()));
			}
			return Escaped(Text);
		}

		// The first line of a table is its heads.
		std::string DrawTable(const FDocument& Item, const FDrawing& /*unused*/)
		{
			std::string Out = R"(<div class="table"><table>)";
			bool bHeads = true;
			for (const FDocument& Line : LinesOf(Item))
			{
				bool bFirst = true;
				Out += "<tr>";
				for (const FDocument& Cell : MemberOf(Line, "cells"))
				{
					const std::string Inside = DrawCell(TextIn(Cell));
					if (bHeads)
					{
						Out += std::format(R"(<th scope="col">{}</th>)", Inside);
					}
					else if (bFirst)
					{
						Out += std::format(R"(<th scope="row">{}</th>)", Inside);
					}
					else
					{
						Out += std::format("<td>{}</td>", Inside);
					}
					bFirst = false;
				}
				Out += "</tr>";
				bHeads = false;
			}
			return Out + "</table></div>";
		}

		std::string DrawQuestions(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = R"(<div class="questions">)";
			for (const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<details{}><summary>{}</summary><p>{}</p></details>", On.bForEditor && &Line == &LinesOf(Item).front() ? " open" : "", Escaped(TextAt(Line, "title")), TextWithBreaks(TextAt(Line, "text")));
			}
			return Out + "</div>";
		}

		std::string DrawYears(const FDocument& Item, const FDrawing& /*unused*/)
		{
			std::string Out = R"(<ol class="years">)";
			for (const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<li><b>{}</b><p>{}</p></li>", Escaped(TextAt(Line, "title")), TextWithBreaks(TextAt(Line, "text")));
			}
			return Out + "</ol>";
		}

		// Which text shows is a choice of one of several, so it needs no script: the stylesheet shows the one that is chosen.
		std::string DrawTabs(const FDocument& Item, const FDrawing& On)
		{
			const int Group = ++On.Counted;
			int Nth = 0;
			std::string Heads;
			std::string Texts;
			for (const FDocument& Line : LinesOf(Item))
			{
				++Nth;
				Heads += std::format(R"(<input type="radio" name="tabs-{0}" id="tabs-{0}-{1}"{2}><label for="tabs-{0}-{1}">{3}</label>)", Group, Nth, Nth == 1 ? " checked" : "", Escaped(TextAt(Line, "title")));
				Texts += std::format("<p>{}</p>", TextWithBreaks(TextAt(Line, "text")));
			}
			return std::format(R"(<div class="tabs">{}{}</div>)", Heads, Texts);
		}

		std::string DrawSlides(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = std::format(R"(<div class="slides"{} data-back="{}" data-on="{}"><ul>)", FlagAt(Item, "moves") ? " data-moves" : "", Escaped(LOCTEXT("Back", "Back").ToString()), Escaped(LOCTEXT("On", "On").ToString()));
			for (const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<li>{}{}</li>", DrawFramed({.Name = TextAt(Line, "art"), .Alt = TextAt(Line, "alt"), .Class = {}, .Link = TextAt(Line, "to")}, On), TagAround("h2", TextAt(Line, "title")));
			}
			return Out + "</ul></div>";
		}

		std::string DrawWall(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = R"(<div class="wall">)";
			for (const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<figure>{}{}</figure>", DrawFramed({.Name = TextAt(Line, "art"), .Alt = TextAt(Line, "alt"), .Class = "shape-rounded hover-closer", .Link = TextAt(Line, "to"), .bLarge = FlagAt(Item, "large")}, On), TagAround("figcaption", TextAt(Line, "title")));
			}
			return Out + "</div>";
		}

		std::string DrawCompare(const FDocument& Item, const FDrawing& On)
		{
			return std::format(R"(<div class="compare" data-label-of="{}">{}{}</div>)", Escaped(LOCTEXT("Compare", "How much of each picture shows").ToString()), DrawFramed({.Name = TextAt(Item, "art"), .Alt = TextAt(Item, "alt")}, On), DrawFramed({.Name = TextAt(Item, "art2")}, On));
		}

		// Films and maps open in a tab of their own: a page may show no other site within it. That site knows of a visit only once
		// somebody asks to see it.
		constexpr std::string_view InNewTab = R"( target="_blank" rel="noopener")";

		std::string DrawFilm(const FDocument& Item, const FDrawing& On)
		{
			const bool bVimeo = ChoiceAt(Item, "from", Films) == "vimeo";
			const std::string_view Film = IsPlainId(TextAt(Item, "film")) ? TextAt(Item, "film") : std::string_view();
			const std::string Address = Film.empty() ? std::string() : std::format("{}{}", bVimeo ? "https://vimeo.com/" : "https://www.youtube.com/watch?v=", Film);
			return std::format(R"(<div class="film">{}<a{}{}><span class="play">{}</span><b>{}</b><small>{}</small></a></div>)",
			                   DrawFramed({.Name = TextAt(Item, "art")}, On),
			                   LinkTo(Address),
			                   Film.empty() ? std::string_view() : InNewTab,
			                   R"(<svg viewBox="0 0 24 24" width="30" height="30" fill="currentColor" aria-hidden="true"><path d="M7 4l13 8-13 8z"/></svg>)",
			                   Escaped(TextAt(Item, "title")),
			                   Escaped(Strata::FLocText::Format(LOCTEXT("PlayedBy", "Plays at {0} in a new tab. {0} then knows of your visit."), bVimeo ? "Vimeo" : "YouTube")));
		}

		// A text as it stands in an address.
		std::string InAddress(std::string_view Text)
		{
			std::string Out;
			for (const char Letter : Text)
			{
				const auto Byte = Strata::NumberCutTo<unsigned char>(Letter);
				Out += Byte < 0x80 && (std::isalnum(Byte) != 0 || Letter == '-' || Letter == '.') ? std::string(1, Letter) : std::format("%{:02X}", Byte);
			}
			return Out;
		}

		std::string DrawMap(const FDocument& Item, const FDrawing& On)
		{
			const std::string_view Place = TextAt(Item, "place");
			const std::string Asked = InAddress(Place);
			return std::format(R"(<div class="film map">{}<a{}{}><span class="play">{}</span><b{}>{}</b><small>{}</small></a></div>)",
			                   DrawFramed({.Name = TextAt(Item, "art").empty() ? "streets" : TextAt(Item, "art")}, On),
			                   LinkTo("https://www.google.com/maps/search/?api=1&query=" + Asked),
			                   InNewTab,
			                   DrawIcon("place"),
			                   LabelMark(On, "place"),
			                   Escaped(Place),
			                   Escaped(LOCTEXT("MapBy", "Shows the map at Google in a new tab. Google then knows of your visit.").ToString()));
		}

		std::string DrawCountdown(const FDocument& Item, const FDrawing& /*unused*/)
		{
			const std::string_view Until = IsMoment(TextAt(Item, "until")) ? TextAt(Item, "until") : std::string_view();
			return std::format(R"(<p class="countdown"{} data-units="{}|{}|{}|{}" data-over="{}"><b>{}</b></p>)",
			                   Attribute("data-until", Until),
			                   Escaped(LOCTEXT("Days", "days").ToString()),
			                   Escaped(LOCTEXT("Hours", "hours").ToString()),
			                   Escaped(LOCTEXT("Minutes", "minutes").ToString()),
			                   Escaped(LOCTEXT("Seconds", "seconds").ToString()),
			                   Escaped(TextAt(Item, "over")),
			                   Until);
		}

		std::string DrawLine(const FDocument& Item, const FDrawing& /*unused*/)
		{
			return std::format(R"(<hr class="line-{}">)", ChoiceAt(Item, "style", LineLooks));
		}

		std::string DrawSocial(const FDocument& Item, const FDrawing& /*unused*/)
		{
			std::string Out = std::format(R"(<ul class="social {}">)", AlignOf(Item));
			for (const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<li><a{} rel=\"me\">{}</a></li>", LinkTo(TextAt(Line, "to")), ChoiceAt(Line, "site", Places));
			}
			return Out + "</ul>";
		}

		// What the button for a way of sharing says.
		std::string ShareLabel(std::string_view Way)
		{
			if (Way == "copy")
			{
				return LOCTEXT("CopyLink", "Copy the link").ToString();
			}
			return Way == "email" ? LOCTEXT("ByEmail", "E-mail").ToString() : std::string(Way);
		}

		// The script knows where the page stands and does the sharing: nobody else is asked before a visitor wants it.
		std::string DrawShare(const FDocument& Item, const FDrawing& /*unused*/)
		{
			std::string Out = std::format(R"(<ul class="social {}" data-copied="{}">)", AlignOf(Item), Escaped(LOCTEXT("Copied", "Copied").ToString()));
			for (const FDocument& Line : LinesOf(Item))
			{
				const std::string_view Way = ChoiceAt(Line, "way", ShareWays);
				Out += std::format(R"(<li><button type="button" data-share="{}">{}</button></li>)", Way, Escaped(ShareLabel(Way)));
			}
			return Out + "</ul>";
		}

		std::string DrawBadge(const FDocument& Item, const FDrawing& On)
		{
			return std::format(R"(<p class="{}"><span class="badge fill-{}"{}>{}</span></p>)", AlignOf(Item), ChoiceAt(Item, "fill", Fills), LabelMark(On, "title"), Escaped(TextAt(Item, "title")));
		}

		// The words run past twice, so that there is no gap between their end and their beginning.
		std::string DrawRunning(const FDocument& Item, const FDrawing& On)
		{
			return std::format(R"(<p class="running"><span{0}>{1}</span><span aria-hidden="true">{1}</span></p>)", LabelMark(On, "title"), Escaped(TextAt(Item, "title")));
		}

		// The headings of the page's sections, each leading to its own.
		std::string DrawContents(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = R"(<nav class="contents">)" + TagAround("h3", TextAt(Item, "heading")) + "<ol>";
			for (const FDocument& Section : MemberOf(*On.Page, "sections"))
			{
				const FDocument& Items = MemberOf(Section, "items");
				const auto Title = std::ranges::find_if(Items, [](const FDocument& One)
				{ return TextAt(One, "type") == "title"; });
				if (Title != Items.end() && IsPlainId(TextAt(Section, "id")))
				{
					std::string Said;
					for (const FDocument& Run : MemberOf(*Title, "text"))
					{
						Said += TextAt(Run, "t");
					}
					Out += std::format(R"(<li><a href="#{}">{}</a></li>)", TextAt(Section, "id"), Escaped(Said));
				}
			}
			return Out + "</ol></nav>";
		}

		// The box to answer a question in. `Name` ties it to its label and joins what belongs together.
		std::string DrawAnswer(const FDocument& Question, const std::string& Name)
		{
			constexpr auto Types = std::to_array<std::pair<std::string_view, std::string_view>>({{"name", R"(type="text" autocomplete="name")"}, {"email", R"(type="email" autocomplete="email")"}, {"phone", R"(type="tel" autocomplete="tel")"}, {"number", R"(type="number" step="any")"}, {"date", "type=\"date\""}});
			const std::string_view Kind = ChoiceAt(Question, "kind", QuestionKinds);
			const std::string_view Needed = FlagAt(Question, "needed") ? " required" : "";
			if (Kind == "long")
			{
				return std::format(R"(<textarea id="{}" rows="5"{}></textarea>)", Name, Needed);
			}
			if (Kind == "one")
			{
				std::string Out = std::format(R"(<select id="{}"{}><option value="">{}</option>)", Name, Needed, Escaped(LOCTEXT("Choose", "Choose").ToString()));
				for (const std::string& Choice : ChoicesOf(Question))
				{
					Out += TagAround("option", Choice);
				}
				return Out + "</select>";
			}
			const auto Found = std::ranges::find(Types, Kind, &std::pair<std::string_view, std::string_view>::first);
			return std::format(R"(<input id="{}" {}{}>)", Name, Found == Types.end() ? std::string_view("type=\"text\"") : Found->second, Needed);
		}

		std::string DrawQuestion(const FDocument& Question, const std::string& Name)
		{
			const std::string_view Kind = ChoiceAt(Question, "kind", QuestionKinds);
			const bool bNeeded = FlagAt(Question, "needed");
			const std::string Asked = Escaped(TextAt(Question, "title")) + (bNeeded ? "<i aria-hidden=\"true\"> *</i>" : "");
			const std::string Hint = TagAround("small", TextAt(Question, "hint"));
			if (Kind == "yes")
			{
				return std::format(R"(<div class="question" data-kind="yes"><label class="tick"><input type="checkbox"{}><span>{}</span></label>{}</div>)", bNeeded ? " required" : "", Asked, Hint);
			}
			if (Kind == "many")
			{
				std::string Out = std::format(R"(<fieldset class="question" data-kind="many"><legend>{}</legend>)", Asked);
				for (const std::string& Choice : ChoicesOf(Question))
				{
					Out += std::format(R"(<label class="tick"><input type="checkbox" value="{0}"><span>{0}</span></label>)", Escaped(Choice));
				}
				return Out + Hint + "</fieldset>";
			}
			return std::format(R"(<div class="question" data-kind="{}"><label for="{}">{}</label>{}{}</div>)", Kind, Name, Asked, DrawAnswer(Question, Name), Hint);
		}

		// A form is sent by the website's script (Script.cpp). The last box is for robots: nobody sees it, and who fills it in is none.
		std::string DrawForm(const FDocument& Item, const FDrawing& On)
		{
			const std::string_view Id = TextAt(Item, "id");
			const std::string_view Label = TextAt(Item, "label");
			std::string Out = std::format(R"(<form class="form" data-form="{}" data-path="{}" data-failed="{}">)", IsPlainId(Id) ? Id : std::string_view(), Escaped(On.Path), Escaped(LOCTEXT("NotSent", "This could not be sent. Try again in a while, please.").ToString()));
			for (const FDocument& Question : LinesOf(Item))
			{
				++On.Counted;
				Out += DrawQuestion(Question, std::format("{}-{}", IsPlainId(Id) ? Id : std::string_view("q"), On.Counted));
			}
			Out += R"(<label class="unseen" aria-hidden="true">Website<input name="website" tabindex="-1" autocomplete="off"></label>)";
			Out += On.bForEditor ? std::string() : std::format("<noscript><p>{}</p></noscript>", Escaped(LOCTEXT("NeedsScript", "This form is sent with JavaScript, which is switched off in your browser.").ToString()));
			return Out + std::format(R"(<p class="problem" role="alert" hidden></p><button class="button full" type="{}"{}>{}</button></form>)", On.bForEditor ? "button" : "submit", LabelMark(On, "label"), Escaped(Label.empty() ? LOCTEXT("Send", "Send").ToString() : std::string(Label)));
		}

		using FDrawIt = std::string (*)(const FDocument&, const FDrawing&);
		constexpr auto ByKind = std::to_array<std::pair<std::string_view, FDrawIt>>({
			{"title", DrawTitle},
			{"words", DrawWords},
			{"button", DrawButton},
			{"picture", DrawPicture},
			{"card", DrawCard},
			{"ticks", DrawTicks},
			{"number", DrawNumber},
			{"bars", DrawBars},
			{"quote", DrawQuote},
			{"price", DrawPrice},
			{"pairs", DrawPairs},
			{"table", DrawTable},
			{"questions", DrawQuestions},
			{"years", DrawYears},
			{"tabs", DrawTabs},
			{"slides", DrawSlides},
			{"wall", DrawWall},
			{"compare", DrawCompare},
			{"film", DrawFilm},
			{"map", DrawMap},
			{"countdown", DrawCountdown},
			{"line", DrawLine},
			{"social", DrawSocial},
			{"share", DrawShare},
			{"badge", DrawBadge},
			{"running", DrawRunning},
			{"contents", DrawContents},
			{"form", DrawForm},
		});
	} // namespace

	std::string DrawPiece(const FDocument& Item, const FDrawing& On)
	{
		const auto Found = std::ranges::find(ByKind, TextAt(Item, "type"), &std::pair<std::string_view, FDrawIt>::first);
		return Found == ByKind.end() ? std::string() : Found->second(Item, On);
	}
} // namespace Website

#undef LOCTEXT_NAMESPACE
