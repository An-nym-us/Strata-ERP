// Studio's own entries in the menu "Actions" (apps/studio, OwnActions.h): that one is offered, sets its fields with the rights of whoever
// presses, is kept to its roles also when one of them goes, and can be nothing but fixed values on records it may be made for.
#include "StudioMenuWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	constexpr const char* ActionVersions = "studio.action.version";
	constexpr const char* NoChange = "This is no change Studio can make.";

	// The number of a model, as the versions of its actions are kept by.
	int64_t ModelCalled(const char* Name)
	{
		int64_t Out = 0;
		AsSystem([&](FEnv& Env)
		{ Out = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Name}}).Id(); });
		return Out;
	}
	FJsonDoc Sets(const char* Field, const char* Value)
	{
		const FJsonDoc Fixed{{"is", Value}};
		return {{"field", Field}, {"value", Fixed}};
	}
	// One that writes a word in the notes of an order, and with `bMore` its reference as well.
	FJsonDoc Action(const std::string& Label, bool bMore = false)
	{
		FJsonDoc Set = FJsonDoc::array({Sets("note", "Call first")});
		if (bMore)
		{
			Set.push_back(Sets("client_order_ref", "R-7"));
		}
		return {{"name", bMore ? "studio_a2" : "studio_a1"}, {"label", Label}, {"set", Set}};
	}
	FJsonDoc KeptTo(const FJsonDoc& Said, const FStrings& Roles)
	{
		FJsonDoc Out = Said;
		const FJsonDoc Names = Roles;
		Out.emplace("roles", Names);
		return Out;
	}
	std::string Arranged(const Server::FHeaders& Who, const FJsonDoc& Actions, const char* Model = "sale.order")
	{
		return PublishContent(Who, ActionVersions, ModelCalled(Model), Actions);
	}
	// The number an entry of this name has in the menu Actions of orders for this person; 0 where they have none.
	int64_t Offered(const Server::FHeaders& Who, const std::string& Label)
	{
		const FRemote Views = On(Who, "sale.order", "get_views");
		for (const FJsonDoc& One : Views.Body["actions"])
		{
			if (One["name"] == Label)
			{
				return One["id"].get<int64_t>();
			}
		}
		return 0;
	}
	// What an order has in the two fields after somebody presses an entry on it.
	std::string Pressed(const Server::FHeaders& Who, int64_t Number, st_id Order)
	{
		const std::string Why = On(Who, "sale.order", "run_action", FJsonDoc{{"action", Number}, {"ids", IdList({Order})}}).Error();
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Now = Env["sale.order"].Browse({Order});
			Out = std::string(Now.Get("note").AsStr()) + "/" + std::string(Now.Get("client_order_ref").AsStr());
		});
		return Why.empty() ? Out : "refused, " + Out;
	}

	void OwnActionTests()
	{
		Run("studio actions: an entry sets one field or several on the records somebody presses it for, as far as they may change them", []
		{
			const FStudioWorld World;
			CHECK_EQ(Arranged(World.Admin, FJsonDoc::array({Action("Call them"), Action("Call and mark", true)})), std::string());
			CHECK_EQ(Pressed(World.Seller, Offered(World.Seller, "Call them"), World.Own), std::string("Call first/"));
			CHECK_EQ(Pressed(World.Seller, Offered(World.Seller, "Call and mark"), World.Other), std::string("refused, /")); // the order of somebody else
			CHECK_EQ(Pressed(World.Seller, Offered(World.Seller, "Call and mark"), World.Own), std::string("Call first/R-7"));
			CHECK_EQ(CountOf("studio.action"), 4); // the second has two below it
			CHECK_EQ(Arranged(World.Admin, FJsonDoc::array({Action("Ring them")})), std::string());
			CHECK(Offered(World.Seller, "Ring them") != 0 && Offered(World.Seller, "Call them") == 0 && Offered(World.Seller, "Call and mark") == 0);
			CHECK_EQ(CountOf("studio.action"), 1);
		});

		Run("studio actions: one that is kept to roles that are gone is there for nobody, and one that has another is there for that", []
		{
			const FStudioWorld World;
			const int64_t Before = CountOf("ir.actions.server");
			const st_id Role = MakeNight();
			const FJsonDoc Alone = KeptTo(Action("By night", true), NightRole());
			const FJsonDoc Both = KeptTo(Action("By sellers"), {"own.night", "sale.group_sale_salesman"});
			CHECK_EQ(Arranged(World.Admin, FJsonDoc::array({Alone, Both})), std::string());
			CHECK(Offered(World.Seller, "By night") == 0 && Offered(World.Seller, "By sellers") != 0);
			FStudioWorld::TakeAway("res.groups", Role);
			CHECK(Offered(World.Seller, "By night") == 0 && Offered(World.Admin, "By night") == 0 && Offered(World.Seller, "By sellers") != 0);
			CHECK_EQ(CountOf("ir.actions.server"), Before + 1);
			CHECK_EQ(SaidIn(CallOf(World.Admin, ActionVersions, "work_on", {ModelCalled("sale.order")})).at("content").size(), 2U); // what was arranged is kept
		});

		Run("studio actions: nothing but fixed values is taken, and only for records that give nobody a right", []
		{
			const FStudioWorld World;
			for (const char* const Model : {"res.users", "res.groups", "res.company", "ir.actions.server", "studio.action"})
			{
				CHECK_EQ(std::string(Model) + " " + Arranged(World.Admin, FJsonDoc::array(), Model), std::string(Model) + " Actions cannot be made for these records.");
			}
			CHECK_EQ(CallOf(World.Seller, ActionVersions, "work_on", {ModelCalled("sale.order")}).Status, 404);
			const std::string Good = Action("Call them").dump();
			for (const auto& [Was, Becomes] : std::vector<std::pair<std::string, std::string>>{{R"("is")", R"("from")"}, {R"("label")", R"("code":"x","label")"}, {"studio_a1", "mine"}, {R"("Call first")", "[1]"}, {R"("label")", R"("on":["kanban"],"label")"}})
			{
				std::string Changed = Good;
				Changed.replace(Changed.find(Was), Was.size(), Becomes);
				CHECK_EQ(Changed + " " + Arranged(World.Admin, FJsonDoc::array({FJsonDoc::parse(Changed)})), Changed + " " + NoChange);
			}
			CHECK(!Arranged(World.Admin, FJsonDoc::array({Action(" ")})).empty());
			CHECK_EQ(CountOf("studio.action"), 0);
		});

		Run("studio actions: everything made here names them by their records and takes them back, and they go with Studio", []
		{
			const FStudioWorld World;
			const int64_t Before = CountOf("ir.actions.server");
			CHECK_EQ(Arranged(World.Admin, FJsonDoc::array({Action("Call and mark", true)})), std::string());
			const FJsonDoc Told = SaidIn(CallOf(World.Admin, "studio.made", "made_here"));
			CHECK_EQ(Told.at("kinds").size(), 1U);
			CHECK_EQ(Told.at("kinds").at(0).at("kind"), "actions");
			CHECK_EQ(Told.at("kinds").at(0).at("things").size(), 1U);
			CHECK_EQ(SaidIn(CallOf(World.Admin, "studio.made", "take_all_back", {Told.at("mark")})).at("count"), 1);
			CHECK(Offered(World.Seller, "Call and mark") == 0 && CountOf("ir.actions.server") == Before);
			CHECK_EQ(Arranged(World.Admin, FJsonDoc::array({Action("Call and mark", true)})), std::string());
			Leave("studio");
			CHECK_EQ(CountOf("ir.actions.server"), Before);
		});
	}
} // namespace

extern const FArea AppsStudioActionTests;
constinit const FArea AppsStudioActionTests("studio actions", {}, OwnActionTests);
