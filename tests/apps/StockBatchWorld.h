// The world the batch picking tests start from (StockBatchTests.cpp, StockBatchMakeTests.cpp): lamps and desks on two
// shelves, transfers ready to be picked, and batches of them.
#pragma once

#include "StockEngineWorld.h"

namespace StockBatchWorld
{
	using namespace StockEngineWorld;

	inline constexpr TMethod<std::string_view()> PutInBatch{"action_put_in_batch"}, MakeBatches{"action_make_batches"};
	inline constexpr TMethod<std::string_view()> StartBatch{"action_start"}, MergeBatches{"action_merge"};
	inline constexpr TMethod<FVals()> ValidateBatch{"action_done"}, WithBackorders{"process"}, WithoutBackorders{"process_cancel_backorder"};
	inline constexpr TMethod<bool()> CallOff{"action_call_off"}, PickAll{"action_pick_all"}, PickNone{"action_pick_none"}, ConfirmTransfer{"action_confirm"}, CancelTransfer{"action_cancel"};

	struct FBatchWorld : FEngineWorld
	{
		st_id Near = 0, Far = 0; // two shelves: the far one comes later on the walk, though its name comes first

		// Ten lamps on the near shelf and ten desks on the far one.
		FBatchWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				Near = MakePlace(Env, "Shelf Z");
				Far = MakePlace(Env, "Shelf A");
				Base::Write(Env["stock.location"].Browse({Near}), Env.Vals({{"sequence", FValue(1)}}));
				Base::Write(Env["stock.location"].Browse({Far}), Env.Vals({{"sequence", FValue(2)}}));
				Env.Commit();
			});
			Receive(10, Product, Near);
			Receive(10, Desk, Far);
			SwitchBatching(true);
		}
		FBatchWorld(const FBatchWorld&) = delete;
		FBatchWorld& operator=(const FBatchWorld&) = delete;
		FBatchWorld(FBatchWorld&&) = delete;
		FBatchWorld& operator=(FBatchWorld&&) = delete;
		~FBatchWorld() = default;
		// The switch of the whole feature, on the settings' screen.
		void SwitchBatching(bool bOn) const
		{
			SwitchParts({{"group_stock_picking_batch", bOn}});
		}
		// A confirmed delivery of these products, ready when there is stock, committed.
		st_id Ready(std::initializer_list<std::pair<st_id, double>> Lines) const
		{
			st_id Made = 0;
			AsSystem([&](FEnv& Env)
			{
				Made = MakeTransfer(Env, Lines);
				Env["stock.picking"].Browse({Made}).Call(ConfirmTransfer);
				Env.Commit();
			});
			return Made;
		}
		// The transfers in one new batch, started when asked, committed.
		static st_id Batch(const std::vector<st_id>& Transfers, bool bStarted = true)
		{
			st_id Made = 0;
			AsSystem([&](FEnv& Env)
			{
				Env["stock.picking"].Browse(Transfers).Call(PutInBatch);
				Made = Env["stock.picking"].Browse({Transfers.front()}).Related("batch_id").Id();
				if (bStarted)
				{
					Env["stock.picking.batch"].Browse({Made}).Call(StartBatch);
				}
				Env.Commit();
			});
			return Made;
		}
		void SetType(FStockValues Values) const
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["stock.picking.type"].Browse({Deliveries}), Env.Vals(Values));
				Env.Commit();
			});
		}
	};

	// The picker's lines of a batch, in walking order.
	inline FRecordset RowsOf(const FEnv& Env, st_id Batch)
	{
		return Base::Search(Env["stock.picking.batch.line"], FDomain{{.Field = "batch_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Batch)}});
	}
	inline FRecordset RowOf(const FEnv& Env, st_id Batch, st_id Item)
	{
		return RowsOf(Env, Batch).Filtered([Item](const FRecordset& Row)
		{ return Row.Related("product_id").Id() == Item; });
	}
	// The window a validation answered with; none when it answered with nothing.
	inline FRecordset WindowOf(const FEnv& Env, const FVals& Said)
	{
		return Env["stock.backorder.confirmation"].Browse(Said.Has("res_id") ? std::vector<st_id>{Said.Get("res_id").AsInt()} : std::vector<st_id>{});
	}
	// Finishes the round as its button does and gives what that said, "" when all went as asked. When it asks first, it is
	// answered: with a backorder for every rest, or as `Answer` says.
	inline std::string FinishBatch(const FEnv& Env, st_id Batch, const TMethod<FVals()>& Answer = WithBackorders)
	{
		FRecordset Window = WindowOf(Env, Env["stock.picking.batch"].Browse({Batch}).Call(ValidateBatch));
		if (!Window.IsEmpty() && Window.Get("told").IsNull())
		{
			Window = WindowOf(Env, Window.Call(Answer));
		}
		return Window.IsEmpty() ? std::string() : std::string(Window.Get("told").AsStr());
	}
	inline void Pick(const FEnv& Env, const FRecordset& Row, double Quantity)
	{
		Base::Write(Row, Env.Vals({{"quantity_picked", FValue(Quantity)}}));
	}
	// What is held back for a transfer, picked and not.
	inline std::pair<double, double> HeldFor(const FEnv& Env, st_id Transfer)
	{
		double Picked = 0;
		double Rest = 0;
		for (const FRecordset&& Line : Base::Search(Env["stock.move.line"], FDomain{{.Field = "picking_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Transfer)}}))
		{
			(Line.Get("picked").AsBool() ? Picked : Rest) += Line.Get("quantity_product_uom").AsFloat();
		}
		return {Picked, Rest};
	}
	inline st_id BatchOf(const FEnv& Env, st_id Transfer)
	{
		return Env["stock.picking"].Browse({Transfer}).Related("batch_id").Ids().empty() ? 0 : Env["stock.picking"].Browse({Transfer}).Related("batch_id").Id();
	}
	inline std::string TextIn(const FRecordset& One, const char* Field)
	{
		return std::string(One.Get(Field).AsStr());
	}
} // namespace StockBatchWorld
