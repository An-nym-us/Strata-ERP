// Counting requests for the monitor hub, the report made of it, and the thread that sends it (MonitorReport.h).
#include <httplib.h>

#include "server/MonitorReport.h"
#include "server/CheckedClient.h"
#include "server/Certificate.h"
#include "server/Gate.h"
#include "login/AuthParts.h"
#include "mounting/Runtime.h"
#include "storage/PostgresConnection.h"
#include "basics/OutsideJson.h"
#include "basics/Text.h"
#include "basics/Values.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <vector>

#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <Windows.h>
#endif

namespace Strata::Server
{
	namespace
	{
		using FJson = nlohmann::ordered_json;
		using FClock = std::chrono::steady_clock;

		constexpr size_t MostRoutes = 500;    // more kinds of request than this are counted as "other"
		constexpr size_t MostTimes = 4096;    // times kept for one route between two reports; more are counted, not timed
		constexpr size_t RoutesReported = 50; // the busiest, as many as the hub takes (monitor/src/report.mjs)

		struct FRouteCount
		{
			int64_t Count = 0;
			std::vector<float> Milliseconds;
		};

		// What was counted since the last report.
		struct FCounted
		{
			std::mutex Lock;
			int64_t Count = 0, Errors4xx = 0, Errors5xx = 0;
			std::map<std::string, FRouteCount> Routes;
		};

		FCounted& Counted()
		{
			static FCounted Out;
			return Out;
		}

		thread_local FClock::time_point RequestBegun{};

		// One part of an address path, when it is a plain word of small letters and `_`, or with `bModelName` a model's
		// name, which also has digits and dots. A file's name, a number or a value is never one: it has a dot, a digit,
		// a capital or a `-`.
		bool IsPlainWord(const std::string& Part, size_t Longest, bool bModelName = false)
		{
			static const std::regex Word("[a-z_]+"), Model("[a-z][a-z0-9_]*(\\.[a-z0-9_]+)*");
			return !Part.empty() && Part.size() <= Longest && std::regex_match(Part, bModelName ? Model : Word);
		}

		// The time below which `Share` of the times are, from sorted times.
		double TimeAt(const std::vector<float>& Sorted, double Share)
		{
			const size_t At = static_cast<size_t>(std::ceil(Share * static_cast<double>(Sorted.size())));
			return Sorted.empty() ? 0.0 : static_cast<double>(Sorted[std::min(Sorted.size(), std::max<size_t>(At, 1)) - 1]);
		}

		// The computer's load: CPU in use since the last look (0 at the first), memory and the disk of `Folder`.
		FJson HostLoad(const std::string& Folder)
		{
			static std::mutex Lock;
			static uint64_t LastIdle = 0, LastAll = 0;
			uint64_t Idle = 0, All = 0, MemoryTotal = 0, MemoryFree = 0;
#ifdef _WIN32
			FILETIME IdleTime, KernelTime, UserTime; // the kernel's time holds the idle time
			const auto Ticks = [](const FILETIME& Time)
			{ return (uint64_t(Time.dwHighDateTime) << 32) | Time.dwLowDateTime; };
			if (GetSystemTimes(&IdleTime, &KernelTime, &UserTime))
			{
				Idle = Ticks(IdleTime);
				All = Ticks(KernelTime) + Ticks(UserTime);
			}
			MEMORYSTATUSEX Memory{};
			Memory.dwLength = sizeof Memory;
			if (GlobalMemoryStatusEx(&Memory))
			{
				MemoryTotal = Memory.ullTotalPhys;
				MemoryFree = Memory.ullAvailPhys;
			}
#else
			std::ifstream Stat("/proc/stat");
			std::string Cpu;
			uint64_t Part[8] = {};
			Stat >> Cpu >> Part[0] >> Part[1] >> Part[2] >> Part[3] >> Part[4] >> Part[5] >> Part[6] >> Part[7];
			Idle = Part[3] + Part[4];
			for (uint64_t One : Part)
			{
				All += One;
			}
			std::ifstream Info("/proc/meminfo");
			for (std::string Word, Unit; Info >> Word;)
			{
				uint64_t Kilobytes = 0;
				Info >> Kilobytes >> Unit;
				MemoryTotal = Word == "MemTotal:" ? Kilobytes * 1024 : MemoryTotal;
				MemoryFree = Word == "MemAvailable:" ? Kilobytes * 1024 : MemoryFree;
			}
#endif
			double Busy = 0.0;
			{
				const std::lock_guard Guard(Lock);
				if (LastAll && All > LastAll)
				{
					Busy = 100.0 * (1.0 - double(Idle - std::min(Idle, LastIdle)) / double(All - LastAll));
				}
				LastIdle = Idle;
				LastAll = All;
			}
			std::error_code Unread;
			const std::filesystem::space_info Disk = std::filesystem::space(Core::PathFrom(Folder.empty() ? "." : Folder), Unread);
			const bool bDisk = !Unread && Disk.capacity != static_cast<std::uintmax_t>(-1);
			return {{"cpu_percent", std::round(std::clamp(Busy, 0.0, 100.0) * 10) / 10}, {"memory_used_bytes", MemoryTotal - std::min(MemoryFree, MemoryTotal)}, {"memory_total_bytes", MemoryTotal}, {"disk_free_bytes", bDisk ? Disk.available : 0}, {"disk_total_bytes", bDisk ? Disk.capacity : 0}};
		}

