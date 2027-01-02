// Strata: the slowdown after wrong passwords (LoginSlowdown.h).
#include "login/LoginSlowdown.h"
#include "Strata/Sdk.h"
#include "basics/Addresses.h"
#include "basics/Crypto.h"
#include "basics/KeptToTheEnd.h"
#include "basics/WorkMeasure.h"
#include "login/AuthParts.h"
#include "records/Environment.h"
#include "records/SavedWork.h"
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
		// An attempt is answered within moments of when it may start: one that is under way so many seconds after that was made at a
		// server that is gone, and nobody waits for it any more.
		constexpr double AttemptsLast = 120;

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
			Owner(System.Env.Raw())->Transaction.GoOnWithAnyClasses(); // no class has any of it, and it counts whatever another server changed
			Work(Owner(System.Env.Raw())->Store());
			System.Env.Commit();
		}

		// An attempt is over that was not wrong. What came of it stands also when that cannot be written: then it counts as under way
		// until its time is over. `Key`: what it was an attempt at, and when it might start.
		void EndAttempt(const FWrongKey& Key, bool bForget) noexcept
		{
			WithoutThrowing("an attempt to log in that is over still counts as under way", [&]
			{ WithCounted([&](IStore& Store)
			  { Store.EndAttempt(Key.Key, Key.At, bForget); }); });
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

	// An attempt arrives: how long it has to `Wait`, in the `Place` taken for it, for what was tried before it and for the others
	// under way, at any server. False: there is no place, and nothing is kept of it. What it waits for its network is not counted
	// to the login: the next one there, from elsewhere, does not wait for that.
	// review: what stands under the key is held before the clock is read, so that whoever arrives there next, at whichever server,
	// comes later and finds this one; nobody at another key waits for that
	bool FLoginSlowdown::Arrive(FSender& Who, double& Wait, std::optional<FHeldPlace>& Place)
	{
		const FWorkMeasure Own; // as in WithCounted
		const FSystem System;
		Owner(System.Env.Raw())->Transaction.GoOnWithAnyClasses(); // as there
		IStore& Store = Owner(System.Env.Raw())->Store();
		FWrongKey& Login = Who.Keys.front();
		Store.HoldWrongPasswords(Login.Key);
		const double At = ReadClock(Store);
		std::vector<FWrongKept> Kept = Store.LoadWrongPasswords(Who.Keys); // access: the login's own counting: nobody is shown any of it
		const auto LeftOf = [&](size_t Index)
		{
			Who.Keys.at(Index).At = At;
			return WrongLeft(Who.Keys.at(Index), Kept.at(Index));
		};
		std::vector<double>& UnderWay = Kept.front().UnderWay;
		std::erase_if(UnderWay, [At](double Starts) noexcept
		{ return At - Starts > AttemptsLast; });
		const auto Others = static_cast<double>(UnderWay.size());
		const double Before = LeftOf(0) + Others;
		// The last wrong one, or the last attempt there was, whatever became of it. Never ahead, should the database's clock have been
		// put back, or no further than those under way wait one behind the other.
		const double Last = std::max(std::min(Kept.front().At, At), std::min(Kept.front().Starts, At + (Others * LongestWait)));
		const double Start = (Before > 0) ? std::max(At, Last + std::min(std::ldexp(1.0, NumberCutTo<int>(std::min(Before, 11.0)) - 1), LongestWait)) : At;
		Wait = Start - At;
		for (size_t Index = 1; Index < Kept.size(); ++Index)
		{
			Wait = std::max(Wait, WaitForPlace(Who.Keys.at(Index), LeftOf(Index)));
		}
		if (Wait > 0 && !Place.emplace(Places, Who.Known, Who.Network).bMine)
		{
			return false; // the transaction is taken back
		}
		Login.At = Start;
		UnderWay.push_back(Start);
		Store.NoteAttempts(Login.Key, UnderWay, Start);
		System.Env.Commit();
		return true;
	}

	// Waits `Wait` seconds, in the place taken for it.
	void FLoginSlowdown::WaitOut(double Wait)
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
	}

	// An attempt is over: it is no longer under way, and its outcome is counted. A right one where the person is known forgets the
	// failures before it at every server, and stays right when that goes wrong. Anywhere else strangers are counted under the same
	// key: theirs stay, and nobody learns from a wait that ends that somebody logged in there. A wrong one that cannot be counted
	// stays under way until its time is over: so the next one waits for it all the same.
	void FLoginSlowdown::CountAttempt(EOutcome Outcome, FSender& Who)
	{
		if (Outcome == EOutcome::Wrong)
		{
			CountWrong(Who);
			return;
		}
		EndAttempt(Who.Keys.front(), Outcome == EOutcome::Right && Who.Known != 0);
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
		std::optional<FHeldPlace> Place;
		if (!Arrive(Who, Wait, Place))
		{
			return std::nullopt;
		}
		if (Wait > 0)
		{
			WaitOut(Wait);
		}
		Place.reset();
		EOutcome Outcome = EOutcome::Wrong;
		try
		{
			std::scoped_lock<std::mutex> const Turn(Tried->Turns);
			Outcome = CheckPassword();
		}
		catch (...) // the hash could not run, or the database failed under it: that is what is told
		{
			// review: where the classes are others the same attempt is made once more as a whole, and counts then; nobody was told anything of this one
			const EOutcome Counted = FWholeWork::IsWithOtherClasses() ? EOutcome::Half : EOutcome::Wrong;
			WithoutThrowing("a password that could not be checked was not counted", [&]
			{ CountAttempt(Counted, Who); }); // as one that was wrong
			throw;
		}
		CountAttempt(Outcome, Who);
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
