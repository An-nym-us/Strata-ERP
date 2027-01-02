// Counting requests for the monitor hub, the report made of it, and the thread that sends it (MonitorReport.h).
#include "wire/HttpLibrary.h"

#include "Strata/Base.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "json.hpp"
#include "login/AuthParts.h"
#include "mounting/Runtime.h"
#include "records/Connections.h"
#include "server/Certificate.h"
#include "server/CheckedClient.h"
#include "server/Gate.h"
#include "server/MonitorReport.h"
#include "storage/PostgresConnection.h"

#include <Strata/TextPatterns.h>
#include <Strata/sdk/SdkDates.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <ratio>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>
#ifndef _WIN32
#	include <fstream>
#endif

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#endif

namespace Strata::Server
{
	namespace
	{
		using FJson = nlohmann::ordered_json;
		using FClock = std::chrono::steady_clock;

		constexpr size_t MostRoutes = 500;                  // more kinds of request than this are counted as "other"
		constexpr size_t MostTimes = 4096;                  // times kept for one route between two reports; more are counted, not timed
		constexpr size_t MostHubAnswer = size_t{16} * 1024; // bytes; it says nothing, or why it takes no report
		constexpr size_t RoutesReported = 50;               // the busiest, as many as the hub takes (monitor/src/report.mjs)

		struct FCounted
		{
			FCounted() = default;
			FCounted(const FCounted&) = delete;
			FCounted& operator=(const FCounted&) = delete;
			FCounted(FCounted&&) = delete;
			FCounted& operator=(FCounted&&) = delete;
			~FCounted() = delete; // kept to the program's end

			std::mutex Lock{};
			FRequestCounts Counts{};
		};

		FCounted& Counted()
		{
			static Core::TKeptToTheEnd<FCounted> const Out;
			return *Out; // counts
		}

		thread_local FClock::time_point RequestBegun{};

		// Counts `Count` requests of a kind, one of them for each of the times there is still room for.
		void AddToRoute(FRequestCounts& Counts, const std::string& Route, int64_t Count, const std::vector<float>& Milliseconds)
		{
			const bool bRoom = Counts.Routes.contains(Route) || Counts.Routes.size() < MostRoutes;
			FRouteCount& One = Counts.Routes[bRoom ? Route : std::string("other")];
			One.Count += Count;
			const size_t Kept = std::min(Milliseconds.size(), MostTimes - One.Milliseconds.size());
			One.Milliseconds.insert(One.Milliseconds.end(), Milliseconds.begin(), Milliseconds.begin() + NumberAs<std::ptrdiff_t>(Kept));
		}

		// Says why a hub takes no report: each reason once until it takes one again, not with every report.
		class FReasonsSaid
		{
		public:
			explicit FReasonsSaid(std::string InHub)
				: Hub(std::move(InHub))
			{
			}

			void Refused(const std::string& Reason)
			{
				if (Said.insert(Reason).second)
				{
					std::cerr << "The monitor hub at " + Hub + " takes no report: " + Reason + "\n";
				}
			}

			void Taken()
			{
				if (!Said.empty())
				{
					std::cerr << "The monitor hub at " + Hub + " takes reports again\n";
					Said.clear();
				}
			}

		private:
			std::string Hub;
			std::set<std::string> Said{}; // the kinds of failure and of answer are few
		};

		// One part of an address path, when it is a plain word of small letters and `_`, or with `bModelName` a model's
		// name, which also has digits and dots. A file's name, a number or a value is never one: it has a dot, a digit,
		// a capital or a `-`.
		bool IsPlainWord(const std::string& Part, size_t Longest, bool bModelName = false)
		{
			const auto IsLetter = [](char One) noexcept
			{ return (One >= 'a' && One <= 'z') || One == '_'; };
			if (Part.empty() || Part.size() > Longest || !IsLetter(Part.front()) || (bModelName && Part.front() == '_'))
			{
				return false;
			}
			char Last = '.';
			return std::ranges::all_of(Part, [&](char One) noexcept { // no part between two dots is empty
				const bool bFits = IsLetter(One) || (bModelName && ((One >= '0' && One <= '9') || (One == '.' && Last != '.')));
				Last = One;
				return bFits;
			}) && (!bModelName || Last != '.');
		}

		// The time below which `Share` of the times are, from sorted times.
		double TimeAt(const std::vector<float>& Sorted, double Share)
		{
			const auto At = NumberCutTo<size_t>(std::ceil(Share * NumberCutTo<double>(Sorted.size())));
			return Sorted.empty() ? 0.0 : NumberCutTo<double>(Sorted.at(std::min(Sorted.size(), std::max<size_t>(At, 1)) - 1));
		}

