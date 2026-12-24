// What reading a request's body takes is counted before it is read, whatever it is sent to (src/server/BodyMemory.h).
#include "Harness.h"

#include "basics/ComputerMemory.h"
#include "basics/OutsideJson.h"
#include "basics/ReadInOrder.h"
#include "server/BodyMemory.h"
#include "worlds/LoginWorld.h"
#include "worlds/NoMemoryLeft.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <latch>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// What the lists, objects and texts of TCounting take, as a heap gives it: blocks of 16, 32, 48 ... with 8 of its own in each.
	struct FTaken
	{
		size_t Now = 0, Most = 0;
		static FTaken& Here()
		{
			static thread_local FTaken Taken;
			return Taken;
		}
		static size_t Block(size_t Bytes)
		{
			return std::max<size_t>(32, (Bytes + 8 + 15) / 16 * 16);
		}
	};

	template <typename T>
	struct TCounting
	{
		using value_type = T;
		TCounting() = default;
		template <typename TOther>
		TCounting(const TCounting<TOther>& /*Other*/) noexcept
		{
		}
		T* allocate(size_t Count)
		{
			FTaken& Taken = FTaken::Here();
			Taken.Now += FTaken::Block(Count * sizeof(T));
			Taken.Most = std::max(Taken.Most, Taken.Now);
			return std::allocator<T>().allocate(Count);
		}
		void deallocate(T* Place, size_t Count) noexcept
		{
			FTaken::Here().Now -= FTaken::Block(Count * sizeof(T));
			std::allocator<T>().deallocate(Place, Count);
		}
		template <typename TOther>
		bool operator==(const TCounting<TOther>& /*Other*/) const noexcept
		{
			return true;
		}
	};
	using FCountedText = std::basic_string<char, std::char_traits<char>, TCounting<char>>;
	template <template <typename, typename, typename...> class TObject>
	using TCountedJson = nlohmann::basic_json<TObject, std::vector, FCountedText, bool, int64_t, uint64_t, double, TCounting>;

	// The most that reading a text takes at one moment, as ReadOutsideJson reads it.
	size_t TakenFor(std::string_view Text)
	{
		FTaken& Taken = FTaken::Here();
		Taken = {};
		{
			const auto Read = Core::ReadInOrder<TCountedJson<std::map>, TCountedJson<nlohmann::ordered_map>>(Text, true);
			CHECK(!Read.is_null());
		}
		CHECK_EQ(Taken.Now, size_t(0));
		return Taken.Most;
	}

	constexpr size_t Any = std::numeric_limits<size_t>::max();
	constexpr size_t Megabyte = size_t(1) << 20;

	// A body whose reading is counted, for as long as this lives.
	struct FReadBody
	{
		Server::FBodyMemory Memory;
		std::optional<Server::FReply> Refused;
		explicit FReadBody(std::string_view Body)
			: Refused(Memory.Refuses(Body))
		{
		}
		int Status() const
		{
			return Refused ? Refused->Status : 0;
		}
	};
} // namespace