		std::string TimeText(std::chrono::system_clock::time_point Moment)
		{
			return std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(Moment));
		}

		// The name this server is reported under: monitor_name, or the computer's, kept to what the hub takes.
		// A name as the hub takes it: letters, digits, dots, underscores and hyphens, the rest a hyphen.
		std::string AsSourceName(std::string Text)
		{
			std::replace_if(Text.begin(), Text.end(), [](unsigned char Letter)
			{ return !std::isalnum(Letter) && Letter != '.' && Letter != '_' && Letter != '-'; }, '-');
			return Text;
		}

		// What the hub calls this server: monitor_name or the computer's, and behind the front door `.<database>` after it,
		// which the hub takes with the key of the name before it. 64 characters at the most: the server's name is cut short
		// first, so that two databases never report under one name.
		std::string ReportedName(const FMonitorPlace& Place)
		{
			const std::vector<std::string> Names = Core::NamesOfThisComputer();
			const std::string Server = AsSourceName(Place.Name.empty() ? (Names.size() > 3 ? Names[3] : std::string("strata")) : Place.Name);
			if (Place.Database.empty())
			{
				return Server.substr(0, 64);
			}
			const std::string Database = AsSourceName(Place.Database).substr(0, 62);
			return Server.substr(0, 63 - Database.size()) + "." + Database;
		}

