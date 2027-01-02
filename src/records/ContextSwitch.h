// What a change of the context does to the values an environment remembers. A field worked out from a context value, such as a
// product's quantity in the company at work, has one value for each of them: those of before are put aside while another one
// is in force, and are there again after it. What is changed meanwhile puts both out of date (FCache::ForgetCell).
#pragma once

#include "Strata/Abi.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace Strata::Core
{

	struct FCache;
	struct FEnv;

	class FContextSwitches
	{
	public:
		// Asked before values are put in force: what follows needs room for one more.
		void MakeRoom()
		{
			Switches.reserve(Switches.size() + 1);
		}
		// The newest values of the context were just put in force: `CompanyBefore` is the company at work until then, 0 where it
		// is not known. A value that stays the same changes nothing. Throws only when memory runs out; End() is owed then too.
		void Begin(FEnv& Env, st_id CompanyBefore);
		// The newest values were just taken away, those of the Begin() before come back.
		void End(FEnv& Env) noexcept;

	private:
		struct FColumn
		{
			FColumn(FCache& InCache, uint32_t InSlot) noexcept
				: Cache(InCache), Slot(InSlot)
			{
			}
			std::reference_wrapper<FCache> Cache;
			uint32_t Slot;
		};
		struct FSwitch
		{
			std::vector<FColumn> Columns{}; // put aside, in this order
			uint64_t AccessBefore = 0;      // the state of the user's access (FKnownAccess::Epoch), when another company began; 0: none did
			uint64_t AccessSince = 0;
		};
		std::vector<FSwitch> Switches{};
	};

} // namespace Strata::Core