		// How busy the processor was since the computer started, and its memory.
		struct FHostCounts
		{
			uint64_t Idle = 0;
			uint64_t All = 0;
			uint64_t MemoryTotal = 0;
			uint64_t MemoryFree = 0;
		};
		FHostCounts CountsOfHost()
		{
			FHostCounts Now;
#ifdef _WIN32
			FILETIME IdleTime;
			FILETIME KernelTime;
			FILETIME UserTime; // the kernel's time holds the idle time
			const auto Ticks = [](const FILETIME& Time)
			{ return (NumberAs<uint64_t>(Time.dwHighDateTime) << 32U) | Time.dwLowDateTime; };
			if (GetSystemTimes(&IdleTime, &KernelTime, &UserTime) != 0)
			{
				Now.Idle = Ticks(IdleTime);
				Now.All = Ticks(KernelTime) + Ticks(UserTime);
			}
			MEMORYSTATUSEX Memory{};
			Memory.dwLength = sizeof Memory;
			if (GlobalMemoryStatusEx(&Memory) != 0)
			{
				Now.MemoryTotal = Memory.ullTotalPhys;
				Now.MemoryFree = Memory.ullAvailPhys;
			}
#else
			std::ifstream Stat("/proc/stat");
			std::string Cpu;
			Stat >> Cpu;
			std::array<uint64_t, 8> Parts{};
			for (uint64_t& One : Parts)
			{
				Stat >> One;
				Now.All += One;
			}
			Now.Idle = Parts.at(3) + Parts.at(4);
			std::ifstream Info("/proc/meminfo");
			for (std::string Word, Unit; Info >> Word;)
			{
				uint64_t Kilobytes = 0;
				Info >> Kilobytes >> Unit;
				Now.MemoryTotal = Word == "MemTotal:" ? Kilobytes * 1024 : Now.MemoryTotal;
				Now.MemoryFree = Word == "MemAvailable:" ? Kilobytes * 1024 : Now.MemoryFree;
			}
#endif
			return Now;
		}

		// The computer's load: CPU in use since the last look (0 at the first), memory and the disk of `Folder`.
		FJson HostLoad(const std::string& Folder)
		{
			static std::mutex Lock;
			static uint64_t LastIdle = 0;
			static uint64_t LastAll = 0;
			const FHostCounts Now = CountsOfHost();
			double Busy = 0.0;
			{
				const std::scoped_lock<std::mutex> Guard(Lock);
				if ((LastAll != 0U) && Now.All > LastAll)
				{
					Busy = 100.0 * (1.0 - (NumberCutTo<double>(Now.Idle - std::min(Now.Idle, LastIdle)) / NumberCutTo<double>(Now.All - LastAll)));
				}
				LastIdle = Now.Idle;
				LastAll = Now.All;
			}
			std::error_code Unread;
			const std::filesystem::space_info Disk = std::filesystem::space(Core::PathFrom(Folder.empty() ? "." : Folder), Unread);
			const bool bDisk = !Unread && Disk.capacity != std::numeric_limits<std::uintmax_t>::max();
			return {{"cpu_percent", std::round(std::clamp(Busy, 0.0, 100.0) * 10) / 10}, {"memory_used_bytes", Now.MemoryTotal - std::min(Now.MemoryFree, Now.MemoryTotal)}, {"memory_total_bytes", Now.MemoryTotal}, {"disk_free_bytes", bDisk ? Disk.available : 0}, {"disk_total_bytes", bDisk ? Disk.capacity : 0}};
		}

		// With milliseconds: the hub divides by the time between two reports, which is about a second.
		std::string TimeText(std::chrono::system_clock::time_point Moment)
		{
			const int64_t Thousandths = std::chrono::floor<std::chrono::milliseconds>(Moment).time_since_epoch().count();
			std::string Out = FDatetimeValue{Thousandths / 1000 * 1000000}.ToString(); // "2026-12-31 23:59:59"
			Out.at(10) = 'T';
			return std::format("{}.{:03}Z", Out, Thousandths % 1000);
		}

		// The name this server is reported under: monitor_name, or the computer's, kept to what the hub takes.
		// A name as the hub takes it: letters, digits, dots, underscores and hyphens, the rest a hyphen.
		std::string AsSourceName(std::string Text)
		{
			std::ranges::replace_if(Text, [](char Letter) noexcept
			{ return !Ascii::IsLetterOrDigit(Letter) && Letter != '.' && Letter != '_' && Letter != '-'; }, '-');
			return Text;
		}

