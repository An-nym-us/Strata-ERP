// What a request takes over from the agreement it is made of: vendor, currency, day, place of delivery and lines; which of
// the vendors' prices hold for it; and what replenishment buys at an agreed price.
#include "PurchaseAgreement.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <purchase/Purchase.h>
#include <stock/StockTasks.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "PurchaseAgreement"

namespace
{
	FRecordset AgreementNamed(const FEnv& Env, const FValue& Id)
	{
		return Env["purchase.requisition"].Browse(Id.IsNull() ? std::vector<st_id>{} : std::vector<st_id>{Id.AsInt()});
	}
	std::string RecordName(const FRecordset& Record)
	{
		return std::string(Record.Get("name").AsStr());
	}
	// Whether an order can still be given another agreement.
	bool IsPlaced(const FRecordset& Order)
	{
		const std::string_view State = Order.Get("state").AsStr();
		return State != "draft" && State != "sent" && State != "to approve";
	}
	void RequireOpen(const FRecordset& Agreement)
	{
		if (Agreement.Get("state").AsStr() != "confirmed")
		{
			throw FError(FLocText::Format(LOCTEXT("NotOpen", "{0} is not confirmed: requests are made of confirmed agreements only."), RecordName(Agreement)));
		}
	}
	// Of these prices those of the agreement, or where it has none those of no agreement at all.
	FRecordset HoldingFor(const FRecordset& Prices, st_id Agreement)
	{
		const FRecordset Agreed = Prices.Filtered([Agreement](const FRecordset& Price)
		{ return Price.Related("purchase_requisition_id").Id() == Agreement; });
		return !Agreed.IsEmpty() ? Agreed : Prices.Filtered([](const FRecordset& Price)
		{ return Price.Related("purchase_requisition_id").IsEmpty(); });
	}
	// Until when a request made now of the agreement is to become an order: not before the agreement begins.
	FDatetimeValue DeadlineOf(const FRecordset& Agreement)
	{
		const FValue Begins = Agreement.Get("date_start");
		return Begins.IsNull() ? Now() : std::max(Now(), FDatetimeValue{NumberAs<int64_t>(Begins.AsDate() - FDateValue::Of(1970, 1, 1)) * 86400000000});
	}
	// The agreement's line for what a line of a request asks for, one in the same unit first; none when it is about other things.
	FRecordset AgreedFor(const FRecordset& Line, const FRecordset& Agreement)
	{
		const FRecordset Agreed = Agreement.Related("line_ids").Filtered([&](const FRecordset& One)
		{ return One.Related("product_id").Id() == Line.Related("product_id").Id(); });
		const FRecordset SameUnit = Agreed.Filtered([&](const FRecordset& One)
		{ return One.Related("uom_id").Id() == Line.Related("uom_id").Id(); });
		return SameUnit.IsEmpty() ? Agreed : SameUnit;
	}
	// Lines that stood on a request before it was given an agreement cost what was agreed on, but for those somebody typed a
	// price for.
	void PriceAsAgreed(const FRecordset& Order, const FRecordset& Agreement)
	{
		for (const FRecordset&& Line : Order.Related("order_line"))
		{
			const FRecordset Agreed = AgreedFor(Line, Agreement);
			if (Agreed.IsEmpty() || std::abs(Line.Get("price_unit").AsFloat() - Line.Get("technical_price_unit").AsFloat()) > 0.00005)
			{
				continue;
			}
			const FValue Price(Agreed[0].Get("price_unit").AsFloat() * Line.Related("uom_id").Get("factor").AsFloat() / Agreed[0].Related("uom_id").Get("factor").AsFloat());
			Base::Write(Line, Line.Env().Vals({{"price_unit", Price}, {"technical_price_unit", Price}, {"discount", FValue(0.0)}}));
		}
	}
	// The agreement's products a request does not ask for yet: as many as a template says; of a blanket order none until
	// somebody types how many.
	void AddLines(const FRecordset& Order, const FRecordset& Agreement)
	{
		const FRecordset There = Order.Related("order_line").Mapped("product_id");
		const bool bTemplate = Agreement.Get("requisition_type").AsStr() == "purchase_template";
		for (const FRecordset&& Agreed : Agreement.Related("line_ids"))
		{
			if (There.Contains(Agreed.Related("product_id").Id()))
			{
				continue;
			}
			FVals Values = Order.Env().Vals({{"order_id", FValue::Ref(Order.Id())}, {"product_id", Agreed.Get("product_id")}, {"uom_id", Agreed.Get("uom_id")}, {"sequence", Agreed.Get("sequence")}, {"product_qty", bTemplate ? Agreed.Get("product_qty") : FValue(0.0)}});
			if (bTemplate) // of a blanket order the vendor's price list says it
			{
				Values.Set("price_unit", Agreed.Get("price_unit"));
			}
			Base::Create(Order.Env()["purchase.order.line"], Values);
		}
	}
	// Has a request that is a draft go by the agreement it was given.
	void GoBy(const FRecordset& Order, const FRecordset& Agreement)
	{
		const std::string Origin(Order.Get("origin").AsStr());
		FVals Values = Order.Env().Vals({{"currency_id", Agreement.Get("currency_id")}, {"origin", Order.Env().Hold(Origin.empty() ? RecordName(Agreement) : Origin + ", " + RecordName(Agreement))}});
		if (!Agreement.Get("picking_type_id").IsNull())
		{
			Values.Set("picking_type_id", Agreement.Get("picking_type_id"));
		}
		Base::Write(Order, Values);
		if (Order.Get("state").AsStr() == "draft")
		{
			PriceAsAgreed(Order, Agreement);
			AddLines(Order, Agreement);
		}
		Stock::PostNote(Order, FLocText::Format(LOCTEXT("MadeOf", "This request goes by the agreement {0}."), RecordName(Agreement)));
	}
} // namespace

