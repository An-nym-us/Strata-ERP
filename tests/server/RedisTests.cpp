// Redis, which the servers of one database tell each other through: its address, the commands and answers, being let in, and the
// bridge that tells and hears changes and jobs, with messages that are not the others' and a Redis that goes away and comes back.
#include "Harness.h"
#include "ServerConnection.h"
#include "Strata/Sdk.h"
#include "worlds/PretendMail.h"
#include "worlds/PretendRedis.h"

#include "basics/AppsChanged.h"
#include "basics/JobBell.h"
#include "live/ChangeLog.h"
#include "server/RedisBridge.h"
#include "wire/RedisTalk.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	using Network::FRedisReply;
	using EKind = FRedisReply::EKind;

	// Whether something comes, looked at until it does or a long minute passed: what is to answer is waited for without hurry.
	bool Comes(const std::function<bool()>& Is)
	{
		for (const auto Until = std::chrono::steady_clock::now() + std::chrono::seconds(60); std::chrono::steady_clock::now() < Until; std::this_thread::sleep_for(std::chrono::milliseconds(10)))
		{
			if (Is())
			{
				return true;
			}
		}
		return Is();
	}

	FRedisReply Read(const std::string& Text)
	{
		Network::FRedisTextSource Source(Text);
		FRedisReply Reply = Network::ReadRedisReply(Source);
		CHECK(Source.IsAtEnd());
		return Reply;
	}

	std::string RefusalOf(const std::string& Text)
	{
		try
		{
			Read(Text);
		}
		catch (const Network::FWireError& Problem)
		{
			return Problem.what();
		}
		return "";
	}

	// What a call that talks to Redis is refused with; empty when it is not.
	std::string WireRefusal(const std::function<void()>& Call)
	{
		try
		{
			Call();
		}
		catch (const Network::FWireError& Problem)
		{
			return Problem.what();
		}
		return "";
	}

	std::string AddressRefusal(const std::string& Url)
	{
		try
		{
			Network::ReadRedisAddress(Url);
		}
		catch (const std::invalid_argument& Problem)
		{
			return Problem.what();
		}
		return "";
	}

	Network::FRedisAddress AddressOf(const Pretend::FRedis& Redis, const std::string& Password = "", const std::string& User = "")
	{
		Network::FRedisAddress Address = Network::ReadRedisAddress("redis://127.0.0.1:" + std::to_string(Redis.Port()));
		Address.Password = Password;
		Address.User = User;
		return Address;
	}

	constexpr const char* ServersKey = "what only the servers of one database know";
	// A message as a server of that database sends it on the channel.
	std::string From(const std::string& Channel, const std::string& Message)
	{
		return Server::SealedFor(ServersKey, Channel, Message);
	}

	// What a bridge heard, for a test to look at.
	struct FHeardHere
	{
		FHeardHere() = default;
		FHeardHere(const FHeardHere&) = delete;
		FHeardHere& operator=(const FHeardHere&) = delete;
		FHeardHere(FHeardHere&&) = delete;
		FHeardHere& operator=(FHeardHere&&) = delete;
		~FHeardHere() = default;

		std::mutex Mutex{};
		std::vector<std::pair<Live::FRecordsOf, int64_t>> Changes{};
		std::vector<size_t> Missed{}; // how many changes had been heard by each time it was told that some were not
		int Jobs = 0, Apps = 0;

		Server::FRedisBridge::FHeard Hearing()
		{
			return {.Changes = [this](const Live::FRecordsOf& Changed, int64_t Person)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Changes.emplace_back(Changed, Person);
			},
			        .Job = [this]
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				++Jobs;
			},
			        .Apps = [this]
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				++Apps;
			},
			        .Missed = [this]
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Missed.push_back(Changes.size());
			}};
		}
		size_t MissedCount()
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return Missed.size();
		}
		size_t ChangesCount()
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return Changes.size();
		}
		int JobsCount()
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return Jobs;
		}
		int AppsCount()
		{
			const std::scoped_lock<std::mutex> Lock(Mutex);
			return Apps;
		}
	};

	void AddressTests()
	{
		Run("redis: an address gives the computer, the port and the database, and Redis elsewhere only encrypted", []
		{
			const Network::FRedisAddress Plain = Network::ReadRedisAddress("redis://localhost");
			CHECK_EQ(Plain.Host, "localhost");
			CHECK_EQ(Plain.Port, 6379);
			CHECK_EQ(Plain.Database, 0);
			CHECK(!Plain.bEncrypted);
			const Network::FRedisAddress Full = Network::ReadRedisAddress("rediss://cache.example.com:6380/15");
			CHECK_EQ(Full.Host, "cache.example.com");
			CHECK_EQ(Full.Port, 6380);
			CHECK_EQ(Full.Database, 15);
			CHECK(Full.bEncrypted);
			CHECK_EQ(Network::ReadRedisAddress("redis://[::1]:7000/0").Host, "::1");
			CHECK_EQ(Network::ReadRedisAddress("redis://127.0.0.1:1/1").Port, 1);
			CHECK_EQ(Network::ReadRedisAddress("redis://127.0.0.1:65535").Port, 65535);
			CHECK(Strata::HasPart(AddressRefusal("redis://cache.example.com"), "rediss://"));
			CHECK(Strata::HasPart(AddressRefusal("redis://strata:secret@localhost"), "redis_password"));
			CHECK_EQ(Network::ReadRedisAddress("redis://[::1]").Port, 6379); // brackets and no port
			for (const char* Wrong : {"http://localhost", "localhost:6379", "redis", "rediss"})
			{
				CHECK(Strata::HasPart(AddressRefusal(Wrong), "begins with"));
			}
			for (const char* Wrong : {"redis://localhost:0", "redis://localhost:65536", "redis://localhost:x"})
			{
				CHECK(Strata::HasPart(AddressRefusal(Wrong), "port"));
			}
			for (const char* Wrong : {"redis://localhost/16", "redis://localhost/-1", "redis://localhost/a"})
			{
				CHECK(Strata::HasPart(AddressRefusal(Wrong), "database"));
			}
			for (const char* Wrong : {"redis://", "rediss://", "rediss:///3", "redis://[::1", "rediss://[ab", "rediss://ab]", "redis://local host", "redis://::1"})
			{
				CHECK(Strata::HasPart(AddressRefusal(Wrong), "names no computer"));
			}
		});

		Run("redis: a command is a list of counted values, so no value is read as a command", []
		{
			CHECK_EQ(Network::RedisCommand({}), "*0\r\n");
			CHECK_EQ(Network::RedisCommand({"PUBLISH", "a b", "x\r\n*1\r\n$8\r\nFLUSHALL\r\n"}), "*3\r\n$7\r\nPUBLISH\r\n$3\r\na b\r\n$21\r\nx\r\n*1\r\n$8\r\nFLUSHALL\r\n\r\n");
			CHECK_EQ(Network::RedisCommand({""}), "*1\r\n$0\r\n\r\n");
		});
	}

	void ReplyTests()
	{
		Run("redis: every kind of answer is read, nothing as nothing", []
		{
			CHECK(Read("+OK\r\n").Kind == EKind::Text);
			CHECK_EQ(Read("+OK\r\n").Text, "OK");
			CHECK(Read("-ERR no\r\n").Kind == EKind::Problem);
			CHECK_EQ(Read(":-42\r\n").Number, -42);
			CHECK_EQ(Read("$5\r\na\r\nbc\r\n").Text, "a\r\nbc");
			CHECK_EQ(Read("$0\r\n\r\n").Text, "");
			CHECK(Read("$-1\r\n").Kind == EKind::Nothing);
			CHECK(Read("*-1\r\n").Kind == EKind::Nothing);
			CHECK_EQ(Read("+OK\n").Text, "OK");                                       // a line may end without its \r
			CHECK_EQ(Read("+" + std::string(1023, 'a') + "\r\n").Text.size(), 1023U); // the longest line
			Network::FRedisTextSource TwoAnswers("+OK\r\n+OK\r\n");
			Network::ReadRedisReply(TwoAnswers);
			CHECK(!TwoAnswers.IsAtEnd());
			const FRedisReply List = Read("*3\r\n$7\r\nmessage\r\n*1\r\n:1\r\n*0\r\n");
			CHECK(List.Kind == EKind::List);
			CHECK_EQ(List.Items.size(), 3U);
			CHECK_EQ(List.Items.at(1).Items.at(0).Number, 1);
			CHECK(List.Items.at(2).Items.empty());
		});

		Run("redis: an answer that is wrong, too long, too many or too deep is refused", []
		{
			CHECK(Strata::HasPart(RefusalOf("\r\n"), "empty line"));
			CHECK(Strata::HasPart(RefusalOf("?x\r\n"), "not its protocol"));
			CHECK(Strata::HasPart(RefusalOf(":x\r\n"), "no number"));
			CHECK(Strata::HasPart(RefusalOf("$-2\r\n"), "bigger"));
			CHECK(Strata::HasPart(RefusalOf("$3\r\nabcd\r\n"), "longer than it said"));
			CHECK(Strata::HasPart(RefusalOf("$9\r\nabc\r\n"), "less than it said"));
			CHECK(Strata::HasPart(RefusalOf("+OK"), "without an end"));
			CHECK(Strata::HasPart(RefusalOf("+" + std::string(2000, 'a') + "\r\n"), "without an end"));
			CHECK(Strata::HasPart(RefusalOf("$" + std::to_string(Network::RedisMostBytes) + "\r\n"), "bigger"));
			CHECK(Strata::HasPart(RefusalOf("*" + std::to_string(Network::RedisMostItems + 1) + "\r\n"), "too long"));
			CHECK(Strata::HasPart(RefusalOf("*-2\r\n"), "too long"));
			std::string Deep;
			for (size_t Level = 0; Level <= Network::RedisMostDepth; ++Level)
			{
				Deep += "*1\r\n";
			}
			CHECK(Strata::HasPart(RefusalOf(Deep + ":1\r\n"), "too deep"));
			CHECK(RefusalOf(Deep.substr(4) + ":1\r\n").empty());                                        // one less is read
			CHECK(RefusalOf(Deep.substr(4) + "$1\r\na\r\n").empty());                                   // and a value as deep: only lists go no deeper
			CHECK(Strata::HasPart(RefusalOf("+" + std::string(1024, 'a') + "\r\n"), "without an end")); // one more than the longest
			CHECK(Strata::HasPart(RefusalOf("$3\r\nabc"), "without an end"));                           // all it said came, then the end did not
			// The whole answer may be RedisMostBytes long, its lines counted with its values: up to it is read, beyond it is not.
			const size_t AllOf = Network::RedisMostBytes - std::to_string(Network::RedisMostBytes).size() - 1; // a value that fills it with its count line
			CHECK(RefusalOf("$" + std::to_string(AllOf) + "\r\n" + std::string(AllOf, 'a') + "\r\n").empty());
			CHECK(Strata::HasPart(RefusalOf("$" + std::to_string(AllOf + 1) + "\r\n"), "bigger"));
			const size_t Before = Network::RedisMostBytes - 2 - (std::to_string(Network::RedisMostBytes).size() + 1) - 20; // leaves 20 for the next line
			const std::string Filling = "*2\r\n$" + std::to_string(Before) + "\r\n" + std::string(Before, 'a') + "\r\n";
			CHECK(RefusalOf(Filling + "+" + std::string(19, 'a') + "\r\n").empty());
			CHECK(Strata::HasPart(RefusalOf(Filling + "+" + std::string(20, 'a') + "\r\n"), "more than Strata asks for"));
			const std::string Half = "$" + std::to_string(Network::RedisMostBytes / 2) + "\r\n" + std::string(Network::RedisMostBytes / 2, 'a') + "\r\n";
			CHECK(Strata::HasPart(RefusalOf("*2\r\n" + Half + Half), "bigger")); // all of an answer counts, not each value
		});
	}

	void ConnectionTests()
	{
		Run("redis: Strata is let in with the password, by its user when there is one, then on its database", []
		{
			const Pretend::FRedis Redis("pw", "strata");
			Network::FRedisAddress Address = AddressOf(Redis, "pw", "strata");
			Address.Database = 3;
			Network::FRedisConnection Connection(Address, std::chrono::seconds(30));
			CHECK_EQ(Connection.Ask({"PING"}).Text, "PONG");
			const std::vector<std::vector<std::string>> Heard = Redis.Heard();
			CHECK((Heard.at(0) == std::vector<std::string>{"AUTH", "strata", "pw"}));
			CHECK((Heard.at(1) == std::vector<std::string>{"SELECT", "3"}));
			const Pretend::FRedis Open;
			Network::FRedisConnection ToOpen(AddressOf(Open), std::chrono::seconds(30));
			ToOpen.Ask({"PING"});
			CHECK((Open.Heard() == std::vector<std::vector<std::string>>{{"PING"}})); // no AUTH without a password, no SELECT of 0
		});

		Run("redis: a wrong password, none, or a refused command is said, and never the password", []
		{
			const Pretend::FRedis Redis("right");
			Network::ETrouble Trouble = Network::ETrouble::Later;
			const std::string Wrong = WireRefusal([&]
			{
				try
				{
					Network::FRedisConnection const Connection(AddressOf(Redis, "wrong"), std::chrono::seconds(30));
				}
				catch (const Network::FWireError& Problem)
				{
					Trouble = Problem.Trouble();
					throw;
				}
			});
			CHECK(Trouble == Network::ETrouble::Login);
			CHECK(Strata::HasPart(Wrong, "WRONGPASS"));
			CHECK(!Strata::HasPart(Wrong, "wrong"));
			Network::FRedisConnection Without(AddressOf(Redis), std::chrono::seconds(30));
			CHECK(Strata::HasPart(WireRefusal([&]
			{ Without.Ask({"PING"}); }),
			                      "Redis refused PING: NOAUTH"));
			Network::FRedisConnection Within(AddressOf(Redis, "right"), std::chrono::seconds(30));
			CHECK(Strata::HasPart(WireRefusal([&]
			{ Within.Ask({"NOSUCH"}); }),
			                      "unknown command"));
			CHECK_EQ(Within.Ask({"PING"}).Text, "PONG"); // the connection goes on after a refusal
		});

		Run("redis: one encrypted with a certificate of its own is trusted only when it is given", []
		{
			const Pretend::FRedis Redis("", "", true);
			Network::FRedisAddress Address = Network::ReadRedisAddress("rediss://localhost:" + std::to_string(Redis.Port()));
			CHECK(!WireRefusal([&]
			{ const Network::FRedisConnection Untrusted(Address, std::chrono::seconds(30)); })
			           .empty());
			Address.Certificate = Redis.Certificate();
			Network::FRedisConnection Connection(Address, std::chrono::seconds(30));
			CHECK_EQ(Connection.Ask({"PING"}).Text, "PONG");
		});
	}

	void BridgeTests()
	{
		Run("redis: the servers of one database hear each other's changes and jobs, not their own and not another database's", []
		{
			const Pretend::FRedis Redis("pw");
			FHeardHere AtFirst;
			FHeardHere AtSecond;
			FHeardHere AtOther;
			Server::FRedisBridge First(AddressOf(Redis, "pw"), "acme", ServersKey, AtFirst.Hearing());
			Server::FRedisBridge Second(AddressOf(Redis, "pw"), "acme", ServersKey, AtSecond.Hearing());
			Server::FRedisBridge Other(AddressOf(Redis, "pw"), "globex", ServersKey, AtOther.Hearing());
			CHECK(Comes([&]() noexcept
			{ return First.IsListening() && Second.IsListening() && Other.IsListening(); }));
			First.TellChanges({{"res.partner", {1, 2}}, {"sale.order", {0}}}, 7);
			First.TellJob();
			First.TellApps();
			CHECK(Comes([&]
			{ return AtSecond.ChangesCount() == 1 && AtSecond.JobsCount() == 1 && AtSecond.AppsCount() == 1; }));
			CHECK((AtSecond.Changes.at(0).first == Live::FRecordsOf{{"res.partner", {1, 2}}, {"sale.order", {0}}}));
			CHECK_EQ(AtSecond.Changes.at(0).second, 7);
			Second.TellJob(); // the last: once the first heard it, all before it were heard, or not, by everybody
			CHECK(Comes([&]
			{ return AtFirst.JobsCount() == 1; }));
			CHECK_EQ(AtFirst.ChangesCount() + static_cast<size_t>(AtFirst.AppsCount()), 0U);
			CHECK_EQ(AtOther.ChangesCount() + static_cast<size_t>(AtOther.JobsCount()) + static_cast<size_t>(AtOther.AppsCount()), 0U);
			for (const auto Missed : {AtFirst.MissedCount(), AtSecond.MissedCount(), AtOther.MissedCount()})
			{
				CHECK_EQ(Missed, 1U); // what was said before it listened, and nothing since
			}
		});

		Run("redis: a message that is not another server's changes is not heard, and one of another server's that cannot be read says that some were missed", []
		{
			Pretend::FRedis Redis;
			FHeardHere Here;
			Server::FRedisBridge Bridge(AddressOf(Redis), "acme", ServersKey, Here.Hearing());
			CHECK(Comes([&]() noexcept
			{ return Bridge.IsListening(); }));
			std::string TooManyIds = "1";
			for (size_t Count = 0; Count < 10000; ++Count)
			{
				TooManyIds += ",1";
			}
			for (const std::string& Wrong : {std::string("not json"), std::string("[]"), std::string(R"({"person": 1, "changes": {"res.partner": [1]}})"),
			                                 std::string(R"({"from": 5, "person": 1, "changes": {"res.partner": [1]}})"), std::string(R"({"from": "x", "changes": {"res.partner": [1]}})"),
			                                 std::string(R"({"from": "x", "person": 1, "changes": []})"), std::string(R"({"from": "x", "person": 1, "changes": {"Res Partner": [1]}})"),
			                                 std::string(R"({"from": "x", "person": 1, "changes": {"res.partner": [-1]}})"), std::string(R"({"from": "x", "person": 1, "changes": {"res.partner": ["1"]}})"),
			                                 std::string(R"({"from": "x", "person": 1, "changes": {"res.partner": 1}})"), R"({"from": "x", "person": 1, "changes": {"res.partner": [)" + TooManyIds + "]}}",
			                                 std::string(R"({"from": "x", "person": 1, "changes": {")") + std::string(65, 'a') + R"(": [1]}})"})
			{
				Redis.Say("strata:acme:changes", From("strata:acme:changes", Wrong));
			}
			Redis.Say("strata:acme:jobs", From("strata:acme:jobs", "not json"));
			Redis.Say("strata:acme:changes", From("strata:acme:changes", R"({"from": "x", "person": 3, "changes": {"res.partner": [4]}})")); // the last, and heard
			CHECK(Comes([&]
			{ return Here.ChangesCount() > 0; })); // and all before it, which came in order on the one connection
			CHECK_EQ(Here.ChangesCount(), 1U);
			CHECK((Here.Changes.at(0).first == Live::FRecordsOf{{"res.partner", {4}}}));
			CHECK_EQ(Here.JobsCount(), 0);
			CHECK_EQ(Here.MissedCount(), 9U); // the eight that say they are "x"'s, and when it began to listen
		});

		Run("redis: what is not sealed by a server of this database, for this channel, is let be (563)", []
		{
			Pretend::FRedis Redis;
			FHeardHere Here;
			FHeardHere Elsewhere;
			Server::FRedisBridge Bridge(AddressOf(Redis), "acme", ServersKey, Here.Hearing());
			Server::FRedisBridge Namesake(AddressOf(Redis), "acme", "another installation's", Elsewhere.Hearing()); // whose database has the same name
			CHECK(Comes([&]() noexcept
			{ return Bridge.IsListening() && Namesake.IsListening(); }));
			const std::string Jobs = "strata:acme:jobs";
			const std::string Job = R"({"from": "x"})";
			const std::string Good = From(Jobs, Job);
			CHECK_EQ(Server::OpenedFrom(ServersKey, Jobs, Good), Job);
			for (const std::string& Wrong : {Job, std::string(), Good.substr(0, 63), Good.substr(0, 64), Good + " ", std::string(64, '0') + Job, From("strata:acme:apps", Job)})
			{
				CHECK_EQ(Server::OpenedFrom(ServersKey, Jobs, Wrong), "");
				Redis.Say(Jobs, Wrong);
			}
			Namesake.TellJob();
			Namesake.TellApps();
			CHECK(Comes([&]
			{
				const std::vector<std::vector<std::string>> Heard = Redis.Heard();
				return std::ranges::count_if(Heard, [](const std::vector<std::string>& Words)
				{ return Words.at(0) == "PUBLISH"; }) == 2;
			}));
			Redis.Say(Jobs, Good); // the last, and heard
			CHECK(Comes([&]
			{ return Here.JobsCount() > 0; }));
			CHECK(Here.JobsCount() == 1 && Here.AppsCount() == 0 && Here.ChangesCount() == 0);
			CHECK_EQ(Elsewhere.JobsCount(), 0);
		});

		Run("redis: messages at the limits: as many ids and models as may be, and one more", []
		{
			const std::string ThisServer = "me";
			std::string Ids = "0";
			for (int Id = 1; Id < 10000; ++Id)
			{
				Ids += "," + std::to_string(Id);
			}
			CHECK(Server::ChangesInMessage(R"({"from": "x", "person": 0, "changes": {"a": [)" + Ids + "]}}", ThisServer).has_value());
			CHECK(!Server::ChangesInMessage(R"({"from": "x", "person": 0, "changes": {"a": [)" + Ids + R"(], "b": [1]}})", ThisServer).has_value());
			std::string Models;
			for (int Model = 0; Model < 256; ++Model)
			{
				Models += std::string(Model ? "," : "") + "\"m" + std::to_string(Model) + "\": []";
			}
			CHECK(Server::ChangesInMessage(R"({"from": "x", "person": 0, "changes": {)" + Models + "}}", ThisServer).has_value());
			CHECK(!Server::ChangesInMessage(R"({"from": "x", "person": 0, "changes": {)" + Models + R"(, "n": []}})", ThisServer).has_value());
			CHECK(Server::ChangesInMessage(R"({"from": "x", "person": 0, "changes": {")" + std::string(64, 'a') + R"(": [1]}})", ThisServer).has_value());
			CHECK(!Server::ChangesInMessage(R"({"from": "me", "person": 0, "changes": {"a": [1]}})", ThisServer).has_value());
			for (const auto& [Model, bMayBe] : std::vector<std::pair<std::string, bool>>{{"_z.0", true}, {"a9", true}, {"", false}, {"a-b", false}, {"aB", false}, {"a b", false}, {"a`", false}, {"a{", false}, {"a:", false}, {"a/", false}, {"\xC3\xA9", false}})
			{ // the letters beside those a name is made of, too
				CHECK_EQ(Server::ChangesInMessage(R"({"from": "x", "person": 0, "changes": {")" + Model + R"(": [1]}})", ThisServer).has_value(), bMayBe);
			}
			CHECK(Server::IsFromAnother(R"({"from": "x"})", ThisServer));
			CHECK(!Server::IsFromAnother(R"({"from": "me"})", ThisServer));
			CHECK(!Server::IsFromAnother(R"({"from": null})", ThisServer));
		});

		Run("redis: what Redis pushes that is not a message of another server on these channels is let be", []
		{
			Pretend::FRedis Redis;
			FHeardHere Here;
			Server::FRedisBridge Bridge(AddressOf(Redis), "acme", ServersKey, Here.Hearing());
			CHECK(Comes([&]() noexcept
			{ return Bridge.IsListening(); }));
			const std::string Jobs = "strata:acme:jobs";
			const std::string Changes = "strata:acme:changes";
			const std::string Apps = "strata:acme:apps";
			const auto Bulk = [](const std::string& Text)
			{ return "$" + std::to_string(Text.size()) + "\r\n" + Text + "\r\n"; };
			const std::string Job = From(Jobs, R"({"from": "x"})");
			const std::string Change = From(Changes, R"({"from": "x", "person": 1, "changes": {"res.partner": [1]}})");
			for (const std::string& Raw : {std::string("+OK\r\n"), "*2\r\n" + Bulk("message") + Bulk(Jobs), "*3\r\n" + Bulk("pmessage") + Bulk(Jobs) + Bulk(Job),
			                               "*3\r\n" + Bulk("pmessage") + Bulk(Changes) + Bulk(Change), "*3\r\n:1\r\n" + Bulk(Jobs) + Bulk(Job),
			                               "*3\r\n" + Bulk("message") + ":1\r\n" + Bulk(Job), "*3\r\n" + Bulk("message") + Bulk(Jobs) + ":1\r\n",
			                               "*3\r\n" + Bulk("message") + Bulk("strata:other:jobs") + Bulk(From("strata:other:jobs", R"({"from": "x"})")), "*4\r\n" + Bulk("message") + Bulk(Jobs) + Bulk(Job) + Bulk(Job),
			                               "*3\r\n" + Bulk("pmessage") + Bulk(Apps) + Bulk(Job), "*3\r\n" + Bulk("message") + Bulk(Apps) + Bulk(From(Apps, "not json"))})
			{
				Redis.SayRaw(Jobs, Raw);
			}
			Redis.Say(Jobs, Job); // the last, and heard
			CHECK(Comes([&]
			{ return Here.JobsCount() > 0; }));
			CHECK_EQ(Here.JobsCount(), 1);
			CHECK_EQ(Here.ChangesCount(), 0U);
			CHECK_EQ(Here.AppsCount(), 0);
			CHECK_EQ(Here.MissedCount(), 1U);
		});

		Run("redis: the bridge listens once Redis has said both channels are subscribed", []
		{
			Pretend::FRedis Redis;
			const auto Bulk = [](const std::string& Text)
			{ return "$" + std::to_string(Text.size()) + "\r\n" + Text + "\r\n"; };
			Redis.AnswerInstead([&](const std::vector<std::string>& Words) -> std::optional<std::string>
			{
				if (Words.empty() || Words.at(0) != "SUBSCRIBE")
				{
					return std::nullopt;
				}
				// One channel said twice, then a job: what is heard after it was read after both
				return "*3\r\n" + Bulk("subscribe") + Bulk(Words.at(1)) + ":1\r\n*3\r\n" + Bulk("subscribe") + Bulk(Words.at(1)) + ":1\r\n*3\r\n" + Bulk("message") + Bulk(Words.at(2)) +
				       Bulk(From(Words.at(2), R"({"from": "x"})"));
			});
			FHeardHere Here;
			Server::FRedisBridge const Bridge(AddressOf(Redis), "acme", ServersKey, Here.Hearing());
			CHECK(Comes([&]
			{ return Here.JobsCount() == 1; }));
			CHECK(!Bridge.IsListening());
			CHECK_EQ(Here.MissedCount(), 0U); // more may be missed until it listens to all
		});

		Run("redis: a message Redis refuses is told again when it takes it, and of too many waiting the oldest are let go, which the others are told first", []
		{
			Pretend::FRedis Redis;
			std::atomic<bool> bRefusing = false;
			std::atomic<int> Refused = 0;
			Redis.AnswerInstead([&](const std::vector<std::string>& Words) -> std::optional<std::string>
			{
				if (bRefusing && !Words.empty() && Words.at(0) == "PUBLISH")
				{
					++Refused;
					return std::string("-ERR busy\r\n");
				}
				return std::nullopt;
			});
			FHeardHere Here;
			FHeardHere Unheard;
			Server::FRedisBridge Listening(AddressOf(Redis), "acme", ServersKey, Here.Hearing());
			Server::FRedisBridge Telling(AddressOf(Redis), "acme", ServersKey, Unheard.Hearing());
			CHECK(Comes([&]() noexcept
			{ return Listening.IsListening() && Telling.IsListening(); }));
			std::vector<size_t> Missed{0};   // when it began to listen
			for (const int Lost : {0, 1, 2}) // as many as are kept, one more, and two
			{
				const size_t Before = Here.ChangesCount();
				Refused = 0;
				bRefusing = true;
				for (int Id = 0; Id < 1000 + Lost; ++Id)
				{
					Telling.TellChanges({{"res.partner", {Id}}}, 1);
				}
				CHECK(Comes([&]() noexcept
				{ return Refused > 0; }));
				bRefusing = false;
				CHECK(Comes([&]
				{ return Here.ChangesCount() == Before + 1000; }));
				if (Lost > 0)
				{
					Missed.push_back(Before); // said before all that were kept, and once
				}
				const std::scoped_lock<std::mutex> Lock(Here.Mutex);
				CHECK((Here.Changes.at(Before).first == Live::FRecordsOf{{"res.partner", {Lost}}})); // those before it were let go
				CHECK((Here.Changes.back().first == Live::FRecordsOf{{"res.partner", {int64_t{999} + Lost}}}));
				CHECK(Here.Missed == Missed);
			}
			CHECK_EQ(Unheard.MissedCount(), 1U); // it knows what it did itself
		});

		Run("redis: what still waits when a server stops is not told any more, but that there was some is; where nothing waits nothing is said", []
		{
			Pretend::FRedis Redis;
			std::atomic<bool> bRefused = false;
			Redis.AnswerInstead([&](const std::vector<std::string>& Words) -> std::optional<std::string>
			{
				if (Words.size() == 3 && Words.at(0) == "PUBLISH" && Strata::HasPart(Words.at(2), "res.partner"))
				{
					bRefused = true;
					return std::string("-ERR busy\r\n");
				}
				return std::nullopt;
			});
			FHeardHere Here;
			Server::FRedisBridge Listening(AddressOf(Redis), "acme", ServersKey, Here.Hearing());
			CHECK(Comes([&]() noexcept
			{ return Listening.IsListening(); }));
			for (const bool bWaits : {false, true})
			{
				const int Before = Here.JobsCount();
				FHeardHere Unheard;
				{
					Server::FRedisBridge Stopping(AddressOf(Redis), "acme", ServersKey, Unheard.Hearing());
					Stopping.TellJob();
					CHECK(Comes([&]
					{ return Here.JobsCount() == Before + 1; }));
					if (bWaits)
					{
						Stopping.TellChanges({{"res.partner", {1}}}, 1);
						CHECK(Comes([&]() noexcept
						{ return bRefused.load(); }));
					}
				}
				Redis.Say("strata:acme:jobs", From("strata:acme:jobs", R"({"from": "x"})")); // after anything the one that stopped said
				CHECK(Comes([&]
				{ return Here.JobsCount() == Before + 2; }));
				CHECK(Comes([&]
				{ return Here.MissedCount() == (bWaits ? 2U : 1U); })); // the first when it began to listen; the other waited for, as Redis may be slow to take it
			}
			CHECK_EQ(Here.ChangesCount(), 0U);
		});

		Run("redis: where Redis says nothing it is asked whether it is there, and one that does not answer is listened to anew", []
		{
			std::atomic<bool> bSilent = false; // both before Redis, which may still be asked as the test ends
			std::atomic<int> Asked = 0;
			Pretend::FRedis Redis;
			Redis.AnswerInstead([&](const std::vector<std::string>& Words) -> std::optional<std::string>
			{
				if (Words.empty() || Words.at(0) != "PING")
				{
					return std::nullopt;
				}
				++Asked;
				return bSilent ? std::optional<std::string>("") : std::nullopt;
			});
			Server::GRedisAskedAfterMs = 20;
			Server::GRedisGivenUpAfterMs = 36'000'000; // ten hours: one that answers is not given up, however late it does
			FHeardHere Here;
			{
				Server::FRedisBridge const Bridge(AddressOf(Redis), "acme", ServersKey, Here.Hearing());
				CHECK(Comes([&]() noexcept
				{ return Asked >= 3; })); // after each answer once more
				CHECK(Bridge.IsListening());
				CHECK_EQ(Here.MissedCount(), 1U);
				bSilent = true;
				Server::GRedisGivenUpAfterMs = 20;
				CHECK(Comes([&]
				{ return Here.MissedCount() >= 2; }));
			}
			Server::GRedisAskedAfterMs = 10'000;
			Server::GRedisGivenUpAfterMs = 5'000;
		});

		Run("redis: away, telling waits for nothing; back, the bridge listens and tells again", []
		{
			const Pretend::FNobody Away;
			FHeardHere Here;
			{
				Server::FRedisBridge Lost(Network::ReadRedisAddress("redis://127.0.0.1:" + std::to_string(Away.Port)), "acme", ServersKey, Here.Hearing());
				const auto Began = std::chrono::steady_clock::now();
				for (int Count = 0; Count < 2000; ++Count) // more than are kept: the oldest are let go
				{
					Lost.TellChanges({{"res.partner", {Count}}}, 1);
				}
				CHECK(std::chrono::steady_clock::now() - Began < std::chrono::seconds(30)); // untested (always so): only how long handing over takes
				CHECK(!Lost.IsListening());
			}
			Pretend::FRedis Redis;
			FHeardHere Second;
			Server::FRedisBridge First(AddressOf(Redis), "acme", ServersKey, Here.Hearing());
			Server::FRedisBridge Listening(AddressOf(Redis), "acme", ServersKey, Second.Hearing());
			CHECK(Comes([&]() noexcept
			{ return First.IsListening() && Listening.IsListening(); }));
			const size_t Missed = Second.MissedCount();
			Redis.DropEveryone(); // Redis started again
			CHECK(Comes([&]
			{ return Second.MissedCount() > Missed; })); // what was said meanwhile nobody heard
			CHECK(Comes([&]() noexcept
			{ return Listening.IsListening() && First.IsListening(); }));
			First.TellJob();
			CHECK(Comes([&]
			{ return Second.JobsCount() == 1; }));
		});
	}

	void TellingTests()
	{
		Run("redis: the change log tells the others of this server's changes alone, and keeps theirs", []
		{
			std::vector<int64_t> Told;
			Live::Changes().TellOthersBy([&](const Live::FRecordsOf& Changed, int64_t Person)
			{
				Told.push_back(Person);
				CHECK((Changed.at("res.partner") == std::vector<int64_t>{5}));
			});
			CHECK(Live::Changes().IsListening()); // kept even before a screen asks: the others are told
			const std::string Place = Live::Changes().Place();
			Live::Changes().Add({{"res.partner", {5}}}, 2);
			Live::Changes().AddFromElsewhere({{"res.partner", {5}}}, 3);
			CHECK((Told == std::vector<int64_t>{2}));
			CHECK((Live::Changes().Since(Place, "res.partner") == std::vector<int64_t>{5, 5}));
			CHECK(Live::Changes().HasFrom(3, Place, "res.partner"));
			Live::Changes().TellOthersBy(nullptr);
			Live::Changes().Add({{"res.partner", {5}}}, 4);
			CHECK_EQ(Told.size(), 1U);
		});

		Run("redis: the job bell tells the others of a job saved here, not of one they told", []
		{
			int Told = 0;
			Core::JobBell::TellOthersBy([&]() noexcept
			{ ++Told; });
			Core::JobBell::Ring();
			Core::JobBell::Wait(std::chrono::milliseconds(0)); // it rang: no wait
			Core::JobBell::RingHere();
			const auto Began = std::chrono::steady_clock::now();
			Core::JobBell::Wait(std::chrono::seconds(60)); // rung here too: whoever waits looks at once
			CHECK(std::chrono::steady_clock::now() - Began < std::chrono::seconds(30));
			CHECK_EQ(Told, 1);
			Core::JobBell::TellOthersBy(nullptr);
			Core::JobBell::Ring();
			CHECK_EQ(Told, 1);
		});

		Run("redis: a server started with Redis tells through it and hears from it, by its name and password, encrypted", []
		{
			const Pretend::FRedis Redis("secret", "strata", true);
			const std::filesystem::path Trusted = OwnTempPath("redis_ca");
			std::ofstream(Trusted) << Redis.Certificate();
			Server::FRedisSetting Setting;
			Setting.Address = "rediss://localhost:" + std::to_string(Redis.Port());
			Setting.User = "strata";
			Setting.Password = "secret";
			Setting.TrustedFile = Trusted.string();
			CHECK(!Server::BridgeThroughRedis({}, "acme", ServersKey));
			Network::FRedisAddress Same = Network::ReadRedisAddress(Setting.Address);
			Same.User = Setting.User;
			Same.Password = Setting.Password;
			Same.Certificate = Redis.Certificate();
			FHeardHere Other;
			Server::FRedisBridge Listening(Same, "acme", ServersKey, Other.Hearing());
			CHECK(Comes([&]() noexcept
			{ return Listening.IsListening(); }));
			{
				Live::Changes().Listen();
				const std::string Older = Live::Changes().Place();
				CHECK(Live::Changes().Since(Older, "res.partner").has_value());
				const std::unique_ptr<Server::FRedisBridge> Bridge = Server::BridgeThroughRedis(Setting, "acme", ServersKey);
				CHECK(Comes([&]() noexcept
				{ return Bridge->IsListening(); }));
				// When it began to listen, and as this server came, which may have changed some before.
				CHECK(Comes([&]
				{ return Other.MissedCount() == 2; }));
				CHECK(!Live::Changes().Since(Older, "res.partner")); // the others may have changed some before they were heard
				const std::string Place = Live::Changes().Place();
				Live::Changes().Add({{"res.partner", {8}}}, 1);
				CHECK(Comes([&]
				{ return Other.ChangesCount() == 1; }));
				Listening.TellChanges({{"sale.order", {9}}}, 2);
				CHECK(Comes([&]
				{ return Live::Changes().Since(Place, "sale.order") == std::vector<int64_t>{9}; }));
				Core::AppsChanged::Tell(); // apps changed here: the other is told
				CHECK(Comes([&]
				{ return Other.AppsCount() == 1; }));
				Core::AppsChanged::TakeHeard();
				Listening.TellApps(); // changed there: this server looks
				CHECK(Comes([&]() noexcept
				{ return Core::AppsChanged::TakeHeard(); }));
				Core::JobBell::Ring(); // a job saved here
				CHECK(Comes([&]
				{ return Other.JobsCount() == 1; }));
				Core::JobBell::Wait(std::chrono::milliseconds(0)); // what rang here is taken
				Listening.TellJob();                               // one saved there
				const auto Began = std::chrono::steady_clock::now();
				Core::JobBell::Wait(std::chrono::seconds(60)); // rung here by what was heard: whoever waits looks at once
				CHECK(std::chrono::steady_clock::now() - Began < std::chrono::seconds(30));
			}
			std::filesystem::remove(Trusted);
			Live::Changes().Add({{"res.partner", {10}}}, 1); // the bridge has gone, and with it the telling
			Core::AppsChanged::Tell();
			FHeardHere MarkerHeard;
			Server::FRedisBridge Marker(Same, "acme", ServersKey, MarkerHeard.Hearing());
			Marker.TellJob(); // told after anything the gone bridge could have told
			CHECK(Comes([&]
			{ return Other.JobsCount() == 2; }));
			CHECK_EQ(Other.ChangesCount(), 1U);
			CHECK_EQ(Other.AppsCount(), 1);
		});
	}

	void ServerRedisTestsEach()
	{
		AddressTests();
		ReplyTests();
		ConnectionTests();
		BridgeTests();
		TellingTests();
	}
} // namespace

extern const FArea ServerRedisTests;
constinit const FArea ServerRedisTests("redis", {}, ServerRedisTestsEach);
