// Products stored by lot or serial, the dates of lots and who is told of them, and what a validation asks of the lots of
// its lines: a number for each, a serial for one piece alone and never on hand twice. And what a line used up of a
// consignment vendor's stock.
#include "StockLots.h"
#include "StockEngineParts.h"
#include "StockSeen.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_sequence.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

bool Stock::MayCreateLots(const FRecordset& OperationType)
{
	return OperationType.IsEmpty() || OperationType.Get("use_create_lots").AsBool();
}

namespace StockEngine
{
	namespace
	{
		std::string StoredBy(const FRecordset& Product)
		{
			return std::string(Product.Get("store_by").AsStr());
		}
		// access: asked as the system, as the switch is one for every company; only whether there is any is told.
		bool HoldsGoodsOfOthers(const FEnv& Where)
		{
			const FDomain Kept = FDomain{{.Field = "location_id.usage", .OperatorCode = ST_EQ, .Value = "internal"}} || FDomain{{.Field = "location_id.usage", .OperatorCode = ST_EQ, .Value = "transit"}};
			return !Base::Search(Where.Sudo()["stock.quant"], (Kept && FDomain{{.Field = "owner_id", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}}).Limit(1)).IsEmpty();
		}
	} // namespace

	std::string WithoutSpacesAround(std::string_view Text)
	{
		std::string Out(Text);
		Out.erase(0, Out.find_first_not_of(" \t\r\n"));
		Out.erase(Out.find_last_not_of(" \t\r\n") + 1);
		return Out;
	}
	bool UsesLots(const FEnv& Env)
	{
		return Env.Sudo().Setting("group_stock_production_lot").AsBool();
	}

	FValue PastDateOf(const FRecordset& Lot)
	{
		const FValue Expires = ValueIn(Lot, "expiration_date");
		const FValue Goes = ValueIn(Lot, "removal_date");
		const auto IsPast = [](const FValue& Day) noexcept
		{ return !Day.IsNull() && Day.AsDatetime().Micros <= Now().Micros; };
		if (!UsesLots(Lot.Env()))
		{
			return {};
		}
		if (IsPast(Expires))
		{
			return {"expired"};
		}
		return IsPast(Goes) ? FValue("removal") : FValue();
	}

	void RequireNoNumberedProducts(const FEnv& Where)
	{
		// Read as the system: the switch is one for every company, so a product of any of them keeps it on.
		if (!Base::Search(Where.Sudo()["product.product"], (FDomain{{.Field = "store_by", .OperatorCode = ST_EQ, .Value = "lot"}} || FDomain{{.Field = "store_by", .OperatorCode = ST_EQ, .Value = "serial"}}).WithArchived().Limit(1)).IsEmpty())
		{
			throw FError(LOCTEXT("LotsInUse", "Lots and serial numbers cannot be switched off while products are stored by them, archived products too. Store those products by quantity first."));
		}
	}
	void RequireNoGoodsOfOthers(const FEnv& Where)
	{
		if (HoldsGoodsOfOthers(Where))
		{
			throw FError(LOCTEXT("OwnersInUse", "Consignment cannot be switched off while goods of somebody else are in stock: no screen would say whose they are. Return them or use them up first."));
		}
	}
	bool CountsProduct(const FRecordset& Product)
	{
		return std::string(Product.Get("type").AsStr()) == "consu" && StoredBy(Product) != "untracked";
	}
	bool IsSerial(const FRecordset& Product)
	{
		return CountsProduct(Product) && StoredBy(Product) == "serial";
	}
	bool IsNumbered(const FRecordset& Product)
	{
		return CountsProduct(Product) && (StoredBy(Product) == "lot" || StoredBy(Product) == "serial");
	}
	bool CountsStock(const FRecordset& One, std::string_view Link)
	{
		// Read as the system: whether a quant is kept is the same for everyone.
		const FRecordset System = One.Sudo();
		return KeepsStock(System.Related(Link)) && CountsProduct(System.Related("product_id"));
	}

