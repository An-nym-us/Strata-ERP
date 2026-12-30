// What an operation type has without being told, made by hand or with its warehouse: the numbering of its transfers, the
// warehouse of its company, and the places it works between. And which types are shown: internal transfers only where
// there is more than one place to move goods between.
#include "StockOperationType.h"
#include "StockEngineParts.h"
#include "StockTransferNumber.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/Stock.h"

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	using FLinks = std::pair<std::string_view, std::string_view>;
	constexpr auto TypeLinks = std::to_array<FLinks>({{"warehouse_id", "stock.warehouse"}, {"default_location_src_id", "stock.location"}, {"default_location_dest_id", "stock.location"}, {"return_picking_type_id", "stock.picking.type"}, {"reject_location_id", "stock.location"}, {"sequence_id", "ir.sequence"}, {"company_id", "res.company"}, {"wave_location_ids", "stock.location"}, {"wave_category_ids", "product.category"}});

	// What the numbers of a type's transfers start with: "WH001/IN/", or "IN/" for one of no warehouse.
	std::string PrefixFor(const FRecordset& Type)
	{
		const FRecordset House = Type.Related("warehouse_id");
		const std::string Own = std::string(Type.Get("sequence_code").AsStr()) + "/";
		return House.IsEmpty() ? Own : std::string(House.Get("code").AsStr()) + "/" + Own;
	}

	// Gives the type a numbering of its own, which goes on after the numbers its prefix has given out already: of a warehouse
	// that had this short name before, or of another type. `Type` is read as the system: nobody of Inventory may make a sequence.
	void MakeNumbering(const FRecordset& Type)
	{
		const FEnv& System = Type.Env();
		const st_id Company = Type.Related("company_id").Id();
		const FRecordset House = Type.Related("warehouse_id");
		const std::string Name(Type.Get("name").AsStr());
		const FRecordset Numbering = Base::Create(System["ir.sequence"], System.Vals({{"name", House.IsEmpty() ? Name : std::string(House.Get("name").AsStr()) + " " + Name},
		                                                                              {"prefix", PrefixFor(Type)},
		                                                                              {"padding", 5},
		                                                                              {"company_id", FValue::Ref(Company)}}));
		GoOnAfterGivenOut(Numbering, Company);
		Base::Write(Type, System.Vals({{"sequence_id", FValue::Ref(Numbering.Id())}}));
	}

	// Whether the type counts with the numbering made for it: of its company, and starting as PrefixFor says. One that was
	// chosen or changed by hand keeps what it was given.
	bool CountsWithItsOwn(const FRecordset& Type)
	{
		const FRecordset Numbering = Type.Related("sequence_id");
		return !Numbering.IsEmpty() && Numbering.Get("prefix").AsStr() == PrefixFor(Type) && Numbering.Related("company_id").Id() == Type.Related("company_id").Id();
	}

	// The other operation types that count with the numbering of this one.
	// access: of every company, whoever may see them: a prefix written for one is the prefix of them all.
	FRecordset OthersCountingWith(const FRecordset& Type)
	{
		return Base::Search(Type.Env().Sudo()["stock.picking.type"], FDomain{{.Field = "sequence_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Type.Related("sequence_id").Id())}, {.Field = "id", .OperatorCode = ST_NE, .Value = FValue(Type.Id())}}.WithArchived());
	}

	// Where goods of this kind come from and go to: a vendor, a customer, else the stock of the warehouse; none without one.
	FValue UsualPlace(const FEnv& Env, const FRecordset& Warehouse, std::string_view Code, bool bSource)
	{
		if (Code == (bSource ? "incoming" : "outgoing"))
		{
			return FValue::Ref(Env.Sudo().Ref(bSource ? "stock.stock_location_suppliers" : "stock.stock_location_customers").Id());
		}
		return Warehouse.IsEmpty() ? FValue() : LinkOrNone(Warehouse.Related("lot_stock_id").Id());
	}

	FRecordset FirstWarehouseOf(const FEnv& Env, st_id Company)
	{
		return Base::Search(Env["stock.warehouse"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Company)}}.Limit(1));
	}

	// What was left out: the company is its warehouse's, else the one at work; the warehouse the company's first; the places
	// the usual ones. A warehouse given as none stays none.
	void FillOperation(const FRecordset& Types, FVals& Vals)
	{
		const FEnv& UserEnv = Types.Env();
		const bool bHouseGiven = Vals.Has("warehouse_id");
		if (!Vals.Has("company_id") && bHouseGiven && !Vals.Get("warehouse_id").IsNull())
		{
			Vals.Set("company_id", FValue::Ref(UserEnv["stock.warehouse"].Browse({Vals.Get("warehouse_id").AsInt()}).Related("company_id").Id()));
		}
		const st_id Company = Vals.Has("company_id") && !Vals.Get("company_id").IsNull() ? Vals.Get("company_id").AsInt() : UserEnv.Company().Id();
		if (!bHouseGiven)
		{
			Vals.Set("warehouse_id", LinkOrNone(FirstWarehouseOf(UserEnv, Company).Id()));
		}
		const FRecordset House = UserEnv["stock.warehouse"].Browse(Vals.Get("warehouse_id").IsNull() ? std::vector<st_id>{} : std::vector<st_id>{Vals.Get("warehouse_id").AsInt()});
		const std::string Code((Vals.Has("code") ? Vals.Get("code") : Base::DefaultGet(Types).Get("code")).AsStr());
		for (const auto& [Field, bSource] : {std::pair{"default_location_src_id", true}, std::pair{"default_location_dest_id", false}})
		{
			if (!Vals.Has(Field) || Vals.Get(Field).IsNull())
			{
				Vals.Set(Field, UsualPlace(UserEnv, House, Code, bSource));
			}
		}
	}

	// Those whose transfers are numbered as a type's of this code would be: of its warehouse and company.
	FDomain WithCode(const FRecordset& Type, std::string_view Code)
	{
		return FDomain{{.Field = "sequence_code", .OperatorCode = ST_EQ, .Value = Code}, {.Field = "warehouse_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Type.Related("warehouse_id").Id())}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = LinkOrNone(Type.Related("company_id").Id())}};
	}

	// The code of a type's copy, one that no type of the same warehouse has: "LOAN (copy)", then "LOAN (copy 2)".
	// access: of every type of the company, whoever may see it: two of one code give the same numbers.
	std::string_view CodeOfCopy(const FRecordset& Type)
	{
		const FRecordset Whole = Type.Sudo();
		const std::string Own(Whole.Get("sequence_code").AsStr());
		const auto IsTaken = [&](const std::string& Code)
		{ return !Base::Search(Whole.Env()["stock.picking.type"], WithCode(Whole, Code).WithArchived().Limit(1)).IsEmpty(); };
		std::string Code = FLocText::Format(LOCTEXT("CopyOfCode", "{0} (copy)"), Own);
		for (int Nth = 2; IsTaken(Code); ++Nth)
		{
			Code = FLocText::Format(LOCTEXT("NthCopyOfCode", "{0} (copy {1})"), Own, Nth);
		}
		return Type.Env().Hold(Code);
	}

	bool UsesStorageLocations(const FEnv& Env)
	{
		return Env.Setting("group_stock_multi_locations").AsBool();
	}

	// Whether goods pass from place to place in the warehouse on their way in or out, whatever the setting says.
	bool TakesSteps(const FRecordset& Warehouse)
	{
		return Warehouse.Get("reception_steps").AsStr() != "one_step" || Warehouse.Get("delivery_steps").AsStr() != "ship_only";
	}
} // namespace

FRecordset Stock::TypesCountingThemselves(const FRecordset& Warehouses)
{
	const FDomain Of{{.Field = "warehouse_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Warehouses)}};
	return Base::Search(Warehouses.Env().Sudo()["stock.picking.type"], FDomain(Of).WithArchived()).Filtered(CountsWithItsOwn);
}

void Stock::RenewPrefixes(const FRecordset& Types)
{
	for (const FRecordset&& Type : Types)
	{
		if (!OthersCountingWith(Type).IsEmpty())
		{
			MakeNumbering(Type); // the others go on under the prefix they have
			continue;
		}
		const FRecordset Numbering = Type.Related("sequence_id");
		Base::Write(Numbering, Type.Env().Vals({{"prefix", PrefixFor(Type)}}));
		GoOnAfterGivenOut(Numbering, Type.Related("company_id").Id());
	}
}

bool Stock::ShowsInternalTransfers(const FRecordset& Warehouse)
{
	return UsesStorageLocations(Warehouse.Env()) || TakesSteps(Warehouse);
}

void Stock::FollowPlaces(const FRecordset& Warehouse)
{
	const FRecordset Internal = Warehouse.Related("int_type_id");
	const bool bShown = ShowsInternalTransfers(Warehouse);
	if (!Internal.IsEmpty() && Internal.Get("active").AsBool() != bShown)
	{
		Base::Write(Internal, Warehouse.Env().Vals({{"active", bShown}}));
	}
}

// ---- what a type is made with ----

// A type into a place the user may not see would move stock out of their sight on the next order: what is given is asked
// first, and one not seen is answered as one not there (StockEngine::RequireGivenSeen).
FRecordset FStockPickingType::MakeWhole_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, TypeLinks);
	FillOperation(*this, Vals);
	FRecordset Made;
	Env().Atomic([&]
	{
		Made = Super(Vals);
		// access: the right to make the type was asked by Super; its numbering follows from it
		for (const FRecordset&& Type : Made.Sudo())
		{
			if (Type.Related("sequence_id").IsEmpty())
			{
				MakeNumbering(Type);
			}
		}
	});
	return Made;
}

bool FStockPickingType::KeepNumbering_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, TypeLinks);
	RequireSeen(*this); // as one that is not there, before anything is said of its company
	const FRecordset System = Sudo();
	if (Vals.Has("company_id") && !System.Filtered([&](const FRecordset& Type)
	{ return Type.Related("company_id").Id() != Vals.Get("company_id").AsInt(); })
	                                   .IsEmpty())
	{
		throw FError(LOCTEXT("TypeCompanyChanged", "An operation type stays in its company: archive this one and make another in the other company."));
	}
	const bool bRenames = Vals.Has("sequence_code") || Vals.Has("warehouse_id");
	const FRecordset Counting = bRenames ? System.Filtered(CountsWithItsOwn) : System.Browse(std::vector<st_id>{});
	bool bDone = false;
	Env().Atomic([&]
	{
		bDone = Super(Vals);
		Stock::RenewPrefixes(Counting);
	});
	return bDone;
}

