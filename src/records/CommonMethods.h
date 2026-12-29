// What every model can do that is written with the same tools apps use: the methods of the abstract model "base"
// (CommonMethods.cpp) and the answer to a form that is being filled in (FormAnswer.cpp).
#pragma once

#include "records/Environment.h"

#include <string_view>

namespace Strata::Core
{
	// What every model can do that is written with the same tools apps use: copy, default_get, name_search, onchange.
	void DefineCommonMethods(FAppDef& App);
	// The search the framework's own name_search makes: records whose name holds `Name` and that meet `Conditions`, `Limit` at the
	// most (0: all). `Name` is held as long as the search.
	FDomain SearchOfName(const FModelClass* Model, std::string_view Name, const FDomain& Conditions, int64_t Limit);
	// The answer to a form that is being filled in: what is different, now that `Changed` is (nothing: it was opened), from the values it sent.
	FVals FormChanged(TCall<FVals(FVals, std::string_view)>& Self, FVals Values, std::string_view Changed);
} // namespace Strata::Core
