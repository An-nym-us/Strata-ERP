// Counting: what stock says of a line, what is written down when somebody counts it, what whoever reads it may know of the
// two, and the goods found that were on no list.
//
// Nothing stands still while people count, and no clock is asked: a number written down is kept with what stock said in
// the same transaction, and the difference between the two is what is posted, whatever moves before, meanwhile and after.
// Only for numbers typed in later from a printed sheet are times compared (StockAt).
#include "StockCountParts.h"
#include "StockLoose.h"
#include "StockLots.h"
#include "StockSeen.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockCount.h"
#include "stock/StockEngineParts.h"
#include "stock/StockPackageParts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;
using namespace StockCounting;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// Rows of totals by product, place, lot, package and owner, and one number: added to what there is, times `Sign`, each to
	// the goods as people are shown them (AsShown).
	void AddRows(const FEnv& Env, FOnHand& Into, const std::vector<std::vector<FValue>>& Rows, double Sign)
	{
		const bool bPackages = UsesPackages(Env);
		for (const std::vector<FValue>& Row : Rows)
		{
			Into[AsShown(FQuantKey{.Product = Row.at(0).AsInt(), .Location = Row.at(1).AsInt(), .Lot = Row.at(2).AsInt(), .Package = Row.at(3).AsInt(), .Owner = Row.at(4).AsInt()}, bPackages)] += Sign * Row.at(5).AsFloat();
		}
	}
	std::set<st_id> IdsOf(const FRecordset& Records)
	{
		const std::vector<st_id> Ids = Records.Ids();
		std::set<st_id> Found(Ids.begin(), Ids.end());
		return Found;
	}
	double AmountOf(const FOnHand& Stock, const FQuantKey& Key)
	{
		const auto Found = Stock.find(Key);
		return Found == Stock.end() ? 0.0 : Found->second;
	}

	// What came into these places since that moment, less what left them: done lines, but not those of counts, nor those that
	// correct a transfer done by then: they only put right what stock said and moved nothing. A correction of a transfer
	// done since is a part of what that one moved.
	FOnHand MovedSince(const FEnv& System, const FAmong& Among, const FDatetimeValue& Moment)
	{
		const FDomain PutRight = FDomain{{.Field = "move_id.origin_model", .OperatorCode = ST_EQ, .Value = "stock.count"}} || FDomain{{.Field = "move_id.correction_id.picking_id.date_done", .OperatorCode = ST_LE, .Value = FValue(Moment)}};
		const FDomain Since = FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}, {.Field = "date", .OperatorCode = ST_GT, .Value = FValue(Moment)}} && !PutRight;
		FOnHand Moved;
		const FRecordset Lines = System["stock.move.line"];
		AddRows(System, Moved, Lines.ReadGroup(Among.At("location_id") && Since, {"product_id", "location_id", "lot_id", "package_id", "owner_id"}, {"quantity_product_uom:sum"}), -1);
		AddRows(System, Moved, Lines.ReadGroup(Among.At("location_dest_id") && Since, {"product_id", "location_dest_id", "lot_id", "result_package_id", "owner_id"}, {"quantity_product_uom:sum"}), 1);
		return Moved;
	}

	// What stock said of the lines when they were counted: now, as the number is written down; or, for a printed sheet, at
	// its moment, which is what stock says now less what moved since.
	FOnHand StockAt(const FRecordset& Lines, const FValue& Sheet)
	{
		const FEnv System = Lines.Env().Sudo();
		const FAmong Among(Lines);
		FOnHand Said = OnHand(System, Among.At("location_id"));
		if (Sheet.IsNull())
		{
			return Said;
		}
		// Stock and its moves are two questions: asked again until nothing moved between them.
		FOnHand Moved;
		// review: no end to this while stock moves and the count is kept, unlike StockAtDate's few tries; and whether stock alone tells it
		for (bool bStood = false; !bStood;) // untested: a move done by another request between two questions
		{
			Moved = MovedSince(System, Among, Sheet.AsDatetime());
			FOnHand Again = OnHand(System, Among.At("location_id"));
			bStood = Again == Said;
			Said = std::move(Again);
		}
		for (const auto& [Key, Amount] : Moved)
		{
			Said[Key] -= Amount;
		}
		return Said;
	}

	// The same stock is counted in one open count at a time: two would each post the one difference there is. The database
	// refuses it as well (stock_count_line_open_key), of two who write at the same moment.
	void RefuseCountedElsewhere(const FRecordset& Lines, const FRecordset& Count)
	{
		std::map<FQuantKey, bool> Ours;
		for (const FRecordset&& Line : Lines.Sudo())
		{
			Ours[KeyOfCountLine(Line)] = true;
		}
		// access: the system's, to find counts of any company at a place they share; named only as far as the user reads them
		for (const FRecordset&& Other : Base::Search(Count.Env().Sudo()["stock.count.line"], FAmong(Lines).At("location_id") && FDomain{{.Field = "open_slot", .OperatorCode = ST_EQ, .Value = 0}, {.Field = "count_id", .OperatorCode = ST_NE, .Value = FValue::Ref(Count.Id())}}))
		{
			if (Ours.contains(KeyOfCountLine(Other)))
			{
				const FEnv& UserEnv = Count.Env();
				throw FError(FLocText::Format(LOCTEXT("CountedElsewhere", "{0} at {1} is counted already in {2}, which is still open."), NameForUser(UserEnv, Other.Related("product_id")), NameForUser(UserEnv, Other.Related("location_id")), NameForUser(UserEnv, Other.Related("count_id"))));
			}
		}
	}

	// The lines of one count, each with its number: those alike in all three numbers are written with one statement.
	void WriteCountedOf(const FRecordset& Count, const FRecordset& Lines, const FQuantityOf& QuantityOf, bool bGoesOn)
	{
		RefuseCountedElsewhere(Lines, Count);
		const FEnv System = Count.Env().Sudo();
		const FValue Sheet = Count.Sudo().Get("counted_at");
		const FOnHand Stock = StockAt(Lines, Sheet);
		std::map<std::pair<std::array<double, 3>, bool>, std::vector<st_id>> Alike;
		for (const FRecordset&& Line : Lines.Sudo())
		{
			const double Said = RoundTo(AmountOf(Stock, KeyOfCountLine(Line)), QuantityStep);
			const double Amount = RoundTo(QuantityOf(Line, Said), QuantityStep);
			const bool bChanged = bGoesOn && !Line.Get("counted_at").IsNull() && (Line.Get("changed_while_counted").AsBool() || !IsAboutZero(Said - Line.Get("stock_when_counted").AsFloat()));
			Alike[{{{Amount, Said, DifferenceOf(Line, Amount, Said)}}, bChanged}].push_back(Line.Id());
		}
		const FValue Moment = Sheet.IsNull() ? FValue(Now()) : FValue(Sheet.AsDatetime());
		const FValue Person = FValue::Ref(Count.Env().Uid());
		for (const auto& [What, Ids] : Alike)
		{
			const auto& [Numbers, bChanged] = What;
			const auto [Amount, Said, Difference] = Numbers;
			// access: the user may change the lines, asked by whoever calls WriteCounted
			Base::Write(System["stock.count.line"].Browse(Ids), System.Vals({{"qty_counted", FValue(Amount)}, {"stock_when_counted", FValue(Said)}, {"stock_difference", FValue(Difference)}, {"changed_while_counted", bChanged}, {"counted_at", Moment}, {"counted_by_id", Person}, {"open_slot", 0}}));
		}
	}
} // namespace

