// Turns search conditions written in Python (WrittenConditions.h) into those a search takes.
#include "mounting/WrittenConditions.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "basics/PythonText.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "records/Environment.h"

#include <algorithm>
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
		// One value to compare with. A list goes only with the operators that take one.
		FValue ComparedValue(const FPythonValue& Written, std::string_view Path)
		{
			if (Written.Kind == FPythonValue::None)
			{
				return {};
			}
			if (Written.Kind == FPythonValue::Bool)
			{
				return {Written.Number != 0};
			}
			if (Written.Kind == FPythonValue::Int)
			{
				return {Written.Number};
			}
			if (Written.Kind == FPythonValue::Float)
			{
				return {Written.Real};
			}
			if (Written.Kind != FPythonValue::Str)
			{
				throw FError("what '" + std::string(Path) + "' is compared with is no single value; a list goes with in, not in, child_of and parent_of");
			}
			return {std::string_view(Written.Text)};
		}

		// The numbers of a list; none when something else stands in it.
		std::optional<std::vector<st_id>> WholeNumbers(const std::vector<FPythonValue>& Items)
		{
			std::vector<st_id> Numbers;
			Numbers.reserve(Items.size());
			for (const FPythonValue& Item : Items)
			{
				if (Item.Kind != FPythonValue::Int)
				{
					return std::nullopt;
				}
				Numbers.push_back(Item.Number);
			}
			return Numbers;
		}
	} // namespace

	FWrittenConditions::FWrittenConditions(const FPythonValue& Written)
	{
		Conditions = ReadList(Written);
	}

	// '|' and '&' apply to the next two conditions, '!' to the next one; conditions beside one another must all hold.
	FDomain FWrittenConditions::ReadList(const FPythonValue& Written)
	{
		if (Written.Kind != FPythonValue::List)
		{
			throw FError("search conditions are a list, like [('name', '=', 'Ada')]");
		}
		FDomain Out;
		size_t Owed = 0; // conditions still to come for the signs read so far
		for (const FPythonValue& Item : Written.Items)
		{
			Owed = std::max<size_t>(Owed, 1);
			if (Item.Kind != FPythonValue::Str)
			{
				ReadCondition(Out, Item);
				--Owed;
			}
			else if (Item.Text == "!")
			{
				Out.Operator(ST_NOT);
			}
			else if (Item.Text == "|" || Item.Text == "&")
			{
				Out.Operator(Item.Text == "|" ? ST_OR : ST_AND);
				++Owed;
			}
			else
			{
				throw FError("between search conditions only '|' (or), '&' (and) and '!' (not) may stand, each before what it applies to");
			}
		}
		if (Owed != 0)
		{
			throw FError("the search conditions are incomplete: a '|', '&' or '!' has nothing after it to apply to");
		}
		return Out;
	}

	void FWrittenConditions::ReadCondition(FDomain& Into, const FPythonValue& Written)
	{
		const std::vector<FPythonValue>& Parts = Written.Items;
		// untested (without "Written.Kind != FPythonValue::List"): nothing but a list has three parts
		if (Written.Kind != FPythonValue::List || Parts.size() != 3 || Parts.at(0).Kind != FPythonValue::Str || Parts.at(1).Kind != FPythonValue::Str)
		{
			throw FError("a search condition is (field, operator, value), like ('name', '=', 'Ada')");
		}
		const std::string& Path = Parts.at(0).Text;
		const std::optional<st_op> OperatorCode = OperatorNamed(Parts.at(1).Text);
		if (!OperatorCode)
		{
			throw FError("'" + Parts.at(1).Text + "' is not a search operator; " + OperatorsToUse);
		}
		const FPythonValue& Wanted = Parts.at(2);
		if (*OperatorCode == ST_ANY || *OperatorCode == ST_NOT_ANY)
		{
			Into.WhereLinkedNamed(MakeRequestName(Path), *OperatorCode == ST_NOT_ANY, ReadList(Wanted));
			return;
		}
		if (Wanted.Kind == FPythonValue::List && (*OperatorCode == ST_IN || *OperatorCode == ST_NOT_IN))
		{
			ReadOneOf(Into, Path, *OperatorCode == ST_NOT_IN, Wanted.Items);
			return;
		}
		if (Wanted.Kind == FPythonValue::List && (*OperatorCode == ST_CHILD_OF || *OperatorCode == ST_PARENT_OF))
		{
			if (const std::optional<std::vector<st_id>> Numbers = WholeNumbers(Wanted.Items))
			{
				Into.WhereNamed(MakeRequestName(Path), *OperatorCode, FValue::Ids(*Numbers));
				return;
			}
		}
		Into.WhereNamed(MakeRequestName(Path), *OperatorCode, ComparedValue(Wanted, Path));
	}

	// One of these values, or none of them: one condition, however many there are.
	void FWrittenConditions::ReadOneOf(FDomain& Into, std::string_view Path, bool bNone, const std::vector<FPythonValue>& Values)
	{
		std::vector<st_value>& List = Lists.emplace_back();
		List.reserve(Values.size());
		for (const FPythonValue& Value : Values)
		{
			List.push_back(ComparedValue(Value, Path).Raw);
		}
		if (bNone)
		{
			Into.Operator(ST_NOT);
		}
		Into.WhereNamed(MakeRequestName(Path), ST_IN, FValue(Detail::PointerValue<ListOfValues>(List.data(), NumberAs<uint32_t>(List.size()))));
	}

} // namespace Strata::Core