// A copy counts by itself, and under a code of its own: two types with the same one would give the same numbers.
FRecordset FStockPickingType::CopyWithOwnCode_Implementation(FSuper Super, FVals Vals)
{
	RequireSeen(*this); // as one that is not there, before its code is read
	const bool bOwnCode = !Vals.Has("sequence_code");
	if (Num() > 1)
	{
		FRecordset Copies = Env()[Model()].Browse(std::vector<st_id>{});
		for (const FRecordset& Type : *this)
		{
			if (bOwnCode)
			{
				Vals.Set("sequence_code", CodeOfCopy(Type)); // `Vals` is the same for all of them
			}
			Copies = Copies | Base::Copy(Type, Vals);
		}
		return Copies;
	}
	if (bOwnCode && !IsEmpty())
	{
		Vals.Set("sequence_code", CodeOfCopy(*this));
	}
	return Super(Vals);
}

void FStockPickingType::CheckPlaces_Implementation()
{
	for (const FRecordset& Type : *this)
	{
		if (Type.Get("default_location_src_id").IsNull() || Type.Get("default_location_dest_id").IsNull())
		{
			throw FError(LOCTEXT("TypeWithoutPlaces", "Say where this operation takes goods from and where it brings them, or choose its warehouse."));
		}
	}
}

