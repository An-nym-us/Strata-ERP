// Stock at a moment in the past: what is there now, less what came in and plus what went out since. The database adds both
// up, so the time it takes grows with the stock there is and with what was moved since, not with the whole history.
#include "StockAtDate.h"
#include "StockEngineParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// An answer longer than this is not read by anybody: narrower questions are asked for.
	constexpr size_t MostAnswerLines = 10000;
	// How often the reading starts again when stock is moved while it reads.
	constexpr int MostTries = 5;

	constexpr auto QuestionLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"location_id", "stock.location"}, {"categ_id", "product.category"}, {"product_id", "product.product"}});

	// Product, place, lot and owner; 0 for what the question does not tell apart.
	using FAnswerKey = std::array<st_id, 4>;
	using FAnswer = std::map<FAnswerKey, double>;

	// What a question is about, worked out once for all its readings.
	struct FScope
	{
		FEnv System;
		std::vector<st_id> Places;
		FDomain Products;
		FDatetimeValue Moment;
		std::string Detail;

		// `InPlaces` and `InProducts`: which of them the question is about.
		FScope(const FRecordset& Question, const FDomain& InPlaces, FDomain&& InProducts)
			: System(Question.Env().Sudo()), Places(Base::Search(Question.Env()["stock.location"], InPlaces).Ids()), Products(std::move(InProducts)), Moment(Question.Get("moment").AsDatetime()), Detail(Question.Get("detail").AsStr())
		{
		}
	};

	FScope ScopeOf(const FRecordset& Question)
	{
		// The places the user sees that are a company's own: places every company shares hold several companies' stock.
		FDomain Places{{.Field = "usage", .OperatorCode = ST_EQ, .Value = "internal"}, {.Field = "company_id", .OperatorCode = ST_NE, .Value = FValue()}};
		if (!Question.Get("location_id").IsNull())
		{
			Places = Places && FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = Question.Get("location_id")}};
		}
		FDomain Products{{.Field = "product_id.type", .OperatorCode = ST_EQ, .Value = "consu"}, {.Field = "product_id.store_by", .OperatorCode = ST_NE, .Value = "untracked"}};
		if (!Question.Get("product_id").IsNull())
		{
			Products = Products && FDomain{{.Field = "product_id", .OperatorCode = ST_EQ, .Value = Question.Get("product_id")}};
		}
		if (!Question.Get("categ_id").IsNull())
		{
			Products = Products && FDomain{{.Field = "product_id.categ_id", .OperatorCode = ST_CHILD_OF, .Value = Question.Get("categ_id")}};
		}
		Places.WithArchived();
		return {Question, Places, std::move(Products)};
	}

	// Adds `Sign` times the quantities of a model's records at the scope's places, by what the question tells apart.
	void AddUp(FAnswer& Into, const FScope& Scope, std::string_view Model, const FDomain& Which, std::string_view PlaceField, std::string_view Amount, double Sign)
	{
		const std::string Place(PlaceField);
		const std::string Sum = std::string(Amount) + ":sum";
		const FDomain Asked = Which && Scope.Products && FDomain{{.Field = Place, .OperatorCode = ST_IN, .Value = FValue::Ids(Scope.Places)}};
		// access: only at places the user sees, whose stock is theirs to read (CountAtDate asks their right to stock)
		// review: added up as the system: against the rules of stock and move lines, and what is told of hidden products, lots and owners
		const FRecordset Records = Scope.System[Model];
		std::vector<std::vector<FValue>> Rows;
		if (Scope.Detail == "product")
		{
			Rows = Records.ReadGroup(Asked, {"product_id"}, {Sum});
		}
		else if (Scope.Detail == "place")
		{
			Rows = Records.ReadGroup(Asked, {"product_id", Place}, {Sum});
		}
		else
		{
			Rows = Records.ReadGroup(Asked, {"product_id", Place, "lot_id", "owner_id"}, {Sum});
		}
		for (const std::vector<FValue>& Row : Rows)
		{
			FAnswerKey Key{};
			for (size_t Column = 0; Column + 1 < Row.size(); ++Column)
			{
				Key.at(Column) = Row.at(Column).IsNull() ? 0 : Row.at(Column).AsInt();
			}
			Into[Key] += Sign * Row.back().AsFloat();
		}
	}
	// What was moved since the moment, taken back: out of where it went, into where it came from.
	std::pair<FAnswer, FAnswer> MovedSince(const FScope& Scope)
	{
		const FDomain Since{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}, {.Field = "date", .OperatorCode = ST_GT, .Value = FValue(Scope.Moment)}};
		std::pair<FAnswer, FAnswer> Moved;
		AddUp(Moved.first, Scope, "stock.move.line", Since, "location_dest_id", "quantity_product_uom", -1);
		AddUp(Moved.second, Scope, "stock.move.line", Since, "location_id", "quantity_product_uom", 1);
		return Moved;
	}

	// A step that moves stock changes the lines and the stock at one moment. Read before and after the stock, the moves
	// since are the same only when none ended in between: then all three readings are of one moment.
	FAnswer StockAt(const FScope& Scope)
	{
		for (int Try = 0; Try < MostTries; ++Try)
		{
			const std::pair<FAnswer, FAnswer> Moved = MovedSince(Scope);
			FAnswer Answer;
			AddUp(Answer, Scope, "stock.quant", FDomain(), "location_id", "quantity", 1);
			if (MovedSince(Scope) != Moved)
			{
				continue;
			}
			for (const FAnswer& Part : {Moved.first, Moved.second})
			{
				for (const auto& [Key, Quantity] : Part)
				{
					Answer[Key] += Quantity;
				}
			}
			std::erase_if(Answer, [](const auto& Each) noexcept
			{ return IsAboutZero(Each.second); });
			return Answer;
		}
		throw FError(LOCTEXT("StockMoving", "Stock is being moved faster than it can be read. Ask again, or for fewer places.")); // untested: only when five readings in a row are each overtaken by a move
	}
} // namespace

FRecordset FStockAtDate::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, QuestionLinks);
	return Super(Vals);
}

bool FStockAtDate::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, QuestionLinks);
	return Super(Vals);
}

void FStockAtDate::CountAtDate_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	Env()["stock.quant"].CheckAccess(EPerm::Read);
	Env()["stock.move.line"].CheckAccess(EPerm::Read);
	const FAnswer Answer = StockAt(ScopeOf(*this));
	if (Answer.size() > MostAnswerLines)
	{
		throw FError(FLocText::Format(LOCTEXT("AnswerTooLong", "That is more than {0} lines. Choose a place, a category or a product, or show less detail."), std::to_string(MostAnswerLines)));
	}
	std::vector<FVals> Lines;
	for (const auto& [Key, Quantity] : Answer)
	{
		const auto [Product, Place, Lot, Owner] = Key;
		Lines.push_back(Env().Vals({{"question_id", FValue::Ref(Id())}, {"product_id", FValue::Ref(Product)}, {"location_id", LinkOrNone(Place)}, {"lot_id", LinkOrNone(Lot)}, {"owner_id", LinkOrNone(Owner)}, {"quantity", FValue(Quantity)}}));
	}
	Env().Atomic([&]
	{
		Base::Unlink(Related("line_ids"));
		Env()["stock.at.date.line"].CreateMany(Lines);
		Base::Write(*this, Env().Vals({{"counted_at", FValue(Now())}}));
	});
}

#undef LOCTEXT_NAMESPACE
