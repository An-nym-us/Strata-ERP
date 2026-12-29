// Strata: the slowdown after wrong passwords (LoginSlowdown.h).
#include "login/LoginSlowdown.h"
#include "Strata/Sdk.h"
#include "basics/Addresses.h"
#include "basics/Crypto.h"
#include "basics/KeptToTheEnd.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <functional>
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
		constexpr double ForgetAfter = 15.0 * 60;
		constexpr double SweepEvery = 60;

		double RealNow() noexcept
		{
			return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}
		void RealSleep(double Seconds)
		{
			std::this_thread::sleep_for(std::chrono::duration<double>(Seconds));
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

	namespace
	{
		double ShareOf(const std::string& Place) noexcept
		{
			return Place.ends_with("/48") ? SiteShare : 1;
		}
	} // namespace

	std::vector<std::string> FGuessesByNetwork::PlacesOf(st_id Known, const std::string& From)
	{
		std::vector<std::string> Out;
		if (Known != 0)
		{
			return Out;
		}
		Out.push_back(NetworkOfAddress(From));
		if (Out.front().ends_with("/64"))
		{
			Out.push_back(SiteOfAddress(From));
		}
		return Out;
	}

	// How many wrong ones of a place are not worked off by now.
	double FGuessesByNetwork::WrongNow(const std::pair<const std::string, FCame>& Place, double At) noexcept
	{
		return std::max(0.0, Place.second.Wrong - ((At - Place.second.At) * ShareOf(Place.first) / LongestWait));
	}

	double FGuessesByNetwork::WaitOf(const std::vector<std::string>& Places, double At) const
	{
		double Wait = 0;
		for (const std::string& Place : Places)
		{
			if (const auto Found = ByPlace.find(Place); Found != ByPlace.end())
			{
				const double TooMany = WrongNow(*Found, At) + 1 - (MostWrongFromOne * ShareOf(Place));
				Wait = std::max(Wait, TooMany * LongestWait / ShareOf(Place));
			}
		}
		return std::min(Wait, LongestWait);
	}

	void FGuessesByNetwork::CountWrong(const std::vector<std::string>& Places, double At)
	{
		if (ByPlace.size() >= MostPlaces && At - Swept > SweepEvery) // untested (> as >=): the very second does not matter
		{
			Swept = At;
			std::erase_if(ByPlace, [At](const auto& Place) noexcept
			{ return WrongNow(Place, At) <= 0; });
		}
		for (const std::string& Place : Places)
		{
			auto& Came = *ByPlace.try_emplace(Place).first;
			Came.second = {.Wrong = std::min(WrongNow(Came, At) + 1, 2 * MostWrongFromOne * ShareOf(Place)), .At = At};
		}
	}

	void FGuessesByNetwork::Clear(size_t Most) noexcept
	{
		ByPlace.clear();
		MostPlaces = Most;
		Swept = 0;
	}

	FLoginSlowdown::FLoginSlowdown(std::function<double()> NowFunction, std::function<void(double)> SleepFunction)
		: Now(std::move(NowFunction)), Sleep(std::move(SleepFunction))
	{
	}

	// What has been tried for `Key` so far. The caller holds Mutex. Failures are never dropped
	// while their quarter of an hour runs, however many other logins are tried meanwhile: once
	// the table holds KeysBeforeSweep it is read through, a minute apart at the least, and what is
	// over goes. A key stays only while there is something to remember of it (CountAttempt): an
	// attempt that ran no hash (busy, gone) or was right leaves nothing behind. What can be in it
	// at once is so bounded by how many wrong passwords the server can check in a quarter of an
	// hour, those waiting their turn, and what other servers tell (HearFromAnother).
	std::shared_ptr<FLoginSlowdown::FAttempts> FLoginSlowdown::AttemptsFor(const std::string& Key, double At)
	{
		if (!Attempts.contains(Key) && Attempts.size() >= KeysBeforeSweep && At - Swept > SweepEvery) // untested (without "Attempts.size() >= KeysBeforeSweep"; > as >=): reading the table through sooner only takes longer
		{
			Swept = At;
			// Never one that is being checked: it arrived a moment ago.
			std::erase_if(Attempts, [At](const auto& Entry) noexcept
			{
				return At - Entry.second->Last > ForgetAfter; // untested (> as >=): the very second it is over does not matter
			});
		}
		std::shared_ptr<FAttempts>& Tried = Attempts[Key];
		if (!Tried)
		{
			Tried = std::make_shared<FAttempts>();
		}
		return Tried;
	}

	// An attempt arrives: what was tried before it, itself counted among it, and how long it has to `Wait` in the place
	// taken for it. Nothing: there is no place. What it waits for its network is not counted to the login: the next one there,
	// from elsewhere, does not wait for that.
	std::shared_ptr<FLoginSlowdown::FAttempts> FLoginSlowdown::Arrive(const std::string& Key, const FSender& Who, double& Wait)
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		const double At = Now();
		std::shared_ptr<FAttempts> Tried = AttemptsFor(Key, At);
		if (At - Tried->Last > ForgetAfter)
		{
			Tried->Failures = Tried->Elsewhere = 0;
		}
		const int Before = Tried->Failures + Tried->Elsewhere + Tried->Inside;
		const double Start = (Before != 0) ? std::max(At, Tried->Last + std::min(std::ldexp(1.0, std::clamp(Before, 1, 11) - 1), LongestWait)) : At;
		Wait = std::max(Start - At, Networks.WaitOf(Who.Places, At));
		if (Wait > 0 && !Places.Take(Who.Known, Who.Network))
		{
			ForgetIfIdle(Key, *Tried);
			Tried = nullptr;
			return Tried;
		}
		Tried->Last = Start;
		++Tried->Inside;
		return Tried;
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

	// An attempt on `Key` is over: it no longer waits inside, and its outcome is counted. A
	// right one forgets the failures before it, here and those other servers told of. When
	// nothing is left to remember the key goes, whatever the outcome: else a stranger whose
	// attempts never reach the hash would grow the table for a quarter of an hour each.
	void FLoginSlowdown::CountAttempt(const std::string& Key, FAttempts& Tried, EOutcome Outcome, const FSender& Who)
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		const bool bOk = Outcome == EOutcome::Right;
		--Tried.Inside;
		Tried.Failures = bOk ? 0 : Tried.Failures + (Outcome == EOutcome::Wrong ? 1 : 0);
		Tried.Elsewhere = bOk ? 0 : Tried.Elsewhere; // the owner is in: what others said of the key is over as well
		if (Outcome == EOutcome::Wrong)
		{
			Networks.CountWrong(Who.Places, Now());
		}
		ForgetIfIdle(Key, Tried);
	}

	void FLoginSlowdown::ForgetIfIdle(const std::string& Key, const FAttempts& Tried) noexcept
	{
		if ((Tried.Failures == 0) && (Tried.Elsewhere == 0) && (Tried.Inside == 0)) // untested (without "!Tried.Inside"): needs an attempt to end while another on the key still waits its turn
		{
			Attempts.erase(Key);
		}
	}

	std::optional<EOutcome> FLoginSlowdown::Check(const std::string& GivenKey, st_id Known, const std::string& From, const std::function<EOutcome()>& CheckPassword)
	{
		const std::string Key = Crypto::Sha256Hex(GivenKey); // as the other servers are told of it
		double Wait = 0;
		const FSender Who{.Known = Known, .Network = NetworkOfAddress(From), .Places = FGuessesByNetwork::PlacesOf(Known, From)}; // addresses of one computer, or one network, count together
		const std::shared_ptr<FAttempts> Tried = Arrive(Key, Who, Wait);
		if (!Tried)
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
		catch (...) // the hash could not run, or the database failed under it
		{
			CountAttempt(Key, *Tried, EOutcome::Wrong, Who); // a check that could not be made counts as one that failed
			throw;
		}
		CountAttempt(Key, *Tried, Outcome, Who);
		if (Outcome != EOutcome::Half)
		{
			std::function<void(const std::string&, bool)> Tell;
			{
				std::scoped_lock<std::mutex> const Lock(OthersMutex);
				Tell = TellOthers;
			}
			if (Tell)
			{
				Tell(Key, Outcome == EOutcome::Right);
			}
		}
		return Outcome;
	}

	void FLoginSlowdown::TellOthersBy(std::function<void(const std::string& KeyHash, bool bRight)> Tell)
	{
		std::scoped_lock<std::mutex> const Lock(OthersMutex);
		TellOthers = std::move(Tell);
	}

	void FLoginSlowdown::HearFromAnother(const std::string& KeyHash, bool bRight)
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		// Room for twice what a sweep waits for: past that, what others say of keys new here is let go (a lost message)
		if (!Attempts.contains(KeyHash) && (bRight || Attempts.size() >= 2 * KeysBeforeSweep))
		{
			return;
		}
		const double At = Now();
		const std::shared_ptr<FAttempts> Tried = AttemptsFor(KeyHash, At);
		if (At - Tried->Last > ForgetAfter)
		{
			Tried->Failures = Tried->Elsewhere = 0;
		}
		if (bRight)
		{
			Tried->Elsewhere = 0;
			if ((Tried->Failures == 0) && (Tried->Inside == 0))
			{
				Attempts.erase(KeyHash);
			}
			return;
		}
		++Tried->Elsewhere;
		Tried->Last = std::max(Tried->Last, At); // the next one here waits from the failure there
	}

	void FLoginSlowdown::TellOfWaits(void (*Tell)(bool)) noexcept
	{
		Telling = Tell;
	}

	void FLoginSlowdown::SetClock(std::function<double()> NowFunction, std::function<void(double)> SleepFunction, size_t Most)
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		Now = NowFunction ? std::move(NowFunction) : RealNow;
		Sleep = SleepFunction ? std::move(SleepFunction) : RealSleep;
		KeysBeforeSweep = Most;
		Swept = 0;
		Attempts.clear();
		Networks.Clear(Most);
	}

	size_t FLoginSlowdown::SlowedKeys()
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		return Attempts.size();
	}

	size_t FLoginSlowdown::SlowedNetworks()
	{
		std::scoped_lock<std::mutex> const Lock(Mutex);
		return Networks.Num();
	}

	size_t FLoginSlowdown::HoldersOfPlaces()
	{
		return Places.Holders();
	}

	FLoginSlowdown& Slowdown()
	{
		static TKeptToTheEnd<FLoginSlowdown> const One(RealNow, RealSleep);
		return *One; // counts of wrong tries
	}
} // namespace Strata::Core::Auth
