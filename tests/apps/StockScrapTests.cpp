// Scraps: what leaves the stock and where to, in any unit, lot and package; what is refused; who may; two at once; and the
// places and numbering each company has of its own.
#include "StockChainWorld.h"
#include "Harness.h"
#include "StockReturnWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "stock/StockScrap.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockReturnWorld;

namespace
{
	FRecordset Scrap(const FEnv& Env, const FReturnWorld& World, double Quantity)
	{
		return Base::Create(Env["stock.scrap"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"scrap_qty", FValue(Quantity)}, {"location_id", FValue::Ref(World.Shelf)}}));
	}

	FRecordset LossPlaceOf(const FRecordset& Company)
	{
		return Company.Related("inventory_loss_location_id");
	}
	FRecordset ScrapPlaceOf(const FRecordset& Company)
	{
		return Company.Related("scrap_location_id");
	}
	std::string NextScrapNumber(const FRecordset& Company)
	{
		const FRecordset Numbering = Base::Search(Company.Env()["ir.sequence"], FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = "stock.scrap"}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}});
		return Cast<FIrSequence>(Numbering).NextById();
	}

	void GoodsTests()
	{
		Run("stock scrap: a clerk scraps goods once, by one numbered document that is not changed afterwards", []
		{
			const FReturnWorld World;
			World.Receive(5);
			FReturnWorld::Keep(World.Sal, [&](FEnv& Env)
			{
				const FRecordset One = Scrap(Env, World, 2);
				CHECK_EQ(StateOf(One), "draft");
				CHECK_EQ(One.Related("uom_id").Id(), World.Units);
				CHECK_EQ(One.Related("scrap_location_id").Id(), ScrapPlaceOf(Env["res.company"].Browse({World.Company})).Id());
				One.Call(Stock::ValidateScrap);
				CHECK_EQ(StateOf(One), "done");
				CHECK_EQ(std::string(One.Get("name").AsStr()), "SP/00001");
				const FRecordset Move = One.Related("move_id");
				CHECK_EQ(StateOf(Move), "done");
				CHECK_EQ(std::string(Move.Get("origin_model").AsStr()), "stock.scrap");
				CHECK_EQ(Move.Get("origin_id").AsInt(), One.Id());
				CHECK(Move.Related("picking_id").IsEmpty());
				CHECK_ERROR("scrapped already", One.Call(Stock::ValidateScrap));
				CHECK_ERROR("not changed or deleted", Base::Write(One, Env.Vals({{"scrap_qty", FValue(1.0)}})));
				Base::Write(One, Env.Vals({{"scrap_reason_tag_ids", FValue::Ids(std::vector<st_id>{FReturnWorld::Make("stock.scrap.reason.tag", {{"name", "Broken"}})})}})); // why may be said later
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::make_pair(3.0, 0.0));
				CHECK_ERROR("not changed or deleted", Base::Unlink(Base::Search(Env["stock.scrap"], FDomain())));
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});

		Run("stock scrap: nothing, too little to count, and one more than there is are refused, and leave nothing behind", []
		{
			const FReturnWorld World;
			World.Receive(12);
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("above zero", Scrap(Env, World, 0).Call(Stock::ValidateScrap));
				CHECK_ERROR("above zero", Scrap(Env, World, 0.00004).Call(Stock::ValidateScrap));
				CHECK_ERROR("There is not enough stock of Lamp", Scrap(Env, World, 12.0001).Call(Stock::ValidateScrap));
				CHECK(Base::Search(Env["stock.move"], FDomain{{"origin_model", ST_EQ, "stock.scrap"}}).IsEmpty());
				CHECK(World.OnShelf(Env) == std::make_pair(12.0, 0.0));
				const FRecordset Dozen = Scrap(Env, World, 1);
				Base::Write(Dozen, Env.Vals({{"uom_id", FValue::Ref(World.Dozens)}}));
				Dozen.Call(Stock::ValidateScrap);
				CHECK(World.OnShelf(Env) == std::make_pair(0.0, 0.0));
			});
		});

		Run("stock scrap: goods a delivery holds are let go of when they are scrapped", []
		{
			const FReturnWorld World;
			World.Receive(5);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Out = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, 0, 5)});
				Out.Call(Stock::ConfirmMoves);
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 5.0));
				const FRecordset One = Scrap(Env, World, 2);
				CHECK(World.OnShelf(Env) == std::make_pair(5.0, 5.0)); // a draft holds nothing
				One.Call(Stock::ValidateScrap);
				CHECK(World.OnShelf(Env) == std::make_pair(3.0, 3.0));
				CHECK_EQ(StateOf(Out), "partially_available");
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});

		Run("stock scrap: from its lot and package alone, and never a lot of another product", []
		{
			const FReturnWorld World;
			const st_id First = World.Lot("L-1");
			const st_id Second = World.Lot("L-2");
			const st_id Box = FReturnWorld::Make("stock.package", {{"name", "Box"}});
			World.DoneInLots(true, {{.Lot = First, .Package = 0, .Quantity = 5}, {.Lot = Second, .Package = Box, .Quantity = 2}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset One = Scrap(Env, World, 1);
				Base::Write(One, Env.Vals({{"lot_id", FValue::Ref(Second)}}));
				CHECK_ERROR("There is not enough stock of Lamp", One.Call(Stock::ValidateScrap)); // the second lot is in the box
				Base::Write(One, Env.Vals({{"package_id", FValue::Ref(Box)}}));
				One.Call(Stock::ValidateScrap);
				CHECK_EQ(Base::Search(Env["stock.quant"], FDomain{{"lot_id", ST_EQ, FValue::Ref(Second)}, {"location_id", ST_EQ, FValue::Ref(World.Shelf)}}).Get("quantity").AsFloat(), 1.0);
				const FRecordset Desk = Scrap(Env, World, 1);
				Base::Write(Desk, Env.Vals({{"product_id", FValue::Ref(World.Desk)}, {"lot_id", FValue::Ref(First)}}));
				CHECK_ERROR("L-1 is not a lot or serial number of Desk", Desk.Call(Stock::ValidateScrap));
				const FRecordset Away = Scrap(Env, World, 1);
				Base::Write(Away, Env.Vals({{"location_id", FValue::Ref(World.Customers)}}));
				CHECK_ERROR("from a place that keeps stock", Away.Call(Stock::ValidateScrap));
			});
		});

		Run("stock scrap: what is to be replaced is asked for again where it lay, by the rule that supplies the place, or nothing is scrapped", []
		{
			const StockChainWorld::FChainWorld World;
			World.Receive(6);
			AsSystem([&](FEnv& Env)
			{
				const auto OfScraps = [&]
				{ return Base::Search(Env["stock.move"], FDomain{{.Field = "origin_model", .OperatorCode = ST_EQ, .Value = "stock.scrap"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}}); };
				const auto Broken = [&](double Quantity, bool bReplace)
				{ return Base::Create(Env["stock.scrap"], Env.Vals({{"product_id", FValue::Ref(World.Product)}, {"scrap_qty", FValue(Quantity)}, {"location_id", FValue::Ref(World.Shelf)}, {"should_replenish", bReplace}})); };
				const st_id Reserve = Base::Create(Env["stock.location"], Env.Vals({{"name", "Reserve"}, {"company_id", FValue::Ref(World.Company)}})).Id();
				CHECK_ERROR("No rule says how to bring \"Lamp\"", Broken(1, true).Call(Stock::ValidateScrap));
				CHECK(World.OnShelf(Env) == std::make_pair(6.0, 0.0));
				World.AddRoute(Env, {{Reserve, World.Shelf, World.Receipts, "make_to_stock"}});
				Broken(1, false).Call(Stock::ValidateScrap);
				CHECK(OfScraps().IsEmpty());
				const FRecordset One = Broken(2, true);
				One.Call(Stock::ValidateScrap);
				CHECK(World.OnShelf(Env) == std::make_pair(3.0, 0.0));
				const FRecordset Asked = OfScraps();
				CHECK_EQ(Asked.Num(), 1U);
				CHECK_EQ(Asked.Get("product_uom_qty").AsFloat(), 2.0);
				CHECK_EQ(Asked.Related("location_id").Id(), Reserve);
				CHECK_EQ(Asked.Related("location_dest_id").Id(), World.Shelf);
				CHECK_EQ(Asked.Get("origin_id").AsInt(), One.Id());
			});
		});

		Run("stock scrap: made from a transfer, it starts where that left the goods, and the transfer says so", []
		{
			const FReturnWorld World;
			const st_id Receipt = World.Done(true, 5);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset One = Base::Create(Env["stock.scrap"], Env.Vals({{"picking_id", FValue::Ref(Receipt)}, {"product_id", FValue::Ref(World.Product)}}));
				CHECK_EQ(One.Related("location_id").Id(), World.Shelf);
				CHECK_EQ(std::string(One.Get("origin").AsStr()), std::string(Env["stock.picking"].Browse({Receipt}).Get("name").AsStr()));
				One.Call(Stock::ValidateScrap);
				CHECK(World.OnShelf(Env) == std::make_pair(4.0, 0.0));
				const FRecordset Notes = Env["stock.picking"].Browse({Receipt}).Related("message_ids").Filtered([](const FRecordset& Note)
				{ return Has(std::string(Note.Get("body").AsStr()), "SP/00001"); });
				CHECK_EQ(Notes.Num(), 1U);
			});
			// From the transfer's gear: a new document that names it; not of one that has moved nothing and holds nothing.
			const FRemote Opened = On(World.AsClerk, "stock.picking", "call/action_scrap_goods", FJsonDoc{{"ids", {Receipt}}});
			CHECK_EQ(Opened.Status, 200);
			CHECK(Has(Opened.Body.dump(), "stock.scrap") && Has(Opened.Body.dump(), "default_picking_id"));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Draft = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}}));
				CHECK_ERROR("no goods to scrap", Draft.Call(Stock::ScrapGoods));
				Draft.Call(Strata::TMethod<bool()>{"action_cancel"});
				CHECK_ERROR("no goods to scrap", Draft.Call(Stock::ScrapGoods));
			});
			// The form a clerk opens, from the transfer and by itself: no place is left for them to look for.
			for (const FJsonDoc& Context : {FJsonDoc{{"default_picking_id", Receipt}}, FJsonDoc::object()})
			{
				const FJsonDoc Start = On(World.AsClerk, "stock.scrap", "default_get", FJsonDoc{{"context", Context}}).Body.at("values");
				AsSystem([&](FEnv& Env)
				{
					CHECK_EQ(Start.value("location_id", FJsonDoc()), FJsonDoc(World.Shelf));
					CHECK_EQ(Start.value("scrap_location_id", FJsonDoc()), FJsonDoc(ScrapPlaceOf(Env["res.company"].Browse({World.Company})).Id()));
				});
			}
			// From a transfer that has not left yet: where its goods still are.
			st_id Yard = 0;
			st_id Leaving = 0;
			AsSystem([&](FEnv& Env)
			{
				Yard = Base::Create(Env["stock.location"], Env.Vals({{"name", "Yard"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.Company)}})).Id();
				Leaving = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(World.Deliveries)}, {"location_id", FValue::Ref(Yard)}, {"location_dest_id", FValue::Ref(World.Customers)}})).Id();
				Env.Commit();
			});
			const FJsonDoc There = On(World.AsClerk, "stock.scrap", "default_get", FJsonDoc{{"context", {{"default_picking_id", Leaving}}}}).Body.at("values");
			CHECK_EQ(There.value("location_id", FJsonDoc()), FJsonDoc(Yard));
		});
	}

	void PeopleTests()
	{
		Run("stock scrap: two who scrap the last goods at once scrap them once, and so does a button pressed twice", []
		{
			const FReturnWorld World;
			World.Receive(3);
			st_id Mine = 0;
			st_id Theirs = 0;
			AsSystem([&](FEnv& Env)
			{
				Mine = Scrap(Env, World, 2).Id();
				Theirs = Scrap(Env, World, 2).Id();
				Env.Commit();
			});
			const auto Validate = [](st_id One)
			{ return [One](FEnv& Env)
			  { Env["stock.scrap"].Browse({One}).Call(Stock::ValidateScrap); }; };
			CHECK(Has(AtOnce(Validate(Mine), Validate(Theirs)), "There is not enough stock of Lamp"));
			World.Receive(4);
			CHECK(Has(AtOnce(Validate(Theirs), Validate(Theirs)), "scrapped already"));
			AsSystem([&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::make_pair(3.0, 0.0));
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});

		Run("stock scrap: another company's scraps, places and transfers are out of reach, and a clerk sets no state", []
		{
			const FReturnWorld World;
			World.Receive(3);
			st_id Away = 0;
			st_id AwayPlace = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset South = Env["res.company"].Browse({World.South});
				AwayPlace = Base::Create(Env["stock.location"], Env.Vals({{"name", "Southern shelf"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.South)}})).Id();
				Away = Base::Create(Env["stock.scrap"], Env.Vals({{"company_id", FValue::Ref(World.South)}, {"product_id", FValue::Ref(World.Product)}, {"location_id", FValue::Ref(AwayPlace)}})).Id();
				CHECK_EQ(Env["stock.scrap"].Browse({Away}).Related("scrap_location_id").Id(), ScrapPlaceOf(South).Id()); // its own company's
				Env.Commit();
			});
			const auto Status = [](const Server::FHeaders& Who, const char* Method, const FJsonDoc& Body)
			{ return On(Who, "stock.scrap", Method, Body).Status; };
			CHECK(Status(World.AsClerk, "call/action_validate", FJsonDoc{{"ids", {Away}}}) != 200);
			CHECK(Status(World.AsClerk, "write", FJsonDoc{{"ids", {Away}}, {"values", {{"scrap_qty", 2}}}}) != 200);
			CHECK_EQ(On(World.AsClerk, "stock.scrap", "search_read", FJsonDoc::object()).Body.at("records").size(), size_t(0));
			CHECK(Status(World.AsNobody, "create", FJsonDoc{{"values", {{"product_id", World.Product}}}}) != 200);
			CHECK(Status(World.AsClerk, "create", FJsonDoc{{"values", {{"product_id", World.Product}, {"state", "done"}}}}) != 200);
			CHECK(Status(World.AsClerk, "create", FJsonDoc{{"values", {{"product_id", World.Product}, {"location_id", AwayPlace}}}}) != 200);
			FReturnWorld::Keep(World.Sal, [&](FEnv& Env)
			{
				const FRecordset One = Scrap(Env, World, 1);
				CHECK_ERROR("are set when it is validated", Base::Write(One, Env.Vals({{"state", "done"}})));
				CHECK_ACCESS(OutOfReach, Base::Write(One, Env.Vals({{"location_id", FValue::Ref(AwayPlace)}})));
				CHECK_ACCESS(OutOfReach, Env["stock.scrap"].Browse({Away}).Call(Stock::ValidateScrap));
			});
		});
	}

	void CompanyTests()
	{
		Run("stock companies: each has its own places and scrap numbers, given to those without, and gone with it", []
		{
			const FReturnWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Main = Env["res.company"].Browse({World.Company});
				const FRecordset South = Env["res.company"].Browse({World.South});
				CHECK_EQ(LossPlaceOf(South).Related("company_id").Id(), World.South);
				CHECK(LossPlaceOf(South).Id() != LossPlaceOf(Main).Id());
				CHECK(ScrapPlaceOf(South).Id() != LossPlaceOf(South).Id());
				CHECK_EQ(NextScrapNumber(South), "SP/00001");
				CHECK_EQ(NextScrapNumber(Main), "SP/00001");
				CHECK_ERROR("goes to a location of type", Base::Write(South, Env.Vals({{"scrap_location_id", FValue::Ref(ScrapPlaceOf(Main).Id())}})));
				CHECK_ERROR("goes to a location of type", Base::Write(Main, Env.Vals({{"scrap_location_id", FValue::Ref(World.Shelf)}})));
				// As a company there was before: the shared place serves until it is given its own.
				Base::Write(South, Env.Vals({{"scrap_location_id", FValue()}, {"active", false}}));
				const st_id Shelf = Base::Create(Env["stock.location"], Env.Vals({{"name", "Southern shelf"}, {"usage", "internal"}, {"company_id", FValue::Ref(World.South)}})).Id();
				const FRecordset Broken = Base::Create(Env["stock.scrap"], Env.Vals({{"company_id", FValue::Ref(World.South)}, {"product_id", FValue::Ref(World.Product)}, {"location_id", FValue::Ref(Shelf)}}));
				CHECK_EQ(Broken.Related("scrap_location_id").Id(), Env.Ref("stock.stock_location_inventory").Id());
				const st_id Loss = LossPlaceOf(South).Id();
				Env["res.company"].CallDynamic("_make_missing_stock_places");
				CHECK_EQ(ScrapPlaceOf(South).Related("company_id").Id(), World.South);
				CHECK_EQ(LossPlaceOf(South).Id(), Loss);
				CHECK_EQ(NextScrapNumber(South), "SP/00002"); // the numbering there was goes on

				const FRecordset Short = Base::Create(Env["res.company"], Env.Vals({{"name", "Short-lived"}, {"currency_id", Main.Get("currency_id")}}));
				const FRecordset Places = LossPlaceOf(Short) | ScrapPlaceOf(Short);
				const st_id Gone = Short.Id();
				Base::Unlink(Short);
				CHECK(Places.Exists().IsEmpty());
				CHECK(Base::Search(Env["ir.sequence"], FDomain{{"code", ST_EQ, "stock.scrap"}, {"company_id", ST_EQ, FValue()}}).IsEmpty());
				CHECK(Env["res.company"].Browse({Gone}).Exists().IsEmpty());
			});
		});
	}

	// Another step that moves the same box keeps the box first, then what is in it, as a validation does.
	void TogetherTests()
	{
		Run("stock scrap: goods in a package are scrapped at once with others who move it, and none waits in a circle", []
		{
			const FReturnWorld World;
			const st_id Box = FReturnWorld::Make("stock.package", {{"name", "Box"}});
			World.DoneInLots(true, {{.Lot = 0, .Package = Box, .Quantity = 5}});
			const auto Drafted = [&](double Quantity, st_id Package)
			{
				st_id Made = 0;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset One = Scrap(Env, World, Quantity);
					Base::Write(One, Env.Vals({{"package_id", (Package != 0) ? FValue::Ref(Package) : FValue()}}));
					Made = One.Id();
					Env.Commit();
				});
				return Made;
			};
			const auto Validate = [](st_id One)
			{ return [One](FEnv& Env)
			  { Env["stock.scrap"].Browse({One}).Call(Stock::ValidateScrap); }; };
			const auto StockIn = [&](st_id Package)
			{
				st_id Quant = 0;
				AsSystem([&](FEnv& Env)
				{ Quant = Base::Search(Env["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Product)}, {.Field = "location_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Shelf)}, {.Field = "package_id", .OperatorCode = ST_EQ, .Value = (Package != 0) ? FValue::Ref(Package) : FValue()}}).Id(); });
				return Quant;
			};
			const auto CheckNoCircle = [](const std::pair<std::string, std::string>& Refused)
			{
				CHECK_EQ(Refused.first, "");
				CHECK_EQ(Refused.second, "");
			};
			CheckNoCircle(StandBetween({"stock_package", Box}, Validate(Drafted(2, Box)), {"stock_quant", StockIn(Box)}));
			World.Receive(1);
			const st_id LooseStock = StockIn(0);
			// Nobody is shown the box now: what is short on the shelf is taken out of it.
			World.SwitchParts({{"group_tracking_lot", false}});
			CheckNoCircle(StandBetween({"stock_package", Box}, Validate(Drafted(2, 0)), {"stock_quant", LooseStock}));
			AsSystem([&](FEnv& Env)
			{
				CHECK(World.OnShelf(Env) == std::make_pair(2.0, 0.0)); // six there were, twice two are gone
				FReturnWorld::CheckQuantsAddUp(Env);
			});
		});
	}

	void AppsStockScrapTestsEach()
	{
		GoodsTests();
		PeopleTests();
		CompanyTests();
		TogetherTests();
	}
} // namespace

extern const FArea AppsStockScrapTests;
constinit const FArea AppsStockScrapTests("stock scrap", {}, AppsStockScrapTestsEach);
