// The world the purchase tests start from: the stock engine's warehouse with Purchase installed beside it, a vendor, and
// people who may buy, only receive, or neither.
#pragma once

#include "StockReturnWorld.h"

#include <purchase/Purchase.h>
#include <purchase/PurchasePrices.h>

namespace PurchaseWorld
{
	using namespace StockReturnWorld;

	struct FPurchaseWorld : FReturnWorld
	{
		st_id Acme = 0, Bolt = 0, SouthDock = 0;
		// Nia buys and has no role of Inventory; Sal works in Inventory and has none of Purchase; admin administers both. Eva
		// has neither.
		Server::FHeaders AsBuyer{}, AsOutsider{};

		FPurchaseWorld() noexcept(false)
		{
			std::string Why;
			if (!Install({"purchase"}, &Why))
			{
				throw FError("Purchase could not be installed: " + Why);
			}
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("purchase.group_purchase_user").Id();
				Base::Write(Env["res.users"].Browse({Nia}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Base::Write(Env["res.users"].Browse({Nia, Sal}), Env.Vals({{"company_id", FValue::Ref(Company)}}));
				Acme = Base::Create(Env["res.partner"], Env.Vals({{"name", "Acme"}})).Id();
				Bolt = Base::Create(Env["res.partner"], Env.Vals({{"name", "Bolt & Co"}})).Id();
				SouthDock = Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(South)}}).Related("in_type_id").Id(); // it came with the company
				Env.Commit();
			});
			AsBuyer = MustLogIn("nia", NiaPw);
			AsOutsider = MustLogIn("eva", EvaPw);
		}
		FPurchaseWorld(const FPurchaseWorld&) = delete;
		FPurchaseWorld& operator=(const FPurchaseWorld&) = delete;
		FPurchaseWorld(FPurchaseWorld&&) = delete;
		FPurchaseWorld& operator=(FPurchaseWorld&&) = delete;
		~FPurchaseWorld() = default;

		struct FAsked
		{
			st_id Product = 0;
			double Quantity = 0, Price = 0;
			st_id Unit = 0; // 0: the product's own
		};
		// A request to Acme, received in Hub, with a line for each product asked for.
		[[nodiscard]] FRecordset Request(const FEnv& Env, const std::vector<FAsked>& Lines) const
		{
			const FRecordset Order = Base::Create(Env["purchase.order"], Env.Vals({{"partner_id", FValue::Ref(Acme)}, {"company_id", FValue::Ref(Company)}, {"picking_type_id", FValue::Ref(Receipts)}}));
			for (const FAsked& One : Lines)
			{
				FVals Values = Env.Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", FValue::Ref(One.Product)}, {"product_qty", FValue(One.Quantity)}, {"price_unit", FValue(One.Price)}});
				if (One.Unit != 0)
				{
					Values.Set("uom_id", FValue::Ref(One.Unit));
				}
				Base::Create(Env["purchase.order.line"], Values);
			}
			return Order;
		}
		// The same, made by the buyer and kept: its id.
		[[nodiscard]] st_id KeptRequest(const std::vector<FAsked>& Lines) const
		{
			st_id Made = 0;
			Keep(Nia, [&](FEnv& Env)
			{ Made = Request(Env, Lines).Id(); });
			return Made;
		}
		// Says that a vendor charges so much for a product, with whatever else is given.
		static st_id Charges(st_id Vendor, st_id Item, double Price, FStockValues More = {})
		{
			st_id Made = 0;
			AsSystem([&](FEnv& Env)
			{
				FVals Values = Env.Vals({{"partner_id", FValue::Ref(Vendor)}, {"product_id", FValue::Ref(Item)}, {"price", FValue(Price)}});
				for (const auto& Given : More)
				{
					Values.Set(Given.first, Given.second);
				}
				Made = Base::Create(Env["product.supplierinfo"], Values).Id();
				Env.Commit();
			});
			return Made;
		}
	};

	inline FRecordset OrderIn(const FEnv& Env, st_id Id)
	{
		return Env["purchase.order"].Browse({Id});
	}
	inline FRecordset LinesOf(const FRecordset& Order)
	{
		return Order.Related("order_line");
	}
	// Calls a button of one order as whoever asks: what the server answers.
	inline FRemote Press(const Server::FHeaders& Who, const char* Button, st_id Order)
	{
		return On(Who, "purchase.order", std::string("call/") + Button, FJsonDoc{{"ids", {Order}}});
	}
	// What a form being filled in shows once one field is typed: the values that follow from it.
	inline FJsonDoc Shown(const Server::FHeaders& Who, const char* Model, const FJsonDoc& Values, const char* Field, const FJsonDoc& Context = FJsonDoc::object())
	{
		const FRemote Said = On(Who, Model, "onchange", FJsonDoc{{"values", Values}, {"field", Field}, {"context", Context}});
		CHECK_EQ(Said.Status, 200);
		return Said.Status == 200 ? Said.Body.at("value") : Said.Body;
	}
} // namespace PurchaseWorld
