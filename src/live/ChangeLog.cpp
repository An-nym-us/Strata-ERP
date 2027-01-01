// The log of changed records (ChangeLog.h).
#include "live/ChangeLog.h"
#include "basics/KeptToTheEnd.h"
#include "live/Presence.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace Strata::Live
{

	namespace
	{
		std::string NewName()
		{
			std::random_device Random;
			return std::to_string(Random()) + std::to_string(Random());
		}
		constinit std::atomic<FMoment (*)() noexcept> OtherClock{nullptr};
		constinit std::atomic<FChangeLog*> OtherLog{nullptr};
		constexpr std::chrono::seconds OneSecond{1};
		constexpr int64_t System = 1; // the user the system works as
		constinit thread_local bool bSavedHere = false;

		void NoteSavedHere(int64_t Person) noexcept
		{
			bSavedHere = bSavedHere || Person > System;
		}
	} // namespace

	bool TakeSavedHere() noexcept
	{
		return std::exchange(bSavedHere, false);
	}

	FMoment MomentNow() noexcept
	{
		const auto Other = OtherClock.load();
		return Other != nullptr ? Other() : std::chrono::steady_clock::now();
	}

	void SetClock(FMoment (*Clock)() noexcept) noexcept
	{
		OtherClock = Clock;
	}

	FChangeLog::FChangeLog(size_t MostOfModel)
		: Most(MostOfModel), Name(NewName())
	{
	}

	void FChangeLog::Listen()
	{
		if (!bListening)
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Began = Count;
			ListeningSince = MomentNow();
			bListening = true;
		}
	}

	void FChangeLog::Add(const FRecordsOf& Changed, int64_t Person)
	{
		NoteSavedHere(Person);
		AddFromElsewhere(Changed, Person);
		std::function<void(const FRecordsOf&, int64_t)> Tell;
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Tell = Teller;
		}
		if (Tell)
		{
			Tell(Changed, Person);
		}
	}

	void FChangeLog::TellOthersBy(std::function<void(const FRecordsOf&, int64_t)> InTeller)
	{
		Listen();
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Teller = std::move(InTeller);
	}

	void FChangeLog::KeepSavers()
	{
		Listen();
		const std::scoped_lock<std::mutex> Lock(Mutex);
		bKeepsSavers = true;
	}

	void FChangeLog::NoteSaver(int64_t Person)
	{
		NoteSavedHere(Person);
		const std::scoped_lock<std::mutex> Lock(Mutex);
		AddSaver(Person);
	}

	void FChangeLog::AddSaver(int64_t Person)
	{
		if (!bKeepsSavers)
		{
			return;
		}
		const FMoment Now = MomentNow();
		std::erase_if(Savers, [Now](const auto& Saver) noexcept // untested (never so): those that are over only take room
		{ return Now - Saver.second >= MayBeMissing; });
		Savers[Savers.size() < MostSavers ? Person : Everybody] = Now;
	}

	bool FChangeLog::HasJustSaved(int64_t Person) const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const auto HasSaved = [&](int64_t One)
		{
			const auto Found = Savers.find(One);
			return Found != Savers.end() && MomentNow() - Found->second < MayBeMissing;
		};
		return HasSaved(Person) || HasSaved(Everybody);
	}

	void FChangeLog::ForgetPlaces()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Began = ++Count; // the place given last is an older one, too
		ListeningSince = MomentNow();
		AddSaver(Everybody);
	}

	void FChangeLog::AddFromElsewhere(const FRecordsOf& Changed, int64_t Person)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		++Count;
		if (!bListening) // untested (never so): what changed before anybody listened is never asked for, and would only take room
		{
			return;
		}
		AddSaver(Person);
		const FMoment Now = MomentNow();
		if (Seconds.empty() || Now - Seconds.back().Began >= OneSecond) // untested (always so; >= as >): one for every change only takes more room
		{
			Seconds.push_back({.Began = Now, .Before = Count - 1});
		}
		while (Now - Seconds.front().Began > MayBeMissing + OneSecond) // untested (never so; > as >=): the old ones only take room
		{
			Seconds.pop_front();
		}
		for (const auto& [Model, Ids] : Changed)
		{
			FOfModel& Of = Models[Model];
			for (const int64_t Id : Ids)
			{
				if (Id == 0)
				{
					Of.Forgotten = Count;
					Of.Changes.clear();
				}
				Of.Changes.push_back({.When = Count, .Record = Id, .Person = Person});
				if (Of.Changes.size() > Most)
				{
					Of.Forgotten = Of.Changes.front().When;
					Of.Changes.pop_front();
				}
			}
		}
	}

	std::string FChangeLog::Place() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return PlaceOf(Count);
	}

	std::string FChangeLog::PlaceOf(uint64_t Changes) const
	{
		return Name + "." + std::to_string(Changes);
	}

	// What changed from the first second on that was not over by then may be missing.
	std::string FChangeLog::PlaceBefore() const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const FMoment Then = MomentNow() - MayBeMissing;
		if (ListeningSince > Then)
		{
			return {};
		}
		const auto Found = std::ranges::find_if(Seconds, [Then](const FSecond& One) noexcept
		{ return One.Began + OneSecond > Then; });
		return PlaceOf(Found == Seconds.end() ? Count : Found->Before);
	}

	std::optional<uint64_t> FChangeLog::CountAt(const std::string& Place) const
	{
		if (!Place.starts_with(Name + "."))
		{
			return std::nullopt;
		}
		const std::string_view Digits = std::string_view(Place).substr(Name.size() + 1);
		const char* const Begin = std::to_address(Digits.begin());
		uint64_t After = 0;
		const auto [Stopped, Error] = std::from_chars(Begin, std::to_address(Digits.end()), After);
		if (Error != std::errc() || std::distance(Begin, Stopped) != std::ssize(Digits))
		{
			return std::nullopt;
		}
		return bListening && After >= Began ? std::optional(After) : std::nullopt;
	}

	std::optional<std::vector<int64_t>> FChangeLog::Since(const std::string& Place, const std::string& Model) const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const std::optional<uint64_t> After = CountAt(Place);
		if (!After)
		{
			return std::nullopt;
		}
		const auto Found = Models.find(Model);
		if (Found == Models.end()) // untested (never so): reading past the end of the map is undefined, not an answer a test can tell from another
		{
			return std::vector<int64_t>();
		}
		if (Found->second.Forgotten > *After)
		{
			return std::nullopt;
		}
		std::vector<int64_t> Out;
		for (auto Change = Found->second.Changes.rbegin(); Change != Found->second.Changes.rend() && Change->When > *After; ++Change)
		{
			Out.push_back(Change->Record);
		}
		return Out;
	}

	bool FChangeLog::HasFrom(int64_t Person, const std::string& Place, const std::string& Model) const
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const std::optional<uint64_t> After = CountAt(Place);
		const auto Found = Models.find(Model);
		return After && Found != Models.end() && std::ranges::any_of(Found->second.Changes, [&](const FChange& Change) noexcept
		{ return Change.When > *After && Change.Person == Person; });
	}

	FChangeLog& Changes()
	{
		static Core::TKeptToTheEnd<FChangeLog> const Log(size_t{10000});
		FChangeLog* const Other = OtherLog.load();
		return Other != nullptr ? *Other : *Log; // a list of numbers and times
	}

	void SetChanges(FChangeLog* Log) noexcept
	{
		OtherLog = Log;
	}

} // namespace Strata::Live
