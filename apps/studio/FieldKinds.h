// The fields people make in Studio: the closed list of kinds, how a field is named for the program, and which models take one.
//
// Of this the app calls only the texts yet (Buttons.cpp), and nothing of FieldDefinition.h, FieldCheck.h, FormulaCheck.h and
// FormulaRun.h: a draft takes no field before publishing can make one (steps 4 to 7 of the plan for fields and models). Until
// then only tests do. They are headers because the tests and the fuzz targets are programs of their own and link no app.
#pragma once

#include "Conditions.h"
#include "Declarations.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Studio
{
	inline constexpr size_t LongestLabel = 80, LongestHelp = 500, LongestText = 250; // characters: of a label or a choice, of a help text, of a short text
	inline constexpr size_t ShortestName = 3, LongestName = 40;
	inline constexpr size_t MostChoices = 100, MostRoles = 20;
	inline constexpr int MostFieldDecimals = 6;

	enum class EFieldKind : uint8_t
	{
		ShortText,
		LongText,
		Whole,
		Decimal,
		Money,
		YesNo,
		Day,
		Moment,
		Choice,
		Link,
		Several
	};

	struct FFieldKind
	{
		EFieldKind Kind;
		std::string_view Word; // as a definition says it
		uint32_t Type;         // as the engine says it
		bool bWorkedOut;       // a formula can give it
	};
	inline constexpr std::array<FFieldKind, 11> FieldKinds{{
		{EFieldKind::ShortText, "text", ST_F_CHAR, true},
		{EFieldKind::LongText, "long_text", ST_F_TEXT, false},
		{EFieldKind::Whole, "whole", ST_F_INT, true},
		{EFieldKind::Decimal, "decimal", ST_F_FLOAT, true},
		{EFieldKind::Money, "money", ST_F_MONETARY, true},
		{EFieldKind::YesNo, "yes_no", ST_F_BOOL, true},
		{EFieldKind::Day, "date", ST_F_DATE, true},
		{EFieldKind::Moment, "moment", ST_F_DATETIME, false},
		{EFieldKind::Choice, "choice", ST_F_SELECTION, true},
		{EFieldKind::Link, "link", ST_F_MANY2ONE, false},
		{EFieldKind::Several, "several", ST_F_MANY2MANY, false},
	}};

	// What a new record can begin with that is only known as it is made.
	struct FMovingStart
	{
		std::string_view Word;
		EFieldKind Kind;
		std::string_view LinkedModel; // of a link: the records it is about
	};
	inline constexpr std::array<FMovingStart, 4> MovingStarts{{
		{"today", EFieldKind::Day, ""},
		{"now", EFieldKind::Moment, ""},
		{"user", EFieldKind::Link, "res.users"},      // whoever makes the record
		{"company", EFieldKind::Link, "res.company"}, // the one they work in
	}};

	// ---- texts ----

	// Whether a byte of UTF-8 begins a character.
	inline bool BeginsCharacter(char Byte)
	{
		return (static_cast<unsigned char>(Byte) & 0xC0) != 0x80;
	}
	// The first characters of a text, never half of one.
	inline std::string_view FirstCharacters(std::string_view Text, size_t Most)
	{
		size_t End = 0;
		for (size_t Count = 0; End < Text.size(); ++End)
		{
			Count += BeginsCharacter(Text[End]) ? size_t{1} : size_t{0};
			if (Count > Most)
			{
				break;
			}
		}
		return Text.substr(0, End);
	}
	// Letters from the first to the last, both among them. The bytes of UTF-8 stand in the order of the letters' numbers, so that
	// two letters are compared as they are.
	using FLetterRange = std::pair<std::string_view, std::string_view>;
	inline bool IsWithin(std::string_view Letter, Strata::TListView<const FLetterRange> Ranges)
	{
		return std::ranges::any_of(Ranges, [&](const FLetterRange& One) noexcept
		{ return Letter >= One.first && Letter <= One.second; });
	}
	// Whether a letter ends a line, controls a terminal or turns the direction of writing: the same ones the host takes out of a
	// text from outside (src/basics/OutsideText.cpp), which an app cannot ask.
	inline bool IsControl(std::string_view Letter)
	{
		static constexpr std::array<FLetterRange, 4> Controls{{
			{std::string_view("\0", 1), "\x1F"},
			{"\x7F", "\xC2\x9F"},             // U+007F to U+009F
			{"\xE2\x80\xA8", "\xE2\x80\xAE"}, // U+2028 to U+202E: ends of lines and of paragraphs, and directions
			{"\xE2\x81\xA6", "\xE2\x81\xA9"}  // U+2066 to U+2069: directions
		}};
		return IsWithin(Letter, Controls);
	}
	// Whether there is something to see of a letter, so that it is no kind of space, no end of a line and none without a width.
	inline bool IsSeen(std::string_view Letter)
	{
		static constexpr std::array<FLetterRange, 9> Unseen{{
			{" ", " "},
			{"\xC2\xA0", "\xC2\xA0"},         // U+00A0: a space that breaks no line
			{"\xC2\xAD", "\xC2\xAD"},         // U+00AD: where a word may be broken
			{"\xE2\x80\x80", "\xE2\x80\x8F"}, // U+2000 to U+200F: spaces, and what joins or parts letters
			{"\xE2\x80\xAF", "\xE2\x80\xAF"}, // U+202F: a narrow space
			{"\xE2\x81\x9F", "\xE2\x81\xA4"}, // U+205F to U+2064: a space, and signs without a width
			{"\xE3\x80\x80", "\xE3\x80\x80"}, // U+3000: a wide space
			{"\xE3\x85\xA4", "\xE3\x85\xA4"}, // U+3164: an empty Korean letter
			{"\xEF\xBB\xBF", "\xEF\xBB\xBF"}  // U+FEFF: the mark some programs begin a text with
		}};
		return !IsControl(Letter) && !IsWithin(Letter, Unseen);
	}
	inline bool HasLetter(std::string_view Text, bool (*IsWanted)(std::string_view Letter))
	{
		while (!Text.empty())
		{
			const std::string_view Letter = FirstCharacters(Text, 1);
			if (IsWanted(Letter))
			{
				return true;
			}
			Text.remove_prefix(Letter.size());
		}
		return false;
	}
	// Whether a text is on one line, without a control, and no longer than this. Letters without a width are let be: words of
	// Persian and Hindi are written with them.
	inline bool IsOneLine(std::string_view Text, size_t Most)
	{
		return FirstCharacters(Text, Most).size() == Text.size() && !HasLetter(Text, IsControl);
	}
	// The same for what a person has to write: a text of which nothing is seen says nothing.
	inline bool IsLabel(std::string_view Text)
	{
		return IsOneLine(Text, LongestLabel) && HasLetter(Text, IsSeen);
	}

	// ---- names ----

	// Whether a letter can stand in the name of a field: these alone reach the database as they are.
	inline bool IsNameLetter(char Letter)
	{
		return (Letter >= 'a' && Letter <= 'z') || (Letter >= '0' && Letter <= '9') || Letter == '_';
	}
	// Every name of a field made in Studio begins with x_, which no app of Strata uses and Odoo keeps for people's own fields.
	inline bool IsFieldName(std::string_view Name)
	{
		return Name.starts_with("x_") && Name.size() >= ShortestName && Name.size() <= LongestName && std::ranges::all_of(Name, IsNameLetter);
	}
	// The name for a field somebody calls `Label`, the next free one where it is taken: x_deposit, x_deposit_2. A label without
	// a letter a name can have gives x_field_1. `IsTaken` is asked as the system: a name can be taken by what the person does not see.
	inline std::string NameFor(std::string_view Label, const std::function<bool(const std::string&)>& IsTaken)
	{
		std::string Words;
		for (const char Letter : Label)
		{
			const char Small = Letter >= 'A' && Letter <= 'Z' ? static_cast<char>(Letter - 'A' + 'a') : Letter;
			if (Small != '_' && IsNameLetter(Small))
			{
				Words += Small;
			}
			else if (!Words.empty() && Words.back() != '_')
			{
				Words += '_';
			}
		}
		constexpr std::string_view Start = "x_";
		Words.resize(std::min(Words.size(), LongestName - Start.size()));
		if (Words.ends_with('_'))
		{
			Words.pop_back();
		}
		const std::string Plain = std::string(Start) + (Words.empty() ? "field" : Words);
		std::string Name = Words.empty() ? Plain + "_1" : Plain;
		for (int Number = 2; IsTaken(Name); ++Number) // ends: a table has 1600 columns at the most
		{
			const std::string End = "_" + std::to_string(Number);
			Name = Plain.substr(0, LongestName - End.size()) + End;
		}
		return Name;
	}

	// ---- where a field may be made ----

	// Whether a model takes fields made in Studio: one with records that people keep. Nothing the server itself works with, and
	// nothing rights are worked out from. What is not known is a no.
	inline bool TakesFields(const std::string& Model, const FDeclarations& Declared)
	{
		const std::optional<FDeclaredModel> Found = Declared.Model(Model);
		return Found && !Found->bAbstract && !Found->bPassing && !Found->bByCode && !Found->bGivesRights &&
		       !Model.starts_with("ir.") && !Model.starts_with("studio.") && Model != "res.users" && Model != "res.groups";
	}
	// Whether a field may link to records of a model.
	inline bool CanBeLinkedTo(const std::string& Model, const FDeclarations& Declared)
	{
		const std::optional<FDeclaredModel> Found = Declared.Model(Model);
		return Found && !Found->bAbstract && !Found->bPassing;
	}
} // namespace Studio
