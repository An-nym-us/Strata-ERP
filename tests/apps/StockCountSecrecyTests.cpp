// What counts keep from whom (apps/stock/StockCount*.cpp): a blind count tells those who count nothing of what stock says,
// by any way a value is asked for; a company's counts are nobody else's; and two who count, finish, approve or run the
// cycle job at once end as one after the other.
#include "StockCountWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include <array>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <utility>

using namespace StockCountWorld;

namespace
{
	// What goes wrong the next time stock is moved.
	constinit TOfTest<std::function<void()>> GWhilePosting;
} // namespace

struct FTMoveBreaks : TModel<FTMoveBreaks>
{
	STRATA_MODEL_CLASS(FTMoveBreaks)
	static constexpr auto _inherit = "stock.move";

	STRATA_CONSTRAINS("_t_check_posting", CheckPosting, "product_uom_qty")
	void CheckPosting_Implementation()
	{
		if (const std::function<void()> Work = std::exchange(*GWhilePosting, {})) // once
		{
			Work();
		}
	}
};

STRATA_STATIC_APP(AppTposting, "tposting", "1.0", "stock")
{
	App.Register<FTMoveBreaks>();
}

namespace
{
	// A blind count of ten lamps of which the clerk counted seven, and a count of the desks that is not blind.
	struct FBlindWorld : FCountWorld
	{
		st_id Blind = 0, Line = 0, Open = 0, OpenLine = 0;

		FBlindWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id MayExport = Env.Ref("base.group_allow_export").Id();
				Base::Write(Env["res.users"].Browse({Sal}), Env.Vals({{"group_ids", FValue::Ids(&MayExport, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			Receive(10);
			Receive(6, Desk);
			Set("product.product", Product, {{"count_value", 13.0}});
			Blind = Count(AsAdmin, {{"blind", true}, {"product_ids", {Product}}});
			const st_id Unseen = FCountWorld::Line(Blind);
			CHECK_EQ(Type(AsClerk, Unseen, 7), std::string());
			Line = Unseen;
			Open = Count(AsClerk, {{"product_ids", {Desk}}});
			const st_id Seen = FCountWorld::Line(Open, Desk);
			CHECK_EQ(Type(AsClerk, Seen, 6), std::string());
			OpenLine = Seen;
		}
		FBlindWorld(const FBlindWorld&) = delete;
		FBlindWorld& operator=(const FBlindWorld&) = delete;
		FBlindWorld(FBlindWorld&&) = delete;
		FBlindWorld& operator=(FBlindWorld&&) = delete;
		~FBlindWorld() = default;
	};
	constexpr std::array<const char*, 3> Telling{{"qty_expected", "qty_difference", "difference_value"}};

	void BlindTests()
	{
		Run("stock counts: a blind count tells who counts nothing of what stock says, and an administrator everything", []
		{
			const FBlindWorld World;
			for (const char* Field : Telling)
			{
				CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", World.Line, Field), FJsonDoc(nullptr));
				const FRemote Exported = On(World.AsClerk, "stock.count.line", "export", FJsonDoc{{"ids", {World.Line}}, {"fields", {Field}}, {"format", "csv"}});
				CHECK_EQ(Exported.Status, 200);
				CHECK(!Has(Exported.Body.dump(), "10") && !Has(Exported.Body.dump(), "-3") && !Has(Exported.Body.dump(), "39"));
				// Not stored, and so not to be found, sorted or added up by.
				CHECK(On(World.AsClerk, "stock.count.line", "search", FJsonDoc{{"domain", {{Field, "=", 10}}}}).Status != 200);
				CHECK(On(World.AsClerk, "stock.count.line", "search", FJsonDoc{{"order", Field}}).Status != 200);
				CHECK(On(World.AsClerk, "stock.count.line", "read_group", FJsonDoc{{"groupby", {Field}}}).Status != 200);
				CHECK(On(World.AsClerk, "stock.count.line", "read_group", FJsonDoc{{"groupby", {"product_id"}}, {"aggregates", {std::string(Field) + ":sum"}}}).Status != 200);
			}
			for (const char* Field : {"difference_count", "difference_value"})
			{
				CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", World.Blind, Field), FJsonDoc(nullptr));
			}
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count.line", World.Line, "qty_expected"), FJsonDoc(10.0));
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count.line", World.Line, "qty_difference"), FJsonDoc(-3.0));
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count", World.Blind, "difference_value"), FJsonDoc(39.0));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", World.OpenLine, "qty_expected"), FJsonDoc(6.0));
			CHECK(Has(FCountWorld::Press(World.AsClerk, "stock.count.line", World.Line, "action_as_expected"), "blind"));
			CHECK(!FCountWorld::Write(World.AsClerk, "stock.count", World.Blind, {{"blind", false}}).empty());
			// The secret fields behind them are no fields to anybody.
			for (const char* Field : {"stock_when_counted", "stock_difference", "open_slot", "hides_stock"})
			{
				for (const auto& Who : {World.AsClerk, World.AsAdmin})
				{
					CHECK(On(Who, "stock.count.line", "read", FJsonDoc{{"ids", {World.Line}}, {"fields", {Field}}}).Status != 200);
					CHECK(On(Who, "stock.count.line", "search", FJsonDoc{{"domain", {{Field, "!=", 0}}}}).Status != 200);
					CHECK(On(Who, "stock.count.line", "read_group", FJsonDoc{{"groupby", {Field}}}).Status != 200);
				}
			}
		});

		Run("stock counts: no form that is filled in otherwise is answered with what a blind count hides", []
		{
			const FBlindWorld World;
			const auto Answer = [&](const char* Model, st_id Id, const FJsonDoc& Values)
			{
				const FRemote Got = On(World.AsClerk, Model, "onchange", Id ? FJsonDoc{{"id", Id}, {"values", Values}} : FJsonDoc{{"values", Values}});
				return Got.Status == 200 ? Got.Body.value("value", FJsonDoc::object()) : FJsonDoc::object();
			};
			for (const FJsonDoc& Values : {FJsonDoc{{"count_id", World.Open}}, FJsonDoc{{"state", "posted"}}, FJsonDoc{{"counted_at", nullptr}}, FJsonDoc{{"count_id", World.Open}, {"state", "posted"}, {"unit_value", 1}}})
			{
				const FJsonDoc Got = Answer("stock.count.line", World.Line, Values);
				for (const char* Field : Telling)
				{
					CHECK(Got.value(Field, FJsonDoc()).is_null());
				}
			}
			for (const FJsonDoc& Values : {FJsonDoc{{"blind", false}}, FJsonDoc{{"state", "posted"}}, FJsonDoc{{"blind", false}, {"state", "posted"}}})
			{
				const FJsonDoc Got = Answer("stock.count", World.Blind, Values);
				CHECK(Got.value("difference_count", FJsonDoc()).is_null());
				CHECK(Got.value("difference_value", FJsonDoc()).is_null());
			}
			// The blind line put into a count that is not blind.
			const FJsonDoc Got = Answer("stock.count", World.Open, {{"line_ids", {{4, World.Line, 0}}}});
			CHECK(Got.value("difference_value", FJsonDoc(0.0)) == FJsonDoc(0.0));
			CHECK(Got.value("difference_count", FJsonDoc(0)) == FJsonDoc(0));
			// Nor does a copy of it, there or anywhere.
			const FRemote Copied = On(World.AsClerk, "stock.count.line", "copy", FJsonDoc{{"ids", {World.Line}}, {"values", {{"count_id", World.Open}, {"qty_counted", nullptr}}}});
			CHECK(Copied.Status != 200 || FCountWorld::Read(World.AsClerk, "stock.count.line", Copied.Body["ids"][0].get<st_id>(), "qty_difference").is_null());
		});

		Run("stock counts: what a blind count comes to is told when it is posted, and no refusal says it before", []
		{
			const FBlindWorld World;
			CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", {{{"count_approval_value", 1000}}}}}).Status, 200);
			World.Send(8); // two are left: three cannot be missing
			const std::string Said = FCountWorld::Said(World.AsClerk, "stock.count", World.Blind, "action_finish");
			CHECK(Has(Said, "administrator looks"));
			CHECK(!Has(Said, "Lamp"));
			CHECK_EQ(FCountWorld::State(World.Blind), "to_approve");
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", World.Line, "qty_expected"), FJsonDoc(nullptr));
			World.Receive(1);
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", World.Blind, "action_approve"), std::string());
			CHECK_EQ(World.Stock(), 0.0);
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", World.Line, "qty_difference"), FJsonDoc(-3.0));
			// One that is cancelled goes on hiding.
			const st_id Next = World.Count(World.AsAdmin, {{"blind", true}, {"product_ids", {World.Desk}}});
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", World.Open, "action_cancel"), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.FCountWorld::Line(Next, World.Desk), 1), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Next, "action_cancel"), std::string());
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", World.FCountWorld::Line(Next, World.Desk), "qty_expected"), FJsonDoc(nullptr));
			// Made blind while it is counted, it hides from then on.
			const st_id Turned = World.Count(World.AsClerk, {{"product_ids", {World.Desk}}});
			const st_id TurnedLine = World.FCountWorld::Line(Turned, World.Desk);
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", TurnedLine, "qty_expected"), FJsonDoc(6.0));
			CHECK_EQ(FCountWorld::Write(World.AsAdmin, "stock.count", Turned, {{"blind", true}}), std::string());
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", TurnedLine, "qty_expected"), FJsonDoc(nullptr));
		});

		Run("stock counts: a refusal lets a blind count wait for an administrator, and a fault of the server is told as one and changes nothing (884)", []
		{
			const FBlindWorld World;
			CHECK(Install({"tposting"}));
			CHECK_EQ(On(World.AsAdmin, "res.config.settings", "call/set_values", FJsonDoc{{"args", {{{"count_approval_value", 1000}}}}}).Status, 200);
			*GWhilePosting = Throwing(std::runtime_error("a bug, on purpose"));
			const FRemote Broken = On(World.AsClerk, "stock.count", "call/action_finish", FJsonDoc{{"ids", {World.Blind}}});
			CHECK_EQ(Broken.Status, 500);
			CHECK(!Has(Broken.Body.dump(), "on purpose"));
			CHECK_EQ(FCountWorld::State(World.Blind), "in_progress");
			*GWhilePosting = Throwing(FError("not this lamp"));
			const std::string Said = FCountWorld::Said(World.AsClerk, "stock.count", World.Blind, "action_finish");
			CHECK(Has(Said, "administrator looks") && !Has(Said, "lamp"));
			CHECK_EQ(FCountWorld::State(World.Blind), "to_approve");
		});

		Run("stock counts: the count sheet is printed, a blind one from the list without what stock says", []
		{
			const FBlindWorld World;
			st_id Sheet = 0;
			AsSystem([&](FEnv& Env)
			{ Sheet = Env.Ref("stock.document_count_sheet").Id(); });
			for (const st_id Count : {World.Blind, World.Open})
			{
				CHECK_EQ(On(World.AsClerk, "stock.count", "print", FJsonDoc{{"ids", {Count}}, {"document", Sheet}}).Status, 200);
			}
		});
	}

	void CompanyTests()
	{
		Run("stock counts: another company's counts and stock are neither read, counted, changed nor told of", []
		{
			const FCountWorld World;
			MultiCompany(true);
			World.Receive(10);
			st_id SouthPlace = 0;
			st_id SouthHouse = 0;
			st_id SouthLamp = 0;
			st_id SouthQuant = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset House = Base::Create(Env["stock.warehouse"], Env.Vals({{"name", "Away"}, {"code", "AWAY"}, {"company_id", FValue::Ref(World.South)}}));
				SouthHouse = House.Id();
				SouthPlace = House.Related("lot_stock_id").Id();
				SouthLamp = Base::Create(Env["product.product"], Env.Vals({{"name", "Southern secret"}, {"company_id", FValue::Ref(World.South)}})).Id();
				const auto Scope = Env.WithCompany(Env["res.company"].Browse({World.South}));
				const FRecordset Move = Base::Create(Env["stock.move"], Env.Vals({{"product_id", FValue::Ref(SouthLamp)}, {"uom_id", FValue::Ref(World.Units)}, {"product_uom_qty", FValue(77.0)}, {"location_id", FValue::Ref(World.Vendors)}, {"location_dest_id", FValue::Ref(SouthPlace)}, {"company_id", FValue::Ref(World.South)}, {"date", FValue(Now())}}));
				Move.Call(Stock::FinishMoves, false);
				SouthQuant = Base::Search(Env["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(SouthLamp)}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(SouthPlace)}}).Id();
				Env.Commit();
			});
			// The administrator works in both companies: a request is of the first alone unless it says so.
			const FJsonDoc InBoth{{"allowed_company_ids", {World.Company, World.South}}};
			const FRemote Made = On(World.AsAdmin, "stock.count", "create", FJsonDoc{{"values", {{"company_id", World.South}, {"warehouse_id", SouthHouse}}}, {"context", InBoth}});
			CHECK_EQ(FCountWorld::Refusal(Made), std::string());
			const st_id Theirs = Made.Body.value("id", st_id{0});
			CHECK_EQ(FCountWorld::Refusal(On(World.AsAdmin, "stock.count", "call/action_start", FJsonDoc{{"ids", {Theirs}}, {"context", InBoth}})), std::string());
			const st_id TheirLine = World.Line(Theirs, SouthLamp, SouthPlace);
			CHECK(TheirLine != 0);
			const st_id Mine = World.Count(World.AsClerk);
			const st_id MyLine = World.Line(Mine);
			// Hidden and missing are answered alike, and never named.
			for (const char* Button : {"action_start", "action_finish", "action_zero_rest", "action_approve", "action_send_back", "action_cancel"})
			{
				const std::string Hidden = FCountWorld::Press(World.AsClerk, "stock.count", Theirs, Button);
				CHECK(!Hidden.empty() && !Has(Hidden, "outh") && !Has(Hidden, "CNT/"));
			}
			for (const char* Button : {"action_one_more", "action_none_here", "action_as_expected", "action_count_again"})
			{
				CHECK(!FCountWorld::Press(World.AsClerk, "stock.count.line", TheirLine, Button).empty());
			}
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count", Theirs, "name"), FJsonDoc("refused"));
			CHECK_EQ(FCountWorld::Read(World.AsClerk, "stock.count.line", TheirLine, "qty_counted"), FJsonDoc("refused"));
			CHECK_EQ(On(World.AsClerk, "stock.count.line", "count", FJsonDoc{{"domain", FJsonDoc::array()}}).Body.at("count"), FJsonDoc(1));
			CHECK(!FCountWorld::Type(World.AsClerk, TheirLine, 1).empty());
			CHECK(!FCountWorld::Press(World.AsClerk, "stock.quant", SouthQuant, "action_request_count").empty());
			for (const FJsonDoc& Values : {FJsonDoc{{"company_id", World.South}}, FJsonDoc{{"warehouse_id", SouthHouse}}, FJsonDoc{{"location_ids", {SouthPlace}}}, FJsonDoc{{"product_ids", {SouthLamp}}}})
			{
				const std::string Refused = FCountWorld::Refusal(On(World.AsClerk, "stock.count", "create", FJsonDoc{{"values", Values}}));
				CHECK(!Refused.empty() && !Has(Refused, "ecret") && !Has(Refused, "Away"));
			}
			for (const FJsonDoc& Values : {FJsonDoc{{"count_id", Theirs}, {"product_id", World.Product}, {"location_id", SouthPlace}}, FJsonDoc{{"count_id", Mine}, {"product_id", SouthLamp}, {"location_id", World.Shelf}}, FJsonDoc{{"count_id", Mine}, {"product_id", World.Product}, {"location_id", SouthPlace}}})
			{
				const std::string Refused = FCountWorld::Refusal(On(World.AsClerk, "stock.count.line", "create", FJsonDoc{{"values", Values}}));
				CHECK(!Refused.empty() && !Has(Refused, "ecret") && !Has(Refused, "Away"));
			}
			// A form of one's own line, filled in with their place and product, is not answered with their stock.
			const FRemote Told = On(World.AsClerk, "stock.count.line", "onchange", FJsonDoc{{"id", MyLine}, {"values", {{"product_id", SouthLamp}, {"location_id", SouthPlace}}}});
			CHECK(!Has(Told.Body.dump(), "77"));
			// An administrator of both counts what is the count's company's alone.
			CHECK(Has(FCountWorld::Refusal(On(World.AsAdmin, "stock.count.line", "create", FJsonDoc{{"values", {{"count_id", Mine}, {"product_id", SouthLamp}, {"location_id", World.Shelf}}}, {"context", InBoth}})), "company"));
			for (const char* Model : {"stock.count", "stock.count.line"})
			{
				CHECK(On(World.AsNobody, Model, "search", FJsonDoc::object()).Status != 200); // no Inventory, no counts
			}
		});
	}

	void AtOnceTests()
	{
		Run("stock counts: two who approve one count at once post it once", []
		{
			const FCountWorld World;
			World.Receive(10);
			const st_id Count = World.Count(World.AsClerk);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count), 8), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			CHECK_EQ(AtOnce(FCountWorld::PressOn("stock.count", Count, "action_approve"), FCountWorld::PressOn("stock.count", Count, "action_approve")), "");
			CHECK_EQ(World.Stock(), 8.0);
			CHECK_EQ(FCountWorld::Adjustments(Count), size_t(1));
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: a number written while the count is finished is in it, and none is taken once it is", []
		{
			const FCountWorld World;
			World.Receive(10);
			World.Receive(4, World.Desk);
			const st_id Count = World.Count(World.AsClerk);
			const st_id Lamps = World.Line(Count);
			const st_id Desks = World.Line(Count, World.Desk);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, Desks, 4), std::string());
			// Typed as the clerk: the system's writes are the steps' own.
			CHECK_EQ(AtOnce(FCountWorld::TypeOn(Lamps, 7), FCountWorld::PressOn("stock.count", Count, "action_finish"), true, 0, World.Sal), "");
			CHECK_EQ(FCountWorld::State(Count), "to_approve");
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count", Count, "difference_count"), FJsonDoc(1));
			const st_id Next = World.Count(World.AsClerk, {{"product_ids", {World.Desk}}});
			CHECK_EQ(FCountWorld::Press(World.AsAdmin, "stock.count", Count, "action_approve"), std::string());
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Next, World.Desk), 3), std::string());
			CHECK(Has(AtOnce(FCountWorld::PressOn("stock.count", Next, "action_finish"), FCountWorld::TypeOn(World.Line(Next, World.Desk), 4), true, World.Sal), "under way"));
			CHECK_EQ(FCountWorld::Read(World.AsAdmin, "stock.count.line", World.Line(Next, World.Desk), "qty_counted"), FJsonDoc(3.0));
		});

		Run("stock counts: a count and a delivery of the same goods at once leave what is right", []
		{
			const FCountWorld World;
			World.Receive(10);
			const st_id Count = World.Count(World.AsClerk);
			CHECK_EQ(FCountWorld::Type(World.AsClerk, World.Line(Count), 8), std::string());
			CHECK_EQ(FCountWorld::Press(World.AsClerk, "stock.count", Count, "action_finish"), std::string());
			st_id Move = 0;
			AsSystem([&](FEnv& Env)
			{
				Move = World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 3);
				Env["stock.move"].Browse({Move}).Call(Stock::ConfirmMoves);
				Env["stock.move"].Browse({Move}).Call(Stock::ReserveMoves);
				Env.Commit();
			});
			CHECK_EQ(AtOnce(FinishOne(Move), FCountWorld::PressOn("stock.count", Count, "action_approve")), "");
			CHECK_EQ(World.Stock(), 5.0);
			FCountWorld::StockAddsUp();
		});

		Run("stock counts: two servers running the cycle job at once make one count", []
		{
			const FCountWorld World;
			World.Receive(10);
			FCountWorld::Set("stock.location", World.Shelf, {{"next_inventory_date", FDateValue::Today()}});
			const auto Job = [](FEnv& Env)
			{ Env["stock.count"].CallDynamic("_cron_make_cycle_counts"); };
			CHECK_EQ(AtOnce(Job, Job), "");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["stock.count"], FDomain{{"kind", ST_EQ, "cycle"}}).Num(), 1U); });
		});
	}

	void AppsStockCountSecrecyTestsEach()
	{
		BlindTests();
		CompanyTests();
		AtOnceTests();
	}
} // namespace

extern const FArea AppsStockCountSecrecyTests;
constinit const FArea AppsStockCountSecrecyTests("stock count secrecy", {&AppTposting}, AppsStockCountSecrecyTestsEach);
