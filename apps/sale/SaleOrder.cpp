// The steps of an order: what it begins with and warns of, confirmed with its goods asked of Inventory, cancelled with what is
// not delivered, set back to a draft.
#include "Sale.h"
#include "SaleDelivery.h"
#include "SalePrices.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_sequence.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Sale"

namespace
{
	// Whether a contact is every company's, or this one's or one's above it.
	bool IsSharedWith(const FRecordset& Contact, const FRecordset& Company)
	{
		const FRecordset Owners = Contact.Related("company_ids");
		bool bShared = Owners.IsEmpty();
		for (FRecordset Above = Company; !bShared && !Above.IsEmpty(); Above = Above.Related("parent_id"))
		{
			bShared = Owners.Contains(Above.Id());
		}
		return bShared;
	}
	// An order whose customer has since been kept from its company cannot be saved before somebody mends that: it is left as it is.
	bool CanBeSaved(const FRecordset& Order)
	{
		const FRecordset Company = Order.Related("company_id");
		return IsSharedWith(Order.Related("partner_id"), Company) && IsSharedWith(Order.Related("partner_shipping_id"), Company);
	}
	// Millions of old orders are completed at an upgrade: so many are held in memory at a time.
	constexpr uint32_t OrdersAtOnce = 5000;
	// What a changed order's deliveries follow, what it may not change because of them, and what makes it worth more.
	constexpr auto FollowedOnWrite = std::to_array<std::string_view>({"state", "company_id", "warehouse_id", "partner_id", "partner_shipping_id", "commitment_date", "picking_policy", "amount", "pricelist_id"});
	// What an order's price list goes by.
	constexpr auto ListGoesBy = std::to_array<std::string_view>({"company_id", "partner_id", "pricelist_id"});
	// Of a locked order these stay, and its lines (SaleLines.cpp).
	constexpr auto KeptByLock = std::to_array<std::string_view>({"state", "company_id", "warehouse_id", "partner_id", "partner_shipping_id", "commitment_date", "picking_policy", "amount"});
	FRecordset InState(const FRecordset& Orders, std::string_view State)
	{
		return Orders.Filtered([&](const FRecordset& Order)
		{ return Order.Get(Sale::State) == State; });
	}
	st_id IdOf(const FValue& Link) noexcept
	{
		return Link.IsNull() ? 0 : Link.AsInt();
	}
	std::string ReferenceOf(const FRecordset& Order)
	{
		return std::string(Order.Get("name").AsStr());
	}

