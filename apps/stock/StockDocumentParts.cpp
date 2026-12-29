// The done moves of the documents that put things right (scraps, corrections): a move and its line for each amount of goods.
#include "StockDocumentParts.h"
#include "StockLoose.h"
#include "StockLots.h"
#include "StockPackageParts.h"
#include "Strata/Base.h"
#include "stock/StockEngineParts.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

using namespace Strata;

#define LOCTEXT_NAMESPACE "Stock"

namespace StockEngine
{
	std::string NamedWithLot(const FEnv& UserEnv, const FRecordset& Line)
	{
		const FRecordset Lot = Line.Related("lot_id");
		return NameForUser(UserEnv, Line.Related("product_id")) + (Lot.IsEmpty() || !UsesLots(UserEnv) ? std::string() : " (" + NameForUser(UserEnv, Lot) + ")");
	}
	void RequireLotOfProduct(const FRecordset& Document)
	{
		const FRecordset Lot = Document.Related("lot_id");
		if (!Lot.IsEmpty() && Lot.Related("product_id").Id() != Document.Related("product_id").Id())
		{
			throw FError(FLocText::Format(LOCTEXT("NamedLotOfOtherProduct", "{0} is not a lot or serial number of {1}."), NameForUser(Document.Env(), Lot), NameForUser(Document.Env(), Document.Related("product_id"))));
		}
	}

	FQuantKey KeyWhereItGoes(const FQuantKey& From, st_id To, st_id ToPackage) noexcept
	{
		return {.Product = From.Product, .Location = To, .Lot = From.Lot, .Package = ToPackage, .Owner = From.Owner};
	}

	namespace
	{
		// Adds what lies in packages at the places goods are taken from: while packages are off a step short of loose goods
		// takes them out of those (SettlePackages).
		void AddThoseInPackages(const FEnv& Env, FQuantChanges& Keys)
		{
			std::vector<st_id> Products;
			std::vector<st_id> Places;
			std::set<FQuantKey> Goods;
			for (const auto& [Key, Change] : Keys)
			{
				Products.push_back(Key.Product);
				Places.push_back(Key.Location);
				Goods.insert(AsShown(Key, false));
			}
			// access: only which rows are kept to this work; nothing of them is told
			const FRecordset Quants = Base::Search(Env.Sudo()["stock.quant"], FDomain{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Products)}, {.Field = "location_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Places)}, {.Field = "package_id", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}});
			for (const FRecordset&& Quant : Quants)
			{
				const FQuantKey Key = KeyOfQuant(Quant);
				if (Goods.contains(AsShown(Key, false)))
				{
					Keys[Key];
				}
			}
		}
	} // namespace

	void KeepStockOfGoods(const FEnv& Env, const std::vector<FGoodsMoved>& Goods)
	{
		FQuantChanges Keys;
		for (const FGoodsMoved& One : Goods)
		{
			Keys[One.From];
		}
		if (!UsesPackages(Env))
		{
			AddThoseInPackages(Env, Keys);
		}
		for (const FGoodsMoved& One : Goods)
		{
			Keys[KeyWhereItGoes(One.From, One.To, One.ToPackage)];
		}
		std::set<st_id> Packages;
		for (const auto& [Key, Change] : Keys)
		{
			Packages.insert(Key.Package);
		}
		Packages.erase(0);
		// access: only kept to this work: the caller asked the user for the goods
		LockPackageTrees(Env.Sudo()["stock.package"].Browse(std::vector<st_id>(Packages.begin(), Packages.end())));
		TakeQuantsInIdOrder(Env, Keys);
	}

	FRecordset MakeMovesOfGoods(const FEnv& Env, const std::vector<FGoodsMoved>& Goods)
	{
		std::vector<FVals> Moves;
		std::vector<FVals> Lines;
		Moves.reserve(Goods.size());
		for (const FGoodsMoved& One : Goods)
		{
			Moves.push_back(Env.Vals({{"product_id", FValue::Ref(One.From.Product)}, {"uom_id", FValue::Ref(One.Unit)}, {"product_uom_qty", FValue(One.Quantity)}, {"location_id", FValue::Ref(One.From.Location)}, {"location_dest_id", FValue::Ref(One.To)}, {"company_id", FValue::Ref(One.Company)}, {"date", FValue(Now())}, {"reference", One.Reference}, {"origin", One.Origin}, {"origin_model", One.OriginModel}, {"origin_id", FValue(One.OriginId)}, {"restrict_partner_id", LinkOrNone(One.From.Owner)}, {"origin_returned_move_id", LinkOrNone(One.SendsBack)}, {"to_refund", FValue(One.SendsBack != 0)}, {"price_unit", (One.Corrects != 0) ? Env["stock.move"].Browse({One.Corrects}).Get("price_unit") : FValue()}}));
		}
		KeepStockOfGoods(Env, Goods);
		const FRecordset Made = Env["stock.move"].CreateMany(Moves);
		for (size_t Index = 0; Index < Goods.size(); ++Index)
		{
			const FGoodsMoved& One = Goods.at(Index);
			const FRecordset Move = Made[NumberAs<uint32_t>(Index)];
			if (One.Correction != 0)
			{
				// access: what a correction's moves are linked to is the correction's to say (GuardCorrectionOnWrite); its caller asked the user
				Base::Write(Move.Sudo(), Env.Vals({{"correction_id", FValue::Ref(One.Correction)}, {"corrected_move_id", LinkOrNone(One.Corrects)}}));
			}
			Lines.push_back(Env.Vals({{"move_id", FValue::Ref(Move.Id())}, {"company_id", FValue::Ref(One.Company)}, {"product_id", FValue::Ref(One.From.Product)}, {"uom_id", FValue::Ref(One.Unit)}, {"quantity", FValue(One.Quantity)}, {"picked", true}, {"location_id", FValue::Ref(One.From.Location)}, {"location_dest_id", FValue::Ref(One.To)}, {"lot_id", LinkOrNone(One.From.Lot)}, {"package_id", LinkOrNone(One.From.Package)}, {"result_package_id", LinkOrNone(One.ToPackage)}, {"owner_id", LinkOrNone(One.From.Owner)}, {"date", FValue(Now())}, {"reference", One.Reference}}));
		}
		Env["stock.move.line"].CreateMany(Lines);
		return Made;
	}
} // namespace StockEngine

#undef LOCTEXT_NAMESPACE
