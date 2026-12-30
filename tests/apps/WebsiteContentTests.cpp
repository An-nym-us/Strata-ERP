// What a page of the website and what all pages share may hold: every kind of piece, what is refused and with which words, the
// limits, and where a link may lead.
#include "WebsiteGuideSite.h"
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/HeardLog.h"
#include "worlds/LoginWorld.h"
#include "worlds/RunningAddresses.h"

#include <studio/Documents.h>
#include <website/Drawn.h>
#include <website/Part.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

// An app that brings two kinds of pieces, one of which wants what every piece can say.
struct FBoxedPart : TModel<FBoxedPart>
{
	STRATA_MODEL_CLASS(FBoxedPart)
	static constexpr auto _inherit = "website.part";

	STRATA_METHOD("_apps", Apps)
	std::string Apps_Implementation(FSuper Super)
	{
		return Website::Joined(Super(), Studio::Parsed(R"(["tboxed"])"));
	}

	STRATA_METHOD("_kinds", Kinds)
	std::string Kinds_Implementation(FSuper Super, std::string_view App)
	{
		return App == "tboxed" ? R"([{"type": "tboxed.good", "label": "Good", "members": [{"key": "boxes", "kind": "flag", "label": "Boxes"}]}, {"type": "tboxed.odd", "label": "Odd", "members": [{"key": "box", "kind": "flag", "label": "Box"}]}])" : std::string(Super(App));
	}
};
STRATA_STATIC_APP(AppTboxed, "tboxed", "1.0", "website")
{
	App.Register<FBoxedPart>();
}

namespace
{
	// `Text`, or what was said instead: so a check that fails shows both.
	std::string Told(const std::string& Said, const std::string& Text)
	{
		return Has(Said, Text) ? Text : Said;
	}

	// What an editor is told who keeps this page, empty where it is taken.
	std::string Refusal(const FWebsiteWorld& World, const FJsonDoc& Content)
	{
		return Keep(World.Writer, World.Home, Content).Error();
	}
	std::string RefusalOfShared(const FWebsiteWorld& World, const FJsonDoc& Shared)
	{
		return KeepShared(World.Writer, World.Site, Shared).Error();
	}

	// A page with that one piece, which has this member.
	FJsonDoc With(const char* Type, const char* Member, const FJsonDoc& Value)
	{
		FJsonDoc Piece = PieceOf(Type);
		Piece[Member] = Value;
		return PageOf(FJsonDoc::array({Piece}));
	}
	FJsonDoc Repeated(const FJsonDoc& One, size_t Times)
	{
		FJsonDoc Out = FJsonDoc::array();
		for (size_t Nth = 0; Nth < Times; ++Nth)
		{
			Out.push_back(One);
		}
		return Out;
	}

	// What is said to who keeps this value at a certain place of a page, or of what all pages share.
	using FAnswering = std::function<std::string(const FJsonDoc&)>;

	// One of a few words: each of them is taken, and no other word, number or nothing.
	void CheckChosen(const FAnswering& Answer, const std::string& Key, const std::vector<const char*>& Words)
	{
		for (const char* const Word : Words)
		{
			CHECK_EQ(Key + " " + Word + ": " + Answer(Word), Key + " " + Word + ": ");
		}
		const std::string Other = "\"" + Key + "\" cannot be \"other\".";
		const std::string Unread = "\"" + Key + "\" cannot be read.";
		CHECK_EQ(Told(Answer("other"), Other), Other);
		CHECK_EQ(Told(Answer(1), Unread), Unread);
		CHECK_EQ(Told(Answer(nullptr), Unread), Unread);
	}
	// Yes or no, and nothing else.
	void CheckFlag(const FAnswering& Answer, const std::string& Key)
	{
		const std::string Unread = "\"" + Key + "\" cannot be read.";
		CHECK_EQ(Key + Answer(true) + Answer(false), Key);
		for (const FJsonDoc& Odd : {FJsonDoc(1), FJsonDoc("yes"), FJsonDoc()})
		{
			CHECK_EQ(Told(Answer(Odd), Unread), Unread);
		}
	}
	// A whole number from none to `Most`.
	void CheckNumber(const FAnswering& Answer, const std::string& Key, int Most)
	{
		const std::string Why = "\"" + Key + "\" is a whole number from 0 to " + std::to_string(Most) + ".";
		CHECK_EQ(Key + Answer(0) + Answer(Most), Key);
		for (const FJsonDoc& Odd : {FJsonDoc(-1), FJsonDoc(Most + 1), FJsonDoc(1.5), FJsonDoc("1"), FJsonDoc()})
		{
			CHECK_EQ(Told(Answer(Odd), Why), Why);
		}
	}