	// An order confirmed or cancelled is its customer's; goods under way or delivered came from its warehouse, of its company.
	void RefuseOtherPlace(const FRecordset& Orders, const FVals& Vals)
	{
		for (const FRecordset&& Order : Orders)
		{
			const auto IsOther = [&](std::string_view Field)
			{ return Vals.Has(Field) && Vals.Get(Field).AsInt() != Order.Get(Field).AsInt(); };
			if (IsOther("partner_id") && !Sale::IsQuotation(Order))
			{
				throw FError(FLocText::Format(LOCTEXT("OtherCustomer", "Order {0} is no quotation any more: its customer stays. Where its goods go is changed with the delivery address."), ReferenceOf(Order)));
			}
			const bool bWarehouse = IsOther("warehouse_id") && Order.Get(Sale::State) == "sale";
			if ((bWarehouse || IsOther("company_id")) && Sale::HaveMoves(Order.Related("line_ids")))
			{
				throw FError(FLocText::Format(LOCTEXT("OtherWarehouse", "The goods of order {0} are under way already: its warehouse and company stay. Cancel the order and set it back to a draft to deliver from elsewhere."), ReferenceOf(Order)));
			}
		}
	}
	// Orders given to another company with no word about their warehouse, which is not that company's: they take its first one,
	// as in the form. The others keep the warehouse they have.
	FRecordset LeavingWarehouse(const FRecordset& Orders, const FVals& Vals)
	{
		const FValue Company = Vals.Get("company_id");
		if (Company.IsNull() || Vals.Has("warehouse_id"))
		{
			return Orders.Browse({});
		}
		return Orders.Filtered([&](const FRecordset& Order)
		{
			const FRecordset Warehouse = Order.Sudo().Related("warehouse_id"); // access: whose it is alone, of an order the user may change
			return !Warehouse.IsEmpty() && Warehouse.Related("company_id").Id() != Company.AsInt();
		});
	}
	bool MoveToCompany(const FRecordset& Orders, const FRecordset& Leaving, FVals& Vals)
	{
		bool bDone = false;
		Orders.Env().Atomic([&]
		{
			Base::Write(Orders - Leaving, Vals);
			const FRecordset Warehouse = Sale::FirstWarehouseOf(Orders.Env()["res.company"].Browse({Vals.Get("company_id").AsInt()}));
			Vals.Set("warehouse_id", Warehouse.IsEmpty() ? FValue() : FValue::Ref(Warehouse.Id()));
			bDone = Base::Write(Leaving, Vals);
		});
		return bDone;
	}
	[[noreturn]] void RefuseSettingBack()
	{
		throw FError(LOCTEXT("DraftOfOpen", "Only a cancelled order, or a quotation that was sent, is set back to a draft."));
	}
	// Which state an order is given is held to the same steps whether a button or a write of the state asks for it (501).
	void RefuseStep(const FRecordset& Orders, std::string_view Given)
	{
		if (const FRecordset Cancelled = InState(Orders, "cancel"); Given == "sale" && !Cancelled.IsEmpty())
		{
			throw FError(FLocText::Format(LOCTEXT("ConfirmCancelled", "Order {0} is cancelled: set it back to a draft before it is confirmed."), ReferenceOf(Cancelled[0])));
		}
		if (Given == "sent" && InState(Orders, "draft").Num() != Orders.Num())
		{
			throw FError(LOCTEXT("SentOfOther", "Only a quotation that was not sent yet is marked as sent."));
		}
		if (Given == "draft" && !InState(Orders, "sale").IsEmpty())
		{
			RefuseSettingBack();
		}
	}
	// Whether a company locks its orders as soon as they are confirmed.
	bool LocksConfirmed(const FRecordset& Order)
	{
		const FEnv Env = Order.Env();
		const FContextScope OfCompany = Env.WithCompany(Order.Related("company_id"));
		return Env.Setting("group_auto_done_setting").AsBool();
	}
	void SetLock(const FRecordset& Orders, bool bLocked)
	{
		Orders.CheckAccess(EPerm::Write);
		if (!Orders.IsSudo() && !Orders.Env().HasGroup("sale.group_sale_manager"))
		{
			throw FAccessError(LOCTEXT("OnlyManagerLocks", "Only a Sales administrator locks and unlocks orders."));
		}
		Orders.Env().Atomic([&]
		{
			Sale::KeepWithDeliveries(Orders);
			Base::Write(Orders, Orders.Env().Vals({{"locked", bLocked}}));
		});
	}
	std::map<st_id, st_id> ListsOf(const FRecordset& Orders)
	{
		std::map<st_id, st_id> Lists;
		for (const FRecordset&& Order : Orders)
		{
			Lists[Order.Id()] = IdOf(Order.Get("pricelist_id"));
		}
		return Lists;
	}
	// Quotations that have another price list than `Before` are priced anew; an order is no longer given another one, as in Odoo.
	void FollowLists(const FRecordset& Orders, const std::map<st_id, st_id>& Before)
	{
		for (const FRecordset&& Order : Orders)
		{
			if (Before.at(Order.Id()) == IdOf(Order.Get("pricelist_id")))
			{
				continue;
			}
			if (!Sale::IsQuotation(Order))
			{
				throw FError(FLocText::Format(LOCTEXT("OtherPricelist", "Order {0} is no quotation any more: its pricelist stays."), ReferenceOf(Order)));
			}
			Sale::RepriceLines(Order.Related("line_ids"));
		}
	}
	// A new list comes before what is written to the lines beside it: a price typed after the list was chosen stays.
	void WriteListFirst(const FRecordset& Orders, const FVals& Vals)
	{
		FVals First = Orders.Env().Vals();
		for (const std::string_view Field : ListGoesBy)
		{
			if (Vals.Has("line_ids") && Vals.Has(Field))
			{
				First.Set(Field, Vals.Get(Field));
			}
		}
		if (First.Num() > 0)
		{
			Base::Write(Orders, First);
		}
	}
	// Asks Inventory for the goods of orders just confirmed.
	void DeliverConfirmed(const FRecordset& Orders)
	{
		for (const FRecordset&& Product : Orders.Sudo().Mapped("line_ids").Mapped("product_id")) // access: whether they may be sold as they are, which can change after the line was written
		{
			Product.Call(Stock::CheckMayBeOrdered);
		}
		Base::Write(Orders.Sudo(), Orders.Env().Vals({{"date_confirmed", FValue(Now())}})); // access: the moment, once the user confirmed them
		Sale::AskForMore(Orders.Mapped("line_ids"));
		Sale::AskForLess(Orders.Mapped("line_ids"), true);
		Base::Write(Orders.Sudo().Filtered(&LocksConfirmed), Orders.Env().Vals({{"locked", true}})); // access: as its company set it, once the user confirmed them
	}
} // namespace

