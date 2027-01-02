// Which transaction of a thread has the classes alone, and the refusal of every other (ClassesAlone.h).
#include "records/ClassesAlone.h"
#include "Strata/Sdk.h"

#include <atomic>
#include <memory>
#include <utility>

namespace Strata::Core
{
	constinit std::atomic<int> GClassesAlonePatienceMs{5000};

	namespace
	{
		constinit thread_local const FClassesAlone* OfThisThread = nullptr;
	} // namespace

	FClassesAlone::FClassesAlone()
		: Stage(std::make_shared<EStage>(EStage::Waits))
	{
		if (OfThisThread != nullptr)
		{
			throw FFault("this thread changes the classes already");
		}
		OfThisThread = this;
	}

	FClassesAlone::~FClassesAlone()
	{
		OfThisThread = nullptr;
	}

	FClassesAlone::FHold FClassesAlone::Take()
	{
		FHold Mine;
		if (OfThisThread != nullptr)
		{
			RefuseAnother(true);
			if (*OfThisThread->Stage == EStage::Over)
			{
				throw FError(ClassesHeldHere);
			}
			*OfThisThread->Stage = EStage::Held;
			Mine.Stage = OfThisThread->Stage;
		}
		return Mine;
	}

	void FClassesAlone::RefuseAnother(bool bBeside)
	{
		if (OfThisThread != nullptr && (!bBeside || *OfThisThread->Stage == EStage::Held))
		{
			throw FError(ClassesHeldHere);
		}
	}

	FClassesAlone::FHold::FHold(FHold&& Other) noexcept
		: Stage(std::move(Other.Stage)), bBegan(Other.bBegan)
	{
	}

	FClassesAlone::FHold& FClassesAlone::FHold::operator=(FHold&& Other) noexcept
	{
		if (this != &Other)
		{
			LetGo();
			Stage = std::move(Other.Stage);
			bBegan = Other.bBegan;
		}
		return *this;
	}

	FClassesAlone::FHold::~FHold()
	{
		LetGo();
	}

	void FClassesAlone::FHold::LetGo() noexcept
	{
		if (Stage)
		{
			*Stage = bBegan ? EStage::Over : EStage::Waits;
			Stage.reset();
		}
	}

} // namespace Strata::Core
