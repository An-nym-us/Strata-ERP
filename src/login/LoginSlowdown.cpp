// Strata: the slowdown after wrong passwords (LoginSlowdown.h).
#include "login/LoginSlowdown.h"
#include "basics/Addresses.h"
#include "basics/Crypto.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

namespace Strata::Core::Auth
{
	namespace
	{
		constexpr double ForgetAfter = 15 * 60;
		constexpr double SweepEvery = 60;

		double RealNow()
		{
			return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}
		void RealSleep(double Seconds)
		{
			std::this_thread::sleep_for(std::chrono::duration<double>(Seconds));
		}
	} // namespace

	FLoginSlowdown::FLoginSlowdown()
		: Now(RealNow), Sleep(RealSleep)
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
			std::erase_if(Attempts, [At](const auto& Entry)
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
	// taken for it. Nothing: there is no place.
	std::shared_ptr<FLoginSlowdown::FAttempts> FLoginSlowdown::Arrive(const std::string& Key, st_id Known, const std::string& From, double& Wait)
	{
		const bool bKnown = Known != 0;
		std::lock_guard Lock(Mutex);
		const double At = Now();
		std::shared_ptr<FAttempts> Tried = AttemptsFor(Key, At);
		if (At - Tried->Last > ForgetAfter)
		{
			Tried->Failures = Tried->Elsewhere = 0;
		}
		const int Before = Tried->Failures + Tried->Elsewhere + Tried->Inside;
		const double Start = Before ? std::max(At, Tried->Last + std::min(std::ldexp(1.0, std::min(Before - 1, 10)), LongestWait)) : At;
		Wait = Start - At;
		if (Wait > 0)
		{
			// Looked up without being added: one turned away leaves nothing behind (S13).
			const auto HeldIn = [](const auto& Holders, const auto& Holder)
			{
				const auto Found = Holders.find(Holder);
				return Found == Holders.end() ? 0 : Found->second;
			};
			if (Waiting[bKnown] >= MostWaiting || (bKnown ? HeldIn(WaitingOfKnown, Known) : HeldIn(WaitingFrom, From)) >= MostWaitingEach)
			{
				return nullptr;
			}
			++Waiting[bKnown];
			++(bKnown ? WaitingOfKnown[Known] : WaitingFrom[From]);
		}
		Tried->Last = Start;
		++Tried->Inside;
		return Tried;
	}

	// Waits `Wait` seconds in the place taken for it, and gives the place back.
	void FLoginSlowdown::WaitOut(double Wait, st_id Known, const std::string& From)
	{
		const auto Tell = Telling.load();
		if (Tell) // untested (always so): only a server lets people log in, and it says this when it starts
		{
			Tell(true);
		}
		Sleep(Wait);
		if (Tell) // untested (always so): only a server lets people log in, and it says this when it starts
		{
			Tell(false);
		}
		std::lock_guard Lock(Mutex);
		--Waiting[Known != 0];
		if (Known != 0 && --WaitingOfKnown[Known] == 0)
		{
			// untested: none waiting counts as one that is not in the list
			WaitingOfKnown.erase(Known);
		}
		else if (Known == 0 && --WaitingFrom[From] == 0)
		{
			// untested: none waiting counts as one that is not in the list
			WaitingFrom.erase(From);
		}
	}

	// An attempt on `Key` is over: it no longer waits inside, and its outcome is counted. A
	// right one forgets the failures before it, here and those other servers told of. When
	// nothing is left to remember the key goes, whatever the outcome: else a stranger whose
	// attempts never reach the hash would grow the table for a quarter of an hour each.
	void FLoginSlowdown::CountAttempt(const std::string& Key, FAttempts& Tried, EOutcome Outcome)
	{
		std::lock_guard Lock(Mutex);
		const bool bOk = Outcome == EOutcome::Right;
		--Tried.Inside;
		Tried.Failures = bOk ? 0 : Tried.Failures + (Outcome == EOutcome::Wrong ? 1 : 0);
		Tried.Elsewhere = bOk ? 0 : Tried.Elsewhere;              // the owner is in: what others said of the key is over as well
		if (!Tried.Failures && !Tried.Elsewhere && !Tried.Inside) // untested (without "!Tried.Inside"): needs an attempt to end while another on the key still waits its turn
		{
			Attempts.erase(Key);
		}
	}

	std::optional<EOutcome> FLoginSlowdown::Check(const std::string& GivenKey, st_id Known, const std::string& From, const std::function<EOutcome()>& CheckPassword)
	{
		const std::string Key = Crypto::Sha256Hex(GivenKey); // as the other servers are told of it
		double Wait = 0;
		const std::string Network = NetworkOfAddress(From); // addresses of one computer, or one network, hold its places together
		const std::shared_ptr<FAttempts> Tried = Arrive(Key, Known, Network, Wait);
		if (!Tried)
		{
			return std::nullopt;
		}
		if (Wait > 0)
		{
			WaitOut(Wait, Known, Network);
		}
		EOutcome Outcome = EOutcome::Wrong;
		try
		{
			std::lock_guard Turn(Tried->Turns);
			Outcome = CheckPassword();
		}
		catch (...) // the hash could not run, or the database failed under it
		{
			CountAttempt(Key, *Tried, EOutcome::Wrong); // a check that could not be made counts as one that failed
			throw;
		}
		CountAttempt(Key, *Tried, Outcome);
		if (Outcome != EOutcome::Half)
		{
			std::function<void(const std::string&, bool)> Tell;
			{
				std::lock_guard Lock(OthersMutex);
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
		std::lock_guard Lock(OthersMutex);
		TellOthers = std::move(Tell);
	}

	void FLoginSlowdown::HearFromAnother(const std::string& KeyHash, bool bRight)
	{
		std::lock_guard Lock(Mutex);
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
			if (!Tried->Failures && !Tried->Inside)
			{
				Attempts.erase(KeyHash);
			}
			return;
		}
		++Tried->Elsewhere;
		Tried->Last = std::max(Tried->Last, At); // the next one here waits from the failure there
	}

	void FLoginSlowdown::TellOfWaits(void (*Tell)(bool))
	{
		Telling = Tell;
	}

	void FLoginSlowdown::SetClock(std::function<double()> NowFunction, std::function<void(double)> SleepFunction, size_t Most)
	{
		std::lock_guard Lock(Mutex);
		Now = NowFunction ? std::move(NowFunction) : RealNow;
		Sleep = SleepFunction ? std::move(SleepFunction) : RealSleep;
		KeysBeforeSweep = Most;
		Swept = 0;
		Attempts.clear();
	}

	size_t FLoginSlowdown::SlowedKeys()
	{
		std::lock_guard Lock(Mutex);
		return Attempts.size();
	}

	size_t FLoginSlowdown::HoldersOfPlaces()
	{
		std::lock_guard Lock(Mutex);
		return WaitingOfKnown.size() + WaitingFrom.size();
	}

	FLoginSlowdown& Slowdown()
	{
		static FLoginSlowdown One;
		return One;
	}
} // namespace Strata::Core::Auth
