// Search conditions as a data file writes them, in Python: search="[('name', '=', 'X'), '|', ('kind', 'in', ['a', 'b']), ...]".
// They are read, never run: each value goes to the search as a value.
#pragma once

#include "basics/Values.h"

#include <Strata/Base.h>

#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	struct FPythonValue;

	class FWrittenConditions
	{
	public:
		// Reads a list of conditions; an FError says what is no condition. Whether the model has the fields, and what may be
		// asked of them, is for the search to say. `Written` must outlive it.
		explicit FWrittenConditions(const FPythonValue& Written);
		FWrittenConditions(const FWrittenConditions&) = delete;
		FWrittenConditions& operator=(const FWrittenConditions&) = delete;
		FWrittenConditions(FWrittenConditions&&) = delete;
		FWrittenConditions& operator=(FWrittenConditions&&) = delete;
		~FWrittenConditions() = default;

		// The conditions, to search with while this object is there: their names and lists are its own.
		[[nodiscard]] const FDomain& Domain() const noexcept
		{
			return Conditions;
		}

	private:
		[[nodiscard]] FDomain ReadList(const FPythonValue& Written);
		void ReadCondition(FDomain& Into, const FPythonValue& Written);
		void ReadOneOf(FDomain& Into, std::string_view Path, bool bNone, const std::vector<FPythonValue>& Values);

		const FRequestNamesScope LentNames{}; // a name no model has is not kept for good
		std::deque<std::vector<st_value>> Lists{};
		FDomain Conditions{};
	};

} // namespace Strata::Core
