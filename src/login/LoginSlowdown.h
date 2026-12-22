// Strata: the slowdown after wrong passwords. Every wrong one makes the next attempt at that login, or in that browser, wait
// longer; the right one is never refused, only answered late. It is kept in memory and forgets a quarter of an hour later.
// With Redis, the servers of one database tell each other of the failures they saw (RedisBridge.h).
#pragma once
#include <Strata/Abi.h>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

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
	// From how many logins and browsers with failures on, the slowdown looks for those whose quarter
	// of an hour is over and forgets them. None is forgotten before that.
	inline constexpr size_t MostKeys = 10000;

	// What came of an attempt. Half: the password was right and the code is still to come; that is
	// no failure, and no reason to forget the ones before it either.
	enum class EOutcome
	{
		Wrong,
		Half,
		Right,
	};

	class FLoginSlowdown
	{
	public:
		FLoginSlowdown();
		// Runs one password check for `Key` after the delay earned by its earlier failures and by
		// the attempts that arrived before this one and are not answered yet: guesses sent together
		// wait one behind the other, as if each of the others had failed. The delay is fixed when
		// the attempt arrives, so what comes in after it cannot make it longer: someone guessing at
		// a login cannot keep its owner out. From one network they hold two of the places for browsers not known at the most;
		// from many they can fill them, and an owner at a new browser is then told to try again a moment later. Nothing: too many attempts were already waiting, and
		// the check did not run. `Known`: whose it is, when they are logged in or were in this browser; else 0.
		// `From`: the address it came from.
		std::optional<EOutcome> Check(const std::string& Key, st_id Known, const std::string& From, const std::function<EOutcome()>& CheckPassword);
		// `Tell` is called with true before an attempt sleeps out its delay, and with false after it: the server lets
		// changes to the apps go ahead meanwhile. No environment is open then.
		void TellOfWaits(void (*Tell)(bool));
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
		// For tests: how many people and addresses hold places to wait in now.
		size_t HoldersOfPlaces();

	private:
		// What was tried for one key.
		struct FAttempts
		{
			int Failures = 0;
			int Elsewhere = 0; // failures other servers told of
			int Inside = 0;    // attempts that arrived and are not answered yet
			double Last = 0;   // the moment the last attempt to arrive could start
			std::mutex Turns;  // attempts on one key are checked one at a time
		};

		std::shared_ptr<FAttempts> AttemptsFor(const std::string& Key, double At);
		std::shared_ptr<FAttempts> Arrive(const std::string& Key, st_id Known, const std::string& From, double& Wait);
		void WaitOut(double Wait, st_id Known, const std::string& From);
		void CountAttempt(const std::string& Key, FAttempts& Tried, EOutcome Outcome);

		std::mutex Mutex; // of all below but Telling
		std::unordered_map<std::string, std::shared_ptr<FAttempts>> Attempts;
		int Waiting[2] = {0, 0};                // others, known browsers
		std::map<st_id, int> WaitingOfKnown;    // the known ones, by person
		std::map<std::string, int> WaitingFrom; // the others, by network (NetworkOfAddress)
		std::function<double()> Now;
		std::function<void(double)> Sleep;
		size_t KeysBeforeSweep = MostKeys;
		double Swept = 0; // when the table was last read through for what is over
		std::atomic<void (*)(bool)> Telling{nullptr};
		std::mutex OthersMutex; // of TellOthers
		std::function<void(const std::string&, bool)> TellOthers;
	};

	// The one of this server.
	FLoginSlowdown& Slowdown();
} // namespace Strata::Core::Auth
