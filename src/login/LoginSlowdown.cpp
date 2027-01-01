// Strata: the slowdown after wrong passwords (LoginSlowdown.h).
#include "login/LoginSlowdown.h"
#include "Strata/Sdk.h"
#include "basics/Addresses.h"
#include "basics/Crypto.h"
#include "basics/KeptToTheEnd.h"
#include "basics/WorkMeasure.h"
#include "login/AuthParts.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Strata::Core::Auth
{
	namespace
	{
		constexpr double SweepEvery = 60;

		void RealSleep(double Seconds)
		{
			std::this_thread::sleep_for(std::chrono::duration<double>(Seconds));
		}

		// Does something with the wrong passwords kept, in a short transaction of its own: what was counted stays, whatever
		// becomes of the login it was for.
		void WithCounted(const std::function<void(IStore&)>& Work)
		{
			const FWorkMeasure Own; // not a part of the request, which may have used up its time by now: a wrong password counts all the same
			const FSystem System;
			Work(Owner(System.Env.Raw())->Store());
			System.Env.Commit();
		}

		// What an attempt is counted under, each as a SHA-256: what it is an attempt at; and, but for a known browser's, its network, and the site of an IPv6 one.
		std::vector<FWrongKey> KeysOf(const std::string& Key, st_id Known, const std::string& Network, const std::string& From)
		{
			std::vector<FWrongKey> Out;
			Out.push_back({.Key = Crypto::Sha256Hex(Key)});
			const auto AddPlace = [&Out](const std::string& Place, double Share)
			{ Out.push_back({.Key = Crypto::Sha256Hex("network\n" + Place), .PerSecond = Share / LongestWait, .Most = 2 * MostWrongFromOne * Share}); };
			if (Known == 0)
			{
				AddPlace(Network, 1);
				if (Network.ends_with("/64"))
				{
					AddPlace(SiteOfAddress(From), SiteShare);
				}
			}
			return Out;
		}

		// How long an attempt that arrives now waits for the `Wrong` passwords left of its network or site.
		double WaitForPlace(const FWrongKey& Place, double Wrong) noexcept
		{
			return std::min((Wrong + 1 - (Place.Most / 2)) / Place.PerSecond, LongestWait);
		}
	} // namespace

	bool FWaitingPlaces::Take(st_id Known, const std::string& Network)
	{
		const bool bKnown = Known != 0;
		const std::scoped_lock<std::mutex> Lock(Mutex);
		// Looked up without being added: one turned away leaves nothing behind (S13).
		const auto HeldIn = [](const auto& Holders, const auto& Holder)
		{
			const auto Found = Holders.find(Holder);
			return Found == Holders.end() ? 0 : Found->second;
		};
		int& Waiting = bKnown ? WaitingKnown : WaitingOthers;
		if (Waiting >= MostWaiting || (bKnown ? HeldIn(WaitingOfKnown, Known) : HeldIn(WaitingFrom, Network)) >= MostWaitingEach)
		{
			return false;
		}
		++(bKnown ? WaitingOfKnown[Known] : WaitingFrom[Network]); // first, as memory may run out here: nothing is counted then
		++Waiting;
		return true;
	}

	void FWaitingPlaces::GiveBack(st_id Known, const std::string& Network)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		--(Known != 0 ? WaitingKnown : WaitingOthers);
		const auto LessOne = [](auto& Waiters, const auto& Who)
		{
			const auto Found = Waiters.find(Who);
			if (Found != Waiters.end() && --Found->second == 0) // untested (without the second): none waiting counts as one that is not in the list
			{
				Waiters.erase(Found);
			}
		};
		Known != 0 ? LessOne(WaitingOfKnown, Known) : LessOne(WaitingFrom, Network);
	}

	size_t FWaitingPlaces::Holders()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return WaitingOfKnown.size() + WaitingFrom.size();
	}

	FLoginSlowdown::FLoginSlowdown(std::function<double()> NowFunction, std::function<void(double)> SleepFunction)
		: Now(std::move(NowFunction)), Sleep(SleepFunction ? std::move(SleepFunction) : RealSleep)
	{
	}

	// The attempts on a key under way here, which this thread uses until it says Leave: they are kept for no longer than that.
	FLoginSlowdown::FAttempts& FLoginSlowdown::Enter(const std::string& Key)
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		FAttempts& Tried = Attempts[Key];
		++Tried.Users;
		return Tried;
	}

	void FLoginSlowdown::Leave(const std::string& Key)
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		if (const auto Found = Attempts.find(Key); --Found->second.Users == 0)
		{
			Attempts.erase(Found);
		}
	}

	// The moment it is, in seconds: by the database's clock, which is one for all its servers.
	double FLoginSlowdown::ReadClock(IStore& Store)
	{
		std::function<double()> Own;
		{
			std::scoped_lock<std::mutex> const Lock(Mutex);
			Own = Now;
		}
		return Own ? Own() : NumberCutTo<double>(Store.ClockMicros()) / 1e6;
	}

	// An attempt arrives: how long it has to `Wait`, in the place taken for it, for what was tried before it at any server, and
	// for the others that are inside here. False: there is no place. What it waits for its network is not counted to the login:
	// the next one there, from elsewhere, does not wait for that.
	// review: Counting is held while the database is asked, so that no attempt that ends meanwhile is missed: whoever arrives at
	// the same key waits for that, and nobody at another
	bool FLoginSlowdown::Arrive(FAttempts& Tried, FSender& Who, double& Wait)
	{
		std::scoped_lock<std::mutex> const Lock(Tried.Counting);
		double At = 0;
		std::vector<FWrongKept> Kept;
		WithCounted([&](IStore& Store)
		{
			At = ReadClock(Store);
			Kept = Store.LoadWrongPasswords(Who.Keys); // access: the login's own counting: nobody is shown any of it
		});
		const auto LeftOf = [&](size_t Index)
		{
			Who.Keys.at(Index).At = At;
			return WrongLeft(Who.Keys.at(Index), Kept.at(Index));
		};
		const double Before = LeftOf(0) + Tried.Inside;
		const double Last = std::max(Tried.Last, std::min(Kept.front().At, At)); // never ahead, should the database's clock have been put back
		const double Start = (Before > 0) ? std::max(At, Last + std::min(std::ldexp(1.0, NumberCutTo<int>(std::min(Before, 11.0)) - 1), LongestWait)) : At;
		Wait = Start - At;
		for (size_t Index = 1; Index < Kept.size(); ++Index)
		{
			Wait = std::max(Wait, WaitForPlace(Who.Keys.at(Index), LeftOf(Index)));
		}
		if (Wait > 0 && !Places.Take(Who.Known, Who.Network))
		{
			return false;
		}
		Tried.Last = Start;
		Who.Keys.front().At = Start;
		++Tried.Inside;
		return true;
	}

	// Waits `Wait` seconds in the place taken for it, and gives the place back.
	void FLoginSlowdown::WaitOut(double Wait, const FSender& Who)
	{
		const auto Tell = Telling.load();
		if (Tell != nullptr) // untested (always so): only a server lets people log in, and it says this when it starts
		{
			Tell(true);
		}
		Sleep(Wait);
		if (Tell != nullptr) // untested (always so): only a server lets people log in, and it says this when it starts
		{
			Tell(false);
		}
		Places.GiveBack(Who.Known, Who.Network);
	}

	// An attempt is over: it no longer waits inside, and its outcome is counted. A right one forgets the failures before it at
	// every server, and stays right when that goes wrong.
	void FLoginSlowdown::CountAttempt(FAttempts& Tried, EOutcome Outcome, FSender& Who)
	{
		std::scoped_lock<std::mutex> const Lock(Tried.Counting);
		--Tried.Inside; // also when it cannot be counted: it is over
		if (Outcome == EOutcome::Wrong)
		{
			CountWrong(Who);
		}
		if (Outcome == EOutcome::Right)
		{
			WithoutThrowing("the wrong passwords before a right one were not forgotten", [&Who]
			{ WithCounted([&Who](IStore& Store)
			  { Store.ForgetWrongPasswords(Who.Keys.front().Key); }); });
		}
	}

	// A wrong password counts for what it was tried at from when that attempt could start, as the next one waits from there, and
	// for its network from now on. Once a minute those that are too old to count are forgotten.
	void FLoginSlowdown::CountWrong(FSender& Who)
	{
		double At = 0;
		WithCounted([&](IStore& Store)
		{
			At = ReadClock(Store);
			for (size_t Index = 1; Index < Who.Keys.size(); ++Index)
			{
				Who.Keys.at(Index).At = At;
			}
			Store.CountWrongPasswords(Who.Keys);
		});
		if (std::abs(At - Swept) > SweepEvery) // untested (> as >=): the very second does not matter
		{
			Swept = At;
			WithoutThrowing("old wrong passwords were not forgotten", [At]
			{ WithCounted([At](IStore& Store)
			  { Store.ForgetWrongPasswords(At - WrongPasswordsLast); }); });
		}
	}

	std::optional<EOutcome> FLoginSlowdown::Check(const std::string& Key, st_id Known, const std::string& From, const std::function<EOutcome()>& CheckPassword)
	{
		const std::string Network = NetworkOfAddress(From); // addresses of one computer, or one network, count together
		FSender Who{.Known = Known, .Network = Network, .Keys = KeysOf(Key, Known, Network, From)};
		const auto Leaves = [this, &Key](const FAttempts* /*Tried*/) noexcept
		{ WithoutThrowing("an attempt to log in was not taken off the list", [&]
		  { Leave(Key); }); };
		const std::unique_ptr<FAttempts, decltype(Leaves)> Tried(&Enter(Key), Leaves);
		double Wait = 0;
		if (!Arrive(*Tried, Who, Wait))
		{
			return std::nullopt;
		}
		if (Wait > 0)
		{
			WaitOut(Wait, Who);
		}
		EOutcome Outcome = EOutcome::Wrong;
		try
		{
			std::scoped_lock<std::mutex> const Turn(Tried->Turns);
			Outcome = CheckPassword();
		}
		catch (...) // the hash could not run, or the database failed under it: that is what is told
		{
			WithoutThrowing("a password that could not be checked was not counted", [&]
			{ CountAttempt(*Tried, EOutcome::Wrong, Who); }); // as one that was wrong
			throw;
		}
		CountAttempt(*Tried, Outcome, Who);
		return Outcome;
	}

	void FLoginSlowdown::TellOfWaits(void (*Tell)(bool)) noexcept
	{
		Telling = Tell;
	}

	void FLoginSlowdown::SetClock(std::function<double()> NowFunction, std::function<void(double)> SleepFunction)
	{
		{
			std::scoped_lock<std::mutex> const Lock(Mutex);
			Now = std::move(NowFunction);
			Sleep = SleepFunction ? std::move(SleepFunction) : RealSleep;
		}
		Swept = 0;
		WithCounted([](IStore& Store)
		{ Store.ForgetWrongPasswords(std::numeric_limits<double>::max()); });
	}

	size_t FLoginSlowdown::HoldersOfPlaces()
	{
		return Places.Holders();
	}

	size_t FLoginSlowdown::KeysUnderWay()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return Attempts.size();
	}

	FLoginSlowdown& Slowdown()
	{
		static TKeptToTheEnd<FLoginSlowdown> const One;
		return *One; // who waits, and functions of the tests' that are taken back
	}
} // namespace Strata::Core::Auth
