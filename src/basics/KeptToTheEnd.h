// What the whole program has one of, for as long as it runs.
#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

namespace Strata::Core
{

	// Made where it is first asked for (a static of a function) and never taken down, so that a thread that is still at work
	// when the program ends never meets one that is gone. Only for what is memory and nothing else: a thread, a file, a
	// connection or a secret has an owner that ends it (FProgramRun). Each use says why it may stay. It lies in the program's own data,
	// so that nothing is asked for memory but what is kept itself: a destructor may be the first to ask for it.
	template <class T>
	class TKeptToTheEnd
	{
	public:
		template <class... ArgumentTypes>
		explicit TKeptToTheEnd(ArgumentTypes&&... Arguments) noexcept(noexcept(std::construct_at(std::declval<T*>(), std::declval<ArgumentTypes>()...)))
			: Held(std::construct_at(PlaceIn(&Room), std::forward<ArgumentTypes>(Arguments)...))
		{
			if constexpr (std::is_destructible_v<T>) // a class made only to be kept may say that it has no end
			{
				static_assert(noexcept(std::declval<T&>().~T()), "what is kept could be taken down as anything else"); // and clang takes its destructor for one that is used
			}
		}
		TKeptToTheEnd(const TKeptToTheEnd&) = delete;
		TKeptToTheEnd& operator=(const TKeptToTheEnd&) = delete;
		TKeptToTheEnd(TKeptToTheEnd&&) = delete;
		TKeptToTheEnd& operator=(TKeptToTheEnd&&) = delete;
		~TKeptToTheEnd() = default;
		T& operator*() const noexcept
		{
			return *Held;
		}

	private:
		static T* PlaceIn(void* InRoom) noexcept
		{
			return static_cast<T*>(InRoom);
		}

		alignas(T) mutable std::array<std::byte, sizeof(T)> Room{}; // mutable: what lies in it changes, in one that is const too
		T* const Held;
	};

} // namespace Strata::Core
