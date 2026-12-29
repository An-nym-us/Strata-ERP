// Strata: the line logins wait in for the password hash. Argon2id takes a core for a tenth of a second or more, and Crypto
// lets only Argon2idAtOnce runs go at once; a crowd of logins used to wait for them inside Crypto, holding every thread
// of the server and an open transaction each, and the hash went on for askers who had long gone (problem 430). Here an
// attempt waits with nothing open, in the order it came, one whose asker goes away leaves the line without its password
// being checked, and when the line is full one more is told at once that the server is busy: a crowd of logins cannot
// hold every thread. Half the places are kept for people at browsers they logged in from before, and one address or one
// person holds a quarter at the most: strangers who fill theirs do not keep anybody out at their own browser.
#pragma once

#include <Strata/Abi.h>

#include "basics/Crypto.h"
#include "basics/WithoutThrowing.h"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>

namespace Strata::Core::Auth
{
	// How many logins may wait for the hash at once, those hashing apart; the next one is answered "busy". Each waits
	// at most this many hashes divided by Argon2idAtOnce, a second or two.
	inline constexpr size_t MostInLine = size_t{4} * Crypto::Argon2idAtOnce;
	// Of the places to wait in, how many are kept for people at browsers they logged in from before (FWaiter::Known):
	// everybody else together holds the others at the most.
	inline constexpr size_t KeptForKnown = MostInLine / 2;
	// And how many are kept for everybody else: people with accounts of their own cannot take every place either.
	inline constexpr size_t KeptForStrangers = MostInLine / 4;
	// How many places one person at known browsers, or one network of everybody else (NetworkOfAddress: an IPv4 address,
	// or the /64 of an IPv6 one), holds at the most: an office behind one address still has several at once, and one
	// computer cannot fill what strangers may hold. Two networks can, and so can visitors behind one proxy (ROADMAP 371).
	inline constexpr size_t MostInLineEach = MostInLine / 4;

	// How many hash at once, how many may wait, how many of those places are kept for each kind, and how many one person or
	// network holds.
	struct FLineSize
	{
		int Turns = Crypto::Argon2idAtOnce;
		size_t Places = MostInLine;
		size_t ForKnown = KeptForKnown;
		size_t ForStrangers = KeptForStrangers;
		size_t Each = MostInLineEach;
	};

	// Who waits for the hash: a person at a browser they logged in from before, or anybody else, by the address they came
	// from. A person whose own places are taken waits as anybody from their network would.
	struct FWaiter
	{
		st_id Known = 0;
		std::string From = {};
	};

	// What came of waiting for the hash.
	enum class ETurn : uint8_t
	{
		Mine, // the hash may run now
		Full, // no place: the line, the places of a kind, or those of this person and network are taken
		Gone, // the asker went away meanwhile
	};

	class FPasswordLine
	{
	public:
		FPasswordLine() = default;
		FPasswordLine(const FPasswordLine&) = delete;
		FPasswordLine& operator=(const FPasswordLine&) = delete;
		FPasswordLine(FPasswordLine&&) = delete;
		FPasswordLine& operator=(FPasswordLine&&) = delete;
		~FPasswordLine() = default;

		// Waits for a turn at the hash, after those that came before, in a place for `Who`. `HasGone`, when given, is asked
		// now and then while it waits, never while the line is held, and once more with the turn in hand: one whose asker
		// went by then, waiting here or sleeping out a delay before, is not checked. Whatever way Take ends, by an
		// exception too, it leaves no place taken, and a turn only when it gives Mine.
		ETurn Take(const FWaiter& Who, const std::function<bool()>& HasGone);
		// Gives back a turn that was Mine.
		void Give();
		// For tests: the line's size (FLineSize); the default is the one it starts with.
		void SetSize(const FLineSize& InSize = {});
		// For tests: how many wait now, those hashing apart.
		size_t WaitingNow();
		// For tests: how many people and networks hold places now.
		size_t HoldersOfPlaces();
		// For tests: how many left the line because their asker went, since the last call, which starts the count again.
		uint64_t LeftUnchecked();

	private:
		class FPlace; // a place taken in the line (PasswordLine.cpp)

		ETurn WaitInLine(const FWaiter& Who, const std::function<bool()>& HasGone);
		[[nodiscard]] bool HasPlaceFor(const std::string& Holder, bool bKnown) const;

		std::mutex Mutex{}; // of all below
		std::condition_variable Moved{};
		std::deque<uint64_t> Line{};          // the tickets of those waiting, the first come first
		std::map<std::string, size_t> Held{}; // the places taken, by person ("person\n<id>") and by network ("network\n<it>")
		size_t Strangers = 0;                 // the places taken as somebody not known
		uint64_t LastTicket = 0, Left = 0;
		int Hashing = 0;
		FLineSize Size{};
	};

	// The one of this process.
	FPasswordLine& PasswordLine();

	// A turn at the hash for as long as this lives, when it got one.
	class FPasswordTurn
	{
	public:
		FPasswordTurn(const FWaiter& Who, const std::function<bool()>& HasGone)
			: Got(PasswordLine().Take(Who, HasGone))
		{
		}
		~FPasswordTurn()
		{
			if (Got == ETurn::Mine)
			{
				WithoutThrowing("a turn at the password hash was not given back", []
				{ PasswordLine().Give(); });
			}
		}
		FPasswordTurn(const FPasswordTurn&) = delete;
		FPasswordTurn& operator=(const FPasswordTurn&) = delete;
		FPasswordTurn(FPasswordTurn&&) = delete;
		FPasswordTurn& operator=(FPasswordTurn&&) = delete;
		const ETurn Got;
	};
} // namespace Strata::Core::Auth
