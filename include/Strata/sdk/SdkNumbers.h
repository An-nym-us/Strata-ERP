// Strata/SdkNumbers.h
//
// A number as another kind where losing some of it is meant (part of Strata/Sdk.h). It stands apart from SdkChecks.h, where a number
// has to fit, because it needs the standard library alone: letters (SdkLetters.h) and the numbers of a key (SdkText.h) are made with it.
//
//   NumberCutTo<uint8_t>(Big)       the lowest byte of a whole number
//   ReadNumber(Text, Number)        the number a text begins with
//   HasFlag(Flags, ST_FF_STORED)    whether a flag of the interface is among those set
#pragma once

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace Strata
{

	namespace Detail
	{
		// What the functions below take: yes and no are no numbers, and are written `bValue ? 1 : 0`.
		template <class NumberType>
		inline constexpr bool IsNumber = std::is_arithmetic_v<NumberType> && !std::is_same_v<NumberType, bool>;
	} // namespace Detail

	// A number as another kind where losing some of it is meant: a whole number keeps its lowest bits (a hash, a byte of a text), a
	// fraction made whole is cut towards zero. Past what the kind holds it is the nearest it holds, and not a number is 0.
	// review: both ends of every pair of kinds, a fraction of four bytes among them
	template <class ToType, class FromType>
	constexpr ToType NumberCutTo(FromType Value) noexcept // since 18
	{
		static_assert(Detail::IsNumber<ToType> && Detail::IsNumber<FromType>, "NumberCutTo is given a number, and gives one");
		if constexpr (std::is_floating_point_v<FromType> && std::is_integral_v<ToType>)
		{
			using FLimits = std::numeric_limits<ToType>;
			constexpr FromType Past = NumberCutTo<FromType>(((FLimits::max)() / 2) + 1) * 2; // a power of two, so held exactly
			if (std::isnan(Value))
			{
				return 0;
			}
			if (Value >= Past)
			{
				return (FLimits::max)(); // in brackets: windows.h may have made max a macro
			}
			if (Value < NumberCutTo<FromType>((FLimits::min)()))
			{
				return (FLimits::min)();
			}
		}
		// The library's own conversion between two kinds of number, as it makes seconds of another kind: one number, nothing worked out.
		return std::chrono::duration_cast<std::chrono::duration<ToType>>(std::chrono::duration<FromType>(Value)).count();
	}

	// What reading a number at the beginning of a text came to.
	struct FNumberRead
	{
		std::errc Error{};       // none; what stands there is no number; or it is too big for its kind
		size_t Length = 0;       // how much of the text the number takes, one that is too big as well
		bool bWholeText = false; // it was read, and nothing stands behind it
	};
	// Reads the number a text begins with, as std::from_chars does, whose last arguments may follow (a base, or how a fraction is
	// written). `Number` stays as it is when there is none, or one too big for it.
	template <class NumberType, class... HowType>
	FNumberRead ReadNumber(std::string_view Text, NumberType& Number, HowType... How) noexcept // since 18
	{
		const char* const Begin = std::to_address(Text.begin());
		const auto [Stopped, Error] = std::from_chars(Begin, std::to_address(Text.end()), Number, How...);
		const auto Length = NumberCutTo<size_t>(std::distance(Begin, Stopped));
		return {.Error = Error, .Length = Length, .bWholeText = Error == std::errc() && Length == Text.size()};
	}

	// Whether `Flag` is among the flags set: those of the interface (Abi.h) are whole numbers with one bit each.
	constexpr bool HasFlag(uint32_t Flags, uint32_t Flag) noexcept // since 18
	{
		return (Flags & Flag) != 0;
	}

} // namespace Strata
