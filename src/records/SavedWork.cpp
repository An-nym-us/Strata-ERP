// The whole pieces of work under way on each thread, the innermost first, and what each has come to (SavedWork.h).
#include "records/SavedWork.h"

namespace Strata::Core
{
	constinit thread_local FWholeWork* FWholeWork::Here = nullptr;
	constinit thread_local bool FWholeWork::bBeside = false;

	void FWholeWork::NoteSaved() noexcept
	{
		for (FWholeWork* One = bBeside ? nullptr : Here; One != nullptr; One = One->Around)
		{
			One->bSaved = true;
		}
	}

	void FWholeWork::NoteOtherClasses() noexcept
	{
		if (Here != nullptr && !bBeside)
		{
			Here->bOtherClasses = true;
		}
	}
} // namespace Strata::Core
