// Redis, which the servers of one database tell each other through: its address, the commands and answers, being let in, and the
// bridge that tells and hears changes and jobs, with messages that are not the others' and a Redis that goes away and comes back.
#include "Harness.h"
#include "worlds/PretendRedis.h"

#include "basics/AppsChanged.h"
#include "basics/JobBell.h"
#include "live/ChangeLog.h"
#include "server/RedisBridge.h"
#include "wire/RedisTalk.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace Strata;
using namespace std::chrono_literals;

namespace
{
	using Network::FRedisReply;
	using EKind = FRedisReply::EKind;

	// Whether something comes, looked at until it does or a long minute passed: what is to answer is waited for without hurry.
	bool Comes(const std::function<bool()>& Is)
	{
		for (const auto Until = std::chrono::steady_clock::now() + 60s; std::chrono::steady_clock::now() < Until; std::this_thread::sleep_for(10ms))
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

	// What a bridge heard, for a test to look at.
	struct FHeardHere
	{
		std::mutex Mutex;
		std::vector<std::pair<Live::FRecordsOf, int64_t>> Changes;
		int Jobs = 0, Apps = 0;
		std::vector<std::pair<std::string, bool>> Logins;

		Server::FRedisBridge::FHeard Hearing()
		{
			return {[this](const Live::FRecordsOf& Changed, int64_t Person)
			{
				const std::lock_guard Lock(Mutex);
				Changes.emplace_back(Changed, Person);
			}, [this]
			{
				const std::lock_guard Lock(Mutex);
				++Jobs;
			}, [this](const std::string& KeyHash, bool bRight)
			{
				const std::lock_guard Lock(Mutex);
				Logins.emplace_back(KeyHash, bRight);
			}, [this]
			{
				const std::lock_guard Lock(Mutex);
				++Apps;
			}};
		}
		size_t ChangesCount()
		{
			const std::lock_guard Lock(Mutex);
			return Changes.size();
		}
		size_t LoginsCount()
		{
			const std::lock_guard Lock(Mutex);
			return Logins.size();
		}
		int JobsCount()
		{
			const std::lock_guard Lock(Mutex);
			return Jobs;
		}
		int AppsCount()
		{
			const std::lock_guard Lock(Mutex);
			return Apps;
		}
	};
} // namespace

static void AddressTests()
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
		CHECK(AddressRefusal("redis://cache.example.com").find("rediss://") != std::string::npos);
		CHECK(AddressRefusal("redis://strata:secret@localhost").find("redis_password") != std::string::npos);
		CHECK_EQ(Network::ReadRedisAddress("redis://[::1]").Port, 6379); // brackets and no port
		for (const std::string& Wrong : {"http://localhost", "localhost:6379", "redis", "rediss"})
		{
			CHECK(AddressRefusal(Wrong).find("begins with") != std::string::npos);
		}
		for (const std::string& Wrong : {"redis://localhost:0", "redis://localhost:65536", "redis://localhost:x"})
		{
			CHECK(AddressRefusal(Wrong).find("port") != std::string::npos);
		}
		for (const std::string& Wrong : {"redis://localhost/16", "redis://localhost/-1", "redis://localhost/a"})
		{
			CHECK(AddressRefusal(Wrong).find("database") != std::string::npos);
		}
		for (const std::string& Wrong : {"redis://", "rediss://", "rediss:///3", "redis://[::1", "rediss://[ab", "rediss://ab]", "redis://local host", "redis://::1"})
		{
			CHECK(AddressRefusal(Wrong).find("names no computer") != std::string::npos);
		}
	});

	Run("redis: a command is a list of counted values, so no value is read as a command", []
	{
		CHECK_EQ(Network::RedisCommand({}), "*0\r\n");
		CHECK_EQ(Network::RedisCommand({"PUBLISH", "a b", "x\r\n*1\r\n$8\r\nFLUSHALL\r\n"}), "*3\r\n$7\r\nPUBLISH\r\n$3\r\na b\r\n$21\r\nx\r\n*1\r\n$8\r\nFLUSHALL\r\n\r\n");
		CHECK_EQ(Network::RedisCommand({""}), "*1\r\n$0\r\n\r\n");
	});
}

