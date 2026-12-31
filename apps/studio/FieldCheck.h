// Checking the definition of a field somebody makes in Studio, as the editor sends it:
//   {"name": "x_deposit", "label": "Deposit", "kind": "money", "currency_field": "currency_id", "formula": {...}}
// Whatever it says is held against a closed list: what a kind has no use for is refused, not passed over.
//   name, label, kind     always; the kinds are those of FieldKinds.h, the name is made by NameFor
//   help, roles           "roles": ["sale.group_sale_manager"], one of them being enough; none: whoever sees the record and what a formula reads
//   must_fill, read_only  true or false
//   choices               of a choice: [{"key": "cargo", "label": "Cargo"}]
//   linked_model          of a link and of several of a list
//   currency_field        of an amount: the field of the record that says which money it is
//   digits                of a decimal number: 0 to 6, and 2 where it is not said
//   start_with            {"value": ...}, or {"what": "today"}: a word of MovingStarts
//   formula               the tree of FormulaCheck.h; such a field has no starting value and is never "must be filled in"
// Whether the name is free, and whether the field was changed since it was read, is for whoever keeps the definition to ask.
#pragma once

#include "FormulaCheck.h"

#define LOCTEXT_NAMESPACE "Studio"

namespace Studio
{
	// Checks one definition, for a model.
	class FFieldCheck
	{
	public:
		FFieldCheck(const FDocument& InSent, const FDeclarations& InDeclared)
			: Sent(InSent), Declared(InDeclared)
		{
		}
		FFieldCheck(const FFieldCheck&) = delete;
		FFieldCheck& operator=(const FFieldCheck&) = delete;
		FFieldCheck(FFieldCheck&&) = delete;
		FFieldCheck& operator=(FFieldCheck&&) = delete;
		~FFieldCheck() = default;

		FFieldDefinition Check(const std::string& Model)
		{
			if (!TakesFields(Model, Declared))
			{
				throw Strata::FError(LOCTEXT("NoFieldsHere", "No field can be added here."));
			}
			Out.Model = Model;
			ReadKind();
			ReadWords();
			ReadRoles();
			ReadChoices();
			ReadLink();
			ReadCurrency();
			ReadDigits();
			Out.bMustFill = FlagIn("must_fill");
			Out.bReadOnly = FlagIn("read_only");
			ReadStart();
			ReadFormula();
			return Out;
		}

	private:
		const FDocument& Sent;
		const FDeclarations& Declared;
		FFieldDefinition Out{};

		[[noreturn]] static void RefuseDefinition()
		{
			throw Strata::FError(LOCTEXT("NoDefinition", "This field cannot be read."));
		}
		[[noreturn]] static void RefuseStart()
		{
			throw Strata::FError(LOCTEXT("NoStart", "The starting value does not fit this kind of field."));
		}
		bool Has(const char* Member) const
		{
			return MemberOf(Sent, Member) != nullptr;
		}
		bool FlagIn(const char* Member) const
		{
			const FDocument* Flag = MemberOf(Sent, Member);
			if (Flag && !Flag->is_boolean())
			{
				RefuseDefinition();
			}
			return Flag && Flag->get<bool>();
		}

