// Whoever waits for what this thread works out: a browser that asked for it. Neither the server nor the storage knows the
// other: the server says how to see that nobody waits any more, and a long wait asks now and then, on the same thread.
#pragma once

#include <functional>

namespace Strata::Core
{

	// While this lives, the work of this thread is for one asker alone and changes nothing: it may be broken off once they
	// left. `HasLeft` is empty where that cannot be told, as in tests and jobs.
	class FAskedFor
	{
	public:
		explicit FAskedFor(std::function<bool()> InHasLeft) noexcept;
		~FAskedFor();
		FAskedFor(const FAskedFor&) = delete;
		FAskedFor& operator=(const FAskedFor&) = delete;
		FAskedFor(FAskedFor&&) = delete;
		FAskedFor& operator=(FAskedFor&&) = delete;

		// Whether this thread's work is for an asker who can be seen leaving.
		static bool IsWatched() noexcept;
		// Whether that asker has left; false where there is none.
		static bool HasLeft();

	private:
		std::function<bool()> Left;
		const FAskedFor* Before; // the one this work is a part of
	};

} // namespace Strata::Core
