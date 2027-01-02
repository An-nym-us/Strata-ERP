// Strata/SdkDates.h
//
// Dates and times, rounding and dividing numbers, as apps see them (part of Strata/Sdk.h).
#pragma once

#include "SdkChecks.h"

#include <array>
#include <chrono>
#include <cmath>
#include <compare>
#include <functional>
#include <limits>
#include <ranges>
#include <type_traits>

namespace Strata
{

	// ---- dates and times -------------------------------------------------------

	using FDays = std::chrono::days; // whole days, as a calendar counts them

	namespace Detail
	{
		// Days since 1970-01-01 for a calendar date, and back.
		constexpr int64_t DaysFromCivil(int64_t Year, unsigned Month, unsigned Day) noexcept
		{
			Year -= static_cast<int64_t>(Month <= 2);
			const int64_t Era = (Year >= 0 ? Year : Year - 399) / 400;
			const auto YearOfEra = NumberCutTo<unsigned>(Year - (Era * 400));
			const unsigned DayOfYear = (((153 * (Month > 2 ? Month - 3 : Month + 9)) + 2) / 5) + Day - 1;
			const unsigned DayOfEra = (YearOfEra * 365) + (YearOfEra / 4) - (YearOfEra / 100) + DayOfYear;
			return (Era * 146097) + static_cast<int64_t>(DayOfEra) - 719468;
		}
		constexpr void CivilFromDays(int64_t Days, int& Year, int& Month, int& Day) noexcept
		{
			Days += 719468;
			const int64_t Era = (Days >= 0 ? Days : Days - 146096) / 146097;
			const auto DayOfEra = NumberCutTo<unsigned>(Days - (Era * 146097));
			const unsigned YearOfEra = (DayOfEra - (DayOfEra / 1460) + (DayOfEra / 36524) - (DayOfEra / 146096)) / 365;
			const unsigned DayOfYear = DayOfEra - ((365 * YearOfEra) + (YearOfEra / 4) - (YearOfEra / 100));
			const unsigned Shifted = ((5 * DayOfYear) + 2) / 153;
			Day = NumberCutTo<int>(DayOfYear - (((153 * Shifted) + 2) / 5) + 1);
			Month = NumberCutTo<int>(Shifted < 10 ? Shifted + 3 : Shifted - 9);
			Year = NumberCutTo<int>(static_cast<int64_t>(YearOfEra) + (Era * 400) + (Month <= 2 ? 1 : 0));
		}
		// Reads the one character `Sign` at `At`; false if another, or none, is there.
		inline bool ReadSign(std::string_view Text, size_t& At, char Sign)
		{
			if (At >= Text.size() || Text.at(At) != Sign)
			{
				return false;
			}
			++At;
			return true;
		}
		// Reads exactly `Digits` digits at `At`; false if they are not there.
		inline bool ReadDigits(std::string_view Text, size_t& At, size_t Digits, int& Out)
		{
			if (At + Digits > Text.size())
			{
				return false;
			}
			Out = 0;
			for (const char Digit : Text.substr(At, Digits))
			{
				if (Digit < '0' || Digit > '9')
				{
					return false;
				}
				Out = (Out * 10) + (Digit - '0');
			}
			At += Digits;
			return true;
		}
		// Adds the last `Digits` digits of a number, with zeros before them.
		inline void PutDigits(std::string& Out, int64_t Number, size_t Digits)
		{
			const size_t Before = Out.size();
			Out.append(Digits, '0');
			for (size_t Place = Out.size(); Place > Before; --Place)
			{
				Out.at(Place - 1) = NumberAs<char>('0' + (Number % 10));
				Number /= 10;
			}
		}
		constexpr int64_t MicrosPerSecond = 1000000, MicrosPerMinute = 60 * MicrosPerSecond, MicrosPerHour = 60 * MicrosPerMinute, MicrosPerDay = 24 * MicrosPerHour;

