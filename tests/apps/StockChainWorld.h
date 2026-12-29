// The world the tests of chains start from (StockChainTests.cpp, StockStepTests.cpp, StockPutawayTests.cpp): the engine's
// warehouse, with as many steps as a test asks for, needs answered by its rules, and the four things that always hold.
#pragma once

#include "StockEngineWorld.h"

#include <stock/StockSteps.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <tuple>

namespace StockChainWorld
{
	using namespace StockEngineWorld;

	// How a warehouse makes the steps of a delivery: each when the one before it is done, or all of them at once by rules that
	// pull, as routes made by hand may and as every warehouse did before version 1.2 of Inventory.
	enum class EDeliverySteps : uint8_t
	{
		InTurn,
		AllAtOnce
	};
	// Gives a warehouse's delivery route the rules it had before version 1.2.
	inline void PullEveryStep(const FRecordset& Warehouse)
	{
		const FEnv& Env = Warehouse.Env();
		const st_id Shelf = Warehouse.Related("lot_stock_id").Id();
		const FValue AfterPick = Warehouse.Get(Warehouse.Get("delivery_steps").AsStr() == "pick_pack_ship" ? "wh_pack_stock_loc_id" : "wh_output_stock_loc_id");
		for (const FRecordset&& Rule : Warehouse.Related("delivery_route_id").Related("rule_ids"))
		{
			Base::Write(Rule, Env.Vals({{"action", "pull"}, {"location_dest_from_rule", true}}));
			if (Rule.Related("location_src_id").Id() == Shelf)
			{
				Base::Write(Rule, Env.Vals({{"location_dest_id", AfterPick}}));
			}
		}
	}

	struct FChainWorld : FEngineWorld
	{
		st_id Input = 0, Quality = 0, Packing = 0, Door = 0, Quarantine = 0; // the warehouse's places between its steps

