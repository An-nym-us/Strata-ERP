// What the server has to do with background jobs: the threads that run them, and requests that are kept to be
// carried out as one (a big import).
#pragma once
#include "server/ServerRequest.h"
#include "swarm/Swarm.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Strata::Server
{

	// The threads that run background jobs, from when this is made until it goes: one that plans what is scheduled and
	// says that the running jobs live, and `Workers` that run them. Jobs that are not done when it goes start over later.
	class FJobThreads
	{
	public:
		// `Hourly`: what else is to be done once an hour.
		FJobThreads(int EverySeconds, int Workers, std::function<void()> Hourly);
		~FJobThreads();
		FJobThreads(const FJobThreads&) = delete;
		FJobThreads& operator=(const FJobThreads&) = delete;
		FJobThreads(FJobThreads&&) = delete;
		FJobThreads& operator=(FJobThreads&&) = delete;
		// For tests: how long the server lets pass between two rounds of the hourly work, in place of an hour.
		static void SetHourlyWorkAfter(int64_t Seconds) noexcept;
		// For tests: how long a worker with nothing to do waits before it looks again unasked, in place of five seconds. A
		// test that sets it long sees whether the worker is told (315).
		static void SetLookAgainAfter(int64_t Seconds) noexcept;
		// For tests: what the thread that says the running jobs live does before it says so, to have it meet a trouble.
		using FWork = void (*)();
		static void SetBeforeEachBeat(FWork Work) noexcept;

	private:
		// Waits; true: it is time to stop. `bOver` is what says so, bStop or bJobsEnded: both are changed with the lock held alone.
		bool Pause(std::chrono::milliseconds Rest, const bool& bOver);
		// A thread of its own, until `bOver`: after a trouble its work begins anew.
		std::thread Begin(const char* Doing, const bool& bOver, std::function<void()> Work);
		// Waits for a thread that was told to stop.
		static void End(std::thread& Thread) noexcept;
		// Says of the jobs that run that they live, until the last has ended. Its thread shares nothing slow: jobs whose server stays
		// silent are taken over (problem 293).
		void KeepJobsAlive();
		void Plan(int EverySeconds, const std::function<void()>& Hourly);
		void Work(bool bListens);

		std::mutex Mutex{};
		std::condition_variable Stopped{};
		bool bStop = false;      // no more is planned, and no job is begun
		bool bJobsEnded = false; // nor does any run
		Core::FSwarm Swarm{};    // the planning thread's alone, until that has ended
		std::thread Planner{}, Beating{};
		std::vector<std::thread> Working{};
	};

	// Has a request run as a background job, under a name that says to people what is done: {"job": id}. `Path`: what
	// the request is, "/import" or "/export".
	FJson KeepForLater(const FRequest& ClientRequest, FModelClass* Model, const char* Path, const std::string& Name, const FJson& In);

	// Takes up a change of apps that another server of the database made (Host::FollowStoredApps) behind the shut gate, so
	// that no request reads the classes, routes and app tables while they change (479). When nothing changed it waits for no
	// request. While this server cannot take the change up (another build, a library it has not got, requests at work that do
	// not end in the gate's patience) it is left behind (Core::IsLeftBehind): whoever asks is told to come again, and no job
	// is begun (531). Why is a problem said once, until it is another; each look tries again. True when the next look is
	// better soon: a server is changing the apps now, or requests were still at work.
	bool FollowOtherServers(std::string& Problems);
	// The same for work that met classes that are not the database's any more, and holds nothing now: takes them up, or waits
	// for whoever does, so that the work can be done again (Core::DoWithCurrentClasses). Throws "come again" (503) where that
	// is not possible: nobody is answered with the older ones.
	void TakeUpClasses();

	// Runs one thing the server does by itself, and tells what went wrong with it. Done once more where it met other classes
	// and had saved nothing.
	void TryJob(const std::function<void(std::string&)>& Job);
	// The same for work with the database's records, which goes on beside the requests (FInside), and is left for later while
	// this server runs other apps than the database has (Core::IsLeftBehind).
	void TryJobInside(const std::function<void(std::string&)>& Job);

} // namespace Strata::Server
