// Everything that was made in Studio, as one list, and taking all of it back in one go (apps/studio, Shipped.h); and an app made there
// that is taken out of the menu and put back (Apps.h).
#include "StudioMenuWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>

using namespace Strata;
using namespace StudioTests;

namespace
{
	constexpr const char* Changed = "Something was changed since this list was made. Look at it once more.";
	constexpr const char* AppVersions = "studio.app.version";
	constexpr const char* BoardVersions = "studio.dashboard.version";

	FJsonDoc EntriesCalled(const std::string& Label)
	{
		const FJsonDoc Entry{{"name", "studio_mine"}, {"label", Label}, {"opens", {{"kind", "screen"}, {"action", "sale.action_orders"}}}};
		return FJsonDoc::array({Entry});
	}
	FJsonDoc OwnApp(const std::string& Name)
	{
		const FJsonDoc About{{"name", Name}, {"picture", "app-bike"}, {"roles", FJsonDoc::array()}}, Inside = EntriesCalled("Orders");
		return {{"about", About}, {"entries", Inside}};
	}
	FJsonDoc Board(const std::string& Name)
	{
		const FJsonDoc Tile{{"id", "hello"}, {"type", "words"}, {"col", 1}, {"span", 6}, {"row", 1}, {"rows", 2}, {"title", "Hello"}, {"text", "Good morning"}};
		const FJsonDoc Tiles = FJsonDoc::array({Tile});
		return {{"name", Name}, {"place", ""}, {"roles", FJsonDoc::array()}, {"items", Tiles}};
	}
	// The number a method gives, which must go well.
	int64_t NumberIn(const FRemote& Got)
	{
		CHECK_EQ(Got.Error(), std::string());
		return Got.Status == 200 ? Got.Body["result"].get<int64_t>() : 0;
	}

	// A company that made one thing of every kind and published it: the contact form, a document of orders ("Note"), an entry in the menu
	// of Sales ("Mine"), an app ("Rentals") and a dashboard ("Figures").
	struct FMadeWorld : FStudioWorld
	{
		st_id Note = 0;
		int64_t Sales = 0, Rentals = 0, Figures = 0;

		FMadeWorld()
			: Note(NumberIn(Ask(Admin, "make_printed_document", FJsonDoc::array({"sale.order", "Note", ""})))),
			  Sales(NumberIn(CallOf(Admin, "studio.app", "begin_app", {Called("sale.menu_sale_root")}))),
			  Rentals(NumberIn(CallOf(Admin, "studio.app", "make_app", {OwnApp("Rentals").dump()}))),
			  Figures(NumberIn(CallOf(Admin, "studio.dashboard", "make_dashboard", {Board("Figures").dump()})))
		{
			const FJsonDoc Mine = EntriesCalled("Mine");
			CHECK_EQ(Publish(Admin, PhoneFirst(), 0), 1);
			CHECK_EQ(Publish(Admin, FJsonDoc::array(), 0, "", Note), 1);
			CHECK_EQ(PublishContent(Admin, AppVersions, Sales, {{"entries", Mine}}), std::string());
			CHECK_EQ(PublishContent(Admin, AppVersions, Rentals, OwnApp("Rentals")), std::string());
			CHECK_EQ(PublishContent(Admin, BoardVersions, Figures, Board("Figures")), std::string());
		}
		FMadeWorld(const FMadeWorld&) = delete;
		FMadeWorld& operator=(const FMadeWorld&) = delete;
		FMadeWorld(FMadeWorld&&) = delete;
		FMadeWorld& operator=(FMadeWorld&&) = delete;
		~FMadeWorld() = default;
		static FJsonDoc ListFor(const Server::FHeaders& Who)
		{
			return SaidIn(CallOf(Who, "studio.made", "made_here"));
		}
		static FRemote TakeBack(const Server::FHeaders& Who, const std::string& Mark)
		{
			return CallOf(Who, "studio.made", "take_all_back", {Mark});
		}
		// What people see of all that: where the phone stands, the documents of an order, and the two menus with what else is on the home
		// screen for it.
		[[nodiscard]] std::string Seen() const
		{
			std::string Out = FReadScreen(ScreenOf(Seller)).PlaceOf("email");
			const FRemote Views = On(Seller, "sale.order", "get_views");
			for (const FJsonDoc& One : Views.Body["documents"])
			{
				Out += One["name"] == "Note" ? ", Note" : "";
			}
			Out += Has(MenuFor(Seller), "Mine") ? ", Mine" : "";
			Out += MenuFor(Seller, "Rentals") == "-" ? "" : ", Rentals";
			return Out + (MenuFor(Seller, "Figures") == "-" ? "" : ", Figures");
		}
	};

	// "documents Note 1 taken_down; ..." of such a list.
	std::string InWords(const FJsonDoc& Told)
	{
		std::string Out;
		for (const FJsonDoc& Kind : Told.at("kinds"))
		{
			for (const FJsonDoc& One : Kind.at("things"))
			{
				const std::string State = One.at("state").get<std::string>();
				Out += (Out.empty() ? "" : "; ") + Kind.at("kind").get<std::string>() + " " + One.at("name").get<std::string>() + " " + One.at("versions").dump() + (State.empty() ? "" : " " + State);
			}
		}
		return Out;
	}

