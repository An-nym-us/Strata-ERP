// What another app brings to the website (Part.h): its kinds of pieces, which pages and the editor treat like our own, pages of
// its own and their addresses, signs beside the menu, a stylesheet, pictures, a list the browser keeps, and something to send.
// The first app here does all of that, and does some of it wrong; the second stands beside it and fails where it is told to.
// What is written of a tree is in WebsiteDrawnTests.cpp.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include <website/Drawn.h>
#include <website/Part.h>
#include <base/models/ir_config_parameter.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	constexpr const char* Members = R"([
		{"key": "title", "kind": "label", "label": "Title", "hint": "Above the list"},
		{"key": "text", "kind": "long", "label": "Words", "rare": true},
		{"key": "sort", "kind": "choice", "label": "Order", "choices": [["new", "Newest"], ["price", "Price"]]},
		{"key": "to", "kind": "link", "label": "Leads to"},
		{"key": "art", "kind": "picture", "label": "Picture"},
		{"key": "sign", "kind": "icon", "label": "Sign"},
		{"key": "count", "kind": "number", "label": "How many", "least": 1, "most": 24},
		{"key": "wide", "kind": "flag", "label": "Wide"},
		{"key": "code", "kind": "code", "label": "Code"},
		{"key": "one", "kind": "record", "label": "Contact", "model": "res.partner"},
		{"key": "several", "kind": "records", "label": "Contacts", "model": "res.partner"}])";
	constexpr const char* Ready = R"([{"label": "New here", "section": {"id": "s", "background": "soft", "items": [{"id": "a", "type": "tshop.list", "col": 1, "span": 12, "row": 1, "rows": 4}]}},
		{"label": "Broken", "section": {"id": "s", "background": "plaid", "items": []}}])";

	// Kinds that are none, each for another reason; Sales is installed.
	constexpr const char* WrongKinds = R"([
		{"type": "sale.list", "label": "Another app's"}, {"type": "nobody.list", "label": "Of none"}, {"type": "website.list", "label": "The website's"}, {"type": "title", "label": "Ours"},
		{"type": "tshop.List", "label": "Large"}, {"type": "tshop.a.b", "label": "Two dots"}, {"type": "tshop.", "label": "Nothing"}, {"type": "tshop.a_name_that_is_longer_than_forty_letters", "label": "Long"},
		{"type": "tshop.list", "label": "Twice"}, {"type": "tshop.no_label"}, "tshop.text", 5, null,
		{"type": "tshop.odd_a", "label": "x", "members": [{"key": "title", "kind": "code", "label": "Never translated"}]},
		{"type": "tshop.odd_b", "label": "x", "members": [{"key": "name_of_it", "kind": "label", "label": "Never translated"}]},
		{"type": "tshop.odd_c", "label": "x", "members": [{"key": "span", "kind": "number", "label": "The place"}]},
		{"type": "tshop.odd_d", "label": "x", "members": [{"key": "appear", "kind": "flag", "label": "Of every piece"}]},
		{"type": "tshop.odd_e", "label": "x", "members": [{"key": "cells", "kind": "code", "label": "A table's"}]},
		{"type": "tshop.odd_f", "label": "x", "members": [{"key": "link", "kind": "link", "label": "Not under to"}]},
		{"type": "tshop.odd_g", "label": "x", "members": [{"key": "to", "kind": "code", "label": "No link"}]},
		{"type": "tshop.odd_h", "label": "x", "members": [{"key": "a", "kind": "script", "label": "No kind"}]},
		{"type": "tshop.odd_i", "label": "x", "members": [{"key": "a", "kind": "flag", "label": "A"}, {"key": "a", "kind": "flag", "label": "Twice"}]},
		{"type": "tshop.odd_j", "label": "x", "members": [{"key": "a", "kind": "choice", "label": "Of nothing"}]},
		{"type": "tshop.odd_k", "label": "x", "members": [{"key": "a", "kind": "choice", "label": "A", "choices": ["new"]}]},
		{"type": "tshop.odd_l", "label": "x", "members": [{"key": "a", "kind": "record", "label": "Of no model"}]},
		{"type": "tshop.odd_m", "label": "x", "members": [{"key": "a", "kind": "flag"}]},
		{"type": "tshop.odd_n", "label": "x", "gone": ["span"]}, {"type": "tshop.odd_o", "label": "x", "members": {}}])";

	constexpr const char *PngKey = "0123456789abcdef0123456789abcdef", *SvgKey = "11111111111111111111111111111111", *ThrowsKey = "22222222222222222222222222222222", *LargeKey = "33333333333333333333333333333333", *FairKey = "44444444444444444444444444444444";
	std::string Png()
	{
		return std::string("\x89PNG\r\n\x1a\n") + std::string(3, '\0') + "rest";
	}

	// A kind with so many members, and one with so many things to choose from.
	Studio::FDocument WithMembers(const char* Type, int Many)
	{
		Studio::FDocument Out{{"type", Type}, {"label", "x"}, {"members", Studio::FDocument::array()}};
		for (int Nth = 0; Nth < Many; ++Nth)
		{
			Out["members"].push_back({{"key", std::string("a_") + static_cast<char>('a' + Nth)}, {"kind", "flag"}, {"label", "A"}});
		}
		return Out;
	}
	Studio::FDocument WithChoices(const char* Type, int Many)
	{
		Studio::FDocument Member{{"key", "a"}, {"kind", "choice"}, {"label", "A"}, {"choices", Studio::FDocument::array()}};
		for (int Nth = 0; Nth < Many; ++Nth)
		{
			Member["choices"].push_back(Studio::FDocument::array({std::to_string(Nth), "A"}));
		}
		return {{"type", Type}, {"label", "x"}, {"members", Studio::FDocument::array({Member})}};
	}

	Studio::FDocument OnePiece(const char* Type)
	{
		return Studio::Parsed(PageOf(FJsonDoc::array({{{"type", Type}, {"title", "Good morning"}}})).dump());
	}

	// What stands on the first app's page at this address where that has a form of the website; empty for any other. What the form
	// asks goes by what stands behind the "?".
	std::string PageWithForm(std::string_view Path, std::string_view Query)
	{
		if (Path != "shop/contact" && Path != "shop/steps")
		{
			return {};
		}
		FJsonDoc Form = ParseJson(R"({"id": "ask", "type": "form", "name": "Ask the shop", "list": [{"title": "Size", "kind": "one", "choices": "Small\nLarge"}]})");
		if (Path == "shop/steps") // and no question: nobody could ever send it
		{
			Form["list"] = ParseJson(R"([{"title": "You", "kind": "step"}])");
		}
		if (!Query.empty())
		{
			Form["list"].push_back({{"title", "About " + std::string(Query)}});
		}
		FJsonDoc Content = PageOf(FJsonDoc::array({Form}));
		Content["texts"] = ParseJson(R"({"fr": {"Small\nLarge": "Petit\nGrand", "Size": "Taille"}})");
		return FJsonDoc({{"title", "Ask us"}, {"content", Content}}).dump();
	}
} // namespace

// The signs of the first app: five of them are kept, and the rest are none.
constexpr const char* AllSigns = R"([{"icon": "heart", "label": "Your <basket>", "to": "/site/shop/basket", "counts": "tshop"}, {"icon": "star", "label": "Kept", "to": "/site/kept-1"}, {"icon": "star", "label": "Kept", "to": "/site/kept-2"},
	{"icon": "dragon", "label": "No sign", "to": "/site"}, {"icon": "star", "label": "", "to": "/site"}, {"icon": "star", "label": "Out", "to": "https://evil.example/"}, {"icon": "star", "label": "File", "to": "/site/assets/site.css"}, {"icon": "star", "label": "Odd", "to": "/site", "counts": "a b"}, {"icon": "star", "label": "Kept", "to": "/site/kept-3"}, {"icon": "star", "label": "Kept", "to": "/site/kept-4"}, {"icon": "star", "label": "Kept", "to": "/site/kept-5"}])";

