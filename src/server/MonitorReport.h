// What this server tells the monitor hub beside Strata (monitor/), every 10 seconds when strata.conf names one: how many
// requests it answered and how fast, by route, and the load of its computer. Never what a request asked or answered:
// a route names its kind (GET /api/models/res.partner/search_read), never a record, a file or a value.
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace Strata::Server
{
	// Where reports go: monitor_url, monitor_key, monitor_name and monitor_ca_file in strata.conf. Off without an address.
	struct FMonitorPlace
	{
		std::string Address;     // https://, or http:// to this computer only
		std::string Key;         // the hub's key for this server, from its [server:<name>] key_file
		std::string Name;        // what the hub calls this server; empty: the computer's name
		std::string TrustedFile; // a PEM file with who signed the hub's certificate; empty: the system's
		std::string Database;    // behind the front door, the database this server answers: it reports as <name>.<database>

		bool IsOn() const
		{
			return !Address.empty();
		}
	};

	// `Place` for the server of one database behind the front door; empty `Database`: as it is.
	inline FMonitorPlace WithDatabase(FMonitorPlace Place, const std::string& Database)
	{
		Place.Database = Database;
		return Place;
	}

	// The scheme, host and port of a monitor_url, lowercased, and its path; empty for one that is not https:// (or
	// http:// to localhost, 127.0.0.1 or [::1]), or that holds anything but a plain address.
	struct FMonitorAddress
	{
		std::string Origin, Path;
	};
	FMonitorAddress SplitMonitorAddress(const std::string& Address);

	// What a request is counted under: its method and the kind of thing asked, without a record, a file or a value in it.
	std::string RouteOf(const std::string& Method, const std::string& Path);

	// Notes the start of a request on this thread, then that it was answered with `Status`. httplib answers a request on
	// one thread from start to end.
	void NoteRequestBegun();
	// Makes the counts before a server answers anything. They are kept in a static, and statics end in the reverse order
	// of their making: made first, they outlive a server that is itself kept in a static, whose threads still note what
	// they answer while the program ends (what the fuzzer found, 2026-12-18).
	void PrepareRequestCounts();
	void NoteRequestAnswered(const std::string& Method, const std::string& Path, int Status);

	// What the database of this server says for a report: the logins open, the background jobs, and its connections.
	struct FMonitorFacts
	{
		int64_t SessionsOpen = 0;
		int64_t JobsWaiting = 0, JobsRunning = 0, JobsFailed = 0;
		int64_t ConnectionsOpen = 0, ConnectionsWaiting = 0; // to PostgreSQL; none with storage kept in memory
		std::vector<float> TakeTimes;                        // milliseconds each request waited for a connection
	};
	// Read now, as the system; none while no database is open or it cannot be read.
	std::optional<FMonitorFacts> ReadMonitorFacts();

	// The report of what was counted since the last one (format 1, monitor/src/report.mjs), which counting starts over from.
	std::string TakeMonitorReport(const FMonitorPlace& Place, std::chrono::system_clock::time_point Started, const std::string& Folder,
	                              const std::optional<FMonitorFacts>& Facts = std::nullopt);

	// Sends a report every 10 seconds while it lives. A hub that cannot be reached is said once, and again once it can.
	class FMonitorSender
	{
	public:
		// `ReadFacts`: what the database says, asked before each report; none: the report holds none of it.
		FMonitorSender(const FMonitorPlace& Place, const std::string& Folder, std::function<std::optional<FMonitorFacts>()> ReadFacts = {},
		               std::chrono::milliseconds Every = std::chrono::seconds(10));
		~FMonitorSender();
		FMonitorSender(const FMonitorSender&) = delete;
		FMonitorSender& operator=(const FMonitorSender&) = delete;

	private:
		FMonitorPlace Place;
		std::string Folder; // whose disk is reported
		std::function<std::optional<FMonitorFacts>()> ReadFacts;
		std::chrono::system_clock::time_point Started;
		std::chrono::milliseconds Every; // between two reports
		std::mutex Lock;
		std::condition_variable Wakes;
		bool bStopping = false;
		std::thread Sending;

		void SendUntilStopped();
	};
} // namespace Strata::Server