	void TakingBackTests()
	{
		Run("studio made: one list names everything that is published, all of it is taken back in one go, and each can come back", []
		{
			const FMadeWorld World;
			CHECK_EQ(World.Seen(), std::string("contact/phone, Note, Mine, Rentals, Figures"));
			CHECK_EQ(World.Keep(World.Ada, FJsonDoc::array().dump(), 0, World.OrderForm).Error(), std::string());
			const FJsonDoc Told = World.ListFor(World.Admin);
			CHECK_EQ(InWords(Told), std::string("screens Contact (form) 1; documents Note 1; menus Sales 1; apps Rentals 1; dashboards Figures 1"));
			CHECK_EQ(Told.at("others"), 1); // the draft of Ada's
			CHECK_EQ(Told.at("before"), FJsonDoc::array());

			const FJsonDoc Taken = SaidIn(World.TakeBack(World.Admin, Told.at("mark").get<std::string>()));
			CHECK_EQ(Taken.at("count"), 5);
			CHECK_EQ(World.Seen(), std::string("contact/-")); // the first there, as it is shipped
			const FJsonDoc After = World.ListFor(World.Admin);
			CHECK_EQ(InWords(After), std::string("documents Note 2 taken_down; apps Rentals 1 taken_down; dashboards Figures 1 taken_down"));
			CHECK_EQ(After.at("others"), 1); // nobody's draft is touched
			const FJsonDoc Newest = World.WorkOf(World.Admin).at("history").at(0);
			CHECK_EQ(Newest.at("note").get<std::string>() + " " + Newest.at("author").get<std::string>(), "Everything taken back " + World.AdminName);
			CHECK_EQ(SaidIn(World.TakeBack(World.Admin, After.at("mark").get<std::string>())).at("count"), 0);

			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 2), 3);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array(), 2, "", World.Note), 3);
			CHECK_EQ(CallOf(World.Admin, "studio.app", "put_app_back", {World.Rentals}).Error(), std::string());
			CHECK_EQ(World.Seen(), std::string("contact/phone, Note, Rentals"));
		});

		Run("studio made: what was changed since the list was made stops it, as what builds on something made here does, and nothing is done", []
		{
			const FMadeWorld World;
			const std::string Before = World.Seen();
			const std::string Old = World.ListFor(World.Admin).at("mark").get<std::string>();
			CHECK_EQ(World.Publish(World.Admin, PhoneFirst(), 1), 2);
			CHECK_EQ(World.TakeBack(World.Admin, Old).Error(), std::string(Changed));
			AsSystem([&](FEnv& Env)
			{
				FStudioWorld::MakeView(Env, World.Note, "<data/>", "document", 99, "primary", "sale.order");
				Env.Commit();
			});
			const FJsonDoc Told = World.ListFor(World.Admin);
			CHECK_EQ(Told.at("before").size(), 1U);
			CHECK_EQ(Told.at("before").at(0).at("why").get<std::string>() + " " + Told.at("before").at(0).at("stops").dump(), std::string("built_on true"));
			CHECK(Has(World.TakeBack(World.Admin, Told.at("mark").get<std::string>()).Error(), "Other views inherit"));
			CHECK_EQ(World.Seen(), Before);
		});

		Run("studio made: whoever does not look after the settings is told of nothing and takes nothing back", []
		{
			const FMadeWorld World;
			const std::string Mark = World.ListFor(World.Admin).at("mark").get<std::string>();
			CHECK_EQ(CallOf(World.Seller, "studio.made", "made_here").Status, 404);
			CHECK_EQ(World.TakeBack(World.Seller, Mark).Status, 404);
			CHECK_EQ(World.Seen(), std::string("contact/phone, Note, Mine, Rentals, Figures"));
		});
	}

	// How own_apps says the only app stands.
	std::string StateOfOnly(const Server::FHeaders& Who)
	{
		return SaidIn(CallOf(Who, "studio.app", "own_apps")).at(0).at("state").get<std::string>();
	}

	void AppDownTests()
	{
		Run("studio apps: an own app is taken out of the menu and stays out while it is published, until it is put back", []
		{
			const FMadeWorld World;
			CHECK_EQ(StateOfOnly(World.Admin), std::string("shown"));
			CHECK_EQ(CallOf(World.Admin, "studio.app", "take_app_down", {World.Rentals}).Error(), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Rentals") + " " + StateOfOnly(World.Admin), std::string("- taken_down"));
			CHECK_EQ(PublishContent(World.Admin, AppVersions, World.Rentals, OwnApp("Lending")), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Lending") + " " + StateOfOnly(World.Admin), std::string("- taken_down"));
			CHECK_EQ(CallOf(World.Admin, "studio.app", "put_app_back", {World.Rentals}).Error(), std::string());
			CHECK_EQ(MenuFor(World.Seller, "Lending") + " " + StateOfOnly(World.Admin), std::string("Orders shown"));
			for (const char* Method : {"take_app_down", "put_app_back"})
			{
				CHECK(!CallOf(World.Admin, "studio.app", Method, {World.Sales}).Error().empty()); // it was not made here
				CHECK_EQ(CallOf(World.Seller, "studio.app", Method, {World.Rentals}).Status, 404);
			}
			CHECK(Has(MenuFor(World.Seller), "Mine"));
		});
	}

	void AppsStudioMadeTestsEach()
	{
		TakingBackTests();
		AppDownTests();
	}
} // namespace

extern const FArea AppsStudioMadeTests;
constinit const FArea AppsStudioMadeTests("studio made", {}, AppsStudioMadeTestsEach);
