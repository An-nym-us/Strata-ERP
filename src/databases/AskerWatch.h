// Requests the front door passes on, watched for a browser that goes away before its answer is there (646). The thread that
// passes one on waits inside the HTTP library until the server behind answers, so another one looks: it closes the
// connection of a request nobody waits for any more, and the server behind sees that as it would see the browser go
// (Server::HasAskerGone): what waits for a turn there leaves the line, and a long answer stops between two pieces.
#pragma once

#include <condition_variable>
#include <functional>
#include <list>
#include <mutex>
#include <thread>

namespace Strata::Databases
{
	// One request being watched.
	struct FWatched
	{
		std::function<bool()> HasGone; // whether its asker went away (Server::AskerOfThisThread)
		std::function<void()> GiveUp;  // breaks off what it waits for; called again at each look until the watch ends
	};

	// review: neither function is called any more once the FAskerWatch of a request has gone: after that its thread writes the
	// answer to the very connection HasGone looks at, and the connection GiveUp closes may be another request's.
	class FAskerWatches
	{
	public:
		FAskerWatches() = default;
		~FAskerWatches();
		FAskerWatches(const FAskerWatches&) = delete;
		FAskerWatches& operator=(const FAskerWatches&) = delete;
		FAskerWatches(FAskerWatches&&) = delete;
		FAskerWatches& operator=(FAskerWatches&&) = delete;

	private:
		friend class FAskerWatch;
		using FPlace = std::list<FWatched>::iterator;

		FPlace Add(FWatched One);
		void Remove(FPlace Place) noexcept;
		void Look(); // the thread's work: asks after each now and then, and sleeps while there are none

		std::mutex Mutex{}; // of all below, and held while a request is asked after
		std::condition_variable Changed{};
		std::list<FWatched> Watched{};
		bool bEnds = false;
		std::thread Thread{}; // started with the first request
	};

	// A request watched for as long as this lives; one without an asker to look at (HasGone is empty) is not.
	class FAskerWatch
	{
	public:
		FAskerWatch(FAskerWatches& InWatches, FWatched One);
		~FAskerWatch();
		FAskerWatch(const FAskerWatch&) = delete;
		FAskerWatch& operator=(const FAskerWatch&) = delete;
		FAskerWatch(FAskerWatch&&) = delete;
		FAskerWatch& operator=(FAskerWatch&&) = delete;

		// Ends the watch, and says whether the asker had gone.
		bool End() noexcept;

	private:
		FAskerWatches& Watches;
		std::list<FWatched>::iterator Place{};
		bool bWatched = false;
		bool bGone = false; // kept by the thread that looks, with the lock held
	};
} // namespace Strata::Databases
