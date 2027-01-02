// What becomes of an agreement: its number, the buttons that take it from a draft to a confirmed, closed or cancelled one,
// what may still be changed in each state, and the vendor's prices that hold for as long as it does.
#include "PurchaseAgreement.h"
#include "base/models/ir_sequence.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>

#include <purchase/Purchase.h>
#include <purchase/PurchaseStock.h>
#include <stock/StockTasks.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "PurchaseAgreement"

namespace
{
	std::string AgreementName(const FRecordset& Agreement)
	{
		return std::string(Agreement.Get("name").AsStr());
	}
	bool IsTemplate(const FRecordset& Agreement)
	{
		return Agreement.Get("requisition_type").AsStr() == "purchase_template";
	}
	FRecordset InState(const FRecordset& Records, std::initializer_list<std::string_view> States)
	{
		return Records.Filtered([&](const FRecordset& Record)
		{ return std::ranges::find(States, Record.Get("state").AsStr()) != States.end(); });
	}
	void RefuseIn(const FRecordset& Agreements, std::initializer_list<std::string_view> States, const FLocText& Words)
	{
		const FRecordset Refused = InState(Agreements, States);
		if (!Refused.IsEmpty())
		{
			throw FError(FLocText::Format(Words, AgreementName(Refused[0])));
		}
	}
	// Runs a button's step once the user may change the agreements and they are kept to this work, read as they are then.
	void OnKept(const FRecordset& Agreements, const std::function<void()>& Step)
	{
		Agreements.CheckAccess(EPerm::Write);
		Agreements.Env().Atomic([&]
		{
			Agreements.Sudo().LockForChange(); // access: kept to this work alone, once the user may change them
			Step();
		});
	}
	void SetState(const FRecordset& Agreements, std::string_view State)
	{
		Base::Write(Agreements, Agreements.Env().Vals({{"state", FValue(State)}}));
	}
	// The vendor's prices that held because of these agreements hold no longer.
	void TakePricesBack(const FRecordset& Agreements)
	{
		Base::Unlink(Agreements.Mapped("line_ids").Mapped("supplier_info_ids"));
	}
	std::string NextName(const FEnv& Env, std::string_view Type)
	{
		return FIrSequence::Next(Env, Type == "purchase_template" ? "purchase.requisition.purchase.template" : "purchase.requisition.blanket.order");
	}
	// A blanket order says who sells what, how much of it is meant and at which price.
	void RequireComplete(const FRecordset& Agreement)
	{
		if (Agreement.Related("vendor_id").IsEmpty())
		{
			throw FError(FLocText::Format(LOCTEXT("VendorMissing", "{0} is a blanket order: choose the vendor it is with before you confirm it."), AgreementName(Agreement)));
		}
		const FRecordset Lines = Agreement.Related("line_ids");
		Agreement::RequirePrice(Lines);
		for (const FRecordset&& Line : Lines)
		{
			if (Line.Get("product_qty").AsFloat() < Purchase::QuantityStep / 2)
			{
				throw FError(FLocText::Format(LOCTEXT("QuantityMissing", "{0} has no quantity: a blanket order says how much of it is to be bought in all."), std::string(Line.Related("product_id").Get("name").AsStr())));
			}
		}
	}
	// What an agreement that is a draft no more keeps: orders and prices were made by it.
	void RefuseKept(const FRecordset& Agreement, const FVals& Vals)
	{
		const std::string State(Agreement.Get("state").AsStr());
		const auto IsOther = [&](std::string_view Field)
		{ return Vals.Has(Field) && Vals.Get(Field).AsInt() != Agreement.Related(Field).Id(); };
		const bool bOtherType = Vals.Has("requisition_type") && Vals.Get("requisition_type").AsStr() != Agreement.Get("requisition_type").AsStr();
		if (State != "draft" && (bOtherType || IsOther("company_id")))
		{
			throw FError(FLocText::Format(LOCTEXT("TypeStays", "{0} is no draft any more: its type and company stay."), AgreementName(Agreement)));
		}
		if ((State == "confirmed" || State == "done") && !IsTemplate(Agreement) && (IsOther("vendor_id") || IsOther("currency_id")))
		{
			throw FError(FLocText::Format(LOCTEXT("VendorStays", "{0} was agreed on with its vendor: vendor and currency stay. Close it and make a new one instead."), AgreementName(Agreement)));
		}
	}
} // namespace

