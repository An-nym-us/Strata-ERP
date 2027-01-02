// Whoever waits for what this thread works out (Asker.h).
#include "basics/Asker.h"

#include <functional>
#include <utility>

namespace Strata::Core
{

	namespace
	{
		thread_local const FAskedFor* GAskedFor = nullptr;
	} // namespace

	FAskedFor::FAskedFor(std::function<bool()> InHasLeft) noexcept
		: Left(std::move(InHasLeft)), Before(GAskedFor)
	{
		GAskedFor = this;
	}

	FAskedFor::~FAskedFor()
	{
		GAskedFor = Before;
	}

	bool FAskedFor::IsWatched() noexcept
	{
		return (GAskedFor != nullptr) && GAskedFor->Left;
	}

	bool FAskedFor::HasLeft()
	{
		return IsWatched() && GAskedFor->Left();
	}

} // namespace Strata::Core