	namespace
	{
		void AddName(std::string& Names, const std::string& Name)
		{
			if (("\n" + Names + "\n").find("\n" + Name + "\n") == std::string::npos)
			{
				Names += (Names.empty() ? "" : "\n") + Name;
			}
		}
		// Whether a line of a numbered product may go without a number: its operation neither makes nor uses lots, or it
		// writes off stock that has none.
		bool MayGoUnnumbered(const FRecordset& Line, const FRecordset& Type)
		{
			const bool bNoLots = !Type.IsEmpty() && !Type.Get("use_create_lots").AsBool() && !Type.Get("use_existing_lots").AsBool();
			return bNoLots || (CountsStock(Line, "location_id") && std::string(Line.Related("location_dest_id").Get("usage").AsStr()) == "inventory");
		}
		std::string LotNameOf(const FRecordset& Line)
		{
			return WithoutSpacesAround(Line.Get("lot_name").AsStr());
		}
		// The lot the line's lot name says, of its product and company or of no company: the one there is, or one made in the
		// user's own name where the operation makes lots; none when it may not be made.
		FRecordset LotNamedBy(const FRecordset& Line, const std::string& Name, bool bMayCreate)
		{
			const FRecordset Lots = Line.Env()["stock.lot"];
			const FDomain Ours = FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Line.Get("company_id")}};
			if (const FRecordset Found = Base::Search(Lots, (FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = Line.Get("product_id")}, {.Field = "name", .OperatorCode = ST_EQ, .Value = FValue(std::string_view(Name))}} && Ours).Limit(1)); !Found.IsEmpty() || !bMayCreate)
			{
				return Found;
			}
			FVals Values = Line.Env().Vals({{"name", FValue(std::string_view(Name))}, {"product_id", Line.Get("product_id")}, {"company_id", Line.Get("company_id")}});
			if (!Line.Get("expiration_date").IsNull() && Line.Sudo().Related("product_id").Get("use_expiration_date").AsBool()) // others have no dates
			{
				Values.Set("expiration_date", Line.Get("expiration_date"));
			}
			return Base::Create(Lots, Values);
		}
	} // namespace

	namespace
	{
		// The operation whose rules a line goes by. A correction moves what its transfer should have, by that transfer's.
		FRecordset OperationOf(const FRecordset& Line)
		{
			const FRecordset Move = Line.Sudo().Related("move_id");
			const FRecordset Correction = Move.Related("correction_id");
			return Correction.IsEmpty() ? Move.Related("picking_type_id") : Correction.Related("picking_id").Related("picking_type_id");
		}
	} // namespace

	// speed: a search, and for a new lot a create, for each line that says a lot's name
	void GiveLinesTheirLots(const FRecordset& Lines)
	{
		std::string Unnumbered;
		std::string NotOnePiece;
		std::vector<st_id> Serials;
		std::vector<std::pair<FRecordset, st_id>> Named; // the lines that say a lot's name, with the lot
		for (const FRecordset&& Line : Lines)
		{
			const FRecordset Product = Line.Sudo().Related("product_id");
			const FRecordset Type = OperationOf(Line);
			if (!IsNumbered(Product))
			{
				continue;
			}
			st_id LotId = IdIn(Line, "lot_id");
			if (LotId == 0)
			{
				const std::string Name = LotNameOf(Line);
				const FRecordset Lot = Name.empty() ? Line.Env()["stock.lot"] : LotNamedBy(Line, Name, Stock::MayCreateLots(Type));
				if (Lot.IsEmpty())
				{
					if (!Name.empty() || !MayGoUnnumbered(Line, Type))
					{
						AddName(Unnumbered, NameForUser(Line.Env(), Product));
					}
					continue;
				}
				LotId = Lot.Id();
				Named.emplace_back(Line, LotId);
			}
			if (IsSerial(Product))
			{
				Serials.push_back(LotId);
				if (!IsAboutZero(Line.Get("quantity_product_uom").AsFloat() - 1))
				{
					AddName(NotOnePiece, NameForUser(Line.Env(), Product));
				}
			}
		}
		if (!Unnumbered.empty())
		{
			throw FError(FLocText::Format(LOCTEXT("LotNeeded", "A lot or serial number that is there already, or that this operation may make, is needed for:\n{0}"), Unnumbered));
		}
		if (!NotOnePiece.empty())
		{
			throw FError(FLocText::Format(LOCTEXT("SerialOnePiece", "Each serial number is one piece. Give every piece a line of its own for:\n{0}"), NotOnePiece));
		}
		// Kept as the system: who may move them was asked of their lines and places.
		Lines.Env().Sudo()["stock.lot"].Browse(Serials).LockForChange();
		for (const auto& [Line, LotId] : Named) // after the lots are kept: a line's write may keep quants
		{
			Base::Write(Line, Line.Env().Vals({{"lot_id", FValue::Ref(LotId)}}));
		}
	}

	void RefuseSerialsTwice(const FRecordset& Lines)
	{
		std::vector<st_id> Brought;
		for (const FRecordset&& Line : Lines.Sudo())
		{
			if (IsSerial(Line.Related("product_id")) && !Line.Get("lot_id").IsNull() && CountsStock(Line, "location_dest_id"))
			{
				Brought.push_back(IdIn(Line, "lot_id"));
			}
		}
		// access: whoever moves the serial was asked for its lot and places; that it lies elsewhere too is counted over
		// every place, and only its number is said.
		const FRecordset Quants = Lines.Env().Sudo()["stock.quant"];
		std::string Twice;
		for (const std::vector<FValue>& Row : Quants.ReadGroup(FDomain{{.Field = "lot_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Brought)}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}}, {"lot_id"}, {"quantity:sum"}))
		{
			if (Row.at(1).AsFloat() > 1 + (QuantityStep / 2)) // untested (> as >=): pieces are whole
			{
				AddName(Twice, NameForUser(Lines.Env(), Lines.Env()["stock.lot"].Browse({Row.at(0).AsInt()})));
			}
		}
		if (!Twice.empty())
		{
			throw FError(FLocText::Format(LOCTEXT("SerialTwice", "A serial number is one piece and cannot be in stock twice. These are in stock already:\n{0}"), Twice));
		}
	}

	FRecordset LotsStillAsked(const FRecordset& Move)
	{
		const FRecordset Asked = AllLinked(Move, "restrict_lot_ids");
		return IsSerial(Move.Sudo().Related("product_id")) ? Asked - AllLinked(AllLinked(Move, "move_line_ids"), "lot_id") : Asked;
	}

	namespace
	{
		// Where stock is used up: with a customer, in a production, or lost.
		bool UsesUp(const FRecordset& Place)
		{
			const std::string Usage(Place.Get("usage").AsStr());
			return Usage == "customer" || Usage == "production" || Usage == "inventory";
		}
	} // namespace

	void NoteConsigned(const FRecordset& Lines)
	{
		for (const FRecordset&& Line : Lines.Sudo())
		{
			double Used = 0;
			if (const FRecordset Owner = Line.Related("owner_id"); !Owner.IsEmpty() && Owner.Get("consignment_vendor").AsBool())
			{
				const double Quantity = Line.Get("quantity_product_uom").AsFloat();
				const bool bFrom = CountsStock(Line, "location_id");
				const bool bTo = CountsStock(Line, "location_dest_id");
				if (bFrom && UsesUp(Line.Related("location_dest_id")))
				{
					Used = Quantity;
				}
				else if (bTo && UsesUp(Line.Related("location_id")))
				{
					Used = -Quantity;
				}
			}
			if (!IsAboutZero(Used - Line.Get("consigned_quantity").AsFloat()))
			{
				Base::Write(Line, Line.Env().Vals({{"consigned_quantity", FValue(Used)}}));
			}
		}
	}
} // namespace StockEngine

// ---- how a product is stored ----

namespace
{
	constexpr auto ResponsibleLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"responsible_id", "res.users"}});

	// What decides which quants and lots a product has.
	std::tuple<bool, bool, bool> StorageOf(const FRecordset& Product)
	{
		return {CountsProduct(Product), IsNumbered(Product), IsSerial(Product)};
	}
	// A format that names something a number cannot hold is refused when it is typed, not at the first receipt.
	void CheckNumberFormat(const FVals& Vals)
	{
		if (Vals.Has("serial_prefix_format"))
		{
			Detail::SequenceText(Vals.Get("serial_prefix_format").AsStr());
		}
	}
	// Whether the product has stock, or lines under way; and, for one that starts or stops being counted, a history, which
	// would no longer add up to its stock. Of every company, as the product is one for all of them.
	// review: the refusal tells a user that there is some stock somewhere, as Odoo's does; and a line made by another
	// request between this and the commit is not seen
	bool IsInUse(const FRecordset& Product, bool bCountingChanges)
	{
		const FEnv System = Product.Env().Sudo();
		const FDomain Of{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}};
		const FDomain Any = FDomain{{.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}} || FDomain{{.Field = "quantity", .OperatorCode = ST_LT, .Value = 0.0}};
		const FDomain Lines = bCountingChanges ? Of && FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}} : Of && FDomain{{.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}, {.Field = "state", .OperatorCode = ST_NE, .Value = "done"}};
		return !Base::Search(System["stock.quant"], (Of && Any).Limit(1)).IsEmpty() || !Base::Search(System["stock.move.line"], FDomain(Lines).Limit(1)).IsEmpty();
	}
} // namespace

