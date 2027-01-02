// Time that is worked: from the hours of a week and the days it is closed, when so many working hours are over, and how many
// lie between two moments. Plain arithmetic over times; Resource.h reads them from the records.
#pragma once
#include <Strata/Sdk.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace Resource
{

	// From one moment up to another, in microseconds since 1970.
	struct FSpan
	{
		int64_t From = 0, To = 0;
	};

	// The hours worked in a week, on the clock of a place, and when it is closed all the same. Without any hours, every hour
	// of every day counts.
	class FWorkingTime
	{
		static constexpr int64_t Hour = int64_t{3600} * 1000000;
		static constexpr int MostDays = 3660; // so much work that it takes ten years is never over

		const std::chrono::time_zone* Clock = nullptr; // none: UTC
		std::array<std::vector<FSpan>, 7> Week{};      // of each weekday, Monday first: from and to on its clock
		std::vector<FSpan> Closed{};
		bool bEveryHour = true;

		[[nodiscard]] int64_t ToUtc(int64_t OnTheClock) const
		{
			const std::chrono::local_time<std::chrono::microseconds> Local{std::chrono::microseconds{OnTheClock}};
			return (Clock != nullptr) ? Clock->to_sys(Local, std::chrono::choose::earliest).time_since_epoch().count() : OnTheClock; // untested ("earliest"): the hour a clock shows twice in autumn lies at night
		}

		// Calls `Use` for each span worked after `From`, in order, until it says that it has had enough. One may be empty, or end
		// before it begins: where a closed time lies outside the hours.
		template <typename UseType>
		void ForEachSpan(int64_t From, const UseType& Use) const
		{
			const std::chrono::sys_time<std::chrono::microseconds> Begin{std::chrono::microseconds{From}};
			const auto FirstDay = std::chrono::floor<std::chrono::days>(Clock ? Clock->to_local(Begin) : std::chrono::local_time<std::chrono::microseconds>{Begin.time_since_epoch()});
			int64_t Done = From; // up to here it is counted: hours that overlap are worked once
			for (int Index = 0; Index < MostDays; ++Index)
			{
				const auto Day = FirstDay + std::chrono::days(Index);
				const int64_t Midnight = std::chrono::duration_cast<std::chrono::microseconds>(Day.time_since_epoch()).count();
				for (const FSpan& Hours : Week.at(std::chrono::weekday(Day).iso_encoding() - 1))
				{
					FSpan Worked{.From = std::max(Done, ToUtc(Midnight + Hours.From)), .To = ToUtc(Midnight + Hours.To)};
					Done = std::max(Done, Worked.To);
					for (const FSpan& Shut : Closed)
					{ // what lies before a closed time is worked; what lies in it is not
						if (Use(FSpan{.From = Worked.From, .To = std::min(Worked.To, Shut.From)}))
						{
							return;
						}
						Worked.From = std::max(Worked.From, Shut.To);
					}
					if (Use(Worked))
					{
						return;
					}
				}
			}
		}

	public:
		FWorkingTime() = default; // on the clock of UTC
		// `Zone`: the name of a time zone; empty: UTC. Throws for one there is none of.
		explicit FWorkingTime(std::string_view Zone)
			: Clock(Zone.empty() ? nullptr : std::chrono::locate_zone(Zone))
		{
		}
		~FWorkingTime() = default;
		FWorkingTime(const FWorkingTime&) = default;
		FWorkingTime& operator=(const FWorkingTime&) = default;
		FWorkingTime(FWorkingTime&&) = default;
		FWorkingTime& operator=(FWorkingTime&&) = default;

		// Worked on that weekday (Monday is 0), from one hour to another, such as 8.5 to 17.
		void AddHours(int Weekday, double From, double To)
		{
			std::vector<FSpan>& Day = Week.at(Strata::NumberAs<size_t>(Weekday));
			Day.push_back({.From = Strata::NumberCutTo<int64_t>(From * static_cast<double>(Hour)), .To = Strata::NumberCutTo<int64_t>(To * static_cast<double>(Hour))});
			std::ranges::stable_sort(Day, {}, &FSpan::From);
			bEveryHour = false;
		}
		void AddClosed(Strata::FDatetimeValue From, Strata::FDatetimeValue To)
		{
			Closed.push_back({.From = From.Micros, .To = To.Micros});
			std::ranges::stable_sort(Closed, {}, &FSpan::From);
		}

		// The moment so many working hours after another are over; nothing where that is never, or more than a thousand years away.
		[[nodiscard]] std::optional<Strata::FDatetimeValue> After(Strata::FDatetimeValue From, double Hours) const
		{
			constexpr double Most = 24.0 * 366 * 1000; // times the parts of an hour it is still a whole number (615)
			if (!(Hours <= Most))
			{
				return std::nullopt;
			}
			int64_t Left = std::llround(std::max(Hours, -Most) * static_cast<double>(Hour));
			if (bEveryHour || Left <= 0)
			{
				return Strata::FDatetimeValue{From.Micros + Left};
			}
			std::optional<Strata::FDatetimeValue> Out;
			ForEachSpan(From.Micros, [&](const FSpan& Worked)
			{
				const int64_t Length = std::max<int64_t>(0, Worked.To - Worked.From);
				if (Length >= Left)
				{
					Out = Strata::FDatetimeValue{Worked.From + Left};
					return true;
				}
				Left -= Length;
				return false;
			});
			return Out;
		}

		// How many hours are worked from one moment to another; none when the other is not later.
		[[nodiscard]] double Between(Strata::FDatetimeValue From, Strata::FDatetimeValue To) const
		{
			const auto InHours = [](int64_t Micros)
			{ return static_cast<double>(Micros) / static_cast<double>(Hour); };
			if (bEveryHour)
			{
				return InHours(std::max<int64_t>(0, To.Micros - From.Micros));
			}
			int64_t Sum = 0;
			ForEachSpan(From.Micros, [&](const FSpan& Worked)
			{
				Sum += std::max<int64_t>(0, std::min(Worked.To, To.Micros) - Worked.From);
				return Worked.To >= To.Micros; // untested (never so; >= as >): it goes on to days that add nothing, which only takes longer
			});
			return InHours(Sum);
		}
	};

} // namespace Resource
