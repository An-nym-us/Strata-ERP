// What the documents that put things right share (StockScrap.cpp, StockReturn.cpp, StockCorrect.cpp): the done moves they
// make and the notes they leave.
#pragma once

#include "StockEngineParts.h"

#include <string>
#include <string_view>

namespace StockEngine
{
	// Writes a note in a record's chatter, as the user.
	inline constexpr Strata::TMethod<int64_t(std::string_view, std::string_view, Strata::FValue)> PostMessage{"message_post"};
	inline void PostNote(const Strata::FRecordset& Record, const std::string& Text)
	{
		Record.Call(PostMessage, Text, "note", Strata::FValue());
	}
	// The product of a line and its lot, as the user may read them: "Lamp (L-1)"; while lots are off, "Lamp".
	std::string NamedWithLot(const Strata::FEnv& UserEnv, const Strata::FRecordset& Line);
	// Refuses a lot or serial number of another product than the document's.
	void RequireLotOfProduct(const Strata::FRecordset& Document);
	// Goods a document moves by itself, without a transfer: how much, in which unit, from where to where.
	struct FGoodsMoved
	{
		FQuantKey From{};            // the product, and the place, lot, package and owner it is taken from
		st_id To = 0, ToPackage = 0; // the place, and the package it goes into there
		st_id Unit = 0, Company = 0;
		double Quantity = 0; // in `Unit`
		std::string Reference{}, Origin{}, OriginModel{};
		st_id OriginId = 0;
		st_id Correction = 0, Corrects = 0, SendsBack = 0; // the correction it is part of, the done move it corrects, the one whose goods it takes back
	};
	// Where goods are once they moved: their key at the place, and in the package, they go to.
	FQuantKey KeyWhereItGoes(const FQuantKey& From, st_id To, st_id ToPackage) noexcept;
	// Keeps the packages the goods are taken out of and go into, then their stock at both ends, in id order: before the first
	// of it changes, so that two who move the same goods at once never wait in a circle (the top of StockEngine.cpp).
	// speed: while packages are off, all that lies in packages of these goods at their places, though it is seldom needed
	void KeepStockOfGoods(const Strata::FEnv& Env, const std::vector<FGoodsMoved>& Goods);
	// Makes a move and its picked line for each, drafts all of them. Their stock is kept first (KeepStockOfGoods).
	// Nothing is asked of what the goods are: the caller did (RequireLotOfProduct, the rights to its document).
	Strata::FRecordset MakeMovesOfGoods(const Strata::FEnv& Env, const std::vector<FGoodsMoved>& Goods);
} // namespace StockEngine
