// Which transfers go together: automatic batches as transfers become ready, the limits and the grouping, the button, and
// two people batching at once.
#include "StockBatchWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace Strata;
using namespace StockBatchWorld;

namespace
{
	// How many transfers each of the operation type's batches has, the oldest first.
	std::vector<int64_t> Sizes(const FEnv& Env)
	{
		std::vector<int64_t> Out;
		for (const FRecordset&& Batch : Base::Search(Env["stock.picking.batch"], FDomain().OrderBy("id")))
		{
			Out.push_back(Batch.Get("picking_count").AsInt());
		}
		return Out;
	}

	void AutomaticTests()
	{
		Run("stock batch making: a transfer that is ready at confirmation joins a fitting batch or starts one, within the limit", []
		{
			const FBatchWorld World;
			World.SetType({{"auto_batch", true}, {"batch_max_pickings", 2}});
			const st_id First = World.Ready({{World.Product, 1}});
			const st_id Second = World.Ready({{World.Product, 1}});
			const st_id Third = World.Ready({{World.Product, 1}});
			AsSystem([&](FEnv& Env)
			{
				CHECK(Sizes(Env) == std::vector<int64_t>({2, 1}));
				CHECK(BatchOf(Env, First) == BatchOf(Env, Second) && BatchOf(Env, First) != 0);
				CHECK(BatchOf(Env, Third) != 0);
				Env["stock.picking.batch"].Browse({BatchOf(Env, Third)}).Call(StartBatch);
				Env.Commit();
			});
			const st_id Fourth = World.Ready({{World.Product, 1}});
			AsSystem([&](FEnv& Env)
			{ CHECK(BatchOf(Env, Fourth) != BatchOf(Env, Third) && BatchOf(Env, Fourth) != 0); }); // one started takes no more
		});

		Run("stock batch making: nothing is batched by itself while either switch is off", []
		{
			const FBatchWorld World;
			World.SetType({{"batch_max_pickings", 2}});
			const st_id First = World.Ready({{World.Product, 1}});
			World.SetType({{"auto_batch", true}});
			World.SwitchBatching(false);
			const st_id Second = World.Ready({{World.Product, 1}});
			World.SwitchBatching(true);
			const st_id Third = World.Ready({{World.Product, 1}});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(StateOf(Env["stock.picking"].Browse({First})), "assigned");
				CHECK_EQ(BatchOf(Env, First), 0);
				CHECK_EQ(BatchOf(Env, Second), 0);
				CHECK(BatchOf(Env, Third) != 0);
			});
		});

		Run("stock batch making: a transfer that waits is batched once its stock arrives, and so is a backorder", []
		{
			const FBatchWorld World;
			World.SetType({{"auto_batch", true}, {"batch_max_pickings", 5}});
			World.Ready({{World.Product, 10}}); // takes every lamp
			const st_id Late = World.Ready({{World.Product, 4}});
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(BatchOf(Env, Late), 0); });
			World.Receive(4, World.Product, World.Near);
			AsSystem([&](FEnv& Env)
			{
				Env["stock.picking"].Browse({Late}).Call(Stock::ReserveTransfer);
				const st_id Batch = BatchOf(Env, Late);
				CHECK(Batch != 0);
				Env["stock.picking.batch"].Browse({Batch}).Call(StartBatch);
				const FRecordset Slots = RowOf(Env, Batch, World.Product).Related("slot_ids");
				Pick(Env, Slots.Filtered([Late](const FRecordset& One)
				{ return One.Related("picking_id").Id() == Late; }),
				     3);
				FinishBatch(Env, Batch);
				const FRecordset Rest = Base::Search(Env["stock.picking"], FDomain{{.Field = "backorder_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Late)}});
				CHECK_EQ(StateOf(Rest), "assigned");
				CHECK(BatchOf(Env, Rest.Id()) != 0 && BatchOf(Env, Rest.Id()) != Batch);
			});
		});

		Run("stock batch making: a card offers to batch once its operation type says how, and transfers are ready", []
		{
			const FBatchWorld World;
			const auto SaysHow = [&]
			{ return On(World.AsClerk, "stock.picking.type", "read", FJsonDoc{{"ids", {World.Deliveries}}, {"fields", {"says_how_to_batch"}}}).Body.at("records").at(0).at("says_how_to_batch").get<bool>(); };
			CHECK(!SaysHow());
			for (const char* How : {"batch_max_lines", "batch_max_pickings"})
			{
				World.SetType({{How, 2}});
				CHECK(SaysHow());
				World.SetType({{How, 0}});
				CHECK(!SaysHow());
			}
			World.SetType({{"batch_group_by_partner", true}});
			CHECK(SaysHow());
			st_id Overview = 0;
			AsSystem([&](FEnv& Env)
			{ Overview = Env.Ref("stock.view_picking_type_overview").Id(); });
			const std::string Card = On(World.AsClerk, "stock.picking.type", "get_views", FJsonDoc{{"views", FJsonDoc::array({FJsonDoc::array({Overview, "kanban"})})}}).Body.at("views").at("kanban").at("arch").get<std::string>();
			const size_t Button = Card.find("name=\"action_make_batches\"");
			CHECK_EQ(Button == std::string::npos ? Card : "", "");
			CHECK(Strata::HasPart(Card.substr(Button, Card.find('>', Button) - Button), "not says_how_to_batch or not count_picking_ready"));
			CHECK(Strata::HasPart(Card, "<field name=\"says_how_to_batch\""));
		});

		Run("stock batch making: automatic batches need a limit or a grouping", []
		{
			const FBatchWorld World;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Type = Env["stock.picking.type"].Browse({World.Deliveries});
				CHECK(RefusalOf([&]
				{ Base::Write(Type, Env.Vals({{"auto_batch", true}})); })
				          .starts_with("Automatic batches need"));
				CHECK(!RefusalOf([&]
				{ Env.Atomic([&]
				  { Base::Write(Type, Env.Vals({{"batch_max_lines", FValue(-1)}})); }); }) // refused by the database: taken back alone
				           .empty());
				Base::Write(Type, Env.Vals({{"auto_batch", true}, {"batch_group_by_partner", true}}));
				CHECK(RefusalOf([&]
				{ Base::Write(Type, Env.Vals({{"batch_group_by_partner", false}})); })
				          .starts_with("Automatic batches need"));
			});
		});
	}

	void ButtonTests()
	{
		Run("stock batch making: the button keeps to lines and weight, and says which are too large alone", []
		{
			const FBatchWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({World.Desk}), Env.Vals({{"weight", FValue(10.0)}}));
				Env.Commit();
			});
			World.Ready({{World.Desk, 1}});
			World.Ready({{World.Desk, 1}});
			World.Ready({{World.Desk, 1}});
			const st_id Heavy = World.Ready({{World.Desk, 3}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Type = Env["stock.picking.type"].Browse({World.Deliveries});
				CHECK(RefusalOf([&]
				{ Type.Call(MakeBatches); })
				          .starts_with("Say on the operation type"));
				Base::Write(Type, Env.Vals({{"batch_max_weight", FValue(20.0)}}));
				CHECK_EQ(Type.Call(MakeBatches), "Transfers put in batches: 3. Batches: 2. Beyond the limits even alone, and left out: 1.");
				CHECK(Sizes(Env) == std::vector<int64_t>({2, 1}));
				CHECK_EQ(BatchOf(Env, Heavy), 0);
				Base::Write(Type, Env.Vals({{"batch_max_weight", FValue(0.0)}, {"batch_max_lines", FValue(1)}}));
				Type.Call(MakeBatches);
				CHECK(Sizes(Env) == std::vector<int64_t>({2, 1, 1})); // each batch is full by its lines
				CHECK(RefusalOf([&]
				{ Type.Call(MakeBatches); })
				          .starts_with("No transfer of this operation type"));
			});
		});

		Run("stock batch making: transfers of different contacts go apart when the type groups by contact", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 1}});
			const st_id Second = World.Ready({{World.Product, 1}});
			const st_id Third = World.Ready({{World.Product, 1}});
			World.SetType({{"batch_group_by_partner", true}});
			AsSystem([&](FEnv& Env)
			{
				const st_id Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}})).Id();
				Base::Write(Env["stock.picking"].Browse({First, Third}), Env.Vals({{"partner_id", FValue::Ref(Ada)}}));
				Env["stock.picking.type"].Browse({World.Deliveries}).Call(MakeBatches);
				CHECK(BatchOf(Env, First) == BatchOf(Env, Third) && BatchOf(Env, First) != 0);
				CHECK(BatchOf(Env, Second) != BatchOf(Env, First) && BatchOf(Env, Second) != 0);
			});
		});

		Run("stock batch making: only open transfers of one type and no batch are put together by hand", []
		{
			const FBatchWorld World;
			const st_id First = World.Ready({{World.Product, 1}});
			const st_id Second = World.Ready({{World.Product, 1}});
			FBatchWorld::Batch({First}, false);
			AsSystem([&](FEnv& Env)
			{
				CHECK(RefusalOf([&]
				{ Env["stock.picking"].Browse({First, Second}).Call(PutInBatch); })
				          .starts_with("Choose open transfers"));
				Env["stock.picking"].Browse({Second}).Call(CancelTransfer);
				CHECK(RefusalOf([&]
				{ Env["stock.picking"].Browse({Second}).Call(PutInBatch); })
				          .starts_with("Choose open transfers"));
				CHECK(Sizes(Env) == std::vector<int64_t>({1}));
			});
		});
	}

	void AtOnceTests()
	{
		Run("stock batch making: two confirmations at once make one batch where one is right", []
		{
			const FBatchWorld World;
			World.SetType({{"auto_batch", true}, {"batch_max_pickings", 5}});
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env) { // of different products: they meet in nothing but the batch
				First = World.MakeTransfer(Env, {{World.Product, 1}});
				Second = World.MakeTransfer(Env, {{World.Desk, 1}});
				Env.Commit();
			});
			const auto Confirm = [](st_id Transfer)
			{ return [Transfer](FEnv& Env)
			  { Env["stock.picking"].Browse({Transfer}).Call(ConfirmTransfer); }; };
			CHECK_EQ(AtOnce(Confirm(First), Confirm(Second)), "");
			AsSystem([&](FEnv& Env)
			{ CHECK(Sizes(Env) == std::vector<int64_t>({2})); });
		});

		Run("stock batch making: two confirmations at once do not overfill a batch with one place left", []
		{
			const FBatchWorld World;
			World.SetType({{"auto_batch", true}, {"batch_max_pickings", 2}});
			World.Ready({{World.Product, 1}});
			st_id First = 0;
			st_id Second = 0;
			AsSystem([&](FEnv& Env)
			{
				First = World.MakeTransfer(Env, {{World.Product, 1}});
				Second = World.MakeTransfer(Env, {{World.Desk, 1}});
				Env.Commit();
			});
			const auto Confirm = [](st_id Transfer)
			{ return [Transfer](FEnv& Env)
			  { Env["stock.picking"].Browse({Transfer}).Call(ConfirmTransfer); }; };
			CHECK_EQ(AtOnce(Confirm(First), Confirm(Second)), "");
			AsSystem([&](FEnv& Env)
			{ CHECK(Sizes(Env) == std::vector<int64_t>({2, 1})); });
		});

		Run("stock batch making: two who press the button at once put no transfer in two batches", []
		{
			const FBatchWorld World;
			World.Ready({{World.Product, 1}});
			World.Ready({{World.Product, 1}});
			World.SetType({{"batch_max_pickings", 5}});
			const auto Press = [Type = World.Deliveries](FEnv& Env)
			{ Env["stock.picking.type"].Browse({Type}).Call(MakeBatches); };
			CHECK(AtOnce(Press, Press).starts_with("No transfer of this operation type"));
			AsSystem([&](FEnv& Env)
			{ CHECK(Sizes(Env) == std::vector<int64_t>({2})); });
		});
	}

	void AppsStockBatchMakeTestsEach()
	{
		AutomaticTests();
		ButtonTests();
		AtOnceTests();
	}
} // namespace

extern const FArea AppsStockBatchMakeTests;
constinit const FArea AppsStockBatchMakeTests("stock batch making", {}, AppsStockBatchMakeTestsEach);