		// Whether a number is exactly nothing, 0 or -0; one that is no number is not.
		inline bool IsNothing(double Value) noexcept
		{
			return std::fpclassify(Value) == FP_ZERO;
		}
		// Whether two values are the very same. For fractions that is to the last bit, for where a stored value is looked
		// for again; what was worked out is compared rounded (RoundTo).
		template <class TLeft, class TRight>
		bool IsExactly(const TLeft& Left, const TRight& Right) noexcept(std::is_nothrow_invocable_v<std::equal_to<>, const TLeft&, const TRight&>)
		{
			if constexpr (std::is_floating_point_v<TLeft> && std::is_arithmetic_v<TRight>)
			{
				return std::is_eq(static_cast<double>(Left) <=> static_cast<double>(Right));
			}
			else if constexpr (std::is_array_v<TRight>)
			{
				return Left == std::data(Right); // a text in quotes, up to its end
			}
			else
			{
				return Left == Right;
			}
		}
		// The nearest whole number, halves away from zero. The value is nudged by its last bit first, as Odoo does: what was
		// worked out to be a half is often held as a hair under it.
		inline double NearestWhole(double Value) noexcept
		{
			return IsNothing(Value) || !std::isfinite(Value) ? Value : std::round(Value + std::copysign(std::ldexp(1.0, std::ilogb(Value) - 52), Value));
		}
		// What `Value` was rounded to; itself where that is no number a double holds: one so large has nothing to round.
		inline double RoundedOr(double Rounded, double Value) noexcept
		{
			return std::isfinite(Rounded) ? Rounded : Value;
		}
	} // namespace Detail

	// A number kept to so many decimals, halves away from zero: RoundDigits(2.675, 2) is 2.68.
	inline double RoundDigits(double Value, int Digits)
	{
		if (Digits < 0 || Digits > 15)
		{
			return Value;
		}
		static constexpr std::array<double, 16> Powers{{1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15}};
		const double Power = Powers.at(NumberCutTo<size_t>(Digits));
		return Detail::RoundedOr(Detail::NearestWhole(Value * Power) / Power, Value);
	}
	// The same, to the nearest multiple of `Rounding`: 0.01 for cents, 0.05 for five-cent steps, 1 for whole units.
	inline double RoundTo(double Value, double Rounding) noexcept
	{
		if (!(Rounding > 0))
		{
			return Value;
		}
		const double Inverse = 1 / Rounding;
		if (Inverse >= 1 && Inverse <= 1e15 && std::fabs(Inverse - std::round(Inverse)) < 1e-9 * Inverse)
		{ // so many steps to the unit: dividing by a whole number keeps 12.35 exactly 12.35
			return Detail::RoundedOr(Detail::NearestWhole(Value * std::round(Inverse)) / std::round(Inverse), Value);
		}
		return Detail::RoundedOr(Detail::NearestWhole(Value / Rounding) * Rounding, Value);
	}

	// Top divided by Bottom, or Fallback where that has no answer: a division by zero, the one division of whole numbers
	// that overflows (the lowest number by -1), or for fractions a result that is no finite number. It never crashes,
	// and never gives an infinity to be stored. Both numbers are of one type: say which where they are not.
	template <typename TNumber>
	TNumber SafeDivide(TNumber Top, TNumber Bottom, TNumber Fallback = TNumber()) noexcept
	{
		static_assert(std::is_arithmetic_v<TNumber> && !std::is_same_v<TNumber, bool>, "SafeDivide divides numbers");
		if constexpr (std::is_floating_point_v<TNumber>)
		{
			const TNumber Result = Detail::IsNothing(static_cast<double>(Bottom)) ? Fallback : Top / Bottom;
			return std::isfinite(Result) ? Result : Fallback;
		}
		else
		{
			if (Bottom == 0)
			{
				return Fallback;
			}
			if constexpr (std::is_signed_v<TNumber>)
			{
				if (Top == (std::numeric_limits<TNumber>::min)() && Bottom == -1) // in brackets: windows.h may have made min a macro
				{
					return Fallback;
				}
			}
			return Top / Bottom;
		}
	}

	// A calendar date: what a Date field holds.
	struct FDateValue
	{
		int64_t Days = 0; // since 1970-01-01