		explicit FChainWorld(const char* Reception = "one_step", const char* Delivery = "ship_only", EDeliverySteps Made = EDeliverySteps::InTurn) noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Hub = Env["stock.warehouse"].Browse({Warehouse});
				Base::Write(Hub, Env.Vals({{"reception_steps", Reception}, {"delivery_steps", Delivery}}));
				Input = Hub.Related("wh_input_stock_loc_id").Id();
				Quality = Hub.Related("wh_qc_stock_loc_id").Id();
				Packing = Hub.Related("wh_pack_stock_loc_id").Id();
				Door = Hub.Related("wh_output_stock_loc_id").Id();
				Quarantine = Hub.Related("wh_reject_stock_loc_id").Id();
				if (Made == EDeliverySteps::AllAtOnce)
				{
					PullEveryStep(Hub);
				}
				Env.Commit();
			});
		}
		FChainWorld(const FChainWorld&) = delete;
		FChainWorld& operator=(const FChainWorld&) = delete;
		FChainWorld(FChainWorld&&) = delete;
		FChainWorld& operator=(FChainWorld&&) = delete;
		~FChainWorld() = default;
		// A need of `Quantity` of a product (the lamp when none) at a place (the customers when none), of a document.
		[[nodiscard]] st_id MakeNeed(const FEnv& Env, double Quantity, st_id Item = 0, st_id Place = 0, int64_t Document = 1) const
		{
			const st_id Where = (Place != 0) ? Place : Customers;
			const st_id Made = MakeMove(Env, Where, Where, 0, Quantity, 0, Item);
			Base::Write(Env["stock.move"].Browse({Made}), Env.Vals({{"warehouse_id", FValue::Ref(Warehouse)}, {"origin", "SO" + std::to_string(Document)}, {"origin_model", "sale.order"}, {"origin_id", FValue(Document)}}));
			return Made;
		}
		// The chain that brings a need, answered: its moves from the first to the one that hands it over.
		[[nodiscard]] static std::vector<st_id> Answer(const FEnv& Env, st_id Need)
		{
			Env["stock.move"].Browse({Need}).Call(Stock::FulfilNeeds);
			return ChainTo(Env, Need);
		}
		static std::vector<st_id> ChainTo(const FEnv& Env, st_id Last)
		{
			std::vector<st_id> Chain{Last};
			for (FRecordset Before = Env["stock.move"].Browse({Last}).Related("move_orig_ids"); !Before.IsEmpty(); Before = Before.Related("move_orig_ids"))
			{
				CHECK_EQ(Before.Ids().size(), size_t(1));
				Chain.insert(Chain.begin(), Before.Ids().front());
			}
			return Chain;
		}
		// A receipt of the lamp from the vendors to where the warehouse receives, confirmed: its move.
		[[nodiscard]] st_id Announce(const FEnv& Env, double Quantity) const
		{
			const FRecordset Type = Env["stock.picking.type"].Browse({Receipts});
			const FRecordset Move = Env["stock.move"].Browse({MakeMove(Env, Vendors, Type.Related("default_location_dest_id").Id(), Receipts, Quantity)});
			Move.Call(Stock::ConfirmMoves);
			return Move.Id();
		}
		// A route of the warehouse, tried before its own ones, with rules: from, to, operation, supply method.
		void AddRoute(const FEnv& Env, const std::vector<std::tuple<st_id, st_id, st_id, const char*>>& Rules, const char* Action = "pull") const
		{
			const st_id Route = Base::Create(Env["stock.route"], Env.Vals({{"name", "Tried first"}, {"sequence", 1}, {"warehouse_selectable", true}, {"company_id", FValue::Ref(Company)}, {"warehouse_ids", FValue::Ids(&Warehouse, 1)}})).Id();
			for (const auto& [From, To, Operation, Procure] : Rules)
			{
				Base::Create(Env["stock.rule"], Env.Vals({{"name", std::string("Rule ") + std::to_string(From) + "-" + std::to_string(To)}, {"action", Action}, {"procure_method", Procure}, {"location_src_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(To)}, {"picking_type_id", FValue::Ref(Operation)}, {"route_id", FValue::Ref(Route)}, {"company_id", FValue::Ref(Company)}}));
			}
		}
	};

	inline FRecordset MoveOf(const FEnv& Env, st_id Id)
	{
		return Env["stock.move"].Browse({Id});
	}
	inline FRecordset TransferOf(const FEnv& Env, st_id Move)
	{
		return MoveOf(Env, Move).Related("picking_id");
	}
	inline bool IsNear(double Left, double Right) noexcept
	{
		return std::abs(Left - Right) < 1e-6;
	}
	inline double NumberOf(const FRecordset& One, std::string_view Field)
	{
		return One.Get(Field).AsFloat();
	}
	// The state of each move, joined by a space.
	inline std::string StatesOf(const FEnv& Env, const std::vector<st_id>& Moves)
	{
		std::string All;
		for (const st_id Move : Moves)
		{
			All += (All.empty() ? "" : " ") + StateOf(MoveOf(Env, Move));
		}
		return All;
	}
	// Validates a transfer as who does the step would: what has to be packed goes into a new package, and what comes in one
	// goes on in it.
	inline void ValidatePacked(const FEnv& Env, const FRecordset& Transfer)
	{
		const bool bPacks = Transfer.Related("picking_type_id").Get("package_required").AsBool();
		for (const FRecordset&& Line : Transfer.Mapped("move_ids").Mapped("move_line_ids"))
		{
			if (StateOf(Line) != "done" && Line.Get("result_package_id").IsNull() && (bPacks || !Line.Get("package_id").IsNull()))
			{
				const st_id Package = bPacks ? Base::Create(Env["stock.package"], Env.Vals({{"name", "BOX"}})).Id() : Line.Related("package_id").Id();
				Base::Write(Line, Env.Vals({{"result_package_id", FValue::Ref(Package)}}));
			}
		}
		Transfer.Call(Stock::ValidateTransfer);
	}
	// Says that `Quantity` of the move is picked, and validates its transfer: what is not there goes to a backorder.
	inline void DoSome(const FEnv& Env, st_id Move, double Quantity)
	{
		Base::Write(MoveOf(Env, Move), Env.Vals({{"quantity", FValue(Quantity)}}));
		Base::Write(MoveOf(Env, Move).Related("move_line_ids"), Env.Vals({{"picked", true}}));
		ValidatePacked(Env, TransferOf(Env, Move));
	}

	// What holds after every step of the engine, for all stock there is: nothing on hand below zero, nothing held beyond
	// it, what is on hand is what done lines brought less what they took, and what is held is what open lines hold.
	inline void CheckStockHolds(const FEnv& Env)
	{
		using FKey = std::array<st_id, 5>;
		const auto KeyOf = [](const FRecordset& One, const char* Place, const char* Package)
		{ return FKey{{One.Related("product_id").Id(), One.Related(Place).Id(), One.Related("lot_id").Id(), One.Related(Package).Id(), One.Related("owner_id").Id()}}; };
		const auto IsKept = [](const FRecordset& Line, const char* Place)
		{ const std::string Usage(Line.Related(Place).Get("usage").AsStr()); return Usage == "internal" || Usage == "transit"; };
		std::map<FKey, double> OnHand;
		std::map<FKey, double> Held;
		for (const FRecordset&& Line : Base::Search(Env["stock.move.line"], FDomain()))
		{
			const double Moved = NumberOf(Line, "quantity_product_uom");
			if (StateOf(Line) == "done")
			{
				OnHand[KeyOf(Line, "location_id", "package_id")] -= IsKept(Line, "location_id") ? Moved : 0;
				OnHand[KeyOf(Line, "location_dest_id", "result_package_id")] += IsKept(Line, "location_dest_id") ? Moved : 0;
			}
			else
			{
				Held[KeyOf(Line, "location_id", "package_id")] += NumberOf(Line, "quantity_held");
			}
		}
		for (const FRecordset&& Quant : Base::Search(Env["stock.quant"], FDomain()))
		{
			const FKey Key = KeyOf(Quant, "location_id", "package_id");
			const double Has = NumberOf(Quant, "quantity");
			const double Holds = NumberOf(Quant, "reserved_quantity");
			if (Quant.Related("location_id").Get("usage").AsStr() == "internal")
			{
				CHECK(Has > -1e-6 && Holds < Has + 1e-6);
			}
			CHECK(IsNear(Has, OnHand[Key]));
			CHECK(IsNear(Holds, Held[Key]));
			OnHand.erase(Key);
			Held.erase(Key);
		}
		for (const auto& Left : {OnHand, Held}) // what no quant says
		{
			for (const auto& [Key, Quantity] : Left)
			{
				CHECK(IsNear(Quantity, 0));
			}
		}
	}
} // namespace StockChainWorld