namespace
{
	// What the two apps say and are told while a test runs.
	struct FBothApps
	{
		std::string Sent{};                                    // what the first was given last of what a visitor sent
		std::string Look = ".tshop-list{color:var(--main)}\n"; // its stylesheet
		std::string Signs = AllSigns;
		std::string Fails{}; // the method the second fails in, none for none
	};
	constinit TOfTest<FBothApps> GApps;
	int GClashTries = 0; // how often the first was given an order that clashes the first time
} // namespace

struct FShopPart : TModel<FShopPart>
{
	STRATA_MODEL_CLASS(FShopPart)
	static constexpr auto _inherit = "website.part";

	STRATA_METHOD("_apps", Apps)
	std::string Apps_Implementation(FSuper Super)
	{
		return Website::Joined(Super(), Studio::Parsed(R"(["tshop", "tshop", "nobody", "", 5])"));
	}

	STRATA_METHOD("_kinds", Kinds)
	std::string Kinds_Implementation(FSuper Super, std::string_view App)
	{
		if (App == "nobody") // no app has that name, so it has no kinds either
		{
			return R"([{"type": "nobody.list", "label": "Of none"}])";
		}
		if (App != "tshop")
		{
			return Super(App);
		}
		Studio::FDocument Mine = Studio::FDocument::array();
		Mine.push_back({{"type", "tshop.list"}, {"label", "Products"}, {"icon", "star"}, {"span", 12}, {"rows", 6}, {"members", Studio::Parsed(Members)}, {"gone", {"old"}}, {"fresh", {{"title", "New here"}}}, {"ready", Studio::Parsed(Ready)}});
		Mine.push_back({{"type", "tshop.basket"}, {"label", "Basket"}, {"from_kept", true}});
		Mine.push_back({{"type", "tshop.where"}, {"label", "Where it is"}, {"fresh", {{"nobody_knows", 1}}}});
		Mine.push_back({{"type", "tshop.fails"}, {"label", "Fails"}});
		Mine.push_back({{"type", "tshop.order"}, {"label", "Order"}});
		Mine.insert(Mine.end(), {WithMembers("tshop.members", 20), WithMembers("tshop.odd_members", 21), WithChoices("tshop.choices", 30), WithChoices("tshop.odd_choices", 31)});
		const Studio::FDocument Wrong = Studio::Parsed(WrongKinds);
		Mine.insert(Mine.end(), Wrong.begin(), Wrong.end());
		return Mine.dump();
	}

	// Each piece says what it was given.
	STRATA_METHOD("_draw", Draw)
	std::string Draw_Implementation(FSuper Super, std::string_view Type, std::string_view Item, std::string_view Where)
	{
		if (Type == "tshop.fails")
		{
			Base::Create(Env().Sudo()["res.partner"], Env().Vals({{"name", "Left behind"}}));
			throw std::runtime_error("the shelves are gone");
		}
		if (Type == "tshop.basket")
		{
			return Website::Node("div", {{"data-kept", "tshop"}}, Where).dump();
		}
		if (Type == "tshop.order")
		{
			return Website::Node("form", {{"data-to", "tshop.order"}}, Website::Node("a", {{"href", "/site/shop"}}, "Shop")).dump();
		}
		return Type.starts_with("tshop.") ? Website::Node("p", {{"class", "tshop-list"}}, Type == "tshop.where" ? Where : Item).dump() : Super(Type, Item, Where);
	}

	STRATA_METHOD("_page", Page)
	std::string Page_Implementation(FSuper Super, std::string_view App, std::string_view Path, std::string_view Query, std::string_view Language)
	{
		if (App != "tshop")
		{
			return Super(App, Path, Query, Language);
		}
		if (Path == "shop" || Path == "shop/private" || Path == "shop/Private" || Path == "about" || Path.empty()) // one of them no page can stand at
		{
			return Studio::FDocument({{"title", "The shop <1>"}, {"description", std::format("In {}, {}", Language, Query)}, {"picture", "bike"}, {"private", Path == "shop/private"}, {"content", OnePiece("tshop.list")}}).dump();
		}
		if (Path == "shop/hidden")
		{
			return Studio::FDocument({{"title", "Hidden"}, {"unlisted", true}, {"content", OnePiece("tshop.list")}}).dump();
		}
		if (Path == "shop/broken") // a title says its words another way
		{
			return Studio::FDocument({{"title", "Broken"}, {"content", OnePiece("title")}}).dump();
		}
		if (Path == "shop/title-1000" || Path == "shop/title-1001")
		{
			return Studio::FDocument({{"title", std::string(Path == "shop/title-1000" ? 1000 : 1001, 'x')}, {"content", OnePiece("tshop.list")}}).dump();
		}
		if (Path == "shop/throws")
		{
			throw std::runtime_error("the shelves are gone");
		}
		if (std::string Asks = PageWithForm(Path, Query); !Asks.empty())
		{
			return Asks;
		}
		if (Path.starts_with("shop/to-"))
		{
			static constexpr auto Onward = FixedMap<std::string_view, std::string_view>({{"shop/to-shop", "/site/shop?of=1"}, {"shop/to-itself", "/site/shop/to-itself"}, {"shop/to-file", "/site/assets/site.css"}, {"shop/to-lines", "/site/shop\r\nSet-Cookie: a=b"}});
			const auto Found = Onward.find(Path);
			const std::string_view To = Found == Onward.end() ? "https://evil.example/" : Found->second;
			return Studio::FDocument({{"onward", To}}).dump();
		}
		return {};
	}

	STRATA_METHOD("_addresses", Addresses)
	std::string Addresses_Implementation(FSuper Super, std::string_view App)
	{
		return App == "tshop" ? R"(["shop", "about", "shop", "shop/red-bike", "assets/x", "a b", "/shop", "", 5, null])" : std::string(Super(App));
	}

	STRATA_METHOD("_take", Take)
	std::string Take_Implementation(FSuper Super, std::string_view What, std::string_view Sent)
	{
		if (What != "tshop.order")
		{
			return Super(What, Sent);
		}
		const Studio::FDocument Read = Studio::Parsed(Sent);
		const std::string Person = Studio::TextOf(Read["fields"], "person");
		if (Person == "clash")
		{
			ChangeWhatOthersChange();
		}
		Base::Create(Env().Sudo()["res.partner"], Env().Vals({{"name", "Ordered by " + Person}}));
		GApps->Sent = Sent;
		if (Person == "nobody")
		{
			throw FError("the drawer is stuck");
		}
		if (Person == "odd")
		{
			return R"({"status": 302, "said": "x"})";
		}
		if (Person == "wordy")
		{
			return Studio::FDocument({{"status", 200}, {"said", std::string(1001, 'x')}}).dump();
		}
		const bool bFull = Person == "late";
		return Studio::FDocument({{"status", bFull ? 409 : 200}, {"said", bFull ? "There is only one left." : ""}, {"onward", Person == "far" ? "https://evil.example/" : "/site/shop/order-7"}}).dump();
	}