static void ReplyTests()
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
		CHECK_EQ(List.Items[1].Items.at(0).Number, 1);
		CHECK(List.Items[2].Items.empty());
	});

	Run("redis: an answer that is wrong, too long, too many or too deep is refused", []
	{
		CHECK(RefusalOf("\r\n").find("empty line") != std::string::npos);
		CHECK(RefusalOf("?x\r\n").find("not its protocol") != std::string::npos);
		CHECK(RefusalOf(":x\r\n").find("no number") != std::string::npos);
		CHECK(RefusalOf("$-2\r\n").find("bigger") != std::string::npos);
		CHECK(RefusalOf("$3\r\nabcd\r\n").find("longer than it said") != std::string::npos);
		CHECK(RefusalOf("$9\r\nabc\r\n").find("less than it said") != std::string::npos);
		CHECK(RefusalOf("+OK").find("without an end") != std::string::npos);
		CHECK(RefusalOf("+" + std::string(2000, 'a') + "\r\n").find("without an end") != std::string::npos);
		CHECK(RefusalOf("$" + std::to_string(Network::RedisMostBytes) + "\r\n").find("bigger") != std::string::npos);
		CHECK(RefusalOf("*" + std::to_string(Network::RedisMostItems + 1) + "\r\n").find("too long") != std::string::npos);
		CHECK(RefusalOf("*-2\r\n").find("too long") != std::string::npos);
		std::string Deep;
		for (size_t Level = 0; Level <= Network::RedisMostDepth; ++Level)
		{
			Deep += "*1\r\n";
		}
		CHECK(RefusalOf(Deep + ":1\r\n").find("too deep") != std::string::npos);
		CHECK(RefusalOf(Deep.substr(4) + ":1\r\n").empty());                                                 // one less is read
		CHECK(RefusalOf(Deep.substr(4) + "$1\r\na\r\n").empty());                                            // and a value as deep: only lists go no deeper
		CHECK(RefusalOf("+" + std::string(1024, 'a') + "\r\n").find("without an end") != std::string::npos); // one more than the longest
		CHECK(RefusalOf("$3\r\nabc").find("without an end") != std::string::npos);                           // all it said came, then the end did not
		// The whole answer may be RedisMostBytes long, its lines counted with its values: up to it is read, beyond it is not.
		const size_t AllOf = Network::RedisMostBytes - std::to_string(Network::RedisMostBytes).size() - 1; // a value that fills it with its count line
		CHECK(RefusalOf("$" + std::to_string(AllOf) + "\r\n" + std::string(AllOf, 'a') + "\r\n").empty());
		CHECK(RefusalOf("$" + std::to_string(AllOf + 1) + "\r\n").find("bigger") != std::string::npos);
		const size_t Before = Network::RedisMostBytes - 2 - (std::to_string(Network::RedisMostBytes).size() + 1) - 20; // leaves 20 for the next line
		const std::string Filling = "*2\r\n$" + std::to_string(Before) + "\r\n" + std::string(Before, 'a') + "\r\n";
		CHECK(RefusalOf(Filling + "+" + std::string(19, 'a') + "\r\n").empty());
		CHECK(RefusalOf(Filling + "+" + std::string(20, 'a') + "\r\n").find("more than Strata asks for") != std::string::npos);
		const std::string Half = "$" + std::to_string(Network::RedisMostBytes / 2) + "\r\n" + std::string(Network::RedisMostBytes / 2, 'a') + "\r\n";
		CHECK(RefusalOf("*2\r\n" + Half + Half).find("bigger") != std::string::npos); // all of an answer counts, not each value
	});
}