void FLotProduct::ComputeIsStorable_Implementation()
{
	for (const FLotProduct& Product : *this)
	{
		Product.IsStorable = std::string(Product.Get("store_by").AsStr()) != "untracked";
	}
}

void FLotProduct::ComputeHasLots_Implementation()
{
	for (const FLotProduct& Product : *this)
	{
		Product.HasLots = IsNumbered(Product);
	}
}

// Counted stays as it is counted: by lot or serial number is not turned into by quantity.
void FLotProduct::StoreAsAsked_Implementation()
{
	for (const FRecordset& Product : *this)
	{
		const bool bCounted = std::string(Product.Get("store_by").AsStr()) != "untracked";
		const bool bAsked = Product.Get("is_storable").AsBool();
		if (bAsked != bCounted)
		{
			Base::Write(Product, Env().Vals({{"store_by", bAsked ? "quantity" : "untracked"}}));
		}
	}
}

FValue FLotProduct::SearchIsStorable_Implementation(int64_t Comparison, FValue Wanted)
{
	if (Comparison != ST_EQ && Comparison != ST_NE)
	{
		throw FError(LOCTEXT("StorableSearch", "Whether the quantity of a product is tracked is searched as yes or no."));
	}
	const bool bCounted = (Comparison == ST_EQ) == (!Wanted.IsNull() && Wanted.AsBool());
	return Env().Hold(FDomain{{.Field = "store_by", .OperatorCode = bCounted ? ST_NE : ST_EQ, .Value = "untracked"}});
}

