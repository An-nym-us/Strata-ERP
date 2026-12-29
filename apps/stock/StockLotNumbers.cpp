// Numbering lots and serials: the next numbers of a product's format, or counted up from a first one, and the lines of
// moves given one each, however many pieces came in at once. And the check of the lots a move asks for.
#include "StockEngineParts.h"
#include "StockLots.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <ranges>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr std::string_view NumberingCode = "stock.lot.serial";

	// The number after this one: its last run of digits is counted up, as long as it was ("LOT-0099/A" gives "LOT-0100/A").
	// Refused without digits.
	std::string NumberAfter(std::string Number)
	{
		const auto Last = std::ranges::find_if(std::views::reverse(Number), Ascii::IsDigit);
		if (Last == Number.rend())
		{
			throw FError(FLocText::Format(LOCTEXT("NumberWithoutDigits", "\"{0}\" has no digits to count up from."), Number));
		}
		for (size_t At = NumberAs<size_t>(Number.rend() - Last) - 1;; --At)
		{
			if (Number.at(At) != '9')
			{
				++Number.at(At);
				return Number;
			}
			Number.at(At) = '0';
			if (At == 0 || !Ascii::IsDigit(Number.at(At - 1)))
			{
				return Number.insert(At, 1, '1');
			}
		}
	}

	// The numbering of a product's format: products of one format share it, as in Odoo, so that no two of them give the
	// same number. Made the first time it is needed; two who need it at once make one.
	FRecordset NumberingFor(const FRecordset& Product)
	{
		// access: numberings are the system's; which one is the product's own setting, and it only gives the next number
		const FRecordset Sequences = Product.Env().Sudo()["ir.sequence"];
		const std::string Format(Product.Get("serial_prefix_format").AsStr());
		FRecordset Found;
		if (Format.empty())
		{
			Found = Product.Env().Sudo().Ref("stock.sequence_production_lots");
			return Found;
		}
		const FDomain Same = FDomain{{.Field = "code", .OperatorCode = ST_EQ, .Value = NumberingCode}, {.Field = "prefix", .OperatorCode = ST_EQ, .Value = FValue(std::string_view(Format))}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}}.Limit(1);
		Found = Base::Search(Sequences, Same);
		if (Found.IsEmpty())
		{
			Product.Env().LockKey("stock.lot numbering: " + Format);
			Found = Base::Search(Sequences, Same); // somebody may have made it meanwhile
		}
		if (Found.IsEmpty())
		{
			Found = Base::Create(Sequences, Sequences.Env().Vals({{"name", "Lot numbers " + Format}, {"code", NumberingCode}, {"prefix", FValue(std::string_view(Format))}, {"padding", 7}}));
		}
		return Found;
	}
	// The numbers the move's lines say already, typed or chosen.
	std::set<std::string> NumbersOn(const FRecordset& Move)
	{
		std::set<std::string> Said;
		for (const FRecordset&& Line : Move.Sudo().Related("move_line_ids"))
		{
			Said.insert(std::string(Line.Get("lot_name").AsStr()));
			Said.insert(std::string(ValueIn(Line.Related("lot_id"), "name").AsStr()));
		}
		return Said;
	}
	// Whether the piece of this number is in stock, for the move's company: brought in again it would be refused.
	bool IsSerialInStock(const FRecordset& Move, const std::string& Number)
	{
		// access: the user may not see every place it can lie at; the number is only passed over
		const FDomain Ours = FDomain{{.Field = "lot_id.company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "lot_id.company_id", .OperatorCode = ST_EQ, .Value = Move.Get("company_id")}};
		return !Base::Search(Move.Env().Sudo()["stock.quant"], (FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = Move.Get("product_id")}, {.Field = "lot_id.name", .OperatorCode = ST_EQ, .Value = FValue(std::string_view(Number))}, {.Field = "quantity", .OperatorCode = ST_GT, .Value = 0.0}} && Ours).Limit(1)).IsEmpty();
	}
	// `Count` numbers counted up from `First`, without those the move's lines have and, of a serial product, those in stock.
	// speed: of a serial product a search for each number
	std::vector<std::string> NumbersFrom(const FRecordset& Move, const std::string& First, size_t Count)
	{
		std::vector<std::string> Numbers;
		const std::set<std::string> Said = NumbersOn(Move);
		const bool bSerial = IsSerial(Move.Sudo().Related("product_id"));
		std::string Number = First;
		while (Numbers.size() < Count)
		{
			if (!Said.contains(Number) && !(bSerial && IsSerialInStock(Move, Number)))
			{
				Numbers.push_back(Number);
			}
			if (Numbers.size() < Count)
			{
				Number = NumberAfter(Number);
			}
		}
		return Numbers;
	}
	// `Count` numbers for the move's new lots: from its first number on when it says one, else the next ones of the product's
	// format, passing over those its lots have already, typed by hand.
	std::vector<std::string> NewNumbers(const FRecordset& Move, const FRecordset& Product, size_t Count)
	{
		std::vector<std::string> Numbers;
		const std::string First(Move.Get("first_number").AsStr());
		if (!First.empty())
		{
			Numbers = NumbersFrom(Move, First, Count);
			return Numbers;
		}
		const FRecordset Numbering = NumberingFor(Product);
		const FRecordset Lots = Product.Env().Sudo()["stock.lot"];
		while (Numbers.size() < Count)
		{
			const std::string Number = Cast<FIrSequence>(Numbering).NextById();
			// speed: a search for each number; a serial is searched for by name again at the validation
			if (Base::Search(Lots, FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Product.Id())}, {.Field = "name", .OperatorCode = ST_EQ, .Value = FValue(std::string_view(Number))}}.Limit(1)).IsEmpty())
			{
				Numbers.push_back(Number);
			}
		}
		return Numbers;
	}

	// Whether the line says no lot, neither one there is nor the name of a new one.
	bool SaysNoLot(const FRecordset& Line)
	{
		return Line.Get("lot_id").IsNull() && Line.Get("lot_name").AsStr().empty();
	}

	// The lines of the move that say no lot yet; of a serial product cut into lines of one piece, all else the same.
	FRecordset LinesToNumber(const FRecordset& Move)
	{
		FRecordset Pieces = AllLinked(Move, "move_line_ids").Filtered(&SaysNoLot);
		if (!IsSerial(Move.Sudo().Related("product_id")))
		{
			return Pieces;
		}
		const FRecordset Lines = Pieces;
		double Unnumbered = 0;
		for (const FRecordset&& Line : Lines)
		{
			Unnumbered += Line.Get("quantity_product_uom").AsFloat();
		}
		if (Unnumbered > MostPieceLines + (QuantityStep / 2))
		{
			throw FError(FLocText::Format(LOCTEXT("TooManyPieces", "At most {0} pieces of a move are given serial numbers in one go. Lower the quantity, and bring the rest with another transfer."), std::to_string(static_cast<int64_t>(MostPieceLines))));
		}
		const FValue Unit = FValue::Ref(IdIn(Move.Sudo().Related("product_id"), "uom_id"));
		const FFollowingLater Later;
		for (const FRecordset&& Line : Lines)
		{
			double Left = Line.Get("quantity_product_uom").AsFloat() - 1;
			if (Left < QuantityStep / 2)
			{
				continue;
			}
			const FVals One = Line.Env().Vals({{"quantity", 1.0}, {"uom_id", Unit}, {"picked", Line.Get("picked")}, {"expiration_date", Line.Get("expiration_date")}});
			Base::Write(Line, Line.Env().Vals({{"quantity", 1.0}, {"uom_id", Unit}}));
			while (Left > 1 - (QuantityStep / 2))
			{
				Pieces = Pieces | Base::Copy(Line, One);
				Left -= 1;
			}
			if (Left >= QuantityStep / 2) // what is not a whole piece stays, and is refused when it is validated
			{
				Base::Copy(Line, Line.Env().Vals({{"quantity", FValue(Left)}, {"uom_id", Unit}, {"expiration_date", Line.Get("expiration_date")}}));
			}
		}
		return Pieces;
	}

	// Gives each line of the move that has none a number: how many it gave.
	size_t NumberLinesOf(const FRecordset& Move)
	{
		const FRecordset Product = Move.Sudo().Related("product_id");
		const FRecordset Lines = LinesToNumber(Move);
		if (!Lines.IsEmpty() && !Stock::MayCreateLots(Move.Sudo().Related("picking_type_id")))
		{
			throw FError(LOCTEXT("MakesNoLots", "This operation makes no lots or serial numbers: choose those that are there."));
		}
		const std::vector<std::string> Numbers = NewNumbers(Move, Product, Lines.Num());
		size_t Next = 0;
		for (const FRecordset&& Line : Lines)
		{
			Base::Write(Line, Line.Env().Vals({{"lot_name", FValue(std::string_view(Numbers.at(Next)))}}));
			++Next;
		}
		FollowChangedLines(Move);
		return Numbers.size();
	}

	// What numbering these moves did: "5 numbers created for Lamp." for each product, or why there was nothing to do.
	std::string WhatWasNumbered(const FRecordset& Numbered, const std::map<st_id, size_t>& ByProduct)
	{
		if (!ByProduct.empty())
		{
			std::string Said;
			for (const auto& [Product, Count] : ByProduct)
			{
				const std::string Name = NameForUser(Numbered.Env(), Numbered.Env()["product.product"].Browse({Product}));
				Said += (Said.empty() ? "" : " ") + FLocText::Format(Count == 1 ? LOCTEXT("NumberCreated", "{0} number created for {1}.") : LOCTEXT("NumbersCreated", "{0} numbers created for {1}."), std::to_string(Count), Name);
			}
			return Said;
		}
		if (Numbered.IsEmpty())
		{
			return LOCTEXT("NothingToNumber", "Nothing open here is stored by lot or serial number.").ToString();
		}
		return AllLinked(Numbered, "move_line_ids").IsEmpty() ? LOCTEXT("NoLinesToNumber", "There are no goods on the lines yet to give numbers to.").ToString() : LOCTEXT("AllNumbered", "Every line has its number already.").ToString();
	}
} // namespace

