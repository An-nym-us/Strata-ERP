// The servers of many databases (DatabaseServers.h).
#include "wire/HttpLibrary.h"

#include "Strata/Server.h"
#include "server/KeptConnections.h"

#include "databases/DatabaseServers.h"

#include "databases/AskerWatch.h"

#include "Strata/Sdk.h"
#include "basics/ChildProcess.h"
#include "basics/Crypto.h"
#include "basics/LongText.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "basics/WithoutThrowing.h"
#include "databases/DatabaseNames.h"
#include "server/HttpEdge.h"
#include "server/LongAnswer.h"
#include "server/ServerReply.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Databases
{

	std::string ReadyLineFor(const std::string& Secret, int Port)
	{
		return ReadyLine + std::to_string(Port) + " " + Core::Crypto::Sha256Hex("ready " + Secret);
	}

	static constexpr std::string_view MemoryLine = "memory ";

	std::string MemoryLineFor(int Megabytes)
	{
		return std::string(MemoryLine) + std::to_string(Megabytes);
	}

	std::optional<int> MemoryIn(std::string_view Line)
	{
		constexpr int64_t Most = int64_t{1024} * 1024; // the most limit_memory_all_mb takes
		const std::optional<int64_t> Megabytes = Line.starts_with(MemoryLine) ? Core::WholeNumber(Line.substr(MemoryLine.size())) : std::nullopt;
		return Megabytes && *Megabytes >= 0 && *Megabytes <= Most ? std::optional(NumberAs<int>(*Megabytes)) : std::nullopt;
	}

	namespace
	{
		namespace Behind = Server::Behind;
		using FClock = std::chrono::steady_clock;

		constexpr std::chrono::seconds RestAfterFailure{5}; // before a server that stopped is started again
		constexpr std::chrono::seconds LookEvery{5};        // when an address asks for a database nobody knows

		// What a server says beside the answer itself, for its connection to the front door alone.
		bool IsBetweenServers(const std::string& Name)
		{
			static constexpr auto Names = FixedSet<std::string_view>({"connection", "keep-alive", "content-length", "x-content-type-options"});
			return Names.contains(Core::Lower(Name)) || IsSameName(Name, Behind::FileSize); // untested (the size): said again below
		}

		// One line for the log of all: which database it is from comes first.
		void SayLine(const std::string& Database, const std::string& Line)
		{
			static std::mutex OneAtATime;
			const std::scoped_lock<std::mutex> Lock(OneAtATime);
			std::cout << "[" + Database + "] " + Line + "\n" // untested: it is for the log
					  << std::flush;
		}
	} // namespace

	struct FDatabaseServer::FImpl
	{
		FImpl() = default;
		FImpl(const FImpl&) = delete;
		FImpl& operator=(const FImpl&) = delete;
		FImpl(FImpl&&) = delete;
		FImpl& operator=(FImpl&&) = delete;
		~FImpl() = default;

		// One start of the program. Requests hold on to it while they use it, so that it goes after the last.
		struct FRun
		{
			FRun() = default;
			FRun(const FRun&) = delete;
			FRun& operator=(const FRun&) = delete;
			FRun(FRun&&) = delete;
			FRun& operator=(FRun&&) = delete;
			~FRun() = default;

			std::string Secret = Core::Crypto::Hex(Core::Crypto::RandomBytes(32));
			std::mutex Mutex{};
			std::condition_variable Told{};
			std::optional<int> Port{}; // once it can be asked
			std::unique_ptr<Server::FKeptConnections> Connections{};
			std::unique_ptr<Core::FChildProcess> Process{}; // last: its lines are told to the others here

			// The port of a ready line made with this run's secret; none for any other line.
			[[nodiscard]] std::optional<int> PortIn(const std::string& Line) const
			{
				const std::string_view Rest = std::string_view(Line).substr(std::min(Line.size(), std::string_view(ReadyLine).size()));
				const std::optional<int64_t> Number = Core::WholeNumber(Rest.substr(0, Rest.find(' ')));
				if (!Line.starts_with(ReadyLine) || !Number || *Number < 1 || *Number > 65535 || Line != ReadyLineFor(Secret, static_cast<int>(*Number)))
				{
					return std::nullopt;
				}
				return static_cast<int>(*Number);
			}

			void Hear(const std::string& DatabaseName, const std::string& Line)
			{
				const std::optional<int> Said = PortIn(Line);
				const std::scoped_lock<std::mutex> Lock(Mutex);
				if (!Said || Port)
				{ // once only: a run does not move
					SayLine(DatabaseName, Line);
					return;
				}
				Port = *Said;
				Connections = std::make_unique<Server::FKeptConnections>([At = *Port]
				{
					auto Out = std::make_unique<httplib::Client>("127.0.0.1", At);
					Out->set_path_encode(false);                      // untested: the path came encoded; encoded again, only one with % changes
					Out->set_keep_alive(true);                        // untested: without it, each request takes longer
					Out->set_read_timeout(std::chrono::hours(1));     // untested: how long a request may take is for the database's server to say
					Out->set_write_timeout(std::chrono::seconds(60)); // untested: one that reads nothing any more is waited for longer
					Out->set_payload_max_length(SIZE_MAX);            // untested: an answer is as long as it is
					return Out;
				});
				Told.notify_all(); // untested (always so): who waits looks again every 50 ms
			}
			bool HasOpened()
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				return Port.has_value();
			}
			// Whether it can be asked, waiting until then for as long as it runs and not past `Until`.
			bool IsReadyBy(FClock::time_point Until)
			{
				std::unique_lock<std::mutex> Lock(Mutex);
				while (!Port && Process->IsRunning() && FClock::now() < Until)
				{
					Told.wait_for(Lock, std::chrono::milliseconds(50)); // it may also stop, which nobody tells
				}
				return Port.has_value() && Process->IsRunning(); // one that stopped is not asked: its port may be anybody's now
			}
		};

		FServersSetup Setup{};
		std::string Database{};
		std::shared_ptr<FAskerWatches> Asked{};
		std::mutex Mutex{};
		std::shared_ptr<FRun> Run{};
		FClock::time_point Started{};
		std::optional<FClock::time_point> SeenStopped{}; // when a run that failed was first seen stopped
		std::string Paused{};                            // why nobody reaches it; empty: everybody may

		// None while it is paused.
		std::shared_ptr<FRun> KeepRunning()
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			if (!Paused.empty())
			{
				return nullptr;
			}
			if (Run && Run->Process->IsRunning())
			{
				return Run;
			}
			const FClock::time_point Now = FClock::now();
			if (Run && (!Run->HasOpened() || Now - Started < RestAfterFailure))
			{ // one that did not open, or stopped soon after, is left alone for a while from when that was seen, however slow its start was
				SeenStopped = SeenStopped.value_or(Now);
				if (Now - *SeenStopped < RestAfterFailure)
				{
					return Run;
				}
			}
			SeenStopped.reset();
			if (Run)
			{
				SayLine(Database, "its server stopped and is started again"); // untested: it is for the log
			}
			Started = Now;
			auto Fresh = std::make_shared<FRun>();
			// It is told lines only while it lives: the process goes first, and waits for the thread that reads them.
			Fresh->Process = std::make_unique<Core::FChildProcess>(Setup.Program, Setup.Words(Database), [Told = Fresh.get(), Name = Database](const std::string& Line)
			{ Told->Hear(Name, Line); });
			Fresh->Process->WriteLine(Fresh->Secret);
			Run = std::move(Fresh);
			return Run;
		}
	};

	FDatabaseServer::FDatabaseServer(const FServersSetup& Setup, std::string Database, std::shared_ptr<FAskerWatches> Asked)
		: Impl(std::make_unique<FImpl>())
	{
		Impl->Setup = Setup;
		Impl->Database = std::move(Database);
		Impl->Asked = std::move(Asked);
	}

	FDatabaseServer::~FDatabaseServer() = default;

	void FDatabaseServer::KeepRunning()
	{
		Impl->KeepRunning();
	}

	void FDatabaseServer::Pause(const std::string& Why)
	{
		std::shared_ptr<FImpl::FRun> Ending;
		{
			const std::scoped_lock<std::mutex> Lock(Impl->Mutex);
			Impl->Paused = Why;
			Ending = std::exchange(Impl->Run, nullptr);
		}
		if (Ending)
		{                              // requests still under way may hold on to it
			Ending->Process->Stop(30); // untested (always so): it would stop when the last of them lets go; here they may end first
		}
	}

	void FDatabaseServer::Resume()
	{
		{
			const std::scoped_lock<std::mutex> Lock(Impl->Mutex);
			Impl->Paused.clear();
		}
		KeepRunning();
	}

	void FDatabaseServer::TellMemory(int Megabytes)
	{
		const std::scoped_lock<std::mutex> Lock(Impl->Mutex);
		if (Impl->Run)
		{
			Impl->Run->Process->WriteLine(MemoryLineFor(Megabytes));
		}
	}

	const char* FDatabaseServer::State() const
	{
		const std::scoped_lock<std::mutex> Lock(Impl->Mutex);
		const std::shared_ptr<FImpl::FRun>& Run = Impl->Run;
		if (!Run)
		{
			return "working";
		}
		const std::scoped_lock<std::mutex> Asked(Run->Mutex);
		if (!Run->Process->IsRunning())
		{
			return "broken";
		}
		return Run->Port ? "ready" : "working";
	}

	namespace
	{
		// What a database's server answered, `Text` being what came of it beside the headers.
		Server::FReply ReplyFrom(const httplib::Response& Answer, const std::shared_ptr<Core::FLongText>& Text)
		{
			Server::FReply Reply = Server::ReplyOf(Text);
			Reply.Status = Answer.status;
			Reply.Headers.clear(); // it has those it was given there
			const bool bFile = Answer.has_header(Behind::FileSize);
			for (const auto& [Name, Value] : Answer.headers)
			{
				if (!IsBetweenServers(Name))
				{
					Reply.Headers.emplace_back(Name, Value);
				}
			}
			if (bFile)
			{
				Reply.Size = Answer.get_header_value_u64(Behind::FileSize);
				Reply.Headers.emplace_back(Behind::FileSize, std::to_string(Reply.Size));
			}
			return Reply;
		}
	} // namespace

	namespace
	{
		// review: that no header a stranger sends can stand beside or before one the front door sets itself, in any spelling
		void PassOn(const Server::FHeaders& Some, httplib::Request& Sent)
		{
			for (const auto& [Name, Value] : Some)
			{
				Sent.headers.emplace(Name, Value);
			}
		}
	} // namespace

	Server::FReply FDatabaseServer::Ask(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In, const Server::FHeaders& More)
	{
		const std::shared_ptr<FImpl::FRun> Run = Impl->KeepRunning();
		if (!Run)
		{
			const std::scoped_lock<std::mutex> Lock(Impl->Mutex);
			return Server::ComeAgain(Impl->Paused);
		}
		if (!Run->IsReadyBy(FClock::now() + std::chrono::seconds(Impl->Setup.PatienceSeconds)))
		{
			return Server::ComeAgain(Run->Process->IsRunning() ? "this database is still being opened: try again in a moment" : "this database cannot be opened: the server's log says why");
		}
		httplib::Request Sent;
		Sent.method = Method;
		Sent.path = Server::PathAsSent(Path); // what the query was goes as a header (QueryString), as the request came
		Sent.body = Body;
		Sent.headers.emplace(Behind::Secret, Run->Secret);
		PassOn(In, Sent);
		PassOn(More, Sent);
		const auto Text = std::make_shared<Core::FLongText>(); // an answer as long as it likes is not held in memory here either
		bool bRoom = true;
		Sent.content_receiver = [&](const char* Data, size_t Size, size_t, size_t)
		{
			try
			{
				Text->Add(std::string_view(Data, Size));
			}
			catch (const FError&)
			{
				bRoom = false;
			}
			return bRoom;
		};
		std::unique_ptr<httplib::Client> Connection = Run->Connections->TakeOne();
		// review: stop() is the one thing httplib lets another thread do with a client that is at work: it shuts the connection
		// down, and the send below ends with an error. A connection stopped once is not given back.
		FAskerWatch Asker(*Impl->Asked, {.HasGone = Server::AskerOfThisThread(), .GiveUp = [Client = Connection.get()]
		{ Client->stop(); }});
		const httplib::Result Answer = Connection->send(Sent);
		if (Asker.End())
		{ // nobody hears this
			return Server::ComeAgain("whoever asked this went away before the answer was there");
		}
		if (!bRoom)
		{
			return Server::NoRoomForAnswer();
		}
		if (!Answer)
		{
			return Server::Problem(502, "the connection to this database broke off: whether what was asked was done cannot be said");
		}
		Run->Connections->GiveBack(std::move(Connection)); // untested (always so): without it each request makes a connection of its own
		return ReplyFrom(*Answer, Text);
	}

	FDatabaseServers::FDatabaseServers(FServersSetup InSetup, std::function<std::vector<std::string>()> InFind)
		: Setup(std::move(InSetup)), Find(std::move(InFind)), Asked(std::make_shared<FAskerWatches>())
	{
	}

	FDatabaseServers::~FDatabaseServers() = default;

	std::shared_ptr<FDatabaseServer> FDatabaseServers::Of(const std::string& Name)
	{
		for (const bool bLooked : {false, true})
		{
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				const auto Found = std::ranges::find_if(Servers, [&](const auto& One)
				{ return IsSameName(One.first, Name); });
				if (Found != Servers.end())
				{
					return Found->second;
				}
				if (bLooked || Name.empty() || FClock::now() - Looked < LookEvery) // untested (bLooked, always so): looked a moment ago
				{
					return nullptr;
				}
			}
			Refresh();
		}
		return nullptr; // untested: the second round always gives one or the other
	}

	std::vector<std::shared_ptr<FDatabaseServer>> FDatabaseServers::KeepThese(const std::vector<std::string>& There, std::vector<std::shared_ptr<FDatabaseServer>>& Gone)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Looked = FClock::now();
		std::erase_if(Servers, [&](auto& Held)
		{
			const bool bGone = std::ranges::find(There, Held.first) == There.end();
			if (bGone)
			{
				Gone.push_back(Held.second); // untested (always so): it stops when its last holder lets go, here or there
			}
			return bGone;
		});
		std::vector<std::shared_ptr<FDatabaseServer>> Wanted;
		for (const std::string& Name : There)
		{
			std::shared_ptr<FDatabaseServer>& Held = Servers[Name];
			Held = Held ? Held : std::make_shared<FDatabaseServer>(Setup, Name, Asked);
			Wanted.push_back(Held);
		}
		return Wanted;
	}

	void FDatabaseServers::Refresh()
	{
		const std::scoped_lock<std::mutex> One(Looking);
		std::vector<std::shared_ptr<FDatabaseServer>> Gone;
		const std::vector<std::shared_ptr<FDatabaseServer>> There = KeepThese(Find(), Gone);
		// review: the servers never have more to share than there is: those that go have stopped before the others are told they
		// may hold more, and all are told they may hold less before a new one starts. What one holds at that moment it keeps
		// until the requests it is for are answered.
		Gone.clear();
		if (Setup.ShareMemory && std::exchange(SharedAmong, There.size()) != There.size())
		{
			const int Megabytes = Setup.ShareMemory(There.size());
			for (const std::shared_ptr<FDatabaseServer>& Server : There)
			{
				Server->TellMemory(Megabytes);
			}
		}
		for (const std::shared_ptr<FDatabaseServer>& Server : There)
		{
			Server->KeepRunning();
		}
	}

	std::vector<std::string> FDatabaseServers::Names()
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		std::vector<std::string> Out;
		Out.reserve(Servers.size());
		for (const auto& [Name, Server] : Servers)
		{
			Out.push_back(Name);
		}
		return Out;
	}

	const char* FDatabaseServers::StateOf(const std::string& Name)
	{
		const std::scoped_lock<std::mutex> Lock(Mutex);
		const auto Found = Servers.find(Name);
		return Found == Servers.end() ? "broken" : Found->second->State();
	}

	FDatabaseServers::FPause::FPause(FDatabaseServers& AllServers, const std::string& Name, const std::string& Why)
		: Server(AllServers.Of(Name))
	{
		if (!Server)
		{
			throw FError("there is no database called " + Name);
		}
		Server->Pause(Why);
	}

	FDatabaseServers::FPause::~FPause()
	{
		if (Server)
		{
			Core::WithoutThrowing("letting a database be asked again", [this]
			{ Server->Resume(); });
		}
	}

} // namespace Strata::Databases
