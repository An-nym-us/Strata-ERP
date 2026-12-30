// Waves (StockWave.h), after Odoo's own scenarios: whole transfers and parts of them, what is left behind, what joins a wave
// and what is refused.
#include "Harness.h"
#include "StockBatchWorld.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "apps/StockEngineWorld.h"
#include "stock/StockMoves.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockBatchWorld;

namespace
{
	inline constexpr TMethod<FVals()> OpenWave{"action_open_wave"}, AddToWave{"action_add"};

	FRecordset LinesOf(const FEnv& Env, const std::vector<st_id>& Transfers)
	{
		return Env["stock.picking"].Browse(Transfers).Mapped("move_line_ids");
	}
	// Those of one product, or lying at one place.
	FRecordset Of(const FRecordset& Lines, const char* Link, st_id Id)
	{
		return Lines.Filtered([&](const FRecordset& Line)
		{ return Line.Related(Link).Id() == Id; });
	}
	// Presses the button of the lines and the one of the window it opens. Gives the wave.
	FRecordset Send(const FRecordset& Lines, st_id Wave = 0)
	{
		const FEnv Env = Lines.Env();
		const FRecordset Window = Env["stock.add.to.wave"].Browse({Lines.Call(OpenWave).Get("res_id").AsInt()});
		CHECK_EQ(Window.Related("chosen_ids").Num(), Lines.Num());
		if (Wave != 0)
		{
			Base::Write(Window, Env.Vals({{"wave_id", FValue::Ref(Wave)}}));
		}
		return Env["stock.picking.batch"].Browse({Window.Call(AddToWave).Get("res_id").AsInt()});
	}
	// What a transfer asks for and holds of a product, in the product's unit.
	std::pair<double, double> AskedAndHeld(const FRecordset& Transfer, st_id Item)
	{
		std::pair<double, double> Out;
		for (const FRecordset&& Move : Transfer.Related("move_ids"))
		{
			Out.first += Move.Related("product_id").Id() == Item ? Move.Get("product_qty").AsFloat() : 0;
		}
		for (const FRecordset&& Line : Of(Transfer.Related("move_line_ids"), "product_id", Item))
		{
			Out.second += Line.Get("quantity_product_uom").AsFloat();
		}
		return Out;
	}
	using FPair = std::pair<double, double>;