namespace StockCounting
{
	FRecordset LotNumbered(const FEnv& UserEnv, const FValue& Number, const FValue& Product, const FValue& Company)
	{
		FDomain Same = FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Number}, {.Field = "product_id", .OperatorCode = ST_EQ, .Value = Product}} && (FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = Company}} || FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}});
		return Base::Search(UserEnv["stock.lot"], Same.Limit(1));
	}

	FAmong::FAmong(const FRecordset& Lines)
	{
		std::set<st_id> OfProducts;
		std::set<st_id> OfPlaces;
		for (const FRecordset&& Line : Lines.Sudo())
		{
			OfProducts.insert(IdIn(Line, "product_id"));
			OfPlaces.insert(IdIn(Line, "location_id"));
		}
		Products.assign(OfProducts.begin(), OfProducts.end());
		Places.assign(OfPlaces.begin(), OfPlaces.end());
	}
	FAmong::FAmong(const FOnHand& Stock)
	{
		for (const auto& [Key, Quantity] : Stock)
		{
			Products.push_back(Key.Product);
			Places.push_back(Key.Location);
		}
	}
	FDomain FAmong::At(std::string_view PlaceField) const
	{
		return FDomain{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Products)}, {.Field = PlaceField, .OperatorCode = ST_IN, .Value = FValue::Ids(Places)}};
	}

	FOnHand OnHand(const FEnv& Env, const FDomain& Quants)
	{
		FOnHand Stock;
		// Found with the rights of the environment: a person's own leave out the stock they may not see.
		const FRecordset All = Env["stock.quant"];
		const std::initializer_list<std::string_view> By{"product_id", "location_id", "lot_id", "package_id", "owner_id"};
		AddRows(Env, Stock, Env.IsSudo() ? All.ReadGroup(Quants, By, {"quantity:sum"}) : TotalsOfSeen(Base::Search(All, Quants), By, {"quantity:sum"}), 1);
		return Stock;
	}

	FQuantKey KeyOfCountLine(const FRecordset& Line)
	{
		return AsShown({.Product = IdIn(Line, "product_id"), .Location = IdIn(Line, "location_id"), .Lot = IdIn(Line, "lot_id"), .Package = IdIn(Line, "package_id"), .Owner = IdIn(Line, "owner_id")}, UsesPackages(Line.Env()));
	}

	double DifferenceOf(const FRecordset& Line, double CountedAmount, double Said)
	{
		const double Difference = RoundTo(CountedAmount - Said, QuantityStep);
		const double UnitStep = Line.Related("product_id").Related("uom_id").Get("rounding").AsFloat();
		return std::abs(Difference) < std::max(UnitStep, QuantityStep) / 2 ? 0.0 : Difference;
	}

	void MakeLines(const FRecordset& Count, const FOnHand& Stock)
	{
		constexpr size_t Batch = 5000; // values of so many lines are held at a time
		// access: the user may change the count, and sees the stock its lines are made of
		const FEnv System = Count.Env().Sudo();
		const FValue Own = FValue::Ref(Count.Id());
		const FValue Hides = Count.Sudo().Get("hides_stock");
		std::vector<FVals> Lines;
		const auto Send = [&]
		{
			System["stock.count.line"].CreateMany(Lines);
			Lines.clear();
		};
		for (const auto& [Key, Quantity] : Stock)
		{
			Lines.push_back(System.Vals({{"count_id", Own}, {"product_id", FValue::Ref(Key.Product)}, {"location_id", FValue::Ref(Key.Location)}, {"lot_id", LinkOrNone(Key.Lot)}, {"package_id", LinkOrNone(Key.Package)}, {"owner_id", LinkOrNone(Key.Owner)}, {"state", "in_progress"}, {"hides_stock", Hides}, {"open_slot", FValue(Count.Id())}}));
			if (Lines.size() == Batch)
			{
				Send();
			}
		}
		Send();
	}

	void WriteCounted(const FRecordset& Lines, const FQuantityOf& QuantityOf, bool bGoesOn)
	{
		for (const FRecordset&& Count : Lines.Sudo().Mapped("count_id"))
		{
			WriteCountedOf(Lines.Env()["stock.count"].Browse({Count.Id()}), Lines.Filtered([&](const FRecordset& Line)
			{ return IdIn(Line.Sudo(), "count_id") == Count.Id(); }),
			               QuantityOf, bGoesOn);
		}
	}

	void WriteUncounted(const FRecordset& Lines)
	{
		const FEnv System = Lines.Env().Sudo();
		for (const FRecordset&& Count : Lines.Sudo().Mapped("count_id"))
		{
			const FRecordset Own = Lines.Sudo().Filtered([&](const FRecordset& Line)
			{ return IdIn(Line, "count_id") == Count.Id(); });
			// access: the user may change the lines, asked by whoever calls this
			Base::Write(Own, System.Vals({{"qty_counted", FValue()}, {"stock_when_counted", FValue(0.0)}, {"stock_difference", FValue(0.0)}, {"changed_while_counted", false}, {"counted_at", FValue()}, {"counted_by_id", FValue()}, {"open_slot", FValue(Count.Id())}}));
		}
	}
} // namespace StockCounting