		static constexpr FDateValue Of(int Year, int Month, int Day) noexcept
		{
			return FDateValue{Detail::DaysFromCivil(Year, NumberCutTo<unsigned>(Month), NumberCutTo<unsigned>(Day))};
		}
		// Today's date, in UTC.
		static FDateValue Today() noexcept
		{
			const int64_t Seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
			return FDateValue{Seconds >= 0 ? Seconds / 86400 : -((-Seconds + 86399) / 86400)};
		}
		[[nodiscard]] int Year() const noexcept
		{
			int YearNumber = 0;
			int MonthNumber = 0;
			int DayNumber = 0;
			Detail::CivilFromDays(Days, YearNumber, MonthNumber, DayNumber);
			return YearNumber;
		}
		[[nodiscard]] int Month() const noexcept
		{
			int YearNumber = 0;
			int MonthNumber = 0;
			int DayNumber = 0;
			Detail::CivilFromDays(Days, YearNumber, MonthNumber, DayNumber);
			return MonthNumber;
		}
		[[nodiscard]] int Day() const noexcept
		{
			int YearNumber = 0;
			int MonthNumber = 0;
			int DayNumber = 0;
			Detail::CivilFromDays(Days, YearNumber, MonthNumber, DayNumber);
			return DayNumber;
		}
		// As Odoo writes it: "2026-12-31".
		[[nodiscard]] std::string ToString() const
		{
			int YearNumber = 0;
			int MonthNumber = 0;
			int DayNumber = 0;
			Detail::CivilFromDays(Days, YearNumber, MonthNumber, DayNumber);
			std::string Out;
			if (YearNumber < 0)
			{
				Out += '-';
				YearNumber = -YearNumber;
			}
			if (YearNumber > 9999)
			{ // no field holds such a day; one worked out is said as it is
				Out += std::to_string(YearNumber);
			}
			else
			{
				Detail::PutDigits(Out, YearNumber, 4);
			}
			Out += '-';
			Detail::PutDigits(Out, MonthNumber, 2);
			Out += '-';
			Detail::PutDigits(Out, DayNumber, 2);
			return Out;
		}
		// Reads "2026-12-31"; false if the text is not a date that exists.
		static bool Parse(std::string_view Text, FDateValue& Out)
		{
			size_t At = 0;
			int YearNumber = 0;
			int MonthNumber = 0;
			int DayNumber = 0;
			if (!Detail::ReadDigits(Text, At, 4, YearNumber) || !Detail::ReadSign(Text, At, '-') || !Detail::ReadDigits(Text, At, 2, MonthNumber) || !Detail::ReadSign(Text, At, '-') || !Detail::ReadDigits(Text, At, 2, DayNumber) || At != Text.size() || MonthNumber < 1 || MonthNumber > 12 || DayNumber < 1) // untested (without "MonthNumber < 1"; without "MonthNumber > 12"; without "DayNumber < 1"): the day made of them is then another, and refused below
			{
				return false;
			}
			const FDateValue Made = Of(YearNumber, MonthNumber, DayNumber);
			if (Made.Month() != MonthNumber || Made.Day() != DayNumber)
			{
				return false; // such as the 31st of a month with 30 days
			}
			Out = Made;
			return true;
		}
		FDateValue operator+(int64_t More) const noexcept
		{
			return FDateValue{Days + More};
		}
		FDateValue operator-(int64_t Fewer) const noexcept
		{
			return FDateValue{Days - Fewer};
		}
		// The number of days from `Other` to this date.
		int64_t operator-(FDateValue Other) const noexcept
		{
			return Days - Other.Days;
		}
		auto operator<=>(const FDateValue&) const = default;
	};

	// A point in time, to the microsecond: what a Datetime field holds. It is kept in UTC, as Odoo keeps it.
	struct FDatetimeValue
	{
		int64_t Micros = 0; // since 1970-01-01 00:00:00 UTC