	// Changes a record that somebody else changes meanwhile, the first time.
	void ChangeWhatOthersChange() const
	{
		const auto Look = [](const FEnv& Of)
		{ return Base::Search(Of["ir.config_parameter"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "tshop.clash"}}); };
		const FRecordset Mine = Look(Env().Sudo());
		std::ignore = Mine.Get("value"); // what is read now is what somebody else changes
		if (++GClashTries == 1)
		{
			AsSystem([&](FEnv& Theirs)
			{
				Base::Write(Look(Theirs), Theirs.Vals({{"value", "theirs"}}));
				Theirs.Commit();
			});
		}
		Base::Write(Mine, Env().Vals({{"value", "mine"}}));
	}

	STRATA_METHOD("_heading", Heading)
	std::string Heading_Implementation(FSuper Super, std::string_view App, std::string_view Language)
	{
		return App == "tshop" ? GApps->Signs : std::string(Super(App, Language));
	}

	STRATA_METHOD("_look", Look)
	std::string Look_Implementation(FSuper Super, std::string_view App)
	{
		return App == "tshop" ? GApps->Look : std::string(Super(App));
	}

	STRATA_METHOD("_picture_file", PictureFile)
	std::string PictureFile_Implementation(FSuper Super, std::string_view App, std::string_view Key)
	{
		if (App != "tshop")
		{
			return Super(App, Key);
		}
		if (Key == ThrowsKey)
		{
			throw std::runtime_error("the shelves are gone");
		}
		if (Key == PngKey)
		{
			return Png();
		}
		if (Key == SvgKey)
		{
			return R"svg(<svg onload="alert(1)"/>)svg";
		}
		return Key == LargeKey ? Png() + std::string(size_t{5} * 1024 * 1024, 'x') : std::string();
	}
};
STRATA_STATIC_APP(AppTshop, "tshop", "1.0", "website")
{
	App.Register<FShopPart>();
}

struct FFairPart : TModel<FFairPart>
{
	STRATA_MODEL_CLASS(FFairPart)
	static constexpr auto _inherit = "website.part";

	// Does something and fails, where it is told to fail in this method.
	void FailAt(std::string_view Method) const
	{
		if (GApps->Fails == Method)
		{
			Base::Create(Env().Sudo()["res.partner"], Env().Vals({{"name", "Left behind"}}));
			throw std::runtime_error("the tent is down");
		}
	}

	STRATA_METHOD("_apps", Apps)
	std::string Apps_Implementation(FSuper Super)
	{
		FailAt("_apps");
		return Website::Joined(Super(), Studio::FDocument::array({"tfair"}));
	}

	STRATA_METHOD("_kinds", Kinds)
	std::string Kinds_Implementation(FSuper Super, std::string_view App)
	{
		if (App != "tfair")
		{
			return Super(App);
		}
		FailAt("_kinds");
		return GApps->Fails == "no list" ? R"({"type": "tfair.list"})" : R"([{"type": "tfair.list", "label": "Dates", "members": [{"key": "title", "kind": "label", "label": "Title"}]}, {"type": "tshop.stolen", "label": "Of the other app"}])";
	}

	STRATA_METHOD("_draw", Draw)
	std::string Draw_Implementation(FSuper Super, std::string_view Type, std::string_view Item, std::string_view Where)
	{
		return Type == "tfair.list" ? Website::Node("p", {{"class", "tfair-list"}}, "On Sunday").dump() : std::string(Super(Type, Item, Where));
	}

	STRATA_METHOD("_page", Page)
	std::string Page_Implementation(FSuper Super, std::string_view App, std::string_view Path, std::string_view Query, std::string_view Language)
	{
		if (App != "tfair")
		{
			return Super(App, Path, Query, Language);
		}
		FailAt("_page");
		return Path == "fair" ? Studio::FDocument({{"title", "The fair"}, {"content", OnePiece("tfair.list")}}).dump() : std::string();
	}

	STRATA_METHOD("_addresses", Addresses)
	std::string Addresses_Implementation(FSuper Super, std::string_view App)
	{
		if (App != "tfair")
		{
			return Super(App);
		}
		FailAt("_addresses");
		return R"(["fair"])";
	}

	STRATA_METHOD("_heading", Heading)
	std::string Heading_Implementation(FSuper Super, std::string_view App, std::string_view Language)
	{
		if (App != "tfair")
		{
			return Super(App, Language);
		}
		FailAt("_heading");
		return R"([{"icon": "star", "label": "The fair", "to": "/site/fair"}])";
	}

	STRATA_METHOD("_look", Look)
	std::string Look_Implementation(FSuper Super, std::string_view App)
	{
		if (App != "tfair")
		{
			return Super(App);
		}
		FailAt("_look");
		return ".tfair-list{color:var(--ink)}\n";
	}

	STRATA_METHOD("_picture_file", PictureFile)
	std::string PictureFile_Implementation(FSuper Super, std::string_view App, std::string_view Key)
	{
		if (App != "tfair")
		{
			return Super(App, Key);
		}
		FailAt("_picture_file");
		return Key == FairKey ? Png() : std::string();
	}
};
STRATA_STATIC_APP(AppTfair, "tfair", "1.0", "website")
{
	App.Register<FFairPart>();
}

namespace
{
	FStrings WithShop()
	{
		return {"tshop"};
	}
	FStrings WithBoth()
	{
		return {"tshop", "tfair"};
	}

	// Which of all an app brings is there: its piece on the front page, its sign, its page at `Path`, that address, its
	// stylesheet and its picture, by the methods that say them.
	std::string SeenOf(const FWebsiteWorld& World, const std::string& App, const std::string& Path, const char* Picture)
	{
		const std::string Front = Visit("/site").Body;
		const FJsonDoc Offered = AskAs(World.Writer, "GET", "/api/website/kit").Body.at("addresses");
		std::string Out;
		Out += Has(Front, "<p class=\"" + App + "-list\">") ? "_kinds " : "";
		Out += Has(Front, "href=\"/site/" + Path + "\" title=") ? "_heading " : "";
		Out += Visit("/site/" + Path).Status == 200 ? "_page " : "";
		Out += std::ranges::find(Offered, FJsonDoc(Path)) != Offered.end() ? "_addresses " : "";
		Out += Has(Visit("/site/assets/part.css").Body, "." + App + "-list{") ? "_look " : "";
		Out += Visit(std::string("/site/assets/picture/") + Picture).Status == 200 ? "_picture_file " : "";
		return Out;
	}

	// The version of the stylesheet of all apps which a page asks for.
	std::string LookIn(const std::string& Page)
	{
		const std::string Before = "/site/assets/part.css?";
		const size_t At = Page.find(Before);
		return At == std::string::npos ? std::string() : Page.substr(At + Before.size(), Page.find('"', At) - At - Before.size());
	}