		// The parts of a report the database gives (monitor/src/report.mjs: sessions_open, jobs, database).
		void AddFacts(FJson& Report, FMonitorFacts Facts)
		{
			Report["sessions_open"] = Facts.SessionsOpen;
			Report["jobs"] = {{"queued", Facts.JobsWaiting}, {"running", Facts.JobsRunning}, {"failed", Facts.JobsFailed}};
			if (Facts.ConnectionsOpen > 0)
			{ // the connection that changes tables is one of those in use
				std::sort(Facts.TakeTimes.begin(), Facts.TakeTimes.end());
				Report["database"] = {{"pool_in_use", std::max<int64_t>(0, Facts.ConnectionsOpen - Facts.ConnectionsWaiting)}, {"pool_size", Facts.ConnectionsOpen}, {"wait_ms_p95", TimeAt(Facts.TakeTimes, 0.95)}};
			}
		}
	} // namespace

	FMonitorAddress SplitMonitorAddress(const std::string& Address)
	{
		static const std::regex Plain(R"((https?)://([a-z0-9.-]+|\[[0-9a-f:]+\])(:[0-9]{1,5})?(/[A-Za-z0-9._~/-]*)?)");
		const std::string Lowered = Core::Lower(Address);
		std::smatch Parts;
		if (!std::regex_match(Lowered, Parts, Plain))
		{
			return {};
		}
		const std::string Host = Parts[2].str();
		if (Parts[1].str() == "http" && Host != "localhost" && Host != "127.0.0.1" && Host != "[::1]")
		{
			return {}; // a key in the clear goes nowhere but to this computer
		}
		const size_t PathAt = Parts[4].matched ? static_cast<size_t>(Parts.position(4)) : Lowered.size();
		return {Lowered.substr(0, PathAt), Parts[4].matched ? Address.substr(PathAt) : std::string("/")};
	}

	std::string RouteOf(const std::string& Method, const std::string& Path)
	{
		std::vector<std::string> Parts;
		for (size_t From = 0; From < Path.size() && Parts.size() < 4;)
		{
			const size_t To = Path.find('/', From); // the path as the edge decoded it, without the query: a '?' is a letter of it
			if (To != From)
			{
				Parts.push_back(Path.substr(From, To - From));
			}
			if (To == std::string::npos)
			{
				break;
			}
			From = To + 1;
		}
		const bool bModels = Parts.size() == 4 && Parts[0] == "api" && Parts[1] == "models" && IsPlainWord(Parts[2], 64, true) && IsPlainWord(Parts[3], 64);
		const size_t Kept = bModels ? 4 : std::min<size_t>(Parts.size(), Parts.size() > 0 && Parts[0] == "api" ? 3 : 2);
		static const std::vector<std::string> Methods{"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"};
		std::string Out = (std::find(Methods.begin(), Methods.end(), Method) != Methods.end() ? Method : std::string("OTHER")) + " ";
		for (size_t At = 0; At < Kept && IsPlainWord(Parts[At], bModels ? 64 : 30, bModels && At == 2); At++)
		{
			Out += "/" + Parts[At];
		}
		return Out.back() == ' ' ? Out + "/" : Out;
	}

	void PrepareRequestCounts()
	{
		Counted();
	}

	void NoteRequestBegun()
	{
		RequestBegun = FClock::now();
	}

	void NoteRequestAnswered(const std::string& Method, const std::string& Path, int Status)
	{
		const float Milliseconds = RequestBegun == FClock::time_point{} ? 0.0f : std::chrono::duration<float, std::milli>(FClock::now() - RequestBegun).count();
		RequestBegun = {};
		FCounted& Count = Counted();
		const std::lock_guard Guard(Count.Lock);
		Count.Count++;
		Count.Errors4xx += Status >= 400 && Status < 500;
		Count.Errors5xx += Status >= 500;
		std::string Route = RouteOf(Method, Path);
		if (!Count.Routes.contains(Route) && Count.Routes.size() >= MostRoutes)
		{
			Route = "other";
		}
		FRouteCount& One = Count.Routes[Route];
		One.Count++;
		if (One.Milliseconds.size() < MostTimes)
		{
			One.Milliseconds.push_back(Milliseconds);
		}
	}

	std::optional<FMonitorFacts> ReadMonitorFacts()
	{
		try
		{
			const FInside Inside;
			const Core::Auth::FSystem System;
			Core::FConnections& Connections = Core::TheRuntime().OwningDatabase().Connections;
			FMonitorFacts Facts;
			Facts.SessionsOpen = Base::SearchCount(System.Env["res.users.session"], FDomain{{"kind", ST_EQ, "session"}, {"expires", ST_GT, FValue(FDatetimeValue::Now())}});
			Facts.JobsWaiting = Base::SearchCount(System.Env["ir.job"], FDomain{{"state", ST_EQ, "waiting"}});
			Facts.JobsRunning = Base::SearchCount(System.Env["ir.job"], FDomain{{"state", ST_EQ, "running"}});
			Facts.JobsFailed = Base::SearchCount(System.Env["ir.job"], FDomain{{"state", ST_EQ, "failed"}});
			Facts.ConnectionsOpen = Core::PostgresConnectionsOpen();
			Facts.ConnectionsWaiting = static_cast<int64_t>(Connections.WaitingNow());
			Facts.TakeTimes = Connections.TakeTimesSince();
			return Facts;
		}
		catch (const std::exception&) // untested: a database that breaks off between two reports; the report goes without it
		{
			return std::nullopt;
		}
	}

	std::string TakeMonitorReport(const FMonitorPlace& Place, std::chrono::system_clock::time_point Started, const std::string& Folder, const std::optional<FMonitorFacts>& Facts)
	{
		FCounted& Count = Counted();
		FJson Requests;
		std::vector<std::pair<std::string, FRouteCount>> Routes;
		{
			const std::lock_guard Guard(Count.Lock);
			Requests = {{"count", Count.Count}, {"errors_4xx", Count.Errors4xx}, {"errors_5xx", Count.Errors5xx}};
			Routes.assign(std::make_move_iterator(Count.Routes.begin()), std::make_move_iterator(Count.Routes.end()));
			Count.Count = Count.Errors4xx = Count.Errors5xx = 0;
			Count.Routes.clear();
		}
		std::sort(Routes.begin(), Routes.end(), [](const auto& One, const auto& Other)
		{ return One.second.Count != Other.second.Count ? One.second.Count > Other.second.Count : One.first < Other.first; });
		Routes.resize(std::min(Routes.size(), RoutesReported));
		FJson ByRoute = FJson::array();
		for (auto& [Route, One] : Routes)
		{
			std::sort(One.Milliseconds.begin(), One.Milliseconds.end());
			ByRoute.push_back({{"route", Route}, {"count", One.Count}, {"p50_ms", TimeAt(One.Milliseconds, 0.50)}, {"p95_ms", TimeAt(One.Milliseconds, 0.95)}, {"p99_ms", TimeAt(One.Milliseconds, 0.99)}});
		}
		Requests["by_route"] = std::move(ByRoute);
		FJson Report{{"format", 1}, {"server", ReportedName(Place)}, {"started_at", TimeText(Started)}, {"sent_at", TimeText(std::chrono::system_clock::now())}, {"host", HostLoad(Folder)}, {"requests", std::move(Requests)}};
		if (Facts)
		{
			AddFacts(Report, *Facts);
		}
		return Report.dump();
	}

	FMonitorSender::FMonitorSender(const FMonitorPlace& InPlace, const std::string& InFolder, std::function<std::optional<FMonitorFacts>()> InReadFacts, std::chrono::milliseconds InEvery)
		: Place(InPlace), Folder(InFolder), ReadFacts(std::move(InReadFacts)), Started(std::chrono::system_clock::now()), Every(InEvery)
	{
		if (Place.IsOn())
		{
			Sending = std::thread([this]
			{ SendUntilStopped(); });
		}
	}

	FMonitorSender::~FMonitorSender()
	{
		{
			const std::lock_guard Guard(Lock);
			bStopping = true;
		}
		Wakes.notify_all();
		if (Sending.joinable())
		{
			Sending.join();
		}
	}

	void FMonitorSender::SendUntilStopped()
	{
		const FMonitorAddress Where = SplitMonitorAddress(Place.Address);
		httplib::Client Client(Where.Origin);
		Client.set_connection_timeout(std::chrono::seconds(5)); // untested: a hub that is not there is waited for longer
		Client.set_read_timeout(std::chrono::seconds(5));       // untested: one that does not answer is waited for longer
		CheckServersOf(Client, Place.TrustedFile);
		bool bReached = true;
		for (std::unique_lock Guard(Lock); !Wakes.wait_for(Guard, Every, [this]
		{ return bStopping; });)
		{
			Guard.unlock();
			const httplib::Result Said = Client.Post(Where.Path, {{"Authorization", "Bearer " + Place.Key}}, TakeMonitorReport(Place, Started, Folder, ReadFacts ? ReadFacts() : std::nullopt), "application/json");
			const bool bNow = Said && Said->status == 204;
			if (bNow != bReached)
			{ // said once when it changes, not every 10 seconds
				std::cerr << (bNow ? "The monitor hub at " + Where.Origin + " is reached again\n" : "The monitor hub at " + Where.Origin + " takes no report: " + (Said ? "it answers " + std::to_string(Said->status) : httplib::to_string(Said.error())) + "\n");
				bReached = bNow;
			}
			Guard.lock();
		}
	}
} // namespace Strata::Server
