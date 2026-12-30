// The world the tests of returns, scraps and corrections start from: done transfers of the lamp, with lots and packages.
#pragma once

#include "StockEngineWorld.h"

#include <stock/StockCorrect.h>
#include <stock/StockReturn.h>
#include <stock/StockScrap.h>

namespace StockReturnWorld
{
	using namespace StockEngineWorld;

	struct FReturnWorld : FEngineWorld
	{
		st_id Dozens = 0, Admin = 0;

		FReturnWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				Dozens = Env.Ref("stock.uom_dozens").Id();
				Admin = Env.Ref("base.user_admin").Id();
			});
		}
		FReturnWorld(const FReturnWorld&) = delete;
		FReturnWorld& operator=(const FReturnWorld&) = delete;
		FReturnWorld(FReturnWorld&&) = delete;
		FReturnWorld& operator=(FReturnWorld&&) = delete;
		~FReturnWorld() = default;
		// Runs `Step` as one user and keeps it.
		static void Keep(st_id User, const std::function<void(FEnv&)>& Step)
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(User);
			FEnv Env(Handle.get());
			Step(Env);
			Env.Commit();
		}
		// A done transfer of one product: from a vendor onto the shelf, or from the shelf to a customer.
		[[nodiscard]] st_id Done(bool bReceipt, double Quantity, st_id Unit = 0) const
		{
			return DoneInLots(bReceipt, {{.Lot = 0, .Package = 0, .Quantity = Quantity}}, Unit);
		}
		struct FLotGoods
		{
			st_id Lot = 0, Package = 0;
			double Quantity = 0;
		};
		// The same with a line written for each lot and package, when one names them (in the product's unit then).
		st_id DoneInLots(bool bReceipt, const std::vector<FLotGoods>& Goods, st_id Unit = 0) const
		{
			st_id Transfer = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id From = bReceipt ? Vendors : Shelf;
				const st_id To = bReceipt ? Shelf : Customers;
				const st_id Type = bReceipt ? Receipts : Deliveries;
				Transfer = Base::Create(Env["stock.picking"], Env.Vals({{"picking_type_id", FValue::Ref(Type)}, {"location_id", FValue::Ref(From)}, {"location_dest_id", FValue::Ref(To)}, {"origin_model", "sale.order"}, {"origin_id", 77}})).Id();
				double Quantity = 0;
				for (const FLotGoods& One : Goods)
				{
					Quantity += One.Quantity;
				}
				const FRecordset Move = Env["stock.move"].Browse({MakeMove(Env, From, To, Type, Quantity, Unit)});
				Base::Write(Move, Env.Vals({{"picking_id", FValue::Ref(Transfer)}}));
				for (const FLotGoods& One : Goods)
				{
					if (One.Lot || One.Package)
					{
						const FRecordset Line = MakeLine(Env, Move, From, One.Quantity);
						Base::Write(Line, Env.Vals({{"lot_id", Ref(One.Lot)}, {"result_package_id", Ref(One.Package)}}));
					}
				}
				Env["stock.picking"].Browse({Transfer}).Call(Stock::ValidateTransfer);
				Env.Commit();
			});
			return Transfer;
		}
		// Stores the lamp another way ("lot", "serial", "untracked"): while there is none of it.
		void StoreBy(const char* How) const
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["product.product"].Browse({Product}), Env.Vals({{"store_by", How}}));
				Env.Commit();
			});
		}
		static FValue Ref(st_id Id) noexcept
		{
			return (Id != 0) ? FValue::Ref(Id) : FValue();
		}
		st_id Lot(const char* Name) const
		{
			return Make("stock.lot", {{"name", Name}, {"product_id", FValue::Ref(Product)}, {"company_id", FValue::Ref(Company)}});
		}
		// A return of the transfer being filled in, its one line at `Quantity`.
		static FRecordset Return(const FEnv& Env, st_id Transfer, double Quantity)
		{
			const FRecordset Made = Base::Create(Env["stock.return.picking"], Env.Vals({{"picking_id", FValue::Ref(Transfer)}}));
			Base::Write(Made.Related("line_ids"), Env.Vals({{"quantity", FValue(Quantity)}}));
			return Made;
		}
		// The return transfer of `Quantity`, made and, when asked, done.
		static st_id Returned(const FEnv& Env, st_id Transfer, double Quantity, bool bDone)
		{
			const FRecordset Made = Return(Env, Transfer, Quantity);
			Made.Call(Stock::CreateReturn);
			const FRecordset Back = Made.Related("new_picking_id");
			if (bDone)
			{
				Back.Call(Stock::ValidateTransfer);
			}
			return Back.Id();
		}
		// Whether every quant holds what the open lines on it hold and has what the done lines brought: the engine's promise.
		static void CheckQuantsAddUp(const FEnv& Env)
		{
			std::map<std::pair<st_id, st_id>, double> OnHand;
			std::map<std::pair<st_id, st_id>, double> Held;
			for (const FRecordset&& Line : Base::Search(Env["stock.move.line"], FDomain()))
			{
				const double Quantity = Line.Get("quantity_product_uom").AsFloat();
				const st_id Lot = Line.Related("lot_id").IsEmpty() ? 0 : Line.Related("lot_id").Id();
				if (StateOf(Line) == "done")
				{
					OnHand[{Line.Related("location_id").Id(), Lot}] -= Quantity;
					OnHand[{Line.Related("location_dest_id").Id(), Lot}] += Quantity;
				}
				Held[{Line.Related("location_id").Id(), Lot}] += Line.Get("quantity_held").AsFloat();
			}
			for (const FRecordset&& Quant : Base::Search(Env["stock.quant"], FDomain()))
			{
				const std::pair Key{Quant.Related("location_id").Id(), Quant.Related("lot_id").IsEmpty() ? 0 : Quant.Related("lot_id").Id()};
				OnHand[Key] -= Quant.Get("quantity").AsFloat();
				Held[Key] -= Quant.Get("reserved_quantity").AsFloat();
				CHECK(Quant.Get("quantity").AsFloat() > -0.00005);
				CHECK(Quant.Get("reserved_quantity").AsFloat() < Quant.Get("quantity").AsFloat() + 0.00005);
			}
			for (const auto& [Key, Left] : OnHand)
			{
				const std::string Usage(Env["stock.location"].Browse({Key.first}).Get("usage").AsStr());
				CHECK(Usage != "internal" || std::abs(Left) < 0.00005);
			}
			for (const auto& [Key, Left] : Held)
			{
				CHECK(std::abs(Left) < 0.00005);
			}
		}
	};
} // namespace StockReturnWorld
