// The least and the most a warehouse should have of a product: what is forecasted, what is missing, and asking for it.
#include "PurchaseNeeds.h"
#include "base/models/ir_sequence.h"
#include "purchase/PurchaseStock.h"
#include "stock/StockSteps.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <string>
#include <vector>

#include <stock/StockTasks.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Purchase"

namespace
{
	// How much of the product requests for quotation ask for that would be received in the warehouse: not on its way yet,
	// but not to be asked for twice.
	double AskedOnRequests(const FRecordset& Product, const FRecordset& Warehouse)
	{
		double Asked = 0;
		const FDomain Theirs{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}, {.Field = "order_id.picking_type_id.warehouse_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.Id())}};
		const FDomain Requested = FDomain{{.Field = "order_id.state", .OperatorCode = ST_EQ, .Value = "draft"}} || FDomain{{.Field = "order_id.state", .OperatorCode = ST_EQ, .Value = "sent"}};
		for (const FRecordset&& Line : Base::Search(Product.Env()["purchase.order.line"], Theirs && Requested))
		{
			Asked += Cast<FUnitOfMeasure>(Line.Related("uom_id")).ComputeQuantity(Line.Get("product_qty").AsFloat(), Product.Related("uom_id"), false);
		}
		return Asked;
	}
	// Has somebody look at a rule that cannot be followed, once for as long as that is not ticked off: whoever is responsible
	// for the product, or else whoever made the rule, if they may change it.
	void TellWhyNot(const FRecordset& Rule, const std::string& Why)
	{
		if (!Rule.Related("activity_ids").Filtered([&Why](const FRecordset& Planned)
		{ return Planned.Get("note").AsStr() == Why; })
		         .IsEmpty())
		{
			return;
		}
		const std::string Summary = LOCTEXT("NotReplenished", "This cannot be replenished").ToString();
		if (!Stock::GiveTask(Rule, Rule.Related("product_id").Related("responsible_id"), Summary, Why))
		{
			Stock::GiveTask(Rule, Rule.Related("create_uid"), Summary, Why);
		}
	}
	// Asks for what the rules' products lack: only where there is less than the least, or, `bToMost`, wherever there is less
	// than the most, as a person's "Order" does.
	void Ask(const FRecordset& Rules, bool bToMost)
	{
		Rules.Env().Atomic([&]
		{
			Rules.LockForChange(); // two who press at once order once: the second counts what the first asked for
			for (const FReplenishRule& Rule : Cast<FReplenishRule>(Rules))
			{
				const FRecordset Unit = Rule.Related("product_id").Related("uom_id");
				const double Missing = bToMost ? Cast<FUnitOfMeasure>(Unit).ComputeQuantity(Rule.ProductMaxQty - Rule.QtyForecast, Unit, true) : Rule.QtyToOrder.Get();
				if (Missing <= 0)
				{
					continue;
				}
				const FRecordset Price = Purchase::PriceFor(Rule.Related("product_id"), Missing, Rule.Related("company_id"));
				const double Days = Price.IsEmpty() ? 0.0 : Price.Get("delay").AsFloat();
				const FValue Place = Rule.Related("warehouse_id").Get("lot_stock_id");
				const FRecordset Need = Base::Create(Rules.Env()["stock.move"], Rules.Env().Vals({{"product_id", Rule.Get("product_id")},
				                                                                                  {"uom_id", FValue::Ref(Unit.Id())},
				                                                                                  {"product_uom_qty", FValue(Missing)},
				                                                                                  {"location_id", Place},
				                                                                                  {"location_dest_id", Place},
				                                                                                  {"warehouse_id", Rule.Get("warehouse_id")},
				                                                                                  {"company_id", Rule.Get("company_id")},
				                                                                                  {"date", FValue(Now().AddDays(Days))},
				                                                                                  {"origin", Rule.Get("name")},
				                                                                                  {"origin_model", "stock.warehouse.orderpoint"},
				                                                                                  {"origin_id", FValue(Rule.Id())}}));
				Need.Call(Stock::FulfilNeeds);
			}
		});
	}
	// Follows a rule now; what keeps it from being followed is told, and stands in the way of nothing else.
	void Follow(const FRecordset& Rule)
	{
		try
		{
			Ask(Rule, false);
		}
		catch (const FFault&)
		{
			throw;
		}
		catch (const FError& Problem)
		{
			TellWhyNot(Rule, Problem.what());
		}
	}
	bool IsWithin(const FRecordset& Place, const FRecordset& Stock)
	{
		return Base::SearchCount(Place.Browse(std::vector<st_id>{}), FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Place.Id())}, {.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Stock.Id())}}) > 0;
	}
	// Whether one of the moves is to take the rule's product out of its warehouse's stock.
	bool IsTakenFrom(const FRecordset& Rule, const FRecordset& Moves)
	{
		const FRecordset Stock = Rule.Related("warehouse_id").Related("lot_stock_id");
		return !Moves.Filtered([&](const FRecordset& Move)
		{ return Move.Get("product_id").AsInt() == Rule.Get("product_id").AsInt() && Purchase::IsOpen(Move) && IsWithin(Move.Related("location_id"), Stock) && !IsWithin(Move.Related("location_dest_id"), Stock); })
		            .IsEmpty();
	}
	// speed: one product at a time, each look adds up its quants, open moves and requests
	double ForecastOf(const FRecordset& Product, const FRecordset& Warehouse)
	{
		const FEnv System = Product.Env();
		const FContextScope There = System.WithContext({{"location", Warehouse.Get("lot_stock_id")}});
		const FRecordset Here = System["product.product"].Browse({Product.Id()});
		return Here.Get("virtual_available").AsFloat() + AskedOnRequests(Product, Warehouse);
	}
} // namespace