FRecordset FLotProduct::CheckStorageOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, ResponsibleLinks);
	CheckNumberFormat(Vals);
	return Super(Vals);
}

bool FLotProduct::CheckStorageOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, ResponsibleLinks);
	CheckNumberFormat(Vals);
	// One that is not there is refused by the write itself, in the words it has for one out of sight.
	if ((!Vals.Has("store_by") && !Vals.Has("type")) || Sudo().Exists().Num() != Num())
	{
		return Super(Vals);
	}
	bool bDone = false;
	Env().Atomic([&]
	{
		std::vector<std::tuple<bool, bool, bool>> Before;
		for (const FRecordset&& Product : Sudo())
		{
			Before.push_back(StorageOf(Product));
		}
		bDone = Super(Vals); // which asks the user's right to change the products
		size_t Index = 0;
		for (const FRecordset&& Product : Sudo())
		{
			const std::tuple<bool, bool, bool>& Was = Before.at(Index++);
			const std::tuple<bool, bool, bool> Is = StorageOf(Product);
			if (Was != Is && IsInUse(Product, std::get<0>(Was) != std::get<0>(Is)))
			{
				throw FError(FLocText::Format(LOCTEXT("StorageInUse", "How {0} is stored cannot be changed: there is some in stock, or it was moved or is about to be. Make a new product for it, or bring its stock to nothing first."), std::string(Base::DisplayName(Product))));
			}
			if (!IsNumbered(Product) && Product.Get("use_expiration_date").AsBool()) // dates are its lots'
			{
				Base::Write(Product, Product.Env().Vals({{"use_expiration_date", false}}));
			}
		}
	});
	return bDone;
}

// ---- the dates of lots ----

namespace
{
	constexpr auto DaysBefore = std::to_array<std::pair<std::string_view, std::string_view>>({{"use_date", "use_time"}, {"removal_date", "removal_time"}, {"alert_date", "alert_time"}});

