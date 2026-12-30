// The values of a product: what makes it a family, what is refused, and bringing it and its combinations in line after a change.
#include "VariantParts.h"

#include <algorithm>

#define LOCTEXT_NAMESPACE "Variants"

using namespace Strata;

namespace
{
	thread_local int GKeepingChoices = 0;
	thread_local Variants::FGatheringChanged* GGathering = nullptr;

	bool IsNamedIn(const FRecordset& Product, std::initializer_list<std::string_view> Models)
	{
		return std::ranges::any_of(Models, [&](std::string_view Model)
		{ return !Base::Search(Product.Env()[Model], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}}.WithArchived().Limit(1)).IsEmpty(); });
	}

	// A product can get choices only while it was never moved: what is on the shelf would be of no combination. Nor while it
	// says itself where it is put or when more is ordered: those rules ask for the product of the goods, which is a combination
	// from then on.
	// Asked as the system, of what the user may not see too, in words that name nobody.
	// review: a move that is being made in the same moment and is not saved yet is not seen; its stock is refused later
	void RequireMayBecomeFamily(const FRecordset& Product)
	{
		if (!Product.Related("family_id").IsEmpty())
		{
			throw FUserError(FLocText::Format(LOCTEXT("CombinationAsFamily", "\"{0}\" is one combination of a product already. Add the choice to that product."), std::string(Base::DisplayName(Product))));
		}
		if (IsNamedIn(Product, {"stock.move", "stock.move.line", "stock.quant", "stock.lot"}))
		{
			throw FUserError(FLocText::Format(LOCTEXT("MovedProduct", "\"{0}\" was moved or is in stock already, so it cannot get choices. Make a new product for the choices."), Product.Get("name").AsStr()));
		}
		if (IsNamedIn(Product, {"stock.putaway.rule", "stock.storage.category.capacity", "stock.warehouse.orderpoint"}))
		{
			throw FUserError(FLocText::Format(LOCTEXT("PlacedProduct", "A putaway rule, a storage category or a reordering rule names \"{0}\", and those are for goods of one kind. Take it out there first, then add the choices."), Product.Get("name").AsStr()));
		}
	}

	// Excluded values are the product's own, of another attribute: two of one attribute never stand together anyway.
	void RequireExclusionsFit(const FRecordset& Lines, const Variants::FChoosing& Choosing)
	{
		for (const FRecordset&& Line : Lines)
		{
			const std::optional<Variants::FPlace> Own = Choosing.PlaceOf(Line.Related("value_id").Id());
			for (const FRecordset&& Excluded : Line.Related("excluded_value_ids"))
			{
				const std::optional<Variants::FPlace> Place = Choosing.PlaceOf(Excluded.Id());
				if (!Place || !Own || Place->Question == Own->Question) // untested (without "!Own ||"): a line's own value is always among them
				{
					throw FUserError(FLocText::Format(LOCTEXT("OddExclusion", "\"{0}\" cannot be said not to go with \"{1}\": choose a value of another choice this product has."), Line.Get("name").AsStr(), Excluded.Get("full_name").AsStr()));
				}
			}
		}
	}

	// What there is already has one value of each attribute: a further one would leave it with none.
	void RequireSameAttributes(const FRecordset& Family, size_t Attributes)
	{
		const FRecordset Any = Base::Search(Family.Browse({}), FDomain{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Family.Id())}}.WithArchived().Limit(1));
		if (!Any.IsEmpty() && Any.Related("combination_value_ids").Num() != Attributes)
		{
			throw FUserError(FLocText::Format(LOCTEXT("AttributeAdded", "There are products of \"{0}\" already, made without this choice. Make a new product for it."), Family.Get("name").AsStr()));
		}
	}

	void RequirePicturesFit(const FRecordset& Product, const FRecordset& Lines)
	{
		const FRecordset Pictures = Base::Search(Product.Env()["product.picture"], FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}});
		if (Pictures.Num() > Variants::MostPictures)
		{
			throw FUserError(FLocText::Format(LOCTEXT("ManyPictures", "A product has {0} pictures at the most."), Variants::MostPictures));
		}
		const FRecordset Astray = Pictures.Mapped("value_id") - Lines.Mapped("value_id");
		if (!Astray.IsEmpty())
		{
			throw FUserError(FLocText::Format(LOCTEXT("AstrayPicture", "A picture belongs to \"{0}\", which this product does not have. Choose another value for the picture, or none."), Astray[0].Get("full_name").AsStr()));
		}
	}

	void SettleOne(const FRecordset& Product)
	{
		Variants::HoldFamily(Product);
		const FRecordset Lines = Variants::LinesOf(Product);
		const bool bIsFamily = !Lines.IsEmpty();
		if (bIsFamily != Product.Get("is_family").AsBool())
		{
			if (bIsFamily)
			{
				RequireMayBecomeFamily(Product);
			}
			const Variants::FKeepingChoices Keeping;
			Base::Write(Product, Product.Env().Vals({{"is_family", bIsFamily}}));
		}
		if (bIsFamily)
		{
			// What was read of them before they were kept to this work is read again, as another request left it.
			Product.LockForChange();
			Lines.LockForChange();
			const Variants::FChoosing Choosing = Variants::ChoosingOf(Lines);
			RequireExclusionsFit(Lines, Choosing);
			Choosing.RequireUsable();
			RequireSameAttributes(Product, Choosing.Questions().size());
			Variants::WritePrices(Product, Lines);
		}
		RequirePicturesFit(Product, Lines);
	}

	// A value some product was made with is what that product is: it is not taken away, nor made another one.
	void RequireUnused(const FRecordset& Lines)
	{
		for (const FRecordset&& Line : Lines)
		{
			const FDomain With{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Line.Related("family_id").Id())}, {.Field = "combination_value_ids", .OperatorCode = ST_IN, .Value = FValue::Ids({Line.Related("value_id").Id()})}};
			if (!Base::Search(Line.Env()["product.product"], FDomain(With).WithArchived().Limit(1)).IsEmpty())
			{
				throw FUserError(FLocText::Format(LOCTEXT("ValueInUse", "There are products with \"{0}\" already. Switch \"Offered\" off instead: nobody can choose it any more, and those products stay."), Line.Get("name").AsStr()));
			}
		}
	}

	// Values that leave their product are taken out of what its other values do not go with, those not offered too: nothing
	// is left there to exclude, and who takes a value away would else be refused for a line they did not touch.
	void ForgetValues(const FRecordset& Lines)
	{
		for (const FRecordset&& Line : Lines)
		{
			const FRecordset Value = Line.Related("value_id");
			const FDomain Naming{{.Field = "family_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Line.Related("family_id").Id())}, {.Field = "excluded_value_ids", .OperatorCode = ST_IN, .Value = FValue::Ids({Value.Id()})}};
			Base::Write(Base::Search(Lines.Browse({}), FDomain(Naming).WithArchived()), Lines.Env().Vals({{"excluded_value_ids", FValue::Unlink(Value)}}));
		}
	}
} // namespace

namespace Variants
{
	FKeepingChoices::FKeepingChoices()
	{
		GKeepingChoices += 1;
	}
	FKeepingChoices::~FKeepingChoices()
	{
		GKeepingChoices -= 1;
	}
	bool FKeepingChoices::IsOn()
	{
		return GKeepingChoices > 0;
	}

	FGatheringChanged::FGatheringChanged()
		: Outer(GGathering)
	{
		GGathering = this;
	}
	FGatheringChanged::~FGatheringChanged()
	{
		GGathering = Outer;
	}
	bool FGatheringChanged::Tell(const std::vector<st_id>& More)
	{
		if (!GGathering)
		{
			return false;
		}
		for (const st_id Product : More)
		{
			if (std::ranges::find(GGathering->Products, Product) == GGathering->Products.end()) // untested (always so): settled twice is settled
			{
				GGathering->Products.push_back(Product);
			}
		}
		return true;
	}

	void SettleProducts(const FRecordset& Products)
	{
		if (FGatheringChanged::Tell(Products.Ids()))
		{
			return;
		}
		for (const FRecordset&& Product : Products.Exists())
		{
			SettleOne(Product);
		}
	}

	void HoldFamily(const FRecordset& Family)
	{
		Family.Env().LockKey("product family " + std::to_string(Family.Id()));
	}

	FRecordset HoldProductsOf(const FRecordset& Parts, std::string_view Link)
	{
		// access: of parts the user named; whether they may change the products is asked at once, before anything is done
		const FRecordset Products = Parts.Sudo().Exists().Mapped(Link);
		Parts.Env()["product.product"].Browse(Products.Ids()).CheckAccess(EPerm::Write);
		for (const FRecordset&& Product : Products)
		{
			HoldFamily(Product);
		}
		return Products;
	}
} // namespace Variants

void FProductFamilyValue::ComputeExcludedWords_Implementation()
{
	for (FProductFamilyValue& Line : *this)
	{
		std::string Words;
		for (const FRecordset&& Excluded : Line.Related("excluded_value_ids"))
		{
			Words.append(Words.empty() ? "" : ", ").append(Excluded.Get("full_name").AsStr());
		}
		Line.Set("excluded_words", Words);
	}
}

FRecordset FProductFamilyValue::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made = Browse({});
	Env().Atomic([&]
	{
		Made = Super(Vals);
		Variants::SettleProducts(Variants::HoldProductsOf(Made, "family_id"));
	});
	return Made;
}

