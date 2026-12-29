// What becomes of a purchase order: its number, its totals, the buttons that take it from a request to a confirmed, locked
// or cancelled order, and what may still be changed in each state.
#include "PurchasePrices.h"
#include "PurchaseStock.h"
#include "base/models/ir_sequence.h"
#include "purchase/Purchase.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Purchase"

namespace
{
	std::string StateOf(const FRecordset& Order)
	{
		return std::string(Order.Get("state").AsStr());
	}
	FRecordset InState(const FRecordset& Orders, std::initializer_list<std::string_view> States)
	{
		return Orders.Filtered([&](const FRecordset& Order)
		{
			const std::string State = StateOf(Order);
			return std::ranges::find(States, State) != States.end();
		});
	}
	void RefuseIn(const FRecordset& Orders, std::initializer_list<std::string_view> States, const FLocText& Words)
	{
		const FRecordset Refused = InState(Orders, States);
		if (!Refused.IsEmpty())
		{
			throw FError(FLocText::Format(Words, std::string(Refused[0].Get("name").AsStr())));
		}
	}

	// Runs a button's step once the user may change the orders and they are kept to this work, read as they are then.
	void OnKeptOrders(const FRecordset& Orders, const std::function<void()>& Step)
	{
		Orders.CheckAccess(EPerm::Write);
		Orders.Env().Atomic([&]
		{
			Orders.Sudo().LockForChange();
			Step();
		});
	}

	// The receipts of a company's first warehouse; none when it has no warehouse.
	FValue ReceiptTypeOf(const FRecordset& Company)
	{
		// access: the operation type alone, which the user may read; which warehouse is the first is nothing they choose
		const FRecordset Warehouse = Base::Search(Company.Env().Sudo()["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company.Id())}}.Limit(1));
		return Warehouse.IsEmpty() ? FValue() : Warehouse.Get("in_type_id");
	}

	// Orders given to another company with no word about where they are delivered, which is not that company's: they go to its
	// first warehouse, as in the form. The others keep the place they have.
	FRecordset LeavingDock(const FRecordset& Orders, const FVals& Vals)
	{
		const FValue Company = Vals.Get("company_id");
		if (Company.IsNull() || Vals.Has("picking_type_id"))
		{
			return Orders.Browse({});
		}
		return Orders.Filtered([&](const FRecordset& Order)
		{ return Order.Sudo().Related("picking_type_id").Related("company_id").Id() != Company.AsInt(); }); // access: whose it is alone
	}

	// A day given to the order is every line's; the open receipts of a placed one follow.
	void ExpectAllOn(const FRecordset& Lines, const FVals& Vals)
	{
		if (!Vals.Get("date_planned").IsNull())
		{
			Base::Write(Lines, Lines.Env().Vals({{"date_planned", Vals.Get("date_planned")}, {"technical_date_planned", FValue()}}));
		}
	}

	// Whether the company of the order locks what is confirmed.
	bool LocksConfirmed(const FRecordset& Order)
	{
		const FEnv Env = Order.Env();
		const FContextScope OfCompany = Env.WithCompany(Order.Related("company_id"));
		return Env.Setting("po_lock").AsStr() == "lock";
	}
} // namespace

bool Purchase::IsRequest(const FRecordset& Order)
{
	return !InState(Order, {"draft", "sent"}).IsEmpty();
}
bool Purchase::IsPlaced(const FRecordset& Order)
{
	return !InState(Order, {"purchase", "locked"}).IsEmpty();
}

FValue FPurchaseOrder::DefaultReceiptType_Implementation()
{
	return ReceiptTypeOf(Env().Company());
}

void FPurchaseOrder::ComputeAmount_Implementation()
{
	for (const FPurchaseOrder& Order : *this)
	{
		Order.AmountUntaxed = Order.OrderLine.Sum("price_subtotal");
	}
}

void FPurchaseOrder::ComputeDatePlanned_Implementation()
{
	for (const FPurchaseOrder& Order : *this)
	{
		const FRecordset Lines = Order.Related("order_line").Sorted("date_planned");
		Order.Set("date_planned", Lines.IsEmpty() ? FValue() : Lines[0].Get("date_planned"));
	}
}

void FPurchaseOrder::CheckReceiptType_Implementation()
{
	for (const FRecordset& Order : *this)
	{
		if (Order.Sudo().Related("picking_type_id").Get("code").AsStr() != "incoming")
		{
			throw FError(LOCTEXT("NotAReceipt", "An order is delivered to an operation type that receives goods."));
		}
	}
}

void FPurchaseOrder::OnchangeCompany_Implementation()
{
	for (const FPurchaseOrder& Order : *this)
	{
		const FRecordset Company = Order.Related("company_id");
		if (!Company.IsEmpty())
		{
			Order.CurrencyId = Company.Related("currency_id");
			Order.Set("picking_type_id", ReceiptTypeOf(Company));
		}
	}
}

FRecordset FPurchaseOrder::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	if (!Vals.Has("name") || Vals.Get("name").AsStr() == "New")
	{
		Vals.Set("name", FIrSequence::Next(Env(), "purchase.order"));
	}
	const FValue Given = Vals.Has("company_id") ? Vals.Get("company_id") : Env().Context("default_company_id");
	if (!Given.IsNull()) // the defaults are those of the company the user works for
	{
		const FRecordset Company = Env()["res.company"].Browse({Given.AsInt()});
		if (!Vals.Has("currency_id") && Env().Context("default_currency_id").IsNull())
		{
			Vals.Set("currency_id", Company.Get("currency_id"));
		}
		if (!Vals.Has("picking_type_id") && Env().Context("default_picking_type_id").IsNull())
		{
			Vals.Set("picking_type_id", ReceiptTypeOf(Company));
		}
	}
	FRecordset Made;
	Env().Atomic([&]
	{
		Made = Super(Vals);
		Purchase::FollowVendor(Made.Related("order_line")); // the form may have filled them in for a vendor chosen before
		if (!Vals.Get("date_planned").IsNull())
		{
			Purchase::ExpectNewOn(Made.Related("order_line"), Vals.Get("date_planned"));
		}
	});
	return Made;
}

bool FPurchaseOrder::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	for (const FRecordset& Order : *this)
	{
		for (const std::string_view Field : {"partner_id", "company_id", "currency_id", "picking_type_id"})
		{
			if (Vals.Has(Field) && Vals.Get(Field).AsInt() != Order.Related(Field).Id() && !Purchase::IsRequest(Order))
			{
				throw FError(FLocText::Format(LOCTEXT("PlacedStays", "{0} is no request any more: its vendor, company, currency and place of delivery stay. Cancel it and make a new one instead."), std::string(Order.Get("name").AsStr())));
			}
		}
	}
	bool bDone = false;
	if (const FRecordset Leaving = LeavingDock(*this, Vals); !Leaving.IsEmpty())
	{
		Env().Atomic([&]
		{
			Base::Write(*this - Leaving, Vals);
			Vals.Set("picking_type_id", ReceiptTypeOf(Env()["res.company"].Browse({Vals.Get("company_id").AsInt()})));
			bDone = Base::Write(Leaving, Vals);
		});
		return bDone;
	}
	Env().Atomic([&]
	{
		const FRecordset Lines = Mapped("order_line");
		ExpectAllOn(Lines, Vals); // first: a line that is given a day of its own beside it keeps that
		bDone = Super(Vals);
		if (Vals.Has("partner_id") || Vals.Has("order_line"))
		{
			Purchase::FollowVendor(Mapped("order_line"));
		}
		if (!Vals.Get("date_planned").IsNull())
		{
			Purchase::ExpectNewOn(Mapped("order_line") - Lines, Vals.Get("date_planned"));
		}
	});
	return bDone;
}