		// The kind, and that nothing is said that such a field has no use for.
		void ReadKind()
		{
			const auto Known = std::ranges::find(FieldKinds, TextOf(Sent, "kind"), &FFieldKind::Word);
			if (Known == FieldKinds.end())
			{
				RefuseDefinition();
			}
			Out.Kind = *Known;
			static constexpr std::array<std::string_view, 9> OfEveryKind{{"name", "label", "kind", "help", "roles", "must_fill", "read_only", "start_with", "formula"}};
			static constexpr std::array<std::pair<std::string_view, EFieldKind>, 5> OfOneKind{{{"choices", EFieldKind::Choice}, {"linked_model", EFieldKind::Link}, {"linked_model", EFieldKind::Several}, {"currency_field", EFieldKind::Money}, {"digits", EFieldKind::Decimal}}};
			for (const auto& One : Sent.items())
			{
				if (std::ranges::find(OfEveryKind, One.key()) == OfEveryKind.end() && std::ranges::find(OfOneKind, std::pair<std::string_view, EFieldKind>(One.key(), Out.Kind.Kind)) == OfOneKind.end())
				{
					RefuseDefinition();
				}
			}
		}
		void ReadWords()
		{
			Out.Name = TextOf(Sent, "name");
			Out.Label = TextOf(Sent, "label");
			Out.Help = TextOf(Sent, "help");
			if (!IsFieldName(Out.Name))
			{
				RefuseDefinition(); // nobody types a name: NameFor makes it
			}
			if (!IsLabel(Out.Label))
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("NoLabel", "Give the field a name of at most {0} characters, on one line."), LongestLabel));
			}
			if (!IsOneLine(Out.Help, LongestHelp))
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("NoHelp", "The help text is one line of at most {0} characters."), LongestHelp));
			}
		}
		void ReadRoles()
		{
			const FDocument None = FDocument::array();
			const FDocument& Listed = ListOf(Sent, "roles", None);
			if (Listed.size() > MostRoles) // each is a question to the database
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("RolesMost", "Choose at most {0} roles."), MostRoles));
			}
			for (const FDocument& One : Listed)
			{
				if (!One.is_string() || std::ranges::find(Out.Roles, One.get<std::string>()) != Out.Roles.end())
				{
					RefuseDefinition();
				}
				Out.Roles.push_back(One.get<std::string>());
				if (!IsPlainName(Out.Roles.back()) || !Declared.HasRole(Out.Roles.back()))
				{
					throw Strata::FError(Strata::FLocText::Format(LOCTEXT("NoRole", "There is no role '{0}'."), FirstCharacters(Out.Roles.back(), LongestLabel)));
				}
			}
		}
		void ReadChoices()
		{
			const FDocument None = FDocument::array();
			const FDocument& Listed = ListOf(Sent, "choices", None);
			if ((Out.Kind.Kind == EFieldKind::Choice && Listed.empty()) || Listed.size() > MostChoices)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("ChoicesMost", "Give 1 to {0} choices."), MostChoices));
			}
			for (const FDocument& One : Listed)
			{
				const FChoice Choice{TextOf(One, "key"), TextOf(One, "label")};
				// The engine keeps choices as lines of "key=label", so neither may hold what ends a line, and no key an equals sign.
				if (One.size() != 2 || !IsPlainName(Choice.Key) || Choice.Key.size() > LongestLabel || std::ranges::find(Out.Choices, Choice.Key, &FChoice::Key) != Out.Choices.end())
				{
					RefuseDefinition();
				}
				if (!IsLabel(Choice.Label))
				{
					throw Strata::FError(Strata::FLocText::Format(LOCTEXT("ChoiceLabel", "Give each choice a name of at most {0} characters, on one line."), LongestLabel));
				}
				Out.Choices.push_back(Choice);
			}
		}
		void ReadLink()
		{
			Out.LinkedModel = TextOf(Sent, "linked_model");
			const bool bLinks = Out.Kind.Kind == EFieldKind::Link || Out.Kind.Kind == EFieldKind::Several;
			if (bLinks && !CanBeLinkedTo(Out.LinkedModel, Declared))
			{
				throw Strata::FError(LOCTEXT("NoLinkedModel", "Choose which kind of record this field links to."));
			}
		}
		void ReadCurrency()
		{
			Out.CurrencyField = TextOf(Sent, "currency_field");
			if (Out.Kind.Kind != EFieldKind::Money)
			{
				return;
			}
			const std::optional<FDeclaredField> Found = Declared.Field(Out.Model, Out.CurrencyField);
			if (!Found || Found->bSecret || !Found->bStored || Found->Type != ST_F_MANY2ONE || Found->LinkedModel != "res.currency")
			{
				throw Strata::FError(LOCTEXT("NoCurrency", "An amount of money needs a currency, and there is none here to choose. Use a decimal number."));
			}
		}
		void ReadDigits()
		{
			const int64_t Digits = NumberOf(Sent, "digits", Out.Digits);
			if (Digits < 0 || Digits > MostFieldDecimals)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("DigitsMost", "A decimal number has 0 to {0} decimals."), MostFieldDecimals));
			}
			Out.Digits = static_cast<int>(Digits);
		}

		// ---- what a new record begins with ----

		void ReadStart()
		{
			if (!Has("start_with"))
			{
				return;
			}
			const FDocument& Start = *MemberOf(Sent, "start_with");
			const FDocument* Value = MemberOf(Start, "value");
			if (Start.size() != 1)
			{
				RefuseDefinition();
			}
			if (Value != nullptr)
			{
				RequireStart(*Value);
				Out.StartsWith = *Value;
				return;
			}
			Out.MovingStart = TextOf(Start, "what");
			if (std::ranges::none_of(MovingStarts, [&](const FMovingStart& One) noexcept
			{ return One.Word == Out.MovingStart && One.Kind == Out.Kind.Kind && One.LinkedModel == Out.LinkedModel; }))
			{
				RefuseStart();
			}
		}
		void RequireStart(const FDocument& Value) const
		{
			if (!CanStartWith(Value))
			{
				RefuseStart();
			}
		}
		// Of a long text, an amount, a link and several of a list no value can be written down to begin with.
		bool CanStartWith(const FDocument& Value) const
		{
			const EFieldKind Kind = Out.Kind.Kind;
			const std::string Words = Value.is_string() ? Value.get<std::string>() : std::string();
			if (Kind == EFieldKind::ShortText)
			{
				return !Words.empty() && IsOneLine(Words, LongestText);
			}
			if (Kind == EFieldKind::Whole)
			{
				return Value.is_number_integer() && Strata::FDecimal::FromText(Value.dump());
			}
			if (Kind == EFieldKind::Decimal)
			{
				return Value.is_number() && Strata::FDecimal::FromValue(Value.get<double>());
			}
			if (Kind == EFieldKind::YesNo)
			{
				return Value.is_boolean();
			}
			if (Kind == EFieldKind::Day)
			{
				Strata::FDateValue Day;
				return Strata::FDateValue::Parse(Words, Day) && IsKeptDay(Day);
			}
			if (Kind == EFieldKind::Moment)
			{
				Strata::FDatetimeValue Moment;
				return Strata::FDatetimeValue::Parse(Words, Moment) && IsKeptDay(Moment.Date());
			}
			return Kind == EFieldKind::Choice && std::ranges::find(Out.Choices, Words, &FChoice::Key) != Out.Choices.end();
		}

		void ReadFormula()
		{
			const FDocument* Tree = MemberOf(Sent, "formula");
			if (!Tree)
			{
				return;
			}
			if (Out.bMustFill || Has("start_with")) // its result can be empty, and is there from the beginning
			{
				RefuseDefinition();
			}
			Out.Formula = FFormulaCheck(Out, Declared).Check(*Tree);
		}
	};
} // namespace Studio

#undef LOCTEXT_NAMESPACE