static void ConnectionTests()
{
	Run("redis: Strata is let in with the password, by its user when there is one, then on its database", []
	{
		const Pretend::FRedis Redis("pw", "strata");
		Network::FRedisAddress Address = AddressOf(Redis, "pw", "strata");
		Address.Database = 3;
		Network::FRedisConnection Connection(Address, 30s);
		CHECK_EQ(Connection.Ask({"PING"}).Text, "PONG");
		const std::vector<std::vector<std::string>> Heard = Redis.Heard();
		CHECK((Heard.at(0) == std::vector<std::string>{"AUTH", "strata", "pw"}));
		CHECK((Heard.at(1) == std::vector<std::string>{"SELECT", "3"}));
		const Pretend::FRedis Open;
		Network::FRedisConnection ToOpen(AddressOf(Open), 30s);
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
				Network::FRedisConnection Connection(AddressOf(Redis, "wrong"), 30s);
			}
			catch (const Network::FWireError& Problem)
			{
				Trouble = Problem.Trouble;
				throw;
			}
		});
		CHECK(Trouble == Network::ETrouble::Login);
		CHECK(Wrong.find("WRONGPASS") != std::string::npos);
		CHECK(Wrong.find("wrong") == std::string::npos);
		Network::FRedisConnection Without(AddressOf(Redis), 30s);
		CHECK(WireRefusal([&]
		{ Without.Ask({"PING"}); })
		          .find("Redis refused PING: NOAUTH") != std::string::npos);
		Network::FRedisConnection Within(AddressOf(Redis, "right"), 30s);
		CHECK(WireRefusal([&]
		{ Within.Ask({"NOSUCH"}); })
		          .find("unknown command") != std::string::npos);
		CHECK_EQ(Within.Ask({"PING"}).Text, "PONG"); // the connection goes on after a refusal
	});

	Run("redis: one encrypted with a certificate of its own is trusted only when it is given", []
	{
		const Pretend::FRedis Redis("", "", true);
		Network::FRedisAddress Address = Network::ReadRedisAddress("rediss://localhost:" + std::to_string(Redis.Port()));
		CHECK(!WireRefusal([&]
		{ Network::FRedisConnection Untrusted(Address, 30s); })
		           .empty());
		Address.Certificate = Redis.Certificate();
		Network::FRedisConnection Connection(Address, 30s);
		CHECK_EQ(Connection.Ask({"PING"}).Text, "PONG");
	});
}

