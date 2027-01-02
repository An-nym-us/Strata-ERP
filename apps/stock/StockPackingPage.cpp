// What a transfer shows of its packing: which lines are still to be packed, how much of each product is, and the packages.
// Read by screens alone, as the person who looks; the window that packs is in StockPutInPack.cpp.
#include "StockPackageParts.h"
#include "StockPutInPack.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockEngineParts.h"

#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// The lines of these transfers the person may read, those cancelled apart.
	FRecordset LinesShown(const FEnv& Env, const FValue& Transfers)
	{
		return Base::Search(Env["stock.move.line"], FDomain{{.Field = "picking_id", .OperatorCode = ST_IN, .Value = Transfers}, {.Field = "state", .OperatorCode = ST_NE, .Value = "cancel"}}.OrderBy("id"));
	}

	// How much of one product and lot a transfer moves, and how much of that is packed, in the product's unit.
	struct FPackedOf
	{
		double Packed = 0, All = 0;
	};
	using FGoodsKey = std::tuple<st_id, st_id, st_id, std::string>; // the transfer, the product, the lot, and the name of a new one
	FGoodsKey GoodsKeyOf(const FRecordset& Line)
	{
		return {IdIn(Line, "picking_id"), IdIn(Line, "product_id"), IdIn(Line, "lot_id"), std::string(Line.Get("lot_name").AsStr())};
	}
} // namespace

void FPackingTransfer::ComputeShowsPacking_Implementation()
{
	const bool bPackages = UsesPackages(Env());
	for (const FPackingTransfer& Transfer : *this)
	{
		Transfer.ShowsPacking = bPackages || Transfer.Get("package_required").AsBool();
	}
}

void FPackingTransfer::ComputePacking_Implementation()
{
	const bool bPackages = UsesPackages(Env());
	std::map<st_id, std::vector<st_id>> Others;
	std::map<st_id, std::vector<st_id>> Left;
	std::map<st_id, int64_t> Packed;
	for (const FRecordset&& Line : WithGoods(LinesShown(Env(), FValue::Ids(*this))))
	{
		const st_id Transfer = IdIn(Line, "picking_id");
		const bool bUnpacked = IsUnpacked(Line, bPackages);
		Packed[Transfer] += bUnpacked ? 0 : 1;
		(bUnpacked && !IsFinished(Line) ? Left : Others)[Transfer].push_back(Line.Id());
	}
	for (const FPackingTransfer& Transfer : *this)
	{
		std::vector<st_id> All = Left[Transfer.Id()]; // what is still to be packed stands on top
		All.insert(All.end(), Others[Transfer.Id()].begin(), Others[Transfer.Id()].end());
		const auto Items = NumberAs<int64_t>(All.size());
		Transfer.Set("packing_line_ids", FValue::Ids(All));
		Transfer.Set("left_to_pack_ids", FValue::Ids(Left[Transfer.Id()]));
		Transfer.PackingSummary = Items == 0 ? std::string() : FLocText::Format(LOCTEXT("ItemsPacked", "{0} of {1} items packed"), std::to_string(Packed[Transfer.Id()]), std::to_string(Items));
	}
}

void FPackingTransfer::ComputePackingPackages_Implementation()
{
	for (const FPackingTransfer& Transfer : *this)
	{
		Transfer.Set("packing_package_ids", FValue::Ids(Env()["stock.package"].Browse(PackagesOn(Transfer).Ids()).Seen()));
	}
}

void FPackingLine::ComputePacked_Implementation()
{
	const bool bPackages = UsesPackages(Env());
	std::map<FGoodsKey, FPackedOf> Goods;
	// access: lines found with the person's own rights; what is read beside them is only which are of the same goods
	for (const FRecordset&& Line : LinesShown(Env(), FValue::Ids(Mapped("picking_id"))).Sudo())
	{
		const double Amount = Line.Get("quantity_product_uom").AsFloat();
		FPackedOf& Sum = Goods[GoodsKeyOf(Line)];
		Sum.All += Amount;
		Sum.Packed += IsUnpacked(Line, bPackages) ? 0 : Amount;
	}
	for (const FPackingLine& Line : *this)
	{
		const FRecordset Read = Line.Sudo();
		const FPackedOf Sum = Goods[GoodsKeyOf(Read)];
		const auto InItsUnit = [&](double Amount)
		{ return RoundTo(InProductUnit(Read, Amount, true), QuantityStep); };
		Line.PackedShare = IsAboutZero(Sum.All) ? std::string() : FLocText::Format(LOCTEXT("QuantityPacked", "{0} of {1} packed"), InItsUnit(Sum.Packed), InItsUnit(Sum.All));
		Line.PackedInto = IsUnpacked(Line, bPackages) ? std::string() : NameForUser(Env(), Read.Related("result_package_id"));
	}
}

#undef LOCTEXT_NAMESPACE