	bool IsGiven(const FVals& Vals, std::string_view Field)
	{
		return Vals.Has(Field) && !Vals.Get(Field).IsNull();
	}
	// The other dates of a lot whose expiration date was `Was` and is `Is`, apart from those typed with it (`Typed`): they
	// move as far as it did; without one before, they are the product's days before it; without one now, they go.
	FVals DatesAlong(const FRecordset& Lot, const FVals& Typed, const FValue& Was, const FValue& Is)
	{
		FVals Dates = Lot.Env().Vals({});
		const FRecordset Product = Lot.Sudo().Related("product_id");
		for (const auto& Follower : DaysBefore)
		{
			const std::string_view Date = Follower.first;
			if (IsGiven(Typed, Date))
			{
				continue;
			}
			const FValue Had = Lot.Get(Date);
			if (Is.IsNull())
			{
				Dates.Set(Date, FValue());
			}
			else if (Was.IsNull() || Had.IsNull())
			{
				Dates.Set(Date, FValue(Is.AsDatetime().AddDays(-static_cast<double>(Product.Get(Follower.second).AsInt()))));
			}
			else
			{
				Dates.Set(Date, FValue(FDatetimeValue{Had.AsDatetime().Micros + Is.AsDatetime().Micros - Was.AsDatetime().Micros}));
			}
		}
		return Dates;
	}
	// A lot with a line or stock keeps its product and company: they are what its history is of.
	void RequireUnusedLots(const FRecordset& Lots)
	{
		const FEnv System = Lots.Env().Sudo();
		const FDomain Of{{.Field = "lot_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Lots)}};
		if (!Base::Search(System["stock.move.line"], FDomain(Of).Limit(1)).IsEmpty() || !Base::Search(System["stock.quant"], FDomain(Of).Limit(1)).IsEmpty())
		{
			throw FError(LOCTEXT("LotInUse", "A lot or serial number that was used keeps its product and its company. Make a new one instead."));
		}
	}
	bool ChangesLink(const FRecordset& Lots, const FVals& Vals, std::string_view Field)
	{
		const FValue Given = Vals.Has(Field) ? Vals.Get(Field) : FValue();
		const st_id Wanted = Given.IsNull() ? 0 : Given.AsInt();
		return Vals.Has(Field) && !Lots.Filtered([&](const FRecordset& Lot)
		{ return IdIn(Lot, Field) != Wanted; })
		                               .IsEmpty();
	}
} // namespace

FRecordset FDatedLot::DateOnCreate_Implementation(FSuper Super, FVals Vals)
{
	const FRecordset Made = Super(Vals); // which asks that the user sees its product
	for (const FRecordset&& Lot : Made)
	{
		const FRecordset Product = Lot.Sudo().Related("product_id");
		const int64_t Days = Product.Get("expiration_time").AsInt();
		FValue Expires = Lot.Get("expiration_date");
		const bool bFromProduct = Expires.IsNull() && Product.Get("use_expiration_date").AsBool() && Days > 0;
		if (bFromProduct)
		{
			Expires = FValue(Now().AddDays(static_cast<double>(Days)));
		}
		if (!Expires.IsNull())
		{
			FVals Dates = DatesAlong(Lot, Vals, FValue(), Expires);
			Dates.Set("expiration_date", Expires);
			Base::Write(Lot, Dates);
		}
	}
	return Made;
}

bool FDatedLot::MoveDatesOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (ChangesLink(*this, Vals, "product_id") || ChangesLink(*this, Vals, "company_id"))
	{
		RequireUnusedLots(*this);
	}
	if ((Vals.Has("alert_date") || Vals.Has("expiration_date")) && !Vals.Has("expiry_reminded"))
	{
		Vals.Set("expiry_reminded", false); // another date is told of again
	}
	if (!Vals.Has("expiration_date"))
	{
		return Super(Vals);
	}
	bool bDone = false;
	Env().Atomic([&]
	{
		std::vector<std::pair<FRecordset, FVals>> Along;
		for (const FRecordset& Lot : *this)
		{
			Along.emplace_back(Lot, DatesAlong(Lot, Vals, Lot.Get("expiration_date"), Vals.Get("expiration_date")));
		}
		bDone = Super(Vals);
		for (const auto& [Lot, Dates] : Along)
		{
			Base::Write(Lot, Dates);
		}
	});
	return bDone;
}

// A lot of no company beside one of the same product and name: a line that says the name would find either. The database
// keeps the names of each company apart, not these.
// speed: a key and a search for each lot made or renamed
void FDatedLot::CheckSharedName_Implementation()
{
	RequireOneCompany(*this, {"product_id"}); // a lot tells the name of its product
	// access: a company's own lots are not seen by the others; the refusal says only that the name is taken
	for (const FRecordset&& Lot : Sudo())
	{
		// Two who make a shared one and a company's own at once: the later finds the first.
		Env().LockKey("stock.lot name: " + std::to_string(IdIn(Lot, "product_id")) + " " + std::string(Lot.Get("name").AsStr()));
		FDomain Same{{.Field = "id", .OperatorCode = ST_NE, .Value = FValue::Ref(Lot.Id())}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = Lot.Get("product_id")}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Lot.Get("name")}};
		if (!Lot.Get("company_id").IsNull())
		{
			Same = Same && FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}};
		}
		if (!Base::Search(Lot, Same.Limit(1)).IsEmpty())
		{
			throw FError(LOCTEXT("SharedLotTwice", "This lot or serial number is taken for this product. One that all companies share is the only one of its number."));
		}
	}
}