namespace
{
	constexpr auto CountLineLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"count_id", "stock.count"}, {"product_id", "product.product"}, {"location_id", "stock.location"}, {"lot_id", "stock.lot"}, {"package_id", "stock.package"}, {"owner_id", "res.partner"}});

	// A number on the goods that was only typed: the lot of that name the product has already, else a new one, made with
	// the user's own rights.
	void FindLot(const FEnv& UserEnv, FVals& Vals, const FRecordset& Count)
	{
		if (!Vals.Has("lot_name") || Vals.Get("lot_name").AsStr().empty() || (Vals.Has("lot_id") && !Vals.Get("lot_id").IsNull()))
		{
			return;
		}
		const FValue Company = Count.Get("company_id");
		FRecordset Lot = StockCounting::LotNumbered(UserEnv, Vals.Get("lot_name"), Vals.Get("product_id"), Company);
		if (Lot.IsEmpty())
		{
			Lot = Base::Create(UserEnv["stock.lot"], UserEnv.Vals({{"name", Vals.Get("lot_name")}, {"product_id", Vals.Get("product_id")}, {"company_id", Company}}));
		}
		Vals.Set("lot_id", FValue::Ref(Lot.Id()));
	}

	// Goods found are goods stock is kept of, lying where the count is, and of its company.
	void RequireCountable(const FRecordset& Line, const FRecordset& Count)
	{
		RequireOneCompany(Line, {"product_id", "location_id", "lot_id", "package_id", "owner_id"});
		const FRecordset Own = Line.Sudo();
		const FRecordset Lot = Own.Related("lot_id");
		if (!CountsProduct(Own.Related("product_id")))
		{
			throw FError(LOCTEXT("CountGoods", "Only goods whose stock is kept are counted: no services, and no products stored as \"Not Counted\"."));
		}
		if (!Lot.IsEmpty() && Lot.Related("product_id").Id() != Own.Related("product_id").Id())
		{
			throw FError(LOCTEXT("LotOfAnother", "This lot or serial number is of another product."));
		}
		if (Base::Search(Own.Env()["stock.location"], PlacesOf(Count) && FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Own.Get("location_id")}}).IsEmpty())
		{
			throw FError(LOCTEXT("CountPlaceOutside", "This place is not part of the count."));
		}
	}

	// The lines are the user's to change, are kept, and are being counted: asked of each line, whose state is written with
	// its count's, so that nobody writes a number down once the count is finished.
	void TakeLines(const FRecordset& Lines)
	{
		RequireSeen(Lines);
		Lines.CheckAccess(EPerm::Write);
		Lines.LockForChange();
		RequireCounting(Lines);
	}
} // namespace

