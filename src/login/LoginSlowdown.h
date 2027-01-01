// Strata: the slowdown after wrong passwords. Every wrong one makes the next attempt at that login, or in that browser, wait
// longer; the right one is never refused, only answered late. Many from one network, whatever logins they were for, make the
// next from there wait too, but for browsers somebody logged in from before. They are counted in the database, by its clock, so
// that all servers of it count together, and are forgotten a quarter of an hour later (IStore::CountWrongPasswords).
#pragma once
#include "basics/WithoutThrowing.h"
#include "storage/Store.h"

#include <Strata/Abi.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core::Auth
{
	// The longest a wrong password delays the next attempt, in seconds.
	inline constexpr double LongestWait = 30;
	// How many attempts may be waiting out a delay at once, for known browsers and for all
	// others apart. One more is answered "busy" at once: a flood cannot hold every thread. Of the places for known
	// browsers, and for passwords given again while logged in, one person has MostWaitingEach at the most; of the others',
	// one network (NetworkOfAddress: an IPv4 address, or the /64 of an IPv6 one).
	inline constexpr int MostWaiting = 4;
	inline constexpr int MostWaitingEach = 2;
	// How many wrong passwords may come from one network, whatever logins they were for, before the next attempt from there
	// waits; from then on one is worked off every LongestWait, and no more than twice as many are remembered. An IPv6 site (SiteOfAddress), where one customer may have
	// 65,536 networks, has SiteShare times both.
	inline constexpr double MostWrongFromOne = 10;
	inline constexpr double SiteShare = 8;

	// What came of an attempt. Half: the password was right and the code is still to come; that is
	// no failure, and no reason to forget the ones before it either.
	enum class EOutcome : uint8_t
	{
		Wrong,
		Half,
		Right,
	};

	// The places attempts wait in, MostWaiting for known browsers and as many for all others, MostWaitingEach for one holder.
	class FWaitingPlaces
	{
	public:
		FWaitingPlaces() = default;
		FWaitingPlaces(const FWaitingPlaces&) = delete;
		FWaitingPlaces& operator=(const FWaitingPlaces&) = delete;
		FWaitingPlaces(FWaitingPlaces&&) = delete;
		FWaitingPlaces& operator=(FWaitingPlaces&&) = delete;
		~FWaitingPlaces() = default;

		// Takes a place for the person `Known`, or for the network `Network` (NetworkOfAddress) when that is 0. False: none
		// is free, and nothing is left behind of who was turned away (S13).
		bool Take(st_id Known, const std::string& Network);
		void GiveBack(st_id Known, const std::string& Network);
		// How many people and networks hold places now.
		size_t Holders();

	private:
		std::mutex Mutex{};                       // of all below
		int WaitingKnown = 0, WaitingOthers = 0;  // at known browsers, and at all others
		std::map<st_id, int> WaitingOfKnown{};    // the known ones, by person
		std::map<std::string, int> WaitingFrom{}; // the others, by network
	};

	// A place to wait in, for as long as this lives, when there was one.
	class FHeldPlace
	{
	public:
		FHeldPlace(FWaitingPlaces& InPlaces, st_id InKnown, std::string InNetwork)
			: Places(InPlaces), Known(InKnown), Network(std::move(InNetwork)), bMine(InPlaces.Take(InKnown, Network))
		{
		}
		~FHeldPlace()
		{
			if (bMine)
			{
				WithoutThrowing("a place to wait in was not given back", [this]
				{ Places.GiveBack(Known, Network); });
			}
		}
		FHeldPlace(const FHeldPlace&) = delete;
		FHeldPlace& operator=(const FHeldPlace&) = delete;
		FHeldPlace(FHeldPlace&&) = delete;
		FHeldPlace& operator=(FHeldPlace&&) = delete;

	private:
		FWaitingPlaces& Places;
		const st_id Known;
		const std::string Network;

	public:
		const bool bMine;
	};

	class FLoginSlowdown
	{
	public:
		// For tests: the clock it reads, in seconds, and how it waits. Empty ones: the database's clock, and a real wait.
		explicit FLoginSlowdown(std::function<double()> NowFunction = nullptr, std::function<void(double)> SleepFunction = nullptr);
		FLoginSlowdown(const FLoginSlowdown&) = delete;
		FLoginSlowdown& operator=(const FLoginSlowdown&) = delete;
		FLoginSlowdown(FLoginSlowdown&&) = delete;
		FLoginSlowdown& operator=(FLoginSlowdown&&) = delete;
		~FLoginSlowdown() = default;
		// Runs one password check for `Key` after the delay earned by its earlier failures and by
		// the attempts that arrived before this one and are not answered yet: guesses sent together
		// wait one behind the other, as if each of the others had failed. The delay is fixed when
		// the attempt arrives, so what comes in after it cannot make it longer: someone guessing at
		// a login cannot keep its owner out. From one network they hold two of the places for browsers not known at the most;
		// from many they can fill them, and an owner at a new browser is then told to try again a moment later. Nothing: too many attempts were already waiting, and
		// the check did not run. Whoever is not known waits as well for the wrong passwords that came from their network, at
		// whatever logins; that wait delays nobody else at the login. `Known`: whose it is, when they are logged in or were in this browser; else 0.
		// `From`: the address it came from. A wrong password that cannot be counted is an error.
		// The caller has no environment open: each look at what is counted opens one for a moment, and nothing is open in between.
		// review: a right password forgets nothing of its network, or somebody with a login of their own would wipe out their guesses
		// with it; and people at new browsers behind one address wait for each other's wrong ones, those at known browsers never.
		// Those of a network that arrive at the same moment are not counted yet: how many that can be is the password line's share
		// of a network. Nor are those that arrive at one login through several servers at the same moment.
		std::optional<EOutcome> Check(const std::string& Key, st_id Known, const std::string& From, const std::function<EOutcome()>& CheckPassword);
		// `Tell` is called with true before an attempt sleeps out its delay, and with false after it: the server lets
		// changes to the apps go ahead meanwhile. No environment is open then.
		void TellOfWaits(void (*Tell)(bool)) noexcept;

		// For tests: another clock and wait, as the constructor takes them. Also forgets every failure counted so far.
		void SetClock(std::function<double()> NowFunction, std::function<void(double)> SleepFunction);
		// For tests: how many people and addresses hold places to wait in now, and for how many keys attempts are under way here.
		size_t HoldersOfPlaces();
		size_t KeysUnderWay();

	private:
		// The attempts on one key that are under way at this server.
		struct FAttempts
		{
			FAttempts() = default;
			FAttempts(const FAttempts&) = delete;
			FAttempts& operator=(const FAttempts&) = delete;
			FAttempts(FAttempts&&) = delete;
			FAttempts& operator=(FAttempts&&) = delete;
			~FAttempts() = default;

			int Users = 0;         // how many threads use this; under Mutex of the slowdown
			std::mutex Counting{}; // of the two below, held while one arrives or is counted: none is missed in between
			int Inside = 0;        // attempts that arrived and are not answered yet
			double Last = 0;       // the moment the last attempt to arrive could start
			std::mutex Turns{};    // attempts on one key are checked one at a time
		};

		// Who makes an attempt.
		struct FSender
		{
			st_id Known;
			std::string Network;         // holds the places to wait in
			std::vector<FWrongKey> Keys; // a wrong password is counted under: what it is an attempt at first, then where it came from
		};

		FAttempts& Enter(const std::string& Key);
		void Leave(const std::string& Key);
		double ReadClock(IStore& Store);
		bool Arrive(FAttempts& Tried, FSender& Who, double& Wait);
		void WaitOut(double Wait, const FSender& Who);
		void CountAttempt(FAttempts& Tried, EOutcome Outcome, FSender& Who);
		void CountWrong(FSender& Who);

		std::mutex Mutex{}; // of the three below
		std::unordered_map<std::string, FAttempts> Attempts{};
		std::function<double()> Now;
		std::function<void(double)> Sleep;
		FWaitingPlaces Places{};
		std::atomic<double> Swept = 0; // when this server last had the old ones forgotten
		std::atomic<void (*)(bool)> Telling{nullptr};
	};

	// The one of this server.
	FLoginSlowdown& Slowdown();
} // namespace Strata::Core::Auth