bool FPurchaseOrder::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink);
	bool bDone = false;
	Env().Atomic([&]
	{
		Sudo().LockForChange();
		RefuseIn(*this, {"draft", "sent", "purchase", "locked"}, LOCTEXT("CancelFirst", "{0} is not cancelled: cancel it before you delete it."));
		if (!Purchase::DoneMovesOf(Sudo().Mapped("order_line")).IsEmpty())
		{
			throw FError(LOCTEXT("GoodsCame", "Goods were received for this order: it stays, cancelled."));
		}
		bDone = Super();
	});
	return bDone;
}

bool FPurchaseOrder::ActionMarkSent_Implementation()
{
	OnKeptOrders(*this, [&]
	{ Base::Write(InState(*this, {"draft"}), Env().Vals({{"state", "sent"}})); });
	return true; // untested (return false): the screens read the record again whatever a button answers
}

// One confirmed already, or cancelled, stays as it is, as in Odoo: of two who confirm at the same time, the second finds nothing left to do.
bool FPurchaseOrder::ButtonConfirm_Implementation()
{
	OnKeptOrders(*this, [&]
	{
		for (const FRecordset&& Order : InState(*this, {"draft", "sent"}))
		{
			Purchase::RememberVendor(Order);
			Base::Write(Order, Env().Vals({{"state", LocksConfirmed(Order) ? "locked" : "purchase"}, {"date_approve", FValue(Now())}}));
			Purchase::ExpectGoods(Order.Related("order_line"));
		}
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FPurchaseOrder::ButtonCancel_Implementation()
{
	OnKeptOrders(*this, [&]
	{
		RefuseIn(*this, {"locked"}, LOCTEXT("LockedNotCancelled", "{0} is locked: a Purchase administrator unlocks it before it is cancelled."));
		const FRecordset Orders = InState(*this, {"draft", "sent", "purchase"});
		Base::Write(Orders, Env().Vals({{"state", "cancel"}}));
		Purchase::CancelReceipts(Orders);
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FPurchaseOrder::ButtonDraft_Implementation()
{
	OnKeptOrders(*this, [&]
	{
		RefuseIn(*this, {"purchase", "locked"}, LOCTEXT("CancelBeforeDraft", "{0} is placed with the vendor: cancel it before you make it a request again."));
		Base::Write(InState(*this, {"cancel"}), Env().Vals({{"state", "draft"}, {"date_approve", FValue()}}));
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FPurchaseOrder::ButtonLock_Implementation()
{
	OnKeptOrders(*this, [&]
	{
		RefuseIn(*this, {"draft", "sent", "cancel"}, LOCTEXT("OnlyPlacedLocked", "{0} is not confirmed: only a confirmed order is locked."));
		Base::Write(InState(*this, {"purchase"}), Env().Vals({{"state", "locked"}}));
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FPurchaseOrder::ButtonUnlock_Implementation()
{
	if (!IsSudo() && !Env().HasGroup("purchase.group_purchase_manager"))
	{
		throw FAccessError(LOCTEXT("OnlyManagerUnlocks", "Only a Purchase administrator unlocks an order."));
	}
	OnKeptOrders(*this, [&]
	{ Base::Write(InState(*this, {"locked"}), Env().Vals({{"state", "purchase"}})); });
	return true; // untested (return false): the screens read the record again whatever a button answers
}

#undef LOCTEXT_NAMESPACE