FVals FAgreement::ActionNewQuotation_Implementation()
{
	EnsureOne();
	RequireOpen(*this);
	if (Related("vendor_id").IsEmpty()) // a template for whoever sells it: the person chooses the vendor first
	{
		return Env().Vals({{"type", "ir.actions.act_window"}, {"res_model", "purchase.order"}, {"view_mode", "form"}, {"default_requisition_id", FValue::Ref(Id())}});
	}
	const FRecordset Made = Base::Create(Env()["purchase.order"], Env().Vals({{"requisition_id", FValue::Ref(Id())}}));
	return Env().Vals({{"type", "ir.actions.act_window"}, {"res_model", "purchase.order"}, {"res_id", FValue(Made.Id())}, {"view_mode", "form"}});
}

void FAgreementOrder::OnchangeRequisition_Implementation()
{
	for (const FAgreementOrder& Order : *this)
	{
		const FRecordset Agreement = Order.Related("requisition_id");
		if (Agreement.IsEmpty())
		{
			continue;
		}
		if (Order.Related("partner_id").IsEmpty())
		{
			Order.Set("partner_id", Agreement.Get("vendor_id"));
		}
		Order.Set("currency_id", Agreement.Get("currency_id"));
		Order.Set("date_order", FValue(DeadlineOf(Agreement)));
		if (!Agreement.Get("picking_type_id").IsNull())
		{
			Order.Set("picking_type_id", Agreement.Get("picking_type_id"));
		}
	}
}

void FAgreementOrder::CheckRequisitionVendor_Implementation()
{
	for (const FRecordset& Order : *this)
	{
		const FRecordset Vendor = Order.Sudo().Related("requisition_id").Related("vendor_id"); // access: whose agreement it is alone
		if (!Vendor.IsEmpty() && Vendor.Id() != Order.Related("partner_id").Id())
		{
			throw FError(FLocText::Format(LOCTEXT("OtherVendor", "{0} goes by an agreement with {1}, so it goes to them. Take the agreement off to ask somebody else."), RecordName(Order), RecordName(Vendor)));
		}
	}
}

FRecordset FAgreementOrder::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FRecordset Agreement = AgreementNamed(Env(), Vals.Has("requisition_id") ? Vals.Get("requisition_id") : Env().Context("default_requisition_id"));
	if (Agreement.IsEmpty())
	{
		return Super(Vals);
	}
	RequireOpen(Agreement);
	for (const std::string_view Field : {"company_id", "currency_id"}) // the vendor, the company and the currency are the agreement's
	{
		Vals.Set(Field, Agreement.Get(Field));
	}
	if (!Vals.Has("partner_id"))
	{
		Vals.Set("partner_id", Agreement.Get("vendor_id"));
	}
	if (!Vals.Has("date_order"))
	{
		Vals.Set("date_order", FValue(DeadlineOf(Agreement)));
	}
	FRecordset Made;
	Env().Atomic([&]
	{
		Made = Super(Vals);
		if (!IsSudo()) // what replenishment makes as the system asks for what is needed alone (_order_values says the rest)
		{
			GoBy(Made, Agreement);
		}
	});
	return Made;
}

