// Who has a record open right now, and how often screens ask. Both are in memory and last seconds: a screen that asks no more is
// gone by itself.
#pragma once

#include <atomic>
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
		// ago: whoever asks then checks that they may, and adds them.
		bool Renew(const FOpened& Record, int64_t Person, FMoment At);
		void Add(const FOpened& Record, int64_t Person, FMoment At);
		// The others who have it open, in the order of their numbers.
		std::vector<int64_t> Others(const FOpened& Record, int64_t Person, FMoment At) const;

	private:
		mutable std::mutex Mutex{};
		struct FStay
		{
			FMoment Until{};   // when they count as gone
			FMoment Checked{}; // that they may read the record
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
		int Next(FMoment At);

	private:
		std::mutex Mutex{};
		FMoment Began{};
		double Asked = 0;      // since `Began`
		double Wait = Soonest; // what screens are told now
	};

	// How many looks are answered at the same moment, so that what people do themselves never waits behind a crowd of screens that only
	// look: one too many is told to come again.
	class FTurns
	{
	public:
		explicit FTurns(int InMost) noexcept
			: Most(InMost)
		{
		}
		FTurns(const FTurns&) = delete;
		FTurns& operator=(const FTurns&) = delete;
		FTurns(FTurns&&) = delete;
		FTurns& operator=(FTurns&&) = delete;
		~FTurns() = default;
		// One look's turn, for as long as it lives.
		class FTurn
		{
		public:
			explicit FTurn(FTurns& InTurns) noexcept
				: Turns(InTurns), bMine(Turns.Taken.fetch_add(1) < Turns.Most)
			{
			}
			~FTurn()
			{
				--Turns.Taken;
			}
			FTurn(const FTurn&) = delete;
			FTurn& operator=(const FTurn&) = delete;
			FTurn(FTurn&&) = delete;
			FTurn& operator=(FTurn&&) = delete;
			[[nodiscard]] bool IsMine() const noexcept
			{
				return bMine;
			}

		private:
			FTurns& Turns;
			bool bMine;
		};

	private:
		std::atomic<int> Taken{0};
		int Most;
	};
	// Of this server: as many as the computer has cores. A look waits for the database most of its time.
	FTurns& Looks() noexcept;

} // namespace Strata::Live
