// The inside of each kind of piece as HTML (Markup.h). How it looks is the stylesheet's; what moves is the script's
// (Script.cpp), and each piece says all it has to say without it.
#include "FormRules.h"
#include "Icons.h"
#include "Markup.h"
#include "OpeningRoutes.h"
#include "PieceParts.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"
#include "website/Content.h"
#include "website/OwnWords.h"
#include "website/Pieces.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

using Studio::Escaped;
using Studio::FDocument;

namespace Website
{

	namespace
	{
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
			return std::format(R"(<h{0} class="{1}"{2}{3}>{4}</h{0}>)", Level, AlignOf(Item), FlagAt(Item, "typed") ? " data-typed" : "", EditMark(On, "data-words", "text"), DrawRuns(MemberOf(Item, "text"), On));
		}

		std::string DrawWords(const FDocument& Item, const FDrawing& On)
		{
			return DrawSaid("p", AlignOf(Item), EditMark(On, "data-words", "text"), MemberOf(Item, "text"), On);
		}

		// The link of a card is its title's, stretched over the whole of it by the stylesheet.
		std::string DrawCard(const FDocument& Item, const FDrawing& On)
		{
			const std::string Link = LinkOf(Item);
			const std::string Title = On.Words(TextAt(Item, "title"));
			const std::string Icon = DrawIcon(TextAt(Item, "icon"));
			const std::string Sign = Icon.empty() ? TagAround("span", TextAt(Item, "mark"), On, "sign", EditMark(On, "data-label", "mark")) : std::format(R"(<span class="sign">{}</span>)", Icon);
			return std::format(R"(<article class="card fill-{}">{}{}<h3{}>{}</h3>{}</article>)",
			                   ChoiceAt(Item, "fill", Fills),
			                   DrawFramed({.Name = TextAt(Item, "art"), .Class = "card-art", .Mark = "art"}, On),
			                   Sign,
			                   EditMark(On, "data-label", "title"),
			                   Link.empty() ? Title : std::format(R"(<a class="whole-card"{}>{}{}</a>)", Link, Title, NewTabNote(Item, On)),
			                   DrawSaid("p", {}, EditMark(On, "data-words", "text"), MemberOf(Item, "text"), On));
		}

		std::string DrawNumber(const FDocument& Item, const FDrawing& On)
		{
			constexpr int64_t Most = 999999999;
			const std::string_view Before = TextAt(Item, "before");
			const std::string_view After = TextAt(Item, "after");
			FDrawing Inside = On; // the direction is that of all three together
			Inside.bFromTheRight = false;
			const auto Beside = [&Inside](std::string_view Path, std::string_view Text)
			{ return Text.empty() ? std::string() : MarkedWords(Inside, "data-label", Path, Text); };
			std::string Counted = Beside("before", Before);
			Counted += std::format("<span data-count{}>{}</span>", EditMark(On, "data-number", "value"), NumberWithin(MemberOf(Item, "value"), 0, Most, 0));
			Counted += Beside("after", After);
			return std::format(R"(<div class="number {}"><b>{}</b><span{}>{}</span></div>)",
			                   AlignOf(Item),
			                   On.InOwnDirection(Counted, std::string(Before).append(After)),
			                   EditMark(On, "data-label", "title"),
			                   On.Words(TextAt(Item, "title")));
		}

		std::string DrawBars(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = R"(<div class="bars">)";
			for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
			{
				const std::string Share = std::to_string(NumberWithin(MemberOf(Line, "share"), 0, 100, 0));
				Out += std::format(R"(<label{0}><span>{1}<b>{2}%</b></span><progress max="100" value="{3}">{3}%</progress></label>)",
				                   LineMark(On, Nth),
				                   MarkedWords(On, "data-label", InLine(Nth, "title"), TextAt(Line, "title")),
				                   MarkedWords(On, "data-number", InLine(Nth, "share"), Share),
				                   Share);
				++Nth;
			}
			return Out + "</div>";
		}

		std::string DrawQuote(const FDocument& Item, const FDrawing& On)
		{
			return std::format(R"(<figure class="quote">{}<figcaption>{}<span{}>{}</span></figcaption></figure>)",
			                   DrawSaid("blockquote", {}, EditMark(On, "data-words", "text"), MemberOf(Item, "text"), On),
			                   DrawFramed({.Name = TextAt(Item, "art"), .Class = "face", .Mark = "art"}, On),
			                   EditMark(On, "data-label", "who"),
			                   On.Words(TextAt(Item, "who")));
		}

