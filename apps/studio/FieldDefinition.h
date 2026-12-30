// A field made in Studio, once its definition is checked (FieldCheck.h), and a formula once it is (FormulaCheck.h): what is made
// from the JSON an editor sends, so that nothing after the check reads that JSON again.
#pragma once

#include "Decimal.h"
#include "FieldKinds.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace Studio
{
	// What a part of a formula gives. An amount of money is a number of one currency; a record is only asked whether it is there.
	enum class EGives : uint8_t
	{
		Number,
		Money,
		Text,
		YesNo,
		Day,
		Choice,
		Record
	};

	// A value on its way through a formula: nothing (an empty date, no choice, no record), or what the part gives. A choice is its key.
	using FFormulaValue = std::variant<std::monostate, bool, Strata::FDecimal, Strata::FDateValue, std::string>;

	// What an empty field counts as: a number as 0, as in a table calculation. But a number another formula left empty had no answer
	// (a division by nothing), and is nothing here too: as 0 it would make a wrong amount that looks right.
	inline FFormulaValue EmptyOf(EGives Gives, bool bWorkedOut)
	{
		switch (Gives)
		{
			case EGives::Number:
			case EGives::Money:
				return bWorkedOut ? FFormulaValue() : FFormulaValue(Strata::FDecimal());
			case EGives::Text:
				return std::string();
			case EGives::YesNo:
				return false;
			case EGives::Day:
			case EGives::Choice:
			case EGives::Record:
				break;
		}
		return std::monostate();
	}

	// Whether a day can be kept: from the first day of year 1 to the last of 9999, which is what a date is written with.
	inline bool IsKeptDay(Strata::FDateValue Day)
	{
		return Day >= Strata::FDateValue::Of(1, 1, 1) && Day <= Strata::FDateValue::Of(9999, 12, 31);
	}

	enum class ETest : uint8_t
	{
		Equal,
		NotEqual,
		Less,
		AtMost,
		More,
		AtLeast,
		AmongThem,
		NotAmongThem
	};
	// One entry of the conditions of an "if", in the order they are written: a test, or what joins the next two, or turns the next.
	enum class EJoining : uint8_t
	{
		None, // a test
		Both,
		Either,
		Not
	};
	struct FCondition
	{
		EJoining Joining = EJoining::None;
		size_t Field = 0; // its number among FFormula::Fields
		ETest Test = ETest::Equal;
		std::vector<FFormulaValue> Values; // one, but for the last two tests
	};

	enum class EPiece : uint8_t
	{
		Field,
		Written,
		Plus,
		Minus,
		Times,
		Divided,
		Least,
		Most,
		Round,
		Joined,
		DaysAfter,
		DaysBetween,
		EitherOr // "if", with what counts then and what counts otherwise
	};
	// A part of a formula with the parts it is made of.
	struct FPiece
	{
		EPiece Does = EPiece::Written;
		size_t Field = 0;                   // of Field: its number among FFormula::Fields
		int Digits = 0;                     // of Round
		FFormulaValue Value;                // of Written
		std::vector<FCondition> Conditions; // of EitherOr
		std::vector<FPiece> Of;             // the parts it is made of; of EitherOr: what counts when they hold, then what counts otherwise
	};

	// A field a formula reads: "amount_total", or "partner_id.x_rate" of the record that partner_id links to.
	struct FFormulaField
	{
		std::string Path;
		EGives Gives;
		bool bWorkedOut; // by a formula of its own
	};

	struct FFormula
	{
		FPiece Root;
		std::vector<FFormulaField> Fields;
		std::vector<std::string> Roles; // who may see the result: those who see what it is worked out from; none: whoever sees the record
		EFieldKind Kind = EFieldKind::ShortText;
		int Digits = 0;                   // of a decimal number
		std::string CurrencyField;        // of an amount
		std::vector<std::string> Choices; // the keys a choice can be

		// What the engine has to be told the field depends on. The currency is read to round an amount, whatever the formula says:
		// left out, the engine would refuse to read it, and no record of the model could be saved.
		std::vector<std::string> DependsOn() const
		{
			std::vector<std::string> Out;
			std::ranges::transform(Fields, std::back_inserter(Out), &FFormulaField::Path);
			if (Kind == EFieldKind::Money && std::ranges::find(Out, CurrencyField) == Out.end()) // a condition can ask whether there is one
			{
				Out.push_back(CurrencyField);
			}
			return Out;
		}
	};

	struct FChoice
	{
		std::string Key, Label;
	};

	struct FFieldDefinition
	{
		std::string Model, Name, Label, Help;
		FFieldKind Kind = FieldKinds.front();
		std::vector<FChoice> Choices;
		std::string LinkedModel;
		std::string CurrencyField;
		int Digits = 2;
		FDocument StartsWith;    // a value somebody wrote down, as the editor gave it; null for none
		std::string MovingStart; // or a word of MovingStarts
		bool bMustFill = false;
		bool bReadOnly = false;
		std::vector<std::string> Roles; // only those somebody chose: who sees the field is SeenBy
		std::optional<FFormula> Formula;

		// The roles the field is declared with, one of them being enough; none: whoever sees the record. Without roles of its own a
		// field is seen by those who see what it is worked out from; its own were checked to be among those.
		const std::vector<std::string>& SeenBy() const
		{
			return Roles.empty() && Formula ? Formula->Roles : Roles;
		}
	};
} // namespace Studio