// The lines are written in the user's own name: whoever may not change them may not number them.
std::string FLotMove::NumberLines_Implementation()
{
	std::string Said;
	RequirePlacesSeen(*this);
	RequireMayChangeMoves(*this);
	Env().Atomic([&]
	{
		LockTransfersThenMoves(*this);
		const FRecordset Numbered = Unfinished(*this).Filtered([](const FRecordset& Move)
		{ return IsNumbered(Move.Sudo().Related("product_id")); });
		std::map<st_id, size_t> ByProduct;
		for (const FRecordset&& Move : Numbered)
		{
			if (const size_t Count = NumberLinesOf(Move); Count != 0)
			{
				ByProduct[IdIn(Move, "product_id")] += Count;
			}
		}
		Said = WhatWasNumbered(Numbered, ByProduct);
	});
	return Said;
}

std::string FLotTransfer::NumberLines_Implementation()
{
	RequireMayChangeTransfers(*this);
	return std::string(AllLinked(*this, "move_ids").Call(Stock::NumberLines));
}

void FLotTransfer::ComputeLacksNumbers_Implementation()
{
	const FRecordset Lines = Unfinished(Base::Search(Env()["stock.move.line"], FDomain{{.Field = "picking_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}})).Filtered([](const FRecordset& Line)
	{ return SaysNoLot(Line.Sudo()) && IsNumbered(Line.Sudo().Related("product_id")); });
	const FRecordset Lacking = Lines.Mapped("picking_id");
	for (const FLotTransfer& Transfer : *this)
	{
		Transfer.LacksNumbers = Lacking.Contains(Transfer.Id());
	}
}

// Every lot asked for is of the move's product and company, or of no company; a serial is asked for once for each piece.
void FLotMove::ConfirmWithLots_Implementation(FSuper Super)
{
	RequirePlacesSeen(*this);
	for (const FRecordset&& Move : Sudo())
	{
		const FRecordset Lots = Move.Related("restrict_lot_ids");
		const FRecordset Product = Move.Related("product_id");
		if (Lots.IsEmpty())
		{
			continue;
		}
		for (const FRecordset&& Lot : Lots)
		{
			if (IdIn(Lot, "product_id") != Product.Id())
			{
				throw FError(LOCTEXT("LotOfOtherProduct", "This lot or serial number is of another product."));
			}
		}
		if (IsSerial(Product) && Move.Get("product_qty").AsFloat() > Lots.Num() + (QuantityStep / 2))
		{
			throw FError(LOCTEXT("FewerSerialsThanPieces", "The move asks for more pieces than it names serial numbers."));
		}
	}
	RequireOneCompany(*this, {"restrict_lot_ids"});
	Super();
}

#undef LOCTEXT_NAMESPACE
