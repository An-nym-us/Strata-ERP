// What an editor pastes into a page (apps/website/Pasted.h) is looked at before it is part of it: as the whole page it would make, by
// the rules a page is kept by, and by itself for pictures and pieces of apps that are not here.
#include "WebsiteWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <string>
#include <string_view>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	constexpr const char* Route = "/api/website/pasted";
	const char* const GonePicture = "file:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
	const char* const PictureWords = "This shows a picture that is not among those of this website. Take it out where you copied this, and copy it again.";
	const char* const Unreadable = "This arrangement cannot be read.";
	const char* const NotThere = "What was pasted is not on the page.";
	const char* const NoRoom = "There is no room for more on this page.";
	constexpr size_t Longest = 1000000; // bytes of a page

	// What is sent when the section `Pasted` was pasted into this page, or the piece `Piece` into that section.
	FJsonDoc Sent(const FJsonDoc& Content, const char* Pasted = "s1", const char* Piece = nullptr)
	{
		FJsonDoc Out{{"content", Content}, {"shared", false}, {"pasted", Pasted}};
		if (Piece != nullptr)
		{
			Out["piece"] = Piece;
		}
		return Out;
	}
	// Why this is not taken, "" where it is.
	std::string Refusal(const FWebsiteWorld& World, const FJsonDoc& Body)
	{
		const FRemote Answer = AskAs(World.Writer, "POST", Route, Body);
		CHECK(Answer.Status == 422 || (Answer.Status == 200 && Answer.Body == FJsonDoc::object()));
		return Answer.Error();
	}
	FJsonDoc Section(const char* Id, const FJsonDoc& Pieces)
	{
		return PageOf(Pieces, {{"id", Id}}).at("sections").at(0);
	}
	FJsonDoc Words(const std::string& Text)
	{
		return {{"type", "words"}, {"text", FJsonDoc::array({{{"t", Text}}})}};
	}
	FJsonDoc PageWith(const FJsonDoc& Sections)
	{
		FJsonDoc Out = FJsonDoc::object();
		Out["sections"] = Sections;
		return Out;
	}

	void WhoTests()
	{
		Run("website pasted: only an editor may ask, and nobody else is told whether what they sent can be read", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(AskAs({}, "POST", Route, Sent(GoodContent())).Status, 401);
			CHECK_EQ(AskAs(World.Reader, "POST", Route, Sent(GoodContent())).Status, 403);
			CHECK_EQ(Server::Handle("POST", Route, "no JSON", World.Reader).Status, 403);
			CHECK_EQ(Server::Handle("POST", Route, "no JSON", World.Writer).Status, 422);
			CHECK_EQ(Server::Handle("POST", Route, "", World.Writer).Status, 422);
			CHECK_EQ(AskAs(World.Writer, "POST", Route, Sent(GoodContent())).Status, 200);
			CHECK_EQ(AskAs(World.Writer, "GET", Route).Status, 405);
		});

		Run("website pasted: looking at it keeps nothing", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(Refusal(World, Sent(GoodContent())), std::string());
			CHECK(WorkOn(World.Writer, World.Home).at("draft").is_null());
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["website.page.version"], FDomain()), 0); });
		});
	}

	void ShapeTests()
	{
		Run("website pasted: what is sent says a page, whether it is the footer's, and what was pasted, and no more", []
		{
			const FWebsiteWorld World;
			for (const FJsonDoc& Odd : ParseJson(R"([{"content": []}, {"content": null}, {"shared": 0}, {"shared": null}, {"pasted": 1}, {"pasted": null}, {"piece": 1}, {"piece": null}, {"page": 1}, {"": "x"}])"))
			{
				FJsonDoc Body = Sent(GoodContent());
				Body.update(Odd);
				CHECK_EQ(Refusal(World, Body), std::string(Unreadable));
			}
			for (const char* const Key : {"content", "shared", "pasted"})
			{
				FJsonDoc Body = Sent(GoodContent());
				Body.erase(Key);
				CHECK_EQ(Refusal(World, Body), std::string(Unreadable));
			}
			CHECK_EQ(Refusal(World, FJsonDoc::array()), std::string(Unreadable));
		});

		Run("website pasted: what was pasted is on the page, as a section or as a piece of it", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(Refusal(World, Sent(GoodContent(), "s1", "i5")), std::string());
			for (const FJsonDoc& Body : {Sent(GoodContent(), "s2"), Sent(GoodContent(), ""), Sent(GoodContent(), "i1"), Sent(GoodContent(), "s1", "i6"), Sent(GoodContent(), "s1", ""), Sent(GoodContent(), "s1", "s1"), Sent(PageWith(FJsonDoc::array()))})
			{
				CHECK_EQ(Refusal(World, Body), std::string(NotThere));
			}
		});

		Run("website pasted: the footer is looked at as what all pages share, and a page is none", []
		{
			const FWebsiteWorld World;
			FJsonDoc Shared = World.Shared();
			Shared["footer"] = FJsonDoc::array({Section("foot", FJsonDoc::array({Words("Mill Lane")}))});
			FJsonDoc Body = Sent(Shared, "foot");
			Body["shared"] = true;
			CHECK_EQ(Refusal(World, Body), std::string());
			Body["piece"] = "p1";
			CHECK_EQ(Refusal(World, Body), std::string());
			Body["pasted"] = "s1";
			CHECK_EQ(Refusal(World, Body), std::string(NotThere));
			Body["pasted"] = "foot";
			Body["shared"] = false;
			CHECK(!Refusal(World, Body).empty());
			Body = Sent(GoodContent());
			Body["shared"] = true;
			CHECK(!Refusal(World, Body).empty());
			Shared["footer"][0]["items"][0]["art"] = GonePicture; // words have none
			Body = Sent(Shared, "foot");
			Body["shared"] = true;
			CHECK(!Refusal(World, Body).empty());
		});
	}

	void HostileTests()
	{
		Run("website pasted: what a page may not hold is refused as when it is kept, with the same words", []
		{
			const FWebsiteWorld World;
			FJsonDoc Twice = GoodContent();
			Twice["sections"].push_back(Twice["sections"][0]);
			FJsonDoc SameIds = GoodContent();
			SameIds["sections"][0]["items"][1]["id"] = "i1";
			for (const FJsonDoc& Content : {Changed("/sections/0/items/2/to", "javascript:alert(1)"), Changed("/sections/0/items/2/to", "data:text/html,x"), Changed("/sections/0/items/1/text/0/to", "//evil.example"), Changed("/sections/0/items/2/onclick", "x"), Changed("/sections/0/script", "x"), Changed("/script", "x"), Changed("/sections/0/items/3/art", "https://evil.example/x.png"), Changed("/sections/0/background", "art:\"onload=x"), Changed("/sections/0/items/0/type", "script"), Changed("/sections/0/items/0/text", "<b>"), Twice, SameIds})
			{
				const std::string Said = Refusal(World, Sent(Content));
				CHECK(!Said.empty());
				CHECK_EQ(Said, Keep(World.Writer, World.Home, Content).Error());
			}
		});

		Run("website pasted: a picture of another website is refused with words that say what to do", []
		{
			const FWebsiteWorld World;
			CHECK_EQ(Refusal(World, Sent(Changed("/sections/0/background", std::string("art:") + GonePicture))), std::string(PictureWords));
			for (const char* const Place : {"/sections/0/items/3/art", "/sections/0/items/4/art"})
			{
				CHECK_EQ(Refusal(World, Sent(Changed(Place, GonePicture))), std::string(PictureWords));
			}
			CHECK_EQ(Refusal(World, Sent(Changed("/sections/0/items/3/art", GonePicture), "s1", "i4")), std::string(PictureWords));
		});

		Run("website pasted: a piece of an app that is not here is refused, and one that an app here does not know", []
		{
			const FWebsiteWorld World({"tshop"}); // WebsitePartTests.cpp
			const auto Saying = [&](const char* Type)
			{ return Refusal(World, Sent(PageOf(FJsonDoc::array({{{"type", Type}}})))); };
			CHECK_EQ(Saying("gone.list"), std::string("This needs something of the app \"gone\" that is not here."));
			CHECK_EQ(Saying("tshop.nothing"), std::string("This needs something of the app \"tshop\" that is not here."));
			CHECK_EQ(Saying("tshop.list"), std::string());
			CHECK_EQ(Refusal(World, Sent(PageOf(FJsonDoc::array({{{"type", "tshop.list"}}, {{"type", "gone.list"}}})), "s1", "p2")), std::string("This needs something of the app \"gone\" that is not here."));
		});

		Run("website pasted: a page that lacks a picture and an app takes something good all the same", []
		{
			const FWebsiteWorld World;
			FJsonDoc Page = PageWith(FJsonDoc::array({Section("old", FJsonDoc::array({{{"type", "picture"}, {"art", GonePicture}}, {{"type", "gone.list"}}, Words("Good")})), Section("new", FJsonDoc::array({Words("Better")}))}));
			Page["sections"][1]["items"][0]["id"] = "n1";
			Page["sections"][0]["background"] = std::string("art:") + GonePicture;
			CHECK_EQ(Refusal(World, Sent(Page, "new")), std::string());
			CHECK_EQ(Refusal(World, Sent(Page, "new", "n1")), std::string());
			CHECK_EQ(Refusal(World, Sent(Page, "old", "p3")), std::string());
			CHECK_EQ(Refusal(World, Sent(Page, "old", "p1")), std::string(PictureWords));
			CHECK_EQ(Refusal(World, Sent(Page, "old", "p2")), std::string("This needs something of the app \"gone\" that is not here."));
			CHECK(!Refusal(World, Sent(Page, "old")).empty());
		});
	}

	// A page as full as it may be in one way, and one with one thing too many.
	struct FFull
	{
		FJsonDoc Just, Over;
	};
	// So many of this piece, side by side, as a page has only so many rows; then `Last`.
	FFull FullOfPieces(const FJsonDoc& Piece, int Most, const FJsonDoc& Last)
	{
		FJsonDoc Pieces = FJsonDoc::array();
		const auto Add = [&Pieces](FJsonDoc One)
		{
			const int Nth = static_cast<int>(Pieces.size());
			One.update({{"col", (Nth % 12) + 1}, {"span", 1}, {"row", (Nth / 12) + 1}});
			Pieces.push_back(One);
		};
		for (int Nth = 0; Nth < Most; ++Nth)
		{
			Add(Piece);
		}
		FFull Out{.Just = PageOf(Pieces), .Over = {}};
		Add(Last);
		Out.Over = PageOf(Pieces);
		return Out;
	}
	FFull FullOfSections()
	{
		FFull Out{.Just = PageWith(FJsonDoc::array()), .Over = {}};
		for (int Nth = 1; Nth <= 60; ++Nth)
		{
			const std::string Id = "s" + std::to_string(Nth);
			Out.Just["sections"].push_back(Section(Id.c_str(), FJsonDoc::array()));
		}
		Out.Over = Out.Just;
		Out.Over["sections"].push_back(Section("more", FJsonDoc::array()));
		return Out;
	}

	void SumTests()
	{
		Run("website pasted: of what a page holds only so many of, one too many is refused, exactly as when it is kept", []
		{
			const FWebsiteWorld World({"tshop"});
			FJsonDoc Lines = FJsonDoc::array();
			for (int Nth = 0; Nth < 40; ++Nth)
			{
				Lines.push_back({{"title", "Light"}});
			}
			const FJsonDoc Line{{"type", "line"}};
			const FJsonDoc Contents{{"type", "contents"}};
			const FJsonDoc OfApp{{"type", "tshop.list"}};
			for (const FFull& Full : {FullOfSections(), FullOfPieces(Line, 200, Line), FullOfPieces(Contents, 3, Contents), FullOfPieces(OfApp, 12, OfApp), FullOfPieces({{"type", "ticks"}, {"list", Lines}}, 125, {{"type", "ticks"}, {"list", {{{"title", "One"}}}}})})
			{
				CHECK_EQ(Refusal(World, Sent(Full.Just)), std::string());
				CHECK_EQ(Keep(World.Second, World.Home, Full.Just).Error(), std::string());
				const std::string Said = Refusal(World, Sent(Full.Over));
				CHECK(!Said.empty());
				CHECK_EQ(Said, Keep(World.Second, World.Home, Full.Over).Error());
			}
		});

		Run("website pasted: a page may get as long as one that is kept, and no longer", []
		{
			const FWebsiteWorld World;
			const size_t Empty = PageOf(FJsonDoc::array({Words("")})).dump().size();
			const FJsonDoc Just = PageOf(FJsonDoc::array({Words(std::string(Longest - Empty, 'a'))}));
			CHECK_EQ(Just.dump().size(), Longest);
			CHECK_EQ(Refusal(World, Sent(Just)), std::string());
			CHECK_EQ(Keep(World.Writer, World.Home, Just).Error(), std::string());
			const FJsonDoc Over = PageOf(FJsonDoc::array({Words(std::string(Longest - Empty + 1, 'a'))}));
			CHECK_EQ(Refusal(World, Sent(Over)), std::string(NoRoom));
			CHECK_EQ(Keep(World.Writer, World.Home, Over).Status, 422);
			// All that is sent has a limit of its own, which holds before any of it is read.
			const auto Named = [&](size_t Bytes)
			{
				FJsonDoc Body = Sent(Just, "");
				Body["pasted"] = std::string(Bytes - Body.dump().size(), 'a');
				CHECK_EQ(Body.dump().size(), Bytes);
				return Refusal(World, Body);
			};
			CHECK_EQ(Named(Longest + 1000), std::string(NotThere));
			CHECK(!Has(Named(Longest + 1001), NotThere));
		});
	}

	void AppsWebsitePastedTestsEach()
	{
		WhoTests();
		ShapeTests();
		HostileTests();
		SumTests();
	}
} // namespace

extern const FArea AppsWebsitePastedTests;
constinit const FArea AppsWebsitePastedTests("website pasted", {}, AppsWebsitePastedTestsEach);
