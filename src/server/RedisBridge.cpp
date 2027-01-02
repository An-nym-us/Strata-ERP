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

	constinit std::atomic<int> GRedisAskedAfterMs{10000};
	constinit std::atomic<int> GRedisGivenUpAfterMs{5000};

	namespace
	{

		using FJson = nlohmann::ordered_json;

		constexpr auto Patience = std::chrono::seconds{5};  // to connect, and for the rest of a message once it began
		constexpr auto LastTry = std::chrono::seconds{2};   // the same for a server that stops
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

	std::string SealedFor(const std::string& Key, const std::string& Channel, const std::string& Message)
	{
		return Core::Crypto::Sealed(Key, Channel + "\n" + Message) + Message;
	}

	// review: a message heard on Redis can be said again as it was. It changes no record and no right: a screen looks once more, a
	// login is slowed or its wrong tries on this server are forgotten once more
	std::string OpenedFrom(const std::string& Key, const std::string& Channel, const std::string& Came)
	{
		constexpr size_t SealSize = 64;
		if (Came.size() < SealSize)
		{
			return {};
		}
		std::string Message = Came.substr(SealSize);
		return Core::Crypto::SameSecret(SealedFor(Key, Channel, Message), Came) ? Message : std::string();
	}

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
		std::string Key{};                                                         // what the messages are sealed with
		std::string ChangesChannel{}, JobsChannel{}, AppsChannel{};
		FHeard Heard{};
		std::mutex Mutex{};
		std::condition_variable Woken{};
		bool bStop = false;
		bool bTelling = false; // whether the change log and the job bell tell through this one
		std::atomic<bool> bListening = false;
		std::atomic<bool> bSaidAway = false;                       // the log says it once, not at every try
		std::deque<std::pair<std::string, std::string>> Waiting{}; // channel and message
		int64_t Lost = 0;                                          // messages let go unsent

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
			if (!bSaidAway.exchange(true)) // untested (always so; never so): only how often the log says that Redis is away
			{
				std::cerr << "Redis cannot be reached (" << Core::ForLog(Problem) << "): until it can, an open screen does not show what is changed at other servers before it is loaded again\n";
			}
		}
		// What tells the others, sealed, that some of this server's changes were not told. Called with the lock held.
		std::string WordOfLost()
		{
			return SealedFor(Key, ChangesChannel, FJson{{"from", ThisServer}, {"missed", ++Lost}}.dump());
		}
		void Hand(std::string Channel, const std::string& Message)
		{
			std::string Sealed = SealedFor(Key, Channel, Message); // before the channel is handed on: the order of arguments is the compiler's
			Put(std::move(Channel), std::move(Sealed));
		}
		void Put(std::string Channel, std::string Sealed)
		{
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				if (Waiting.size() > MostWaiting)
				{
					Waiting.pop_front(); // the word of those lost before
				}
				if (Waiting.size() >= MostWaiting)
				{
					// The oldest is lost, and the others are told so in its place. No two of these words are the same: one that is on its
					// way now does not speak for what is lost after it, and is not taken for the one that does (Send).
					Waiting.front() = {ChangesChannel, WordOfLost()};
				}
				Waiting.emplace_back(std::move(Channel), std::move(Sealed));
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
		void TellLost()
		{
			std::string Word;
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Word = WordOfLost();
			}
			Put(ChangesChannel, std::move(Word));
		}
		void TellJob()
		{
			Hand(JobsChannel, FJson{{"from", ThisServer}}.dump());
		}
		void TellApps()
		{
			Hand(AppsChannel, FJson{{"from", ThisServer}}.dump());
		}
		void Hear(const Network::FRedisReply& Said);
		void SendUntilStopped();
		void Send();
		void ListenUntilSilent(Network::FRedisConnection& From);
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
		const std::string Message = What == "message" ? OpenedFrom(Key, Channel, Told.Text) : std::string(); // empty: nobody's, and no channel below takes it
		if (What == "subscribe")
		{
			const bool bAll = Told.Number >= 3; // all three channels
			if (bAll)
			{
				Heard.Missed(); // whatever the others said until now
			}
			bListening = bAll;
			bSaidAway = false; // untested: as SayAway, only how often the log says it
		}
		else if (What == "message" && Channel == JobsChannel && IsFromAnother(Message, ThisServer))
		{
			Heard.Job();
		}
		else if (What == "message" && Channel == AppsChannel && IsFromAnother(Message, ThisServer))
		{
			Heard.Apps();
		}
		else if (What == "message" && Channel == ChangesChannel)
		{
			if (const auto Changes = ChangesInMessage(Message, ThisServer))
			{
				Heard.Changes(Changes->first, Changes->second);
			}
			else if (IsFromAnother(Message, ThisServer))
			{
				Heard.Missed(); // it lost some (Hand), or changed more at once than is taken from one message
			}
		}
	}

	void FRedisBridge::FState::SendUntilStopped()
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
				if (!Waiting.empty() && Waiting.front() == Next) // untested (without): one let go meanwhile is in its place only while Redis is slow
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

	// A server that stops does not stay for all that still waits: one word in its place, tried once.
	void FRedisBridge::FState::Send()
	{
		SendUntilStopped();
		std::string Word;
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			if (Waiting.empty())
			{
				return;
			}
			Word = WordOfLost();
		}
		Core::WithoutThrowing("telling the other servers that some changes were not told", [&]
		{ Network::FRedisConnection(Address, LastTry).Ask({"PUBLISH", ChangesChannel, Word}); });
	}

	// A connection whose other end went away without a word looks like one on which nobody says anything: after a while Redis is asked
	// whether it is there. Throws where nothing comes then. Its answer is none of the three things Hear() knows.
	void FRedisBridge::FState::ListenUntilSilent(Network::FRedisConnection& From)
	{
		auto Since = std::chrono::steady_clock::now(); // when something was heard last, or Redis asked
		bool bAsked = false;
		while (!IsStopping())
		{
			const auto Silence = std::chrono::steady_clock::now() - Since; // before it is looked: what came while this thread had no turn counts
			if (const std::optional<Network::FRedisReply> Said = From.Next(std::chrono::milliseconds{200}))
			{
				Hear(*Said);
				Since = std::chrono::steady_clock::now();
				bAsked = false;
			}
			else if (bAsked && Silence >= std::chrono::milliseconds{GRedisGivenUpAfterMs.load()})
			{
				throw Network::FWireError(Network::ETrouble::Later, "Redis says nothing any more.");
			}
			else if (!bAsked && Silence >= std::chrono::milliseconds{GRedisAskedAfterMs.load()})
			{
				From.Send({"PING"});
				Since = std::chrono::steady_clock::now();
				bAsked = true;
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
				From.Send({"SUBSCRIBE", ChangesChannel, JobsChannel, AppsChannel});
				Rest = std::chrono::seconds{1}; // untested: as above, how long it rests
				ListenUntilSilent(From);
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

	FRedisBridge::FRedisBridge(const Network::FRedisAddress& InAddress, const std::string& Space, std::string Key, FHeard InHeard)
		: State(std::make_shared<FState>())
	{
		State->Address = InAddress;
		State->Key = std::move(Key);
		State->ChangesChannel = "strata:" + Space + ":changes";
		State->JobsChannel = "strata:" + Space + ":jobs";
		State->AppsChannel = "strata:" + Space + ":apps";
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
		// What was saved here before now, or by this server before it was started again, may not have been told.
		State->TellLost();
	}

	std::unique_ptr<FRedisBridge> BridgeThroughRedis(const FRedisSetting& Setting, const std::string& Space, const std::string& Key)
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
		Bridge = std::make_unique<FRedisBridge>(Address, Space, Key, FRedisBridge::FHeard{.Changes = [](const Live::FRecordsOf& Changed, int64_t Person)
		{ Live::Changes().AddFromElsewhere(Changed, Person); },
		                                                                                  .Job = []
		{ Core::JobBell::RingHere(); },
		                                                                                  .Apps = []() noexcept
		{ Core::AppsChanged::HeardFromAnother(); },
		                                                                                  .Missed = []
		{ Live::Changes().ForgetPlaces(); }});
		Bridge->TellThroughThis();
		return Bridge;
	}

} // namespace Strata::Server
