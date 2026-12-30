// Which records a change is felt by (ReachedRecords.cpp).
#pragma once

#include "Strata/Abi.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Strata::Core
{

	struct FEnv;
	struct FModelClass;

	// Whether anybody would notice that this field of some records of the model is out of date: it is stored, or a value of it is in
	// memory, or that is so of a field worked out from it. A value that is worked out when it is read, and was not read, is not
	// out of date for anyone, and whose it would be need not be looked for.
	bool IsFelt(const FEnv& Env, const FModelClass* Model, uint32_t Slot);

	// The records of `From` that lead to one of `Ids` along `Path`, a path of links ("move_ids.move_line_ids"), in the order of
	// their ids. `bFromMemory`: links back that this transaction has read of records it keeps are taken from there; not for
	// records about to be deleted, nor in a form being filled in.
	std::vector<st_id> RecordsReaching(FEnv* InEnv, FModelClass* From, const std::string& Path, const std::vector<st_id>& Ids, bool bFromMemory);

} // namespace Strata::Core
