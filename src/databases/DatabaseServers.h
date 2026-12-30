// The servers of many databases, a process for each (ROADMAP.md, "Several databases and servers"): started, kept running, and
// asked what a request wants to know. None of this reads a record.
#pragma once

#include "Strata/Server.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Databases
{

	// The line a database's server prints once it can be asked, with its port after it.
	inline constexpr const char* ReadyLine = "strata is ready behind its front door on port ";
	// That line in full: the port, and a proof that it comes from who was given the door's `Secret`. Other lines of the
	// server may hold what a user typed; only this one moves where the door sends requests.
	std::string ReadyLineFor(const std::string& Secret, int Port);

	// The line that tells a database's server at work how many MB it may hold from now on, and what such a line says; none for
	// any other line.
	std::string MemoryLineFor(int Megabytes);
	std::optional<int> MemoryIn(std::string_view Line);

	struct FServersSetup
	{
		std::filesystem::path Program{};                                              // strata itself
		std::function<std::vector<std::string>(const std::string& Database)> Words{}; // what it is started with
		int PatienceSeconds = 30;                                                     // how long a request waits for a server that is starting
		// Asked each time there are more databases or fewer: how many MB the server of each may hold when there are so many.
		// The front door takes its own share then. None: the servers are told nothing.
		std::function<int(size_t Databases)> ShareMemory = {};
	};

	class FAskerWatches;

	// The server of one database.
	class FDatabaseServer
	{
	public:
		FDatabaseServer(const FServersSetup& Setup, std::string Database, std::shared_ptr<FAskerWatches> Asked);
		~FDatabaseServer(); // stops it
		FDatabaseServer(const FDatabaseServer&) = delete;
		FDatabaseServer& operator=(const FDatabaseServer&) = delete;
		FDatabaseServer(FDatabaseServer&&) = delete;
		FDatabaseServer& operator=(FDatabaseServer&&) = delete;

		// Starts it unless it runs. One that just failed is left for a few seconds.
		void KeepRunning();
		// Stops it, and answers everybody with `Why` until Resume().
		void Pause(const std::string& Why);
		void Resume();
		// Tells it, if it runs, how many MB it may hold from now on; one started later is told with its words.
		void TellMemory(int Megabytes);
		// "ready", "working" while it is being opened or is paused, "broken" when it cannot be opened.
		[[nodiscard]] const char* State() const;
		// Passes a request on and gives its answer, starting the server when it has to. 503 while it cannot be asked. `More`: what the
		// two servers say to each other beside the request's own headers (Server::Behind).
		Server::FReply Ask(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In, const Server::FHeaders& More = {});

	private:
		struct FImpl;
		std::unique_ptr<FImpl> Impl;
	};

	// Those of all databases. `Find` says which there are now; it is asked again at most every few seconds.
	class FDatabaseServers
	{
	public:
		FDatabaseServers(FServersSetup Setup, std::function<std::vector<std::string>()> Find);
		~FDatabaseServers();
		FDatabaseServers(const FDatabaseServers&) = delete;
		FDatabaseServers& operator=(const FDatabaseServers&) = delete;
		FDatabaseServers(FDatabaseServers&&) = delete;
		FDatabaseServers& operator=(FDatabaseServers&&) = delete;

		// The server of the database called this; none when there is no such database.
		std::shared_ptr<FDatabaseServer> Of(const std::string& Name);
		// Looks which databases there are now, starts the servers of new ones and of those that stopped, and lets go of the others.
		void Refresh();
		std::vector<std::string> Names();
		// What State() says of one of them; "broken" when there is none.
		const char* StateOf(const std::string& Name);

		// While one of these lives, nobody reaches the database and no server of it runs: everybody is told `Why`.
		class FPause
		{
		public:
			FPause(FDatabaseServers& AllServers, const std::string& Name, const std::string& Why);
			~FPause();
			FPause(const FPause&) = delete;
			FPause& operator=(const FPause&) = delete;
			FPause(FPause&&) = delete;
			FPause& operator=(FPause&&) = delete;
			// It is not to run again: the database is gone.
			void StayPaused() noexcept
			{
				Server = nullptr;
			}

		private:
			std::shared_ptr<FDatabaseServer> Server;
		};

	private:
		// Keeps the servers of the databases there are now, with new ones for those that had none, and gives them; puts the others into `Gone`.
		std::vector<std::shared_ptr<FDatabaseServer>> KeepThese(const std::vector<std::string>& There, std::vector<std::shared_ptr<FDatabaseServer>>& Gone);

		const FServersSetup Setup;
		const std::function<std::vector<std::string>()> Find;
		std::mutex Mutex{}, Looking{};
		const std::shared_ptr<FAskerWatches> Asked; // the requests passed on to them now; ends with the last of them
		std::map<std::string, std::shared_ptr<FDatabaseServer>> Servers{};
		std::chrono::steady_clock::time_point Looked{};
		size_t SharedAmong = 0; // how many databases there were when the memory was shared out last
	};

} // namespace Strata::Databases
