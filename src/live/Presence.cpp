// Who has a record open, and how often screens ask (Presence.h).
#include "live/Presence.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace Strata::Live
{

	bool FPresence::Renew(const FOpened& Record, int64_t Person, const std::string& Rights, FMoment At)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const auto People = Open.find(Record);
		if (People == Open.end())
		{
			return false;
		}
		const auto Found = People->second.find(Person);
		// untested (without "Found == People->second.end()"): the end of a map is nobody, and reading it is undefined, not wrong in a way a test tells
		if (Found == People->second.end() || Found->second.Until < At || At - Found->second.Checked > Trusted || Found->second.Rights != Rights)
		{
			return false;
		}
		Found->second.Until = At + Lasts;
		return true;
	}

	void FPresence::Add(const FOpened& Record, int64_t Person, const std::string& Rights, FMoment At)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		// Those who are gone are cleared away now and then.
		if (At - Swept > Lasts) // untested: how often only changes the time and memory it takes, as Renew and Others pass by who is gone
		{
			Swept = At; // untested: the same, every time
			for (auto& [Opened, People] : Open)
			{
				std::erase_if(People, [At](const auto& One)
				{ return One.second.Until < At; });
			}
			std::erase_if(Open, [](const auto& One) noexcept
			{ return One.second.empty(); });
		}
		Open[Record][Person] = {.Until = At + Lasts, .Checked = At, .Rights = Rights};
	}

	std::vector<int64_t> FPresence::Others(const FOpened& Record, int64_t Person, FMoment At) const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		std::vector<int64_t> Out;
		const auto People = Open.find(Record);
		if (People != Open.end())
		{
			for (const auto& [Other, Stay] : People->second)
			{
				if (Other != Person && Stay.Until >= At)
				{
					Out.push_back(Other);
				}
			}
		}
		return Out;
	}

	int FPace::Next(FMoment At, int64_t Looker)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const double Seconds = std::chrono::duration<double>(At - Began).count();
		constexpr double Span = 5; // what is counted over
		if (Seconds >= Span)
		{ // as many screens as asked in that time, each once a wait: how long that has to be for them all to have their turn
			const double Screens = Seconds > 2 * Span ? 0 : Asked / Seconds * Wait / 1000;
			Wait = std::clamp(Screens / MostASecond * 1000, double{Soonest}, double{Latest});
			Began = At;
			Asked = 0;
			AskedBy.clear();
		}
		int& Theirs = AskedBy[Looker];
		if (Theirs < MostOfOne)
		{
			++Theirs;
			++Asked;
		}
		return static_cast<int>(Wait);
	}

} // namespace Strata::Live