	// What pieces, sections and words can say of their looks, each word right and wrong.
	void LooksContentTests()
	{
		Run("website: what a piece says of its looks is one of a few words, a flag or a number", []
		{
			const FWebsiteWorld World;
			const auto Of = [&](const char* Type, const char* Key) -> FAnswering
			{
				return [&World, Type, Key](const FJsonDoc& Value)
				{ return Refusal(World, With(Type, Key, Value)); };
			};
			for (const char* const Type : {"picture", "slides", "wall"})
			{
				CheckChosen(Of(Type, "fit"), "fit", {"fill", "whole"});
			}
			CheckChosen(Of("picture", "phone_shape"), "phone_shape", {"usual", "own", "wide", "square", "tall"});
			CheckChosen(Of("wall", "arrangement"), "arrangement", {"even", "first", "uneven", "row"});
			CheckChosen(Of("wall", "gap"), "gap", {"usual", "none", "small", "large"});
			CheckChosen(Of("wall", "shape"), "shape", {"rounded", "plain"});
			CheckNumber(Of("wall", "beside"), "beside", 6);
			CheckChosen(Of("button", "size"), "size", {"usual", "small", "large"});
			CheckChosen(Of("icon", "size"), "size", {"mid", "small", "big", "huge"});
			CheckChosen(Of("icon", "colour"), "colour", {"main", "second", "spark", "ink"});
			CheckChosen(Of("icon", "ground"), "ground", {"none", "soft", "line", "full"});
			CheckChosen(Of("icon", "shape"), "shape", {"round", "rounded", "plain"});
			CheckChosen(Of("icon", "align"), "align", {"left", "middle", "right"});
			CheckChosen(Of("social", "looks"), "looks", {"names", "signs", "both"});
			CheckChosen(Of("share", "looks"), "looks", {"names", "signs", "both"});
			for (const auto& [Type, Key] : {std::pair{"picture", "new_tab"}, std::pair{"card", "new_tab"}, std::pair{"button", "new_tab"}, std::pair{"button", "wide"}, std::pair{"button", "icon_after"}, std::pair{"icon", "new_tab"}, std::pair{"social", "new_tab"}})
			{
				CheckFlag(Of(Type, Key), Key);
			}
			const std::vector<std::pair<FJsonDoc, const char*>> Wrong = {
				{With("share", "new_tab", true), "\"new_tab\" is not known here."}, // a button of ours, and no link
				{With("icon", "icon", "dragon"), R"("icon" cannot be "dragon".)"},
				{With("button", "icon", "dragon"), R"("icon" cannot be "dragon".)"},
				{With("icon", "to", "javascript:alert(1)"), "\"to\" cannot be \"javascript:alert(1)\"."},
				{With("icon", "alt", std::string(1001, 'a')), "\"alt\" is too long."},
				{With("ticks", "list", ParseJson(R"([{"title": "a", "icon": "dragon"}])")), R"(line 1: "icon" cannot be "dragon".)"},
				{With("social", "list", ParseJson(R"([{"site": "Other", "title": 5}])")), "line 1: \"title\" cannot be read."},
				{With("slides", "arrangement", "row"), "\"arrangement\" is not known here."},
			};
			for (const auto& [Content, Why] : Wrong)
			{
				CHECK_EQ(Told(Refusal(World, Content), Why), std::string(Why));
			}
			FJsonDoc Everywhere = FJsonDoc::array();
			for (const char* const Site : {"Facebook", "YouTube", "Bluesky", "Discord", "GitHub", "Reddit", "Snapchat", "Telegram", "Threads", "Vimeo", "Xing", "Other"})
			{
				Everywhere.push_back({{"site", Site}, {"title", "Ours"}});
			}
			CHECK_EQ(Refusal(World, With("social", "list", Everywhere)), std::string());
			CHECK_EQ(Refusal(World, With("price", "list", ParseJson(R"([{"title": "a", "icon": "star"}])"))), std::string()); // the same lines
		});

		Run("website: a button has two more beside it at the most, each checked as it is", []
		{
			const FWebsiteWorld World;
			const auto Beside = [&](const FJsonDoc& Lines)
			{ return Refusal(World, With("button", "list", Lines)); };
			const FAnswering Style = [&](const FJsonDoc& Value)
			{ return Beside(FJsonDoc::array({{{"style", Value}}})); };
			CHECK_EQ(Beside(FJsonDoc::array()) + Beside(Repeated({{"label", "a"}}, 2)), std::string());
			CHECK_EQ(Beside(Repeated({{"label", "a"}}, 3)), std::string("Section 1, item 1: there are more than 2 of \"list\"."));
			CHECK_EQ(Beside(FJsonDoc::array({{{"label", "a"}}, {{"to", "javascript:alert(1)"}}})), std::string("Section 1, item 1, line 2: \"to\" cannot be \"javascript:alert(1)\"."));
			CHECK_EQ(Beside(ParseJson(R"([{"icon": "dragon"}])")), std::string("Section 1, item 1, line 1: \"icon\" cannot be \"dragon\"."));
			CHECK_EQ(Beside(ParseJson(R"([{"size": "large"}])")), std::string("Section 1, item 1, line 1: \"size\" is not known here.")); // one size for all of them
			CheckChosen(Style, "style", {"full", "line", "spark"});
			for (const char* const Key : {"icon_after", "new_tab"})
			{
				const FAnswering Flag = [&](const FJsonDoc& Value)
				{
					FJsonDoc Line = FJsonDoc::object();
					Line[Key] = Value;
					return Beside(FJsonDoc::array({Line}));
				};
				CheckFlag(Flag, Key);
			}
		});

		Run("website: every piece says where it stands and what box is behind it, and a section its height, width, room and shade", []
		{
			const FWebsiteWorld World;
			const auto At = [&](const std::string& Place) -> FAnswering
			{
				return [&World, Place](const FJsonDoc& Value)
				{ return Refusal(World, Changed("/sections/0/" + Place, Value)); };
			};
			const auto OfPiece = [&](const char* Key, const std::vector<const char*>& Words)
			{ CheckChosen(At(std::string("items/2/") + Key), Key, Words); };
			const auto OfSection = [&](const char* Key, const std::vector<const char*>& Words)
			{ CheckChosen(At(Key), Key, Words); };
			OfPiece("stands", {"", "top", "middle", "bottom"});
			OfPiece("box", {"", "ground", "soft", "main", "spark", "dark"});
			OfPiece("box_line", {"", "thin", "thick"});
			OfPiece("box_corner", {"", "square", "little", "much"});
			OfPiece("box_shadow", {"", "soft", "strong"});
			OfPiece("box_room", {"", "none", "small", "large"});
			OfSection("height", {"", "half", "most", "whole"});
			OfSection("stands", {"middle", "top", "bottom"});
			OfSection("width", {"page", "narrow", "wide", "edge"});
			OfSection("apart", {"usual", "none", "small", "large"});
			OfSection("shade", {"usual", "none", "little", "much", "full"});
			OfSection("shade_in", {"", "main", "second", "spark", "ground"});
			OfSection("focus", {"", "middle", "top", "bottom", "left", "right"});
			CheckNumber(At("room_above"), "room_above", 8);
			CheckNumber(At("room_below"), "room_below", 8);
		});

		Run("website: a run of words has looks of its own, and begins a line of a list but in a title", []
		{
			const FWebsiteWorld World;
			const auto In = [&](const char* Type, const char* Key) -> FAnswering
			{
				return [&World, Type, Key](const FJsonDoc& Value)
				{
					FJsonDoc Words{{"t", "a"}};
					Words[Key] = Value;
					return Refusal(World, With(Type, "text", FJsonDoc::array({Words})));
				};
			};
			for (const char* const Key : {"b", "i", "m", "u", "s", "new_tab"})
			{
				CheckFlag(In("title", Key), Key);
			}
			CheckChosen(In("title", "size"), "size", {"", "small", "large", "larger", "largest"});
			CheckChosen(In("title", "colour"), "colour", {"", "main", "second", "spark"});
			for (const char* const Type : {"words", "card", "quote"})
			{
				CheckChosen(In(Type, "begins"), "begins", {"", "dot", "number", "words"});
			}
			for (const std::string Word : {"dot", "number", "words", ""}) // not even the one that means nothing
			{
				CHECK_EQ(In("title", "begins")(Word), "Section 1, item 1: \"begins\" cannot be \"" + Word + "\".");
			}
			CHECK_EQ(In("words", "to")(""), std::string("Section 1, item 1: \"to\" cannot be \"\"."));
			CHECK_EQ(In("words", "to")(5), std::string("Section 1, item 1: \"to\" cannot be read."));
		});

		// That every key of a run stands in the rules is asked of the server's own table in website-editor.test.mjs.
		Run("website: an assistant is told each word a run can say of its looks, and no place of the rules is left empty", []
		{
			const FWebsiteWorld World;
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			constexpr TMethod<std::string_view(int64_t, std::string_view, std::string_view)> TellAssistant{"_tell_assistant"};
			const std::string Page = GoodContent().dump();
			const std::string Rules = FJsonDoc::parse(TellAssistant(Env["website.page.version"], World.Home, Page, "")).at("rules").get<std::string>();
			CHECK(Has(Rules, R"("size" ("small", "large", "larger", "largest"), "colour" ("main", "second", "spark"),)") && Has(Rules, R"("begins" ("dot", "number", "words") stands)"));
			for (const char Digit : std::string_view("0123456789")) // a place where nothing was filled in
			{
				CHECK(!Has(Rules, std::string("{") + Digit));
			}
		});

		Run("website: a title has 5,000 runs at the most, one for each byte it may have, and other words as many as before there was a limit", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(Refusal(World, With("title", "text", Repeated({{"t", "a"}}, 5000))), std::string());
			CHECK_EQ(Refusal(World, With("title", "text", Repeated({{"t", ""}}, 5001))), std::string("Section 1, item 1: there are more than 5000 of \"text\"."));
			FJsonDoc Runs = Repeated({{"t", "a"}}, 5002);
			Runs.back() = {{"t", "the end"}, {"b", true}};
			for (const char* const Type : {"words", "card", "quote"})
			{
				const FJsonDoc Page = With(Type, "text", Runs);
				CHECK_EQ(Refusal(World, Page), std::string());
				CHECK(Has(World.Drawn(Page), "aaa<strong>the end</strong>"));
			}
			CHECK_EQ(Publish(World.Writer, World.Home, "", 0).Error(), std::string());
		});