bool Sale::IsQuotation(const FRecordset& Order)
{
	return Order.Get(State) == "draft" || Order.Get(State) == "sent";
}

void Sale::RefuseLocked(const FRecordset& Orders)
{
	for (const FRecordset&& Order : Orders)
	{
		if (Order.Get("locked").AsBool())
		{
			throw FError(FLocText::Format(LOCTEXT("OrderLocked", "Order {0} is locked: a Sales administrator unlocks it before it is changed or cancelled."), ReferenceOf(Order)));
		}
	}
}

void Sale::GiveToOrdersWithout(const FRecordset& Warehouse)
{
	const FPlainWriting Plain;
	const FRecordset Orders = Warehouse.Env().Sudo()["sale.order"]; // access: every order of the company, for the system's own completing
	const FDomain Without{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Warehouse.Get("company_id")}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = FValue()}};
	Orders.ForEachBatch(Without, OrdersAtOnce, [Place = Warehouse.Id()](const FRecordset& Some)
	{ Base::Write(Some.Filtered(&CanBeSaved), Some.Env().Vals({{"warehouse_id", FValue::Ref(Place)}})); });
}

void Sale::CompleteOldOrders(const FEnv& Env)
{
	const FEnv System = Env.Sudo();
	std::map<st_id, FRecordset> Places; // the first warehouse of each company that has one
	for (const FRecordset&& Company : Base::Search(System["res.company"], FDomain()))
	{
		if (const FRecordset Warehouse = FirstWarehouseOf(Company); !Warehouse.IsEmpty())
		{
			Places.emplace(Company.Id(), Warehouse);
		}
	}
	const FPlainWriting Plain;
	// Every order, not those without a warehouse alone: the database knows nothing yet of a column just made, and would look through all of them each time.
	System["sale.order"].ForEachBatch(FDomain(), OrdersAtOnce, [&Places](const FRecordset& Some)
	{
		const FRecordset Without = Some.Filtered([](const FRecordset& Order)
		{ return Order.Get("warehouse_id").IsNull() && CanBeSaved(Order); });
		for (const auto& [Company, Warehouse] : Places)
		{
			const FRecordset Own = Without.Filtered([Sought = Company](const FRecordset& Order)
			{ return Order.Get("company_id").AsInt() == Sought; });
			Base::Write(Own, Some.Env().Vals({{"warehouse_id", FValue::Ref(Warehouse.Id())}}));
		}
	});
}

