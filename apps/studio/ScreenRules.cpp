// What is on a screen, asked for or locked only sometimes, and the bar over the columns of a board (ScreenRules.h). A client works these
// out for each record (client/src/views/pyexpr.js); the server never does, so they hide and do not protect.
#include "ScreenRules.h"
#include "ChangeParts.h"
#include "Changes.h"
#include "FieldKinds.h"
#include "ScreenFields.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace Studio
{
	namespace
	{
		constexpr size_t MostRules = 5;
		constexpr size_t MostValues = 20;       // of one rule, and choices with a colour of their own in a bar
		constexpr size_t LongestValue = 200;    // characters
		constexpr double GreatestNumber = 1e15; // beyond it a browser's numbers are not exact to the unit

		constexpr std::array<std::string_view, 3> Sometimes{{"invisible", "required", "readonly"}};
		constexpr std::array<std::string_view, 6> Hideable{{"field", "group", "page", "button", "separator", "notebook"}};
		constexpr std::array<std::string_view, 6> Comparisons{{"=", "!=", "<", "<=", ">", ">="}};
		constexpr std::array<std::string_view, 4> Tones{{"success", "warning", "danger", "info"}};

		// ---- writing ----

		// A text between quotes, on one line. No quote is escaped: one with both kinds is refused. An o after a blank is written \o, as " or " is
		// what parts an app's condition from ours (`separator` in WhenOf): the engine would take a text that says so apart.
		std::string Worded(const std::string& Text)
		{
			const char Quote = Text.find('\'') != std::string::npos ? '"' : '\'';
			if (Text.empty() || !IsOneLine(Text, LongestValue) || Text.find(Quote) != std::string::npos)
			{
				RefuseChange();
			}
			std::string Out(1, Quote);
			for (const char Letter : Text)
			{
				Out += Letter == '\\' || (Letter == 'o' && Out.back() == ' ') ? "\\" : "";
				Out += Letter;
			}
			return Out + Quote;
		}

		std::string Numbered(const FDocument& Number)
		{
			const double Value = Number.get<double>();
			if (std::abs(Value) > GreatestNumber)
			{
				RefuseChange();
			}
			return Number.is_number_integer() ? Number.dump() : std::format("{:.6f}", Value); // the client reads no exponent
		}

		std::string ValueText(const FDocument& Value)
		{
			if (!Value.is_string() && !Value.is_number())
			{
				RefuseChange();
			}
			return Value.is_string() ? Worded(Value.get<std::string>()) : Numbered(Value);
		}

		// A plain name of a field of the records themselves: not one of linked records, and nothing that could be more than a name.
		std::string FieldIn(const FDocument& Said)
		{
			if (!Said.is_string() || Said.get_ref<const std::string&>().empty() || !std::ranges::all_of(Said.get_ref<const std::string&>(), IsNameLetter))
			{
				RefuseChange();
			}
			return Said.get<std::string>();
		}

		// Several parts as one, in brackets.
		std::string Together(const std::vector<std::string>& Parts, const std::string& Joining)
		{
			std::string Out;
			for (const std::string& Part : Parts)
			{
				Out += (Out.empty() ? "" : Joining) + Part;
			}
			return "(" + Out + ")";
		}

		// Whether a field has one of these values, or none of them: choices, or the numbers of records.
		std::string AmongText(const std::string& Field, bool bNone, const FDocument& Values)
		{
			if (!Values.is_array() || Values.empty() || Values.size() > MostValues)
			{
				RefuseChange();
			}
			std::vector<std::string> Each;
			for (const FDocument& Value : Values)
			{
				const bool bRecord = Value.is_number_integer() && Value > 0;
				if ((!Value.is_string() && !bRecord) || Value.is_string() != Values.front().is_string())
				{
					RefuseChange();
				}
				Each.push_back("(" + Field + (bNone ? " != " : " == ") + ValueText(Value) + ")");
			}
			return Together(Each, bNone ? "and" : "or");
		}

		// One rule, [field, how, value], as an expression in brackets.
		std::string RuleText(const FDocument& Rule)
		{
			if (!Rule.is_array() || Rule.size() != 3 || !Rule[1].is_string())
			{
				RefuseChange();
			}
			const std::string Field = FieldIn(Rule[0]);
			const std::string How = Rule[1].get<std::string>();
			const FDocument& Value = Rule[2];
			if (How == "in" || How == "not in")
			{
				return AmongText(Field, How == "not in", Value);
			}
			if (Value.is_boolean())
			{
				if (How != "=" && (How != "!=" || Value.get<bool>()))
				{
					RefuseChange();
				}
				return (How == "=") == Value.get<bool>() ? "(" + Field + ")" : "(not " + Field + ")";
			}
			if (!IsAmong(Comparisons, How))
			{
				RefuseChange();
			}
			return "(" + Field + " " + (How == "=" ? "==" : How) + " " + ValueText(Value) + ")";
		}

		// Yes or no, `Otherwise` where nothing is said.
		bool IsSaid(const FDocument& Change, const char* Key, bool bOtherwise)
		{
			const FDocument* const Said = MemberOf(Change, Key);
			if ((Said != nullptr) && !Said->is_boolean())
			{
				RefuseChange();
			}
			return (Said != nullptr) ? Said->get<bool>() : bOtherwise;
		}

		// All rules of a change as one expression. What is shown only then is hidden else.
		std::string RulesText(const FDocument& Change)
		{
			const FDocument None = FDocument::array();
			const FDocument& Rules = ListOf(Change, "rules", None);
			if (Rules.empty() || Rules.size() > MostRules)
			{
				RefuseChange();
			}
			std::vector<std::string> Each;
			for (const FDocument& Rule : Rules)
			{
				Each.push_back(RuleText(Rule));
			}
			return std::string(TextOf(Change, "attribute") == "invisible" ? "not" : "") + Together(Each, IsSaid(Change, "any", false) ? "or" : "and");
		}

		// The colours of a bar as its view holds them: {'done': 'success'}.
		std::string TonesText(const FDocument& Change)
		{
			const FDocument* const Said = MemberOf(Change, "tones");
			if ((Said == nullptr) || !Said->is_object() || Said->size() > MostValues)
			{
				RefuseChange();
			}
			std::string Out;
			for (const auto& Tone : Said->items())
			{
				const std::string& Key = Tone.key();
				if (!Tone.value().is_string() || !IsAmong(Tones, Tone.value().get_ref<const std::string&>()) || Key.empty() || !IsOneLine(Key, LongestValue) || Key.find_first_of("'\"\\") != std::string::npos)
				{
					RefuseChange();
				}
				Out += std::string(Out.empty() ? "" : ", ") + "'" + Key + "': '" + Tone.value().get<std::string>() + "'";
			}
			return "{" + Out + "}";
		}

		// ---- asking whether the records have that ----

		// Whether a text is a day or a moment as the engine writes it: a client compares them as texts.
		template <typename ValueType>
		bool IsWritten(const FDocument& Value)
		{
			ValueType Read;
			// untested (without "ValueType::Parse(Value.get_ref<const std::string&>(), Read)"): what cannot be read leaves the first day there is, which is not what the text says
			return Value.is_string() && ValueType::Parse(Value.get_ref<const std::string&>(), Read) && Read.ToString() == Value.get_ref<const std::string&>();
		}

		// Whether a field of this type can be asked that. `Rule`: one that RuleText took.
		bool CanBeAsked(uint32_t Type, const FDocument& Rule)
		{
			const auto& How = Rule[1].get_ref<const std::string&>();
			const FDocument& Value = Rule[2];
			const bool bAmong = Value.is_array();
			const bool bFilled = Value.is_boolean() && !Value.get<bool>(); // whether anything is in it
			switch (Type)
			{
				case ST_F_BOOL:
					return Value.is_boolean() && How == "=";
				case ST_F_INT:
				case ST_F_FLOAT:
				case ST_F_MONETARY:
					return Value.is_number();
				case ST_F_CHAR:
					return bFilled || (Value.is_string() && (How == "=" || How == "!="));
				case ST_F_SELECTION:
					return bFilled || (bAmong && Value.front().is_string());
				case ST_F_MANY2ONE:
					return bFilled || (bAmong && Value.front().is_number());
				case ST_F_DATE:
					return bFilled || IsWritten<FDateValue>(Value);
				case ST_F_DATETIME:
					return bFilled || IsWritten<FDatetimeValue>(Value);
				case ST_F_TEXT:
				case ST_F_ONE2MANY:
				case ST_F_MANY2MANY:
					return bFilled;
				default:
					return false; // files, formatted text, JSON and a record of any kind
			}
		}

		// Whether a field leads to files or pictures, which nobody knows by a name.
		bool LeadsToFiles(const FRecordset& Records, const st_field_slot& Slot, const std::string& Field)
		{
			return (Slot.type == ST_F_MANY2ONE || Slot.type == ST_F_MANY2MANY) && Records.Related(Field).Model() == "ir.attachment";
		}

		void RequireRules(const FRecordset& Records, const FDocument& Rules)
		{
			for (const FDocument& Rule : Rules)
			{
				const std::string Field = Rule[0].get<std::string>();
				const st_field_slot* const Slot = SlotOf(Records, Field);
				if ((Slot == nullptr) || (Slot->flags & ST_FF_SECRET) != 0 || !CanBeAsked(Slot->type, Rule) || LeadsToFiles(Records, *Slot, Field))
				{
					throw FError(FLocText::Format(LOCTEXT("ScreenRule", "Nothing on this screen can depend on '{0}' in that way."), Field));
				}
			}
		}

		// The database counts and adds up what a bar shows, so both are kept in it. `Bar`: a change that shows one.
		void RequireBar(const FRecordset& Records, const FDocument& Bar)
		{
			const auto Require = [&](const std::string& Field, auto Fits)
			{
				const st_field_slot* const Slot = SlotOf(Records, Field);
				if ((Slot == nullptr) || (Slot->flags & ST_FF_STORED) == 0 || !Fits(Slot->type))
				{
					throw FError(FLocText::Format(LOCTEXT("BarField", "'{0}' cannot be shown in a bar over the columns: that takes a choice, and a number to add up."), Field));
				}
			};
			Require(TextOf(Bar, "field"), [](uint32_t Type) noexcept
			{ return Type == ST_F_SELECTION; });
			if (const std::string Sum = TextOf(Bar, "sum"); !Sum.empty())
			{
				Require(Sum, [](uint32_t Type) noexcept
				{ return Type == ST_F_INT || Type == ST_F_FLOAT || Type == ST_F_MONETARY; });
			}
		}

		// Rows that are dragged are given their numbers by the database, so it has to keep a whole one.
		void RequireOrder(const FRecordset& Records)
		{
			const st_field_slot* const Slot = SlotOf(Records, OrderField);
			if ((Slot == nullptr) || (Slot->flags & ST_FF_STORED) == 0 || Slot->type != ST_F_INT)
			{
				throw FError(LOCTEXT("NoOrder", "These records have no order of their own."));
			}
		}

		// Whether a change adds the second row of steps a form can have, under those in the bar at its top.
		bool AddsSteps(const FDocument& Change)
		{
			return TextOf(Change, "do") == "add" && TextOf(PlaceOf(Change, "new"), "name") == "studio_steps";
		}
	} // namespace

	bool IsGrip(const FDocument& Change)
	{
		return TextOf(Change, "do") == "set" && TextOf(Change, "attribute") == "widget" && TextOf(Change, "value") == "handle";
	}

	std::string WhenOf(const FDocument& Change)
	{
		RequireOnly(Change, {"do", "what", "attribute", "rules", "any", "beside"});
		const FDocument What = PlaceOf(Change, "what");
		const std::string Tag = TextOf(What, "tag"), Attribute = TextOf(Change, "attribute");
		if (!IsAmong(Sometimes, Attribute) || (Attribute == "invisible" ? !IsAmong(Hideable, Tag) : Tag != "field"))
		{
			RefuseChange();
		}
		const std::string Text = RulesText(Change);
		if (!IsSaid(Change, "beside", true))
		{
			return SettingOf(What, Attribute, Text);
		}
		// Either is enough: the app's, or this.
		return Opening(What, "attributes") + "><attribute name=\"" + Attribute + "\" add=\"" + Escaped(Text) + "\" separator=\" or \"/></xpath>";
	}

	std::string BarOf(const FDocument& Change)
	{
		const FDocument What = PlaceOf(Change, "what");
		RequireOnly(What, {"tag", "nth"});
		if (TextOf(What, "tag") != "kanban" || NumberOf(What, "nth", 1) != 1 || MemberOf(Change, "field") == nullptr)
		{
			RefuseChange();
		}
		if (TextOf(Change, "field").empty())
		{
			RequireOnly(Change, {"do", "what", "field"});
			return R"(<xpath expr="(//kanban)[1]/progressbar" position="replace"/>)";
		}
		RequireOnly(Change, {"do", "what", "field", "tones", "sum"});
		const FDocument* const Sum = MemberOf(Change, "sum");
		const std::string Added = (Sum == nullptr) ? "" : " sum_field=\"" + FieldIn(*Sum) + "\"";
		// Before all that is in the board: a client draws the first bar it finds.
		return "<xpath expr=\"(//kanban)[1]/*[1]\" position=\"before\"><progressbar field=\"" + FieldIn(*MemberOf(Change, "field")) + "\" colors=\"" + Escaped(TonesText(Change)) + "\"" + Added + "/></xpath>";
	}

	FRecordset RecordsAt(const FRecordset& Records, const FDocument& Place)
	{
		const std::string Lines = TextOf(Place, "lines");
		if (Lines.empty())
		{
			return Records;
		}
		const st_field_slot* const Slot = SlotOf(Records, Lines);
		if ((Slot == nullptr) || (Slot->type != ST_F_ONE2MANY && Slot->type != ST_F_MANY2MANY))
		{
			throw FError(FLocText::Format(LOCTEXT("NoLines", "'{0}' has no lines."), Lines));
		}
		return Records.Related(Lines);
	}

	void RequireScreenRules(const FRecordset& Records, const FDocument& Changes)
	{
		size_t Bars = 0, Steps = 0;
		for (const FDocument& Change : Changes)
		{
			if (IsGrip(Change))
			{
				RequireOrder(RecordsAt(Records, PlaceOf(Change, "what")));
			}
			if (AddsSteps(Change) && ++Steps > 1)
			{
				RefuseChange();
			}
			const std::string Doing = TextOf(Change, "do");
			if (Doing == "when")
			{
				const FDocument None = FDocument::array();
				RequireRules(RecordsAt(Records, PlaceOf(Change, "what")), ListOf(Change, "rules", None));
			}
			if (Doing == "bar" && ++Bars > 1)
			{
				RefuseChange();
			}
			if (Doing == "bar" && !TextOf(Change, "field").empty())
			{
				RequireBar(Records, Change);
			}
		}
	}
} // namespace Studio

#undef LOCTEXT_NAMESPACE
