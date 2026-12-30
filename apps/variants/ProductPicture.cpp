// The further pictures of a product: which files are taken, and who may add them.
#include "VariantParts.h"

#include <algorithm>
#include <array>

#define LOCTEXT_NAMESPACE "Variants"

using namespace Strata;

namespace
{
	constexpr int64_t MostPictureBytes = 5 * 1024 * 1024;
	// What every browser shows. The server looked at the first bytes of the file to say which it is.
	constexpr std::array<std::string_view, 4> ShownKinds{{"image/png", "image/jpeg", "image/webp", "image/gif"}};
} // namespace

FRecordset FProductPicture::OnCreate_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made = Browse({});
	Env().Atomic([&]
	{
		Made = Super(Vals);
		Variants::SettleProducts(Variants::HoldProductsOf(Made, "product_id"));
	});
	return Made;
}

bool FProductPicture::OnWrite_Implementation(FSuper Super, FVals Vals)
{
	CheckAccess(EPerm::Write); // first of all: one out of the user's sight is refused like one that is not there
	bool bDone = false;
	Env().Atomic([&]
	{
		const FRecordset Before = Variants::HoldProductsOf(*this, "product_id");
		bDone = Super(Vals);
		// Given to another product, that one's right is asked too.
		Variants::SettleProducts(Before | Variants::HoldProductsOf(*this, "product_id"));
	});
	return bDone;
}

// A file belongs to one record, so a copied record starts without it. A copied picture gets a file of its own, of the same bytes,
// until the engine copies pictures itself (ROADMAP 1068).
FRecordset FProductPicture::OnCopy_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made = Browse({});
	if (Num() != 1)
	{
		for (const FRecordset& One : *this)
		{
			Made = Made | Base::Copy(One, Vals);
		}
		return Made;
	}
	FVals Values = Env().Vals(); // the caller gives the same ones for each picture
	for (const std::string_view Given : {"product_id", "picture", "value_id", "sequence", "alt"})
	{
		if (Vals.Has(Given))
		{
			Values.Set(Given, Vals.Get(Given));
		}
	}
	if (!Vals.Has("picture"))
	{
		// access: the person has to see this picture and to be allowed to make one, asked before the file is touched. Nobody has
		// rights to the rows of files themselves, so that row alone is copied as the system.
		CheckAccess(EPerm::Read);
		Browse({}).CheckAccess(EPerm::Create);
		const FRecordset File = Sudo().Related("picture");
		Values.Set("picture", FValue::Ref(Base::Copy(File, Env().Vals({{"res_model", FValue()}, {"res_field", FValue()}, {"res_id", FValue()}})).Id()));
	}
	Made = Super(Values);
	return Made;
}

void FProductPicture::CheckPicture_Implementation()
{
	for (const FRecordset&& One : Sudo()) // access: a file is read through what it belongs to, and this is the user's own picture
	{
		const FRecordset File = One.Related("picture");
		const bool bShown = std::ranges::find(ShownKinds, File.Get("mimetype").AsStr()) != ShownKinds.end();
		if (!bShown || File.Get("file_size").AsInt() > MostPictureBytes)
		{
			throw FValidationError(LOCTEXT("OddPicture", "A picture of a product is a PNG, JPEG, WebP or GIF file of 5 MB at the most."));
		}
	}
}

#undef LOCTEXT_NAMESPACE