bool FAgreementOrder::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (!Vals.Has("requisition_id"))
	{
		return Super(Vals);
	}
	const FRecordset Agreement = AgreementNamed(Env(), Vals.Get("requisition_id"));
	const FRecordset Other = FRecordset::Filtered([&](const FRecordset& Order)
	{ return Order.Related("requisition_id").Id() != Agreement.Id(); });
	bool bDone = false;
	Env().Atomic([&]
	{
		for (const FRecordset&& Order : Other)
		{
			if (IsPlaced(Order))
			{
				throw FError(FLocText::Format(LOCTEXT("PlacedKeeps", "{0} is no request any more: it stays with the agreement it was made of, or with none."), RecordName(Order)));
			}
		}
		if (!Agreement.IsEmpty() && !Other.IsEmpty())
		{
			RequireOpen(Agreement);
		}
		bDone = Super(Vals);
		if (!Agreement.IsEmpty())
		{
			for (const FRecordset&& Order : Other)
			{
				GoBy(Order, Agreement);
			}
		}
	});
	return bDone;
}

bool FAgreementOrder::ButtonConfirm_Implementation(FSuper Super)
{
	bool bDone = false;
	Env().Atomic([&]
	{
		CheckAccess(EPerm::Write);
		Sudo().LockForChange(); // access: kept to this work alone, once the user may change them
		for (const FRecordset& Order : *this)
		{
			const bool bWaits = !IsPlaced(Order) && !Order.Related("requisition_id").IsEmpty();
			if (bWaits && Order.Related("order_line").Filtered([](const FRecordset& Line)
			{ return std::abs(Line.Get("product_qty").AsFloat()) > Purchase::QuantityStep / 2; })
			                  .IsEmpty())
			{
				throw FError(FLocText::Format(LOCTEXT("NothingAsked", "{0} asks for nothing yet: say how many you want of at least one product before you confirm it."), RecordName(Order)));
			}
		}
		bDone = Super();
	});
	return bDone;
}

std::string FAgreementOrder::MergeTerms_Implementation(FSuper Super)
{
	const std::string Shared(Super());
	return Shared + std::to_string(Related("requisition_id").Id());
}

// What is bought at an agreed price joins the requests of that agreement alone.
FRecordset FAgreementOrder::OrdersForPrice_Implementation(FSuper Super, int64_t Price)
{
	const FRecordset Fits = Super(Price);
	const FRecordset Agreement = Env()["product.supplierinfo"].Browse({Price}).Related("purchase_requisition_id");
	return Agreement.IsEmpty() ? Fits : Fits.Filtered([&](const FRecordset& Order)
	{ return Order.Related("requisition_id").Id() == Agreement.Id(); });
}

// A request that goes by an agreement is charged what was agreed on, and never what another agreement says.
FRecordset FAgreementPrice::PricesForOrder_Implementation(FSuper Super, int64_t Order)
{
	const FRecordset Prices = Super(Order);
	const FValue Shown = Env().Context("order_requisition"); // the one a form shows, saved or not
	const st_id Agreement = Shown.IsNull() ? Env()["purchase.order"].Browse(Order == 0 ? std::vector<st_id>{} : std::vector<st_id>{Order}).Related("requisition_id").Id() : Shown.AsInt();
	return Agreement == 0 ? Prices : HoldingFor(Prices, Agreement);
}

FVals FAgreementPrice::OrderValues_Implementation(FSuper Super, FVals Values)
{
	EnsureOne();
	FVals Next = Super(Values);
	const FRecordset Agreement = Related("purchase_requisition_id");
	if (!Agreement.IsEmpty())
	{
		Next.Set("requisition_id", FValue::Ref(Agreement.Id()));
		Next.Set("partner_ref", Env().Hold(RecordName(Agreement)));
	}
	return Next;
}

#undef LOCTEXT_NAMESPACE