		std::string DrawPrice(const FDocument& Item, const FDrawing& On)
		{
			const std::string_view Label = TextAt(Item, "label");
			return std::format(R"(<article class="card price{}"><h3{}>{}</h3><p class="amount"><b{}>{}</b>{}</p>{}{}</article>)",
			                   FlagAt(Item, "best") ? " best" : "",
			                   EditMark(On, "data-label", "title"),
			                   On.Words(TextAt(Item, "title")),
			                   EditMark(On, "data-label", "price"),
			                   On.Words(TextAt(Item, "price")),
			                   TagAround("small", TextAt(Item, "per"), On, {}, EditMark(On, "data-label", "per")),
			                   DrawTicks(Item, On),
			                   Label.empty() ? std::string() : std::format(R"(<a class="button {}"{}{}>{}</a>)", FlagAt(Item, "best") ? "spark" : "line", LinkTo(TextAt(Item, "to")), EditMark(On, "data-label", "label"), On.Words(Label)));
		}

		std::string DrawPairs(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = R"(<div class="pairs">)" + TagAround("h3", TextAt(Item, "heading"), On, {}, EditMark(On, "data-label", "heading")) + "<dl>";
			for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<div{}><dt{}>{}</dt><dd{}>{}</dd></div>",
				                   LineMark(On, Nth),
				                   EditMark(On, "data-label", InLine(Nth, "title")),
				                   On.Words(TextAt(Line, "title")),
				                   EditMark(On, "data-label", InLine(Nth, "value")),
				                   On.Words(TextAt(Line, "value")));
				++Nth;
			}
			return Out + "</dl></div>";
		}

		// What stands in a cell of a table: a "+" stands for yes, and a "-" for no.
		std::string DrawCell(std::string_view Text, const FDrawing& On)
		{
			if (Text == "+")
			{
				return std::format(R"({}<span class="unseen">{}</span>)", DrawIcon("tick"), On.Say(EOwnWord::Yes));
			}
			if (Text == "-")
			{
				return std::format(R"(<span aria-hidden="true">–</span><span class="unseen">{}</span>)", On.Say(EOwnWord::No));
			}
			return On.Words(Text);
		}

		// The first line of a table is its heads.
		std::string DrawTable(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = R"(<div class="table"><table>)";
			for (size_t Row = 0; const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<tr{}>", LineMark(On, Row));
				for (size_t Column = 0; const FDocument& Cell : MemberOf(Line, "cells"))
				{
					const std::string Mark = EditMark(On, "data-label", InLine(Row, std::format("cells.{}", Column)));
					std::string Drawn = DrawCell(TextIn(Cell), On);
					if (Row == 0)
					{
						Drawn = std::format(R"(<th scope="col"{}>{}</th>)", Mark, Drawn);
					}
					else if (Column == 0)
					{
						Drawn = std::format(R"(<th scope="row"{}>{}</th>)", Mark, Drawn);
					}
					else
					{
						Drawn = std::format("<td{}>{}</td>", Mark, Drawn);
					}
					On.Join(Out, Drawn); // untested (always so): the whole table is counted once more when it is done
					++Column;
				}
				Out += "</tr>";
				++Row;
			}
			return Out + "</table></div>";
		}

		std::string DrawQuestions(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = R"(<div class="questions">)";
			for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<details{}{}><summary{}>{}</summary><p{}>{}</p></details>",
				                   LineMark(On, Nth),
				                   On.bForEditor && Nth == 0 ? " open" : "",
				                   EditMark(On, "data-label", InLine(Nth, "title")),
				                   On.Words(TextAt(Line, "title")),
				                   EditMark(On, "data-long", InLine(Nth, "text")),
				                   TextWithBreaks(TextAt(Line, "text"), On));
				++Nth;
			}
			return Out + "</div>";
		}

		std::string DrawYears(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = R"(<ol class="years">)";
			for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
			{
				Out += std::format("<li{}><b{}>{}</b><p{}>{}</p></li>",
				                   LineMark(On, Nth),
				                   EditMark(On, "data-label", InLine(Nth, "title")),
				                   On.Words(TextAt(Line, "title")),
				                   EditMark(On, "data-long", InLine(Nth, "text")),
				                   TextWithBreaks(TextAt(Line, "text"), On));
				++Nth;
			}
			return Out + "</ol>";
		}

		// Which text shows is a choice of one of several, so it needs no script: the stylesheet shows the one that is chosen.
		std::string DrawTabs(const FDocument& Item, const FDrawing& On)
		{
			const int Group = ++On.Counted;
			std::string Heads;
			std::string Texts;
			for (size_t Nth = 0; const FDocument& Line : LinesOf(Item))
			{
				const std::string Mark = LineMark(On, Nth);
				Heads += std::format(R"(<input type="radio" name="tabs-{0}" id="tabs-{0}-{1}"{2}{3}><label for="tabs-{0}-{1}"{3}{4}>{5}</label>)", Group, Nth + 1, Nth == 0 ? " checked" : "", Mark, EditMark(On, "data-label", InLine(Nth, "title")), On.Words(TextAt(Line, "title")));
				Texts += std::format("<p{}{}>{}</p>", Mark, EditMark(On, "data-long", InLine(Nth, "text")), TextWithBreaks(TextAt(Line, "text"), On));
				++Nth;
			}
			return std::format(R"(<div class="tabs">{}{}</div>)", Heads, Texts);
		}

		std::string DrawCountdown(const FDocument& Item, const FDrawing& On)
		{
			const std::string_view Until = IsMoment(TextAt(Item, "until")) ? TextAt(Item, "until") : std::string_view();
			return std::format(R"(<p class="countdown"{} data-units="{}|{}|{}|{}" data-over="{}"><b>{}</b></p>)",
			                   Attribute("data-until", Until),
			                   On.Say(EOwnWord::Days),
			                   On.Say(EOwnWord::Hours),
			                   On.Say(EOwnWord::Minutes),
			                   On.Say(EOwnWord::Seconds),
			                   Escaped(TextAt(Item, "over")),
			                   Until);
		}

		std::string DrawLine(const FDocument& Item, const FDrawing& /*unused*/)
		{
			return std::format(R"(<hr class="line-{}">)", ChoiceAt(Item, "style", LineLooks));
		}

		std::string DrawBadge(const FDocument& Item, const FDrawing& On)
		{
			return std::format(R"(<p class="{}"><span class="badge fill-{}"{}>{}</span></p>)", AlignOf(Item), ChoiceAt(Item, "fill", Fills), EditMark(On, "data-label", "title"), On.Words(TextAt(Item, "title")));
		}

		// The words run past twice, so that there is no gap between their end and their beginning.
		std::string DrawRunning(const FDocument& Item, const FDrawing& On)
		{
			return std::format(R"(<p class="running"><span{0}>{1}</span><span aria-hidden="true">{1}</span></p>)", EditMark(On, "data-label", "title"), On.Words(TextAt(Item, "title")));
		}

		// The headings of the page's sections, each leading to its own.
		std::string DrawContents(const FDocument& Item, const FDrawing& On)
		{
			std::string Out = R"(<nav class="contents">)" + TagAround("h3", TextAt(Item, "heading"), On, {}, EditMark(On, "data-label", "heading")) + "<ol>";
			for (const FDocument& Section : MemberOf(*On.Page, "sections"))
			{
				const FDocument& Items = MemberOf(Section, "items");
				const auto Title = std::ranges::find_if(Items, [](const FDocument& One)
				{ return TextAt(One, "type") == "title"; });
				if (Title != Items.end() && IsPlainId(TextAt(Section, "id")))
				{
					On.Join(Out, std::format(R"(<li><a href="#{}">{}</a></li>)", TextAt(Section, "id"), On.Words(TextOfRuns(MemberOf(*Title, "text"))))); // untested (always so): as in a table
				}
			}
			return Out + "</ol></nav>";
		}

		// The beginning of a text that is only named, so that nobody has to read all of it again.
		std::string Shortened(std::string_view Text)
		{
			constexpr size_t Enough = 100; // letters
			const std::string_view Start = Studio::FirstCharacters(Text, Enough);
			return std::string(Start).append(Start.size() < Text.size() ? "…" : "");
		}

		// What an earlier question must have been answered for this one to be asked, in words. The script hides a question that is
		// not asked; who sees them all, without it or in the editor, reads this.
		std::string RuleInWords(const FDocument& Earlier, const FRule& Rule, const FOwnWords& Own)
		{
			const std::string Asked = Shortened(TextAt(Earlier, "title"));
			const bool bNot = Rule.How == "not" || Rule.How == "none";
			if (TextAt(Earlier, "kind") == "yes")
			{
				return Own.With(bNot ? EOwnWord::OnlyUnticked : EOwnWord::OnlyTicked, Asked);
			}
			if (Rule.Words.empty())
			{
				return Own.With(bNot ? EOwnWord::OnlyUnanswered : EOwnWord::OnlyAnswered, Asked);
			}
			return Own.With(bNot ? EOwnWord::OnlyNot : EOwnWord::OnlyIs, Asked, Shortened(Rule.Words));
		}

		// The rule of a question on the page: marks the script reads, by numbers alone, and a note for who has no script.
		struct FDrawnRule
		{
			std::string Marks, Note;
		};
		FDrawnRule DrawRule(const FDocument& Form, size_t Line, const FDrawing& On)
		{
			const std::optional<FRule> Rule = RuleOf(Form, Line);
			if (!Rule)
			{
				return {};
			}
			const FDocument& Question = LinesOfForm(Form)[Line];
			const std::string Note = TagAround("small", RuleInWords(LinesOfForm(Form)[Rule->Line], *Rule, *On.Own), On, "only-after");
			std::string Marks = std::format(R"( data-if="{}" data-how="{}")", Rule->Question, Rule->How);
			Marks += Rule->Words.empty() ? std::string() : std::format(R"( data-what="{}")", Rule->Choice);
			Marks += FlagAt(Question, "needed") && TextAt(Question, "kind") != "many" ? " data-needed" : "";
			return {.Marks = Marks, .Note = On.bForEditor ? Note : "<noscript>" + Note + "</noscript>"};
		}

		// The box to answer a question in. `Name` ties it to its label and joins what belongs together; `Needed` is " required"
		// where the browser is to ask for an answer.
		std::string DrawAnswer(const FDocument& Question, const std::string& Name, std::string_view Needed, const FDrawing& On)
		{
			constexpr auto Types = std::to_array<std::pair<std::string_view, std::string_view>>({{"name", R"(type="text" autocomplete="name")"}, {"email", R"(type="email" autocomplete="email")"}, {"phone", R"(type="tel" autocomplete="tel")"}, {"number", R"(type="number" step="any")"}, {"date", "type=\"date\""}});
			const std::string_view Kind = ChoiceAt(Question, "kind", QuestionKinds);
			if (Kind == "long")
			{
				return std::format(R"(<textarea id="{}" rows="5"{}></textarea>)", Name, Needed);
			}
			if (Kind == "one")
			{
				std::string Out = std::format(R"(<select id="{}"{}><option value="">{}</option>)", Name, Needed, On.Say(EOwnWord::Choose));
				for (const std::string& Choice : ChoicesOf(Question))
				{
					Out += std::format("<option>{}</option>", Escaped(Choice));
				}
				return Out + "</select>";
			}
			const auto Found = std::ranges::find(Types, Kind, &std::pair<std::string_view, std::string_view>::first);
			return std::format(R"(<input id="{}" {}{}>)", Name, Found == Types.end() ? std::string_view("type=\"text\"") : Found->second, Needed);
		}

		// A question among the lines of its form: which of them it is, the name of its box and the rule it waits for.
		struct FAsked
		{
			size_t Line = 0;
			std::string Name;
			FDrawnRule Rule;
		};
		std::string DrawQuestion(const FDocument& Question, const FAsked& Asked, const FDrawing& On)
		{
			const std::string_view Kind = ChoiceAt(Question, "kind", QuestionKinds);
			const bool bNeeded = FlagAt(Question, "needed");
			const std::string_view Needed = bNeeded && Asked.Rule.Marks.empty() ? " required" : ""; // of one that waits for an answer the script says so
			const std::string Marks = LineMark(On, Asked.Line) + Asked.Rule.Marks;
			const std::string Title = MarkedWords(On, "data-label", InLine(Asked.Line, "title"), TextAt(Question, "title")) + (bNeeded ? "<i aria-hidden=\"true\"> *</i>" : "");
			const std::string Hint = TagAround("small", TextAt(Question, "hint"), On, {}, EditMark(On, "data-label", InLine(Asked.Line, "hint"))) + Asked.Rule.Note;
			if (Kind == "yes")
			{
				return std::format(R"(<div class="question" data-kind="yes"{}><label class="tick"><input type="checkbox"{}><span>{}</span></label>{}</div>)", Marks, Needed, Title, Hint);
			}
			if (Kind == "many")
			{
				std::string Out = std::format(R"(<fieldset class="question" data-kind="many"{}><legend>{}</legend>)", Marks, Title);
				for (const std::string& Choice : ChoicesOf(Question))
				{
					Out += std::format(R"(<label class="tick"><input type="checkbox" value="{}"><span>{}</span></label>)", Escaped(Choice), On.Words(Choice));
				}
				return Out + Hint + "</fieldset>";
			}
			return std::format(R"(<div class="question" data-kind="{}"{}><label for="{}">{}</label>{}{}</div>)", Kind, Marks, Asked.Name, Title, DrawAnswer(Question, Asked.Name, Needed, On), Hint);
		}

		// The beginning of a step, and the end of the one before it: the `Nth` step, 1 the first, and which line of the form it is. A
		// step without a name has one for who has the page read out. What stands above the first step has no line.
		struct FStepPlace
		{
			size_t Nth = 0, Line = 0;
		};
		std::string DrawStep(const FDocument& Step, const FStepPlace& Place, const FDrawing& On)
		{
			const std::string_view Name = TextAt(Step, "title");
			const std::string Legend = Name.empty() ? TagAround("legend", On.Own->With(EOwnWord::StepNth, Place.Nth), On, "unseen") : TagAround("legend", Name, On, {}, EditMark(On, "data-label", InLine(Place.Line, "title")));
			return std::format(R"({}<fieldset class="stage"{}>{}{})",
			                   Place.Nth > 1 ? "</fieldset>" : "",
			                   IsStep(Step) ? LineMark(On, Place.Line) : std::string(),
			                   Legend,
			                   TagAround("p", TextAt(Step, "hint"), On, {}, EditMark(On, "data-label", InLine(Place.Line, "hint"))));
		}

		// The words the script needs to show one step after the other.
		std::string StepWords(const FOwnWords& Own)
		{
			return Attribute("data-next", Own.TextOf(EOwnWord::Next)) + Attribute("data-back", Own.TextOf(EOwnWord::Back)) + Attribute("data-steps", Own.TextOf(EOwnWord::StepOf));
		}

		// Every step and question of a form. What stands above the first step is one as well.
		std::string DrawFormLines(const FDocument& Form, const FDrawing& On)
		{
			const std::string_view Id = TextAt(Form, "id");
			const FDocument& Asked = LinesOfForm(Form);
			const bool bSteps = std::ranges::any_of(Asked, IsStep);
			std::string Out;
			size_t Steps = 0;
			for (size_t Nth = 0; Nth < Asked.size(); ++Nth)
			{
				const bool bStep = IsStep(Asked[Nth]);
				if (bStep || (bSteps && Nth == 0))
				{
					++Steps;
					On.Join(Out, DrawStep(bStep ? Asked[Nth] : FDocument(), {.Nth = Steps, .Line = Nth}, On)); // untested (always so): as in a table
				}
				if (!bStep)
				{
					++On.Counted;
					FAsked Question{.Line = Nth, .Name = std::format("{}-{}", IsPlainId(Id) ? Id : std::string_view("q"), On.Counted), .Rule = {}};
					Question.Rule = DrawRule(Form, Nth, On);
					On.Join(Out, DrawQuestion(Asked[Nth], Question, On)); // untested (always so): as in a table
				}
			}
			return Out + (bSteps ? "</fieldset>" : "");
		}

		// A form is sent by the website's script (ScriptForms.h).
		std::string DrawForm(const FDocument& Item, const FDrawing& On)
		{
			const std::string_view Id = TextAt(Item, "id");
			const std::string_view Label = TextAt(Item, "label");
			std::string Out = std::format(R"(<form class="form" data-form="{}" data-edition="{}" data-path="{}" data-failed="{}"{}{}>)", IsPlainId(Id) ? Id : std::string_view(), FormEdition(Item), Escaped(On.Path), On.Say(EOwnWord::NotSent), Attribute("data-send", On.bForPeople ? PersonSendRoute : std::string_view()), std::ranges::any_of(LinesOfForm(Item), IsStep) ? StepWords(*On.Own) : std::string());
			Out += DrawFormLines(Item, On);
			Out += RobotsBox() + ScriptNote(On) + std::string(ProblemLine);
			On.bAsks = true;
			return Out + std::format(R"(<button class="button full" type="{}"{}>{}</button></form>)", On.bForEditor ? "button" : "submit", EditMark(On, "data-label", "label"), Label.empty() ? On.Say(EOwnWord::Send) : On.Words(Label));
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
			{"icon", DrawSign},
		});
	} // namespace

	std::string RobotsBox()
	{
		return R"(<label class="unseen" aria-hidden="true">Website<input name="website" tabindex="-1" autocomplete="off"></label>)";
	}

	std::string ScriptNote(const FDrawing& On)
	{
		return On.bForEditor ? std::string() : std::format("<noscript><p>{}</p></noscript>", On.Say(EOwnWord::NeedsScript));
	}

	std::string DrawPiece(const FDocument& Item, const FDrawing& On)
	{
		if (On.Brought != nullptr)
		{
			if (const auto Of = On.Brought->Html.find(&Item); Of != On.Brought->Html.end())
			{
				return Of->second;
			}
		}
		const auto Found = std::ranges::find(ByKind, TextAt(Item, "type"), &std::pair<std::string_view, FDrawIt>::first);
		return Found == ByKind.end() ? std::string() : Found->second(Item, On);
	}
} // namespace Website
