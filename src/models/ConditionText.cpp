// A rule an app gives a model as code, written as the Python condition that says the same.
#include "models/Definitions.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// A text as Python writes it, in quotes.
		std::string Quoted(const std::string& Text)
		{
			std::string Out = "'";
			for (const char Character : Text)
			{
				if (Character == '\n')
				{
					Out += "\\n";
					continue;
				}
				if (Character == '\\' || Character == '\'')
				{
					Out += '\\';
				}
				Out += Character;
			}
			return Out + "'";
		}

		// What a condition compares with, as Python writes it.
		std::string ComparedWith(const FConstraintDef::FCondition& Condition)
		{
			const FVal& Given = Condition.Value;
			switch (Given.Type)
			{
				case ST_NULL:
				case ST_IDS:
				{
					if (Given.Type == ST_NULL && Condition.Ids.empty() && Condition.OperatorCode != ST_IN && Condition.OperatorCode != ST_NOT_IN)
					{
						return "False";
					}
					std::string List = "[";
					for (const st_id Id : Condition.Ids)
					{
						List += (List.size() > 1 ? ", " : "") + std::to_string(Id);
					}
					return List + "]";
				}
				case ST_BOOL:
					return (Given.IntValue != 0) ? "True" : "False";
				case ST_ENVREF:
				{
					static constexpr std::array<const char*, 4> Names{{"user.id", "user.partner_id.id", "company_id", "company_ids"}};
					return Given.IntValue >= ST_ENVREF_USER && Given.IntValue <= ST_ENVREF_COMPANIES ? Names.at(NumberAs<size_t>(Given.IntValue) - 1) : "None";
				}
				case ST_STR:
				case ST_DATE:
				case ST_DATETIME:
					return Quoted(Given.Text());
				default:
					return Given.Text();
			}
		}

	} // namespace

	std::optional<st_op> OperatorNamed(std::string_view Text) noexcept
	{
		for (const auto& [Name, Known] : OpNames)
		{
			if (Text == Name)
			{
				return Known;
			}
		}
		return std::nullopt;
	}

	// A rule's conditions, written as Odoo's domain_force text. The conditions after an "any" are its list.
	std::string DomainText(const std::vector<FConstraintDef::FCondition>& Conditions)
	{
		const auto Count = NumberAs<uint32_t>(Conditions.size());
		const std::vector<uint32_t> Ends = ConditionEnds(Count, [&Conditions](uint32_t Index)
		{ return Conditions.at(Index).OperatorCode; });
		std::vector<uint32_t> Closing; // where the lists of the "any" written so far end
		std::string Out = "[";
		for (uint32_t Index = 0; Index < Count; ++Index)
		{
			for (; !Closing.empty() && Closing.back() == Index; Closing.pop_back())
			{
				Out += "])";
			}
			const FConstraintDef::FCondition& Condition = Conditions.at(Index);
			Out += Out.back() == '[' ? "" : ", ";
			if (Condition.OperatorCode == ST_ANY || Condition.OperatorCode == ST_NOT_ANY)
			{
				Out += "(" + Quoted(NameToText(Condition.Field)) + (Condition.OperatorCode == ST_ANY ? ", 'any', [" : ", 'not any', [");
				Closing.push_back(std::min(Ends.at(Index + size_t{1}), Count));
				continue;
			}
			switch (Condition.OperatorCode)
			{
				case ST_AND:
					Out += "'&'";
					continue;
				case ST_OR:
					Out += "'|'";
					continue;
				case ST_NOT:
					Out += "'!'";
					continue;
				case ST_TRUE:
				case ST_WITH_ARCHIVED:
					Out += "(1, '=', 1)";
					continue;
				default:
					break;
			}
			const char* OperatorCode = "?";
			for (const auto& [Name, Known] : OpNames)
			{
				if (static_cast<uint32_t>(Known) == Condition.OperatorCode)
				{
					OperatorCode = Name;
					break;
				}
			}
			Out += "(" + Quoted(NameToText(Condition.Field)) + ", '" + OperatorCode + "', " + ComparedWith(Condition) + ")";
		}
		for (; !Closing.empty(); Closing.pop_back())
		{
			Out += "])";
		}
		return Out + "]";
	}

} // namespace Strata::Core
