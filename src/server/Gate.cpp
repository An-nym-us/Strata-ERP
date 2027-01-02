// The gate requests go through, so that a change of the apps can be alone (Gate.h).
#include "server/Gate.h"
#include "basics/KeptToTheEnd.h"
#include "basics/WithoutThrowing.h"
#include "server/ServerReply.h"

#include <chrono>
#include <mutex>
#include <optional>

namespace Strata::Server
{

	void FGate::Enter()
	{
		std::unique_lock<std::mutex> Lock(Mutex);
		Moved.wait(Lock, [this]
		{ return !bAlone; });
		++Inside;
	}

	void FGate::Leave()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		--Inside;
		Moved.notify_all();
	}

	bool FGate::Alone(std::optional<std::chrono::milliseconds> AtMost)
	{
		const auto Until = std::chrono::steady_clock::now() + AtMost.value_or(std::chrono::milliseconds(Patience));
		std::unique_lock<std::mutex> Lock(Mutex);
		if (!Moved.wait_until(Lock, Until, [this]
		{ return !bAlone; })) // untested (always so): two changes get this far together only when they pass the gate in the same instant
		{
			return false; // untested: as above
		}
		bAlone = true;
		if (Moved.wait_until(Lock, Until, [this]
		{ return Inside == 0; }))
		{
			return true;
		}
		bAlone = false;
		Moved.notify_all();
		return false;
	}

	void FGate::Open()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		bAlone = false;
		Moved.notify_all();
	}

	bool FGate::IsTaken()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		return bAlone;
	}

	void FGate::SetPatience(int Milliseconds) noexcept
	{
		Patience = Milliseconds;
	}

	FGate& Gate() noexcept
	{
		static Core::TKeptToTheEnd<FGate> const One; // a request may still be on its way out when the program ends
		return *One;
	}

	thread_local bool FInside::bHere = false;

	FInside::FInside(FGate& InThrough)
		: Through(InThrough)
	{
		Through.Enter();
		bHere = true;
	}

	FInside::~FInside()
	{
		bHere = false;
		Core::WithoutThrowing("leaving the gate", [this]
		{ Through.Leave(); });
	}

	void FInside::WaitOutside(bool bAway)
	{
		if (!bHere)
		{
			return;
		}
		if (bAway)
		{
			Gate().Leave();
		}
		else
		{
			Gate().Enter();
		}
	}

	FInside::FAway::FAway()
		: bWasHere(bHere)
	{
		WaitOutside(true);
		bHere = false; // who waits outside meanwhile, as a login does, is not taken out once more
	}

	FInside::FAway::~FAway()
	{
		bHere = bWasHere;
		Core::WithoutThrowing("coming in through the gate again", []
		{ WaitOutside(false); });
	}

	FAlone::FAlone(FGate& InWithin, std::optional<std::chrono::milliseconds> AtMost)
		: Within(InWithin)
	{
		if (!Within.Alone(AtMost))
		{
			RefuseRequest(503, "the server is busy with work that takes long, or somebody else is changing the apps: try again in a moment");
		}
	}

	FAlone::~FAlone()
	{
		Core::WithoutThrowing("opening the gate again", [this]
		{ Within.Open(); });
	}

	void SetGatePatience(int Milliseconds) noexcept
	{
		Gate().SetPatience(Milliseconds);
	}

	bool IsChangeWaiting()
	{
		return Gate().IsTaken();
	}

} // namespace Strata::Server