bool Agreement::SetsPrices(const FRecordset& Agreement)
{
	return Agreement.Get("state").AsStr() == "confirmed" && !IsTemplate(Agreement);
}

bool Agreement::FollowsPriceList(const FRecordset& Agreement)
{
	return Agreement.Get("state").AsStr() == "draft" && IsTemplate(Agreement);
}

FValue FAgreement::DefaultReceiptType_Implementation()
{
	return Purchase::ReceiptTypeOf(Env().Company());
}

void FAgreement::CheckDays_Implementation()
{
	for (const FRecordset& Agreement : *this)
	{
		const FValue First = Agreement.Get("date_start");
		const FValue Last = Agreement.Get("date_end");
		if (!First.IsNull() && !Last.IsNull() && Last.AsDate() < First.AsDate())
		{
			throw FError(FLocText::Format(LOCTEXT("EndsFirst", "{0} cannot end before it begins."), AgreementName(Agreement)));
		}
	}
}

FVals FAgreement::OnchangeVendor_Implementation()
{
	EnsureOne();
	const FRecordset Vendor = Related("vendor_id");
	if (Vendor.IsEmpty() || IsTemplate(*this))
	{
		return Env().Vals({});
	}
	const FRecordset Others = Base::Search(Env()["purchase.requisition"], FDomain{{.Field = "vendor_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Vendor.Id())}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = Get("company_id")}, {.Field = "requisition_type", .OperatorCode = ST_EQ, .Value = "blanket_order"}, {.Field = "state", .OperatorCode = ST_EQ, .Value = "confirmed"}}.Limit(1));
	if (Others.IsEmpty())
	{
		return Env().Vals({});
	}
	const std::string Text = FLocText::Format(LOCTEXT("AnotherOne", "There is a blanket order with {0} already: {1}. You may add to that one instead of making another."), std::string(Vendor.Get("name").AsStr()), AgreementName(Others));
	return Env().Vals({{"title", Env().Hold(LOCTEXT("AnotherOneTitle", "Another agreement with this vendor").ToString())}, {"message", Env().Hold(Text)}});
}

void FAgreement::OnchangeCompany_Implementation()
{
	for (const FAgreement& Agreement : *this)
	{
		const FRecordset Company = Agreement.Related("company_id");
		if (!Company.IsEmpty())
		{
			Agreement.CurrencyId = Company.Related("currency_id");
			Agreement.Set("picking_type_id", Purchase::ReceiptTypeOf(Company));
		}
	}
}

FRecordset FAgreement::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FValue Said = Vals.Has("requisition_type") ? Vals.Get("requisition_type") : Env().Context("default_requisition_type");
	Vals.Set("name", NextName(Env(), Said.IsNull() ? "blanket_order" : Said.AsStr()));
	const FValue Company = Vals.Has("company_id") ? Vals.Get("company_id") : Env().Context("default_company_id");
	if (!Company.IsNull() && !Vals.Has("picking_type_id") && Env().Context("default_picking_type_id").IsNull())
	{ // the default is that of the company the user works for
		Vals.Set("picking_type_id", Purchase::ReceiptTypeOf(Env()["res.company"].Browse({Company.AsInt()})));
	}
	return Super(Vals);
}

bool FAgreement::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	for (const FRecordset& Agreement : *this)
	{
		RefuseKept(Agreement, Vals);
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
	const FRecordset OtherType = FRecordset::Filtered([&](const FRecordset& Agreement)
	{ return Vals.Has("requisition_type") && Vals.Get("requisition_type").AsStr() != Agreement.Get("requisition_type").AsStr(); });
	Env().Atomic([&]
	{
		bDone = Super(Vals);
		for (const FRecordset&& Agreement : OtherType)
		{ // each kind is numbered on its own, and a template is about no time
			Base::Write(Agreement, Env().Vals({{"name", Env().Hold(NextName(Env(), Agreement.Get("requisition_type").AsStr()))}}));
			if (IsTemplate(Agreement))
			{
				Base::Write(Agreement, Env().Vals({{"date_start", FValue()}, {"date_end", FValue()}}));
			}
		}
		if (Vals.Has("vendor_id") || Vals.Has("company_id") || Vals.Has("currency_id") || Vals.Has("requisition_type"))
		{
			Agreement::FollowPriceList(FRecordset::Filtered(Agreement::FollowsPriceList).Mapped("line_ids"));
		}
	});
	return bDone;
}

bool FAgreement::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink);
	bool bDone = false;
	Env().Atomic([&]
	{
		Sudo().LockForChange(); // access: kept to this work alone, once the user may delete them
		RefuseIn(*this, {"confirmed", "done"}, LOCTEXT("NotDeleted", "{0} is neither a draft nor cancelled: it is not deleted."));
		bDone = Super();
	});
	return bDone;
}

