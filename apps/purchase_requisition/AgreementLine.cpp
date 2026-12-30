// The lines of an agreement: what a chosen product brings with it, how much of it was ordered since, and the vendor's price
// that follows a line of a confirmed blanket order.
#include "PurchaseAgreement.h"

#include "Strata/Base.h"
#include "Strata/Model.h"

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include <purchase/FormFilled.h>
#include <purchase/PurchasePrices.h>
#include <stock/Stock.h>

using namespace Strata;

#define LOCTEXT_NAMESPACE "PurchaseAgreement"

constinit thread_local bool Purchase::FFormFilled::bOn = false;

namespace
{
	// Whom a template's line is priced for.
	struct FTerms
	{
		FValue Vendor, Company, Currency;
		FDateValue Day{};
	};
	FTerms TermsOf(const FRecordset& Agreement)
	{
		const FValue Begins = Agreement.Get("date_start");
		return {.Vendor = Agreement.Get("vendor_id"), .Company = Agreement.Get("company_id"), .Currency = Agreement.Get("currency_id"), .Day = Begins.IsNull() ? FDateValue::Today() : Begins.AsDate()};
	}
	// What one of the line's unit costs there now.
	FValue ListedPrice(const FRecordset& Line, const FTerms& Terms)
	{
		return FValue(Line.Related("product_id").Call(Purchase::VendorPrice, Line.Env().Vals({{"vendor", Terms.Vendor}, {"quantity", Line.Get("product_qty")}, {"unit", Line.Get("uom_id")}, {"company", Terms.Company}, {"currency", Terms.Currency}, {"day", FValue(Terms.Day)}})));
	}
	// Whether nobody typed a price in place of the one filled in.
	bool HasFilledPrice(const FRecordset& Line)
	{
		return std::abs(Line.Get("price_unit").AsFloat() - Line.Get("technical_price_unit").AsFloat()) < 0.00005;
	}
	void TakeListed(const FRecordset& Line, const FTerms& Terms)
	{
		const FValue Price = ListedPrice(Line, Terms);
		Base::Write(Line, Line.Env().Vals({{"price_unit", Price}, {"technical_price_unit", Price}}));
	}
	// A line in a form says what the price list does while the form shows a template that is a draft (views/agreement_views.xml
	// gives along what it shows).
	void TakeListedInForm(const FRecordset& Line)
	{
		const FEnv Env = Line.Env();
		const FRecordset Unit = Line.Related("uom_id");
		const FRecordset Product = Line.Related("product_id");
		const bool bPriced = Env.Context("agreement_type").Raw.type == ST_STR && Env.Context("agreement_type").AsStr() == "purchase_template" && Env.Context("agreement_state").AsStr() == "draft";
		if (!bPriced || Product.IsEmpty() || Unit.IsEmpty() || Unit.Related("category_id").Id() != Product.Related("uom_id").Related("category_id").Id())
		{
			return; // the save says what is wrong with it
		}
		const FValue Company = Env.Context("agreement_company");
		const FValue Currency = Env.Context("agreement_currency");
		TakeListed(Line, {.Vendor = Env.Context("agreement_vendor"), .Company = Company.IsNull() ? FValue::Ref(Env.Company().Id()) : Company, .Currency = Currency.IsNull() ? Env.Company().Get("currency_id") : Currency, .Day = FDateValue::Today()});
	}

	// The agreements of lines that are about to change: the user may change them, and nobody confirms or closes them meanwhile.
	void KeepForLines(const FRecordset& Agreements)
	{
		Agreements.CheckAccess(EPerm::Write);
		Agreements.Sudo().LockForChange(); // access: kept to this work alone, once the user may change them
		for (const FRecordset&& Agreement : Agreements)
		{
			const std::string_view State = Agreement.Get("state").AsStr();
			if (State == "done" || State == "cancel")
			{
				throw FError(FLocText::Format(LOCTEXT("LinesStay", "{0} is closed or cancelled: its lines stay as they are."), std::string(Agreement.Get("name").AsStr())));
			}
		}
	}
	bool SetsPrice(const FRecordset& Line)
	{
		return Agreement::SetsPrices(Line.Related("requisition_id"));
	}
} // namespace