FRecordset FStockCountLine::FindOnCreate_Implementation(FSuper Super, FVals Vals)
{
	FRecordset Made;
	if (IsSudo()) // the count's own lines (MakeLines), and what is brought in: they say what they are
	{
		if (!Vals.Has("open_slot"))
		{
			Vals.Set("open_slot", FValue(Vals.Get("count_id").AsInt()));
		}
		Made = Super(Vals);
		return Made;
	}
	TakeStartingLinks(*this, Vals, CountLineLinks);
	Env().Atomic([&]
	{
		const FRecordset Count = Env()["stock.count"].Browse({Vals.Get("count_id").AsInt()});
		RequireSeen(Count);
		Count.CheckAccess(EPerm::Write);
		Count.LockForChange(); // before the line, so that a count finished meanwhile is given none
		RequireCounting(Count);
		FindLot(Env(), Vals, Count);
		Vals.Set("state", "in_progress").Set("unexpected", true).Set("hides_stock", Count.Sudo().Get("hides_stock")).Set("open_slot", FValue(Count.Id()));
		Made = Super(Vals);
		RequireCountable(Made, Count);
		if (Vals.Has("qty_counted") && !Vals.Get("qty_counted").IsNull())
		{
			const double Amount = Vals.Get("qty_counted").AsFloat();
			WriteCounted(Made, [Amount](const FRecordset&, double) noexcept
			{ return Amount; });
		}
	});
	return Made;
}

