// A short text that stands in the program itself and needs no memory of its own.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Strata::Core
{

	// Up to `Most` letters or bytes. A thread or the whole program may have one for good: nothing is made when it starts and
	// nothing is left to end.
	template <size_t Most>
	class TFixedLetters
	{
	public:
		constexpr TFixedLetters() = default;
		explicit TFixedLetters(std::string_view Text)
		{
			Set(Text);
		}
		void Set(std::string_view Text)
		{
			if (Text.size() > Most)
			{
				throw std::length_error("a text of " + std::to_string(Text.size()) + " letters where " + std::to_string(Most) + " have room");
			}
			Length = Text.size();
			std::ranges::copy(Text, Letters.begin());
		}
		// Leaves none of the letters behind.
		void Wipe() noexcept
		{
			Letters.fill('\0');
			Length = 0;
		}
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return Length == 0;
		}
		operator std::string_view() const noexcept
		{
			return {Letters.data(), Length};
		}

	private:
		size_t Length = 0;
		std::array<char, Most> Letters{};
	};

} // namespace Strata::Core
