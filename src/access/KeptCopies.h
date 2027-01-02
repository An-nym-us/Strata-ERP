// The access tables and the settings are kept in memory as copies, and the database is the truth: whether a copy made
// earlier, by this environment or another, still holds.
#pragma once

#include "access/AccessPlan.h"
#include "records/Database.h"

#include <memory>

namespace Strata::Core
{

	// The state of those tables as an environment sees it now.
	class FTablesNow
	{
	public:
		explicit FTablesNow(FEnv* InEnv)
			: Env(InEnv), Generation(InEnv->OwningDatabase->Access.Generation()), Noted(InEnv->Transaction.NotedChanges())
		{
		}
		FTablesNow(const FTablesNow&) = delete;
		FTablesNow& operator=(const FTablesNow&) = delete;
		FTablesNow(FTablesNow&&) = delete;
		FTablesNow& operator=(FTablesNow&&) = delete;
		~FTablesNow() = default;
		// Whether there is a copy and it says what the tables say now. While this transaction has changed them itself its own copy holds.
		template <class FCopy>
		[[nodiscard]] bool StillHolds(const FCopy* Copy) const noexcept
		{
			// An environment opened before an install may meet the settings of after it: reading them a second time costs only time.
			// untested (without "Env->Access.IsWritten()"): the plan would be worked out again at every question, to the same end
			return Copy != nullptr && Copy->MadeFrom.Classes == Env->ModelRegistry->SerialNumber() && (Env->Access.IsWritten() || (Copy->MadeFrom.Generation == Generation && Copy->MadeFrom.Noted == Noted));
		}
		// What a copy made now is made from.
		[[nodiscard]] FTablesSeen Seen() const
		{
			return {.Generation = Generation, .Noted = Noted, .Classes = Env->ModelRegistry->SerialNumber()};
		}
		// Whether a copy made now may be given to others. What was changed is asked once more: one read across another's commit is not
		// for those who may read where that commit has not come yet, nor is what this transaction has not saved.
		[[nodiscard]] bool MayBeShared() const
		{
			return !Env->Access.IsWritten() && Env->Transaction.Store().ChangesNotedNow() == Noted;
		}

	private:
		FEnv* Env;
		uint64_t Generation;
		const std::string& Noted;
	};

} // namespace Strata::Core