static void BridgeTests()
{
	Run("redis: the servers of one database hear each other's changes and jobs, not their own and not another database's", []
	{
		const Pretend::FRedis Redis("pw");
		FHeardHere AtFirst, AtSecond, AtOther;
		Server::FRedisBridge First(AddressOf(Redis, "pw"), "acme", AtFirst.Hearing());
		Server::FRedisBridge Second(AddressOf(Redis, "pw"), "acme", AtSecond.Hearing());
		Server::FRedisBridge Other(AddressOf(Redis, "pw"), "globex", AtOther.Hearing());
		CHECK(Comes([&]
		{ return First.IsListening() && Second.IsListening() && Other.IsListening(); }));
		First.TellChanges({{"res.partner", {1, 2}}, {"sale.order", {0}}}, 7);
		First.TellJob();
		const std::string Key(64, 'a');
		First.TellLogin(Key, false);
		First.TellApps();
		CHECK(Comes([&]
		{ return AtSecond.ChangesCount() == 1 && AtSecond.JobsCount() == 1 && AtSecond.LoginsCount() == 1 && AtSecond.AppsCount() == 1; }));
		CHECK((AtSecond.Logins[0] == std::pair<std::string, bool>{Key, false}));
		CHECK((AtSecond.Changes[0].first == Live::FRecordsOf{{"res.partner", {1, 2}}, {"sale.order", {0}}}));
		CHECK_EQ(AtSecond.Changes[0].second, 7);
		Second.TellJob(); // the last: once the first heard it, all before it were heard, or not, by everybody
		CHECK(Comes([&]
		{ return AtFirst.JobsCount() == 1; }));
		CHECK_EQ(AtFirst.ChangesCount() + AtFirst.LoginsCount() + static_cast<size_t>(AtFirst.AppsCount()), 0U);
		CHECK_EQ(AtOther.ChangesCount() + static_cast<size_t>(AtOther.JobsCount() + AtOther.AppsCount()) + AtOther.LoginsCount(), 0U);
	});

	Run("redis: a login another server tells of is a key's SHA-256 and whether it was right, and nothing else is taken", []
	{
		const std::string ThisServer = "me";
		const std::string Key(64, 'f');
		const auto Read = [&](const std::string& Text)
		{ return Server::LoginInMessage(Text, ThisServer); };
		CHECK((Read(R"({"from": "x", "key": ")" + Key + R"(", "right": true})") == std::pair<std::string, bool>{Key, true}));
		CHECK((Read(R"({"from": "x", "key": ")" + Key + R"(", "right": false})") == std::pair<std::string, bool>{Key, false}));
		for (const std::string& Wrong : std::vector<std::string>{R"({"from": "me", "key": ")" + Key + R"(", "right": true})", R"({"key": ")" + Key + R"(", "right": true})",
		                                                         R"({"from": "x", "key": ")" + Key + R"(", "right": 1})", R"({"from": "x", "key": ")" + Key + R"("})",
		                                                         R"({"from": "x", "key": ")" + Key.substr(1) + R"(", "right": true})", R"({"from": "x", "key": ")" + Key + R"(a", "right": true})",
		                                                         R"({"from": "x", "key": ")" + std::string(64, 'F') + R"(", "right": true})", R"({"from": "x", "key": 7, "right": true})",
		                                                         R"({"from": "x", "right": true})", std::string("[]")})
		{
			CHECK(!Read(Wrong).has_value());
		}
	});

	Run("redis: a message that is not another server's changes is not heard", []
	{
		Pretend::FRedis Redis;
		FHeardHere Here;
		Server::FRedisBridge Bridge(AddressOf(Redis), "acme", Here.Hearing());
		CHECK(Comes([&]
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
			Redis.Say("strata:acme:changes", Wrong);
		}
		Redis.Say("strata:acme:jobs", "not json");
		Redis.Say("strata:acme:changes", R"({"from": "x", "person": 3, "changes": {"res.partner": [4]}})"); // the last, and heard
		CHECK(Comes([&]
		{ return Here.ChangesCount() > 0; })); // and all before it, which came in order on the one connection
		CHECK_EQ(Here.ChangesCount(), 1U);
		CHECK((Here.Changes[0].first == Live::FRecordsOf{{"res.partner", {4}}}));
		CHECK_EQ(Here.JobsCount(), 0);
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
		CHECK(Server::IsFromAnother(R"({"from": "x"})", ThisServer));
		CHECK(!Server::IsFromAnother(R"({"from": "me"})", ThisServer));
		CHECK(!Server::IsFromAnother(R"({"from": null})", ThisServer));
	});

	Run("redis: what Redis pushes that is not a message of another server on these channels is let be", []
	{
		Pretend::FRedis Redis;
		FHeardHere Here;
		Server::FRedisBridge Bridge(AddressOf(Redis), "acme", Here.Hearing());
		CHECK(Comes([&]
		{ return Bridge.IsListening(); }));
		const std::string Jobs = "strata:acme:jobs", Changes = "strata:acme:changes", Apps = "strata:acme:apps";
		const auto Bulk = [](const std::string& Text)
		{ return "$" + std::to_string(Text.size()) + "\r\n" + Text + "\r\n"; };
		const std::string Job = R"({"from": "x"})", Change = R"({"from": "x", "person": 1, "changes": {"res.partner": [1]}})";
		for (const std::string& Raw : {std::string("+OK\r\n"), "*2\r\n" + Bulk("message") + Bulk(Jobs), "*3\r\n" + Bulk("pmessage") + Bulk(Jobs) + Bulk(Job),
		                               "*3\r\n" + Bulk("pmessage") + Bulk(Changes) + Bulk(Change), "*3\r\n:1\r\n" + Bulk(Jobs) + Bulk(Job),
		                               "*3\r\n" + Bulk("message") + ":1\r\n" + Bulk(Job), "*3\r\n" + Bulk("message") + Bulk(Jobs) + ":1\r\n",
		                               "*3\r\n" + Bulk("message") + Bulk("strata:other:jobs") + Bulk(Job), "*4\r\n" + Bulk("message") + Bulk(Jobs) + Bulk(Job) + Bulk(Job),
		                               "*3\r\n" + Bulk("pmessage") + Bulk(Apps) + Bulk(Job), "*3\r\n" + Bulk("message") + Bulk(Apps) + Bulk("not json")})
		{
			Redis.SayRaw(Jobs, Raw);
		}
		Redis.Say(Jobs, Job); // the last, and heard
		CHECK(Comes([&]
		{ return Here.JobsCount() > 0; }));
		CHECK_EQ(Here.JobsCount(), 1);
		CHECK_EQ(Here.ChangesCount(), 0U);
		CHECK_EQ(Here.AppsCount(), 0);
	});

	Run("redis: the bridge listens once Redis has said both channels are subscribed", []
	{
		Pretend::FRedis Redis;
		const auto Bulk = [](const std::string& Text)
		{ return "$" + std::to_string(Text.size()) + "\r\n" + Text + "\r\n"; };
		Redis.AnswerInstead([&](const std::vector<std::string>& Words) -> std::optional<std::string>
		{
			if (Words.empty() || Words[0] != "SUBSCRIBE")
			{
				return std::nullopt;
			}
			// One channel said twice, then a job: what is heard after it was read after both
			return "*3\r\n" + Bulk("subscribe") + Bulk(Words[1]) + ":1\r\n*3\r\n" + Bulk("subscribe") + Bulk(Words[1]) + ":1\r\n*3\r\n" + Bulk("message") + Bulk(Words[2]) +
			       Bulk(R"({"from": "x"})");
		});
		FHeardHere Here;
		Server::FRedisBridge Bridge(AddressOf(Redis), "acme", Here.Hearing());
		CHECK(Comes([&]
		{ return Here.JobsCount() == 1; }));
		CHECK(!Bridge.IsListening());
	});

	Run("redis: a message Redis refuses is told again when it takes it, and of too many waiting the oldest are let go", []
	{
		Pretend::FRedis Redis;
		std::atomic<bool> bRefusing = true;
		Redis.AnswerInstead([&](const std::vector<std::string>& Words) -> std::optional<std::string>
		{
			if (bRefusing && !Words.empty() && Words[0] == "PUBLISH")
			{
				return std::string("-ERR busy\r\n");
			}
			return std::nullopt;
		});
		FHeardHere Here, Unheard;
		Server::FRedisBridge Listening(AddressOf(Redis), "acme", Here.Hearing());
		Server::FRedisBridge Telling(AddressOf(Redis), "acme", Unheard.Hearing());
		CHECK(Comes([&]
		{ return Listening.IsListening(); }));
		for (int Id = 0; Id <= 1000; ++Id) // one more than are kept
		{
			Telling.TellChanges({{"res.partner", {Id}}}, 1);
		}
		const auto Published = [&]
		{
			const std::vector<std::vector<std::string>> Heard = Redis.Heard();
			return std::count_if(Heard.begin(), Heard.end(), [](const std::vector<std::string>& Words)
			{ return Words[0] == "PUBLISH"; });
		};
		CHECK(Comes([&]
		{ return Published() > 0; })); // refused at least once
		bRefusing = false;
		CHECK(Comes([&]
		{ return Here.ChangesCount() == 1000; }));
		const std::lock_guard Lock(Here.Mutex);
		CHECK((Here.Changes.front().first == Live::FRecordsOf{{"res.partner", {1}}})); // the first was let go
		CHECK((Here.Changes.back().first == Live::FRecordsOf{{"res.partner", {1000}}}));
	});

	Run("redis: away, telling waits for nothing; back, the bridge listens and tells again", []
	{
		const Pretend::FNobody Away;
		FHeardHere Here;
		{
			Server::FRedisBridge Lost(Network::ReadRedisAddress("redis://127.0.0.1:" + std::to_string(Away.Port)), "acme", Here.Hearing());
			const auto Began = std::chrono::steady_clock::now();
			for (int Count = 0; Count < 2000; ++Count) // more than are kept: the oldest are let go
			{
				Lost.TellChanges({{"res.partner", {Count}}}, 1);
			}
			CHECK(std::chrono::steady_clock::now() - Began < 30s); // untested (always so): only how long handing over takes
			CHECK(!Lost.IsListening());
		}
		Pretend::FRedis Redis;
		FHeardHere Second;
		Server::FRedisBridge First(AddressOf(Redis), "acme", Here.Hearing());
		Server::FRedisBridge Listening(AddressOf(Redis), "acme", Second.Hearing());
		CHECK(Comes([&]
		{ return First.IsListening() && Listening.IsListening(); }));
		Redis.DropEveryone(); // Redis started again
		CHECK(Comes([&]
		{ return !Listening.IsListening(); }));
		CHECK(Comes([&]
		{ return Listening.IsListening() && First.IsListening(); }));
		First.TellJob();
		CHECK(Comes([&]
		{ return Second.JobsCount() == 1; }));
	});
}

static void TellingTests()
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
		Core::JobBell::TellOthersBy([&]
		{ ++Told; });
		Core::JobBell::Ring();
		Core::JobBell::Wait(0ms); // it rang: no wait
		Core::JobBell::RingHere();
		const auto Began = std::chrono::steady_clock::now();
		Core::JobBell::Wait(60s); // rung here too: whoever waits looks at once
		CHECK(std::chrono::steady_clock::now() - Began < 30s);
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
		CHECK(!Server::BridgeThroughRedis({}, "acme"));
		Network::FRedisAddress Same = Network::ReadRedisAddress(Setting.Address);
		Same.User = Setting.User;
		Same.Password = Setting.Password;
		Same.Certificate = Redis.Certificate();
		FHeardHere Other;
		Server::FRedisBridge Listening(Same, "acme", Other.Hearing());
		{
			const std::unique_ptr<Server::FRedisBridge> Bridge = Server::BridgeThroughRedis(Setting, "acme");
			CHECK(Comes([&]
			{ return Bridge->IsListening() && Listening.IsListening(); }));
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
			CHECK(Comes([&]
			{ return Core::AppsChanged::TakeHeard(); }));
			Core::JobBell::Ring(); // a job saved here
			CHECK(Comes([&]
			{ return Other.JobsCount() == 1; }));
			Core::JobBell::Wait(0ms); // what rang here is taken
			Listening.TellJob();      // one saved there
			const auto Began = std::chrono::steady_clock::now();
			Core::JobBell::Wait(60s); // rung here by what was heard: whoever waits looks at once
			CHECK(std::chrono::steady_clock::now() - Began < 30s);
		}
		std::filesystem::remove(Trusted);
		Live::Changes().Add({{"res.partner", {10}}}, 1); // the bridge has gone, and with it the telling
		Core::AppsChanged::Tell();
		FHeardHere MarkerHeard;
		Server::FRedisBridge Marker(Same, "acme", MarkerHeard.Hearing());
		Marker.TellJob(); // told after anything the gone bridge could have told
		CHECK(Comes([&]
		{ return Other.JobsCount() == 2; }));
		CHECK_EQ(Other.ChangesCount(), 1U);
		CHECK_EQ(Other.AppsCount(), 1);
	});
}

static const FArea GArea("redis", {}, []
{
	AddressTests();
	ReplyTests();
	ConnectionTests();
	BridgeTests();
	TellingTests();
});
