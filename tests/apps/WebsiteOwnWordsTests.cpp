// The website's own small words (apps/website/OwnWords.h): said in the language of the page, on pages, in what a form answers
// and where there is no page, and in others where the website gives them.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "worlds/LoginWorld.h"

#include <string>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	// A page with a question of three kinds, on a website written in German with three more languages. Nobody translated the
	// words of Icelandic, and "pt_AO" is a Portuguese the table has no row of its own for.
	struct FWordsWorld : FWebsiteWorld
	{
		explicit FWordsWorld(const FJsonDoc& OwnWords = FJsonDoc::object()) noexcept(false)
		{
			FJsonDoc Common = Shared();
			Common["languages"] = ParseJson(R"([{"code": "de", "name": "Deutsch"}, {"code": "pt_BR", "name": "Português do Brasil"
		}, {"code": "pt_AO", "name": "Português"}, {"code": "is", "name": "Íslenska"}])");
			Common["own_words"] = OwnWords;
			Share(Common, 0);
			Release(Home, PageOf(ParseJson(R"([{"type": "form", "id": "f1", "list": [{"title": "Mail", "kind": "email"}, {"title": "Size", "kind": "one", "choices": "S\nL"}, {"title": "Agreed", "kind": "yes"}]}])")), 0);
		}
		FWordsWorld(const FWordsWorld&) = delete;
		FWordsWorld& operator=(const FWordsWorld&) = delete;
		FWordsWorld(FWordsWorld&&) = delete;
		FWordsWorld& operator=(FWordsWorld&&) = delete;
		~FWordsWorld() = default;
	};
	FRemote SendIn(const char* Path, const FJsonDoc& Answers, const FJsonDoc& More = FJsonDoc::object())
	{
		FJsonDoc Body{{"path", Path}, {"form", "f1"}, {"edition", EditionAt(Path)}, {"answers", Answers}, {"website", ""}};
		Body.update(More);
		return AskAs({}, "POST", "/site/assets/send", Body);
	}

	void DrawnTests()
	{
		Run("website own words: a page says them in its own language, in one near it, or in English", []
		{
			const FWordsWorld World;
			const std::string German = Visit("/site").Body;
			const std::string Brazilian = Visit("/site/pt_BR").Body;
			const std::string Portuguese = Visit("/site/pt_AO").Body;
			const std::string Icelandic = Visit("/site/is").Body;
			CHECK(Has(German, ">Senden</button>") && Has(German, "<span class=\"unseen\">Menü</span>") && Has(German, "<option value=\"\">Bitte wählen</option>") && !Has(German, ">Send<"));
			CHECK(Has(Brazilian, "<option value=\"\">Escolha</option>") && Has(Portuguese, "<option value=\"\">Escolher</option>"));
			CHECK(Has(Icelandic, ">Send</button>") && Has(Icelandic, "<option value=\"\">Choose</option>"));
			CHECK(Has(German, "<a href=\"/site/pt_BR\" lang=\"pt-BR\">")); // as browsers write it
		});

		Run("website own words: where there is no page it is said in the language of the address, in the title too", []
		{
			const FWordsWorld World;
			const std::string German = Visit("/site/nichts").Body;
			const std::string Icelandic = Visit("/site/is/nichts").Body;
			CHECK(Has(German, "<title>Hier ist keine Seite</title>") && Has(German, "Hier ist keine Seite</h1>") && Has(German, "Vielleicht ist sie umgezogen") && Has(German, ">Zur Startseite</a>"));
			CHECK(Has(Icelandic, "<title>There is no page here</title>") && Has(Icelandic, ">To the front page</a>"));
		});

		Run("website own words: every kind of piece takes its own from the language of the page", []
		{
			const FWordsWorld World;
			World.Release(World.Home, PageOf(EveryPiece()), 1);
			const std::string German = Visit("/site").Body;
			for (const char* const Said : {R"(data-back="Zurück" data-on="Weiter")", "Wie viel von jedem Bild zu sehen ist", "in einem neuen Tab. ", "Zeigt die Karte bei Google", "data-units=\"Tage|Stunden|Minuten|Sekunden\"", "data-copied=\"Kopiert\"", "<span class=\"unseen\">Ja</span>"})
			{
				CHECK(Has(German, Said));
			}
			CHECK(!Has(German, "in a new tab"));
		});

		Run("website own words: an editor is told in their language what they arrange, and shown the page in its own", []
		{
			const FWordsWorld World;
			const FJsonDoc Window = PageOf(ParseJson(R"([{"type": "form", "id": "f1", "list": [{"title": "Mail"}]}])"), {{"window", "end"}});
			const std::string Arranged = World.Drawn(Window);
			CHECK(Has(Arranged, "<p class=\"as-window\">Opens over the page near its end</p>") && Has(Arranged, ">Senden</button>"));
			World.Release(World.Home, Window, 1);
			CHECK(Has(Visit("/site").Body, "data-close=\"Schließen\" data-yes=\"Ich bin alt genug\" data-no=\"Verlassen\""));
		});

		Run("website own words: the editor knows each of them in every language there is", []
		{
			const FWebsiteWorld World;
			const FJsonDoc Known = AskAs(World.Writer, "GET", "/api/website/kit").Body.at("own_words");
			CHECK(Known.size() == 13 && Known["en"][0] == "Close" && Known["de"][0] == "Schließen");
			for (const FJsonDoc& Words : Known)
			{
				CHECK_EQ(Words.size(), Known["en"].size());
			}
		});
	}

	void AnsweredTests()
	{
		Run("website own words: a form answers in the language of its page, and keeps a tick in it", []
		{
			const FWordsWorld World;
			CHECK_EQ(SendIn("", {"mia", "", ""}).Error(), std::string("„Mail“ muss eine E-Mail-Adresse sein, wie name@example.com."));
			CHECK_EQ(SendIn("", {"", "", ""}).Error(), std::string("Es ist noch nichts ausgefüllt."));
			CHECK_EQ(SendIn("", {"", "", ""}, {{"edition", "old"}}).Error(), std::string("Das Formular wurde inzwischen geändert. Bitte laden Sie die Seite neu."));
			CHECK_EQ(SendIn("is", {"mia", "", ""}).Error(), std::string("\"Mail\" has to be an e-mail address, like name@example.com."));
			const FRemote Gone = SendIn("", {"", "", ""}, {{"form", "none"}});
			CHECK(Gone.Status == 404 && Gone.Error() == "Dieses Formular gibt es hier nicht mehr. Bitte laden Sie die Seite neu.");
			const FRemote Taken = SendIn("", {"mia@example.com", "", "yes"});
			CHECK_EQ(Taken.Body["thanks"], "Vielen Dank. Ihre Nachricht ist bei uns angekommen.");
			const FJsonDoc Kept = On(World.Writer, "website.message", "search", {{"fields", {"answers"}}}).Body.at("records");
			CHECK(Kept.size() == 1 && Has(Kept[0]["answers"].get<std::string>(), "Agreed\nJa"));
		});
	}

	void GivenTests()
	{
		Run("website own words: what the website gives comes first, as text and nothing else, and an empty one is none", []
		{
			const FWordsWorld World(ParseJson(R"({"de": {"Send": "Ab <b>damit</b>", "Choose": "", "\"{0}\" has to be an e-mail address, like name@example.com.": "{0}? {1}!"}, "is": {"Send": "Senda"}})"));
			CHECK(Has(Visit("/site").Body, ">Ab &lt;b&gt;damit&lt;/b&gt;</button>") && Has(Visit("/site").Body, "<option value=\"\">Bitte wählen</option>"));
			CHECK(Has(Visit("/site/is").Body, ">Senda</button>") && Has(Visit("/site/pt_BR").Body, ">Enviar</button>"));
			CHECK_EQ(SendIn("", {"mia", "", ""}).Error(), std::string("Mail? {1}!")); // nothing stands for the second place
		});

		Run("website own words: a menu entry that reads like one of them is translated for itself, and so is the word", []
		{
			const FWordsWorld World(ParseJson(R"({"pt_BR": {"Menu": "Navegação", "title": "Só isso"}})"));
			FJsonDoc Common = World.Shared();
			Common["menu"] = ParseJson(R"([{"id": "m1", "title": "Menu", "to": "/site"}])");
			Common["texts"] = ParseJson(R"({"pt_BR": {"Menu": "Cardápio"}, "pt_AO": {"Menu": "Ementa"}})");
			World.Share(Common, 1);
			const std::string Brazilian = Visit("/site/pt_BR").Body;
			const std::string Portuguese = Visit("/site/pt_AO").Body;
			CHECK(Has(Brazilian, ">Cardápio</a>") && Has(Brazilian, "<span class=\"unseen\">Navegação</span>"));
			CHECK(Has(Portuguese, ">Ementa</a>") && Has(Portuguese, "<span class=\"unseen\">Menu</span>"));
			// Nor are they among what is translated, whatever stands there.
			const FJsonDoc Asked{{"page", World.Home}, {"content", GoodContent()}, {"language", "pt_BR"}};
			const FJsonDoc Told = AskAs(World.Writer, "POST", "/api/website/draw", Asked).Body.at("words").at("shared");
			CHECK(Has(Told.dump(), "\"Menu\"") && !Has(Told.dump(), "Navegação") && !Has(Told.dump(), "Só isso"));
		});

		Run("website own words: one is short, and has few places to fill in, since a page can say it very often", []
		{
			const FWebsiteWorld World;
			const auto Given = [&](const FJsonDoc& OwnWords)
			{
				FJsonDoc Common = World.Shared();
				Common["own_words"] = OwnWords;
				return KeepShared(World.Writer, World.Site, Common).Error();
			};
			const auto Saying = [&](const std::string& Text)
			{ return Given({{"en", {{"Send", "Off"}}}, {"fr", {{"Yes", Text}}}}); };
			CHECK_EQ(Saying(std::string(450, 'x')), std::string());
			CHECK_EQ(Saying(std::string(451, 'x')), std::string("What the website says for \"Yes\" is too long."));
			CHECK_EQ(Saying("{0} {0} {1}"), std::string());
			CHECK_EQ(Saying("{0} {0} {1} {1}"), std::string("What the website says for \"Yes\" is too long."));
			CHECK(Has(Given(FJsonDoc::array()), "\"own_words\" cannot be read."));
			CHECK(Has(Given({{"en", {{"Yes", 1}}}}), "\"own_words\" cannot be read."));
		});

		Run("website own words: a question that is named like a place to fill in stays as it was written", []
		{
			const FWordsWorld World;
			World.Release(World.Home, PageOf(ParseJson(R"([{"type": "form", "id": "f1", "list": [{"title": "{1}", "kind": "one", "choices": "S\nL", "key": "size"}, {"title": "Colour", "if_key": "size", "if_what": "L"}]}])")), 1);
			CHECK(Has(Visit("/site").Body, "Nur, wenn Ihre Antwort auf „{1}“ „L“ ist."));
		});
	}

	void AppsWebsiteOwnWordsTestsEach()
	{
		DrawnTests();
		AnsweredTests();
		GivenTests();
	}
} // namespace

extern const FArea AppsWebsiteOwnWordsTests;
constinit const FArea AppsWebsiteOwnWordsTests("website own words", {}, AppsWebsiteOwnWordsTestsEach);
