// Making one request of several to the same vendor, by hand, as Odoo's action_merge: which go together, and what of their
// lines becomes one.
#include "Purchase.h"
#include "PurchaseNeeds.h"
#include "PurchasePrices.h"
#include "PurchaseStock.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <stock/StockTasks.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Purchase"

namespace
{
	constexpr double SecondsOfADay = 86400;

	// The one whose deadline comes first stays, of two with the same the one made first.
	FRecordset StayingOf(const FRecordset& Orders)
	{
		FRecordset Staying = Orders[0];
		for (const FRecordset&& Order : Orders)
		{
			const double Later = Order.Get("date_order").AsDatetime() - Staying.Get("date_order").AsDatetime();
			if (Later < 0 || (Detail::IsNothing(Later) && Order.Id() < Staying.Id()))
			{
				Staying = Order;
			}
		}
		return Staying;
	}

	// Whether two lines ask for the same: product, unit, discount and place, no more than a day apart.
	bool AskAlike(const FRecordset& One, const FRecordset& Other)
	{
		for (const std::string_view Field : {"product_id", "uom_id", "location_final_id"})
		{
			if (One.Related(Field).Id() != Other.Related(Field).Id())
			{
				return false;
			}
		}
		const double Apart = One.Get("date_planned").AsDatetime() - Other.Get("date_planned").AsDatetime();
		return Detail::IsNothing(One.Get("discount").AsFloat() - Other.Get("discount").AsFloat()) && Apart <= SecondsOfADay && Apart >= -SecondsOfADay;
	}

	// The line that stays asks for what the one that goes did as well, and whatever waited for that one's goods waits for its own.
	// access: the moves are written as the system: the user may change both orders, and what waits for them stays as it is
	void TakeOver(const FRecordset& Stays, const FRecordset& Goes)
	{
		Base::Write(Stays, Stays.Env().Vals({{"product_qty", FValue(Stays.Get("product_qty").AsFloat() + Goes.Get("product_qty").AsFloat())}}));
		const FRecordset Waiting = Goes.Sudo().Related("move_dest_ids");
		Base::Write(Waiting, Waiting.Env().Vals({{"created_purchase_line_id", FValue::Ref(Stays.Id())}}));
	}

	// A line of an order that goes joins the one of the order that stays that asks for the same, at the lower price of the
	// two; where there is none it goes over as it is.
	void MoveLine(const FRecordset& Line, const FRecordset& Staying)
	{
		const FRecordset Alike = Staying.Related("order_line").Filtered([&](const FRecordset& One)
		{ return AskAlike(One, Line); });
		if (Alike.IsEmpty())
		{
			Purchase::GiveLineTo(Line, Staying);
			return;
		}
		const FRecordset First = Alike[0];
		for (const FRecordset&& Double : Alike - First)
		{
			TakeOver(First, Double);
			Base::Unlink(Double);
		}
		TakeOver(First, Line);
		if (Line.Get("price_unit").AsFloat() < First.Get("price_unit").AsFloat())
		{
			Base::Write(First, First.Env().Vals({{"price_unit", Line.Get("price_unit")}, {"technical_price_unit", Line.Get("technical_price_unit")}}));
		}
	}

	std::string Joined(const std::string& Texts, std::string_view More)
	{
		return Texts.empty() || More.empty() ? Texts + std::string(More) : std::string(Texts).append(", ").append(More);
	}

	// Makes one order of these and gives it. The others are cancelled, and each says where its lines went.
	FRecordset MakeOne(const FRecordset& Orders)
	{
		const FRecordset Staying = StayingOf(Orders);
		const FRecordset Going = Orders - Staying;
		std::string Origins(Staying.Get("origin").AsStr());
		std::string References(Staying.Get("partner_ref").AsStr());
		std::string Names;
		for (const FRecordset&& Order : Going)
		{
			for (const FRecordset&& Line : Order.Related("order_line"))
			{
				MoveLine(Line, Staying);
			}
			Origins = Joined(Origins, Order.Get("origin").AsStr());
			References = Joined(References, Order.Get("partner_ref").AsStr());
			Names = Joined(Names, Order.Get("name").AsStr());
		}
		Base::Write(Staying, Staying.Env().Vals({{"origin", Staying.Env().Hold(Origins)}, {"partner_ref", Staying.Env().Hold(References)}}));
		Going.Call(Purchase::CancelOrder);
		for (const FRecordset&& Order : Going)
		{
			Stock::PostNote(Order, FLocText::Format(LOCTEXT("MergedInto", "Merged into {0}."), std::string(Staying.Get("name").AsStr())));
		}
		Stock::PostNote(Staying, FLocText::Format(LOCTEXT("MergedWith", "Merged with {0}."), Names));
		return Staying;
	}
} // namespace

// Orders that share vendor, currency, company and the receipts they come in by may become one.
std::string FPurchaseOrder::MergeTerms_Implementation()
{
	EnsureOne();
	std::string Terms;
	for (const std::string_view Field : {"partner_id", "currency_id", "company_id", "picking_type_id"})
	{
		Terms.append(std::to_string(Related(Field).Id())).append(" ");
	}
	return Terms;
}

// Every request takes on what is bought at any price, until another app says otherwise.
FRecordset FPurchaseOrder::OrdersForPrice_Implementation(int64_t /*Price*/) noexcept(false)
{
	const FRecordset& Mine = *this;
	return Mine;
}

FVals FPurchaseOrder::ActionMerge_Implementation()
{
	CheckAccess(EPerm::Write);
	FRecordset Made = FRecordset::Browse({});
	Env().Atomic([&]
	{
		Sudo().LockForChange(); // access: kept to this work alone, once the user may change them
		std::map<std::string, std::vector<st_id>> Groups;
		uint32_t Requests = 0;
		for (const FRecordset& Order : *this)
		{
			const std::string_view Stage = Order.Get("state").AsStr();
			if (Stage == "draft" || Stage == "sent")
			{
				Groups[std::string(Order.Call(Purchase::MergeTerms))].push_back(Order.Id());
				++Requests;
			}
		}
		if (Requests < 2)
		{
			throw FError(LOCTEXT("MergeTwo", "Choose at least two requests for quotation to merge. Confirmed and cancelled orders stay as they are."));
		}
		for (const auto& [Terms, Ids] : Groups)
		{
			if (Ids.size() > 1)
			{
				const FRecordset Orders = Env()["purchase.order"].Browse(Ids);
				if (const FRecordset Came = Purchase::DoneMovesOf(Orders.Sudo().Mapped("order_line")); !Came.IsEmpty()) // access: whether anything came is all that is told
				{
					throw FError(FLocText::Format(LOCTEXT("MergeAfterGoods", "Goods were received for {0}: it is not merged."), std::string(Came[0].Related("purchase_line_id").Related("order_id").Get("name").AsStr())));
				}
				Made = Made | MakeOne(Orders);
			}
		}
		if (Made.IsEmpty())
		{
			throw FError(LOCTEXT("MergeAlike", "These requests differ in their vendor, currency, company or place of delivery: only those that share all four are merged."));
		}
	});
	if (Made.Num() == 1)
	{
		return Env().Vals({{"type", "ir.actions.act_window"}, {"res_model", "purchase.order"}, {"res_id", FValue(Made.Id())}, {"view_mode", "form"}});
	}
	return Env().Vals({{"type", "ir.actions.act_window"}, {"id", FValue(Env().Ref("purchase.action_purchase_rfq").Id())}, {"res_ids", FValue::Ids(Made)}});
}

#undef LOCTEXT_NAMESPACE