bool FStockCountLine::CountOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (IsSudo())
	{
		return Super(Vals);
	}
	for (const std::string_view Field : {"count_id", "product_id", "location_id", "lot_id", "lot_name", "package_id", "owner_id"})
	{
		if (Vals.Has(Field))
		{
			throw FError(LOCTEXT("CountLineFixed", "What a line counts stays as it is. Add another line for what else is there."));
		}
	}
	bool bDone = false;
	Env().Atomic([&]
	{
		TakeLines(*this);
		bDone = Super(Vals);
		if (!Vals.Has("qty_counted"))
		{
			return; // a note
		}
		if (Vals.Get("qty_counted").IsNull())
		{
			WriteUncounted(*this);
			return;
		}
		const double Amount = Vals.Get("qty_counted").AsFloat();
		WriteCounted(*this, [Amount](const FRecordset&, double) noexcept
		{ return Amount; });
	});
	return bDone;
}

bool FStockCountLine::GuardOnUnlink_Implementation(FSuper Super)
{
	if (IsSudo())
	{
		return Super();
	}
	RequireSeen(*this);
	CheckAccess(EPerm::Unlink);
	bool bDone = false;
	Env().Atomic([&]
	{
		LockForChange();
		for (const FRecordset& Line : *this)
		{
			const std::string Now = StateOf(Line);
			if (Now == "to_approve" || Now == "posted")
			{
				throw FError(LOCTEXT("CountLineKept", "The lines of a finished count stay as they were counted."));
			}
		}
		bDone = Super();
	});
	return bDone;
}

void FStockCountLine::OneMore_Implementation()
{
	Env().Atomic([&]
	{
		TakeLines(*this);
		WriteCounted(*this, [](const FRecordset& Line, double)
		{ return Line.Get("qty_counted").AsFloat() + 1; },
		             true);
	});
}

void FStockCountLine::NoneHere_Implementation()
{
	Env().Atomic([&]
	{
		TakeLines(*this);
		WriteCounted(*this, [](const FRecordset&, double) noexcept
		{ return 0.0; });
	});
}

void FStockCountLine::AsExpected_Implementation()
{
	Env().Atomic([&]
	{
		TakeLines(*this);
		if (Filtered(&MayKnowStock).Num() != Num())
		{
			throw FAccessError(LOCTEXT("CountBlind", "This count is blind: write down what is there."));
		}
		WriteCounted(*this, [](const FRecordset&, double StockSays) noexcept
		{ return std::max(StockSays, 0.0); });
	});
}

void FStockCountLine::CountAgain_Implementation()
{
	RequireSeen(*this);
	RequireAdministrator(Env());
	Env().Atomic([&]
	{
		const FRecordset Counts = Mapped("count_id");
		Counts.CheckAccess(EPerm::Write);
		Counts.LockForChange();
		for (const FRecordset&& Count : Counts)
		{
			if (StateOf(Count) == "to_approve")
			{
				Cast<FStockCount>(Count).SendBack();
			}
		}
		TakeLines(*this);
		WriteUncounted(*this);
	});
}