		// What the hub calls this server: monitor_name or the computer's, and behind the front door `.<database>` after it,
		// which the hub takes with the key of the name before it. 64 characters at the most: the server's name is cut short
		// first, so that two databases never report under one name.
		std::string ReportedName(const FMonitorPlace& Place)
		{
			const std::vector<std::string> Names = Core::NamesOfThisComputer();
			const std::string Computer = Names.size() > 3 ? Names.at(3) : std::string("strata");
			const std::string Server = AsSourceName(Place.Name.empty() ? Computer : Place.Name);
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
				std::ranges::stable_sort(Facts.TakeTimes);
				Report["database"] = {{"pool_in_use", std::max<int64_t>(0, Facts.ConnectionsOpen - Facts.ConnectionsWaiting)}, {"pool_size", Facts.ConnectionsOpen}, {"wait_ms_p95", TimeAt(Facts.TakeTimes, 0.95)}};
			}
		}
	} // namespace

	FMonitorAddress SplitMonitorAddress(const std::string& Address)
	{
		const std::regex Plain(R"((https?)://([a-z0-9.-]+|\[[0-9a-f:]+\])(:[0-9]{1,5})?(/[A-Za-z0-9._~/-]*)?)");
		const std::string Lowered = Core::Lower(Address);
		std::smatch Parts;
		if (!std::regex_match(Lowered, Parts, Plain))
		{
			return {};
		}
		const std::string Host = Parts.str(2);
		if (Parts.str(1) == "http" && Host != "localhost" && Host != "127.0.0.1" && Host != "[::1]")
		{
			return {}; // a key in the clear goes nowhere but to this computer
		}
		const size_t PathAt = Lowered.size() - Parts.str(4).size(); // the path is what it ends with, and may be missing
		return {.Origin = Lowered.substr(0, PathAt), .Path = PathAt < Lowered.size() ? Address.substr(PathAt) : std::string("/")};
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
		const bool bModels = Parts.size() == 4 && Parts.at(0) == "api" && Parts.at(1) == "models" && IsPlainWord(Parts.at(2), 64, true) && IsPlainWord(Parts.at(3), 64);
		const bool bApi = !Parts.empty() && Parts.at(0) == "api";
		const size_t Most = bApi && (Parts.size() <= 1 || Parts.at(1) != "models") ? 3 : 2; // what stands after "models" and is no model's name is a value
		const size_t Kept = bModels ? 4 : std::min(Parts.size(), Most);
		static constexpr auto Methods = FixedSet<std::string_view>({"GET", "POST", "PUT", "PATCH", "DELETE", "HEAD", "OPTIONS"});
		std::string Out = (Methods.contains(Method) ? Method : std::string("OTHER")) + " ";
		for (size_t At = 0; At < Kept && IsPlainWord(Parts.at(At), bModels ? 64 : 30, bModels && At == 2); At++)
		{
			Out += "/" + Parts.at(At);
		}
		return Out.back() == ' ' ? Out + "/" : Out;
	}

	void PrepareRequestCounts()
	{
		Counted();
	}

	void NoteRequestBegun() noexcept
	{
		RequestBegun = FClock::now();
	}

	void NoteRequestAnswered(const std::string& Method, const std::string& Path, int Status)
	{
		const float Milliseconds = RequestBegun == FClock::time_point{} ? 0.0F : std::chrono::duration<float, std::milli>(FClock::now() - RequestBegun).count();
		RequestBegun = {};
		FCounted& Count = Counted();
		const std::scoped_lock<std::mutex> Guard(Count.Lock);
		Count.Counts.Count++;
		Count.Counts.Errors4xx += static_cast<int64_t>(Status >= 400 && Status < 500);
		Count.Counts.Errors5xx += static_cast<int64_t>(Status >= 500);
		AddToRoute(Count.Counts, RouteOf(Method, Path), 1, {Milliseconds});
	}

	FRequestCounts TakeRequestCounts()
	{
		FCounted& Count = Counted();
		const std::scoped_lock<std::mutex> Guard(Count.Lock);
		return std::exchange(Count.Counts, {});
	}

	void PutRequestCountsBack(FRequestCounts Untold)
	{
		FCounted& Count = Counted();
		const std::scoped_lock<std::mutex> Guard(Count.Lock);
		std::swap(Count.Counts, Untold); // the older ones stay as they are; what came since is added to them
		Count.Counts.Count += Untold.Count;
		Count.Counts.Errors4xx += Untold.Errors4xx;
		Count.Counts.Errors5xx += Untold.Errors5xx;
		for (const auto& [Route, One] : Untold.Routes)
		{
			AddToRoute(Count.Counts, Route, One.Count, One.Milliseconds);
		}
	}

	std::optional<FMonitorFacts> ReadMonitorFacts()
	{
		try
		{
			const FInside Inside(Gate());
			const Core::Auth::FSystem System; // access: none; only how many there are goes to the monitor the operator named
			Core::FConnections& Connections = Core::TheRuntime().OwningDatabase().Connections;
			FMonitorFacts Facts;
			Facts.SessionsOpen = Base::SearchCount(System.Env["res.users.session"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}, {.Field = "expires", .OperatorCode = ST_GT, .Value = FValue(FDatetimeValue::Now())}});
			Facts.JobsWaiting = Base::SearchCount(System.Env["ir.job"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "waiting"}});
			Facts.JobsRunning = Base::SearchCount(System.Env["ir.job"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "running"}});
			Facts.JobsFailed = Base::SearchCount(System.Env["ir.job"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "failed"}});
			Facts.ConnectionsOpen = Core::PostgresConnectionsOpen();
			Facts.ConnectionsWaiting = NumberAs<int64_t>(Connections.WaitingNow());
			Facts.TakeTimes = Connections.TakeTimesSince();
			return Facts;
		}
		catch (const std::exception&) // untested: a database that breaks off between two reports; the report goes without it
		{
			return std::nullopt;
		}
	}

	std::string MonitorReport(const FMonitorPlace& Place, std::chrono::system_clock::time_point Started, const std::string& Folder, const FRequestCounts& Counts, const std::optional<FMonitorFacts>& Facts)
	{
		FJson Requests{{"count", Counts.Count}, {"errors_4xx", Counts.Errors4xx}, {"errors_5xx", Counts.Errors5xx}};
		std::vector<std::pair<std::string, FRouteCount>> Routes(Counts.Routes.begin(), Counts.Routes.end());
		std::ranges::stable_sort(Routes, [](const auto& One, const auto& Other) noexcept
		{ return One.second.Count != Other.second.Count ? One.second.Count > Other.second.Count : One.first < Other.first; });
		Routes.resize(std::min(Routes.size(), RoutesReported));
		FJson ByRoute = FJson::array();
		for (auto& [Route, One] : Routes)
		{
			std::ranges::stable_sort(One.Milliseconds);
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

	FMonitorSender::FMonitorSender(FMonitorPlace InPlace, std::string InFolder, std::function<std::optional<FMonitorFacts>()> InReadFacts, std::chrono::milliseconds InEvery, std::chrono::milliseconds InMostWait)
		: Place(std::move(InPlace)), Folder(std::move(InFolder)), ReadFacts(std::move(InReadFacts)), Started(std::chrono::system_clock::now()), Every(InEvery), MostWait(InMostWait)
	{
		if (Place.IsOn())
		{
			Sending = std::thread(Core::ForLastingThread("reporting to the monitor", [this]
			{ SendUntilStopped(); }, [this](std::chrono::milliseconds Rest)
			{
				std::unique_lock<std::mutex> Guard(Lock);
				return Wakes.wait_for(Guard, Rest, [this]
				{ return bStopping; });
			}));
		}
	}

	FMonitorSender::~FMonitorSender()
	{
		{
			const std::scoped_lock<std::mutex> Guard(Lock);
			bStopping = true;
		}
		Wakes.notify_all();
		Core::WithoutThrowing("ending the reports to the monitor", [this]
		{
			if (Sending.joinable())
			{
				Sending.join();
			}
		});
	}

	void FMonitorSender::SendUntilStopped()
	{
		const FMonitorAddress Where = SplitMonitorAddress(Place.Address);
		httplib::Client Client(Where.Origin);
		Client.set_connection_timeout(std::chrono::seconds(5)); // untested: a hub that is not there is waited for longer
		Client.set_read_timeout(std::chrono::seconds(5));       // untested: one that does not answer is waited for longer
		Client.set_max_timeout(MostWait);                       // the whole answer, or one that comes a byte at a time holds the server's end up
		Client.set_payload_max_length(MostHubAnswer);
		CheckServersOf(Client, Place.TrustedFile);
		FReasonsSaid Reasons(Where.Origin);
		for (std::unique_lock<std::mutex> Guard(Lock); !Wakes.wait_for(Guard, Every, [this]
		{ return bStopping; });)
		{
			Guard.unlock();
			FRequestCounts Counts = TakeRequestCounts();
			const httplib::Result Said = Client.Post(Where.Path, {{"Authorization", "Bearer " + Place.Key}}, MonitorReport(Place, Started, Folder, Counts, ReadFacts ? ReadFacts() : std::nullopt), "application/json");
			if (Said && Said->status == 204)
			{
				Reasons.Taken();
			}
			else
			{
				Reasons.Refused(Said ? "it answers " + std::to_string(Said->status) : httplib::to_string(Said.error()));
				if (Said || Said.error() != httplib::Error::Read)
				{ // of a report that was sent and never answered nobody knows whether it was taken: it is not told twice
					PutRequestCountsBack(std::move(Counts));
				}
			}
			Guard.lock();
		}
	}
} // namespace Strata::Server
