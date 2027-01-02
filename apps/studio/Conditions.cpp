// Reading the rules of a filter (Conditions.h).
#include "Conditions.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <algorithm>
#include <array>
#include <cstddef>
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
		constexpr std::array<std::string_view, 11> Operators{{"=", "!=", "<", "<=", ">", ">=", "ilike", "not ilike", "=ilike", "in", "not in"}};
		constexpr std::array<std::string_view, 6> PrintOperators{{"=", "!=", "<", "<=", ">", ">="}};
		constexpr size_t MostPrintRules = 5;
		constexpr size_t MostConditions = 200; // in one list, in a whole filter, and values of one condition
		constexpr size_t LongestPath = 200;    // letters of the way to a field through linked records: a dozen long names

		[[noreturn]] void RefuseRules()
		{
			throw FError(LOCTEXT("NoRules", "These rules cannot be read."));
		}

		// A text between quotes, for a view's reader of Python.
		// review: that quotes, backslashes and letters beyond ASCII read back the same after the condition and the view around it
		std::string Quoted(std::string_view Text)
		{
			std::string Out = "'";
			for (const char Letter : Text)
			{
				if (NumberCutTo<unsigned char>(Letter) < 0x20)
				{
					RefuseRules();
				}
				Out += Letter == '\'' || Letter == '\\' ? "\\" : "";
				Out += Letter;
			}
			return Out + "'";
		}

		std::string ValueText(const FDocument& Value)
		{
			if (Value.is_string())
			{
				return Quoted(Value.get<std::string>());
			}
			if (Value.is_boolean())
			{
				return Value.get<bool>() ? "True" : "False";
			}
			if (Value.is_number_integer())
			{
				return Value.dump();
			}
			if (Value.is_number_float())
			{
				// Written without an exponent, which the reader does not know.
				return std::format("{:.6f}", Value.get<double>());
			}
			RefuseRules();
		}

		std::string ListText(const FDocument& Values)
		{
			if (!Values.is_array() || Values.size() > MostConditions)
			{
				RefuseRules();
			}
			std::string Out;
			for (const FDocument& Value : Values)
			{
				Out += (Out.empty() ? "" : ", ") + ValueText(Value);
			}
			return "[" + Out + "]";
		}

		bool LeadsFurther(const std::string& Operator) noexcept
		{
			return Operator == "any" || Operator == "not any";
		}

		// What a field itself is compared with: a list for the operators that end with "in", else one value.
		std::string ComparedText(const std::string& Operator, const FDocument& Value)
		{
			return Operator.ends_with("in") ? ListText(Value) : ValueText(Value);
		}

		// One condition: a field, an operator, a value.
		std::string ConditionText(const FDocument& Condition)
		{
			if (!Condition.is_array() || Condition.size() != 3 || !Condition[0].is_string() || !Condition[1].is_string() || !IsPlainName(Condition[0].get<std::string>()))
			{
				RefuseRules();
			}
			const std::string Operator = Condition[1].get<std::string>();
			if (!LeadsFurther(Operator) && std::ranges::find(Operators, Operator) == Operators.end())
			{
				RefuseRules();
			}
			const std::string Value = LeadsFurther(Operator) ? ConditionsText(Condition[2]) : ComparedText(Operator, Condition[2]);
			return "(" + Quoted(Condition[0].get<std::string>()) + ", " + Quoted(Operator) + ", " + Value + ")";
		}

		// What follows is asked of conditions that ConditionsText took: nothing in them has to be looked at twice.

		// Adds that a field has one of these values, or none of them.
		void AddAmong(FDomain& Out, const std::string& Field, const FDocument& Values, bool bNone)
		{
			if (bNone)
			{
				Out.Operator(ST_NOT);
			}
			if (Values.empty())
			{
				Out.Operator(ST_NOT).Operator(ST_TRUE); // nothing is among none
			}
			for (size_t Index = 1; Index < Values.size(); ++Index)
			{
				Out.Operator(ST_OR);
			}
			for (const FDocument& Value : Values)
			{
				Out.Where(Field, ST_EQ, PlainValue(Value));
			}
		}

		void AddCondition(FDomain& Out, const FDocument& Condition)
		{
			static constexpr std::array<st_op, 9> Compares{{ST_EQ, ST_NE, ST_LT, ST_LE, ST_GT, ST_GE, ST_ILIKE, ST_NOT_ILIKE, ST_EQ_ILIKE}}; // as Operators begins
			const std::string Field = Condition[0].get<std::string>();
			const std::string Operator = Condition[1].get<std::string>();
			if (LeadsFurther(Operator))
			{
				Out.WhereLinkedNamed(Detail::MakePermanentName(Field), Operator == "not any", ConditionsDomain(Condition[2]));
			}
			else if (Operator.ends_with("in"))
			{
				AddAmong(Out, Field, Condition[2], Operator == "not in");
			}
			else
			{
				Out.Where(Field, Compares.at(NumberAs<size_t>(std::ranges::find(Operators, Operator) - Operators.begin())), PlainValue(Condition[2]));
			}
		}

		// Adds the fields of `Conditions` to `Out`, each by the way to it, which begins with `Way`. How long a way is and how
		// many there are is asked before one is written: conditions within conditions repeat the way to all that is in them.
		void GatherFields(const FDocument& Conditions, const std::string& Way, std::vector<std::string>& Out)
		{
			for (const FDocument& One : Conditions)
			{
				if (!One.is_array())
				{
					continue;
				}
				const auto& Field = One[0].get_ref<const std::string&>();
				if (Way.size() + Field.size() > LongestPath || Out.size() == MostConditions)
				{
					RefuseRules();
				}
				Out.push_back(Way + Field);
				GatherFields(One[2], Way + Field + ".", Out); // a value that is no list of conditions has none
			}
		}
	} // namespace

	void RequireHeld(bool bHold)
	{
		if (!bHold)
		{
			throw FError(LOCTEXT("LimitsNotYet", "Limits of links are not possible yet."));
		}
	}

	FValue PlainValue(const FDocument& Value)
	{
		if (const auto* const Text = Value.get_ptr<const std::string*>())
		{
			return FValue(std::string_view(*Text));
		}
		if (IsTooGreat(Value))
		{
			RefuseRules();
		}
		return Value.is_boolean() ? FValue(Value.get<bool>()) : Value.is_number_integer() ? FValue(Value.get<int64_t>())
		                                                                                  : FValue(Value.get<double>());
	}

	FDomain ConditionsDomain(const FDocument& Conditions)
	{
		ConditionsText(Conditions); // refuses all that is not whole and plain
		FDomain Out;
		for (const FDocument& One : Conditions)
		{
			if (One.is_string())
			{
				Out.Operator(One == "|" ? ST_OR : One == "&" ? ST_AND
				                                             : ST_NOT);
			}
			else
			{
				AddCondition(Out, One);
			}
		}
		return Out;
	}

	std::string ConditionsText(const FDocument& Conditions)
	{
		if (!Conditions.is_array() || Conditions.empty() || Conditions.size() > MostConditions)
		{
			RefuseRules();
		}
		std::string Out;
		size_t Owed = 0; // conditions still to come for the operators read so far
		for (const FDocument& One : Conditions)
		{
			Out += Out.empty() ? "" : ", ";
			if (One.is_string())
			{
				const std::string Joining = One.get<std::string>();
				if (Joining != "&" && Joining != "|" && Joining != "!")
				{
					RefuseRules();
				}
				Owed = std::max<size_t>(Owed, 1) + (Joining == "!" ? 0 : 1);
				Out += Quoted(Joining);
				continue;
			}
			Out += ConditionText(One);
			Owed -= (Owed != 0U) ? 1 : 0;
		}
		if (Owed != 0U)
		{
			RefuseRules();
		}
		return "[" + Out + "]";
	}

	std::string PrintRulesText(const FDocument& Rules)
	{
		if (!Rules.is_array() || Rules.size() > MostPrintRules)
		{
			RefuseRules();
		}
		std::string Out;
		for (const FDocument& Rule : Rules)
		{
			Out += Out.empty() ? "" : ", ";
			Out += ConditionText(Rule);
			if (std::ranges::find(PrintOperators, Rule[1].get<std::string>()) == PrintOperators.end() || IsTooGreat(Rule[2]))
			{
				RefuseRules();
			}
		}
		return Out.empty() ? Out : "[" + Out + "]";
	}

	std::vector<std::string> FieldsIn(const FDocument& Conditions)
	{
		std::vector<std::string> Out;
		GatherFields(Conditions, "", Out);
		return Out;
	}
} // namespace Studio

#undef LOCTEXT_NAMESPACE
