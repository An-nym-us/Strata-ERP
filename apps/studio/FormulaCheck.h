// Checking the formula of a worked-out field. An editor sends it as a tree of a closed list of parts, never as text, and what
// is not in the list is refused, in words for whoever makes the formula:
//   {"field": "amount_total"}  {"field": "partner_id.x_rate"}        a field of the record, or of one it links to
//   {"number": "0.3"}  {"text": "a"}  {"yes": true}  {"date": "2026-12-31"}  {"choice": "cargo"}      written out
//   {"plus": [..]}  {"times": [..]}  {"least": [..]}  {"most": [..]}     two parts or more
//   {"minus": [.., ..]}  {"divided": [.., ..]}                           the first less the second, or divided by it
//   {"round": .., "digits": 2}  {"joined": [..]}
//   {"days_after": [a date, days]}  {"days_between": [from a date, to a date]}
//   {"if": [["state", "=", "sale"]], "then": .., "else": ..}             conditions as a filter has them (Conditions.h)
#pragma once

#include "FieldDefinition.h"

#include <iterator>
#include <set>

#define LOCTEXT_NAMESPACE "Studio"

namespace Studio
{
	inline constexpr size_t MostPieces = 100; // of one formula: its parts, its conditions and the values they list. What a record costs is known by it
	inline constexpr int DeepestFormula = 10;
	inline constexpr size_t MostFieldsRead = 20;
	inline constexpr size_t MostJoined = 20;

	// Checks one formula, for the field the definition describes: a new one for each. The rest of the definition is checked before.
	class FFormulaCheck
	{
	public:
		FFormulaCheck(const FFieldDefinition& InDefinition, const FDeclarations& InDeclared)
			: Definition(InDefinition), Declared(InDeclared)
		{
		}
		FFormulaCheck(const FFormulaCheck&) = delete;
		FFormulaCheck& operator=(const FFormulaCheck&) = delete;
		FFormulaCheck(FFormulaCheck&&) = delete;
		FFormulaCheck& operator=(FFormulaCheck&&) = delete;
		~FFormulaCheck() = default;

		FFormula Check(const FDocument& Tree)
		{
			if (!Definition.Kind.bWorkedOut)
			{
				throw Strata::FError(LOCTEXT("NotWorkedOut", "A field of this kind cannot be worked out."));
			}
			Out.Kind = Definition.Kind.Kind;
			Out.Digits = Definition.Digits;
			Out.CurrencyField = Definition.CurrencyField;
			std::ranges::transform(Definition.Choices, std::back_inserter(Out.Choices), &FChoice::Key);
			FPart Root = PartOf(Tree, 1);
			RequireFitting(Root.Given);
			RequireNoCircle();
			// One role is enough to see a field, so each of its own has to be one that may see what the formula reads.
			if (!Out.Roles.empty() && std::ranges::any_of(Definition.Roles, [&](const std::string& Role)
			{ return std::ranges::find(Out.Roles, Role) == Out.Roles.end(); }))
			{
				throw Strata::FError(LOCTEXT("SeenByMore", "This field would show somebody what they may not see: it is worked out from a field kept for other roles."));
			}
			Out.Root = std::move(Root.Piece);
			return Out;
		}

	private:
		// What a part gives, as far as it matters for what may be done with it.
		struct FGiven
		{
			EGives Gives = EGives::Number;
			bool bWhole = false;             // a number that never has decimals
			bool bWritten = false;           // a number made of written ones alone: beside money it is an amount of that money
			std::vector<std::string> Keys{}; // the choices it can be
		};
		struct FPart
		{
			FPiece Piece{};
			FGiven Given{};
		};
		// A part as it was sent: all of it, what stands under its word, and how deep it lies.
		struct FSent
		{
			const FDocument* All;
			const FDocument* Of;
			EPiece Does;
			int Depth;
		};
		struct FReadField
		{
			std::string Label;
			FGiven Given;
		};

