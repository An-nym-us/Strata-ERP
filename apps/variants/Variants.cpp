// The Variants app: the attributes and their values, what keeps a product with choices out of the stock, and what is left of it
// all when the app goes.
#include "VariantParts.h"

#include <algorithm>

#define LOCTEXT_NAMESPACE "Variants"

using namespace Strata;

namespace
{
	// "#C0392B", as a color is written on a page.
	bool IsColor(std::string_view Text)
	{
		return Text.size() == 7 && Text.front() == '#' && std::ranges::all_of(Text.substr(1), Ascii::IsHexDigit);
	}
} // namespace

FRecordset FProductAttribute::OnCopy_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made = Browse({});
	if (Num() == 1)
	{
		if (!Vals.Has("name"))
		{
			Vals.Set("name", FLocText::Format(LOCTEXT("CopyOf", "{0} (copy)"), Get("name").AsStr()));
		}
		Made = Super(Vals);
	}
	else
	{
		for (const FRecordset& Attribute : *this)
		{
			Made = Made | Base::Copy(Attribute, Vals); // each by itself, for a name of its own
		}
	}
	return Made;
}

void FProductAttributeValue::ComputeFullName_Implementation()
{
	for (FProductAttributeValue& Value : *this)
	{
		const FRecordset Attribute = Value.Related("attribute_id"); // none yet on a line just added
		const std::string Called(Value.Get("name").AsStr());
		Value.Set("full_name", Attribute.IsEmpty() ? Called : FLocText::Format(LOCTEXT("FullName", "{0}: {1}"), Attribute.Get("name").AsStr(), Called));
	}
}

void FProductAttributeValue::CheckColors_Implementation()
{
	for (const FRecordset& Value : *this)
	{
		for (const std::string_view Field : {"html_color", "html_color2"})
		{
			const std::string_view Color = Value.Get(Field).AsStr();
			if (!Color.empty() && !IsColor(Color))
			{
				throw FValidationError(LOCTEXT("OddColor", "A color is written as # and six digits or letters from A to F, such as #C0392B."));
			}
		}
	}
}

bool FProductAttributeValue::KeepAttributeOnWrite_Implementation(FSuper Super, FVals Vals)
{
	bool bDone = false;
	Env().Atomic([&]
	{
		bDone = Super(Vals); // which asks the user's right to change the values
		// access: whether any product has them, of what the user may not see too, in words that name none
		if (Vals.Has("attribute_id") && !Base::Search(Env().Sudo()["product.family.value"], FDomain{{.Field = "value_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}, {.Field = "attribute_id", .OperatorCode = ST_NE, .Value = Vals.Get("attribute_id")}}.WithArchived().Limit(1)).IsEmpty())
		{
			throw FUserError(LOCTEXT("ValueMoved", "A product has this value already, so it stays with its choice. Make a new value instead."));
		}
	});
	return bDone;
}

void Variants::RefuseFamily(const FRecordset& Product)
{
	if (Product.Get("is_family").AsBool())
	{
		// Only who has the button is told to press it.
		const FLocText Said = Product.Env().HasGroup("stock.group_stock_manager") ? LOCTEXT("FamilyMoved", "\"{0}\" comes in several choices. Choose the product of one combination: open \"{0}\" and press \"Choose a Combination\".")
		                                                                          : LOCTEXT("FamilyMovedByUser", "\"{0}\" comes in several choices. Choose the product of one combination, or ask an Inventory administrator to make it.");
		throw FUserError(FLocText::Format(Said, Product.Get("name").AsStr()));
	}
}

void Variants::RefuseFamilies(const FRecordset& Records)
{
	// access: whether the product has choices, asked for the engine's own check of what the user gave it
	const FRecordset Products = Records.Sudo().Mapped("product_id");
	for (const FRecordset&& Product : Products)
	{
		RefuseFamily(Product);
	}
}

void FVariantMove::CheckProduct_Implementation()
{
	Variants::RefuseFamilies(*this);
}
void FVariantMoveLine::CheckProduct_Implementation()
{
	Variants::RefuseFamilies(*this);
}
void FVariantQuant::CheckProduct_Implementation()
{
	Variants::RefuseFamilies(*this);
}
void FVariantLot::CheckProduct_Implementation()
{
	Variants::RefuseFamilies(*this);
}
void FVariantPutawayRule::CheckProduct_Implementation()
{
	Variants::RefuseFamilies(*this);
}
void FVariantStorageCapacity::CheckProduct_Implementation()
{
	Variants::RefuseFamilies(*this);
}
void FVariantReorderingRule::CheckProduct_Implementation()
{
	Variants::RefuseFamilies(*this);
}

// The combinations are ordinary products and stay, with their stock. Without the app they would all be called as their family
// is; and the family itself, which nothing marks any more as one that is never moved, is archived.
void Variants::LeaveNames(const FEnv& Env)
{
	const FRecordset Products = Env.Sudo()["product.product"]; // access: the app is being uninstalled, which is the system's work
	const FKeepingChoices Keeping;
	Products.ForEachBatch(FDomain{{.Field = "family_id", .OperatorCode = ST_NE, .Value = FValue()}}.WithArchived(), 1000, [](const FRecordset& Batch)
	{
		for (const FRecordset&& Combination : Batch)
		{
			Base::Write(Combination, Combination.Env().Vals({{"name", std::string(Base::DisplayName(Combination))}}));
		}
	});
	Base::Write(Base::Search(Products, FDomain{{.Field = "is_family", .OperatorCode = ST_EQ, .Value = true}}), Products.Env().Vals({{"active", false}}));
}

STRATA_APP()
{
	App.Register<FProductAttribute, FProductAttributeValue, FProductFamilyValue, FProductPicture, FVariantProduct, FProductChoice, FVariantMove, FVariantMoveLine, FVariantQuant, FVariantLot, FVariantPutawayRule, FVariantStorageCapacity, FVariantReorderingRule>();
	App.OnUninstall([](FEnv Env)
	{ Variants::LeaveNames(Env); });
}

#undef LOCTEXT_NAMESPACE
