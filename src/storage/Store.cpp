// What every store has of its own class and its refusal (Store.h).
#include "storage/Store.h"
#include "Strata/Sdk.h"
#include "basics/Crypto.h"

#include <cstdint>

namespace Strata::Core
{

	int64_t AnyClassesNumber()
	{
		uint64_t Out = 0;
		for (const char Byte : Crypto::RandomBytes(sizeof(Out)))
		{
			Out = (Out << 8U) | NumberCutTo<uint8_t>(Byte);
		}
		return NumberAs<int64_t>((Out >> 1U) | 1U); // never 0, which is none
	}

	const char* FStoreRefusal::what() const noexcept
	{
		return FError::what();
	}

	IStore::~IStore() = default;
} // namespace Strata::Core
