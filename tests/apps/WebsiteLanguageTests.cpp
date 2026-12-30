// The website in several languages: translated words and links, addresses behind a language, and what may be kept of them.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Model.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_config_parameter.h>

#include <cstddef>
#include <functional>
#include <string>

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
		return AskAs({}, "POST", "/site/assets/send", {{"path", Path}, {"form", "f1"}, {"answers", {Size}}, {"website", ""}});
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
			CHECK(Has(Arabic, "<html lang=\"ar\" dir=\"rtl\"><head>") && Has(Arabic, ">Good <strong>morning</strong></h2>")); // not translated yet
			CHECK(Has(French, "<details class=\"more languages\"><summary>Français</summary><ul><li><a href=\"/site\" lang=\"en\">English</a></li><li><a href=\"/site/fr\" lang=\"fr\" aria-current=\"true\">Français</a></li><li><a href=\"/site/ar\" lang=\"ar\">"));
			CHECK_EQ(Visit("/site/en").Status, 404); // the first one stands behind no language
			CHECK_EQ(Visit("/site/nl").Status, 404);
			const Server::FReply Missing = Visit("/site/fr/none");
			CHECK(Missing.Status == 404 && Has(Missing.Body, "Balades") && Has(Missing.Body, "<a href=\"/site/ar\" lang=\"ar\">"));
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
			CHECK(Has(Visit("/site/fr/tours").Body, R"(<link rel="canonical" href="https://example.com/site/fr/tours"><link rel="alternate" hreflang="en" href="https://example.com/site/tours"><link rel="alternate" hreflang="fr" href="https://example.com/site/fr/tours"><link rel="alternate" hreflang="ar" href="https://example.com/site/ar/tours">)"));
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
			const FJsonDoc Asked = DrawIn(Asking, "fr")["words"]["page"];
			CHECK(Has(Asked.dump(), "\"I am\"") && Has(Asked.dump(), "\"I am not\""));
			// A text is told once, one of blanks never, and what it was translated to is none, whatever the text is.
			FJsonDoc Twice = PageOf(ParseJson(R"([{"type": "title", "text": [{"t": "title"}, {"t": " \n"}, {"t": "title"}]}])"));
			Twice["texts"] = ParseJson(R"({"fr": {"title": "Titre"}})");
			const FJsonDoc Told = DrawIn(Twice, "fr")["words"]["page"];
			CHECK_EQ(Told, ParseJson(R"(["Home", "title"])"));
			const std::string Shared = French["words"]["shared"].dump();
			CHECK(Has(Shared, "\"Rides\"") && Has(Shared, "\"Write to us\"") && !Has(Shared, "Français") && !Has(Shared, "Balades") && !Has(Shared, "georgia") && !Has(Shared, "segoe"));
		});
	}

	void AppsWebsiteLanguageTestsEach()
	{
		TranslationTests();
		AddressTests();
		KeepingTests();
	}
} // namespace

extern const FArea AppsWebsiteLanguageTests;
constinit const FArea AppsWebsiteLanguageTests("website languages", {}, AppsWebsiteLanguageTestsEach);