// How much of each lot is on hand in the company's own places, as the reader may see it.
void FDatedLot::ComputeLotQuantity_Implementation()
{
	std::map<st_id, double> OnHand;
	const FRecordset Quants = Env()["stock.quant"];
	const FRecordset Seen = Base::Search(Quants, AmongFound(Quants, FDomain{{.Field = "lot_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}}) && FDomain{{.Field = "location_id.usage", .OperatorCode = ST_EQ, .Value = "internal"}});
	for (const std::vector<FValue>& Row : TotalsOfSeen(Seen, {"lot_id"}, {"quantity:sum"}))
	{
		OnHand[Row.at(0).AsInt()] = Row.at(1).AsFloat();
	}
	for (const FDatedLot& Lot : *this)
	{
		const auto Found = OnHand.find(Lot.Id());
		Lot.ProductQty = Found == OnHand.end() ? 0.0 : Found->second;
	}
}

namespace
{
	// Who is told of a lot: the person responsible for its product, else a manager of the inventory; of those, one who
	// may open the lot. None when there is no such person.
	FRecordset PersonFor(const FRecordset& Lot)
	{
		const FRecordset Users = Lot.Env()["res.users"];
		const FRecordset Managers = Base::Search(Users, FDomain{{.Field = "group_ids", .OperatorCode = ST_EQ, .Value = FValue::Ref(Lot.Env().Ref("stock.group_stock_manager").Id())}});
		for (const FRecordset& Asked : {Lot.Related("product_id").Related("responsible_id"), Managers})
		{
			for (const FRecordset&& Person : Asked)
			{
				if (Person.Get("active").AsBool() && !Lot.AllowedFor(Person.Id()).IsEmpty())
				{
					return Person;
				}
			}
		}
		return Users.Browse(std::vector<st_id>{});
	}
} // namespace

// As Odoo's _alert_date_exceeded: an activity on every lot whose alert date came and of which there is some on hand, once.
// Found from the stock, not from the lots: lots long gone are not read again every day.
// speed: a search for managers and an activity made for each lot
void FDatedLot::AlertExpiry_Implementation()
{
	const FEnv System = Env().Sudo(); // the job's own, for every company
	std::vector<st_id> Due;
	for (const std::vector<FValue>& Row : System["stock.quant"].ReadGroup(FDomain{{.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}, {.Field = "location_id.usage", .OperatorCode = ST_EQ, .Value = "internal"}, {.Field = "lot_id.alert_date", .OperatorCode = ST_LE, .Value = FValue(Now())}, {.Field = "lot_id.expiry_reminded", .OperatorCode = ST_EQ, .Value = false}}, {"lot_id"}, {"__count"}))
	{
		Due.push_back(Row.at(0).AsInt());
	}
	for (const FRecordset&& Lot : System["stock.lot"].Browse(Due))
	{
		const FRecordset Person = PersonFor(Lot);
		if (Person.IsEmpty()) // told as soon as there is somebody to tell
		{
			continue;
		}
		Base::Create(System["stock.lot.activity"], System.Vals({{"res_id", FValue::Ref(Lot.Id())}, {"activity_type_id", FValue::Ref(System.Ref("mail.mail_activity_data_todo").Id())}, {"summary", LOCTEXT("LotExpires", "The alert date of this lot has come").ToString()}, {"date_deadline", FValue(FDateValue::Today())}, {"user_id", FValue::Ref(Person.Id())}}));
		Base::Write(Lot, System.Vals({{"expiry_reminded", true}}));
	}
}

// ---- owners ----

void FDatedQuant::ShowOwnersInUse_Implementation()
{
	if (StockEngine::HoldsGoodsOfOthers(Env()))
	{
		Env().SetSetting("group_stock_tracking_owner", true);
	}
}

// ---- lines ----

// Says the same of a line that is not there as of one out of sight: nothing.
void FLotLine::CheckLotProduct_Implementation()
{
	for (const FRecordset&& Line : Sudo().Exists())
	{
		const FRecordset Lot = Line.Related("lot_id");
		if (!Lot.IsEmpty() && IdIn(Lot, "product_id") != IdIn(Line, "product_id"))
		{
			throw FError(LOCTEXT("LotOfOtherProduct", "This lot or serial number is of another product."));
		}
	}
}

#undef LOCTEXT_NAMESPACE