		Run("website: a kind of another app that wants a member every piece has is left out, and the log says why", []
		{
			const FWebsiteWorld World({"tboxed"});
			const FHeardLog Log;
			const FJsonDoc Parts = AskAs(World.Writer, "GET", "/api/website/kit").Body["parts"];
			CHECK(Parts.size() == 1 && Parts[0]["type"] == "tboxed.good");
			CHECK(Has(Log.Text(), R"(the kind of pieces "tboxed.odd" of "tboxed" is left out: "box" cannot be the key of a member)"));
		});
	}

	void PageContentTests()
	{
		Run("website: what a page cannot hold is refused, with the place and what is wrong", []
		{
			const FWebsiteWorld World;
			const std::string First = "/sections/0/items/0/";
			const std::string Second = "/sections/0/items/1/";
			const std::string Third = "/sections/0/items/2/";
			const std::string Fourth = "/sections/0/items/3/";
			const std::string Fifth = "/sections/0/items/4/";
			FJsonDoc TwoAlike = GoodContent();
			TwoAlike["sections"].push_back(TwoAlike["sections"][0]);
			FJsonDoc NoSpan = GoodContent();
			NoSpan["sections"][0]["items"][0].erase("span");
			const std::vector<std::pair<FJsonDoc, const char*>> Wrong = {
				{FJsonDoc(FJsonDoc::value_t::array), "The page cannot be read."},
				{FJsonDoc(FJsonDoc::value_t::object), "The page: \"sections\" is missing."},
				{Changed("/look", "night"), "The page: \"look\" is not known here."},
				{Changed("/sections", "none"), "The page: \"sections\" cannot be read."},
				{Changed("/sections/0", 7), "Section 1 cannot be read."},
				{Changed("/sections/0/background", "art:none"), R"(Section 1: "background" cannot be "art:none".)"},
				{Changed("/sections/0/background", "art:file:0"), R"(Section 1: "background" cannot be "art:file:0".)"},
				{Changed("/sections/0/background", "hills"), R"(Section 1: "background" cannot be "hills".)"},
				{Changed("/sections/0/room", "huge"), R"("room" cannot be "huge".)"},
				{Changed("/sections/0/edge", "torn"), R"("edge" cannot be "torn".)"},
				{Changed("/sections/0/appear", "jump"), R"("appear" cannot be "jump".)"},
				{Changed("/sections/0/ink", "red"), R"("ink" cannot be "red".)"},
				{Changed("/sections/0/pattern", "stars"), R"(Section 1: "pattern" cannot be "stars".)"},
				{Changed("/sections/0/window", "always"), R"(Section 1: "window" cannot be "always".)"},
				{Changed("/sections/0/wait", 601), "\"wait\""},
				{Changed("/sections/0/fades", "yes"), "\"fades\" cannot be read."},
				{Changed("/sections/0/yes", 1), "\"yes\" cannot be read."},
				{Changed("/sections/0/hide_on", "tablet"), R"(Section 1: "hide_on" cannot be "tablet".)"},
				{Changed("/sections/0/still", "yes"), "Section 1: \"still\" cannot be read."},
				{Changed("/sections/0/name", 5), "Section 1: \"name\" cannot be read."},
				{Changed("/sections/0/id", "a b"), R"("id" cannot be "a b".)"},
				{Changed("/sections/0/id", ""), R"("id" cannot be "".)"},
				{Changed("/sections/0/id", std::string(41, 'a')), R"("id" cannot be "...".)"},
				{Changed("/sections/0/id", "i1"), "Section 1, item 1: the id \"i1\" is on this page already."},
				{TwoAlike, "Section 2: the id \"s1\" is on this page already."},
				{Changed(First, nullptr), "Section 1, item 1: \"\" is not known here."},
				{Changed(First + "type", "script"), R"(Section 1, item 1: "type" cannot be "script".)"},
				{Changed(First + "type", "words"), "Section 1, item 1: \"size\" is not known here."},
				{NoSpan, "Section 1, item 1: \"span\" is missing."},
				{Changed(First + "size", "vast"), R"("size" cannot be "vast".)"},
				{Changed(First + "align", "up"), R"("align" cannot be "up".)"},
				{Changed(First + "col", 0), "\"col\" is a whole number from 1 to 12."},
				{Changed(First + "col", 1.5), "\"col\" is a whole number from 1 to 12."},
				{Changed(First + "col", "1"), "\"col\" is a whole number from 1 to 12."},
				{Changed(First + "col", 2), "Section 1, item 1: it reaches past the last of the twelve columns."},
				{Changed(First + "span", 13), "\"span\" is a whole number from 1 to 12."},
				{Changed(First + "row", 61), "\"row\" is a whole number from 1 to 60."},
				{Changed(First + "row", UINT64_MAX), "\"row\" is a whole number from 1 to 60."},
				{Changed(First + "rows", 31), "\"rows\" is a whole number from 1 to 30."},
				{Changed(First + "phone", 0), "\"phone\" is a whole number from 1 to 200."},
				{Changed(First + "phone", 201), "\"phone\" is a whole number from 1 to 200."},
				{Changed(First + "hide_on", "tablet"), R"(Section 1, item 1: "hide_on" cannot be "tablet".)"},
				{Changed(First + "text", "plain"), "\"text\" cannot be read."},
				{Changed(First + "text", FJsonDoc::array({"plain"})), "Section 1, item 1 cannot be read."},
				{Changed(First + "text", ParseJson(R"([{"b": true}])")), "\"t\" is missing."},
				{Changed(First + "text", ParseJson(R"([{"t": 1}])")), "\"t\" cannot be read."},
				{Changed(First + "text", ParseJson(R"([{"t": "a\u0000b"}])")), "\"t\" cannot be read."},
				{Changed(First + "text", ParseJson(R"([{"t": "a", "x": true}])")), "\"x\" is not known here."},
				{Changed(First + "text", ParseJson(R"([{"t": "a", "b": 1}])")), "\"b\" cannot be read."},
				{Changed(First + "text", ParseJson(R"([{"t": "a", "i": "yes"}])")), "\"i\" cannot be read."},
				{Changed(First + "text", ParseJson(R"([{"t": "a", "m": "yes"}])")), "\"m\" cannot be read."},
				{Changed(Second + "text/0/to", "javascript:alert(1)"), "Section 1, item 2: \"to\" cannot be \"javascript:alert(1)\"."},
				{Changed(Second + "text/0/to", ""), R"("to" cannot be "".)"},
				{Changed(Third + "to", "javascript:alert(1)"), "Section 1, item 3: \"to\" cannot be \"javascript:alert(1)\"."},
				{Changed(Third + "style", "round"), R"("style" cannot be "round".)"},
				{Changed(Third + "label", std::string(1001, 'a')), "Section 1, item 3: \"label\" is too long."},
				{Changed(Third + "label", ParseJson(R"("a\u0000b")")), "\"label\" cannot be read."},
				{Changed(Fourth + "art", "none"), R"(Section 1, item 4: "art" cannot be "none".)"},
				{Changed(Fourth + "art", "file:"), R"("art" cannot be "file:".)"},
				{Changed(Fourth + "art", "file:12"), R"("art" cannot be "file:12".)"},
				{Changed(Fourth + "art", "file:7/../8"), R"("art" cannot be "file:7/../8".)"},
				{Changed(Fourth + "shape", "oval"), R"("shape" cannot be "oval".)"},
				{Changed(Fifth + "to", "//example.com"), R"("to" cannot be "//example.com".)"},
				{Changed(Fifth + "fill", "dark"), R"("fill" cannot be "dark".)"},
			};
			for (const auto& [Content, Why] : Wrong)
			{
				const FRemote Answer = Keep(World.Writer, World.Home, Content);
				CHECK_EQ(Answer.Status, 422);
				CHECK_EQ(Told(Answer.Error(), Why), std::string(Why));
			}
			CHECK(WorkOn(World.Writer, World.Home)["draft"].is_null());
		});

		Run("website: a piece of every kind is taken with all it can say, and with nothing said, and comes back as it was", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Full = PageOf(EveryPiece());
			CHECK_EQ(Refusal(World, Full), std::string());
			CHECK(WorkOn(World.Writer, World.Home)["draft"]["content"] == Full);
			FJsonDoc Bare = FJsonDoc::array();
			for (const FJsonDoc& Piece : EveryPiece())
			{
				Bare.push_back({{"type", Piece["type"]}});
			}
			CHECK_EQ(Refusal(World, PageOf(Bare)), std::string());
		});

		Run("website: what a piece of each kind cannot say is refused, a line of its list with its number", []
		{
			const FWebsiteWorld World;
			const auto Lined = [](const char* Type, const FJsonDoc& Line)
			{ return With(Type, "list", FJsonDoc::array({Line})); };
			const std::vector<std::pair<FJsonDoc, const char*>> Wrong = {
				{With("picture", "hover", "spin"), R"("hover" cannot be "spin".)"},
				{With("picture", "large", 1), "\"large\" cannot be read."},
				{With("card", "icon", "dragon"), R"("icon" cannot be "dragon".)"},
				{With("card", "size", "big"), "\"size\" is not known here."},
				{With("ticks", "list", "Light"), "\"list\" cannot be read."},
				{Lined("ticks", "Light"), "Section 1, item 1, line 1 cannot be read."},
				{Lined("ticks", {{"text", "x"}}), "Section 1, item 1, line 1: \"text\" is not known here."},
				{With("ticks", "list", ParseJson(R"([{"title": "a"}, {"title": 2}])")), "Section 1, item 1, line 2: \"title\" cannot be read."},
				{With("number", "value", -1), "\"value\" is a whole number from 0 to 999999999."},
				{With("number", "value", 1000000000), "\"value\" is a whole number from 0 to 999999999."},
				{Lined("bars", {{"title", "a"}, {"share", 101}}), "line 1: \"share\" is a whole number from 0 to 100."},
				{With("price", "best", "yes"), "\"best\" cannot be read."},
				{Lined("table", {{"cells", "a"}}), "line 1: \"cells\" cannot be read."},
				{Lined("table", {{"cells", {1}}}), "line 1: \"cells\" cannot be read."},
				{Lined("table", {{"cells", {ParseJson(R"("a\u0000b")")}}}), "line 1: \"cells\" cannot be read."},
				{Lined("table", {{"cells", {std::string(1001, 'a')}}}), "line 1: \"cells\" is too long."},
				{Lined("table", {{"cells", Repeated("a", 9)}}), "line 1: there are more than 8 of \"cells\"."},
				{Lined("questions", {{"title", "a"}, {"text", std::string(5001, 'a')}}), "line 1: \"text\" is too long."},
				{With("tabs", "list", Repeated({{"title", "a"}}, 13)), "there are more than 12 of \"list\"."},
				{With("years", "list", Repeated({{"title", "a"}}, 41)), "there are more than 40 of \"list\"."},
				{Lined("slides", {{"art", "none"}}), R"(line 1: "art" cannot be "none".)"},
				{Lined("wall", {{"to", "javascript:alert(1)"}}), "line 1: \"to\" cannot be \"javascript:alert(1)\"."},
				{With("compare", "art2", "none"), R"("art2" cannot be "none".)"},
				{With("film", "from", "elsewhere"), R"("from" cannot be "elsewhere".)"},
				{With("film", "film", "abc?autoplay=1"), R"("film" cannot be "abc?autoplay=1".)"},
				{With("film", "film", std::string(41, 'a')), R"("film" cannot be "...".)"},
				{With("line", "style", "zigzag"), R"("style" cannot be "zigzag".)"},
				{Lined("social", {{"site", "Elsewhere"}}), R"(line 1: "site" cannot be "Elsewhere".)"},
				{Lined("share", {{"way", "Carrier pigeon"}}), R"(line 1: "way" cannot be "Carrier pigeon".)"},
				{With("picture", "filter", "blue"), R"("filter" cannot be "blue".)"},
				{With("picture", "focus", "nose"), R"("focus" cannot be "nose".)"},
				{With("badge", "text", "a"), "\"text\" is not known here."},
			};
			for (const auto& [Content, Why] : Wrong)
			{
				CHECK_EQ(Told(Refusal(World, Content), Why), std::string(Why));
			}
			CHECK_EQ(Refusal(World, Lined("questions", {{"title", "a"}, {"text", std::string(5000, 'a')}})), std::string());
			CHECK_EQ(Refusal(World, Lined("table", {{"cells", Repeated(std::string(1000, 'a'), 8)}})), std::string());
			CHECK_EQ(Refusal(World, With("tabs", "list", Repeated({{"title", "a"}}, 12))), std::string());
			CHECK_EQ(Refusal(World, With("years", "list", Repeated({{"title", "a"}}, 40))), std::string());
			CHECK_EQ(Refusal(World, With("number", "value", 999999999)), std::string());
		});

		Run("website: a form has ten steps at the most, which ask nothing, and a key names one question", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Step{{"title", "Next"}, {"kind", "step"}, {"hint", "a"}};
			const auto Asking = [](const FJsonDoc& Lines)
			{ return With("form", "list", Lines); };
			CHECK_EQ(Refusal(World, Asking(Repeated(Step, 10))), std::string());
			CHECK_EQ(Refusal(World, Asking(Repeated(Step, 11))), std::string("Section 1, item 1: there are more than 10 of \"step\"."));
			for (const auto& [Key, Value] : std::vector<std::pair<const char*, FJsonDoc>>{{"needed", true}, {"choices", "a"}, {"key", "a"}, {"if_key", "a"}, {"if_how", "is"}, {"if_what", "a"}})
			{
				FJsonDoc Odd = Step;
				Odd[Key] = Value;
				CHECK_EQ(Refusal(World, Asking(FJsonDoc::array({{{"title", "a"}}, Odd}))), "Section 1, item 1, line 2: \"" + std::string(Key) + "\" is not known here.");
			}
			const auto Keyed = [](const char* One, const char* Other)
			{ return FJsonDoc::array({{{"title", "a"}, {"key", One}}, {{"title", "b"}, {"key", Other}}}); };
			CHECK_EQ(Refusal(World, Asking(Keyed("k", "l"))), std::string());
			CHECK_EQ(Refusal(World, Asking(Keyed("", ""))), std::string());
			CHECK_EQ(Refusal(World, Asking(Keyed("k", "k"))), std::string("Section 1, item 1, line 2: \"key\" cannot be \"k\"."));
			const FJsonDoc Two = PageOf(FJsonDoc::array({PieceOf("form"), PieceOf("form")})); // each form has names of its own
			CHECK_EQ(Refusal(World, Two), std::string());
		});

		Run("website: a question waits for an answer in one of four ways, named in one line", []
		{
			const FWebsiteWorld World;
			const auto Waiting = [](const char* Key, const FJsonDoc& Value)
			{ return With("form", "list", FJsonDoc::array({{{"title", "a"}, {Key, Value}}})); };
			for (const char* const How : {"is", "not", "any", "none"})
			{
				CHECK_EQ(Refusal(World, Waiting("if_how", How)), std::string());
			}
			CHECK_EQ(Refusal(World, Waiting("if_how", "over")), std::string("Section 1, item 1, line 1: \"if_how\" cannot be \"over\"."));
			CHECK_EQ(Told(Refusal(World, Waiting("if_key", "a b")), "\"if_key\" cannot be \"a b\"."), std::string("\"if_key\" cannot be \"a b\"."));
			CHECK_EQ(Refusal(World, Waiting("if_what", 1)), std::string("Section 1, item 1, line 1: \"if_what\" cannot be read."));
			CHECK_EQ(Refusal(World, Waiting("if_what", std::string(5000, 'a'))), std::string());
			CHECK_EQ(Refusal(World, Waiting("if_what", std::string(5001, 'a'))), std::string("Section 1, item 1, line 1: \"if_what\" is too long."));
			CHECK_EQ(Refusal(World, Waiting("if_what", "a b \xc3\xa9~")), std::string());
			for (const char* const Odd : {"a\nb", "a\x1f", "\x7f"})
			{
				CHECK(Has(Refusal(World, Waiting("if_what", Odd)), "\"if_what\" cannot be "));
			}
		});

		Run("website: a form nobody could answer stays a draft, on a page and in the footer", []
		{
			const FWebsiteWorld World;
			const std::pair<const char*, std::string> Forms[] = {
				{R"([{"title": "One", "kind": "step"}, {"title": "Two", "kind": "step"}])", "\"Booking\" has steps, but asks nothing. Add a question to it."},
				{R"([{"title": "Colour", "if_key": "gone", "if_how": "any"}])", R"("Booking": the question "Colour" waits for an answer that nobody can give. Say again when it is asked.)"},
				{R"([{"title": "Size", "kind": "one", "choices": "S", "key": "k"}, {"title": "Colour", "if_key": "k", "if_what": "L"}])", R"("Booking": the question "Colour" waits for an answer that nobody can give. Say again when it is asked.)"},
				{R"([])", ""},
				{R"([{"title": "One", "kind": "step"}, {"title": "Size", "kind": "one", "choices": "S", "key": "k"}, {"title": "Colour", "if_key": "k", "if_what": "S"}])", ""},
			};
			for (const auto& [Lines, Why] : Forms)
			{
				const FJsonDoc Page = PageOf(FJsonDoc::array({{{"type", "form"}, {"name", "Booking"}, {"list", ParseJson(Lines)}}}));
				const int Published = WorkOn(World.Writer, World.Home).at("published").get<int>();
				CHECK_EQ(Keep(World.Writer, World.Home, Page, Published).Error(), std::string());
				CHECK_EQ(Publish(World.Writer, World.Home, "", Published).Error(), Why);
			}
			FJsonDoc Shared = World.Shared();
			Shared["footer"] = PageOf(FJsonDoc::array({{{"type", "form"}, {"list", ParseJson(Forms[0].first)}}})).at("sections");
			CHECK_EQ(RefusalOfShared(World, Shared), std::string());
			CHECK_EQ(AskShared(World.Writer, "publish", FJsonDoc::array({World.Site, "", 0})).Error(), std::string("\"Form\" has steps, but asks nothing. Add a question to it."));
			CHECK(!MarkIn(AskShared(World.Writer, "work_on", FJsonDoc::array({World.Site}))).empty()); // the draft is still there
		});

		Run("website: a countdown runs to a day there is", []
		{
			const FWebsiteWorld World;
			for (const char* const Good : {"", "2027-01-31 00:00", "2028-02-29 23:59"})
			{
				CHECK_EQ(Refusal(World, With("countdown", "until", Good)), std::string());
			}
			for (const std::string Bad : {"2027-02-29 12:00", "2027-13-01 12:00", "2027-00-01 12:00", "2027-01-32 12:00", "2027-01-31 24:00", "2027-01-31 12:60", "2027-01-31", "2027-01-31T12:00", "2027-01-31 12:00:00", "27-01-31 12:00", "tomorrow", "2027-01-3a 12:00"})
			{
				CHECK_EQ(Told(Refusal(World, With("countdown", "until", Bad)), "\"until\" cannot be \"" + Bad + "\"."), "\"until\" cannot be \"" + Bad + "\".");
			}
		});

		Run("website: content is taken up to its limits, and refused one past them", []
		{
			const FWebsiteWorld World;
			const auto Many = [](size_t Sections, size_t Items)
			{
				FJsonDoc Out{{"sections", FJsonDoc::array()}};
				for (size_t Section = 0; Section < Sections; ++Section)
				{
					FJsonDoc One{{"id", "s" + std::to_string(Section)}, {"background", "ground"}, {"items", FJsonDoc::array()}};
					for (size_t Item = 0; Item < Items; ++Item)
					{
						One["items"].push_back({{"id", "i" + std::to_string(Section) + "-" + std::to_string(Item)}, {"type", "words"}, {"col", 12}, {"span", 1}, {"row", 60}, {"rows", 30}, {"phone", 200}});
					}
					Out["sections"].push_back(One);
				}
				return Out;
			};
			CHECK_EQ(Refusal(World, Many(60, 0)), std::string());
			CHECK_EQ(Refusal(World, Many(1, 200)), std::string());
			CHECK_EQ(Refusal(World, Many(61, 0)), std::string("The page: there are more than 60 of \"sections\"."));
			CHECK_EQ(Refusal(World, Many(1, 201)), std::string("Section 1: there are more than 200 of \"items\"."));
			CHECK_EQ(Refusal(World, Changed("/sections/0/id", std::string(40, '_'))), std::string());
			CHECK_EQ(Refusal(World, Changed("/sections/0/items/2/label", std::string(1000, 'a'))), std::string());
			CHECK_EQ(Refusal(World, Changed("/sections/0/background", "art:parts")), std::string());
			// Nested without end, and no JSON at all: refused by what reads it, before anything goes down into it.
			const std::string Deep = R"({"sections": )" + std::string(400000, '[') + std::string(400000, ']') + "}";
			CHECK_EQ(Ask(World.Writer, "keep_draft", FJsonDoc::array({World.Home, Deep, 0, ""})).Status, 422);
			CHECK_EQ(Ask(World.Writer, "keep_draft", FJsonDoc::array({World.Home, "{", 0, ""})).Status, 422);
		});

		Run("website: brackets are counted where they are none of a text's, and 32 within each other are the most", []
		{
			const auto Nested = [](size_t Within) // the outermost
			{ return R"([")" + std::string(R"(a\"[)") + "\"," + std::string(Within, '[') + std::string(Within, ']') + "]"; };
			CHECK(Studio::Parsed(Nested(31)).is_array());
			CHECK_ERROR("cannot be read", Studio::Parsed(Nested(32)));
			CHECK_EQ(Studio::Parsed("\"" + std::string(40, '[') + "\"").get<std::string>(), std::string(40, '['));
		});

		Run("website: a document somebody sends has 150,000 parts at the most, and what is kept is read whatever it has", []
		{
			const auto Many = [](const std::string& One, size_t Times)
			{
				std::string Out = "[";
				for (size_t Nth = 0; Nth < Times; ++Nth)
				{
					Out += One + ",";
				}
				return Out + "0]";
			};
			CHECK_EQ(Studio::Received(Many("0", 149999)).size(), size_t(150000));
			CHECK_ERROR("cannot be read", Studio::Received(Many("0", 150000)));
			CHECK_EQ(Studio::Parsed(Many("0", 150000)).size(), size_t(150001));
			for (const char* Empty : {"[]", "{}"}) // two signs each
			{
				CHECK_EQ(Studio::Received(Many(Empty, 74999)).size(), size_t(75000));
				CHECK_ERROR("cannot be read", Studio::Received(Many(Empty, 75000)));
			}
		});

		Run("website: the lists of a page have 5,000 lines and cells together, and a page that has more already is still drawn", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Table{{"type", "table"}, {"list", Repeated({{"cells", Repeated("a", 7)}}, 25)}}; // 25 lines and 175 cells
			FJsonDoc const Page = PageOf(Repeated(Table, 25));
			CHECK_EQ(Refusal(World, Page), std::string());
			FJsonDoc OneCell = Page;
			FJsonDoc OneLine = Page;
			OneCell["sections"][0]["items"][24]["list"][24]["cells"].push_back("a");
			OneLine["sections"][0]["items"][24]["list"].push_back({{"cells", FJsonDoc::array()}});
			for (const FJsonDoc& More : {OneCell, OneLine})
			{
				CHECK_EQ(Refusal(World, More), std::string("Section 1, item 25, line 25: the lists, tables and questions of one page have more than 5000 lines and cells together."));
			}
			World.Release(World.Home, Page, 0);
			OneCell["sections"][0]["items"][0]["list"][0]["cells"][0] = "one too many";
			PutRaw("website_page", World.Home, "content", OneCell.dump());
			CHECK(Has(Visit("/site").Body, "one too many"));
		});

		Run("website: what is repeated on a page cannot make it longer without end", []
		{
			const FWebsiteWorld World;
			const auto Heading = [](size_t Long)
			{ return Saying(FJsonDoc::array({{{"t", std::string(Long, 'a')}}, {{"t", "b"}}})); };
			CHECK_EQ(Refusal(World, Heading(4999)), std::string());
			CHECK_EQ(Refusal(World, Heading(5000)), std::string("Section 1, item 1: \"text\" is too long."));
			CHECK_EQ(Refusal(World, PageOf(FJsonDoc::array({{{"type", "words"}, {"text", FJsonDoc::array({{{"t", std::string(6000, 'a')}}})}}}))), std::string());
			CHECK_EQ(Refusal(World, PageOf(Repeated({{"type", "contents"}}, 3))), std::string());
			CHECK_EQ(Refusal(World, PageOf(Repeated({{"type", "contents"}}, 4))), std::string("Section 1, item 4: there are more than 3 of \"contents\"."));
			// 200 places of 5000 bytes each are as long as a page can be; one more letter is too much.
			FJsonDoc Page = PageOf(FJsonDoc::array({{{"type", "table"}, {"list", Repeated({{"cells", Repeated("a", 8)}}, 25)}}}));
			Page["texts"] = {{"fr", {{"a", std::string(5000, 'x')}}}};
			CHECK_EQ(Refusal(World, Page), std::string());
			Page["sections"][0]["items"].push_back({{"id", "more"}, {"type", "badge"}, {"title", "b"}, {"col", 1}, {"span", 1}, {"row", 2}, {"rows", 1}});
			CHECK_EQ(Refusal(World, Page), std::string("In \"fr\" there are too many words."));
			FJsonDoc Shared = World.Shared();
			const FJsonDoc Entry{{"title", "a"}, {"list", Repeated({{"title", "a"}}, 30)}};
			Shared["menu"] = FJsonDoc::array();
			for (int Nth = 0; Nth < 7; ++Nth)
			{
				Shared["menu"].push_back(Entry);
				Shared["menu"].back()["id"] = "e" + std::to_string(Nth);
			}
			Shared["texts"] = {{"fr", {{"a", std::string(5000, 'x')}}}};
			CHECK_EQ(RefusalOfShared(World, Shared), std::string("In \"fr\" there are too many words."));
		});

		Run("website: a link goes to this server, into the page, to the web, to a mailbox or to a telephone", []
		{
			const FWebsiteWorld World;
			const auto Answer = [&](const std::string& Link)
			{ return Keep(World.Writer, World.Home, Saying(FJsonDoc::array({{{"t", "here"}, {"to", Link}}}))).Status; };
			for (const char* const Good : {"/", "/site/more?a=1&b=2", "#s1", "https://example.com/O'Neill_(name)", "http://example.com", "https://[2001:db8::1]/", "mailto:hello@example.com", "tel:+15550100"})
			{
				CHECK_EQ(Answer(Good), 200);
			}
			for (const std::string Bad : {"", "//example.com", "/\\example.com", "\\example.com", "#", "#a b", "example.com", "https://", "https:///a", "https:example.com", "HTTPS://example.com", "javascript:alert(1)", "JavaScript:alert(1)", " javascript:alert(1)", "java\nscript:alert(1)", "data:text/html,hi", "vbscript:x", "mailto:", "tel:", "/a b", "/a\"b", "/a<b", "/a`b", "/a\tb"})
			{
				CHECK_EQ(Answer(Bad), 422);
			}
			CHECK_EQ(RunningAddressTaken(Answer), std::string());
			CHECK_EQ(Answer("/" + std::string(1999, 'a')), 200);
			CHECK_EQ(Answer("/" + std::string(2000, 'a')), 422);
			CHECK_EQ(Refusal(World, Changed("/sections/0/items/2/to", "")), std::string()); // a button that leads nowhere yet
		});

		Run("website: content is checked too when it is written on the page itself", []
		{
			const FWebsiteWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Home = Env["website.page"].Browse({World.Home});
				const FRecordset Site = Env["website"].Browse({World.Site});
				CHECK_ERROR("\"room\" cannot be \"red\"", Base::Write(Home, Env.Vals({{"content", Changed("/sections/0/room", "red").dump()}})));
				CHECK_ERROR("The website: \"theme\" is missing", Base::Write(Site, Env.Vals({{"content", "{}"}})));
				Base::Write(Home, Env.Vals({{"content", GoodContent().dump()}}));
				Env.Commit();
			});
			CHECK(WorkOn(World.Writer, World.Home)["content"] == GoodContent()); // what an editor starts from
		});
	}

	void SharedContentTests()
	{
		Run("website: what all pages cannot share is refused, with the place and what is wrong", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Good = World.Shared();
			CHECK_EQ(RefusalOfShared(World, Good), std::string());
			const auto Other = [&](const char* Place, const FJsonDoc& Value)
			{
				FJsonDoc Out = Good;
				Out[FJsonDoc::json_pointer(Place)] = Value;
				return Out;
			};
			const auto Without = [&](const char* Key)
			{
				FJsonDoc Out = Good;
				Out.erase(Key);
				return Out;
			};
			const std::vector<std::pair<FJsonDoc, const char*>> Wrong = {
				{FJsonDoc(FJsonDoc::value_t::array), "The website cannot be read."},
				{Without("theme"), "The website: \"theme\" is missing."},
				{Without("header"), "The website: \"header\" is missing."},
				{Without("notice"), "The website: \"notice\" is missing."},
				{Without("menu"), "The website: \"menu\" is missing."},
				{Without("footer"), "The website: \"footer\" is missing."},
				{Without("copyright"), "The website: \"copyright\" is missing."},
				{Other("/head", "<script>"), "The website: \"head\" is not known here."},
				{Other("/copyright", std::string(1001, 'a')), "The website: \"copyright\" is too long."},
				{Other("/copyright", 5), "The website: \"copyright\" cannot be read."},
				{Other("/first_visit", "x"), R"(The website: "first_visit" cannot be "x".)"},
				{Other("/theme", 5), "The look cannot be read."},
				{Other("/theme/font", "x"), "The look: \"font\" is not known here."},
				{Other("/theme/look", "a b"), R"(The look: "look" cannot be "a b".)"},
				{Other("/theme/main", "red"), R"(The look: "main" cannot be "red".)"},
				{Other("/theme/second", "#12345"), R"(The look: "second" cannot be "#12345".)"},
				{Other("/theme/spark", "#1234567"), R"(The look: "spark" cannot be "#1234567".)"},
				{Other("/theme/ground", "#ABCDEF"), R"(The look: "ground" cannot be "#ABCDEF".)"},
				{Other("/theme/ink", "#12345g"), R"(The look: "ink" cannot be "#12345g".)"},
				{Other("/theme/heading", "comic"), R"(The look: "heading" cannot be "comic".)"},
				{Other("/theme/text", ""), R"(The look: "text" cannot be "".)"},
				{Other("/theme/corner", -1), "The look: \"corner\" is a whole number from 0 to 40."},
				{Other("/theme/corner", 41), "The look: \"corner\" is a whole number from 0 to 40."},
				{Other("/theme/room", 15), "The look: \"room\" is a whole number from 16 to 96."},
				{Other("/theme/room", 97), "The look: \"room\" is a whole number from 16 to 96."},
				{Other("/header", "x"), "The header cannot be read."},
				{Other("/header/arrangement", "upside"), R"(The header: "arrangement" cannot be "upside".)"},
				{Other("/header/art", "none"), R"(The header: "art" cannot be "none".)"},
				{Other("/header/to", "javascript:alert(1)"), "The header: \"to\" cannot be \"javascript:alert(1)\"."},
				{Other("/header/sticky", 1), "The header: \"sticky\" cannot be read."},
				{Other("/header/tab", "none"), R"(The header: "tab" cannot be "none".)"},
				{Other("/header/tab", "file:0123456789abcdef0123456789abcdef"), "The header: this picture is not there any more. Choose another one."},
				{Other("/notice/text", "x"), "The notice: \"text\" is not known here."},
				{Other("/notice/to", "//example.com"), R"(The notice: "to" cannot be "//example.com".)"},
				{Other("/menu", FJsonDoc(FJsonDoc::value_t::object)), "The menu: \"menu\" cannot be read."},
				{Other("/menu", Repeated(FJsonDoc(FJsonDoc::value_t::object), 31)), "The menu: there are more than 30 of \"menu\"."},
				{Other("/menu/0", FJsonDoc(FJsonDoc::value_t::object)), "Menu entry 1: \"id\" is missing."},
				{Other("/menu/1/id", "menu-offer"), "Menu entry 2: the id \"menu-offer\" is on this page already."},
				{Other("/menu/1/wide", "yes"), "Menu entry 2: \"wide\" cannot be read."},
				{Other("/menu/1/list", Repeated({{"title", "a"}}, 31)), "Menu entry 2: there are more than 30 of \"list\"."},
				{Other("/menu/1/list", ParseJson(R"([{"title": "a"}, {"to": "data:x"}])")), R"(Menu entry 2, line 2: "to" cannot be "data:x".)"},
				{Other("/menu/1/list", ParseJson(R"([{"title": "a", "id": "a b"}])")), R"(Menu entry 2, line 1: "id" cannot be "a b".)"},
				{Other("/menu/1/list", ParseJson(R"([{"title": "a", "id": 5}])")), "Menu entry 2, line 1: \"id\" cannot be read."},
				{Other("/footer", 1), "The footer: \"footer\" cannot be read."},
				{Other("/footer/0/background", "red"), R"(Section 1: "background" cannot be "red".)"},
				{Other("/footer/0/id", "menu-offer"), "Section 1: the id \"menu-offer\" is on this page already."},
				{Other("/footer/0/items/0/type", "script"), R"(Section 1, item 1: "type" cannot be "script".)"},
			};
			for (const auto& [Shared, Why] : Wrong)
			{
				CHECK_EQ(Told(RefusalOfShared(World, Shared), Why), std::string(Why));
			}
		});

		Run("website: the header says how its picture is shown and which one a browser shows beside the page's name", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Good = World.Shared();
			const auto Of = [&](const char* Key) -> FAnswering
			{
				return [&World, &Good, Key](const FJsonDoc& Value)
				{
					FJsonDoc Out = Good;
					Out["header"][Key] = Value;
					return RefusalOfShared(World, Out);
				};
			};
			CheckChosen(Of("fit"), "fit", {"fill", "whole"});
			CheckChosen(Of("logo_size"), "logo_size", {"usual", "small", "large"});
			CheckFlag(Of("logo_alone"), "logo_alone");
			CHECK_EQ(Of("tab")("") + Of("tab")("bike"), std::string());
		});

		Run("website: what all pages share is taken up to its limits", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = World.Shared();
			Shared["copyright"] = std::string(1000, 'a');
			Shared["menu"] = FJsonDoc::array();
			for (int Nth = 0; Nth < 30; ++Nth)
			{
				Shared["menu"].push_back({{"id", "m" + std::to_string(Nth)}, {"title", "a"}, {"to", ""}, {"wide", true}, {"list", Repeated({{"title", "a"}, {"to", "/"}, {"text", "b"}, {"art", "bike"}, {"id", std::string(40, 'l')}}, 30)}});
			}
			Shared["footer"] = PageOf(EveryPiece()).at("sections");
			for (const auto& [Corner, Room] : {std::pair{0, 16}, std::pair{40, 96}})
			{
				Shared["theme"]["corner"] = Corner;
				Shared["theme"]["room"] = Room;
				CHECK_EQ(RefusalOfShared(World, Shared), std::string());
			}
		});
	}

	// What the editor makes of a menu whose entries and lines were dragged: lines that became entries keep the id they had, and an entry
	// that led somewhere has its own page as the first line. tests/apps/website-menu.test.mjs drags them and compares with this.
	constexpr const char* DraggedMenu = R"([{"id": "b-0", "title": "Hours", "to": "/site#hours"}, {"id": "a", "title": "Shop", "to": "/site/shop", "list": [{"id": "own-page", "title": "Shop", "to": "/site/shop"}, {"id": "b-2", "title": "Team", "to": ""}]}, {"id": "b", "title": "Visit", "to": "", "wide": true, "list": [{"id": "b-1", "title": "Map", "to": "/site#map"}, {"id": "c", "title": "Contact", "to": "/site#contact"}]}])";

	void DraggedMenuTests()
	{
		Run("website: a menu as dragging makes it is taken, and a line that came out is an entry like any other", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = World.Shared();
			Shared["menu"] = ParseJson(DraggedMenu);
			CHECK_EQ(RefusalOfShared(World, Shared), std::string());
			// A line that came out to the top is an entry: its id is there once among all that every page shares, and it opens to nothing.
			Shared["menu"][0]["text"] = "When we are here";
			CHECK_EQ(RefusalOfShared(World, Shared), std::string("Menu entry 1: \"text\" is not known here."));
			Shared["menu"][0].erase("text");
			Shared["menu"][0]["id"] = "a";
			CHECK_EQ(RefusalOfShared(World, Shared), std::string("Menu entry 2: the id \"a\" is on this page already."));
		});
	}

	void GuideTests()
	{
		Run("website: what the guide makes of its questions is taken and drawn, also before there is a page of it", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Shared = ParseJson(GuideShared);
			CHECK_EQ(RefusalOfShared(World, Shared), std::string());
			for (const char* const Pages : {GuidePages, GuideLegalPages})
			{
				for (const FJsonDoc& Content : ParseJson(Pages))
				{
					CHECK_EQ(Refusal(World, Content), std::string());
					const FRemote Drawn = AskAs(World.Writer, "POST", "/api/website/draw", {{"page", 0}, {"name", "New"}, {"content", Content}, {"site", Shared}});
					CHECK_EQ(Drawn.Error(), std::string());
					const std::string Html = Drawn.Body["html"].get<std::string>();
					CHECK(Has(Html, "<title>New</title>") && Has(Html, "href=\"tel:+49301234\"") && Has(Html, "Mill Lane 4") && Has(Html, "href=\"/site/privacy\""));
				}
			}
		});
	}

	void AppsWebsiteContentTestsEach()
	{
		GuideTests();
		LooksContentTests();
		PageContentTests();
		SharedContentTests();
		DraggedMenuTests();
	}
} // namespace

extern const FArea AppsWebsiteContentTests;
constinit const FArea AppsWebsiteContentTests("website content", {&AppTboxed}, AppsWebsiteContentTestsEach);
