// Strata: the line logins wait in for the password hash (PasswordLine.h).
#include "login/PasswordLine.h"

#include "basics/Addresses.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>

namespace Strata::Core::Auth
{
	namespace
	{
		// How often one waiting asks whether its asker is still there: a moment, against the hashes it waits for.
		constexpr std::chrono::milliseconds AskEvery{100};

		// The line let go of for as long as this lives, and held again however it ends.
		class FLetGo
		{
		public:
			explicit FLetGo(std::unique_lock<std::mutex>& InLock)
				: Lock(InLock)
			{
				Lock.unlock();
			}
			~FLetGo()
			{
				Lock.lock();
			}
			FLetGo(const FLetGo&) = delete;
			FLetGo& operator=(const FLetGo&) = delete;

		private:
			std::unique_lock<std::mutex>& Lock;
		};
	} // namespace

	// A place taken in the line, given back on every way out of WaitInLine, by an exception too: a ticket left behind
	// would stand first for ever and hold up every login after it. Made and ended with the line held (Lock).
	class FPasswordLine::FPlace
	{
	public:
		FPlace(FPasswordLine& InOf, std::string InHolder, bool bInKnown)
			: Of(InOf), Holder(std::move(InHolder)), bKnown(bInKnown), Ticket(++Of.LastTicket)
		{
			Of.Line.push_back(Ticket); // memory may run out here, before anything is changed, or in the count below:
			try
			{
				++Of.Held[Holder];
			}
			catch (...)
			{
				Of.Line.pop_back(); // untested: memory running out cannot be brought about in a test
				throw;              // untested: as above
			}
			Of.Strangers += bKnown ? 0 : 1;
		}
		~FPlace()
		{
			std::erase(Of.Line, Ticket);
			if (--Of.Held[Holder] == 0)
			{
				Of.Held.erase(Holder);
			}
			Of.Strangers -= bKnown ? 0 : 1;
			Of.Moved.notify_all(); // the next one may be first now, or have a turn, or a place
		}
		FPlace(const FPlace&) = delete;
		FPlace& operator=(const FPlace&) = delete;

	private:
		FPasswordLine& Of;
		const std::string Holder;
		const bool bKnown;

	public:
		const uint64_t Ticket;
	};

	bool FPasswordLine::HasPlaceFor(const std::string& Holder, bool bKnown) const
	{
		const auto Found = Held.find(Holder);
		const size_t Holds = Found == Held.end() ? 0 : Found->second;
		const size_t OfTheirKind = bKnown ? Line.size() - Strangers : Strangers;
		const size_t KeptFromThem = bKnown ? Size.ForStrangers : Size.ForKnown;
		const size_t MostOfTheirKind = Size.Places > KeptFromThem ? Size.Places - KeptFromThem : 0;
		return Line.size() < Size.Places && Holds < Size.Each && OfTheirKind < MostOfTheirKind;
	}

	// Waits in a place of the line until a turn is free and nobody who came before waits, its asker asked now and then.
	ETurn FPasswordLine::WaitInLine(std::unique_lock<std::mutex>& Lock, const FWaiter& Who, const std::function<bool()>& HasGone)
	{
		const std::string Person = "person\n" + std::to_string(Who.Known);
		// Somebody known whose own places, or those of known people, are taken: one of anybody's, from where they are, may not be.
		const bool bKnown = Who.Known != 0 && HasPlaceFor(Person, true);
		std::string Holder = bKnown ? Person : "network\n" + NetworkOfAddress(Who.From);
		if (!HasPlaceFor(Holder, bKnown))
		{
			return ETurn::Full;
		}
		const FPlace Place(*this, std::move(Holder), bKnown);
		const auto MyTurn = [&]
		{ return Line.front() == Place.Ticket && Hashing < Size.Turns; };
		if (!HasGone)
		{
			Moved.wait(Lock, MyTurn);
		}
		while (!Moved.wait_for(Lock, AskEvery, MyTurn))
		{
			bool bGone = false;
			{
				const FLetGo Meanwhile(Lock); // looking at the connection takes a moment: the others go on meanwhile
				bGone = HasGone();
			}
			if (bGone)
			{
				++Left;
				return ETurn::Gone;
			}
		}
		++Hashing;
		return ETurn::Mine;
	}

	ETurn FPasswordLine::Take(const FWaiter& Who, const std::function<bool()>& HasGone)
	{
		{
			std::unique_lock Lock(Mutex);
			// untested (never so): an empty line with a turn free gives it at once in WaitInLine as well
			if (Line.empty() && Hashing < Size.Turns)
			{
				++Hashing;
			}
			else if (const ETurn Got = WaitInLine(Lock, Who, HasGone); Got != ETurn::Mine)
			{
				return Got;
			}
		}
		bool bGone = false;
		try
		{
			bGone = HasGone && HasGone(); // the asker may have gone while it slept out a delay, or as the turn came
		}
		catch (...)
		{
			Give();
			throw;
		}
		if (bGone)
		{
			Give();
			const std::lock_guard Lock(Mutex);
			++Left;
			return ETurn::Gone;
		}
		return ETurn::Mine;
	}

	void FPasswordLine::Give()
	{
		const std::lock_guard Lock(Mutex);
		--Hashing;
		Moved.notify_all();
	}

	void FPasswordLine::SetSize(const FLineSize& InSize)
	{
		const std::lock_guard Lock(Mutex);
		Size = InSize;
		Moved.notify_all();
	}

	size_t FPasswordLine::WaitingNow()
	{
		const std::lock_guard Lock(Mutex);
		return Line.size();
	}

	size_t FPasswordLine::HoldersOfPlaces()
	{
		const std::lock_guard Lock(Mutex);
		return Held.size();
	}

	uint64_t FPasswordLine::LeftUnchecked()
	{
		const std::lock_guard Lock(Mutex);
		return std::exchange(Left, 0);
	}

	FPasswordLine& PasswordLine()
	{
		static FPasswordLine One;
		return One;
	}
} // namespace Strata::Core::Auth