		static FDatetimeValue Now() noexcept
		{
			return FDatetimeValue{std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count()};
		}
		static constexpr FDatetimeValue Of(int Year, int Month, int Day, int Hour = 0, int Minute = 0, int Second = 0) noexcept
		{
			return FDatetimeValue{(FDateValue::Of(Year, Month, Day).Days * Detail::MicrosPerDay) + (Hour * Detail::MicrosPerHour) + (Minute * Detail::MicrosPerMinute) + (Second * Detail::MicrosPerSecond)};
		}
		[[nodiscard]] FDateValue Date() const noexcept
		{
			return FDateValue{(Micros / Detail::MicrosPerDay) - ((Micros % Detail::MicrosPerDay) < 0 ? 1 : 0)};
		}
		// As Odoo writes it: "2026-12-31 23:59:59", with the fraction of a second after it when there is one.
		[[nodiscard]] std::string ToString() const
		{
			const int64_t Past = Micros % Detail::MicrosPerDay;
			const int64_t Rest = Past < 0 ? Past + Detail::MicrosPerDay : Past; // since that day began
			std::string Out = Date().ToString();
			Out += ' ';
			Detail::PutDigits(Out, Rest / Detail::MicrosPerHour, 2);
			Out += ':';
			Detail::PutDigits(Out, Rest / Detail::MicrosPerMinute % 60, 2);
			Out += ':';
			Detail::PutDigits(Out, Rest / Detail::MicrosPerSecond % 60, 2);
			if ((Rest % Detail::MicrosPerSecond) != 0)
			{
				Out += '.';
				Detail::PutDigits(Out, Rest % Detail::MicrosPerSecond, 6);
			}
			return Out;
		}
		// Reads "2026-12-31 23:59:59", "2026-12-31T23:59:59.25", or a date alone (midnight).
		static bool Parse(std::string_view Text, FDatetimeValue& Out)
		{
			FDateValue Day;
			if (Text.size() < 10 || !FDateValue::Parse(Text.substr(0, 10), Day))
			{
				return false;
			}
			int64_t Micros = Day.Days * Detail::MicrosPerDay;
			if (Text.size() > 10)
			{
				size_t At = 11;
				int HourNumber = 0;
				int MinuteNumber = 0;
				int SecondNumber = 0;
				if ((Text.at(10) != ' ' && Text.at(10) != 'T') || !Detail::ReadDigits(Text, At, 2, HourNumber) || !Detail::ReadSign(Text, At, ':') ||
				    !Detail::ReadDigits(Text, At, 2, MinuteNumber) || HourNumber > 23 || MinuteNumber > 59)
				{
					return false;
				}
				if (At < Text.size())
				{
					if (!Detail::ReadSign(Text, At, ':') || !Detail::ReadDigits(Text, At, 2, SecondNumber) || SecondNumber > 59)
					{
						return false;
					}
				}
				Micros += (HourNumber * Detail::MicrosPerHour) + (MinuteNumber * Detail::MicrosPerMinute) + (SecondNumber * Detail::MicrosPerSecond);
				if (At < Text.size() && Text.at(At) == '.')
				{
					int64_t Scale = 100000;
					for (++At; At < Text.size() && Text.at(At) >= '0' && Text.at(At) <= '9'; ++At, Scale /= 10)
					{
						Micros += (int64_t{Text.at(At)} - '0') * Scale;
					}
				}
				if (At < Text.size() && Text.at(At) == 'Z')
				{
					++At;
				}
				if (At != Text.size())
				{
					return false;
				}
			}
			Out = FDatetimeValue{Micros};
			return true;
		}
		[[nodiscard]] FDatetimeValue AddSeconds(double Seconds) const noexcept
		{
			// A time further away than can be counted is the furthest there is.
			const double Added = Seconds * 1e6;
			if (!(std::abs(static_cast<double>(Micros) + Added) < 9.2e18))
			{
				return FDatetimeValue{Added > 0 ? INT64_MAX : INT64_MIN};
			}
			return FDatetimeValue{Micros + static_cast<int64_t>(Added)};
		}
		[[nodiscard]] FDatetimeValue AddDays(double Count) const noexcept
		{
			return AddSeconds(Count * 86400);
		}
		// The seconds from `Other` to this moment.
		double operator-(FDatetimeValue Other) const noexcept
		{
			return static_cast<double>(Micros - Other.Micros) / 1e6;
		}
		auto operator<=>(const FDatetimeValue&) const = default;
	};
	inline FDateValue Today() noexcept
	{
		return FDateValue::Today();
	}
	inline FDatetimeValue Now() noexcept
	{
		return FDatetimeValue::Now();
	}

} // namespace Strata
