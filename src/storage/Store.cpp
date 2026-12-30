// What every store has of its own class and its refusal (Store.h).
#include "storage/Store.h"
#include "Strata/Sdk.h"

namespace Strata::Core
{
	const char* FStoreRefusal::what() const noexcept
	{
		return FError::what();
	}

	IStore::~IStore() = default;
} // namespace Strata::Core