bool FProductFamilyValue::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	CheckAccess(EPerm::Write); // first of all: one out of the user's sight is refused like one that is not there
	bool bDone = false;
	Variants::SettleAfter(Env(), [&]
	{
		const FRecordset Products = Variants::HoldProductsOf(*this, "family_id");
		const FRecordset Lines = Sudo().Exists(); // access: the user's right to change their products was asked just above
		if (Vals.Has("value_id"))
		{
			const FRecordset Changed = Lines.Filtered([&](const FRecordset& Line)
			{ return Line.Related("value_id").Id() != Vals.Get("value_id").AsInt(); });
			RequireUnused(Changed);
			ForgetValues(Changed);
		}
		if (Vals.Has("family_id") && std::ranges::any_of(Lines.Ids(), [&](st_id Line)
		{ return Lines.Browse({Line}).Related("family_id").Id() != Vals.Get("family_id").AsInt(); }))
		{
			throw FUserError(LOCTEXT("LineMoved", "A value stays with its product. Add it to the other product instead."));
		}
		bDone = Super(Vals);
		Variants::SettleProducts(Products);
	});
	return bDone;
}

bool FProductFamilyValue::OnUnlink_Implementation(FSuper Super)
{
	CheckAccess(EPerm::Unlink);
	bool bDone = false;
	Variants::SettleAfter(Env(), [&]
	{
		const FRecordset Products = Variants::HoldProductsOf(*this, "family_id");
		const FRecordset Lines = Sudo().Exists(); // access: the user's right to change their products was asked just above
		RequireUnused(Lines);
		ForgetValues(Lines);
		bDone = Super();
		Variants::SettleProducts(Products);
	});
	return bDone;
}

#undef LOCTEXT_NAMESPACE
