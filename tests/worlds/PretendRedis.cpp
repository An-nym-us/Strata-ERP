// Redis as Strata uses it. See PretendRedis.h.
#include "worlds/PretendRedis.h"
#include "worlds/PretendMail.h"

#include <atomic>
#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Pretend
{

	namespace
	{

		std::string Bulk(const std::string& Text)
		{
			return "$" + std::to_string(Text.size()) + "\r\n" + Text + "\r\n";
		}

		// One command as a client sends it; none when the other end has gone or sent something else.
		std::optional<std::vector<std::string>> ReadCommand(FTalk& Talk)
		{
			std::string Line;
			if (!Talk.ReadLine(Line) || !Line.starts_with('*'))
			{
				return std::nullopt;
			}
			std::vector<std::string> Words(static_cast<size_t>(std::stoi(Line.substr(1))));
			for (std::string& Word : Words)
			{
				if (!Talk.ReadLine(Line) || !Line.starts_with('$'))
				{
					return std::nullopt;
				}
				Word = Talk.ReadBytes(static_cast<size_t>(std::stoi(Line.substr(1))));
				Talk.ReadLine(Line);
			}
			return Words;
		}

	} // namespace

	struct FRedis::FState
	{
		FState() = default;
		FState(const FState&) = delete;
		FState& operator=(const FState&) = delete;
		FState(FState&&) = delete;
		FState& operator=(FState&&) = delete;
		~FState() = default;

		std::string Password{}, User{};
		std::atomic<bool> bStop = false;
		std::atomic<int> Drops = 0;
		int Next = 0;
		mutable std::mutex Mutex{};
		std::vector<std::vector<std::string>> Heard{};
		struct FConnected
		{
			std::set<std::string> Channels{};
			std::deque<std::string> ToSay{};
		};
		std::map<int, FConnected> Connected{};
		std::function<std::optional<std::string>(const std::vector<std::string>&)> Instead{};

		int Publish(const std::string& Channel, const std::string& Message)
		{
			return SayTo(Channel, "*3\r\n" + Bulk("message") + Bulk(Channel) + Bulk(Message));
		}
		int SayTo(const std::string& Channel, const std::string& Raw)
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			int Count = 0;
			for (auto& [Id, One] : Connected)
			{
				if (One.Channels.contains(Channel))
				{
					One.ToSay.push_back(Raw);
					++Count;
				}
			}
			return Count;
		}

		// `Words`: the channels stand after the first.
		std::string Subscribe(int Connection, const std::vector<std::string>& Words)
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			std::string Out;
			std::set<std::string>& Channels = Connected[Connection].Channels;
			for (size_t At = 1; At < Words.size(); ++At)
			{
				Channels.insert(Words.at(At));
				Out += "*3\r\n" + Bulk("subscribe") + Bulk(Words.at(At)) + ":" + std::to_string(Channels.size()) + "\r\n";
			}
			return Out;
		}
		std::string Answer(int Connection, const std::vector<std::string>& Words, bool& bIn);
		void Serve(FTalk& Talk);
	};

	std::string FRedis::FState::Answer(int Connection, const std::vector<std::string>& Words, bool& bIn)
	{
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Heard.push_back(Words);
			if (Instead)
			{
				if (std::optional<std::string> Own = Instead(Words))
				{
					return *Own;
				}
			}
		}
		const std::string Name = Words.empty() ? "" : Words.at(0);
		if (Name == "AUTH")
		{
			bIn = Words.size() == 2 ? User.empty() && Words.at(1) == Password : Words.size() == 3 && Words.at(1) == User && Words.at(2) == Password;
			return bIn ? "+OK\r\n" : "-WRONGPASS invalid username-password pair or user is disabled.\r\n";
		}
		if (!bIn)
		{
			return "-NOAUTH Authentication required.\r\n";
		}
		if (Name == "PING" || Name == "SELECT")
		{
			return Name == "PING" ? "+PONG\r\n" : "+OK\r\n";
		}
		if (Name == "PUBLISH" && Words.size() == 3)
		{
			return ":" + std::to_string(Publish(Words.at(1), Words.at(2))) + "\r\n";
		}
		if (Name == "SUBSCRIBE")
		{
			return Subscribe(Connection, Words);
		}
		return "-ERR unknown command '" + Name + "'\r\n";
	}

	void FRedis::FState::Serve(FTalk& Talk)
	{
		int Connection = 0;
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			Connection = ++Next;
			Connected[Connection];
		}
		bool bIn = Password.empty();
		const int DropsBefore = Drops;
		while (!bStop && Drops == DropsBefore)
		{
			std::deque<std::string> ToSay;
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				ToSay.swap(Connected[Connection].ToSay);
			}
			for (const std::string& One : ToSay)
			{
				Talk.Write(One);
			}
			if (!Talk.Wait(20))
			{
				continue;
			}
			const std::optional<std::vector<std::string>> Words = ReadCommand(Talk);
			if (!Words)
			{
				break;
			}
			Talk.Write(Answer(Connection, *Words, bIn));
		}
		const std::scoped_lock<std::mutex> Lock(Mutex);
		Connected.erase(Connection);
	}

	FRedis::FRedis(std::string InPassword, std::string InUser, bool bTls) noexcept(false)
		: State(std::make_shared<FState>())
	{
		State->Password = std::move(InPassword);
		State->User = std::move(InUser);
		Listener = std::make_unique<FListener>(bTls, [Kept = State](FTalk& Talk)
		{ Kept->Serve(Talk); }, "127.0.0.1", std::nullopt, true);
	}

	FRedis::~FRedis()
	{
		State->bStop = true; // before the listener waits for its connections
		Listener.reset();
	}

	int FRedis::Port() const noexcept
	{
		return Listener->Port;
	}

	std::string FRedis::Certificate() const
	{
		return Listener->Certificate;
	}

	std::vector<std::vector<std::string>> FRedis::Heard() const
	{
		const std::scoped_lock<std::mutex> Lock(State->Mutex);
		return State->Heard;
	}

	void FRedis::Say(const std::string& Channel, const std::string& Message)
	{
		State->Publish(Channel, Message);
	}

	void FRedis::SayRaw(const std::string& Channel, const std::string& Raw)
	{
		State->SayTo(Channel, Raw);
	}

	void FRedis::DropEveryone() noexcept
	{
		++State->Drops;
	}

	void FRedis::AnswerInstead(std::function<std::optional<std::string>(const std::vector<std::string>&)> Answer)
	{
		const std::scoped_lock<std::mutex> Lock(State->Mutex);
		State->Instead = std::move(Answer);
	}

} // namespace Pretend