FValue FStockPickingType::DefaultWarehouse_Implementation()
{
	return LinkOrNone(FirstWarehouseOf(Env(), Env().Company().Id()).Id());
}

// ---- what the form proposes ----

void FStockPickingType::ProposePlaces()
{
	const std::string Kind(Get("code").AsStr());
	const FRecordset House = Related("warehouse_id");
	Set("default_location_src_id", UsualPlace(Env(), House, Kind, true));
	Set("default_location_dest_id", UsualPlace(Env(), House, Kind, false));
}

FVals FStockPickingType::OnchangeOperation_Implementation()
{
	ProposePlaces();
	if (Get("code").AsStr() == "internal" && !UsesStorageLocations(Env()))
	{
		return Env().Vals({{"title", LOCTEXT("InternalWithoutPlacesTitle", "Storage Locations are off").ToString()},
		                   {"message", LOCTEXT("InternalWithoutPlaces", "An internal transfer moves goods from one place to another. Turn on Storage Locations in Inventory's settings to have more than one.").ToString()}});
	}
	return Env().Vals();
}

void FStockPickingType::OnchangeCompany_Implementation()
{
	const FRecordset Company = Related("company_id");
	if (!Company.IsEmpty() && Related("warehouse_id").Related("company_id").Id() != Company.Id())
	{
		Set("warehouse_id", LinkOrNone(FirstWarehouseOf(Env(), Company.Id()).Id()));
		ProposePlaces();
	}
}

