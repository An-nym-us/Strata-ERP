// The website in several languages: translated words and links, addresses behind a language, and what may be kept of them.
#include "StudioWorld.h"
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_config_parameter.h>

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	FJsonDoc Languages()
	{
		return ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}, {"code": "ar", "name": "العربية"}])");
	}

	// The website in three languages, with a menu that leads to pages and elsewhere.
	struct FLanguageWorld : FWebsiteWorld
	{
		FJsonDoc Common{};

		FLanguageWorld() noexcept(false)
		{
			Common = Shared();
			Common["languages"] = Languages();
			Common["header"]["label"] = "Write to us";
			Common["header"]["to"] = "/site/contact";
			Common["menu"] = ParseJson(R"([{"id": "m1", "title": "Rides", "to": "/site/rides?from=menu"}, {"id": "m2", "title": "Outside", "to": "https://example.com/site/rides"},
				{"id": "m3", "title": "Front", "to": "/site"}, {"id": "m4", "title": "File", "to": "/site/assets/site.css"}, {"id": "m5", "title": "Other", "to": "/sites"}])");
			Common["copyright"] = "Since 1987";
			Common["texts"] = ParseJson(R"({"fr": {"Rides": "Balades", "Write to us": "Écrivez-nous", "Since 1987": "Depuis 1987"}})");
			Share(Common, 0);
		}
		FLanguageWorld(const FLanguageWorld&) = delete;
		FLanguageWorld& operator=(const FLanguageWorld&) = delete;
		FLanguageWorld(FLanguageWorld&&) = delete;
		FLanguageWorld& operator=(FLanguageWorld&&) = delete;
		~FLanguageWorld() = default;
		st_id NewPage(const char* Name) const
		{
			return On(Writer, "website.page", "create", {{"values", {{"name", Name}}}}).Body.at("id").get<st_id>();
		}
	};
	FJsonDoc Translated()
	{
		FJsonDoc Out = PageOf(ParseJson(R"([
			{"type": "title", "text": [{"t": "Good "}, {"t": "morning", "b": true}]},
			{"type": "table", "list": [{"cells": ["Check", "+"]}]},
			{"type": "form", "id": "f1", "name": "Bike", "list": [{"title": "Size", "kind": "one", "choices": "Small\nLarge"}]}])"));
		Out["texts"] = ParseJson(R"({"fr": {"morning": "matin", "Good ": "Bon ", "Check": "Contrôle", "Bike": "Vélo", "Size": "Taille", "Small\nLarge": "Petit\nGrand", "Home": "Accueil", "About bikes": "Des vélos"}})");
		return Out;
	}
	FRemote SendSize(const char* Path, const char* Size)
	{
		return AskAs({}, "POST", "/site/assets/send", {{"path", Path}, {"form", "f1"}, {"edition", EditionAt(Path)}, {"answers", {Size}}, {"website", ""}});
	}

	void TranslationTests()
	{
		Run("website languages: a page stands behind each language with the words and links it has there", []
		{
			const FLanguageWorld World;
			World.Release(World.Home, Translated(), 0);
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {World.Home}}, {"values", {{"description", "About bikes"}}}}).Status, 200);
			const std::string First = Visit("/site").Body;
			const std::string French = Visit("/site/fr").Body;
			const std::string Arabic = Visit("/site/ar/").Body;
			CHECK(Has(First, "<html lang=\"en\"><head>") && Has(First, "<title>Home</title>") && Has(First, ">Good <strong>morning</strong></h2>") && Has(First, "href=\"/site/rides?from=menu\">Rides</a>"));
			CHECK(Has(French, "<html lang=\"fr\"><head>") && Has(French, "<title>Accueil</title>") && Has(French, "content=\"Des vélos\"") && Has(French, ">Bon <strong>matin</strong></h2>") && Has(French, "Contrôle"));
			CHECK(Has(French, "<a class=\"brand\" href=\"/site/fr\">") && Has(French, "href=\"/site/fr/rides?from=menu\">Balades</a>") && Has(French, "href=\"/site/fr/contact\">Écrivez-nous</a>") && Has(French, "href=\"/site/fr\" aria-current=\"page\">Front</a>"));
			CHECK(Has(French, "href=\"https://example.com/site/rides\"") && Has(French, "href=\"/site/assets/site.css\">File") && Has(French, "href=\"/sites\">Other"));
			CHECK(Has(French, "<p class=\"copyright\">Depuis 1987</p>"));
			CHECK(Has(Arabic, "<html lang=\"ar\" dir=\"rtl\"><head>") && Has(Arabic, "><bdi dir=\"ltr\">Good <strong>morning</strong></bdi></h2>")); // not translated yet
			CHECK(Has(French, "<details class=\"more languages\"><summary>Français</summary><ul><li><a href=\"/site\" lang=\"en\">English</a></li><li><a href=\"/site/fr\" lang=\"fr\" aria-current=\"true\">Français</a></li><li><a href=\"/site/ar\" lang=\"ar\">"));
			CHECK_EQ(Visit("/site/en").Status, 404); // the first one stands behind no language
			CHECK_EQ(Visit("/site/nl").Status, 404);
			const Server::FReply Missing = Visit("/site/fr/none");
			CHECK(Missing.Status == 404 && Has(Missing.Body, "Balades") && Has(Missing.Body, "<a href=\"/site/ar\" lang=\"ar\">"));
		});

		Run("website languages: words nobody translated keep their own direction on a page read from the right, and all others that of the page", []
		{
			const FLanguageWorld World;
			FJsonDoc Page = PageOf(ParseJson(R"([
			{"type": "words", "text": [{"t": "What we do."}]}, {"type": "words", "text": [{"t": "Kept."}]}, {"type": "words", "text": [{"t": "Fernhill \u0647\u0646\u0627."}]}, {"type": "words", "text": [{"t": "1200+"}]},
			{"type": "words", "text": [{"t": "\u00c9."}]}, {"type": "words", "text": [{"t": "\u65e5\u672c."}]}, {"type": "words", "text": [{"t": "\u0939."}]},
			{"type": "number", "value": 12, "before": "", "after": " km", "title": "By bike."}, {"type": "questions", "list": [{"title": "How long?", "text": "Two days.\nOften one."}]},
			{"type": "pairs", "heading": "Open.", "list": [{"title": "Monday.", "value": "9 to 18."}]}, {"type": "button", "label": "Go on."},
			{"type": "form", "name": "Bike", "list": [{"title": "Size?", "kind": "many", "choices": "Small."}]}])"));
			Page["texts"] = ParseJson(R"({"ar": {"Kept.": "\u0645\u062d\u0641\u0648\u0638."}})");
			World.Release(World.Home, Page, 0);
			const std::string Arabic = InTag(Visit("/site/ar").Body, "main");
			const auto Left = [](const std::string& Words)
			{ return "<bdi dir=\"ltr\">" + Words + "</bdi>"; };
			for (const std::string& Expected : {">" + Left("What we do.") + "</p>", std::string(">\u0645\u062d\u0641\u0648\u0638.</p>"), std::string(">Fernhill \u0647\u0646\u0627.</p>"), std::string(">1200+</p>"), ">" + Left("\u00c9.") + "</p>", ">" + Left("\u65e5\u672c.") + "</p>", ">" + Left("\u0939.") + "</p>",
			                                    "<b>" + Left("<span data-count>12</span> km") + "</b><span>" + Left("By bike.") + "</span>", "<summary>" + Left("How long?") + "</summary><p>" + Left("Two days.<br>Often one.") + "</p>",
			                                    "<h3>" + Left("Open.") + "</h3><dl><div><dt>" + Left("Monday.") + "</dt><dd>" + Left("9 to 18.") + "</dd>", ">" + Left("Go on.") + "</a>", "<legend>" + Left("Size?") + "</legend>", "value=\"Small.\"><span>" + Left("Small.") + "</span>"})
			{
				CHECK_EQ(Drawn(Arabic, Expected), Expected);
			}
			CHECK(!Has(Visit("/site").Body, "<bdi") && !Has(Visit("/site/fr").Body, "<bdi"));
		});

		Run("website languages: a form is answered in the language it was shown in", []
		{
			const FLanguageWorld World;
			World.Release(World.Home, Translated(), 0);
			CHECK(Has(Visit("/site/fr").Body, "data-path=\"fr\"") && Has(Visit("/site/fr").Body, "<option>Grand</option>"));
			CHECK_EQ(SendSize("fr", "Grand").Status, 200);
			CHECK_EQ(SendSize("fr", "Large").Status, 422);
			CHECK_EQ(SendSize("", "Large").Status, 200);
			CHECK_EQ(SendSize("", "Grand").Status, 422);
			const FJsonDoc Kept = On(World.Writer, "website.message", "search", {{"fields", {"name", "answers", "path"}}, {"order", "id"}}).Body.at("records");
			CHECK(Kept.size() == 2 && Kept[0]["name"] == "Bike" && Kept[0]["answers"] == "Taille\nGrand" && Kept[0]["path"] == "/site/fr" && Kept[1]["path"] == "/site");
		});

		Run("website languages: a question that waits for a choice waits for its words in each language", []
		{
			const FLanguageWorld World;
			FJsonDoc Page = PageOf(ParseJson(R"([{"type": "form", "id": "f1", "list": [
			{"title": "Size", "kind": "one", "choices": "Small\nLarge", "key": "size"},
			{"title": "Colour", "needed": true, "if_key": "size", "if_what": "Large"}]}])"));
			Page["texts"] = ParseJson(R"({"fr": {"Small\nLarge": "Petit\nGrand"}, "ar": {"Small\nLarge": "Large"}})");
			World.Release(World.Home, Page, 0);
			const auto Answered = [](const char* Path, const char* Size)
			{ return AskAs({}, "POST", "/site/assets/send", {{"path", Path}, {"form", "f1"}, {"edition", EditionAt(Path)}, {"answers", {Size, ""}}, {"website", ""}}); };
			CHECK(Has(Visit("/site/fr").Body, R"(data-if="0" data-how="is" data-what="1" data-needed>)") && Has(Visit("/site/fr").Body, "est « Grand »."));
			const std::string Edition = EditionAt("fr");
			CHECK_EQ(Answered("fr", "Petit").Status, 200);
			CHECK_EQ(Answered("fr", "Grand").Error(), std::string("Il manque encore une réponse à « Colour »."));
			CHECK_EQ(Answered("", "Small").Status, 200);
			CHECK_EQ(Answered("", "Large").Error(), std::string("\"Colour\" is still open."));
			// Fewer choices than in the first language: which of them is meant nobody can say, so it is asked.
			CHECK(!Has(Visit("/site/ar").Body, "data-if="));
			CHECK_EQ(Answered("ar", "Large").Error(), std::string("لم تتم الإجابة عن «Colour» بعد."));
			// A form that waits for another choice is another form, in each language.
			Page["sections"][0]["items"][0]["list"][1]["if_what"] = "Small";
			World.Release(World.Home, Page, 1);
			CHECK(EditionAt("fr") != Edition && Has(Visit("/site/fr").Body, "est « Petit »."));
		});

		Run("website languages: one language alone changes nothing, and none is offered", []
		{
			const FWebsiteWorld World;
			World.Release(World.Home, GoodContent(), 0);
			CHECK(!Has(Visit("/site").Body, "class=\"more languages\"") && Has(Visit("/site").Body, "<html lang=\"en\">"));
			FJsonDoc Shared = World.Shared();
			Shared["languages"] = ParseJson(R"([{"code": "pt_BR", "name": "Português"}])");
			World.Share(Shared, 0);
			CHECK(!Has(Visit("/site").Body, "class=\"more languages\"") && Has(Visit("/site").Body, "<html lang=\"pt-BR\">"));
			CHECK_EQ(Visit("/site/pt_BR").Status, 404);
		});
	}

	void FirstVisitTests()
	{
		Run("website languages: a page as it was written says where a first visit may be led, and answers everybody the same", []
		{
			const FLanguageWorld World;
			World.Release(World.Home, Translated(), 0);
			const std::string First = Visit("/site").Body;
			const std::string Led = "data-first-visit";
			const std::string Ready = " data-ready>";
			CHECK(Has(First, R"(<details class="more languages" data-first-visit><summary>English</summary><ul><li><a href="/site" lang="en" aria-current="true" data-ready>English</a></li><li><a href="/site/fr" lang="fr" data-ready>Français</a></li><li><a href="/site/ar" lang="ar">العربية</a></li></ul></details>)"));
			CHECK_EQ(Visit("/site", {{"Accept-Language", "fr"}}).Body, First);
			for (const char* const Path : {"/site/fr", "/site/ar", "/site/none"})
			{
				const std::string Page = Visit(Path).Body;
				CHECK(Has(Page, "class=\"more languages\"") && !Has(Page, Led) && !Has(Page, Ready));
			}
			const std::string Arranged = World.Drawn(Translated(), World.Common);
			CHECK(Has(Arranged, "class=\"more languages\"") && !Has(Arranged, Led) && !Has(Arranged, Ready));
		});

		Run("website languages: a page is translated once something that stands on it is, and not by what is left of older words", []
		{
			const FLanguageWorld World;
			const char* const Ready = "lang=\"fr\" data-ready>";
			FJsonDoc Page = GoodContent();
			Page["texts"] = ParseJson(R"({"fr": {"Good evening": "Bonsoir", "Go on": "Go on", "Cargo": ""}})"); // gone, the same, and nothing
			World.Release(World.Home, Page, 0);
			CHECK(Has(Visit("/site").Body, "data-first-visit") && !Has(Visit("/site").Body, Ready));
			Page["texts"]["fr"]["Good morning"] = "Bonjour";
			World.Release(World.Home, Page, 1);
			CHECK(Has(Visit("/site").Body, Ready));
		});

		Run("website languages: the website can leave a first visit where it is", []
		{
			const FLanguageWorld World;
			World.Release(World.Home, Translated(), 0);
			FJsonDoc Common = World.Common;
			Common["first_visit"] = "written";
			World.Share(Common, 1);
			CHECK(Has(Visit("/site").Body, "class=\"more languages\"") && !Has(Visit("/site").Body, "data-first-visit") && !Has(Visit("/site").Body, " data-ready>"));
			Common["first_visit"] = "browser";
			World.Share(Common, 2);
			CHECK(Has(Visit("/site").Body, "data-first-visit") && Has(Visit("/site").Body, "lang=\"fr\" data-ready>"));
		});
	}

	void AddressTests()
	{
		Run("website languages: an address leads on in its language, and search engines are told of each", []
		{
			const FLanguageWorld World;
			const st_id Rides = World.NewPage("Rides");
			World.Release(Rides, GoodContent(), 0);
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {Rides}}, {"values", {{"path", "tours"}}}}).Status, 200);
			CHECK_EQ(Visit("/site/fr/rides").Header("Location"), std::string("/site/fr/tours"));
			AsSystem([&](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://example.com");
				Env.Commit();
			});
			CHECK(Has(Visit("/site/fr/tours").Body, R"(<link rel="canonical" href="https://example.com/site/fr/tours"><link rel="alternate" hreflang="en" href="https://example.com/site/tours"><link rel="alternate" hreflang="fr" href="https://example.com/site/fr/tours"><link rel="alternate" hreflang="ar" href="https://example.com/site/ar/tours"><link rel="alternate" hreflang="x-default" href="https://example.com/site/tours">)"));
			CHECK(Has(Visit("/site/sitemap.xml").Body, "<url><loc>https://example.com/site/tours</loc></url>\n<url><loc>https://example.com/site/fr/tours</loc></url>\n<url><loc>https://example.com/site/ar/tours</loc></url>\n</urlset>"));
		});

		Run("website languages: no page stands where those of a language would, whichever came first", []
		{
			const FLanguageWorld World;
			const st_id Rides = World.NewPage("Rides");
			const auto Move = [&](const char* Path)
			{ return On(World.Writer, "website.page", "write", {{"ids", {Rides}}, {"values", {{"path", Path}}}}); };
			CHECK(Has(Move("fr").Error(), "Addresses that begin with \"fr\" are those of the pages in that language."));
			CHECK(Has(Move("fr/rides").Error(), "Addresses that begin with \"fr\""));
			CHECK_EQ(Move("nl/rides").Status, 200);
			CHECK_EQ(Move("en").Status, 200);
			CHECK_EQ(Move("nl").Status, 200);
			const st_id Named = World.NewPage("FR"); // gets an address of its own from its name all the same
			CHECK_EQ(On(World.Writer, "website.page", "read", {{"ids", {Named}}, {"fields", {"path"}}}).Body.at("records").at(0).at("path"), "fr-2");
			FJsonDoc Shared = World.Common;
			Shared["languages"].push_back({{"code", "nl"}, {"name", "Nederlands"}});
			CHECK_EQ(KeepShared(World.Writer, World.Site, Shared, 1).Status, 200);
			CHECK(Has(AskShared(World.Writer, "publish", FJsonDoc::array({World.Site, "", 1})).Error(), "The page \"Rides\" stands where the pages in \"nl\" would."));
		});
	}

	void KeepingTests()
	{
		Run("website languages: translations and languages are kept only as such", []
		{
			const FWebsiteWorld World;
			const auto WithTexts = [](const FJsonDoc& Texts)
			{
				FJsonDoc Out = GoodContent();
				Out["texts"] = Texts;
				return Out;
			};
			for (const char* const Bad : {R"([])", R"("fr")", R"({"f r": {}})", R"({"": {}})", R"({"fr": []})", R"({"fr": {"a": 1}})", R"({"fr": {"a": {"b": "c"}}})", R"({"fr": {"a": "b\u0000"}})", R"({"fr": {"a\u0000": "b"}})"})
			{
				CHECK_EQ(Keep(World.Writer, World.Home, WithTexts(ParseJson(Bad))).Status, 422);
			}
			CHECK_EQ(Keep(World.Writer, World.Home, WithTexts({{"fr", {{"a", std::string(5001, 'x')}}}})).Status, 422);
			CHECK_EQ(Keep(World.Writer, World.Home, WithTexts({{"fr", {{"a", std::string(5000, 'x')}}}})).Status, 200);
			const auto WithLanguages = [&](const char* Text)
			{
				FJsonDoc Shared = World.Shared();
				Shared["languages"] = ParseJson(Text);
				return KeepShared(World.Second, World.Site, Shared).Status;
			};
			for (const char* const Bad : {R"({})", R"([{"code": "fr"}])", R"([{"name": "French"}])", R"([{"code": "f/r", "name": "French"}])", R"([{"code": "fr", "name": "French"}, {"code": "fr", "name": "Again"}])", R"([{"code": "fr", "name": "French", "more": 1}])"})
			{
				CHECK_EQ(WithLanguages(Bad), 422);
			}
			CHECK_EQ(WithLanguages("[]"), 200);
			const auto Many = [](size_t Count, const std::function<void(FJsonDoc&, const std::string&)>& One)
			{
				FJsonDoc Out;
				for (size_t Nth = 0; Nth < Count; ++Nth)
				{
					One(Out, "l" + std::to_string(Nth));
				}
				return Out;
			};
			const auto Languages = [&](size_t Count)
			{
				return Many(Count, [](FJsonDoc& Out, const std::string& Code)
				{ Out.push_back({{"code", Code}, {"name", Code}}); });
			};
			CHECK_EQ(WithLanguages(Languages(20).dump().c_str()), 200);
			CHECK_EQ(WithLanguages(Languages(21).dump().c_str()), 422);
			const auto Texts = [&](size_t InLanguages, size_t InOne)
			{
				const FJsonDoc Said = Many(InOne, [](FJsonDoc& Out, const std::string& Word)
				{ Out[std::string_view(Word)] = "x"; });
				return Keep(World.Writer, World.Home, WithTexts(Many(InLanguages, [&](FJsonDoc& Out, const std::string& Code)
				{ Out[std::string_view(Code)] = Said; })))
				    .Status;
			};
			CHECK_EQ(Texts(20, 1), 200);
			CHECK_EQ(Texts(21, 1), 422);
			CHECK_EQ(Texts(1, 5000), 200);
			CHECK_EQ(Texts(1, 5001), 422);
		});

		Run("website languages: an editor is told every text there is to translate, and shown the page in the language asked for", []
		{
			const FLanguageWorld World;
			const auto DrawIn = [&](const FJsonDoc& Content, const char* Language)
			{ return AskAs(World.Writer, "POST", "/api/website/draw", {{"page", World.Home}, {"content", Content}, {"language", Language}}).Body; };
			const auto StatusIn = [&](const std::string& Language)
			{ return AskAs(World.Writer, "POST", "/api/website/draw", {{"page", World.Home}, {"content", GoodContent()}, {"language", Language}}).Status; };
			CHECK_EQ(StatusIn(std::string(40, 'a')), 200);
			CHECK_EQ(StatusIn(std::string(41, 'a')), 422); // it stands in every link
			CHECK_EQ(StatusIn("f/r"), 422);
			const FJsonDoc French = DrawIn(Translated(), "fr");
			const FJsonDoc Plain = DrawIn(Translated(), "");
			CHECK(Has(French["html"].get<std::string>(), ">Bon <strong>matin</strong></h2>") && !Plain.contains("words") && Has(Plain["html"].get<std::string>(), ">Good <strong>morning</strong></h2>"));
			// Not what the form is called among its messages, nor ids; the name of the page is one of them.
			CHECK(French["words"]["page"] == ParseJson(R"(["Home", "Good ", "morning", "Check", "+", "Small\nLarge", "Size"])"));
			// The answers of a window are words of the page as well.
			const FJsonDoc Asking = PageOf(FJsonDoc::array(), {{"window", "age"}, {"yes", "I am"}, {"no", "I am not"}});
			const FJsonDoc Asked = DrawIn(Asking, "fr").at("words").at("page");
			CHECK(Has(Asked.dump(), "\"I am\"") && Has(Asked.dump(), "\"I am not\""));
			// A text is told once, one of blanks never, and what it was translated to is none, whatever the text is.
			FJsonDoc Twice = PageOf(ParseJson(R"([{"type": "title", "text": [{"t": "title"}, {"t": " \n"}, {"t": "title"}]}])"));
			Twice["texts"] = ParseJson(R"({"fr": {"title": "Titre"}})");
			const FJsonDoc Told = DrawIn(Twice, "fr").at("words").at("page");
			CHECK_EQ(Told, ParseJson(R"(["Home", "title"])"));
			const std::string Shared = French["words"]["shared"].dump();
			CHECK(Has(Shared, "\"Rides\"") && Has(Shared, "\"Write to us\"") && !Has(Shared, "Français") && !Has(Shared, "Balades") && !Has(Shared, "georgia") && !Has(Shared, "segoe"));
		});
	}

	// The questions that name a field of the page `Home`, about this one.
	std::vector<std::pair<const char*, FJsonDoc>> QuestionsAbout(const char* Field, st_id Home)
	{
		const FJsonDoc Holding = FJsonDoc::array({FJsonDoc::array({Field, "ilike", "phrase"})});
		return {{"read", {{"ids", {Home}}, {"fields", {Field}}}},
		        {"search", {{"fields", {Field}}}},
		        {"search_read", {{"fields", {"name", Field}}}},
		        {"search", {{"domain", Holding}}},
		        {"count", {{"domain", Holding}}},
		        {"search", {{"order", Field}}},
		        {"read_group", {{"groupby", {Field}}, {"aggregates", {"__count"}}}},
		        {"export", {{"fields", {Field}}, {"format", "csv"}}}};
	}

	void EditorsWordsTests()
	{
		Run("website languages: a translated sentence that was taken away stays with the editors, and nobody else is told that there is more", []
		{
			const FLanguageWorld World;
			AsSystem([&](FEnv& Env) // who may export, to be asked about the field and not about the role
			{
				const st_id Exporting = Env.Ref("base.group_allow_export").Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&Exporting, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			FJsonDoc Page = Translated();
			Page["sections"][0]["name"] = "For the boss";
			Page["texts"]["fr"]["We close in May"] = "Une vieille phrase";
			World.Release(World.Home, Page, 0);
			const std::string French = Visit("/site/fr").Body; // drawn from it all the same
			CHECK(Has(French, ">Bon <strong>matin</strong></h2>") && !Has(French, "vieille") && !Has(French, "the boss"));
			const auto Told = [&](const char* Field)
			{
				FStrings Out;
				for (const auto& [Action, Question] : QuestionsAbout(Field, World.Home))
				{
					const FRemote Answer = On(World.Reader, "website.page", Action, Question);
					CHECK(Has(Answer.Error(), std::string("model 'website.page' has no field '") + Field + "'"));
					Out.push_back(std::string(Action) + " " + std::to_string(Answer.Status) + " " + CodeOf(Answer));
				}
				return Out;
			};
			CHECK_EQ(Told("content"), Told("contents")); // the second is no field of a page
			const FJsonDoc Whole{{"ids", {World.Home}}};
			const FRemote Read = On(World.Reader, "website.page", "read", Whole);
			CHECK_EQ(Read.Status, 200);
			CHECK(Has(Read.Body.dump(), "\"Home\"") && !Has(Read.Body.dump(), "vieille") && !Has(Read.Body.dump(), "the boss"));
			const auto Named = [](const Server::FHeaders& Who)
			{ return Has(On(Who, "website.page", "fields_get").Body.at("fields").dump(), R"("name":"content")"); };
			CHECK(Named(World.Second) && !Named(World.Reader));
			for (const char* const Model : {"website", "website.version", "website.page.version", "website.section", "website.template"})
			{
				CHECK_EQ(On(World.Reader, Model, "search").Status, 404);
			}
			CHECK(Has(On(World.Second, "website.page", "read", {{"ids", {World.Home}}, {"fields", {"content"}}}).Body.dump(), "Une vieille phrase"));
			CHECK_EQ(WorkOn(World.Second, World.Home).at("content"), Page);
		});
	}

	// Publishes the writer's draft of what all pages share, in the work of `Env`.
	int64_t PublishShared(const FEnv& Env, st_id Site, int64_t Based)
	{
		constexpr TMethod<int64_t(int64_t, std::string_view, int64_t)> Publish{"publish"};
		return Env["website.version"].Call(Publish, Site, "", Based);
	}

	// A website with a published page, and a draft of what all pages share, in which they can be read in one other language too.
	struct FMomentWorld : FWebsiteWorld
	{
		st_id Rides = 0;

		FMomentWorld() noexcept(false)
		{
			Rides = On(Writer, "website.page", "create", {{"values", {{"name", "Rides"}}}}).Body.at("id").get<st_id>();
			Release(Rides, GoodContent(), 0);
		}
		FMomentWorld(const FMomentWorld&) = delete;
		FMomentWorld& operator=(const FMomentWorld&) = delete;
		FMomentWorld(FMomentWorld&&) = delete;
		FMomentWorld& operator=(FMomentWorld&&) = delete;
		~FMomentWorld() = default;
		void DraftWith(const char* Language, int Based) const
		{
			FJsonDoc Common = Shared();
			Common["languages"] = ParseJson(R"([{"code": "en", "name": "English"}])");
			Common["languages"].push_back({{"code", Language}, {"name", "Another"}});
			CHECK_EQ(KeepShared(Writer, Site, Common, Based).Error(), std::string());
		}
		[[nodiscard]] std::string PathOf(st_id Page) const
		{
			return On(Writer, "website.page", "read", {{"ids", {Page}}, {"fields", {"path"}}}).Body.at("records")[0]["path"].get<std::string>();
		}
	};

	void MomentTests()
	{
		Run("website languages: a language published while a page takes an address behind it waits, and is refused", []
		{
			const FMomentWorld World;
			World.DraftWith("nl", 0);
			const std::string Told = StudioTests::AnswerBehind(World.Eva, World.Sal, [&](const FEnv& Mine)
			{ Base::Write(Mine["website.page"].Browse({World.Rides}), Mine.Vals({{"path", "nl/rides"}})); }, [&](const FEnv& Theirs)
			{ return std::to_string(PublishShared(Theirs, World.Site, 0)); });
			CHECK_EQ(Told, std::string("The page \"Rides\" stands where the pages in \"nl\" would. Give it another address first."));
			CHECK_EQ(Visit("/site/nl/rides").Status, 200);
		});

		Run("website languages: a page that takes an address while a language is published waits, and gets none behind it", []
		{
			const FMomentWorld World;
			int Based = 0;
			const auto Behind = [&](const char* Language, const std::function<void(const FEnv&)>& Work)
			{
				World.DraftWith(Language, Based);
				return StudioTests::AnswerBehind(World.Sal, World.Eva, [&](const FEnv& Mine)
				{
					++Based;
					CHECK_EQ(PublishShared(Mine, World.Site, Based - 1), Based);
				}, [&](const FEnv& Theirs)
				{
					Work(Theirs);
					return std::string();
				});
			};
			CHECK_EQ(Behind("nl", [](const FEnv& Env)
			{ Base::Create(Env["website.page"], Env.Vals({{"name", "Offers"}, {"path", "nl"}})); }),
			         std::string("Addresses that begin with \"nl\" are those of the pages in that language."));
			CHECK_EQ(Behind("de", [&](const FEnv& Env)
			{ Base::Write(Env["website.page"].Browse({World.Rides}), Env.Vals({{"path", "de/rides"}})); }),
			         std::string("Addresses that begin with \"de\" are those of the pages in that language."));
			// An address made from a name goes by the language too.
			st_id Offers = 0;
			CHECK_EQ(Behind("es", [&](const FEnv& Env)
			{ Offers = Base::Create(Env["website.page"], Env.Vals({{"name", "Es"}})).Id(); }),
			         std::string());
			CHECK_EQ(World.PathOf(Offers), std::string("es-2"));
			CHECK_EQ(On(World.Writer, "website.page", "write", {{"ids", {World.Home}}, {"values", {{"name", "It"}}}}).Status, 200);
			CHECK_EQ(Behind("it", [&](const FEnv& Env)
			{ Env["website.page"].Browse({World.Rides}).Call(TMethod<bool()>{"make_front_page"}); }),
			         std::string());
			CHECK_EQ(World.PathOf(World.Home), std::string("it-2"));
			CHECK_EQ(World.PathOf(World.Rides), std::string());
		});
	}

	void AppsWebsiteLanguageTestsEach()
	{
		TranslationTests();
		EditorsWordsTests();
		FirstVisitTests();
		AddressTests();
		KeepingTests();
		MomentTests();
	}
} // namespace

extern const FArea AppsWebsiteLanguageTests;
constinit const FArea AppsWebsiteLanguageTests("website languages", {}, AppsWebsiteLanguageTestsEach);
