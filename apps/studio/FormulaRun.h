// Working out a formula that was checked (FormulaCheck.h) for one record, with exact decimals (Decimal.h). It never fails: what
// has no answer (a division by nothing, a number too large to keep) gives an empty field, since a stored value that failed would
// keep every later change of its record from being saved.
#pragma once

#include "FieldDefinition.h"

#include <ranges>

namespace Studio
{
	// What a field holds afterwards, by its kind: nothing; yes or no; a whole number; a decimal number or an amount; a text or the
	// key of a choice; a date.
	using FWorkedOut = std::variant<std::monostate, bool, int64_t, double, std::string, Strata::FDateValue>;

	class FFormulaRun
	{
	public:
		// The values of FFormula::Fields: exactly one for each, in their order. Of a link that leads nowhere they are empty.
		FFormulaRun(const FFormula& InFormula, Strata::TListView<const Strata::FValue> InValues)
			: Formula(InFormula), Values(InValues)
		{
		}
		FFormulaRun(const FFormulaRun&) = delete;
		FFormulaRun& operator=(const FFormulaRun&) = delete;
		FFormulaRun(FFormulaRun&&) = delete;
		FFormulaRun& operator=(FFormulaRun&&) = delete;
		~FFormulaRun() = default;

		// `CurrencyDigits`: the decimals an amount is kept to, those of the record's currency.
		FWorkedOut WorkOut(int CurrencyDigits) const
		{
			const std::optional<FFormulaValue> Value = ValueOf(Formula.Root);
			if (!Value)
			{
				return {};
			}
			if (const Strata::FDecimal* Number = std::get_if<Strata::FDecimal>(&*Value))
			{
				return Kept(*Number, CurrencyDigits);
			}
			if (const std::string* Text = std::get_if<std::string>(&*Value))
			{
				// A record can still hold a choice that is offered no more: the engine would refuse it.
				const bool bGone = Formula.Kind == EFieldKind::Choice && std::ranges::find(Formula.Choices, *Text) == Formula.Choices.end();
				return bGone ? FWorkedOut() : FWorkedOut(std::string(FirstCharacters(*Text, LongestText)));
			}
			if (const Strata::FDateValue* Day = std::get_if<Strata::FDateValue>(&*Value))
			{
				return *Day;
			}
			const bool* YesNo = std::get_if<bool>(&*Value);
			return YesNo ? FWorkedOut(*YesNo) : FWorkedOut();
		}

	private:
		// A part without an answer is none of these, and so is all that is made of it.
		using FAnswer = std::optional<FFormulaValue>;
		using FNumber = std::optional<Strata::FDecimal>;

		const FFormula& Formula;
		Strata::TListView<const Strata::FValue> Values;

		FWorkedOut Kept(const Strata::FDecimal& Number, int CurrencyDigits) const
		{
			const bool bWhole = Formula.Kind == EFieldKind::Whole;
			const FNumber Rounded = Number.Rounded(bWhole ? 0 : Formula.Kind == EFieldKind::Money ? CurrencyDigits
			                                                                                      : Formula.Digits);
			if (!Rounded)
			{
				return {};
			}
			return bWhole ? FWorkedOut(Rounded->ToWhole()) : FWorkedOut(Rounded->ToValue());
		}

		// Calls itself for the parts of a part: ten deep at the most, as it was checked.
		FAnswer ValueOf(const FPiece& Piece) const
		{
			switch (Piece.Does)
			{
				case EPiece::Field:
					return FieldValue(Piece.Field);
				case EPiece::Written:
					return Piece.Value;
				case EPiece::Plus:
				case EPiece::Minus:
				case EPiece::Times:
				case EPiece::Divided:
				case EPiece::Least:
				case EPiece::Most:
					return Calculated(Piece);
				case EPiece::Round:
				{
					const FNumber Number = NumberFrom(Piece.Of[0]);
					return Answer(Number ? Number->Rounded(Piece.Digits) : Number);
				}
				case EPiece::Joined:
					return Joined(Piece);
				case EPiece::DaysAfter:
					return DaysAfter(Piece);
				case EPiece::DaysBetween:
					return DaysBetween(Piece);
				case EPiece::EitherOr:
					break;
			}
			const std::optional<bool> bHolds = Holds(Piece.Conditions);
			return bHolds ? ValueOf(Piece.Of[*bHolds ? 0 : 1]) : FAnswer(); // the other part is not worked out: "if it is not 0, divide by it" has an answer
		}
		static FAnswer Answer(const FNumber& Number)
		{
			return Number ? FAnswer(*Number) : FAnswer();
		}
		FNumber NumberFrom(const FPiece& Piece) const
		{
			const FAnswer Value = ValueOf(Piece);
			const Strata::FDecimal* Number = Value ? std::get_if<Strata::FDecimal>(&*Value) : nullptr; // none where another formula had no answer
			return Number ? FNumber(*Number) : FNumber();
		}