		const FFieldDefinition& Definition;
		const FDeclarations& Declared;
		FFormula Out{};
		std::vector<FReadField> ReadFields{}; // beside Out.Fields
		size_t Pieces = 0;
		std::string Currency{}; // the field that says which money the amounts read are

		[[noreturn]] static void RefuseFormula()
		{
			throw Strata::FError(LOCTEXT("NoFormula", "This formula cannot be read."));
		}
		// Refuses with a sentence about `Name`, of which no more is said back than a label can have.
		[[noreturn]] static void RefuseNamed(const Strata::FLocText& Sentence, std::string_view Name)
		{
			throw Strata::FError(Strata::FLocText::Format(Sentence, FirstCharacters(Name, LongestLabel)));
		}
		void CountPiece()
		{
			++Pieces;
			if (Pieces > MostPieces)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("FormulaLong", "This formula has more than {0} parts. Work a piece of it out in a field of its own."), MostPieces));
			}
		}
		static std::string WordsIn(const FDocument& Sent)
		{
			if (!Sent.is_string())
			{
				RefuseFormula();
			}
			return Sent.get<std::string>();
		}

		// ---- parts ----

		FPart PartOf(const FDocument& Tree, int Depth)
		{
			struct FWay
			{
				const char* Word;
				EPiece Does;
				size_t Members;
				FPart (FFormulaCheck::*Read)(const FSent&);
			};
			static constexpr std::array<FWay, 17> Ways{{
				{"field", EPiece::Field, 1, &FFormulaCheck::ReadField},
				{"number", EPiece::Written, 1, &FFormulaCheck::ReadNumber},
				{"text", EPiece::Written, 1, &FFormulaCheck::ReadText},
				{"yes", EPiece::Written, 1, &FFormulaCheck::ReadYes},
				{"date", EPiece::Written, 1, &FFormulaCheck::ReadDate},
				{"choice", EPiece::Written, 1, &FFormulaCheck::ReadChoice},
				{"plus", EPiece::Plus, 1, &FFormulaCheck::ReadSum},
				{"minus", EPiece::Minus, 1, &FFormulaCheck::ReadSum},
				{"least", EPiece::Least, 1, &FFormulaCheck::ReadSum},
				{"most", EPiece::Most, 1, &FFormulaCheck::ReadSum},
				{"times", EPiece::Times, 1, &FFormulaCheck::ReadTimes},
				{"divided", EPiece::Divided, 1, &FFormulaCheck::ReadDivided},
				{"round", EPiece::Round, 2, &FFormulaCheck::ReadRound},
				{"joined", EPiece::Joined, 1, &FFormulaCheck::ReadJoined},
				{"days_after", EPiece::DaysAfter, 1, &FFormulaCheck::ReadDaysAfter},
				{"days_between", EPiece::DaysBetween, 1, &FFormulaCheck::ReadDaysBetween},
				{"if", EPiece::EitherOr, 3, &FFormulaCheck::ReadIf},
			}};
			CountPiece();
			if (Depth > DeepestFormula)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("FormulaDeep", "This formula has more than {0} steps within each other. Work a piece of it out in a field of its own."), DeepestFormula));
			}
			for (const FWay& Way : Ways)
			{
				const FDocument* Of = Tree.is_object() ? MemberOf(Tree, Way.Word) : nullptr;
				if (Of != nullptr && Tree.size() == Way.Members)
				{
					return (this->*Way.Read)({.All = &Tree, .Of = Of, .Does = Way.Does, .Depth = Depth});
				}
			}
			RefuseFormula();
		}
		// The parts listed under a word.
		std::vector<FPart> PartsOf(const FSent& Sent, size_t Fewest, size_t Most)
		{
			if (!Sent.Of->is_array() || Sent.Of->size() < Fewest || Sent.Of->size() > Most)
			{
				RefuseFormula();
			}
			std::vector<FPart> Parts;
			for (const FDocument& One : *Sent.Of)
			{
				Parts.push_back(PartOf(One, Sent.Depth + 1));
			}
			return Parts;
		}
		static FPart Made(const FSent& Sent, std::vector<FPart> Parts, FGiven Given)
		{
			FPart Whole{.Given = std::move(Given)};
			Whole.Piece.Does = Sent.Does;
			for (FPart& Part : Parts)
			{
				Whole.Piece.Of.push_back(std::move(Part.Piece));
			}
			return Whole;
		}
		static FPart Written(FFormulaValue Value, FGiven Given)
		{
			FPart Whole{.Given = std::move(Given)};
			Whole.Piece.Value = std::move(Value);
			return Whole;
		}

		// ---- what is written out ----

		FPart ReadNumber(const FSent& Sent)
		{
			const std::string Words = WordsIn(*Sent.Of);
			const std::optional<Strata::FDecimal> Number = Strata::FDecimal::FromText(Words);
			if (!Number)
			{
				RefuseNamed(LOCTEXT("NoNumber", "'{0}' is no number a formula can work with. Write digits, and a point before the decimals: up to 18 digits on each side of it."), Words);
			}
			return Written(*Number, {.Gives = EGives::Number, .bWhole = Number->IsWhole(), .bWritten = true});
		}
		FPart ReadText(const FSent& Sent)
		{
			return Written(LineIn(*Sent.Of), {.Gives = EGives::Text});
		}
		FPart ReadYes(const FSent& Sent)
		{
			if (!Sent.Of->is_boolean())
			{
				RefuseFormula();
			}
			return Written(Sent.Of->get<bool>(), {.Gives = EGives::YesNo});
		}
		FPart ReadDate(const FSent& Sent)
		{
			return Written(DayIn(*Sent.Of), {.Gives = EGives::Day});
		}
		FPart ReadChoice(const FSent& Sent)
		{
			std::string Key = WordsIn(*Sent.Of);
			return Written(Key, {.Gives = EGives::Choice, .Keys = {Key}});
		}
		static std::string LineIn(const FDocument& Sent)
		{
			std::string Words = WordsIn(Sent);
			if (!IsOneLine(Words, LongestText))
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("NoText", "A text in a formula is one line of at most {0} characters."), LongestText));
			}
			return Words;
		}
		static Strata::FDateValue DayIn(const FDocument& Sent)
		{
			const std::string Words = WordsIn(Sent);
			Strata::FDateValue Day;
			if (!Strata::FDateValue::Parse(Words, Day) || !IsKeptDay(Day))
			{
				RefuseNamed(LOCTEXT("NoDate", "'{0}' is no date. Write it like 2026-12-31."), Words);
			}
			return Day;
		}

		// ---- numbers and money ----

		static bool IsNumber(const FPart& Part) noexcept
		{
			return Part.Given.Gives == EGives::Number || Part.Given.Gives == EGives::Money;
		}
		static bool IsMoney(const FPart& Part) noexcept
		{
			return Part.Given.Gives == EGives::Money;
		}
		static void RequireNumbers(const std::vector<FPart>& Parts)
		{
			if (!std::ranges::all_of(Parts, IsNumber))
			{
				throw Strata::FError(LOCTEXT("NotNumbers", "Only numbers and amounts of money can be calculated with."));
			}
		}
		// What several numbers are that are added, or compared, or of which one is taken: all of them money, or none. A number that
		// is only written there ("Total + 5") is as much money as what it stands beside; a number read from a field is not.
		static FGiven Alike(const std::vector<FPart>& Parts)
		{
			RequireNumbers(Parts);
			const auto IsWritten = [](const FPart& Part) noexcept
			{ return Part.Given.bWritten; };
			if (std::ranges::any_of(Parts, IsMoney))
			{
				if (!std::ranges::all_of(Parts, [&](const FPart& Part) noexcept
				{ return IsMoney(Part) || IsWritten(Part); }))
				{
					throw Strata::FError(LOCTEXT("MoneyAndNumber", "An amount of money and a number that is none cannot be put together."));
				}
				return {.Gives = EGives::Money};
			}
			return {.Gives = EGives::Number, .bWhole = AreWhole(Parts), .bWritten = std::ranges::all_of(Parts, IsWritten)};
		}
		static bool AreWhole(const std::vector<FPart>& Parts)
		{
			return std::ranges::all_of(Parts, [](const FPart& Part) noexcept
			{ return Part.Given.bWhole; });
		}
		FPart ReadSum(const FSent& Sent)
		{
			std::vector<FPart> Parts = PartsOf(Sent, 2, Sent.Does == EPiece::Minus ? 2 : Sent.Of->size()); // of any number: CountPiece says when there are too many
			FGiven Given = Alike(Parts);
			return Made(Sent, std::move(Parts), std::move(Given));
		}
		FPart ReadTimes(const FSent& Sent)
		{
			std::vector<FPart> Parts = PartsOf(Sent, 2, Sent.Of->size());
			RequireNumbers(Parts);
			const auto Amounts = std::ranges::count_if(Parts, IsMoney);
			if (Amounts > 1)
			{
				throw Strata::FError(LOCTEXT("MoneyTimesMoney", "An amount of money can be multiplied by a number, not by another amount."));
			}
			FGiven Given = Amounts ? FGiven{.Gives = EGives::Money} : Alike(Parts);
			return Made(Sent, std::move(Parts), std::move(Given));
		}
		FPart ReadDivided(const FSent& Sent)
		{
			std::vector<FPart> Parts = PartsOf(Sent, 2, 2);
			RequireNumbers(Parts);
			const bool bMoney = IsMoney(Parts[0]);
			if (!bMoney && IsMoney(Parts[1]))
			{
				throw Strata::FError(LOCTEXT("NumberByMoney", "A number cannot be divided by an amount of money."));
			}
			// Money divided by money is how often the one goes into the other: a number.
			FGiven Given{.Gives = bMoney && !IsMoney(Parts[1]) ? EGives::Money : EGives::Number};
			Given.bWritten = Parts[0].Given.bWritten && Parts[1].Given.bWritten;
			return Made(Sent, std::move(Parts), std::move(Given));
		}
		FPart ReadRound(const FSent& Sent)
		{
			const int64_t Digits = NumberOf(*Sent.All, "digits", -1);
			if (Digits < 0 || Digits > MostFieldDecimals)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("RoundTo", "A number is rounded to 0 to {0} decimals."), MostFieldDecimals));
			}
			std::vector<FPart> Parts;
			Parts.push_back(PartOf(*Sent.Of, Sent.Depth + 1));
			RequireNumbers(Parts);
			FGiven Given = Parts[0].Given;
			Given.bWhole = Given.bWhole || Digits == 0;
			FPart Whole = Made(Sent, std::move(Parts), std::move(Given));
			Whole.Piece.Digits = static_cast<int>(Digits);
			return Whole;
		}

		// ---- texts, dates and "if" ----

		FPart ReadJoined(const FSent& Sent)
		{
			if (Sent.Of->is_array() && Sent.Of->size() > MostJoined)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("JoinedMost", "At most {0} texts are joined at once."), MostJoined));
			}
			std::vector<FPart> Parts = PartsOf(Sent, 2, MostJoined);
			if (!std::ranges::all_of(Parts, [](const FPart& Part) noexcept
			{ return Part.Given.Gives == EGives::Text; }))
			{
				throw Strata::FError(LOCTEXT("NotTexts", "Only texts can be joined."));
			}
			return Made(Sent, std::move(Parts), {.Gives = EGives::Text});
		}
		FPart ReadDaysAfter(const FSent& Sent)
		{
			std::vector<FPart> Parts = PartsOf(Sent, 2, 2);
			if (Parts[0].Given.Gives != EGives::Day || Parts[1].Given.Gives != EGives::Number || !Parts[1].Given.bWhole)
			{
				throw Strata::FError(LOCTEXT("NotDaysAfter", "Days are added to a date, and only whole days. Round the number first."));
			}
			return Made(Sent, std::move(Parts), {.Gives = EGives::Day});
		}
		FPart ReadDaysBetween(const FSent& Sent)
		{
			std::vector<FPart> Parts = PartsOf(Sent, 2, 2);
			if (Parts[0].Given.Gives != EGives::Day || Parts[1].Given.Gives != EGives::Day)
			{
				throw Strata::FError(LOCTEXT("NotDates", "Days are counted from one date to another."));
			}
			return Made(Sent, std::move(Parts), {.Gives = EGives::Number, .bWhole = true});
		}
		FPart ReadIf(const FSent& Sent)
		{
			const FDocument* Then = MemberOf(*Sent.All, "then");
			const FDocument* Otherwise = MemberOf(*Sent.All, "else");
			if (!Then || !Otherwise)
			{
				RefuseFormula();
			}
			std::vector<FCondition> Conditions = ConditionsOf(*Sent.Of);
			std::vector<FPart> Parts;
			Parts.push_back(PartOf(*Then, Sent.Depth + 1));
			Parts.push_back(PartOf(*Otherwise, Sent.Depth + 1));
			FGiven Given = Parts[0].Given;
			if (std::ranges::all_of(Parts, IsNumber))
			{
				Given = Alike(Parts);
			}
			else if (Given.Gives != Parts[1].Given.Gives)
			{
				throw Strata::FError(LOCTEXT("Branches", "Both answers of an \"if\" have to be of one kind: two numbers, two texts, two dates."));
			}
			else
			{
				Given.Keys.insert(Given.Keys.end(), Parts[1].Given.Keys.begin(), Parts[1].Given.Keys.end());
			}
			FPart Whole = Made(Sent, std::move(Parts), std::move(Given));
			Whole.Piece.Conditions = std::move(Conditions);
			return Whole;
		}

		// ---- fields ----

		FPart ReadField(const FSent& Sent)
		{
			const std::string Path = WordsIn(*Sent.Of);
			FPart Whole;
			Whole.Piece.Does = EPiece::Field;
			Whole.Piece.Field = UseField(Path);
			Whole.Given = ReadFields[Whole.Piece.Field].Given;
			if (Whole.Given.Gives == EGives::Record)
			{
				RefuseNamed(LOCTEXT("WholeRecord", "'{0}' is a whole record. Choose one of its fields."), ReadFields[Whole.Piece.Field].Label);
			}
			return Whole;
		}
		// The number of a field among those the formula reads; it joins them where it is new.
		size_t UseField(const std::string& Path)
		{
			const auto Known = std::ranges::find(Out.Fields, Path, &FFormulaField::Path);
			if (Known != Out.Fields.end())
			{
				return static_cast<size_t>(Known - Out.Fields.begin());
			}
			if (Out.Fields.size() == MostFieldsRead)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("FormulaFields", "A formula reads at most {0} fields."), MostFieldsRead));
			}
			const FDeclaredField Field = FieldAt(Path);
			ReadFields.push_back({Field.Label, GivenBy(Field)});
			Out.Fields.push_back({Path, ReadFields.back().Given.Gives, Field.Reads.has_value()});
			return Out.Fields.size() - 1;
		}
		FDeclaredField FieldAt(const std::string& Path)
		{
			const size_t Dot = Path.find('.');
			return Dot == std::string::npos ? FieldOf(Definition.Model, Path) : LinkedFieldAt(Path, Dot);
		}
		// A field of the record that one of this record links to; `Dot`: where the path parts the two.
		FDeclaredField LinkedFieldAt(const std::string& Path, size_t Dot)
		{
			if (Strata::HasPart(Path.substr(Dot + 1), '.'))
			{
				throw Strata::FError(LOCTEXT("TooFar", "A formula reads the record itself and the records it links to, and no further."));
			}
			const FDeclaredField Link = FieldOf(Definition.Model, Path.substr(0, Dot));
			if (Link.Type != ST_F_MANY2ONE)
			{
				RefuseNamed(LOCTEXT("NoLink", "'{0}' does not link to one record."), Link.Label);
			}
			FDeclaredField Field = FieldOf(Link.LinkedModel, Path.substr(Dot + 1));
			if (Field.Type == ST_F_MONETARY)
			{
				RefuseNamed(LOCTEXT("MoneyElsewhere", "'{0}' is money of another record, which can be in another currency."), Field.Label);
			}
			return Field;
		}
		// A field a formula may read. A secret one is not spoken of: it is refused as one that is not there, and so is one of which
		// nobody said who sees it.
		FDeclaredField FieldOf(const std::string& Model, const std::string& Name)
		{
			std::optional<FDeclaredField> Found = Declared.Field(Model, Name);
			if (!Found || Found->bSecret || !Found->Roles)
			{
				RefuseNamed(LOCTEXT("NoField", "There is no field '{0}' here."), Name);
			}
			if (!Found->bStored)
			{
				RefuseNamed(LOCTEXT("NotKept", "'{0}' is worked out each time somebody looks at it. A formula reads only what is kept."), Found->Label);
			}
			TakeRoles(*Found->Roles);
			return std::move(*Found);
		}
		// The result is kept for whom all it is worked out from is kept for. A list of roles means that one of them is enough, so two
		// different lists cannot be asked for together.
		void TakeRoles(std::vector<std::string> Roles)
		{
			std::ranges::stable_sort(Roles);
			if (!Out.Roles.empty() && !Roles.empty() && Roles != Out.Roles)
			{
				throw Strata::FError(LOCTEXT("OtherRoles", "This formula reads fields that are kept for different roles, so there is nobody its result could be shown to."));
			}
			Out.Roles = Roles.empty() ? Out.Roles : Roles;
		}
		FGiven GivenBy(const FDeclaredField& Field)
		{
			switch (Field.Type)
			{
				case ST_F_CHAR:
				case ST_F_TEXT:
					return {.Gives = EGives::Text};
				case ST_F_INT:
					return {.Gives = EGives::Number, .bWhole = true};
				case ST_F_FLOAT:
					return {.Gives = EGives::Number};
				case ST_F_MONETARY:
					TakeCurrency(Field);
					return {.Gives = EGives::Money};
				case ST_F_BOOL:
					return {.Gives = EGives::YesNo};
				case ST_F_DATE:
				case ST_F_DATETIME: // its day, by the clock moments are kept in (UTC): what is kept cannot depend on who looks
					return {.Gives = EGives::Day};
				case ST_F_SELECTION:
					return {.Gives = EGives::Choice, .Keys = Field.Choices};
				case ST_F_MANY2ONE:
					return {.Gives = EGives::Record};
				default: // lists of records, files, formatted text
					RefuseNamed(LOCTEXT("NoValue", "'{0}' is nothing a formula can work with: it reads texts, numbers, amounts, dates, choices, and yes or no."), Field.Label);
			}
		}
		void TakeCurrency(const FDeclaredField& Field)
		{
			if (Field.CurrencyField.empty())
			{
				RefuseNamed(LOCTEXT("NoCurrencyKnown", "It is not known in which currency '{0}' is."), Field.Label);
			}
			if (!Currency.empty() && Currency != Field.CurrencyField)
			{
				RefuseCurrencies();
			}
			Currency = Field.CurrencyField;
		}
		[[noreturn]] static void RefuseCurrencies()
		{
			throw Strata::FError(LOCTEXT("TwoCurrencies", "The amounts of this formula can be in different currencies. Use amounts of one currency."));
		}

		// ---- conditions ----

		// How many answers behind it a condition joins.
		static constexpr size_t AnswersNeeded(EJoining Joining) noexcept
		{
			if (Joining == EJoining::None)
			{
				return 0;
			}
			return Joining == EJoining::Not ? 1 : 2;
		}

		std::vector<FCondition> ConditionsOf(const FDocument& Sent)
		{
			if (!Sent.is_array())
			{
				RefuseFormula();
			}
			std::vector<FCondition> Conditions;
			for (const FDocument& One : Sent)
			{
				CountPiece();
				Conditions.push_back(One.is_string() ? JoiningOf(One) : TestOf(One));
			}
			// Read from the end, as they are worked out: what joins two needs two answers behind it, "not" needs one.
			size_t Answers = 0;
			for (size_t Left = Conditions.size(); Left > 0; --Left)
			{
				const size_t Needed = AnswersNeeded(Conditions.at(Left - 1).Joining);
				if (Answers < Needed)
				{
					RefuseFormula();
				}
				Answers = Answers - Needed + 1;
			}
			if (Answers == 0) // an "if" without a condition
			{
				RefuseFormula();
			}
			return Conditions;
		}
		static FCondition JoiningOf(const FDocument& Sent)
		{
			const std::string Word = Sent.get<std::string>();
			if (Word != "&" && Word != "|" && Word != "!")
			{
				RefuseFormula();
			}
			return {.Joining = Word == "&" ? EJoining::Both : Word == "|" ? EJoining::Either
			                                                              : EJoining::Not};
		}
		// One test: a field, an operator, a value.
		FCondition TestOf(const FDocument& Sent)
		{
			static constexpr std::array<std::pair<std::string_view, ETest>, 8> Tests{{{"=", ETest::Equal}, {"!=", ETest::NotEqual}, {"<", ETest::Less}, {"<=", ETest::AtMost}, {">", ETest::More}, {">=", ETest::AtLeast}, {"in", ETest::AmongThem}, {"not in", ETest::NotAmongThem}}};
			if (!Sent.is_array() || Sent.size() != 3)
			{
				RefuseFormula();
			}
			const std::string Operator = WordsIn(Sent[1]);
			const auto Known = std::ranges::find(Tests, Operator, &std::pair<std::string_view, ETest>::first);
			if (Known == Tests.end())
			{
				throw Strata::FError(LOCTEXT("NoSuchTest", "An \"if\" compares the whole value of a field. It cannot look for a part of a text or into other records."));
			}
			FCondition Test{.Field = UseField(WordsIn(Sent[0])), .Test = Known->second};
			const bool bAmong = Test.Test == ETest::AmongThem || Test.Test == ETest::NotAmongThem;
			if (bAmong != Sent[2].is_array() || (bAmong && Sent[2].empty()))
			{
				RefuseFormula();
			}
			if (!bAmong)
			{
				Test.Values.push_back(ComparedWith(Test, Sent[2]));
				return Test;
			}
			for (const FDocument& One : Sent[2])
			{
				CountPiece();
				Test.Values.push_back(ComparedWith(Test, One));
			}
			return Test;
		}
		// Whether values of this kind can be compared so. `bWithEmpty`: with nothing, to ask whether there is a value at all.
		static bool CanCompare(EGives Gives, ETest Test, bool bWithEmpty)
		{
			if (Test == ETest::Equal || Test == ETest::NotEqual)
			{
				return Gives != EGives::Record || bWithEmpty;
			}
			if (Test == ETest::AmongThem || Test == ETest::NotAmongThem)
			{
				return Gives != EGives::Record && Gives != EGives::YesNo && !bWithEmpty;
			}
			return (Gives == EGives::Number || Gives == EGives::Money || Gives == EGives::Day) && !bWithEmpty;
		}
		FFormulaValue ComparedWith(const FCondition& Test, const FDocument& Sent) const
		{
			const FReadField& Field = ReadFields[Test.Field];
			const EGives Gives = Field.Given.Gives;
			const bool bEmpty = Gives != EGives::YesNo && Sent.is_boolean() && !Sent.get<bool>(); // a filter writes "is empty" so
			if (!CanCompare(Gives, Test.Test, bEmpty))
			{
				RefuseNamed(LOCTEXT("NotCompared", "'{0}' cannot be compared in this way."), Field.Label);
			}
			if (bEmpty)
			{
				return EmptyOf(Gives, Out.Fields[Test.Field].bWorkedOut);
			}
			if (Gives == EGives::YesNo && Sent.is_boolean())
			{
				return Sent.get<bool>();
			}
			if (Gives == EGives::Text && Sent.is_string())
			{
				return LineIn(Sent);
			}
			if (Gives == EGives::Day && Sent.is_string())
			{
				return DayIn(Sent);
			}
			if (Gives == EGives::Choice && Sent.is_string())
			{
				RequireChoice(Field.Given.Keys, Sent.get<std::string>());
				return Sent.get<std::string>();
			}
			if ((Gives == EGives::Number || Gives == EGives::Money) && Sent.is_number())
			{
				// A filter writes a number as JSON does; a whole one is read digit by digit, as no double could hold all of them.
				if (const auto Number = Sent.is_number_integer() ? Strata::FDecimal::FromText(Sent.dump()) : Strata::FDecimal::FromValue(Sent.get<double>()))
				{
					return *Number;
				}
			}
			RefuseNamed(LOCTEXT("OtherKind", "'{0}' is compared with a value of another kind."), Field.Label);
		}
		static void RequireChoice(const std::vector<std::string>& Keys, const std::string& Key)
		{
			if (std::ranges::find(Keys, Key) == Keys.end())
			{
				RefuseNamed(LOCTEXT("NoChoice", "'{0}' is none of the choices."), Key);
			}
		}

		// ---- the whole ----

		// Refuses a formula that gives something else than the field holds. A number is as good as an amount in the field's own currency.
		void RequireFitting(const FGiven& Given) const
		{
			static constexpr std::array<std::pair<EFieldKind, EGives>, 8> Fitting{{{EFieldKind::ShortText, EGives::Text}, {EFieldKind::Whole, EGives::Number}, {EFieldKind::Decimal, EGives::Number}, {EFieldKind::Money, EGives::Money}, {EFieldKind::Money, EGives::Number}, {EFieldKind::YesNo, EGives::YesNo}, {EFieldKind::Day, EGives::Day}, {EFieldKind::Choice, EGives::Choice}}};
			const EFieldKind Kind = Definition.Kind.Kind;
			if (std::ranges::find(Fitting, std::pair(Kind, Given.Gives)) == Fitting.end())
			{
				throw Strata::FError(LOCTEXT("WrongResult", "What this formula gives does not fit this kind of field."));
			}
			if (Kind == EFieldKind::Money && !Currency.empty() && Currency != Definition.CurrencyField)
			{
				RefuseCurrencies();
			}
			for (const std::string& Key : Given.Keys)
			{
				RequireChoice(Out.Choices, Key);
			}
		}
		// Refuses a formula that reads, however many formulas are between, the field it is for: on another record too, since the engine
		// works a field out for every record alike.
		void RequireNoCircle() const
		{
			std::vector<std::pair<std::string, std::string>> Left; // the model, and the way to a field from there
			for (const FFormulaField& Field : Out.Fields)
			{
				Left.emplace_back(Definition.Model, Field.Path);
			}
			std::set<std::pair<std::string, std::string>> Seen;
			while (!Left.empty())
			{
				const std::pair<std::string, std::string> Next = std::move(Left.back());
				Left.pop_back();
				if (!Seen.insert(Next).second)
				{
					continue;
				}
				const auto& [Model, Path] = Next;
				const size_t Dot = Path.find('.');
				const std::string Name = Path.substr(0, Dot);
				if (Model == Definition.Model && Name == Definition.Name)
				{
					RefuseNamed(LOCTEXT("Circle", "'{0}' would be worked out from itself."), Definition.Label);
				}
				const std::optional<FDeclaredField> Field = Declared.Field(Model, Name);
				if (Field && Dot != std::string::npos)
				{
					Left.emplace_back(Field->LinkedModel, Path.substr(Dot + 1));
				}
				for (const std::string& Read : Field && Field->Reads ? *Field->Reads : std::vector<std::string>())
				{
					Left.emplace_back(Model, Read);
				}
			}
		}
	};
} // namespace Studio

#undef LOCTEXT_NAMESPACE
