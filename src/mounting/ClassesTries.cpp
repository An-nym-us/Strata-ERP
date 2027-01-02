// Counting how often the classes were tried to be changed (ClassesTries.h).
#include "mounting/ClassesTries.h"
#include "Strata/Host.h"
#include "basics/WithoutThrowing.h"
#include "basics/WorkMeasure.h"
#include "records/Environment.h"
#include "records/SavedWork.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		constexpr int64_t Second = 1000000; // in the unit of the database's clock
		constexpr int64_t Hour = 3600 * Second;
	} // namespace

	FClassesTryLimits& ClassesTryLimits() noexcept
	{
		static constinit FClassesTryLimits Limits;
		return Limits;
	}

	// review: a clock of the database that was set back leaves tries of a time to come: they count as of now, and none for longer than an hour
	int64_t SecondsToNextTry(IStore& Store)
	{
		const int64_t Now = Store.ClockMicros();
		const std::vector<int64_t> Tries = Store.ClassesTries(Now - Hour); // access: none, moments alone, which no model reaches
		int64_t Wait = 0;
		if (!Tries.empty())
		{
			Wait = std::min(Tries.front(), Now) + (int64_t{ClassesTryLimits().Pause} * 1000) - Now;
		}
		const auto Most = NumberAs<size_t>(ClassesTryLimits().MostInHour.load());
		if (Most > 0 && Tries.size() >= Most)
		{
			Wait = std::max(Wait, std::min(Tries.at(Most - 1), Now) + Hour - Now);
		}
		return Wait <= 0 ? 0 : (Wait + Second - 1) / Second;
	}

	FClassesTry::~FClassesTry()
	{
		Note();
	}

	void FClassesTry::Note() noexcept
	{
		if (std::exchange(bNoted, true))
		{
			return;
		}
		WithoutThrowing("noting that the models were tried to be changed", []
		{
			const FWorkMeasure Own;   // the time of the try itself may be over
			const FBesideWork Beside; // it stays whatever becomes of the work
			const Host::FEnvPtr Handle = Host::NewEnv();
			FEnv& System = RequirePointed(Owner(Handle.get()));
			System.Transaction.GoOnWithAnyClasses();
			const int64_t Now = System.Store().ClockMicros();
			System.Store().NoteClassesTry(Now, Now - Hour);
			System.Commit();
		});
	}
} // namespace Strata::Core