	// As a text stands on a page.
	std::string OnPage(const std::string& Text)
	{
		return Studio::Escaped(Text);
	}
	FJsonDoc Pieces(const char* Json)
	{
		return PageOf(ParseJson(Json));
	}
	int64_t PartnersCalled(std::string_view Name)
	{
		int64_t Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Base::SearchCount(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}); });
		return Out;
	}
	FRemote PostAs(const char* Route, const FJsonDoc& Body)
	{
		static int Senders = 0; // from somebody else each time
		++Senders;
		return AskAs({{Server::RemoteAddress, std::format("10.7.{}.{}", Senders / 250, Senders % 250)}}, "POST", Route, Body);
	}

	void KindTests()
	{
		Run("website parts: an editor is offered the kinds an app brings as they were said, and nobody else is told of them", []
		{
			const FWebsiteWorld World(WithShop());
			CHECK_EQ(AskAs({}, "GET", "/api/website/kit").Status, 401);
			const FRemote Refused = AskAs(World.Reader, "GET", "/api/website/kit");
			CHECK(Refused.Status == 403 && !Has(Refused.Body.dump(), "tshop"));
			const FJsonDoc Kit = AskAs(World.Writer, "GET", "/api/website/kit").Body;
			std::string Types;
			for (const FJsonDoc& Part : Kit["parts"])
			{
				Types += Part["type"].get<std::string>() + " ";
			}
			CHECK_EQ(Types, std::string("tshop.list tshop.basket tshop.where tshop.fails tshop.order tshop.members tshop.choices "));
			const FJsonDoc& List = Kit["parts"][0];
			CHECK(List["label"] == "Products" && List["icon"] == "star" && List["span"] == 12 && List["rows"] == 6 && List["fresh"] == ParseJson(R"({"title": "New here"})") && !List["app"].get<std::string>().empty());
			CHECK_EQ(List["members"], ParseJson(Members));
			CHECK(List["ready"].size() == 1 && List["ready"][0]["label"] == "New here"); // the other one no page could hold
			CHECK(Kit["parts"][1]["span"] == 12 && Kit["parts"][1]["rows"] == 4 && Kit["parts"][2]["fresh"] == FJsonDoc::object());
			CHECK_EQ(Kit["addresses"], ParseJson(R"(["about", "shop", "shop/red-bike"])"));
		});

		Run("website parts: a piece of an app holds what its kind says, and nothing else", []
		{
			const FWebsiteWorld World(WithShop());
			const auto Refusal = [&](const FJsonDoc& Says)
			{
				FJsonDoc Piece{{"type", "tshop.list"}};
				Piece.update(Says);
				const FRemote Answer = Keep(World.Writer, World.Home, PageOf(FJsonDoc::array({Piece})));
				CHECK(Answer.Status == 200 || Answer.Status == 422);
				return Answer.Error();
			};
			for (const char* const Fits : {R"({})", R"({"title": "A", "text": "B\nC", "sort": "price", "to": "/site", "art": "bike", "sign": "star", "count": 24, "wide": true, "code": "x-1", "one": 0, "several": [], "hide_on": "phone", "appear": "rise", "old": "x"})", R"({"one": 7, "several": [1, 2], "count": 1, "old": [1, "x", true]})"})
			{
				CHECK_EQ(Refusal(ParseJson(Fits)), std::string());
			}
			for (const char* const Odd : {R"({"sort": "size"})", R"({"to": "javascript:x"})", R"({"art": "nothing"})", R"({"sign": "dragon"})", R"({"count": 0})", R"({"count": 25})", R"({"count": "3"})", R"({"wide": 1})", R"({"code": 5})", R"({"title": ["x"]})", R"({"one": -1})", R"({"one": "7"})", R"({"one": 1.5})", R"({"one": [7]})", R"({"several": 7})", R"({"several": [0]})", R"({"several": ["7"]})", R"({"nobody_knows": 1})", R"({"old": {"a": 1}})", R"({"old": null})", R"({"span": 13})", R"({"hide_on": "x"})", R"({"list": []})"})
			{
				CHECK(!Refusal(ParseJson(Odd)).empty());
			}
			FJsonDoc Many = FJsonDoc::array();
			for (int Nth = 1; Nth <= 40; ++Nth)
			{
				Many.push_back(Nth);
			}
			CHECK_EQ(Refusal({{"several", Many}}), std::string());
			Many.push_back(41);
			CHECK(!Refusal({{"several", Many}}).empty());
		});

		Run("website parts: a page takes twelve pieces of apps, each with whatever number of ours beside it", []
		{
			const FWebsiteWorld World(WithShop());
			FJsonDoc Twelve = FJsonDoc::array();
			for (int Nth = 0; Nth < 12; ++Nth)
			{
				Twelve.push_back({{"type", "tshop.list"}});
			}
			Twelve.push_back({{"type", "title"}, {"text", FJsonDoc::array({{{"t", "Good morning"}}})}});
			CHECK_EQ(Keep(World.Writer, World.Home, PageOf(Twelve)).Status, 200);
			Twelve.push_back({{"type", "tshop.list"}});
			CHECK(Has(Keep(World.Writer, World.Home, PageOf(Twelve)).Error(), "12 pieces"));
			// Those of the footer come after those of the page, and only so many are drawn.
			FJsonDoc Shared = World.Shared();
			Shared["footer"] = PageOf(ParseJson(R"([{"type": "tshop.where"}])")).at("sections");
			Shared["footer"][0]["id"] = "f1";
			World.Share(Shared, 0);
			Twelve.erase(Twelve.size() - 1);
			const std::string Page = World.Drawn(PageOf(Twelve), Shared);
			CHECK(Has(Page, "Only 12 pieces of other apps are shown on a page.") && !Has(Page, OnPage(R"("columns":12)")));
			CHECK(Has(World.Drawn(GoodContent(), Shared), OnPage(R"("columns":12)")));
		});
	}

	void DrawingTests()
	{
		Run("website parts: an app draws its piece from what its kind has, told where that stands", []
		{
			const FWebsiteWorld World(WithShop());
			FJsonDoc Shared = World.Shared();
			Shared["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
			World.Share(Shared, 0);
			FJsonDoc Page = Pieces(R"([{"type": "tshop.list", "title": "Good morning", "to": "/site/rides", "old": "secret", "appear": "rise"}, {"type": "tshop.where", "span": 6}, {"type": "tshop.order"}])");
			Page["texts"] = ParseJson(R"({"fr": {"Good morning": "Bonjour"}})");
			World.Release(World.Home, Page, 0);
			const std::string First = Visit("/site", {{Server::QueryString, "by=<price>&page=2"}}).Body;
			CHECK(Has(First, R"(<p class="tshop-list">)" + OnPage(R"({"id":"p1","title":"Good morning","to":"/site/rides","type":"tshop.list"})") + "</p>"));
			CHECK(Has(First, OnPage(R"({"columns":6,"editor":false,"language":"en","path":"","query":"by=<price>&page=2"})")));
			CHECK(Has(First, "<a href=\"/site/shop\">Shop</a>") && Has(First, "<noscript><p>This form is sent with JavaScript"));
			// In another language the words are those of it, and a link leads there once it is drawn.
			const std::string French = Visit("/site/fr").Body;
			CHECK(Has(French, OnPage(R"({"id":"p1","title":"Bonjour","to":"/site/rides","type":"tshop.list"})")) && Has(French, OnPage(R"("language":"fr","path":"","query":"")")) && Has(French, "<a href=\"/site/fr/shop\">"));
			CHECK(Has(World.Drawn(Page), OnPage(R"("editor":true)")) && !Has(World.Drawn(Page), "<noscript>"));
			CHECK(Has(Visit("/site", {{Server::QueryString, std::string(2000, 'x')}}).Body, std::string(2000, 'x')) && !Has(Visit("/site", {{Server::QueryString, std::string(2001, 'x')}}).Body, "xxx"));
		});

		Run("website parts: a page without them is as it was, and one with them says what they need", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			const std::string Before = Visit("/site").Body;
			std::string Why;
			CHECK(!Has(Before, "head-sign") && !Has(Before, "part.css"));
			CHECK_EQ(Visit("/site/assets/part.css").Status, 404);
			CHECK(Install(WithShop(), &Why));
			const Server::FReply After = Visit("/site");
			const std::string Signs = R"(<a class="head-sign" href="/site/shop/basket" title="Your &lt;basket&gt;"><span class="unseen">Your &lt;basket&gt;</span><svg )";
			const size_t From = After.Body.find(Signs);
			const size_t To = After.Body.find("</a>", After.Body.find("href=\"/site/kept-4\"", From)) + 4;
			CHECK(From != std::string::npos && Has(After.Body, R"(</svg><span class="count" data-counts="tshop" hidden></span></a>)"));
			CHECK(!Has(After.Body, "evil") && !Has(After.Body, "kept-5") && !Has(After.Body, "\"No sign\"") && !Has(After.Body, "\"Odd\"") && !Has(After.Body, "\"File\""));
			CHECK_EQ(std::string(After.Body).erase(From, To - From), Before);
			CHECK(!Has(After.Header("Content-Security-Policy"), "connect-src") && !Has(After.Body, "noindex"));
			CHECK(!Has(Visit("/site", {{Server::QueryString, "from=mail"}}).Body, "noindex"));
		});

		Run("website parts: a page with a piece brings the stylesheet of the apps, and may fetch only where that is asked for", []
		{
			const FWebsiteWorld World(WithShop());
			int Based = 0;
			const auto PageWith = [&](const char* Type)
			{
				World.Release(World.Home, PageOf(FJsonDoc::array({{{"type", Type}}})), Based);
				++Based;
				return Visit("/site");
			};
			const Server::FReply Plain = PageWith("tshop.list");
			CHECK(Has(Plain.Body, "<link rel=\"stylesheet\" href=\"/site/assets/part.css?") && !Has(Plain.Header("Content-Security-Policy"), "connect-src"));
			CHECK(Plain.Body.find("/site/assets/site.css?") < Plain.Body.find("/site/assets/part.css?"));
			const Server::FReply Look = Visit("/site/assets/part.css", {{Server::QueryString, LookIn(Plain.Body)}});
			CHECK(Look.Body == ".tshop-list{color:var(--main)}\n" && Has(Look.Header("Content-Type"), "text/css") && Has(Look.Header("Cache-Control"), "immutable"));
			CHECK_EQ(Visit("/site/assets/part.css", {{Server::QueryString, "other"}}).Header("Cache-Control"), std::string("no-cache"));
			const std::string Usual = std::exchange(GApps->Look, std::string(300000, ' '));
			CHECK_EQ(Visit("/site/assets/part.css").Body.size(), GApps->Look.size());
			GApps->Look += ' ';
			CHECK_EQ(Visit("/site/assets/part.css").Status, 404);
			GApps->Look = Usual;
			for (const char* const Type : {"tshop.basket", "tshop.order"})
			{
				const std::string Policy = PageWith(Type).Header("Content-Security-Policy");
				CHECK(Has(Policy, "; connect-src 'self'") && Has(Policy, "script-src 'self';") && !Has(Policy, "unsafe"));
			}
			CHECK(!Has(PageWith("tshop.fails").Body, "part.css"));
			// What is behind the "?" is for no search engine to collect; the page itself is.
			CHECK(!Has(Visit("/site").Body, "noindex") && Has(Visit("/site", {{Server::QueryString, "page=2"}}).Body, "noindex"));
		});

		Run("website parts: a piece whose app fails is left out with all it did, and says so to editors alone", []
		{
			const FWebsiteWorld World(WithShop());
			const FJsonDoc Page = Pieces(R"([{"type": "tshop.fails"}, {"type": "tshop.list", "title": "Still here"}])");
			World.Release(World.Home, Page, 0);
			const Server::FReply Seen = Visit("/site");
			CHECK(Seen.Status == 200 && Has(Seen.Body, "Still here") && !Has(Seen.Body, "shelves") && !Has(Seen.Body, "brought-note"));
			const std::string Drawn = World.Drawn(Page);
			CHECK(Has(Drawn, "This piece could not be drawn. Visitors see nothing here.") && Has(Drawn, "Still here") && !Has(Drawn, "shelves"));
			CHECK_EQ(PartnersCalled("Left behind"), 0);
			// One that stands in the database past every check is not handed to its app.
			CHECK(!Has(Shown(World, R"({"sections": [{"id": "s1", "background": "ground", "items": [{"id": "a", "type": "tshop.list", "col": 1, "span": 12, "row": 1, "rows": 1, "title": "Odd", "count": 99}]}]})"), "tshop-list"));
		});
	}

	void GoneTests()
	{
		Run("website parts: a page goes on without an app that is gone, can be changed, and has its pieces back with it", []
		{
			const FWebsiteWorld World(WithShop());
			const FJsonDoc Page = Pieces(R"([{"type": "tshop.list", "title": "Our bikes", "several": [1, 2]}, {"type": "title", "text": [{"t": "Good morning"}]}])");
			World.Release(World.Home, Page, 0);
			CHECK(Has(Visit("/site").Body, "Our bikes"));
			std::string Why;
			CHECK(Host::Uninstall("tshop", Why));
			CHECK_EQ(Why, std::string());
			const Server::FHeaders Writer = LogIn("sal", SalPw);
			const std::string Seen = Visit("/site").Body;
			CHECK(Has(Seen, "Good morning") && !Has(Seen, "Our bikes") && !Has(Seen, "tshop") && !Has(Seen, "part.css") && !Has(Seen, "head-sign"));
			CHECK_EQ(Visit("/site/shop").Status, 404);
			CHECK_EQ(Visit("/site/assets/part.css").Status, 404);
			CHECK_EQ(AskAs(Writer, "GET", "/api/website/kit").Body["parts"], FJsonDoc::array());
			CHECK(Has(Draw(Writer, World.Home, Page).Body["html"].get<std::string>(), "This piece came with the app tshop, which is not installed. Visitors see nothing here."));
			FJsonDoc Moved = Page;
			Moved["sections"][0]["items"][0]["row"] = 5;
			CHECK_EQ(Keep(Writer, World.Home, Moved, 1).Error(), std::string());
			CHECK_EQ(Publish(Writer, World.Home, "", 1).Status, 200);
			CHECK(Install(WithShop(), &Why));
			CHECK(Has(Visit("/site").Body, "Our bikes") && Has(Visit("/site").Body, OnPage(R"("several":[1,2])")));
		});

		Run("website parts: a piece of an app that is not there is plain and small, and one of ours is known", []
		{
			const FWebsiteWorld World;
			const auto Refusal = [&](const FJsonDoc& Says)
			{
				FJsonDoc Piece{{"type", "gone.list"}};
				Piece.update(Says);
				return Keep(World.Writer, World.Home, PageOf(FJsonDoc::array({Piece}))).Error();
			};
			CHECK_EQ(Refusal(ParseJson(R"({"title": "x", "a": 1.5, "b": true, "c": ["x", 1], "hide_on": "phone"})")), std::string());
			CHECK_EQ(Refusal({{"a", std::string(5000, 'x')}}), std::string());
			FJsonDoc Full = FJsonDoc::object();
			for (const char* const Key : {"a", "b", "c", "d"})
			{
				Full[Key] = std::string(4900, 'x');
			}
			CHECK_EQ(Refusal(Full), std::string());
			Full["e"] = std::string(500, 'x');
			CHECK(!Refusal(Full).empty());
			for (const FJsonDoc& Odd : {FJsonDoc{{"a", nullptr}}, FJsonDoc{{"a", {{"b", 1}}}}, FJsonDoc{{"a", FJsonDoc::array({FJsonDoc::array()})}}, FJsonDoc{{"a", std::string(5001, 'x')}}, FJsonDoc{{"a", std::string(1, '\0')}}, FJsonDoc{{"a b", 1}}, FJsonDoc{{"hide_on", "x"}}, FJsonDoc{{"span", 0}}, FJsonDoc{{"type", "gone"}}, FJsonDoc{{"type", "gone.a.b"}}, FJsonDoc{{"type", "Gone.list"}}, FJsonDoc{{"type", "gone."}}, FJsonDoc{{"type", ".list"}}})
			{
				CHECK(!Refusal(Odd).empty());
			}
		});
	}

	void TwoAppsTests()
	{
		Run("website parts: of two apps one that fails in anything it is asked takes nothing away from the other", []
		{
			const FWebsiteWorld World(WithBoth());
			const std::string All = "_kinds _heading _page _addresses _look _picture_file ";
			const std::string UsualSigns = std::exchange(GApps->Signs, R"([{"icon": "heart", "label": "The shop", "to": "/site/shop"}])");
			const FJsonDoc Page = Pieces(R"([{"type": "tshop.list"}, {"type": "tfair.list"}])");
			World.Release(World.Home, Page, 0);
			for (const char* const Fails : {"", "_kinds", "_heading", "_page", "_addresses", "_look", "_picture_file"})
			{
				GApps->Fails = Fails;
				std::string Left = All;
				if (!GApps->Fails.empty())
				{
					Left.erase(Left.find(GApps->Fails + " "), GApps->Fails.size() + 1);
				}
				CHECK_EQ(SeenOf(World, "tfair", "fair", FairKey), Left);
				CHECK_EQ(SeenOf(World, "tshop", "shop", PngKey), All);
			}
			// A stylesheet without the app that fails just now is not kept in the place of the whole one.
			GApps->Fails.clear();
			const Server::FHeaders Whole = {{Server::QueryString, LookIn(Visit("/site").Body)}};
			CHECK(Has(Visit("/site/assets/part.css", Whole).Header("Cache-Control"), "immutable"));
			GApps->Fails = "_look";
			CHECK_EQ(Visit("/site/assets/part.css", Whole).Header("Cache-Control"), std::string("no-cache"));
			// The editor is not told that an app is gone which only fails.
			for (const char* const Fails : {"_kinds", "no list", "_apps"})
			{
				GApps->Fails = Fails;
				const std::string Drawn = World.Drawn(Page);
				CHECK(Has(Drawn, "This piece could not be drawn.") && !Has(Drawn, "This piece came with"));
				CHECK_EQ(Has(Drawn, "<p class=\"tshop-list\">"), GApps->Fails != "_apps");
				CHECK_EQ(Keep(World.Writer, World.Home, Page, 1).Error(), std::string());
				CHECK_EQ(Visit("/site").Status, 200);
			}
			GApps->Fails.clear();
			GApps->Signs = UsualSigns;
			CHECK_EQ(PartnersCalled("Left behind"), 0);
		});

		Run("website parts: each of two apps says its own kinds alone, and a stylesheet that is too long is left out by itself", []
		{
			const FWebsiteWorld World(WithBoth());
			std::string Types;
			const FJsonDoc Kit = AskAs(World.Writer, "GET", "/api/website/kit").Body;
			for (const FJsonDoc& Part : Kit["parts"])
			{
				Types += Part["type"].get<std::string>() + " ";
			}
			CHECK(Has(Types, "tfair.list ") && Has(Types, "tshop.list ") && !Has(Types, "stolen"));
			// A piece of an installed app that has no kind of that name.
			CHECK(Has(World.Drawn(Pieces(R"([{"type": "tshop.stolen"}])")), "which does not bring it any more."));
			const std::string Usual = std::exchange(GApps->Look, std::string(300001, ' '));
			CHECK_EQ(Visit("/site/assets/part.css").Body, std::string(".tfair-list{color:var(--ink)}\n"));
			GApps->Look = Usual;
		});
	}

	void PageTests()
	{
		Run("website parts: an app has pages of its own, but at no address a page of the website stands at", []
		{
			const FWebsiteWorld World(WithShop());
			const Server::FReply Shop = Visit("/site/shop", {{Server::QueryString, "of=1"}});
			CHECK(Shop.Status == 200 && Has(Shop.Body, "<title>The shop &lt;1&gt;</title>") && Has(Shop.Body, ", of=1\">") && Has(Shop.Body, "Good morning") && Has(Shop.Body, "<header") && Has(Shop.Body, "noindex"));
			CHECK_EQ(Shop.Header("Cache-Control"), std::string("no-cache"));
			CHECK(!Has(Visit("/site/shop").Body, "noindex"));
			const Server::FReply Private = Visit("/site/shop/private");
			CHECK(Private.Status == 200 && Private.Header("Cache-Control") == "no-store" && Has(Private.Body, "noindex"));
			CHECK(Has(Visit("/site/shop/hidden").Body, "noindex"));
			CHECK_EQ(Visit("/site/shop/title-1000").Status, 200);
			for (const char* const Path : {"/site/shop/none", "/site/shop/broken", "/site/shop/steps", "/site/shop/throws", "/site/shop/title-1001", "/site/shop//", "/site/shop/Private", "/site/shop/to-itself", "/site/shop/to-file", "/site/shop/to-lines", "/site/shop/to-far"})
			{
				const Server::FReply None = Visit(Path);
				CHECK(None.Status == 404 && Has(None.Body, "<header") && None.Header("Location").empty() && !Has(None.Body, "shelves") && !Has(None.Body, "evil"));
			}
			const Server::FReply Onward = Visit("/site/shop/to-shop");
			CHECK(Onward.Status == 302 && Onward.Header("Location") == "/site/shop?of=1" && Onward.Header("Cache-Control") == "no-cache");
			CHECK_EQ(Server::Handle("POST", "/site/shop", "", {}).Status, 405);
			// The front page is the app's until one of the website's is published, which the editor is told.
			CHECK(Has(Visit("/site").Body, "The shop"));
			CHECK(Draw(World.Writer, World.Home, GoodContent()).Body["covers"] == true);
			World.Release(World.Home, GoodContent(), 0);
			CHECK(!Has(Visit("/site").Body, "The shop"));
			const st_id Bikes = On(World.Writer, "website.page", "create", {{"values", {{"name", "Bikes"}}}}).Body.at("id").get<st_id>();
			CHECK(Draw(World.Writer, Bikes, GoodContent()).Body["covers"] == false);
		});

		Run("website parts: the pages of an app are found in every language, and search engines are told of those it names", []
		{
			const FWebsiteWorld World(WithShop());
			FJsonDoc Shared = World.Shared();
			Shared["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
			World.Share(Shared, 0);
			const std::string French = Visit("/site/fr/shop").Body;
			CHECK(Has(French, "<html lang=\"fr\">") && Has(French, "content=\"In fr, \"") && Has(French, "href=\"/site/fr/shop/basket\""));
			CHECK_EQ(Visit("/site/fr/shop/to-shop").Header("Location"), std::string("/site/fr/shop?of=1"));
			const st_id About = On(World.Writer, "website.page", "create", {{"values", {{"name", "About"}, {"is_unlisted", true}}}}).Body.at("id").get<st_id>();
			World.Release(About, GoodContent(), 0);
			AsSystem([&](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://example.com");
				Env.Commit();
			});
			// "about" is a page of the website that search engines are not told of, and the app's behind it is none either.
			const std::string Map = Visit("/site/sitemap.xml").Body;
			CHECK_EQ(Map.substr(Map.find("<url>")), std::string("<url><loc>https://example.com/site/shop</loc></url>\n<url><loc>https://example.com/site/fr/shop</loc></url>\n<url><loc>https://example.com/site/shop/red-bike</loc></url>\n<url><loc>https://example.com/site/fr/shop/red-bike</loc></url>\n</urlset>\n"));
		});

		Run("website parts: a picture of an app is given out as what its bytes are, and nothing else is", []
		{
			const FWebsiteWorld World(WithShop());
			const Server::FReply Picture = Visit(std::string("/site/assets/picture/") + PngKey);
			CHECK(Picture.Status == 200 && Picture.Body == Png() && Picture.Header("Content-Type") == "image/png" && Has(Picture.Header("Cache-Control"), "immutable") && Has(Picture.Header("Content-Security-Policy"), "default-src 'none'"));
			for (const std::string& Key : {std::string(SvgKey), std::string(ThrowsKey), std::string(LargeKey), std::string(32, '5'), std::string("0123"), std::string(32, 'G')})
			{
				CHECK_EQ(Visit("/site/assets/picture/" + Key).Status, 404);
			}
			CHECK_EQ(Keep(World.Writer, World.Home, Changed("/sections/0/items/3/art", std::string("file:") + PngKey)).Error(), std::string());
			CHECK(Has(Keep(World.Writer, World.Home, Changed("/sections/0/items/3/art", std::string("file:") + SvgKey)).Error(), "Section 1, item 4: this picture is not there any more."));
		});
	}

	void KeptListTests()
	{
		Run("website parts: a browser has a piece drawn from the list it keeps, and no other kind of piece", []
		{
			const FWebsiteWorld World(WithShop());
			constexpr const char* Route = "/site/assets/part";
			const FRemote Drawn = PostAs(Route, ParseJson(R"({"type": "tshop.basket", "language": "", "kept": [{"key": "34", "amount": 2}, {"key": "é<", "amount": 9999}]})"));
			CHECK_EQ(Drawn.Status, 200);
			const std::string Html = Drawn.Status == 200 ? Drawn.Body["html"].get<std::string>() : std::string();
			CHECK(Html.starts_with(R"(<div data-kept="tshop" data-type="tshop.basket" data-language="">)") && Has(Html, OnPage(R"("kept":[{"amount":2,"key":"34"},{"amount":9999,"key":"é<"}])")));
			CHECK_EQ(Drawn.Body.size(), size_t{1});
			CHECK(Has(PostAs(Route, ParseJson(R"({"type": "tshop.basket"})")).Body.dump(), "&quot;kept&quot;:[]"));
			// Whether there is none of that name, or it is not for this, is not said.
			const FRemote None = PostAs(Route, ParseJson(R"({"type": "tshop.nothing"})"));
			for (const char* const Type : {"tshop.list", "tshop.fails", "sale.basket", "title", "", "../x"})
			{
				const FRemote Answer = PostAs(Route, {{"type", Type}});
				CHECK(Answer.Status == 404 && Answer.Body == None.Body);
			}
		});

		Run("website parts: what is no list, or says more than was asked, is refused before any app hears of it", []
		{
			const FWebsiteWorld World(WithShop());
			constexpr const char* Route = "/site/assets/part";
			FJsonDoc Lines = FJsonDoc::array();
			for (int Nth = 0; Nth < 30; ++Nth)
			{
				Lines.push_back({{"key", std::string(100, 'x')}, {"amount", 1}});
			}
			CHECK_EQ(PostAs(Route, {{"type", "tshop.basket"}, {"kept", Lines}}).Status, 200);
			Lines.push_back(Lines[0]);
			CHECK_EQ(PostAs(Route, {{"type", "tshop.basket"}, {"kept", Lines}}).Status, 422);
			for (const char* const Kept : {R"("x")", R"({"key": "a", "amount": 1})", R"([5])", R"([{"key": "a"}])", R"([{"amount": 1}])", R"([{"key": "", "amount": 1}])", R"([{"key": 5, "amount": 1}])", R"([{"key": "a", "amount": 0}])", R"([{"key": "a", "amount": 10000}])", R"([{"key": "a", "amount": "1"}])", R"([{"key": "a", "amount": 1.5}])", R"([{"key": "a", "amount": 1, "price": 0}])", R"([{"key": "a\u0000", "amount": 1}])"})
			{
				CHECK_EQ(PostAs(Route, {{"type", "tshop.basket"}, {"kept", ParseJson(Kept)}}).Status, 422);
			}
			CHECK_EQ(PostAs(Route, {{"type", "tshop.basket"}, {"kept", FJsonDoc::array({{{"key", std::string(101, 'x')}, {"amount", 1}}})}}).Status, 422);
			for (const char* const Body : {R"({"type": "tshop.basket", "title": "x"})", R"({"type": "tshop.basket", "editor": true})", R"({"type": "tshop.basket", "query": "x"})", "[]", "5", "{", "", "{\"type\": \"\xff\"}"})
			{
				CHECK_EQ(Server::Handle("POST", Route, Body, {}).Status, 422);
			}
			CHECK_EQ(Visit(Route).Status, 404);
			// A language that is none of the website's is not passed on.
			CHECK(!Has(PostAs(Route, {{"type", "tshop.basket"}, {"language", "xx"}}).Body.dump(), "xx"));
		});

		Run("website parts: one sender has three hundred pieces drawn in ten minutes", []
		{
			const FWebsiteWorld World(WithShop());
			const auto Ask = []
			{ return Server::Handle("POST", "/site/assets/part", R"({"type": "tshop.nothing"})", {{Server::RemoteAddress, "203.0.113.9"}}).Status; };
			for (int Nth = 0; Nth < 300; ++Nth)
			{
				CHECK_EQ(Ask(), 404);
			}
			CHECK_EQ(Ask(), 429);
		});
	}

	FJsonDoc Order(const char* Person, const FJsonDoc& More = FJsonDoc::object())
	{
		FJsonDoc Out{{"to", "tshop.order"}, {"fields", {{"person", Person}, {"extras", {"bell", "lock"}}}}, {"kept", ParseJson(R"([{"key": "34", "amount": 1}])")}, {"once", "0123456789abcdef"}, {"path", "shop"}, {"website", ""}};
		Out.update(More);
		return Out;
	}

	// Answers the first form of a page as the website's script does; `More`: what is said otherwise.
	FRemote Answer(const std::string& Path, const FJsonDoc& Answers, const FJsonDoc& More = FJsonDoc::object())
	{
		FJsonDoc Out{{"path", Path}, {"query", ""}, {"form", "ask"}, {"answers", Answers}, {"website", ""}};
		Out.update(More);
		Out["edition"] = EditionAt(Path, Out["query"].get<std::string>());
		return PostAs("/site/assets/send", Out);
	}

	void FormTests()
	{
		Run("website parts: a form of the website on a page of an app is taken as one on any other page is", []
		{
			const FWebsiteWorld World(WithShop());
			FJsonDoc Shared = World.Shared();
			Shared["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
			Shared["footer"] = PageOf(ParseJson(R"([{"type": "form", "name": "News", "list": [{"title": "Words"}]}])")).at("sections");
			Shared["footer"][0]["items"][0]["id"] = "news";
			World.Share(Shared, 0);
			CHECK_EQ(Answer("shop/contact", FJsonDoc::array({"Large"})).Error(), std::string());
			CHECK_EQ(Answer("fr/shop/contact", FJsonDoc::array({"Petit"})).Error(), std::string());
			CHECK_EQ(Answer("shop/contact", FJsonDoc::array({"Small", "red"}), {{"query", "of=1"}}).Error(), std::string());
			CHECK_EQ(Answer("shop", FJsonDoc::array({"Hello"}), {{"form", "news"}}).Error(), std::string());
			const FJsonDoc Kept = On(World.Second, "website.message", "search", {{"fields", {"name", "answers", "path"}}, {"order", "id"}}).Body.at("records");
			FJsonDoc Said = FJsonDoc::array();
			for (const FJsonDoc& One : Kept)
			{
				Said.push_back(FJsonDoc::array({One["name"], One["answers"], One["path"]}));
			}
			CHECK_EQ(Said, ParseJson(R"([["Ask the shop", "Size\nLarge", "/site/shop/contact"], ["Ask the shop", "Taille\nPetit", "/site/fr/shop/contact"], ["Ask the shop", "Size\nSmall\n\nAbout of=1\nred", "/site/shop/contact"], ["News", "Words\nHello", "/site/shop"]])"));
		});

		Run("website parts: a form on a page of an app takes no more than one on any other page, and none that nobody is shown", []
		{
			const FWebsiteWorld World(WithShop());
			CHECK_EQ(Answer("shop/contact", FJsonDoc::array({"Huge"})).Error(), std::string("For \"Size\", choose from what is offered."));
			CHECK_EQ(Answer("shop/contact", FJsonDoc::array({""})).Error(), std::string("Nothing is filled in yet."));
			CHECK_EQ(Answer("shop/contact", FJsonDoc::array({"Small", "red"})).Status, 422);              // the page asks that behind another address
			CHECK_EQ(Answer("shop/contact", FJsonDoc::array({"Small"}), {{"website", "x"}}).Status, 200); // a robot is thanked
			for (const char* const Path : {"shop", "shop/none", "shop/throws", "shop/to-shop", "shop/steps", "shop//contact", "assets/x"})
			{
				CHECK_EQ(Answer(Path, FJsonDoc::array({"Small"})).Status, 404);
			}
			CHECK_EQ(Answer("shop/contact", FJsonDoc::array({"Small"}), {{"form", "other"}}).Status, 404);
			// Where a page of the website covers the app's, visitors are shown that alone.
			const st_id Covering = On(World.Writer, "website.page", "create", {{"values", {{"name", "Ask"}, {"path", "shop/contact"}}}}).Body.at("id").get<st_id>();
			World.Release(Covering, GoodContent(), 0);
			CHECK_EQ(Answer("shop/contact", FJsonDoc::array({"Small"})).Status, 404);
			CHECK_EQ(On(World.Writer, "website.message", "count").Body.at("count"), 0);
		});
	}

	void SendingTests()
	{
		constexpr const char* Route = "/site/assets/send";
		Run("website parts: what is sent to an app is given to it, and what it answers is told", []
		{
			const FWebsiteWorld World(WithShop());
			const FRemote Taken = PostAs(Route, Order("Ada"));
			CHECK_EQ(Taken.Status, 200);
			CHECK(Taken.Body["onward"] == "/site/shop/order-7" && !Taken.Body["thanks"].get<std::string>().empty());
			CHECK_EQ(PartnersCalled("Ordered by Ada"), 1);
			FJsonDoc Sent = FJsonDoc::parse(GApps->Sent);
			CHECK(Sent["language"].is_string() && Sent.erase("language") == 1);
			CHECK_EQ(Sent, ParseJson(R"({"fields": {"person": "Ada", "extras": ["bell", "lock"]}, "kept": [{"key": "34", "amount": 1}], "once": "0123456789abcdef", "instead": [], "path": "shop"})"));
			const FRemote Far = PostAs(Route, Order("far"));
			CHECK_EQ(Far.Body["onward"], FJsonDoc("")); // it leads nobody away
			// The numbers of what was sent before without an answer are told too, five of them.
			const FJsonDoc Five = {"a", "b", "c", "d", std::string(20, 'e')};
			CHECK_EQ(PostAs(Route, Order("Ada", {{"instead", Five}})).Status, 200);
			const FJsonDoc SentFive = FJsonDoc::parse(GApps->Sent);
			CHECK_EQ(SentFive["instead"], Five);
		});

		Run("website parts: what an app did for something it refused, or failed at, is undone", []
		{
			const FWebsiteWorld World(WithShop());
			const FRemote Late = PostAs(Route, Order("late"));
			CHECK(Late.Status == 409 && Late.Error() == "There is only one left.");
			for (const char* const Person : {"nobody", "odd", "wordy"})
			{
				const FRemote Failed = PostAs(Route, Order(Person));
				CHECK(Failed.Status == 500 && !Has(Failed.Body.dump(), "drawer"));
			}
			for (const char* const Name : {"Ordered by late", "Ordered by nobody", "Ordered by odd", "Ordered by wordy"})
			{
				CHECK_EQ(PartnersCalled(Name), 0);
			}
			CHECK_EQ(PostAs(Route, Order("Ada", {{"to", "tshop.nothing"}})).Status, 404);
			CHECK_EQ(PostAs(Route, Order("Ada", {{"to", "sale.order"}})).Status, 404);
			// Who fills in the box nobody sees is thanked and not heard.
			CHECK_EQ(PostAs(Route, Order("robot", {{"website", "x"}})).Status, 200);
			CHECK_EQ(PartnersCalled("Ordered by robot"), 0);
		});

		Run("website parts: an order that got in the way of somebody else's work is given to the app again, and taken once", []
		{
			const FWebsiteWorld World(WithShop());
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["ir.config_parameter"], Env.Vals({{"key", "tshop.clash"}, {"value", "none"}}));
				Env.Commit();
			});
			GClashTries = 0;
			CHECK_EQ(PostAs(Route, Order("clash")).Status, 200);
			CHECK_EQ(GClashTries, 2);
			CHECK_EQ(PartnersCalled("Ordered by clash"), 1);
		});

		Run("website parts: what is sent has the shape it says, and no more than fits", []
		{
			const FWebsiteWorld World(WithShop());
			const std::vector<FJsonDoc> Odd = {{{"to", 5}}, {{"to", "tshop"}}, {{"to", "tshop._take"}, {"once", ""}}, {{"once", "a b"}}, {{"once", nullptr}}, {{"fields", "x"}}, {{"fields", nullptr}}, {{"fields", {{"a b", "x"}}}}, {{"fields", {{"a", 5}}}}, {{"fields", {{"a", {{"b", "x"}}}}}}, {{"fields", {{"a", FJsonDoc::array({5})}}}}, {{"fields", {{"a", std::string(5001, 'x')}}}}, {{"fields", {{"a", "\x01"}}}}, {{"kept", 5}}, {{"path", "a b"}}, {{"path", "../etc"}}, {{"status", 200}}, {{"language", "fr"}}, {{"form", "f1"}}, {{"instead", "a"}}, {{"instead", {5}}}, {{"instead", {"a b"}}}, {{"instead", {""}}}, {{"instead", {"a", "b", "c", "d", "e", "f"}}}};
			for (const FJsonDoc& More : Odd)
			{
				CHECK_EQ(PostAs(Route, Order("Ada", More)).Status, 422);
			}
			FJsonDoc Fields = FJsonDoc::object();
			for (int Nth = 0; Nth < 100; ++Nth)
			{
				const std::string Key = "f" + std::to_string(Nth);
				Fields[std::string_view(Key)] = "x";
			}
			CHECK_EQ(PostAs(Route, Order("", {{"fields", Fields}})).Status, 200);
			Fields["one_more"] = "x";
			CHECK_EQ(PostAs(Route, Order("", {{"fields", Fields}})).Status, 422);
			const std::string Long(4900, 'x');
			CHECK_EQ(PostAs(Route, Order("", {{"fields", {{"a", Long}, {"b", Long}, {"c", Long}, {"d", Long}}}})).Status, 200);
			CHECK_EQ(PostAs(Route, Order("", {{"fields", {{"a", Long}, {"b", Long}, {"c", Long}, {"d", Long}, {"e", Long}}}})).Status, 422);
			const FJsonDoc Many(std::vector<std::string>(50, "x"));
			CHECK_EQ(PostAs(Route, Order("", {{"fields", {{"a", Many}}}})).Status, 200);
			CHECK_EQ(PostAs(Route, Order("", {{"fields", {{"a", std::vector<std::string>(51, "x")}}}})).Status, 422);
		});
	}

	void AppsWebsitePartTestsEach()
	{
		KindTests();
		DrawingTests();
		GoneTests();
		TwoAppsTests();
		PageTests();
		KeptListTests();
		FormTests();
		SendingTests();
	}
} // namespace

extern const FArea AppsWebsitePartTests;
constinit const FArea AppsWebsitePartTests("website parts", {&AppTshop, &AppTfair}, AppsWebsitePartTestsEach);
