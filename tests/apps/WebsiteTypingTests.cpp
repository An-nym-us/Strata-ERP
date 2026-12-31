// The marks by which the editor finds what is typed and changed on the page itself: each word, number and picture of a page is led to
// by its path from the piece, menu entry or part it belongs to, each line of a list by its number, and visitors get none of it.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "worlds/LoginWorld.h"

#include <website/Render.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace WebsiteTests;

namespace
{
	// A mark as it is found on the page.
	struct FFoundMark
	{
		std::string Owner;      // the innermost piece, menu entry or part around it: "data-item p1"
		std::string Tag;        // of its element
		std::string Name, Path; // "data-label", "list.0.title"
		std::string Text;       // in its element as HTML writes it, a <br> as a line break and other elements left out
	};
	// An element that is open while a page is read: whose it is, and which marks its words belong to.
	struct FOpenElement
	{
		std::string Tag{}, Owner{};
		std::vector<size_t> Marks{};
	};

	// The value of an attribute of a start tag, "" where it has none.
	std::string ValueOf(const std::string& Start, const std::string& Name)
	{
		const std::string Before = " " + Name + "=\"";
		const size_t At = Start.find(Before);
		const size_t From = At + Before.size();
		return At == std::string::npos ? std::string() : Start.substr(From, Start.find('"', From) - From);
	}

	// Reads what stands in the body of a page.
	class FMarkReader
	{
	public:
		explicit FMarkReader(const std::string& Page)
		{
			const std::string Html = InTag(Page, "body");
			CHECK(!Html.empty());
			size_t At = Html.find('>') + 1;
			while (At < Html.size())
			{
				const size_t Start = std::min(Html.find('<', At), Html.size());
				Say(Html.substr(At, Start - At));
				const size_t End = std::min(Html.find('>', Start), Html.size());
				if (Start < End)
				{
					Take(Html.substr(Start + 1, End - Start - 1));
				}
				At = End + 1;
			}
			CHECK(Open.empty()); // each element that was opened is closed again
		}
		[[nodiscard]] const std::vector<FFoundMark>& Marks() const noexcept
		{
			return Found;
		}

	private:
		// Words belong to every mark they stand in.
		void Say(const std::string& Words)
		{
			for (const FOpenElement& Element : Open)
			{
				for (const size_t Mark : Element.Marks)
				{
					Found.at(Mark).Text += Words;
				}
			}
		}
		// A tag without its brackets.
		void Take(const std::string& Written)
		{
			static constexpr std::array<std::string_view, 6> Alone{{"br", "hr", "img", "input", "link", "meta"}};
			if (Written.starts_with('/'))
			{
				CHECK_EQ(Open.empty() ? std::string() : Open.back().Tag, Written.substr(1));
				Open.resize(Open.empty() ? 0 : Open.size() - 1);
				return;
			}
			FOpenElement Element{.Tag = Written.substr(0, Written.find(' ')), .Owner = Open.empty() ? std::string() : Open.back().Owner, .Marks = {}};
			for (const char* const Name : {"data-item", "data-entry", "data-part"})
			{
				const std::string Id = ValueOf(Written, Name);
				Element.Owner = Id.empty() ? Element.Owner : Name + (" " + Id);
			}
			for (const char* const Name : {"data-line", "data-words", "data-label", "data-long", "data-number", "data-picture"})
			{
				if (const std::string Path = ValueOf(Written, Name); !Path.empty())
				{
					Element.Marks.push_back(Found.size());
					Found.push_back({.Owner = Element.Owner, .Tag = Element.Tag, .Name = Name, .Path = Path, .Text = {}});
				}
			}
			if (Element.Tag == "br")
			{
				Say("\n");
			}
			if (!Written.ends_with('/') && std::ranges::find(Alone, Element.Tag) == Alone.end())
			{
				Open.push_back(Element);
			}
		}

		std::vector<FOpenElement> Open{};
		std::vector<FFoundMark> Found{};
	};