		FAnswer FieldValue(size_t Field) const
		{
			const Strata::FValue& Value = Values[Field];
			const EGives Gives = Formula.Fields[Field].Gives;
			const FFormulaValue Empty = EmptyOf(Gives, Formula.Fields[Field].bWorkedOut);
			if (Value.IsNull())
			{
				return Empty;
			}
			switch (Gives)
			{
				case EGives::Number:
				case EGives::Money:
					return Answer(Value.Raw.type == ST_FLOAT ? Strata::FDecimal::FromValue(Value.AsFloat()) : Strata::FDecimal::FromWhole(Value.AsInt()));
				case EGives::YesNo:
					return Value.AsBool();
				case EGives::Day:
					return IsKeptDay(Value.AsDate()) ? FAnswer(Value.AsDate()) : FAnswer();
				case EGives::Text:
					// A long text can have millions of letters. One more than a text of a formula can have is all that matters:
					// no result is longer, and no condition holds for a text that goes on.
					// untested: a cut further on gives the same, only slower
					return std::string(FirstCharacters(Value.AsStr(), LongestText + 1));
				case EGives::Choice:
					return Value.AsStr().empty() ? Empty : FFormulaValue(std::string(Value.AsStr()));
				case EGives::Record:
					break;
			}
			return Value.AsInt() == 0 ? Empty : FFormulaValue(true); // which record it is, nobody asks
		}

		// ---- numbers ----

		static FNumber Together(EPiece Does, const Strata::FDecimal& Left, const Strata::FDecimal& Right)
		{
			if (Does == EPiece::Least || Does == EPiece::Most)
			{
				return Does == EPiece::Least ? std::min(Left, Right) : std::max(Left, Right);
			}
			if (Does == EPiece::Times || Does == EPiece::Divided)
			{
				return Does == EPiece::Times ? Left.Times(Right) : Left.DividedBy(Right);
			}
			return Does == EPiece::Plus ? Left.Plus(Right) : Left.Minus(Right);
		}
		FAnswer Calculated(const FPiece& Piece) const
		{
			FNumber Out = NumberFrom(Piece.Of[0]);
			for (size_t At = 1; At < Piece.Of.size(); ++At)
			{
				const FNumber Next = NumberFrom(Piece.Of[At]);
				Out = Out && Next ? Together(Piece.Does, *Out, *Next) : FNumber();
			}
			return Answer(Out);
		}

		// ---- texts and dates ----

		FAnswer Joined(const FPiece& Piece) const
		{
			std::string Out;
			for (const FPiece& Part : Piece.Of)
			{
				const FAnswer Text = ValueOf(Part);
				if (!Text)
				{
					return {};
				}
				Out += std::get<std::string>(*Text);
			}
			return std::string(FirstCharacters(Out, LongestText));
		}
		FAnswer DaysAfter(const FPiece& Piece) const
		{
			const FAnswer Start = ValueOf(Piece.Of[0]);
			const FNumber Days = NumberFrom(Piece.Of[1]);
			if (!Start || !Days || std::holds_alternative<std::monostate>(*Start))
			{
				return Days ? Start : FAnswer(); // no date gives no date
			}
			const Strata::FDateValue Day = std::get<Strata::FDateValue>(*Start) + Days->ToWhole();
			return IsKeptDay(Day) ? FAnswer(Day) : FAnswer();
		}
		FAnswer DaysBetween(const FPiece& Piece) const
		{
			const FAnswer From = ValueOf(Piece.Of[0]), To = ValueOf(Piece.Of[1]);
			const Strata::FDateValue* First = From ? std::get_if<Strata::FDateValue>(&*From) : nullptr;
			const Strata::FDateValue* Last = To ? std::get_if<Strata::FDateValue>(&*To) : nullptr;
			return First && Last ? Answer(Strata::FDecimal::FromWhole(*Last - *First)) : FAnswer(); // without a date nobody knows how many: not 0
		}

		// ---- conditions ----

		// Whether the conditions hold together: read from the end, so that what joins two finds their answers there.
		std::optional<bool> Holds(const std::vector<FCondition>& Conditions) const
		{
			std::vector<bool> Answers;
			for (const FCondition& One : Conditions | std::views::reverse)
			{
				if (One.Joining == EJoining::None)
				{
					const FAnswer Value = FieldValue(One.Field);
					if (!Value)
					{
						return std::nullopt;
					}
					Answers.push_back(Passes(One, *Value));
					continue;
				}
				const bool bFirst = Answers.back();
				if (One.Joining == EJoining::Not)
				{
					Answers.back() = !bFirst;
					continue;
				}
				Answers.pop_back();
				const bool bSecond = Answers.back();
				Answers.back() = One.Joining == EJoining::Both ? bFirst && bSecond : bFirst || bSecond;
			}
			return std::ranges::find(Answers, false) == Answers.end();
		}
		// As a search finds it: an empty date is neither before nor after another one, and is not among any. So is a number that
		// another formula left empty, which a search counts as 0 (EmptyOf).
		static bool Passes(const FCondition& Test, const FFormulaValue& Value)
		{
			const FFormulaValue& Asked = Test.Values.front();
			const bool bAmong = std::ranges::find(Test.Values, Value) != Test.Values.end();
			const bool bThere = !std::holds_alternative<std::monostate>(Value);
			switch (Test.Test)
			{
				case ETest::Equal:
				case ETest::AmongThem:
					return bAmong;
				case ETest::NotEqual:
				case ETest::NotAmongThem:
					return !bAmong;
				case ETest::Less:
					return bThere && Value < Asked;
				case ETest::AtMost:
					return bThere && Value <= Asked;
				case ETest::More:
					return bThere && Value > Asked;
				case ETest::AtLeast:
					break;
			}
			return bThere && Value >= Asked;
		}
	};
} // namespace Studio