void Agreement::AddPrices(const FRecordset& Lines)
{
	const FEnv Env = Lines.Env();
	for (const FRecordset&& Line : Lines)
	{
		const FRecordset Agreement = Line.Related("requisition_id");
		Base::Create(Env["product.supplierinfo"], Env.Vals({{"partner_id", Agreement.Get("vendor_id")},
		                                                    {"product_id", Line.Get("product_id")},
		                                                    {"uom_id", Line.Get("uom_id")},
		                                                    {"price", Line.Get("price_unit")},
		                                                    {"currency_id", Agreement.Get("currency_id")},
		                                                    {"company_id", Agreement.Get("company_id")},
		                                                    {"purchase_requisition_line_id", FValue::Ref(Line.Id())}}));
	}
}

void Agreement::RequirePrice(const FRecordset& Lines)
{
	for (const FRecordset&& Line : Lines)
	{
		if (Line.Get("price_unit").AsFloat() < 0.00005)
		{
			throw FError(FLocText::Format(LOCTEXT("PriceMissing", "{0} has no price: a blanket order says what the vendor charges for it."), std::string(Line.Related("product_id").Get("name").AsStr())));
		}
	}
}

void Agreement::FollowPriceList(const FRecordset& Lines)
{
	for (const FRecordset&& Line : Lines.Filtered(HasFilledPrice))
	{
		TakeListed(Line, TermsOf(Line.Related("requisition_id")));
	}
}

void FAgreementLine::ComputeSubtotal_Implementation()
{
	for (const FAgreementLine& Line : *this)
	{
		const double Amount = Line.ProductQty * Line.PriceUnit;
		const FRecordset Currency = Line.Related("currency_id");
		Line.PriceSubtotal = Currency.IsEmpty() ? Amount : Cast<FResCurrency>(Currency).Round(Amount);
	}
}

// A product that stands on several lines is counted on the first, as in Odoo.
void FAgreementLine::ComputeOrdered_Implementation()
{
	for (const FAgreementLine& Line : *this)
	{
		const FValue Agreement = Line.Get("requisition_id");
		const FValue Product = Line.Get("product_id");
		const FRecordset Unit = Line.Related("uom_id");
		double Ordered = 0;
		if (!Agreement.IsNull() && !Product.IsNull() && !Unit.IsEmpty() &&
		    Base::Search(Env()["purchase.requisition.line"], FDomain{{.Field = "requisition_id", .OperatorCode = ST_EQ, .Value = Agreement}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = Product}}.Limit(1)).Id() == Line.Id())
		{
			for (const FRecordset&& Bought : Base::Search(Env()["purchase.order.line"], FDomain{{.Field = "order_id.requisition_id", .OperatorCode = ST_EQ, .Value = Agreement}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = Product}} && FDomain::In("state", {"purchase", "locked"})))
			{
				Ordered += Cast<FUnitOfMeasure>(Bought.Related("uom_id")).ComputeQuantity(Bought.Get("product_qty").AsFloat(), Unit, false);
			}
		}
		Line.QtyOrdered = Ordered;
	}
}

void FAgreementLine::CheckProduct_Implementation()
{
	for (const FRecordset& Line : *this)
	{
		const FRecordset Product = Line.Sudo().Related("product_id"); // access: whether it is bought and how it is measured is all that is asked
		const std::string Name(Product.Get("name").AsStr());
		Product.Call(Stock::CheckMayBeOrdered);
		if (!Product.Get("purchase_ok").AsBool() || Product.Get("type").AsStr() == "combo")
		{
			throw FError(FLocText::Format(LOCTEXT("NotBought", "{0} is not a product that is bought: see \"Can be Purchased\" on the product."), Name));
		}
		if (Line.Sudo().Related("uom_id").Related("category_id").Id() != Product.Related("uom_id").Related("category_id").Id())
		{
			throw FError(FLocText::Format(LOCTEXT("OtherKindOfUnit", "{0} is not measured in that unit: choose one of the same kind as {1}."), Name, std::string(Product.Related("uom_id").Get("name").AsStr())));
		}
	}
}

