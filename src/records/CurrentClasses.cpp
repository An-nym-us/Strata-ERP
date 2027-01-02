// Doing work once more with the classes the database is worked with now (CurrentClasses.h).
#include "records/CurrentClasses.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "basics/KeptToTheEnd.h"
#include "records/SavedWork.h"
#include "storage/Store.h"

#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <string>
#include <utility>

namespace Strata::Core
{
	namespace
	{
		enum class EWent : uint8_t
		{
			Well,
			OtherClasses, // and nothing of it is left
		};

		// Does the work once. Whatever it made of the words on its way, an answer of its own too, they are what counts.
		EWent DoOnce(const std::function<void()>& Work)
		{
			const FWholeWork Whole;
			try
			{
				Work();
				if (!Whole.HasOtherClasses())
				{
					return EWent::Well;
				}
			}
			catch (const std::exception& Problem)
			{
				if (!Whole.HasOtherClasses() && !IsOtherClasses(Problem.what()))
				{
					throw;
				}
			}
			if (Whole.HasSaved())
			{
				throw FError(SavedInPart);
			}
			return EWent::OtherClasses;
		}

	} // namespace

	// SetClassesFollower's, with what guards it. Not in the unnamed namespace: it is never ended, and clang 21 refuses an end there
	// that nobody uses.
	struct FGivenFollower
	{
		FGivenFollower() = default;
		FGivenFollower(const FGivenFollower&) = delete;
		FGivenFollower& operator=(const FGivenFollower&) = delete;
		FGivenFollower(FGivenFollower&&) = delete;
		FGivenFollower& operator=(FGivenFollower&&) = delete;
		~FGivenFollower() = default;

		std::mutex Mutex{};
		FClassesFollower Follow{};
	};

	namespace
	{
		FGivenFollower& GivenFollower()
		{
			static TKeptToTheEnd<FGivenFollower> const One;
			return *One; // what the server of this program gave, and takes back
		}

		void FollowForProgram()
		{
			FClassesFollower Follow;
			{
				FGivenFollower& Given = GivenFollower();
				const std::scoped_lock<std::mutex> Lock(Given.Mutex);
				Follow = Given.Follow;
			}
			if (Follow)
			{
				Follow();
				return;
			}
			if (std::string Why; !Host::FollowStoredApps(Why))
			{
				throw FError(Why);
			}
		}
	} // namespace

	void DoWithCurrentClasses(const std::function<void()>& Work, const FClassesFollower& Follow, int Tries)
	{
		if (FWholeWork::IsUnderWay())
		{
			Work();
			return;
		}
		for (int Left = Tries; DoOnce(Work) == EWent::OtherClasses;)
		{
			--Left;
			if (Left <= 0)
			{
				throw FError(std::string(OtherClassesWords()));
			}
			Follow();
		}
	}

	void AskWithCurrentClasses(const std::function<void()>& Work)
	{
		DoWithCurrentClasses(Work, FollowForProgram, 2);
	}

	void SetClassesFollower(FClassesFollower Follower)
	{
		FGivenFollower& Given = GivenFollower();
		const std::scoped_lock<std::mutex> Lock(Given.Mutex);
		Given.Follow = std::move(Follower);
	}

} // namespace Strata::Core
