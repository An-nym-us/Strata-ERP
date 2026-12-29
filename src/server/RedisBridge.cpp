// Servers telling each other through Redis. See RedisBridge.h.
#include "server/RedisBridge.h"
#include "basics/AppsChanged.h"
#include "basics/Crypto.h"
#include "basics/JobBell.h"
#include "basics/OutsideJson.h"
#include "basics/OutsideText.h"
#include "basics/WithoutThrowing.h"
#include "json.hpp"
#include "live/ChangeLog.h"
#include "login/LoginSlowdown.h"
#include "server/Certificate.h"
#include "wire/RedisTalk.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		using FJson = nlohmann::ordered_json;

		constexpr auto Patience = std::chrono::seconds{5};  // to connect, and for the rest of a message once it began
		constexpr auto MostRest = std::chrono::seconds{30}; // between two tries while Redis is away
		constexpr size_t MostWaiting = 1000;                // messages kept while Redis is away; older ones are let go
		constexpr size_t MostModels = 256, MostIds = 10000;

		bool IsAnothers(const FJson& Message, const std::string& ThisServer)
		{
			return Message.is_object() && Message.value("from", FJson()).is_string() && Message["from"].get<std::string>() != ThisServer;
		}

		// Whether another server's word can be the name of a model: 1 to 64 small letters, digits, `_` and `.`.
		bool CanBeModel(const std::string& Word)
		{
			return !Word.empty() && Word.size() <= 64 && std::ranges::all_of(Word, [](char Letter) noexcept
			{ return (Letter >= 'a' && Letter <= 'z') || (Letter >= '0' && Letter <= '9') || Letter == '_' || Letter == '.'; });
		}

	} // namespace

	bool IsFromAnother(const std::string& Text, const std::string& ThisServer)
	{
		// fuzzed: RedisMessages
		return IsAnothers(Core::ReadOutsideJson(Text), ThisServer); // not a body: what another server says
	}

	std::optional<std::pair<Live::FRecordsOf, int64_t>> ChangesInMessage(const std::string& Text, const std::string& ThisServer)
	{
		// fuzzed: RedisMessages
		const FJson Message = Core::ReadOutsideJson(Text); // not a body: what another server says
		if (!IsAnothers(Message, ThisServer))
		{
			return std::nullopt;
		}
		const FJson* const Changes = Message.contains("changes") ? &Message["changes"] : nullptr;
		if ((Changes == nullptr) || !Changes->is_object() || Changes->size() > MostModels || !Message.value("person", FJson()).is_number_integer())
		{
			return std::nullopt;
		}
		Live::FRecordsOf Changed;
		size_t Count = 0;
		for (const auto& [Model, Ids] : Changes->items())
		{
			Count += Ids.is_array() ? Ids.size() : 0;
			if (!CanBeModel(Model) || !Ids.is_array() || Count > MostIds ||
			    !std::ranges::all_of(Ids, [](const FJson& Id)
			{ return Id.is_number_integer() && Id.get<int64_t>() >= 0; }))
			{
				return std::nullopt;
			}
			Changed[Model] = Ids.get<std::vector<int64_t>>();
		}
		return std::make_pair(std::move(Changed), Message["person"].get<int64_t>());
	}

	std::optional<std::pair<std::string, bool>> LoginInMessage(const std::string& Text, const std::string& ThisServer)
	{
		// fuzzed: RedisMessages
		const FJson Message = Core::ReadOutsideJson(Text); // not a body: what another server says
		if (!IsAnothers(Message, ThisServer) || !Message.value("key", FJson()).is_string() || !Message.value("right", FJson()).is_boolean())
		{
			return std::nullopt;
		}
		std::string Key = Message["key"].get<std::string>();
		if (!Core::Crypto::IsHexOf(Key, 64))
		{
			return std::nullopt;
		}
		return std::make_pair(std::move(Key), Message["right"].get<bool>());
	}

	struct FRedisBridge::FState
	{
		FState() = default;
		FState(const FState&) = delete;
		FState& operator=(const FState&) = delete;
		FState(FState&&) = delete;
		FState& operator=(FState&&) = delete;
		~FState() = default;

		Network::FRedisAddress Address{};
		std::string ThisServer = Core::Crypto::Hex(Core::Crypto::RandomBytes(16)); // what this server signs its messages with
		std::string ChangesChannel{}, JobsChannel{}, AppsChannel{}, LoginsChannel{};
		FHeard Heard{};
		std::mutex Mutex{};
		std::condition_variable Woken{};
		bool bStop = false;
		bool bTelling = false; // whether the change log and the job bell tell through this one
		std::atomic<bool> bListening = false;
		std::atomic<bool> bSaidAway = false;                       // the log says it once, not at every try
		std::deque<std::pair<std::string, std::string>> Waiting{}; // channel and message

		// Waits this long, or until it is to stop; whether it is.
		bool RestFor(std::chrono::milliseconds Rest)
		{
			std::unique_lock<std::mutex> Lock(Mutex);
			return Woken.wait_for(Lock, Rest, [this]
			{ return bStop; });
		}
		bool IsStopping()
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return bStop;
		}
		void SayAway(const std::exception& Problem)
		{
			if (!bSaidAway.exchange(true)) // untested: only how often the log says that Redis is away
			{
				std::cerr << "Redis cannot be reached (" << Core::ForLog(Problem) << "): servers learn of each other's changes from the database alone until it can\n";
			}
		}
		void Hand(std::string Channel, std::string Message)
		{
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				if (Waiting.size() >= MostWaiting)
				{
					Waiting.pop_front(); // lost: the screens it was for ask the database in a while all the same
				}
				Waiting.emplace_back(std::move(Channel), std::move(Message));
			}
			Woken.notify_all();
		}
		void TellChanges(const Live::FRecordsOf& Changed, int64_t Person)
		{
			FJson Changes = FJson::object();
			for (const auto& [Model, Ids] : Changed)
			{
				Changes[std::string_view(Model)] = Ids;
			}
			Hand(ChangesChannel, FJson{{"from", ThisServer}, {"person", Person}, {"changes", std::move(Changes)}}.dump());
		}
		void TellJob()
		{
			Hand(JobsChannel, FJson{{"from", ThisServer}}.dump());
		}
		void TellApps()
		{
			Hand(AppsChannel, FJson{{"from", ThisServer}}.dump());
		}
		void TellLogin(const std::string& KeyHash, bool bRight)
		{
			Hand(LoginsChannel, FJson{{"from", ThisServer}, {"key", KeyHash}, {"right", bRight}}.dump());
		}
		void Hear(const Network::FRedisReply& Said);
		void Send();
		void Listen();
	};

	void FRedisBridge::FState::Hear(const Network::FRedisReply& Said)
	{
		// Redis tells three things: what was subscribed, and what came on a channel. A part that is of another kind reads
		// as empty text or zero, which matches nothing below.
		if (Said.Items.size() != 3)
		{
			return;
		}
		const std::string& What = Said.Items.at(0).Text;
		const std::string& Channel = Said.Items.at(1).Text;
		const Network::FRedisReply& Told = Said.Items.at(2);
		if (What == "subscribe")
		{
			bListening = Told.Number >= 3; // to all three channels
			bSaidAway = false;             // untested: as SayAway, only how often the log says it
		}
		else if (What == "message" && Channel == JobsChannel && IsFromAnother(Told.Text, ThisServer))
		{
			Heard.Job();
		}
		else if (What == "message" && Channel == AppsChannel && IsFromAnother(Told.Text, ThisServer))
		{
			Heard.Apps();
		}
		else if (const auto Changes = What == "message" && Channel == ChangesChannel ? ChangesInMessage(Told.Text, ThisServer) : std::nullopt)
		{
			Heard.Changes(Changes->first, Changes->second);
		}
		else if (const auto Login = What == "message" && Channel == LoginsChannel ? LoginInMessage(Told.Text, ThisServer) : std::nullopt)
		{
			Heard.Login(Login->first, Login->second);
		}
	}

	void FRedisBridge::FState::Send()
	{
		std::unique_ptr<Network::FRedisConnection> To;
		std::chrono::seconds Rest{1};
		while (true)
		{
			std::pair<std::string, std::string> Next;
			{
				std::unique_lock<std::mutex> Lock(Mutex);
				Woken.wait(Lock, [this]
				{ return bStop || !Waiting.empty(); });
				if (bStop)
				{
					return;
				}
				Next = Waiting.front();
			}
			try
			{
				To = To ? std::move(To) : std::make_unique<Network::FRedisConnection>(Address, Patience);
				To->Ask({"PUBLISH", Next.first, Next.second});
				Rest = std::chrono::seconds{1}; // untested: how long it rests before trying again shows only in time, which tests do not measure
				const std::scoped_lock<std::mutex> Lock(Mutex);
				if (!Waiting.empty() && Waiting.front() == Next) // untested: one let go meanwhile is in its place only while Redis is slow
				{
					Waiting.pop_front();
				}
			}
			catch (const std::exception& Problem)
			{
				To.reset();
				SayAway(Problem);
				if (RestFor(Rest))
				{
					return;
				}
				Rest = std::min<std::chrono::seconds>(Rest * 2, MostRest); // untested: as above, how long it rests
			}
		}
	}

	void FRedisBridge::FState::Listen()
	{
		std::chrono::seconds Rest{1};
		while (!IsStopping())
		{
			try
			{
				Network::FRedisConnection From(Address, Patience);
				From.Send({"SUBSCRIBE", ChangesChannel, JobsChannel, AppsChannel, LoginsChannel});
				Rest = std::chrono::seconds{1}; // untested: as above, how long it rests
				while (!IsStopping())
				{
					if (const std::optional<Network::FRedisReply> Said = From.Next(std::chrono::milliseconds{200}))
					{
						Hear(*Said);
					}
				}
			}
			catch (const std::exception& Problem)
			{
				SayAway(Problem);
			}
			bListening = false;
			if (RestFor(Rest))
			{
				return;
			}
			Rest = std::min<std::chrono::seconds>(Rest * 2, MostRest); // untested: as above, how long it rests
		}
	}

	FRedisBridge::FRedisBridge(const Network::FRedisAddress& InAddress, const std::string& Space, FHeard InHeard)
		: State(std::make_shared<FState>())
	{
		State->Address = InAddress;
		State->ChangesChannel = "strata:" + Space + ":changes";
		State->JobsChannel = "strata:" + Space + ":jobs";
		State->AppsChannel = "strata:" + Space + ":apps";
		State->LoginsChannel = "strata:" + Space + ":logins";
		State->Heard = std::move(InHeard);
		const auto RestFor = [Kept = State](std::chrono::milliseconds Rest)
		{ return Kept->RestFor(Rest); };
		Sender = std::thread(Core::ForLastingThread("telling the other servers through Redis", [Kept = State]
		{ Kept->Send(); }, RestFor));
		Listener = std::thread(Core::ForLastingThread("hearing the other servers through Redis", [Kept = State]
		{ Kept->Listen(); }, RestFor));
	}

	FRedisBridge::~FRedisBridge()
	{
		bool bTelling = false;
		{
			const std::scoped_lock<std::mutex> Lock(State->Mutex);
			State->bStop = true;
			bTelling = State->bTelling; // untested: a bridge that is gone sends nothing either way; unwired, nothing is handed to its queue
		}
		if (bTelling)
		{
			Core::WithoutThrowing("telling the other servers no more", []
			{
				Live::Changes().TellOthersBy(nullptr);
				Core::JobBell::TellOthersBy(nullptr);
				Core::AppsChanged::TellOthersBy(nullptr);
				Core::Auth::Slowdown().TellOthersBy(nullptr);
			});
		}
		State->Woken.notify_all();
		for (std::thread* const One : {&Sender, &Listener})
		{ // each by itself: a trouble with the one leaves the other no thread that goes on
			Core::WithoutThrowing("ending a thread of the bridge through Redis", [One]
			{ One->join(); });
		}
	}

	void FRedisBridge::TellChanges(const Live::FRecordsOf& Changed, int64_t Person)
	{
		State->TellChanges(Changed, Person);
	}

	void FRedisBridge::TellApps()
	{
		State->TellApps();
	}

	void FRedisBridge::TellJob()
	{
		State->TellJob();
	}

	void FRedisBridge::TellLogin(const std::string& KeyHash, bool bRight)
	{
		State->TellLogin(KeyHash, bRight);
	}

	bool FRedisBridge::IsListening() const noexcept
	{
		return State->bListening;
	}

	void FRedisBridge::TellThroughThis()
	{
		{
			const std::scoped_lock<std::mutex> Lock(State->Mutex);
			State->bTelling = true; // untested: as in the destructor
		}
		// They hold the state, not this bridge: one may be telling while the bridge goes
		Live::Changes().TellOthersBy([Kept = State](const Live::FRecordsOf& Changed, int64_t Person)
		{ Kept->TellChanges(Changed, Person); });
		Core::JobBell::TellOthersBy([Kept = State]
		{ Kept->TellJob(); });
		Core::AppsChanged::TellOthersBy([Kept = State]
		{ Kept->TellApps(); });
		Core::Auth::Slowdown().TellOthersBy([Kept = State](const std::string& KeyHash, bool bRight)
		{ Kept->TellLogin(KeyHash, bRight); });
	}

	std::unique_ptr<FRedisBridge> BridgeThroughRedis(const FRedisSetting& Setting, const std::string& Space)
	{
		std::unique_ptr<FRedisBridge> Bridge;
		if (!Setting.IsOn())
		{
			return Bridge;
		}
		Network::FRedisAddress Address = Network::ReadRedisAddress(Setting.Address); // checked with the settings (CheckRedis)
		Address.User = Setting.User;
		Address.Password = Setting.Password;
		Address.Certificate = Setting.TrustedFile.empty() ? "" : Core::ReadWholeFile(Setting.TrustedFile);
		Bridge = std::make_unique<FRedisBridge>(Address, Space, FRedisBridge::FHeard{.Changes = [](const Live::FRecordsOf& Changed, int64_t Person)
		{ Live::Changes().AddFromElsewhere(Changed, Person); },
		                                                                             .Job = []
		{ Core::JobBell::RingHere(); },
		                                                                             .Login = [](const std::string& KeyHash, bool bRight)
		{ Core::Auth::Slowdown().HearFromAnother(KeyHash, bRight); },
		                                                                             .Apps = []() noexcept // untested: the slowdown's own hearing is LoginTests'
		{ Core::AppsChanged::HeardFromAnother(); }});
		Bridge->TellThroughThis();
		return Bridge;
	}

} // namespace Strata::Server