FVals FStockPickingType::OnchangeSequenceCode_Implementation()
{
	const std::string Prefix(Get("sequence_code").AsStr());
	if (Prefix.empty())
	{
		return Env().Vals();
	}
	const FRecordset Other = Base::Search(Env()["stock.picking.type"], (WithCode(*this, Prefix) && FDomain{{.Field = "id", .OperatorCode = ST_NE, .Value = FValue(Id())}}).WithArchived().Limit(1));
	if (Other.IsEmpty())
	{
		return Env().Vals();
	}
	return Env().Vals({{"title", LOCTEXT("CodeTakenTitle", "This prefix is used already").ToString()},
	                   {"message", Env().Hold(FLocText::Format(LOCTEXT("CodeTaken", "The transfers of \"{0}\" start with it too, so two transfers could have the same number. Choose another one."), Base::DisplayName(Other)))}});
}

// ---- types of versions before, and the setting ----

namespace
{
	// The places a type was left without, both in one write, for one alone is refused (CheckPlaces). One of no warehouse gets
	// those of its company's first; where there is none, the type stays as it is.
	void FillPlaces(const FRecordset& Type)
	{
		if (!Type.Get("default_location_src_id").IsNull() && !Type.Get("default_location_dest_id").IsNull())
		{
			return;
		}
		const FRecordset Own = Type.Related("warehouse_id");
		const FRecordset House = Own.IsEmpty() ? FirstWarehouseOf(Type.Env(), Type.Related("company_id").Id()) : Own;
		const std::string Kind(Type.Get("code").AsStr());
		FVals Places = Type.Env().Vals();
		for (const auto& [Field, bSource] : {std::pair{"default_location_src_id", true}, std::pair{"default_location_dest_id", false}})
		{
			const FValue Given = Type.Get(Field);
			const FValue Place = Given.IsNull() ? UsualPlace(Type.Env(), House, Kind, bSource) : Given;
			if (Place.IsNull())
			{
				return;
			}
			if (Given.IsNull())
			{
				Places.Set(Field, Place);
			}
		}
		Base::Write(Type, Places);
	}

	// A numbering for a type that has none, and one of its own for a copy: the version before let it count with the numbering
	// of its original. One that was put on another type's numbering by hand has another code, and stays there.
	void GiveNumbering(const FRecordset& Type)
	{
		const auto IsOriginal = [&](const FRecordset& Other)
		{ return Other.Id() < Type.Id() && PrefixFor(Other) == PrefixFor(Type); };
		if (Type.Related("sequence_id").IsEmpty() || (CountsWithItsOwn(Type) && !OthersCountingWith(Type).Filtered(IsOriginal).IsEmpty()))
		{
			MakeNumbering(Type);
		}
	}
} // namespace

// What a type was saved with in the version before never stops the upgrade: one that cannot be completed, of a warehouse in
// another company or with a prefix no numbering can have, stays as it is and does what it did.
void FStockPickingType::BringUpToDate_Implementation()
{
	const FEnv System = Env().Sudo();
	const FRecordset All = Base::Search(System["stock.picking.type"], FDomain().OrderBy("id").WithArchived());
	for (const FRecordset&& Type : All)
	{
		for (const auto Complete : {GiveNumbering, FillPlaces})
		{
			try
			{
				System.Atomic([&]
				{ Complete(Type); });
			}
			catch (const FError&)
			{
				continue; // taken back
			}
		}
	}
}

void Stock::FollowStorageLocations(const FEnv& System)
{
	for (const FRecordset&& Warehouse : Base::Search(System["stock.warehouse"], FDomain()))
	{
		if (!TakesSteps(Warehouse)) // the others show them with the setting and without it
		{
			FollowPlaces(Warehouse);
		}
	}
}

bool FStockSettings::OnSetValues_Implementation(FSuper Super, FVals Vals)
{
	const bool bBefore = UsesStorageLocations(Env());
	const bool bDone = Super(Vals);
	if (UsesStorageLocations(Env()) != bBefore)
	{
		// access: whoever may change the setting was let by Super; what it shows and hides is the same for every company
		Stock::FollowStorageLocations(Env().Sudo());
	}
	return bDone;
}

#undef LOCTEXT_NAMESPACE
