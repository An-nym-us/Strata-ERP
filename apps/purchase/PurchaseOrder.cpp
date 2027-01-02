// What becomes of a purchase order: its number, its totals, the buttons that take it from a request to a confirmed, locked
// or cancelled order, and what may still be changed in each state.
#include "PurchasePrices.h"
#include "PurchaseStock.h"
#include "base/models/ir_sequence.h"
#include "purchase/Purchase.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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
	// Whether the user may place this order: any, where its company asks for no approval or for a smaller amount than its
	// approval begins at, else a Purchase administrator.
	// review: as in Odoo, lines raised after an order was placed ask for no approval again.
	bool MayApprove(const FRecordset& Order)
	{
		const FEnv Env = Order.Env();
		if (Order.IsSudo() || Env.HasGroup("purchase.group_purchase_manager"))
		{
			return true;
		}
		const FRecordset Company = Order.Related("company_id");
		const FContextScope OfCompany = Env.WithCompany(Company);
		if (!Env.Setting("po_order_approval").AsBool())
		{
			return true;
		}
		const double Least = Cast<FResCurrency>(Company.Related("currency_id")).Convert(Env.Setting("po_double_validation_amount").AsFloat(), Order.Related("currency_id"), Company, Order.Get("date_order"), false);
		return Order.Get("amount_untaxed").AsFloat() < Least;
	}
	// The orders are the vendors' now: their goods are expected, all in one go.
	// A product on a line may have become one that nobody buys as it is since the line was written.
	void RequireOrderable(const FRecordset& Orders)
	{
		for (const FRecordset&& Product : Orders.Sudo().Mapped("order_line").Mapped("product_id")) // access: only whether it may be bought is asked
		{
			Product.Call(Stock::CheckMayBeOrdered);
		}
	}
	void Place(const FRecordset& Orders)
	{
		const FEnv Env = Orders.Env();
		const FRecordset Lines = Orders.Mapped("order_line");
		std::map<std::optional<int64_t>, std::vector<st_id>> Promised; // by day: those of one day are written together
		for (const FRecordset&& Line : Lines)
		{
			const FValue Day = Line.Get("date_planned");
			Promised[Day.IsNull() ? std::nullopt : std::optional(Day.AsDatetime().Micros)].push_back(Line.Id());
		}
		for (const auto& [Day, Ids] : Promised) // first: the lines of a locked order stay as they are
		{
			Base::Write(Lines.Browse(Ids), Env.Vals({{"date_promised", Day ? FValue(FDatetimeValue{*Day}) : FValue()}}));
		}
		const FRecordset Locked = Orders.Filtered(LocksConfirmed);
		Base::Write(Locked, Env.Vals({{"state", "locked"}, {"date_approve", FValue(Now())}}));
		Base::Write(Orders - Locked, Env.Vals({{"state", "purchase"}, {"date_approve", FValue(Now())}}));
		Purchase::ExpectGoods(Lines, true);
	}
} // namespace

bool Purchase::IsRequest(const FRecordset& Order)
{
	return !InState(Order, {"draft", "sent", "to approve"}).IsEmpty();
}
bool Purchase::IsPlaced(const FRecordset& Order)
{
	return !InState(Order, {"purchase", "locked"}).IsEmpty();
}

bool Purchase::IsOfGoods(const FRecordset& Line)
{
	const FRecordset Product = Line.Related("product_id"); // a line somebody is about to type has none yet
	return !Product.IsEmpty() && Product.Get("type").AsStr() == "consu";
}

FValue FPurchaseOrder::DefaultReceiptType_Implementation()
{
	return Purchase::ReceiptTypeOf(Env().Company());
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
			Order.Set("picking_type_id", Purchase::ReceiptTypeOf(Company));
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
			Vals.Set("picking_type_id", Purchase::ReceiptTypeOf(Company));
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
	if (const FRecordset Leaving = Purchase::LeavingDock(*this, Vals); !Leaving.IsEmpty())
	{
		Env().Atomic([&]
		{
			Base::Write(*this - Leaving, Vals);
			Vals.Set("picking_type_id", Purchase::ReceiptTypeOf(Env()["res.company"].Browse({Vals.Get("company_id").AsInt()})));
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
		RefuseIn(*this, {"draft", "sent", "to approve", "purchase", "locked"}, LOCTEXT("CancelFirst", "{0} is not cancelled: cancel it before you delete it."));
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

// The message with the request tells of it already: no second one says that the state changed, as in Odoo.
bool FPurchaseOrder::DocumentSent_Implementation(FSuper Super)
{
	const FRecordset Draft = InState(*this, {"draft"});
	const FContextScope Quiet = Env().WithContext({{"tracking_disable", true}});
	Base::Write(Draft, Env().Vals({{"state", "sent"}}));
	return Super() || !Draft.IsEmpty();
}

void FPurchaseOrder::DocumentTakenBack_Implementation(FSuper Super)
{
	const FContextScope Quiet = Env().WithContext({{"tracking_disable", true}});
	Base::Write(InState(*this, {"sent"}), Env().Vals({{"state", "draft"}}));
	Super();
}

// One confirmed already, or cancelled, stays as it is, as in Odoo: of two who confirm at the same time, the second finds nothing left to do.
bool FPurchaseOrder::ButtonConfirm_Implementation()
{
	OnKeptOrders(*this, [&]
	{
		const FRecordset Asked = InState(*this, {"draft", "sent"});
		RequireOrderable(Asked);
		for (const FRecordset&& Order : Asked)
		{
			Purchase::RememberVendor(Order);
		}
		const FRecordset Allowed = Asked.Filtered(MayApprove);
		Base::Write(Asked - Allowed, Env().Vals({{"state", "to approve"}}));
		Place(Allowed);
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FPurchaseOrder::ButtonApprove_Implementation()
{
	OnKeptOrders(*this, [&]
	{
		const FRecordset Waiting = InState(*this, {"to approve"});
		RequireOrderable(Waiting);
		for (const FRecordset&& Order : Waiting)
		{
			if (!MayApprove(Order))
			{
				throw FAccessError(FLocText::Format(LOCTEXT("OnlyManagerApproves", "{0} is worth so much that a Purchase administrator has to approve it."), std::string(Order.Get("name").AsStr())));
			}
		}
		Place(Waiting);
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FPurchaseOrder::ButtonCancel_Implementation()
{
	OnKeptOrders(*this, [&]
	{
		RefuseIn(*this, {"locked"}, LOCTEXT("LockedNotCancelled", "{0} is locked: a Purchase administrator unlocks it before it is cancelled."));
		const FRecordset Orders = InState(*this, {"draft", "sent", "to approve", "purchase"});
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
		Base::Write(InState(*this, {"cancel"}), Env().Vals({{"state", "draft"}, {"date_approve", FValue()}, {"acknowledged", false}, {"reminded_on", FValue()}}));
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FPurchaseOrder::ButtonLock_Implementation()
{
	OnKeptOrders(*this, [&]
	{
		RefuseIn(*this, {"draft", "sent", "to approve", "cancel"}, LOCTEXT("OnlyPlacedLocked", "{0} is not confirmed: only a confirmed order is locked."));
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

bool FPurchaseOrder::ActionAcknowledge_Implementation()
{
	OnKeptOrders(*this, [&]
	{
		RefuseIn(*this, {"draft", "sent", "to approve", "cancel"}, LOCTEXT("OnlyPlacedAcknowledged", "{0} is not confirmed: a vendor acknowledges only a confirmed order."));
		Base::Write(*this, Env().Vals({{"acknowledged", true}}));
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

#undef LOCTEXT_NAMESPACE