	void PartTests()
	{
		// Odoo's test_creation_from_lines and test_add_to_existing_wave_from_lines
		Run("stock wave: lines that are all their transfers move take the transfers along whole, and more join the same wave", []
		{
			const FBatchWorld World;
			const st_id One = World.Ready({{World.Product, 1}, {World.Desk, 1}});
			const st_id Two = World.Ready({{World.Product, 2}});
			const st_id Three = World.Ready({{World.Desk, 2}});
			AsSystem([&](FEnv& Env)
			{
				const int64_t Before = Base::SearchCount(Env["stock.picking"], FDomain());
				const FRecordset Wave = Send(LinesOf(Env, {One, Two}));
				CHECK(Wave.Get("is_wave").AsBool());
				CHECK_EQ(StateOf(Wave), "draft");
				CHECK_EQ(Wave.Get("picking_count").AsInt(), 2);
				CHECK_EQ(BatchOf(Env, One), Wave.Id());
				CHECK_EQ(BatchOf(Env, Two), Wave.Id());
				CHECK_EQ(Send(LinesOf(Env, {Three, One}), Wave.Id()).Id(), Wave.Id()); // one of them is on it already
				CHECK_EQ(Wave.Get("picking_count").AsInt(), 3);
				CHECK_EQ(Base::SearchCount(Env["stock.picking"], FDomain()), Before);
				CHECK_ERROR("on this wave already", Send(LinesOf(Env, {One}), Wave.Id()));
			});
		});

		// Odoo's test_wave_split_picking
		Run("stock wave: one product of a transfer goes on a transfer of its own, planned for the same day, and the rest stays", []
		{
			const FBatchWorld World;
			const st_id Whole = World.Ready({{World.Product, 3}, {World.Desk, 2}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({Whole});
				const FValue Day(FDatetimeValue::Of(2030, 1, 1, 8, 0, 0));
				Base::Write(Transfer, Env.Vals({{"scheduled_date", Day}, {"origin", "S00042"}}));
				const FRecordset Desks = Of(LinesOf(Env, {Whole}), "product_id", World.Desk);
				const FRecordset Move = Desks.Related("move_id");
				const FRecordset Wave = Send(Desks);
				const FRecordset Part = Wave.Related("picking_ids");
				CHECK_EQ(Part.Num(), 1U);
				CHECK(Part.Id() != Whole && Part.Related("backorder_id").IsEmpty());
				CHECK_EQ(Part.Get("origin").AsStr(), "S00042");
				CHECK_EQ(Part.Get("scheduled_date").AsDatetime().ToString(), Day.AsDatetime().ToString());
				CHECK_EQ(StateOf(Part), "assigned");
				CHECK_EQ(Part.Related("move_ids").Id(), Move.Id()); // the move itself, not a copy
				CHECK(AskedAndHeld(Part, World.Desk) == FPair(2, 2) && AskedAndHeld(Part, World.Product) == FPair(0, 0));
				CHECK_EQ(StateOf(Transfer), "assigned");
				CHECK(Transfer.Related("batch_id").IsEmpty());
				CHECK(AskedAndHeld(Transfer, World.Product) == FPair(3, 3) && AskedAndHeld(Transfer, World.Desk) == FPair(0, 0));
			});
		});

		// Odoo's test_wave_split_move and test_wave_split_move_uom
		Run("stock wave: part of a product's lines go, the rest is asked for in the product's unit, and all stays held", []
		{
			const FBatchWorld World;
			World.Receive(7, World.Product, World.Far); // beside the ten on the near shelf
			st_id Dozen = 0;
			AsSystem([&](FEnv& Env)
			{
				Dozen = World.MakeTransfer(Env, {});
				Base::Write(Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1, Env.Ref("stock.uom_dozens").Id())}), Env.Vals({{"picking_id", FValue::Ref(Dozen)}}));
				Env["stock.picking"].Browse({Dozen}).Call(ConfirmTransfer);
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Transfer = Env["stock.picking"].Browse({Dozen});
				const FRecordset Lines = LinesOf(Env, {Dozen});
				CHECK_EQ(Lines.Num(), 2U);
				const FRecordset Some = Lines.Browse({Lines.Ids().front()});
				const double Goes = Some.Get("quantity_product_uom").AsFloat();
				const FRecordset Part = Send(Some).Related("picking_ids");
				CHECK(AskedAndHeld(Part, World.Product) == FPair(Goes, Goes));
				CHECK(AskedAndHeld(Transfer, World.Product) == FPair(12 - Goes, 12 - Goes));
				CHECK_EQ(StateOf(Transfer), "assigned");
				CHECK_EQ(StateOf(Part), "assigned");
				CHECK_EQ(FEngineWorld::OnShelf(Env, World.Near, World.Product).second + FEngineWorld::OnShelf(Env, World.Far, World.Product).second, 12.0);
			});
		});

		// Odoo's test_add_partially_assigned_move_to_batch and test_dont_add_empty_move_to_batch
		Run("stock wave: a move short of goods goes with what is missing of it, and one that holds nothing stays behind", []
		{
			const FBatchWorld World;
			const st_id Short = World.Ready({{World.Product, 15}, {World.Desk, 5}});
			const st_id Empty = World.Ready({{World.Product, 4}, {World.Desk, 5}}); // the lamps are all held for the one before
			AsSystem([&](FEnv& Env)
			{
				Send(LinesOf(Env, {Short}));
				const FRecordset All = Env["stock.picking"].Browse({Short});
				CHECK(!All.Related("batch_id").IsEmpty());
				CHECK(AskedAndHeld(All, World.Product) == FPair(15, 10));

				const FRecordset Part = Send(LinesOf(Env, {Empty})).Related("picking_ids");
				CHECK(Part.Id() != Empty);
				CHECK(AskedAndHeld(Part, World.Desk) == FPair(5, 5));
				CHECK(AskedAndHeld(Env["stock.picking"].Browse({Empty}), World.Product) == FPair(4, 0));
			});
		});
	}

	void RoundTests()
	{
		// Odoo's test_validatation_of_partially_empty_picking and test_not_assign_to_wave
		Run("stock wave: finished, it delivers what was chosen alone; and no other goods join it", []
		{
			const FBatchWorld World;
			st_id Open = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Moves = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 3), World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 2, 0, World.Desk)});
				Moves.Call(Stock::ConfirmMoves);
				Open = Moves.Mapped("picking_id").Id();
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Wave = Send(Of(LinesOf(Env, {Open}), "product_id", World.Product));
				const FRecordset Part = Wave.Related("picking_ids");
				const auto Joined = [&]
				{
					const FRecordset Move = Env["stock.move"].Browse({World.MakeMove(Env, World.Shelf, World.Customers, World.Deliveries, 1)});
					Move.Call(Stock::ConfirmMoves);
					return Move.Related("picking_id").Id();
				};
				CHECK_EQ(Joined(), Open);
				Wave.Call(StartBatch);
				FinishBatch(Env, Wave.Id());
				CHECK_EQ(StateOf(Wave), "done");
				CHECK_EQ(StateOf(Part), "done");
				const FRecordset Rest = Env["stock.picking"].Browse({Open});
				CHECK_EQ(StateOf(Rest), "assigned");
				CHECK(AskedAndHeld(Rest, World.Desk) == FPair(2, 2) && AskedAndHeld(Rest, World.Product) == FPair(1, 1));

				Send(LinesOf(Env, {Open})); // the rest, whole
				CHECK(Joined() != Open);
			});
		});

		Run("stock wave: lines leave the batch they were in, a round under way takes more, and waves are merged with waves alone", []
		{
			const FBatchWorld World;
			const st_id One = World.Ready({{World.Product, 1}, {World.Desk, 1}});
			const st_id Two = World.Ready({{World.Product, 1}});
			const st_id Three = World.Ready({{World.Product, 1}});
			const st_id Batch = FBatchWorld::Batch({One, Two}, false);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Wave = Send(Of(LinesOf(Env, {One, Two}), "product_id", World.Product));
				CHECK_EQ(Wave.Get("picking_count").AsInt(), 2);
				CHECK_EQ(Env["stock.picking.batch"].Browse({Batch}).Get("picking_count").AsInt(), 1);
				CHECK(RefusalOf([&]
				{ Env["stock.picking.batch"].Browse({Batch, Wave.Id()}).Call(MergeBatches); })
				          .starts_with("Waves are merged with waves"));
				Wave.Call(StartBatch);
				Send(LinesOf(Env, {Three}), Wave.Id());
				CHECK(Env["stock.picking"].Browse({Three}).Get("being_picked").AsBool());
			});
		});

		Run("stock wave: only goods held for open transfers of one operation go, and nobody's another company's", []
		{
			const FBatchWorld World;
			const st_id Ready = World.Ready({{World.Product, 1}});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Lines = LinesOf(Env, {Ready});
				const FRecordset Coming = Env["stock.move"].Browse({World.MakeMove(Env, World.Vendors, World.Shelf, World.Receipts, 1)});
				Coming.Call(Stock::ConfirmMoves);
				CHECK_ERROR("all of one operation type", (Lines | Coming.Related("move_line_ids")).Call(OpenWave));
				const FRecordset Window = Env["stock.add.to.wave"].Browse({Lines.Call(OpenWave).Get("res_id").AsInt()});
				Env["stock.picking"].Browse({Ready}).Call(Stock::ValidateTransfer);
				CHECK_ERROR("Only goods held back", Window.Call(AddToWave)); // done while the window was open
				CHECK_ERROR("Only goods held back", Lines.Call(OpenWave));
				CHECK_ERROR("Only goods held back", Env["stock.move.line"].Call(OpenWave));
			});
		});
	}

	// How many transfers each wave has that is called so, by the words of its note.
	std::vector<std::pair<std::string, int64_t>> Waves(const FEnv& Env)
	{
		std::vector<std::pair<std::string, int64_t>> Out;
		for (const FRecordset&& Wave : Base::Search(Env["stock.picking.batch"], FDomain{{.Field = "is_wave", .OperatorCode = ST_EQ, .Value = true}}))
		{
			Out.emplace_back(Wave.Get("note").AsStr(), Wave.Get("picking_count").AsInt());
		}
		std::ranges::stable_sort(Out);
		return Out;
	}
	using FWaves = std::vector<std::pair<std::string, int64_t>>;

	void AutomaticTests()
	{
		// Odoo's test_group_only_when_auto_batch_is_enable
		Run("stock wave by itself: one for each product, over the transfers and never twice, and only while the type batches", []
		{
			const FBatchWorld World;
			World.SetType({{"wave_group_by_product", true}});
			const st_id Before = World.Ready({{World.Product, 1}});
			World.SetType({{"auto_batch", true}});
			const st_id One = World.Ready({{World.Product, 1}, {World.Desk, 1}});
			const st_id Two = World.Ready({{World.Desk, 2}});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(BatchOf(Env, Before), 0);
				CHECK(Waves(Env) == FWaves({{"Desk", 2}, {"Lamp", 1}}));
				CHECK(BatchOf(Env, One) != 0); // it kept one of its two products
				const FRecordset Desks = Env["stock.picking.batch"].Browse({BatchOf(Env, Two)});
				CHECK(Desks.Mapped("picking_ids.move_ids.product_id").Ids() == std::vector<st_id>({World.Desk}));
				double Held = 0;
				for (const FRecordset&& Line : Desks.Mapped("picking_ids.move_line_ids"))
				{
					Held += Line.Get("quantity_product_uom").AsFloat();
				}
				CHECK_EQ(Held, 3.0);
			});
		});

		// Odoo's test_group_by_locations: the nearest chosen place counts, and what lies elsewhere stays out
		Run("stock wave by itself: by the nearest chosen place at or above the goods, and goods elsewhere stay on their transfer", []
		{
			const FBatchWorld World;
			st_id Under = 0;
			AsSystem([&](FEnv& Env)
			{
				Under = Base::Create(Env["stock.location"], Env.Vals({{"name", "Bin"}, {"usage", "internal"}, {"location_id", FValue::Ref(World.Near)}})).Id();
				Env.Commit();
			});
			World.Receive(3, World.Desk, Under);
			World.SetType({{"auto_batch", true}, {"wave_group_by_location", true}, {"wave_location_ids", FValue::Ids({World.Near})}});
			const st_id All = World.Ready({{World.Product, 10}, {World.Desk, 13}});
			AsSystem([&](FEnv& Env)
			{
				const FWaves Made = Waves(Env);
				CHECK_EQ(Made.size(), 1U);
				const FRecordset Wave = Base::Search(Env["stock.picking.batch"], FDomain{{.Field = "is_wave", .OperatorCode = ST_EQ, .Value = true}});
				for (const FRecordset&& Line : Wave.Mapped("picking_ids.move_line_ids"))
				{
					CHECK(Line.Related("location_id").Id() == World.Near || Line.Related("location_id").Id() == Under);
				}
				for (const FRecordset&& Line : LinesOf(Env, {All}))
				{
					CHECK(BatchOf(Env, All) == 0 ? Line.Related("location_id").Id() == World.Far : BatchOf(Env, All) == Wave.Id());
				}
			});
		});

		Run("stock wave by itself: by the chosen categories, and by the day or the week planned", []
		{
			const FBatchWorld World;
			st_id Chosen = 0;
			AsSystem([&](FEnv& Env)
			{
				Chosen = Base::Create(Env["product.category"], Env.Vals({{"name", "Light"}})).Id();
				Base::Write(Env["product.product"].Browse({World.Product}), Env.Vals({{"categ_id", FValue::Ref(Chosen)}}));
				Env.Commit();
			});
			const auto ReadyOn = [&](FDatetimeValue Day)
			{
				st_id Made = 0;
				AsSystem([&](FEnv& Env)
				{
					Made = World.MakeTransfer(Env, {{World.Product, 1}, {World.Desk, 1}});
					Base::Write(Env["stock.picking"].Browse({Made}), Env.Vals({{"scheduled_date", FValue(Day)}}));
					Env["stock.picking"].Browse({Made}).Call(ConfirmTransfer);
					Env.Commit();
				});
				return Made;
			};
			World.SetType({{"auto_batch", true}, {"wave_group_by_category", true}, {"wave_category_ids", FValue::Ids({Chosen})}, {"wave_group_by_date", true}, {"wave_date_granularity", "week"}});
			ReadyOn(FDatetimeValue::Of(2030, 1, 7, 8, 0, 0));  // a Monday
			ReadyOn(FDatetimeValue::Of(2030, 1, 13, 8, 0, 0)); // the Sunday of that week
			ReadyOn(FDatetimeValue::Of(2030, 1, 14, 8, 0, 0)); // the Monday after
			AsSystem([&](FEnv& Env)
			{ CHECK(Waves(Env) == FWaves({{"Light, week of 2030-01-07", 2}, {"Light, week of 2030-01-14", 1}})); });
			World.SetType({{"wave_group_by_category", false}, {"wave_date_granularity", "day"}});
			ReadyOn(FDatetimeValue::Of(2030, 2, 4, 8, 0, 0));
			ReadyOn(FDatetimeValue::Of(2030, 2, 4, 20, 0, 0));
			ReadyOn(FDatetimeValue::Of(2030, 2, 5, 8, 0, 0));
			AsSystem([&](FEnv& Env)
			{
				const FWaves Now = Waves(Env);
				CHECK(std::ranges::count(Now, std::pair<std::string, int64_t>("2030-02-04", 2)) == 1);
				CHECK(std::ranges::count(Now, std::pair<std::string, int64_t>("2030-02-05", 1)) == 1);
			});
		});

		Run("stock wave by itself: within the limits, never one under way, and a choice of nothing is refused", []
		{
			const FBatchWorld World;
			World.SetType({{"auto_batch", true}, {"wave_group_by_product", true}, {"batch_max_pickings", 2}});
			World.Ready({{World.Product, 1}});
			World.Ready({{World.Product, 1}});
			const st_id Third = World.Ready({{World.Product, 1}});
			AsSystem([&](FEnv& Env)
			{
				CHECK(Waves(Env) == FWaves({{"Lamp", 1}, {"Lamp", 2}}));
				Env["stock.picking.batch"].Browse({BatchOf(Env, Third)}).Call(StartBatch);
				Env.Commit();
			});
			World.Ready({{World.Product, 1}});
			AsSystem([&](FEnv& Env)
			{
				CHECK(Waves(Env) == FWaves({{"Lamp", 1}, {"Lamp", 1}, {"Lamp", 2}}));
				const FRecordset Type = Env["stock.picking.type"].Browse({World.Deliveries});
				CHECK_ERROR("Choose the product categories", Base::Write(Type, Env.Vals({{"wave_group_by_category", true}})));
				CHECK_ERROR("Choose the locations", Base::Write(Type, Env.Vals({{"wave_group_by_location", true}})));
			});
		});
	}

	void AppsStockWaveTestsEach()
	{
		AutomaticTests();
		PartTests();
		RoundTests();
	}
} // namespace

extern const FArea AppsStockWaveTests;
constinit const FArea AppsStockWaveTests("stock wave", {}, AppsStockWaveTestsEach);
