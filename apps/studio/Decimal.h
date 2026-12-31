// Exact decimal numbers, for amounts that have to come out the same on every server: 0.1 and 0.2 make 0.3, and 30 % of 2.35 is
// 0.71 once it is rounded to cents. It names nothing of Studio's: it lies here only until it moves into the SDK, as it stands
// (include/Strata/sdk/SdkDecimal.h, ROADMAP 675).
#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace Strata
{
	// A number of up to 36 digits: 18 before the point and 18 after it. What has no place in it, or no answer (a number divided by
	// nothing), is none, never a wrong number. What lies past the 18th decimal is cut off and not rounded: the rounding that comes
	// at the end then still sees on which side of a half the number was.
	class FDecimal
	{
	public:
		static constexpr int MostDigits = 18; // before the point, and as many after it

		constexpr FDecimal() = default; // 0

		// "12", "-0.30": digits, and between two of them at most one point.
		static constexpr std::optional<FDecimal> FromText(std::string_view Text)
		{
			const bool bBelow = Text.starts_with('-');
			Text.remove_prefix(bBelow ? 1 : 0);
			const size_t Point = Text.find('.');
			const std::string_view Whole = Text.substr(0, Point);
			const std::string_view Decimals = Point == std::string_view::npos ? std::string_view("0") : Text.substr(Point + 1);
			if (!AreDigits(Whole) || !AreDigits(Decimals))
			{
				return std::nullopt;
			}
			FDecimal Out;
			for (size_t At = 0; At < Whole.size(); ++At)
			{
				Out.PutDigit(Places + Whole.size() - 1 - At, Whole[At]);
			}
			for (size_t At = 0; At < Decimals.size(); ++At)
			{
				Out.PutDigit(Places - 1 - At, Decimals[At]);
			}
			return Out.Signed(bBelow);
		}
		// A value as a field gives it, by its first 15 digits: so many a double keeps of any decimal, and what stands behind them
		// is what the double added (0.1 + 0.2 is 0.30000000000000004 in doubles).
		static std::optional<FDecimal> FromValue(double Value)
		{
			if (!std::isfinite(Value))
			{
				return std::nullopt;
			}
			std::array<char, 32> Room{{}};
			const char* const End = std::to_chars(Room.data(), std::next(Room.data(), std::ssize(Room)), std::fabs(Value), std::chars_format::scientific, 14).ptr;
			const std::string_view Written(Room.data(), static_cast<size_t>(End - Room.data())); // "1.23456789012345e-05"
			const size_t Mark = Written.find('e');
			const int Power = NumberIn<int>(Written.substr(Mark + (Written[Mark + 1] == '+' ? 2 : 1)));
			if (Power >= MostDigits)
			{
				return std::nullopt;
			}
			FDecimal Out;
			size_t Left = Power < -MostDigits ? 0 : static_cast<size_t>(MostDigits + Power) + 1; // places, from that of the first digit down
			for (const char Letter : Written.substr(0, Mark))
			{
				if (Letter != '.' && Left > 0)
				{
					--Left;
					Out.PutDigit(Left, Letter);
				}
			}
			return Out.Signed(Value < 0);
		}
		static constexpr std::optional<FDecimal> FromWhole(int64_t Number)
		{
			constexpr uint64_t TooLarge = static_cast<uint64_t>(Base) * Base; // a one and 18 noughts
			const uint64_t Size = Number < 0 ? 0 - static_cast<uint64_t>(Number) : static_cast<uint64_t>(Number);
			if (Size >= TooLarge)
			{
				return std::nullopt;
			}
			FDecimal Out;
			Out.Groups[2] = static_cast<uint32_t>(Size % Base);
			Out.Groups[3] = static_cast<uint32_t>(Size / Base);
			return Out.Signed(Number < 0);
		}

		constexpr std::optional<FDecimal> Plus(const FDecimal& Other) const
		{
			FDecimal Out;
			if (bNegative != Other.bNegative)
			{
				const bool bThisIsLarger = std::is_gt(Compared(Groups, Other.Groups));
				Out.Groups = bThisIsLarger ? Without(Groups, Other.Groups) : Without(Other.Groups, Groups);
				return Out.Signed(bThisIsLarger ? bNegative : Other.bNegative);
			}
			uint32_t Carried = 0;
			for (size_t Group = 0; Group < Groups.size(); ++Group)
			{
				const uint32_t Sum = Groups[Group] + Other.Groups[Group] + Carried;
				Out.Groups[Group] = Sum % Base;
				Carried = Sum / Base;
			}
			return Carried ? std::nullopt : std::optional(Out.Signed(bNegative));
		}
		constexpr std::optional<FDecimal> Minus(const FDecimal& Other) const
		{
			return Plus(Other.Signed(!Other.bNegative));
		}
		constexpr std::optional<FDecimal> Times(const FDecimal& Other) const
		{
			std::array<uint64_t, 8> Wide{{}};
			for (size_t Mine = 0; Mine < Groups.size(); ++Mine)
			{
				uint64_t Carried = 0;
				for (size_t Theirs = 0; Theirs < Groups.size(); ++Theirs)
				{
					const uint64_t Sum = Wide[Mine + Theirs] + static_cast<uint64_t>(Groups[Mine]) * Other.Groups[Theirs] + Carried;
					Wide[Mine + Theirs] = Sum % Base;
					Carried = Sum / Base;
				}
				Wide[Mine + Groups.size()] = Carried;
			}
			if (Wide[6] || Wide[7])
			{
				return std::nullopt;
			}
			FDecimal Out; // the two lowest groups are decimals 19 to 36
			for (size_t Group = 0; Group < Groups.size(); ++Group)
			{
				Out.Groups[Group] = static_cast<uint32_t>(Wide[Group + 2]);
			}
			return Out.Signed(bNegative != Other.bNegative);
		}
		constexpr std::optional<FDecimal> DividedBy(const FDecimal& Other) const
		{
			if (Other.IsZero())
			{
				return std::nullopt;
			}
			// As on paper, a group of nine digits at a time, with two groups of noughts behind this number for the decimals.
			FDecimal Out;
			FLongGroups Rest{{}}; // less than Other before each step
			for (size_t Step = Groups.size() + 2; Step-- > 0;)
			{
				std::shift_right(Rest.begin(), Rest.end(), 1);
				Rest[0] = Step >= 2 ? Groups[Step - 2] : 0;
				const uint32_t Often = MostTimesWithin(Rest, Other.Groups);
				Rest = Without(Rest, Multiple(Other.Groups, Often));
				if (Step < Groups.size())
				{
					Out.Groups[Step] = Often;
				}
				else if (Often)
				{
					return std::nullopt;
				}
			}
			return Out.Signed(bNegative != Other.bNegative);
		}
		// Kept to so many decimals (0 to 18), halves away from zero, as RoundDigits does.
		constexpr std::optional<FDecimal> Rounded(int Digits) const
		{
			const size_t Dropped = static_cast<size_t>(MostDigits - std::clamp(Digits, 0, MostDigits));
			std::optional<FDecimal> Out = *this;
			if (Dropped > 0)
			{
				FDecimal Half;
				Half.PutDigit(Dropped - 1, '5');
				Out = Plus(Half.Signed(bNegative));
			}
			if (Out)
			{
				std::fill_n(Out->Groups.begin(), Dropped / DigitsOfGroup, 0U);
				uint32_t& Last = Out->Groups[Dropped / DigitsOfGroup];
				Last -= Last % TenTo(Dropped % DigitsOfGroup);
				*Out = Out->Signed(bNegative);
			}
			return Out;
		}

		constexpr bool IsZero() const
		{
			return *this == FDecimal();
		}
		constexpr bool IsWhole() const
		{
			return Groups[0] == 0 && Groups[1] == 0;
		}
		// Without its decimals.
		constexpr int64_t ToWhole() const
		{
			const int64_t Size = static_cast<int64_t>(Groups[3]) * Base + Groups[2];
			return bNegative ? -Size : Size;
		}
		// The nearest a double comes to it: the number itself where it has up to 15 digits.
		double ToValue() const
		{
			return NumberIn<double>(ToText());
		}
		// "-12.5": as short as it can be written.
		std::string ToText() const
		{
			std::string Whole, Decimals;
			for (size_t Place = 2 * Places; Place-- > 0;)
			{
				(Place >= Places ? Whole : Decimals) += static_cast<char>('0' + Groups[Place / DigitsOfGroup] / TenTo(Place % DigitsOfGroup) % 10);
			}
			Whole.erase(0, std::min(Whole.find_first_not_of('0'), Whole.size() - 1));
			Decimals.erase(Decimals.find_last_not_of('0') + 1);
			return (bNegative ? "-" : "") + Whole + (Decimals.empty() ? "" : ".") + Decimals;
		}

		constexpr bool operator==(const FDecimal&) const = default;
		constexpr std::strong_ordering operator<=>(const FDecimal& Other) const
		{
			if (bNegative != Other.bNegative)
			{
				return bNegative ? std::strong_ordering::less : std::strong_ordering::greater;
			}
			return bNegative ? Compared(Other.Groups, Groups) : Compared(Groups, Other.Groups);
		}

	private:
		static constexpr uint32_t Base = 1000000000; // a group holds nine digits
		static constexpr size_t DigitsOfGroup = 9;
		static constexpr size_t Places = MostDigits; // digits after the point: place 0 is the 18th decimal, place 18 the ones
		using FGroups = std::array<uint32_t, 4>;     // the lowest first: two of decimals, two before the point
		using FLongGroups = std::array<uint32_t, 5>;

		FGroups Groups{{}};
		bool bNegative = false; // never of 0

		// The number a text is that was written here a moment ago.
		template <class NumberType>
		static NumberType NumberIn(std::string_view Text)
		{
			NumberType Out = 0;
			std::from_chars(std::to_address(Text.begin()), std::to_address(Text.end()), Out);
			return Out;
		}
		static constexpr bool AreDigits(std::string_view Text)
		{
			return !Text.empty() && Text.size() <= Places && std::ranges::all_of(Text, [](char Letter) noexcept
			{ return Letter >= '0' && Letter <= '9'; });
		}
		static constexpr uint32_t TenTo(size_t Power)
		{
			uint32_t Out = 1;
			for (size_t Count = 0; Count < Power; ++Count)
			{
				Out *= 10;
			}
			return Out;
		}
		constexpr void PutDigit(size_t Place, char Digit)
		{
			Groups[Place / DigitsOfGroup] += static_cast<uint32_t>(Digit - '0') * TenTo(Place % DigitsOfGroup);
		}
		// The same size, below zero or above it.
		constexpr FDecimal Signed(bool bBelow) const
		{
			FDecimal Out = *this;
			Out.bNegative = bBelow && Groups != FGroups{{}};
			return Out;
		}
		template <size_t Count>
		static constexpr std::strong_ordering Compared(const std::array<uint32_t, Count>& Left, const std::array<uint32_t, Count>& Right)
		{
			return std::lexicographical_compare_three_way(Left.rbegin(), Left.rend(), Right.rbegin(), Right.rend());
		}
		// The larger less the smaller.
		template <size_t Count>
		static constexpr std::array<uint32_t, Count> Without(const std::array<uint32_t, Count>& Larger, const std::array<uint32_t, Count>& Smaller)
		{
			std::array<uint32_t, Count> Out{{}};
			uint32_t Borrowed = 0;
			for (size_t Group = 0; Group < Count; ++Group)
			{
				const uint32_t Taken = Smaller[Group] + Borrowed;
				Borrowed = Larger[Group] < Taken ? 1 : 0;
				Out[Group] = Larger[Group] + Borrowed * Base - Taken;
			}
			return Out;
		}
		static constexpr FLongGroups Multiple(const FGroups& Of, uint32_t Often)
		{
			FLongGroups Out{{}};
			uint64_t Carried = 0;
			for (size_t Group = 0; Group < Of.size(); ++Group)
			{
				const uint64_t Product = static_cast<uint64_t>(Of[Group]) * Often + Carried;
				Out[Group] = static_cast<uint32_t>(Product % Base);
				Carried = Product / Base;
			}
			Out.back() = static_cast<uint32_t>(Carried);
			return Out;
		}
		// How often `Of` goes into `Rest`, which is less than a whole group of times: found by halving.
		static constexpr uint32_t MostTimesWithin(const FLongGroups& Rest, const FGroups& Of)
		{
			uint32_t Fits = 0, TooMany = Base;
			while (TooMany - Fits > 1)
			{
				const uint32_t Middle = Fits + (TooMany - Fits) / 2;
				(std::is_gt(Compared(Multiple(Of, Middle), Rest)) ? TooMany : Fits) = Middle;
			}
			return Fits;
		}
	};
} // namespace Strata