	// The marks of one owner in the order of the page, one in each line: "li line list.0", "span label list.0.title=Light".
	std::string MarksOf(const std::string& Html, const std::string& Owner)
	{
		std::string Out;
		const FMarkReader Read(Html);
		for (const FFoundMark& Mark : Read.Marks())
		{
			if (Mark.Owner == Owner)
			{
				const std::string Name = Mark.Name.substr(Mark.Name.find('-') + 1);
				Out += Mark.Tag + " " + Name + " " + Mark.Path + (Name == "line" || Name == "picture" ? "" : "=" + Mark.Text) + "\n";
			}
		}
		return Out;
	}
	// The same of a page with this one piece.
	std::string MarksOfPiece(const FWebsiteWorld& World, const FJsonDoc& Piece)
	{
		return MarksOf(World.Drawn(PageOf(FJsonDoc::array({Piece}))), "data-item p1");
	}

	// What a path leads to in a thing, as the editor goes there; nothing where it leads nowhere.
	FJsonDoc Reached(const FJsonDoc& Thing, const std::string& Path)
	{
		std::string Pointer = "/" + Path;
		std::ranges::replace(Pointer, '.', '/');
		const FJsonDoc::json_pointer Place(Pointer);
		return Thing.contains(Place) ? Thing.at(Place) : FJsonDoc();
	}
	std::string WordsAt(const FJsonDoc& Thing, const std::string& Path)
	{
		const FJsonDoc Value = Reached(Thing, Path);
		std::string Out = Value.is_string() ? Value.get<std::string>() : std::string();
		for (const FJsonDoc& Run : Value.is_array() ? Value : FJsonDoc::array())
		{
			Out += Run.at("t").get<std::string>();
		}
		return Out;
	}

	// Every text in a thing that is a word of its own, one after the other.
	void ForEachText(FJsonDoc& Thing, const std::function<void(const std::string&, FJsonDoc&)>& Do)
	{
		for (const auto& [Key, Value] : Thing.items())
		{
			if (Value.is_structured())
			{
				ForEachText(Value, Do);
			}
			else if (Value.is_string() && Key != "type")
			{
				Do(Key, Value);
			}
		}
	}

