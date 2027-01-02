// Who has a record open right now, and how often screens ask. Both are in memory and last seconds: a screen that asks no more is
// gone by itself.
#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Live
{

	using FMoment = std::chrono::steady_clock::time_point;

	// A record: its model's name and its id.
	using FOpened = std::pair<std::string, int64_t>;

	class FPresence
	{
	public:
		FPresence() = default;
		FPresence(const FPresence&) = delete;
		FPresence& operator=(const FPresence&) = delete;
		FPresence(FPresence&&) = delete;
		FPresence& operator=(FPresence&&) = delete;
		~FPresence() = default;

		static constexpr std::chrono::seconds Lasts{12};   // longer than two looks of a screen are ever apart
		static constexpr std::chrono::seconds Trusted{30}; // how long after a check that they may read it, the next one is due
		// The person still has the record open. False when they were not known to, or their right to it was last checked a while
		// ago or under other rights: whoever asks then checks that they may, and adds them. `Rights` is any text that is
		// another one once anybody's rights were changed (510).
		bool Renew(const FOpened& Record, int64_t Person, const std::string& Rights, FMoment At);
		void Add(const FOpened& Record, int64_t Person, const std::string& Rights, FMoment At);
		// The others who have it open, in the order of their numbers.
		std::vector<int64_t> Others(const FOpened& Record, int64_t Person, FMoment At) const;

	private:
		mutable std::mutex Mutex{};
		struct FStay
		{
			FMoment Until{};      // when they count as gone
			FMoment Checked{};    // that they may read the record
			std::string Rights{}; // under which that was
		};
		std::map<FOpened, std::map<int64_t, FStay>> Open{}; // who is on which record
		FMoment Swept{};
	};

	// How long a screen waits before it asks again: a second while few people are here, up to four when thousands are.
	class FPace
	{
	public:
		FPace() = default;
		FPace(const FPace&) = delete;
		FPace& operator=(const FPace&) = delete;
		FPace(FPace&&) = delete;
		FPace& operator=(FPace&&) = delete;
		~FPace() = default;

		static constexpr int Soonest = 1000, Latest = 4000; // milliseconds
		static constexpr double MostASecond = 1250;         // looks the server takes on before it spreads them out
		// Of one person this many looks in five seconds count, those of ten screens: whoever sends more makes nobody else's
		// screens slower (510).
		static constexpr int MostOfOne = 50;
		int Next(FMoment At, int64_t Looker);

	private:
		std::mutex Mutex{};
		FMoment Began{};
		double Asked = 0;                 // since `Began`
		std::map<int64_t, int> AskedBy{}; // the same of each person
		double Wait = Soonest;            // what screens are told now
	};

} // namespace Strata::Live