FValue FReplenishRule::DefaultWarehouse_Implementation()
{
	const FRecordset Company = Env().Company();
	// access: which warehouse is the first of the company the user works for, and nothing else of it
	const FRecordset First = Base::Search(Env().Sudo()["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}}.Limit(1));
	return First.IsEmpty() ? FValue() : FValue::Ref(First.Id());
}

void FReplenishRule::ComputeQuantities_Implementation()
{
	for (const FReplenishRule& Rule : *this)
	{
		// access: the figures of one product in one warehouse, for whoever may read the rule about them
		const FRecordset Read = Rule.Sudo();
		const FRecordset Product = Read.Related("product_id");
		const FRecordset Warehouse = Read.Related("warehouse_id");
		if (Product.IsEmpty() || Warehouse.IsEmpty())
		{
			Rule.QtyForecast = 0.0;
			Rule.QtyToOrder = 0.0;
			Rule.Set("vendor_id", FValue());
			continue;
		}
		const double Forecast = ForecastOf(Product, Warehouse);
		const double Missing = Forecast < Rule.ProductMinQty ? Rule.ProductMaxQty - Forecast : 0.0;
		const FRecordset Unit = Product.Related("uom_id");
		Rule.QtyForecast = Forecast;
		Rule.QtyToOrder = Cast<FUnitOfMeasure>(Unit).ComputeQuantity(Missing, Unit, true);
		Rule.VendorId = Purchase::PriceFor(Product, Rule.QtyToOrder, Warehouse.Related("company_id")).Related("partner_id");
	}
}

void FReplenishRule::CheckLimits_Implementation()
{
	for (const FReplenishRule& Rule : *this)
	{
		if (Rule.ProductMaxQty < Rule.ProductMinQty)
		{
			throw FValidationError(LOCTEXT("MostBelowLeast", "The most to have in stock cannot be less than the least."));
		}
	}
}

void FReplenishRule::CheckProduct_Implementation()
{
	for (const FRecordset& Rule : *this)
	{
		const FRecordset Product = Rule.Sudo().Related("product_id");
		if (Product.Get("type").AsStr() != "consu" || !Product.Get("is_storable").AsBool())
		{
			throw FValidationError(FLocText::Format(LOCTEXT("NotKept", "{0} is not tracked in stock, so nobody knows when it runs low."), std::string(Product.Get("name").AsStr())));
		}
	}
}

FRecordset FReplenishRule::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	Vals.Set("name", FIrSequence::Next(Env(), "stock.orderpoint"));
	return Super(Vals);
}

bool FReplenishRule::ActionReplenish_Implementation()
{
	CheckAccess(EPerm::Write);
	Ask(Sudo(), true); // access: needs of the warehouses of rules the user may change, answered as the system; what is bought is a draft
	return true;
}

void Purchase::ReplenishAfter(const FRecordset& Moves)
{
	const FRecordset Read = Moves.Sudo().Exists();                     // one that was bought for is a line of an order now
	if (Read.IsEmpty() || Read.Env().Context("replenishing").AsBool()) // what one warehouse sends another for a rule is that warehouse's to look at every day: two that supply each other would go on for ever
	{
		return;
	}
	const FRecordset Rules = Base::Search(Read.Env()["stock.warehouse.orderpoint"], FDomain{{.Field = "trigger", .OperatorCode = ST_EQ, .Value = "auto"}, {.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Read.Mapped("product_id"))}});
	const FContextScope Replenishing = Read.Env().WithContext({{"replenishing", true}});
	for (const FRecordset&& Rule : Rules)
	{
		// review: a rule, and then a draft order, are kept after the moves here, and a purchase order before them elsewhere
		if (IsTakenFrom(Rule, Read) && Rule.Get("qty_to_order").AsFloat() > 0.0)
		{
			Follow(Rule);
		}
	}
}

void FReplenishRule::CronReplenish_Implementation()
{
	const FRecordset All = Base::Search(Sudo(), FDomain{{.Field = "trigger", .OperatorCode = ST_EQ, .Value = "auto"}, {.Field = "product_id.active", .OperatorCode = ST_EQ, .Value = true}});
	for (const FRecordset&& Rule : All)
	{
		Follow(Rule);
		Env().Commit(); // the orders of this one are let go of before the next
	}
}

#undef LOCTEXT_NAMESPACE