void FAgreementLine::OnchangeProduct_Implementation()
{
	const Purchase::FFormFilled Typing;
	for (const FAgreementLine& Line : *this)
	{
		Line.UomId = Line.Related("product_id").Related("uom_id");
		Line.PriceUnit = 0.0;
		Line.TechnicalPriceUnit = 0.0;
		TakeListedInForm(Line);
	}
}

void FAgreementLine::OnchangeQuantity_Implementation()
{
	const Purchase::FFormFilled Typing;
	for (const FRecordset& Line : *this)
	{
		if (HasFilledPrice(Line))
		{
			TakeListedInForm(Line);
		}
	}
}

FRecordset FAgreementLine::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FValue Said = Vals.Has("requisition_id") ? Vals.Get("requisition_id") : Env().Context("default_requisition_id");
	const FRecordset Agreement = Env()["purchase.requisition"].Browse(Said.IsNull() ? std::vector<st_id>{} : std::vector<st_id>{Said.AsInt()});
	if (!Vals.Has("uom_id") && !Vals.Get("product_id").IsNull())
	{
		Vals.Set("uom_id", Env()["product.product"].Browse({Vals.Get("product_id").AsInt()}).Get("uom_id"));
	}
	FRecordset Made;
	Env().Atomic([&]
	{
		KeepForLines(Agreement);
		Made = Super(Vals);
		if (!Vals.Has("price_unit") && Agreement::FollowsPriceList(Agreement))
		{
			Agreement::FollowPriceList(Made);
		}
		if (SetsPrice(Made))
		{
			Agreement::RequirePrice(Made);
			Agreement::AddPrices(Made);
		}
	});
	return Made;
}

bool FAgreementLine::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (Purchase::FFormFilled::IsOn())
	{
		return Super(Vals); // a line that is only typed has no agreement to ask yet
	}
	CheckAccess(EPerm::Write);
	bool bDone = false;
	Env().Atomic([&]
	{
		KeepForLines(Mapped("requisition_id"));
		for (const FRecordset& Line : *this)
		{
			if (Vals.Has("requisition_id") && Vals.Get("requisition_id").AsInt() != Line.Related("requisition_id").Id())
			{
				throw FError(LOCTEXT("LineStays", "A line stays with its agreement. Add another line there instead."));
			}
		}
		bDone = Super(Vals);
		if (!Vals.Has("price_unit") && (Vals.Has("product_id") || Vals.Has("product_qty") || Vals.Has("uom_id")))
		{
			Agreement::FollowPriceList(FRecordset::Filtered([](const FRecordset& Line)
			{ return Agreement::FollowsPriceList(Line.Related("requisition_id")); }));
		}
		for (const FRecordset&& Line : FRecordset::Filtered(SetsPrice))
		{
			Agreement::RequirePrice(Line);
			Base::Write(Line.Related("supplier_info_ids"), Env().Vals({{"product_id", Line.Get("product_id")}, {"uom_id", Line.Get("uom_id")}, {"price", Line.Get("price_unit")}}));
		}
	});
	return bDone;
}

bool FAgreementLine::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink);
	bool bDone = false;
	Env().Atomic([&]
	{
		const FRecordset Agreements = Mapped("requisition_id");
		Agreements.Sudo().LockForChange(); // access: kept to this work alone, once the user may delete the lines
		if (!Agreements.Filtered([](const FRecordset& Agreement)
		{ return Agreement.Get("state").AsStr() == "done"; })
		         .IsEmpty())
		{
			throw FError(LOCTEXT("ClosedLinesStay", "The lines of a closed agreement are not deleted."));
		}
		bDone = Super(); // the vendor's price goes with its line
	});
	return bDone;
}

#undef LOCTEXT_NAMESPACE