static const FArea GArea("body memory", {}, []
{
	Run("body memory: what reading a body is counted to take is never less than it takes, whatever stands in it", []
	{
		const std::string Letters(1000, 'k');
		const auto Numbered = [](const std::string& Before, size_t Index, const std::string& After)
		{ return Before + std::to_string(Index) + After; };
		// Bodies of nothing but one kind of value, by what each of them is, and how long the longest text in it is.
		const std::vector<std::tuple<std::string, std::string, std::function<std::string(size_t)>, size_t>> Kinds{
			{"numbers", "[]", [](size_t)
		{ return "1"; }, 0},
			{"lists", "[]", [](size_t)
		{ return "[]"; }, 0},
			{"objects", "[]", [](size_t)
		{ return "{}"; }, 0},
			{"texts", "[]", [](size_t)
		{ return "\"\""; }, 0},
			{"lists of one", "[]", [](size_t)
		{ return "[1]"; }, 0},
			{"lists of five", "[]", [](size_t)
		{ return "[1,1,1,1,1]"; }, 0},
			{"objects of one", "[]", [](size_t)
		{ return "{\"\":1}"; }, 0},
			{"objects of one text", "[]", [](size_t)
		{ return "{\"\":\"\"}"; }, 0},
			{"texts of 15", "[]", [&](size_t)
		{ return '"' + Letters.substr(0, 15) + '"'; }, 15},
			{"texts of 16", "[]", [&](size_t)
		{ return '"' + Letters.substr(0, 16) + '"'; }, 16},
			{"texts of 1000", "[]", [&](size_t)
		{ return '"' + Letters + '"'; }, 1000},
			{"names", "{}", [&](size_t Index)
		{ return Numbered("\"", Index, "\":1"); }, 6},
			{"long names", "{}", [&](size_t Index)
		{ return Numbered("\"" + Letters.substr(0, 200), Index, "\":1"); }, 206},
			{"lists in lists", "[]", [](size_t)
		{ return std::string(60, '[') + std::string(60, ']'); }, 0},
			{"records", "[]", [&](size_t Index)
		{ return Numbered("{\"name\":\"Customer number ", Index, "\",\"city\":\"Berlin\",\"country_id\":57,\"is_company\":true,\"credit_limit\":1500.5}"); }, 22},
		};
		// Just after a list has grown, by half or to twice as much, it takes the most.
		for (const size_t Count : std::initializer_list<size_t>{1, 2, 3, 5, 100, 27311, 32769, 40966, 65537})
		{
			for (const auto& [Name, Around, One, Longest] : Kinds)
			{
				std::string Text = Around.substr(0, 1);
				for (size_t Index = 0; Index < Count; ++Index)
				{
					Text += (Index ? "," : "") + One(Index);
				}
				Text += Around.substr(1);
				const size_t Counted = Core::TakenByReading(Text), Taken = TakenFor(Text) + 2 * Longest; // the reader has a text as it was sent, too
				CHECK_EQ(Counted < Taken ? Name + " " + std::to_string(Count) + ": counted " + std::to_string(Counted) + ", taken " + std::to_string(Taken) : "", "");
			}
		}
		for (const size_t Length : std::initializer_list<size_t>{15, 16, 1000, 65536, 65537, 92171, 131073})
		{ // one long text, and one long name
			for (const auto& [Before, After] : std::initializer_list<std::pair<std::string, std::string>>{{"[\"", "\"]"}, {"[{\"", "\":1}]"}})
			{
				const std::string Text = Before + std::string(Length, 'x') + After;
				const size_t Counted = Core::TakenByReading(Text), Taken = TakenFor(Text) + 2 * Length;
				CHECK_EQ(Counted < Taken ? std::to_string(Length) + ": counted " + std::to_string(Counted) + ", taken " + std::to_string(Taken) : "", "");
			}
		}
	});

	Run("body memory: large bodies are refused past what all may take together, small ones never, and all is given back", []
	{
		const std::string Large(100000, ','), Largest(Server::SmallBody, ','), OneMore(Server::SmallBody + 1, ',');
		const size_t Each = Core::TakenByReading(Large);
		Server::SetMostForBodies(2 * Each, Any);
		for (int Round = 0; Round < 2; ++Round)
		{
			const FReadBody One(Large);
			{
				const FReadBody Two(Large); // to the byte
				CHECK(One.Status() == 0 && Two.Status() == 0);
				const FReadBody Three(Large), Small(Largest), NotSmall(OneMore), Nothing("");
				CHECK(Three.Status() == 503 && Has(Three.Refused->Body, "try again in a moment"));
				CHECK(Small.Status() == 0 && Nothing.Status() == 0);
				CHECK_EQ(NotSmall.Status(), 503);
			}
			const FReadBody Again(Large);
			CHECK_EQ(Again.Status(), 0);
		}
		Server::SetMostForBodies(Each - 1, Any);
		const FReadBody TooMuch(Large), Small(Largest);
		CHECK(TooMuch.Status() == 413 && Has(TooMuch.Refused->Body, "send it in smaller parts"));
		CHECK_EQ(Small.Status(), 0);
		Server::SetMostForBodies();
	});

	Run("body memory: a body on its way counts as well, by what has come of it", []
	{
		Server::SetMostForBodies(2 * Megabyte, Any);
		{
			Server::FBodyMemory One, Two, Three, Small;
			CHECK(One.HasRoomFor(Server::SmallBody + 1) && One.HasRoomFor(Megabyte / 2)); // both are a megabyte of room, once
			CHECK(Two.HasRoomFor(Megabyte / 2) && !Two.HasRoomFor(Megabyte / 2 + 1));     // and one more letter another
			CHECK(!Three.HasRoomFor(Server::SmallBody + 1));
			CHECK(Small.HasRoomFor(Server::SmallBody));
			CHECK_EQ(One.Refuses(std::string(Server::SmallBody + 1, ',')).value_or(Server::FReply{}).Status, 413); // the reading comes to it
		}
		Server::FBodyMemory Alone;
		CHECK(Alone.HasRoomFor(Megabyte) && !Alone.HasRoomFor(Megabyte + 1));
		Server::SetMostForBodies();
	});

	Run("body memory: what the program holds besides counts too, and freed memory goes back to the system", []
	{
		const std::string Large(100000, ',');
		Server::SetMostForBodies(1000 * Megabyte, Core::MemoryHeld() / 2);
		CHECK_EQ(FReadBody(Large).Status(), 503);
		CHECK_EQ(FReadBody("{}").Status(), 0);
		Server::SetMostForBodies(1000 * Megabyte, Core::MemoryHeld() + 100 * Megabyte);
		CHECK_EQ(FReadBody(Large).Status(), 0);
		Server::SetMostForBodies();
		if (!CanBeWithoutMemory())
		{
			Skip("the address sanitizer keeps freed memory for itself");
			return;
		}
		Core::KeepLittleFreedMemory();
		// Each thread reads in its turn and stays: what one freed is not there for the next.
		std::string Texts = "[\"\"";
		while (Texts.size() < 4 * Megabyte)
		{
			Texts += ",\"\"";
		}
		Texts += ']';
		const size_t Before = Core::MemoryHeld();
		constexpr int Readers = 8;
		std::latch Done(Readers);
		std::mutex Turn;
		std::vector<std::thread> Threads;
		std::atomic<int> Read = 0;
		for (int Index = 0; Index < Readers; ++Index)
		{
			Threads.emplace_back([&]
			{
				{
					const std::lock_guard<std::mutex> Lock(Turn);
					Server::FBodyMemory Memory;
					Read += !Memory.Refuses(Texts) && Core::ReadOutsideJson(Texts).size() > Megabyte ? 1 : 0;
				}
				Done.arrive_and_wait();
			});
		}
		for (std::thread& Thread : Threads)
		{
			Thread.join();
		}
		CHECK_EQ(Read.load(), Readers);
		const size_t After = Core::MemoryHeld();
		CHECK_EQ(After < Before + 100 * Megabyte ? "" : std::to_string(Before / Megabyte) + " MB before, " + std::to_string(After / Megabyte) + " after", "");
	});

	Run("body memory: the largest import the server takes is read on a computer with 4 GB", []
	{
		constexpr size_t Largest = 32 * Megabyte;
		Server::SetMostForBodies(1900 * Megabyte, Any); // half of the 4 GB, less what the system keeps for itself
		const auto Import = [&](const std::string& Row)
		{
			std::string Body = R"({"fields":["name"],"rows":[)" + Row;
			while (Body.size() + Row.size() + 3 <= Largest)
			{
				Body += "," + Row;
			}
			return Body + "]}";
		};
		const std::vector<std::string> Bodies{
			R"({"data":")" + std::string(Largest - 11, 'x') + R"("})", // a workbook in one text
			Import(R"(["Customer 1","customer@example.com","Berlin","","",57,true,1500.5])"),
			Import(R"(["","","","","","","",""])"), // a sheet that is empty to its last column
			Import("[1,2,3,4,5,6,7,8]"),
		};
		for (const std::string& Body : Bodies)
		{
			Server::FBodyMemory Memory;
			CHECK(Memory.HasRoomFor(Body.size()));
			CHECK_EQ(Memory.Refuses(Body).value_or(Server::FReply{}).Body, "");
		}
		Server::SetMostForBodies();
	});

	Run("body memory: every address counts what it is sent, before it is read", []
	{
		const FLoginWorld World;
		std::string ErrorText;
		Server::FServer Server;
		CHECK(Server.Start("127.0.0.1", 0, ErrorText));
		const Server::FHeaders Sal = LogIn("sal", SalPw);
		const std::string Key = "Bearer " + AskAs(Sal, "POST", "/api/session/agents", {{"name", "a"}, {"password", SalPw}, {"apps", FJsonDoc::array({{{"app", "sale"}, {"look", true}}})}}).Body["key"].get<std::string>();
		const std::string NoJson(100000, '[');
		Server::SetMostForBodies(Megabyte, Any);
		int Asked = 0;
		std::string Uncounted;
		for (const std::string& Path : Server::Paths())
		{ // a path added tomorrow is asked as well
			const Server::FHeaders Who = Path == "/api/mcp" ? Server::FHeaders{{"Authorization", Key}} : Sal;
			const Server::FReply Out = Server::Request("127.0.0.1", Server.Port(), "POST", Path, NoJson, Who);
			const bool bCounted = Has(Out.Body, "more than 1 MB of memory to read") || (Path.starts_with("/api/session") && Has(Out.Body, "no larger than 64 KB"));
			Uncounted += Out.Status == 413 && bCounted ? "" : Path + " " + std::to_string(Out.Status) + "; ";
			++Asked;
		}
		CHECK_EQ(Uncounted, "");
		CHECK(Asked > 50);
		CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", "/api/models/res.partner/search", "{}", Sal).Status, 200); // the others go on
		const std::string File = "/api/files/1/0";                                                                              // there is none: this is told once its bytes have come
		// The bytes of a file are not read into anything, but they take room as they come. Who sends too many hears so.
		CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", File, NoJson, Sal, "application/octet-stream").Status, 404);
		for (const char* const Kind : {"application/octet-stream", "application/json"})
		{
			const Server::FReply Refused = Server::Request("127.0.0.1", Server.Port(), "POST", File, std::string(5 * Megabyte, '['), Sal, Kind);
			CHECK_EQ(std::to_string(Refused.Status) + (Has(Refused.Body, "try again in a moment") ? "" : Refused.Body.substr(0, 200)), "503");
		}
		Server::SetMostForBodies();
		CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", "/api/models/res.partner/search", NoJson, Sal).Status, 400);
		Server.Stop();
	});
});