FRecordset FSaleWarehouse::ServeWaitingOrders_Implementation(FSuper Super, FVals Vals)
{
	const FRecordset Made = Super(Vals);
	const FRecordset First = Sale::FirstWarehouseOf(Made.Sudo().Related("company_id")); // the one made, or one before it
	if (!First.IsEmpty())
	{
		Sale::GiveToOrdersWithout(First);
	}
	return Made;
}

FVals FSaleOrder::OnDefaults_Implementation(FSuper Super)
{
	FVals Values = Super();
	const FRecordset Warehouse = Sale::WarehouseFor(Env().Company(), IdOf(Values.Get("user_id")));
	if (!Values.Has("warehouse_id") && !Warehouse.IsEmpty())
	{
		Values.Set("warehouse_id", FValue::Ref(Warehouse.Id()));
	}
	return Values;
}

void FSaleOrder::ComputePartnerShippingId_Implementation()
{
	const FRecordset Customers = Mapped("partner_id");
	std::map<st_id, st_id> AddressOf;
	for (const FRecordset&& Address : Base::Search(Customers, FDomain{{.Field = "parent_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Customers)}, {.Field = "type", .OperatorCode = ST_EQ, .Value = "delivery"}}.OrderBy("id")))
	{
		AddressOf.try_emplace(Address.Get("parent_id").AsInt(), Address.Id());
	}
	for (const FSaleOrder& Order : *this)
	{
		const FRecordset Customer = Order.Related("partner_id");
		const auto Own = AddressOf.find(Customer.Id());
		Order.PartnerShippingId = Own == AddressOf.end() ? Customer : Customer.Browse({Own->second});
	}
}

void FSaleOrder::OnchangeCompany_Implementation()
{
	const Sale::FPlainWriting Typing;
	for (const FSaleOrder& Order : *this)
	{
		const FRecordset Company = Order.Related("company_id");
		if (!Company.IsEmpty() && !Order.Related("warehouse_id").Related("company_id").Contains(Company.Id()))
		{
			Order.WarehouseId = Sale::WarehouseFor(Company, IdOf(Order.Get("user_id")));
		}
	}
}

void FSaleOrder::OnchangeSalesperson_Implementation()
{
	const Sale::FPlainWriting Typing;
	for (const FSaleOrder& Order : *this)
	{
		const FRecordset Company = Order.Related("company_id");
		if (!Company.IsEmpty() && Sale::IsQuotation(Order))
		{
			Order.WarehouseId = Sale::WarehouseFor(Company, IdOf(Order.Get("user_id")));
		}
	}
}

void FSaleOrder::ComputeExpectedDate_Implementation()
{
	for (const FSaleOrder& Order : *this)
	{
		const bool bAllAtOnce = Order.Get("picking_policy").AsStr() == "one";
		std::optional<FDatetimeValue> Day;
		for (const FRecordset&& Line : Order.Related("line_ids"))
		{
			if (Order.Get(Sale::State) == "cancel" || Line.Get("product_id").IsNull())
			{
				continue;
			}
			const FDatetimeValue Own = Sale::DayExpected(Line);
			Day = !Day || (bAllAtOnce ? Own.Micros > Day->Micros : Own.Micros < Day->Micros) ? Own : *Day;
		}
		Order.Set("expected_date", Day ? FValue(*Day) : FValue());
	}
}

void FSaleOrder::ComputeEffectiveDate_Implementation()
{
	for (const FSaleOrder& Order : *this)
	{
		// access: only the day of the first delivery, for whoever sees the order
		const FRecordset Delivered = Order.Sudo().Related("picking_ids").Filtered([](const FRecordset& Transfer)
		{ return Transfer.Get("state").AsStr() == "done" && Transfer.Related("location_dest_id").Get("usage").AsStr() == "customer"; });
		const FRecordset InOrder = Delivered.Sorted("date_done");
		Order.Set("effective_date", InOrder.IsEmpty() ? FValue() : InOrder[0].Get("date_done"));
	}
}

FVals FSaleOrder::OnchangeCommitment_Implementation()
{
	EnsureOne();
	const FValue Promised = Get("commitment_date");
	const FValue Expected = Get("expected_date");
	if (Promised.IsNull() || Expected.IsNull() || Promised.AsDatetime().Micros >= Expected.AsDatetime().Micros)
	{
		return Env().Vals();
	}
	return Env().Vals({{"title", LOCTEXT("PromisedTooSoonTitle", "The delivery date is too soon").ToString()},
	                   {"message", LOCTEXT("PromisedTooSoon", "The delivery date is before the day the products can be there. You may not be able to keep it.").ToString()},
	                   {"type", "notification"}});
}

FValue FSaleOrder::DefaultValidity_Implementation()
{
	const int64_t Days = Env().Setting("quotation_validity_days").AsInt();
	return Days > 0 ? FValue(FDateValue::Today() + NumberAs<int>(Days)) : FValue();
}

void FSaleOrder::ComputeIsExpired_Implementation()
{
	for (const FSaleOrder& Order : *this)
	{
		const FValue Until = Order.Get("validity_date");
		Order.IsExpired = Sale::IsQuotation(Order) && !Until.IsNull() && Until.AsDate() < FDateValue::Today();
	}
}

FRecordset FSaleOrder::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	FRecordset::Browse({}).CheckAccess(EPerm::Create); // before anything else is read, which may be refused for a reason of its own
	if (!Vals.Has("name") || Vals.Get("name").AsStr() == "New")
	{
		const std::string Next = FIrSequence::Next(Env(), "sale.order");
		if (!Next.empty())
		{
			Vals.Set("name", Next);
		}
	}
	if (!Vals.Has("warehouse_id"))
	{
		const FRecordset Company = Vals.Has("company_id") ? Env()["res.company"].Browse({Vals.Get("company_id").AsInt()}) : Env().Company();
		const FRecordset Warehouse = Sale::WarehouseFor(Company, Vals.Has("user_id") ? IdOf(Vals.Get("user_id")) : IdOf(DefaultUser_Implementation()));
		Vals.Set("warehouse_id", Warehouse.IsEmpty() ? FValue() : FValue::Ref(Warehouse.Id()));
	}
	const bool bConfirmed = Vals.Has("state") && Vals.Get("state").AsStr() == "sale";
	if (bConfirmed)
	{
		Vals.Set("state", "draft"); // confirmed below, once its lines are there
	}
	FRecordset Made;
	Env().Atomic([&]
	{
		Made = Super(Vals);
		if (bConfirmed)
		{
			Base::Write(Made, Env().Vals({{"state", "sale"}}));
		}
	});
	return Made;
}

bool FSaleOrder::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	const bool bFollowed = std::ranges::any_of(FollowedOnWrite, [&](std::string_view Field)
	{ return Vals.Has(Field); });
	if (!bFollowed || Sale::FPlainWriting::IsOn())
	{
		return Super(Vals);
	}
	CheckAccess(EPerm::Write);
	if (const FRecordset Leaving = LeavingWarehouse(*this, Vals); !Leaving.IsEmpty())
	{
		return MoveToCompany(*this, Leaving, Vals);
	}
	bool bDone = false;
	Env().Atomic([&]
	{
		Sale::KeepWithDeliveries(*this);
		if (std::ranges::any_of(KeptByLock, [&](std::string_view Field)
		{ return Vals.Has(Field); }))
		{
			Sale::RefuseLocked(*this);
		}
		RefuseOtherPlace(*this, Vals);
		WriteListFirst(*this, Vals);
		const std::map<st_id, st_id> Lists = ListsOf(*this);
		const std::string Given = Vals.Has("state") ? std::string(Vals.Get("state").AsStr()) : std::string();
		const FRecordset Confirmed = InState(*this, "sale");
		RefuseStep(*this, Given);
		if (Given == "draft")
		{
			Vals.Set("date_confirmed", FValue());
		}
		bDone = Super(Vals);
		FollowLists(*this, Lists);
		if (Given == "sale")
		{
			DeliverConfirmed(*this - Confirmed); // those confirmed meanwhile are delivered already
		}
		else if (!Given.empty())
		{
			Sale::CancelDeliveries(Confirmed);
		}
		if (Vals.Has("partner_shipping_id") || Vals.Has("partner_id"))
		{
			Sale::FollowAddress(*this);
		}
		if (Vals.Has("commitment_date"))
		{
			Sale::FollowLeadTime(Confirmed.Related("line_ids"));
		}
	});
	return bDone;
}

bool FSaleOrder::RefuseUnlink_Implementation(FSuper Super)
{
	if (!IsEmpty()) // deleting nothing is refused to nobody
	{
		CheckAccess(EPerm::Unlink);
	}
	for (const FSaleOrder& Order : *this)
	{
		if (Order.Get(Sale::State) == "sale")
		{
			throw FError(FLocText::Format(LOCTEXT("DeleteConfirmed", "Order {0} is confirmed: it can be cancelled, not deleted."), ReferenceOf(Order)));
		}
		if (Sale::HaveMoves(Order.Related("line_ids")) || Sale::HaveTransfers(Order))
		{
			throw FError(FLocText::Format(LOCTEXT("OrderHasMoves", "Goods of order {0} are under way or were delivered: it can be cancelled, not deleted."), ReferenceOf(Order)));
		}
	}
	return Super();
}

bool FSaleOrder::Confirm_Implementation()
{
	CheckAccess(EPerm::Write);
	bool bDone = false;
	Env().Atomic([&]
	{
		Sale::KeepWithDeliveries(*this);
		if (const FRecordset Before = InState(*this, "sale"); !Before.IsEmpty())
		{
			throw FError(FLocText::Format(LOCTEXT("ConfirmedAlready", "Order {0} is confirmed already."), ReferenceOf(Before[0])));
		}
		bDone = Write({{"state", "sale"}});
	});
	return bDone;
}

bool FSaleOrder::ActionCancel_Implementation()
{
	return Write({{"state", "cancel"}});
}

bool FSaleOrder::ActionDraft_Implementation()
{
	if ((InState(*this, "cancel") | InState(*this, "sent")).Num() != Num())
	{
		RefuseSettingBack();
	}
	return Write({{"state", "draft"}});
}

bool FSaleOrder::ActionQuotationSent_Implementation()
{
	return Write({{"state", "sent"}});
}

// The message with the quotation tells of it already: no second one says that the state changed, as in Odoo.
bool FSaleOrder::DocumentSent_Implementation(FSuper Super)
{
	const FRecordset Draft = InState(*this, "draft");
	const FContextScope Quiet = Env().WithContext({{"tracking_disable", true}});
	Base::Write(Draft, Env().Vals({{"state", "sent"}}));
	return Super() || !Draft.IsEmpty();
}

void FSaleOrder::DocumentTakenBack_Implementation(FSuper Super)
{
	const FContextScope Quiet = Env().WithContext({{"tracking_disable", true}});
	Base::Write(InState(*this, "sent"), Env().Vals({{"state", "draft"}}));
	Super();
}

bool FSaleOrder::ActionLock_Implementation()
{
	if (InState(*this, "sale").Num() != Num())
	{
		throw FError(LOCTEXT("LockOfOther", "Only a confirmed order is locked."));
	}
	SetLock(*this, true);
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FSaleOrder::ActionUnlock_Implementation()
{
	SetLock(*this, false);
	return true; // untested (return false): the screens read the record again whatever a button answers
}

#undef LOCTEXT_NAMESPACE