// What stock says is worked out as the system and given only to those who may know it: in a blind count neither what is
// expected nor how far the count is from it, by any way a value is read (a list, a form, an export, a print, a form check).
// These fields are not stored, so nobody searches, sorts or groups by them either. A form may be answered for a line with
// any place, product or count put into it: what is on hand and what it is worth is therefore asked with the user's rights.
void FStockCountLine::ComputeExpected_Implementation()
{
	const FRecordset Known = FRecordset::Filtered(&MayKnowStock);
	const FRecordset Open = Known.Filtered([](const FRecordset& Line)
	{ return Line.Get("counted_at").IsNull() && StateOf(Line) != "posted" && StateOf(Line) != "cancel"; });
	const FOnHand Stock = Open.IsEmpty() ? FOnHand() : OnHand(Env(), FAmong(Open).At("location_id"));
	const std::set<st_id> OfKnown = IdsOf(Known);
	const std::set<st_id> OfOpen = IdsOf(Open);
	const std::set<st_id> Products = IdsOf(Known.Mapped("product_id").Seen());
	for (const FRecordset& Line : *this)
	{
		// access: only of a line the user may know the stock of (MayKnowStock)
		const FRecordset Own = Line.Sudo();
		FValue Expected;
		FValue Difference;
		FValue Value;
		if (OfOpen.contains(Line.Id()))
		{
			Expected = FValue(AmountOf(Stock, KeyOfCountLine(Own)));
		}
		else if (OfKnown.contains(Line.Id()) && !Own.Get("counted_at").IsNull())
		{
			const double Amount = Own.Get("stock_difference").AsFloat();
			Expected = Own.Get("stock_when_counted");
			Difference = FValue(Amount);
			const double Unit = StateOf(Own) == "posted" ? Own.Get("unit_value").AsFloat() : Stock::UnitValueOf(Own.Related("product_id")).Value;
			Value = Products.contains(IdIn(Own, "product_id")) ? FValue(Amount * Unit) : FValue();
		}
		Line.Set("qty_expected", Expected);
		Line.Set("qty_difference", Difference);
		Line.Set("difference_value", Value);
	}
}

void FStockCountLine::ComputeFindText_Implementation()
{
	std::vector<std::string_view> Links{"location_id", "product_id"};
	if (UsesLots(Env()))
	{
		Links.emplace_back("lot_id");
	}
	if (UsesPackages(Env()))
	{
		Links.emplace_back("package_id");
	}
	for (const FRecordset& Line : *this)
	{
		std::string Text;
		for (const std::string_view Link : Links)
		{
			const FRecordset Linked = Line.Related(Link);
			if (!Linked.IsEmpty())
			{
				Text += (Text.empty() ? "" : ", ") + NameForUser(Env(), Linked);
			}
		}
		Line.Set("find_text", FValue(Env().Hold(Text)));
	}
}

FValue FStockCountLine::SearchFindText_Implementation(int64_t Comparison, FValue Wanted)
{
	const std::string_view Text = Wanted.AsStr();
	FDomain Found = FDomain::Any({FDomain{{.Field = "location_id.barcode", .OperatorCode = ST_EQ, .Value = Text}}, FDomain{{.Field = "location_id.complete_name", .OperatorCode = ST_ILIKE, .Value = Text}}, FDomain{{.Field = "product_id.barcode", .OperatorCode = ST_EQ, .Value = Text}}, FDomain{{.Field = "product_id.default_code", .OperatorCode = ST_ILIKE, .Value = Text}}, FDomain{{.Field = "product_id.name", .OperatorCode = ST_ILIKE, .Value = Text}}});
	// A lot or package is not looked for while nobody is shown it: finding a line by one would tell of it.
	Found = UsesLots(Env()) ? Found || FDomain{{.Field = "lot_id.name", .OperatorCode = ST_ILIKE, .Value = Text}} : Found;
	Found = UsesPackages(Env()) ? Found || FDomain{{.Field = "package_id.name", .OperatorCode = ST_ILIKE, .Value = Text}} : Found;
	const bool bNot = Comparison == ST_NE || Comparison == ST_NOT_LIKE || Comparison == ST_NOT_ILIKE;
	return Env().Hold(bNot ? !Found : Found);
}

#undef LOCTEXT_NAMESPACE
