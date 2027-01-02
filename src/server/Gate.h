// Requests run side by side. Installing, upgrading or removing an app changes tables and classes
// under all of them, so it runs alone: it waits until those that are being answered are done, and
// the ones that come meanwhile wait at the gate for it. Nobody is turned away or logged out.
#pragma once
#include "Strata/Server.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>

namespace Strata::Server
{

	class FGate
	{
	public:
		FGate() = default;
		FGate(const FGate&) = delete;
		FGate& operator=(const FGate&) = delete;
		FGate(FGate&&) = delete;
		FGate& operator=(FGate&&) = delete;
		~FGate() = default;

		void Enter();
		void Leave();
		// False when the others are not done in time (SetPatience): a long job, or somebody else who is changing the apps.
		// With `AtMost` they have that long, whatever the patience is. Who waited at the gate meanwhile goes in at once then.
		bool Alone(std::optional<std::chrono::milliseconds> AtMost = {});
		// Whoever was alone is done: the others come in again.
		void Open();
		// Whether somebody is alone inside, or waits to be.
		bool IsTaken();
		void SetPatience(int Milliseconds) noexcept;

	private:
		std::mutex Mutex{};
		std::condition_variable Moved{};
		int Inside = 0;
		bool bAlone = false;
		std::atomic<int> Patience{GatePatience}; // milliseconds
	};

	// The one of this server.
	FGate& Gate() noexcept;

	// Work that goes on beside other work: a request, a scheduled job.
	class FInside
	{
	public:
		explicit FInside(FGate& InThrough);
		~FInside();
		FInside(const FInside&) = delete;
		FInside& operator=(const FInside&) = delete;
		FInside(FInside&&) = delete;
		FInside& operator=(FInside&&) = delete;

		// An attempt to log in that sleeps out its delay is not inside meanwhile: a stranger who guesses passwords
		// would keep the apps from being changed, and everyone behind that change waiting.
		static void WaitOutside(bool bAway);

		// Takes this thread outside for as long as it lives, if it is inside: work in the middle of a request or a job that is to
		// be alone (FAlone) leaves before that and is inside again after it, on every way out. What was asked before may be
		// others' by then: nothing of it is used afterwards.
		class FAway
		{
		public:
			FAway();
			~FAway();
			FAway(const FAway&) = delete;
			FAway& operator=(const FAway&) = delete;
			FAway(FAway&&) = delete;
			FAway& operator=(FAway&&) = delete;

		private:
			const bool bWasHere;
		};

	private:
		FGate& Through;
		static thread_local bool bHere; // this thread is inside
	};

	// A change of the apps, alone for as long as this lives. Making one refuses the request when the others are not done in time.
	class FAlone
	{
	public:
		explicit FAlone(FGate& InWithin, std::optional<std::chrono::milliseconds> AtMost = {});
		~FAlone();
		FAlone(const FAlone&) = delete;
		FAlone& operator=(const FAlone&) = delete;
		FAlone(FAlone&&) = delete;
		FAlone& operator=(FAlone&&) = delete;

	private:
		FGate& Within;
	};

} // namespace Strata::Server
