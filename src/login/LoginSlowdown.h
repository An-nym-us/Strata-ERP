// Strata: the slowdown after wrong passwords. Every wrong one makes the next attempt at that login, or in that browser, wait
// longer; the right one is never refused, only answered late. Many from one network, whatever logins they were for, make the
// next from there wait too, but for browsers somebody logged in from before. It is kept in memory and forgets a quarter of an hour later.
// With Redis, the servers of one database tell each other of the failures they saw (RedisBridge.h).
#pragma once
#include "basics/WithoutThrowing.h"

#include <Strata/Abi.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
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
	// From how many logins and browsers, or networks, with failures on, the slowdown looks for those whose quarter
	// of an hour is over and forgets them. None is forgotten before that.
	inline constexpr size_t MostKeys = 10000;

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

	// The wrong passwords given at browsers nobody logged in from before, by where they came from: one password tried on every
	// login is as many guesses as many tried on one (486). Whoever uses it holds the slowdown's lock.
	// review: a right password from there forgets nothing, or somebody with a login of their own would wipe out their guesses
	// with it; and people at new browsers behind one address wait for each other's wrong ones, those at known browsers never.
	// Those that arrive at the same moment are not counted yet: how many that can be is the password line's share of a network.
	class FGuessesByNetwork
	{
	public:
		// What an attempt from this address is counted under: its network, and the site of an IPv6 one. Nothing for a known browser's.
		static std::vector<std::string> PlacesOf(st_id Known, const std::string& From);
		// How long an attempt that arrives now waits: LongestWait at the most.
		[[nodiscard]] double WaitOf(const std::vector<std::string>& Places, double At) const;
		void CountWrong(const std::vector<std::string>& Places, double At);
		// Forgets all; from `Most` networks on those that are over are looked for.
		void Clear(size_t Most) noexcept;
		[[nodiscard]] size_t Num() const noexcept
		{
			return ByPlace.size();
		}

	private:
		struct FCame
		{
			double Wrong = 0; // as many as were not worked off at the moment At
			double At = 0;
		};
		static double WrongNow(const std::pair<const std::string, FCame>& Place, double At) noexcept;

		std::unordered_map<std::string, FCame> ByPlace{};
		size_t MostPlaces = MostKeys;
		double Swept = 0;
	};

	class FLoginSlowdown
	{
	public:
		// The clock it reads, in seconds, and how it waits.
		FLoginSlowdown(std::function<double()> NowFunction, std::function<void(double)> SleepFunction);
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
		// whatever logins (FGuessesByNetwork); that wait delays nobody else at the login. `Known`: whose it is, when they are logged in or were in this browser; else 0.
		// `From`: the address it came from.
		std::optional<EOutcome> Check(const std::string& Key, st_id Known, const std::string& From, const std::function<EOutcome()>& CheckPassword);
		// `Tell` is called with true before an attempt sleeps out its delay, and with false after it: the server lets
		// changes to the apps go ahead meanwhile. No environment is open then.
		void TellOfWaits(void (*Tell)(bool)) noexcept;
		// From now on every wrong or right attempt here is told by `Tell` to the other servers of this database: the key's
		// SHA-256, never the key, and whether it was right. Empty: told to none.
		void TellOthersBy(std::function<void(const std::string& KeyHash, bool bRight)> Tell);
		// Another server says an attempt at the key whose SHA-256 is `KeyHash` was wrong, or right. Its failures count here
		// apart from this server's own, and a right one there forgets only those: a wrong word from Redis can make attempts
		// here wait longer, never shorter. A key not seen here yet is taken only while there is room.
		void HearFromAnother(const std::string& KeyHash, bool bRight);

		// For tests: the clock the slowdown reads (seconds), how it waits and how many keys it keeps.
		// Empty functions put the real ones back. Also forgets every failure counted so far.
		void SetClock(std::function<double()> NowFunction, std::function<void(double)> SleepFunction, size_t Most = MostKeys);
		// For tests: how many logins and browsers it keeps failures of now.
		size_t SlowedKeys();
		// For tests: how many networks and sites it keeps wrong passwords of now.
		size_t SlowedNetworks();
		// For tests: how many people and addresses hold places to wait in now.
		size_t HoldersOfPlaces();

	private:
		// What was tried for one key.
		struct FAttempts
		{
			FAttempts() = default;
			FAttempts(const FAttempts&) = delete;
			FAttempts& operator=(const FAttempts&) = delete;
			FAttempts(FAttempts&&) = delete;
			FAttempts& operator=(FAttempts&&) = delete;
			~FAttempts() = default;

			int Failures = 0;
			int Elsewhere = 0;  // failures other servers told of
			int Inside = 0;     // attempts that arrived and are not answered yet
			double Last = 0;    // the moment the last attempt to arrive could start
			std::mutex Turns{}; // attempts on one key are checked one at a time
		};

		// Who makes an attempt.
		struct FSender
		{
			st_id Known;
			std::string Network;             // holds the places to wait in
			std::vector<std::string> Places; // wrong passwords are counted under
		};

		std::shared_ptr<FAttempts> AttemptsFor(const std::string& Key, double At);
		std::shared_ptr<FAttempts> Arrive(const std::string& Key, const FSender& Who, double& Wait);
		void WaitOut(double Wait, const FSender& Who);
		void CountAttempt(const std::string& Key, FAttempts& Tried, EOutcome Outcome, const FSender& Who);
		void ForgetIfIdle(const std::string& Key, const FAttempts& Tried) noexcept; // nothing is left to remember of it

		std::mutex Mutex{}; // of all below but Telling
		std::unordered_map<std::string, std::shared_ptr<FAttempts>> Attempts{};
		FGuessesByNetwork Networks{};
		FWaitingPlaces Places{};
		std::function<double()> Now;
		std::function<void(double)> Sleep;
		size_t KeysBeforeSweep = MostKeys;
		double Swept = 0; // when the table was last read through for what is over
		std::atomic<void (*)(bool)> Telling{nullptr};
		std::mutex OthersMutex{}; // of TellOthers
		std::function<void(const std::string&, bool)> TellOthers{};
	};

	// The one of this server.
	FLoginSlowdown& Slowdown();
} // namespace Strata::Core::Auth