bool FAgreement::ActionConfirm_Implementation()
{
	OnKept(*this, [&]
	{
		for (const FRecordset&& Agreement : InState(*this, {"draft"})) // of two who press at once, the second finds nothing left to do
		{
			const bool bBlanket = !IsTemplate(Agreement);
			if (bBlanket)
			{
				RequireComplete(Agreement);
			}
			SetState(Agreement, "confirmed");
			if (bBlanket)
			{
				Agreement::AddPrices(Agreement.Related("line_ids"));
			}
		}
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FAgreement::ActionDraft_Implementation()
{
	OnKept(*this, [&]
	{
		RefuseIn(*this, {"confirmed", "done"}, LOCTEXT("CancelFirst", "{0} is not cancelled: only a cancelled agreement is made a draft again."));
		SetState(InState(*this, {"cancel"}), "draft");
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

bool FAgreement::ActionCancel_Implementation()
{
	OnKept(*this, [&]
	{
		RefuseIn(*this, {"done"}, LOCTEXT("ClosedStays", "{0} is closed: it is not cancelled any more."));
		for (const FRecordset&& Agreement : InState(*this, {"draft", "confirmed"}))
		{
			TakePricesBack(Agreement);
			const FRecordset Requests = InState(Agreement.Related("purchase_ids"), {"draft"});
			Requests.Call(Purchase::CancelOrder);
			for (const FRecordset&& Request : Requests)
			{
				Stock::PostNote(Request, FLocText::Format(LOCTEXT("CancelledBy", "Cancelled together with its agreement {0}."), AgreementName(Agreement)));
			}
			SetState(Agreement, "cancel");
		}
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

FVals FAgreement::ActionClose_Implementation()
{
	OnKept(*this, [&]
	{
		RefuseIn(*this, {"draft", "cancel"}, LOCTEXT("OnlyConfirmedCloses", "{0} is not confirmed: only a confirmed agreement is closed."));
		for (const FRecordset&& Agreement : InState(*this, {"confirmed"}))
		{
			const FRecordset Waiting = InState(Agreement.Related("purchase_ids"), {"draft", "sent", "to approve"});
			if (!Waiting.IsEmpty())
			{
				throw FError(FLocText::Format(LOCTEXT("RequestsWait", "{0} still has the open request {1}: confirm or cancel it before you close the agreement."), AgreementName(Agreement), AgreementName(Waiting[0])));
			}
			TakePricesBack(Agreement);
			SetState(Agreement, "done");
		}
	});
	return Env().Vals({});
}

#undef LOCTEXT_NAMESPACE
