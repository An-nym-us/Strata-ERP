// The world the tests of sales and their deliveries start from (SaleLineTests.cpp, SaleDeliveryTests.cpp): the stock engine's
// warehouse with as many steps as a test asks for, and a customer who may buy. Sam sells and has no role in Inventory.
#pragma once

#include "StockChainWorld.h"

#include <sale/Sale.h>
#include <sale/SaleDelivery.h>

#include <stock/StockCorrect.h>
#include <stock/StockReturn.h>

namespace SaleStockWorld
{
	using namespace StockChainWorld;

	struct FSaleWorld : FChainWorld
	{
		static constexpr const char* SamPassword = "sam's own password";
		st_id Dozens = 0, Admin = 0;
		Strata::Server::FHeaders AsSam{};

		explicit FSaleWorld(const char* Delivery = "ship_only") noexcept(false)
			: FChainWorld("one_step", Delivery)
		{
			AsSystem([&](FEnv& Env)
			{
				Dozens = Env.Ref("stock.uom_dozens").Id();
				Admin = Env.Ref("base.user_admin").Id();
				Base::Write(Env["product.product"].Browse({Product}), Env.Vals({{"list_price", 2.5}}));
				Base::Write(Env["res.users"].Browse({Sam}), Env.Vals({{"password", SamPassword}, {"must_change_password", false}}));
				Env.Commit();
			});
			AsSam = MustLogIn("sam", SamPassword);
		}
		FSaleWorld(const FSaleWorld&) = delete;
		FSaleWorld& operator=(const FSaleWorld&) = delete;
		FSaleWorld(FSaleWorld&&) = delete;
		FSaleWorld& operator=(FSaleWorld&&) = delete;
		~FSaleWorld() = default;

		// Runs `Step` as one user and keeps it.
		static void Keep(st_id User, const std::function<void(FEnv&)>& Step)
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(User);
			FEnv Env(Handle.get());
			Step(Env);
			Env.Commit();
		}
		// An order of the world's customer, a draft, sold by Sam.
		[[nodiscard]] FRecordset MakeOrder(const FEnv& Env) const
		{
			return Base::Create(Env["sale.order"], Env.Vals({{"partner_id", FValue::Ref(Partner)}, {"user_id", FValue::Ref(Sam)}}));
		}
		// A line of so much of a product (the lamp when none), in a unit (the product's own when none).
		FRecordset AddLine(const FRecordset& Order, double Quantity, st_id Item = 0, st_id Unit = 0) const
		{
			FVals Values = Order.Env().Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref((Item != 0) ? Item : Product)}, {"product_uom_qty", FValue(Quantity)}});
			if (Unit != 0)
			{
				Values.Set("product_uom_id", FValue::Ref(Unit));
			}
			return Base::Create(Order.Env()["sale.order.line"], Values);
		}
		// A confirmed order of one line, made by the system.
		[[nodiscard]] st_id Sold(double Quantity, st_id Unit = 0) const
		{
			st_id Made = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Order = MakeOrder(Env);
				AddLine(Order, Quantity, 0, Unit);
				Sale::Confirm(Order);
				Made = Order.Id();
				Env.Commit();
			});
			return Made;
		}
	};

	inline FRecordset OrderOf(const FEnv& Env, st_id Id)
	{
		return Env["sale.order"].Browse({Id});
	}
	// The order's transfers that are neither done nor cancelled.
	inline FRecordset OpenTransfers(const FRecordset& Order)
	{
		return Order.Sudo().Related("picking_ids").Filtered([](const FRecordset& Transfer)
		{ const std::string State = StateOf(Transfer); return State != "done" && State != "cancel"; });
	}
	// How much the open moves of the order's transfers of a kind ("outgoing", "internal") ask for.
	inline double OpenDemand(const FRecordset& Order, std::string_view Kind = "outgoing")
	{
		double Sum = 0;
		for (const FRecordset&& Transfer : OpenTransfers(Order))
		{
			for (const FRecordset&& Move : Transfer.Related("move_ids"))
			{
				const std::string State = StateOf(Move);
				Sum += Transfer.Related("picking_type_id").Get("code").AsStr() == Kind && State != "done" && State != "cancel" ? NumberOf(Move, "product_qty") : 0.0;
			}
		}
		return Sum;
	}
	inline std::string DeliveryStatusOf(const FRecordset& Order)
	{
		return std::string(Order.Get(Sale::DeliveryStatus));
	}
	// Does so much of the order's one open transfer of a kind, and leaves the rest to a backorder.
	inline void Do(const FRecordset& Order, double Quantity, std::string_view Kind = "outgoing")
	{
		const FRecordset Transfer = OpenTransfers(Order).Filtered([&](const FRecordset& One)
		{ return One.Related("picking_type_id").Get("code").AsStr() == Kind; });
		CHECK_EQ(Transfer.Num(), 1U);
		DoSome(Transfer.Env(), Transfer.Related("move_ids").Id(), Quantity);
	}
} // namespace SaleStockWorld