	void PieceMarkTests()
	{
		Run("website typing: each piece marks its words, numbers, pictures and lines by the way to them", []
		{
			const FWebsiteWorld World;
			const std::map<std::string, std::string> Expected{
				{"title", "h2 words text=Our workshop\n"},
				{"words", "div words text=Plain, bold and both.\n"},
				{"button", "typed-words label label=Go\na line list.0\ntyped-words label list.0.label=More about it\n"},
				{"picture", "span picture art\nfigcaption label below=Built here\n"},
				{"card", "span picture art\nh3 label title=Cargo\np words text=Carries a sofa.\n"},
				{"ticks", "li line list.0\nspan label list.0.title=Light\nli line list.1\nspan label list.1.title=Quiet\n"},
				{"number", "typed-words label before=over \nspan number value=1200\ntyped-words label after=+\nspan label title=bikes mended\n"},
				{"bars", "label line list.0\ntyped-words label list.0.title=Repairs\ntyped-words number list.0.share=70\n"},
				{"quote", "blockquote words text=Rides like new.\nspan picture art\nspan label who=A rider\n"},
				{"price", "h3 label title=Yearly care\nb label price=90\nsmall label per=a year\nli line list.0\nspan label list.0.title=Two services\na label label=Choose\n"},
				{"pairs", "h3 label heading=Opening hours\ndiv line list.0\ndt label list.0.title=Tuesday\ndd label list.0.value=9 to 18\n"},
				{"table", "tr line list.0\nth label list.0.cells.0=Bike\nth label list.0.cells.1=Lights\ntr line list.1\nth label list.1.cells.0=City\ntd label list.1.cells.1=Yes\ntr line list.2\nth label list.2.cells.0=Child\ntd label list.2.cells.1=–No\n"},
				{"questions", "details line list.0\nsummary label list.0.title=How long?\np long list.0.text=Two days.\nOften one.\n"},
				{"years", "li line list.0\nb label list.0.title=1987\np long list.0.text=The first frame.\n"},
				{"tabs", "input line list.0\nlabel line list.0\nlabel label list.0.title=Rent\ninput line list.1\nlabel line list.1\nlabel label list.1.title=Buy\np line list.0\np long list.0.text=By the day.\np line list.1\np long list.1.text=For good.\n"},
				{"slides", "li line list.0\na picture list.0.art\nh2 label list.0.title=Out there\n"},
				{"wall", "figure line list.0\nspan picture list.0.art\nfigcaption label list.0.title=Spares\n"},
				{"compare", "span picture art\nspan picture art2\n"},
				{"film", "span picture art\nb label title=How a frame is made\n"},
				{"map", "span picture art\nb label place=Mill Lane 1, Fernhill\n"},
				{"countdown", ""},
				{"line", ""},
				{"social", "li line list.0\nli line list.1\ntyped-words label list.1.title=Our corner\n"},
				{"share", ""},
				{"badge", "span label title=New\n"},
				{"running", "span label title=Open on Sundays in May\n"}, // the first of the two alone
				{"contents", "h3 label heading=On this page\n"},
				{"form", "div line list.0\ntyped-words label list.0.title=Bike\nsmall label list.0.hint=Its make\n" // above the first step stands a step that is no line
			             "div line list.1\ntyped-words label list.1.title=Story\ndiv line list.2\ntyped-words label list.2.title=Name\ndiv line list.3\ntyped-words label list.3.title=Mail\n"
			             "div line list.4\ntyped-words label list.4.title=Phone\ndiv line list.5\ntyped-words label list.5.title=Gears\ndiv line list.6\ntyped-words label list.6.title=Day\ndiv line list.7\ntyped-words label list.7.title=Size\n"
			             "fieldset line list.8\ntyped-words label list.8.title=Extras\nsmall label list.8.hint=Any\ndiv line list.9\ntyped-words label list.9.title=Agreed\nsmall label list.9.hint=Please\n"
			             "fieldset line list.10\nlegend label list.10.title=At last\np label list.10.hint=Nearly there\ndiv line list.11\ntyped-words label list.11.title=Colour\nbutton label label=Send it\n"},
				{"icon", ""}};
			for (const FJsonDoc& Piece : EveryPiece())
			{
				const std::string Type = Piece["type"].get<std::string>();
				CHECK_EQ(Type + "\n" + MarksOfPiece(World, Piece), Type + "\n" + (Expected.contains(Type) ? Expected.at(Type) : "is not in this list"));
			}
		});

		Run("website typing: whatever words a piece of any kind has for visitors can be typed where they stand", []
		{
			const FWebsiteWorld World;
			const std::string Typed = "Words of today";
			// Asked for in the panel alone: what is read out, said afterwards or chosen from, the answer a question waits for, and the name
			// only editors see.
			const std::array<std::string_view, 6> InPanel{{"over", "choices", "if_what", "alt", "name", "thanks"}};
			for (FJsonDoc Piece : EveryPiece())
			{
				const std::string Type = Piece["type"].get<std::string>();
				if (Type == "card")
				{
					Piece.erase("icon"); // its sign takes the place of the letter
				}
				ForEachText(Piece, [&](const std::string& Key, FJsonDoc& Value)
				{
					const FJsonDoc Before = Value;
					Value = Typed;
					const FRemote Answer = Draw(World.Writer, World.Home, PageOf(FJsonDoc::array({Piece})));
					if (Answer.Status == 200) // else it is no free text
					{
						const FMarkReader Read(Answer.Body.at("html").get<std::string>());
						const bool bLedTo = std::ranges::any_of(Read.Marks(), [&](const FFoundMark& Mark)
						{ return Mark.Owner == "data-item p1" && Mark.Text.find(Typed) != std::string::npos && Mark.Name != "data-line" && WordsAt(Piece, Mark.Path) == Mark.Text; });
						const bool bInPanel = std::ranges::find(InPanel, Key) != InPanel.end();
						CHECK_EQ(Type + " " + Key + (bLedTo || bInPanel ? "" : " has no mark that leads to it"), Type + " " + Key);
					}
					Value = Before;
				});
			}
		});

		Run("website typing: what stands beside marked words is not among them, and what somebody wrote stays text", []
		{
			const FWebsiteWorld World;
			const auto Piece = [&](const char* Says)
			{ return InTag(World.Drawn(PageOf(FJsonDoc::array({ParseJson(Says)}))), "main"); };
			for (const auto& [Says, Part] : std::vector<std::pair<const char*, std::string>>{
					 {R"({"type": "form", "id": "f1", "list": [{"title": "<b>\"", "needed": true}]})", R"(<label for="f1-1"><typed-words data-label="list.0.title">&lt;b&gt;&quot;</typed-words><i aria-hidden="true"> *</i></label>)"},
					 {R"({"type": "bars", "list": [{"title": "<b>\"", "share": 7}]})", R"(<span><typed-words data-label="list.0.title">&lt;b&gt;&quot;</typed-words><b><typed-words data-number="list.0.share">7</typed-words>%</b></span><progress max="100" value="7">7%</progress>)"},
					 {R"({"type": "number", "before": "<b>\"", "value": 7})", R"(<b><typed-words data-label="before">&lt;b&gt;&quot;</typed-words><span data-count data-number="value">7</span></b>)"},
					 {R"({"type": "running", "title": "<b>\""})", R"(<span data-label="title">&lt;b&gt;&quot;</span><span aria-hidden="true">&lt;b&gt;&quot;</span>)"},
					 {R"({"type": "card", "title": "a", "mark": "<b>\""})", R"(<span class="sign" data-label="mark">&lt;b&gt;&quot;</span>)"},
					 {R"({"type": "picture", "art": "bike", "below": "a"})", R"(<span class="frame shape-rounded" data-picture="art"><img )"},
				 })
			{
				CHECK_EQ(Drawn(Piece(Says), Part), Part);
			}
		});

		Run("website typing: lines are counted to the last, what is empty has a place where a new line begins, and what is not there has none", []
		{
			const FWebsiteWorld World;
			FJsonDoc Ticks{{"type", "ticks"}, {"list", FJsonDoc::array()}};
			CHECK_EQ(MarksOfPiece(World, Ticks), std::string());
			for (int Nth = 0; Nth < 40; ++Nth)
			{
				Ticks["list"].push_back({{"title", "a"}});
			}
			const std::string Full = MarksOfPiece(World, Ticks);
			CHECK(Full.ends_with("li line list.39\nspan label list.39.title=a\n") && !Has(Full, "list.40"));
			const std::string Cells = MarksOfPiece(World, ParseJson(R"({"type": "table", "list": [{"cells": ["", "", "", "", "", "", "", "a"]}]})"));
			CHECK(Cells.starts_with("tr line list.0\nth label list.0.cells.0=\nth label list.0.cells.1=\n") && Cells.ends_with("th label list.0.cells.7=a\n"));
			for (const auto& [Says, Marks] : std::vector<std::pair<const char*, std::string>>{
					 {R"({"type": "ticks", "list": [{}]})", "li line list.0\nspan label list.0.title=\n"},
					 {R"({"type": "pairs", "list": [{}]})", "div line list.0\ndt label list.0.title=\ndd label list.0.value=\n"},
					 {R"({"type": "bars", "list": [{}]})", "label line list.0\ntyped-words label list.0.title=\ntyped-words number list.0.share=0\n"},
					 {R"({"type": "questions", "list": [{}]})", "details line list.0\nsummary label list.0.title=\np long list.0.text=\n"},
					 {R"({"type": "form", "list": [{}, {"kind": "step"}]})", "div line list.0\ntyped-words label list.0.title=\nfieldset line list.1\nbutton label label=Send\n"},
					 {R"({"type": "number"})", "span number value=0\nspan label title=\n"},
					 {R"({"type": "picture"})", ""},
					 {R"({"type": "wall", "list": [{"title": "a"}]})", "figure line list.0\nfigcaption label list.0.title=a\n"},
				 })
			{
				CHECK_EQ(MarksOfPiece(World, ParseJson(Says)), Marks);
			}
		});
	}

	// What all pages share, with a menu that opens twice: narrow and wide.
	FJsonDoc SharedToType(const FWebsiteWorld& World)
	{
		FJsonDoc Shared = World.Shared();
		Shared["header"] = ParseJson(R"({"name": "Mill Bikes", "art": "bike", "label": "Write", "to": "/site/write"})");
		Shared["notice"] = ParseJson(R"({"title": "Closed on Friday"})");
		Shared["copyright"] = "Mill Bikes 2026";
		Shared["menu"] = ParseJson(R"([{"id": "m1", "title": "Home", "to": "/site"}, {"id": "m2", "title": "More", "list": [{"title": "Rent", "text": "not here", "art": "bike"}, {"to": "/site/new"}]},
		{"id": "m3", "title": "Wide", "wide": true, "list": [{"title": "Buy", "text": "For good", "art": "cargo"}]}])");
		return Shared;
	}

	void FrameMarkTests()
	{
		Run("website typing: the header, the menu in both its forms, the notice and the footer are marked as well", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = SharedToType(World);
			const std::string Page = World.Drawn(GoodContent(), Shared);
			const auto Twice = [](const std::string& Marks)
			{ return Marks + Marks; };
			CHECK_EQ(MarksOf(Page, "data-part header"), std::string("span picture art\nspan label name=Mill Bikes\na label label=Write\na label label=Write\n"));
			CHECK_EQ(MarksOf(Page, "data-part notice"), std::string("typed-words label title=Closed on Friday\n"));
			CHECK_EQ(MarksOf(Page, "data-part footer"), std::string("p label copyright=Mill Bikes 2026\n"));
			CHECK_EQ(MarksOf(Page, "data-entry m1"), Twice("typed-words label title=Home\n"));
			CHECK_EQ(MarksOf(Page, "data-entry m2"), Twice("typed-words label title=More\nli line list.0\nb label list.0.title=Rent\nli line list.1\nb label list.1.title=\n")); // one just added has a place to type in
			CHECK_EQ(MarksOf(Page, "data-entry m3"), Twice("typed-words label title=Wide\nli line list.0\nspan picture list.0.art\nb label list.0.title=Buy\nsmall label list.0.text=For good\n"));
			CHECK_EQ(MarksOf(Page, ""), std::string()); // no mark without somebody it belongs to
			Shared["notice"]["to"] = "/site/rides";
			CHECK_EQ(MarksOf(World.Drawn(GoodContent(), Shared), "data-part notice"), std::string("typed-words label title=Closed on Friday\n"));
			// A piece in the footer is its own, and the footer's own words are not the piece's.
			Shared["footer"] = PageOf(ParseJson(R"([{"id": "f1", "type": "ticks", "list": [{"title": "Ours"}]}])"), {{"id", "foot"}}).at("sections");
			CHECK_EQ(MarksOf(World.Drawn(GoodContent(), Shared), "data-item f1"), std::string("li line list.0\nspan label list.0.title=Ours\n"));
		});

		Run("website typing: visitors get no mark and no element made for one, and the words they get are those of the editor", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Content = PageOf(EveryPiece());
			const FJsonDoc Shared = SharedToType(World);
			World.Release(World.Home, Content, 0);
			World.Share(Shared, 0);
			for (const char* const Path : {"/site", "/site/none"})
			{
				const std::string Page = Visit(Path).Body;
				CHECK(FMarkReader(Page).Marks().empty());
				for (const char* const Mark : {"typed-words", "data-line", "data-words", "data-label=", "data-long", "data-number", "data-picture", "data-item", "data-entry", "data-part"})
				{
					CHECK_EQ(std::string(Has(Page, Mark) ? Mark : ""), std::string());
				}
			}
			CHECK(Has(Visit("/site").Body, R"(<li><a href="/site/new"></a></li>)")); // no element for a name that is not there
			const FMarkReader Read(World.Drawn(Content, Shared));
			CHECK(Read.Marks().size() > 100);
		});

		Run("website typing: on a page read from the right a number keeps one direction with what stands beside it", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = World.Shared();
			Shared["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "ar", "name": "AR"}])");
			const FJsonDoc Content = PageOf(ParseJson(R"([{"type": "number", "value": 12, "after": " km", "title": "By bike."}, {"type": "bars", "list": [{"title": "Repairs", "share": 70}]}])"));
			const FRemote Answer = AskAs(World.Writer, "POST", "/api/website/draw", {{"page", World.Home}, {"content", Content}, {"site", Shared}, {"language", "ar"}});
			CHECK_EQ(Answer.Error(), std::string());
			const std::string Html = Answer.Body.at("html").get<std::string>();
			for (const std::string& Part : {std::string(R"(<b><bdi dir="ltr"><span data-count data-number="value">12</span><typed-words data-label="after"> km</typed-words></bdi></b><span data-label="title"><bdi dir="ltr">By bike.</bdi></span>)"),
			                                std::string(R"(<typed-words data-label="list.0.title"><bdi dir="ltr">Repairs</bdi></typed-words><b><typed-words data-number="list.0.share">70</typed-words>%</b>)")})
			{
				CHECK_EQ(Drawn(Html, Part), Part);
			}
		});
	}

	void LengthTests()
	{
		Run("website typing: a page that everybody sees may be as long as it could be without marks, to the byte", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			FJsonDoc Shared = World.Shared();
			Shared["languages"] = ParseJson(R"([{"code": "en", "name": "English"}])");
			Shared["own_words"] = {{"en", {{"Yes", std::string(450, '<')}}}}; // each letter is written as four
			PutRaw("website", World.Site, "content", Strata::FValue(std::string_view(Shared.dump())));
			FJsonDoc Table{{"type", "table"}, {"list", FJsonDoc::array()}};
			for (int Line = 0; Line < 40; ++Line)
			{
				Table["list"].push_back({{"cells", {"+", "+", "+", "+", "+", "+", "+", "+"}}});
			}
			const auto Lettered = [&](size_t Letters)
			{
				const FJsonDoc Words{{"type", "words"}, {"text", FJsonDoc::array({{{"t", std::string(Letters, 'a')}}})}};
				return PageOf(FJsonDoc::array({Table, Table, Table, Table, Table, Table, Words}));
			};
			const auto Visited = [&](size_t Letters)
			{
				PutRaw("website_page", World.Home, "content", Strata::FValue(std::string_view(Lettered(Letters).dump())));
				return Visit("/site");
			};
			const size_t Before = Visited(1).Body.size();
			CHECK(Before > Website::LongestPage - 900000 && Before < Website::LongestPage);
			const size_t Room = Website::LongestPage - Before + 1;
			CHECK_EQ(Visited(Room).Body.size(), Website::LongestPage);
			CHECK_EQ(Visited(Room + 1).Status, 200); // it can have been published before there was a limit
			const size_t Shown = Website::LongestShown - Before + 1;
			CHECK_EQ(Visited(Shown).Body.size(), Website::LongestShown);
			CHECK_EQ(Visited(Shown + 1).Status, 503);
			const auto Published = [&](size_t Letters, int Based)
			{
				CHECK_EQ(Keep(World.Writer, World.Home, Lettered(Letters), Based).Error(), std::string());
				return Publish(World.Writer, World.Home, "", Based).Error();
			};
			CHECK_EQ(Published(Room, 1), std::string());
			CHECK_EQ(Published(Room + 1, 2), std::string("This page gets too long to be shown. Take something away from it, or make two pages of it."));
			// The longest of them is still a page in the editor, marks and all.
			const std::string Arranged = World.Drawn(Lettered(Room));
			CHECK(Arranged.size() > Website::LongestPage && Has(Arranged, "data-label=\"list.39.cells.7\""));
		});
	}

	void AppsWebsiteTypingTestsEach()
	{
		PieceMarkTests();
		FrameMarkTests();
		LengthTests();
	}
} // namespace

extern const FArea AppsWebsiteTypingTests;
constinit const FArea AppsWebsiteTypingTests("website typing", {}, AppsWebsiteTypingTestsEach);
