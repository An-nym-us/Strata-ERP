// What one piece of work may take, and the memory all of them share (src/basics/WorkMeasure.h, MemoryLimits.h).
#include "Harness.h"

#include "basics/ComputerMemory.h"
#include "basics/MemoryLimits.h"
#include "basics/OutsideJson.h"
#include "basics/ReadInOrder.h"
#include "basics/WorkMeasure.h"
#include "worlds/NoMemoryLeft.h"

#include <json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <latch>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;
using Core::FMemoryShare;
using Core::FWorkMeasure;

namespace
{
	// What the lists, objects and texts of TCounting take, as a heap gives it: blocks of 16, 32, 48 ... with 8 of its own in each.
	struct FTaken
	{
		size_t Now = 0, Most = 0;
		static FTaken& Here() noexcept
		{
			static thread_local FTaken Taken;
			return Taken;
		}
		static size_t Block(size_t Bytes) noexcept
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
		CHECK_EQ(Taken.Now, size_t{0});
		return Taken.Most;
	}

	void BasicsWorkMeasureTestsEach()
	{
		constexpr size_t Megabyte = size_t{1} << 20U;
		Run("work measure: shares of the memory add up, one that would be too much is refused and stays as it was", []
		{
			const size_t Before = FMemoryShare::AllHeld();
			FMemoryShare One;
			One.Hold(5 * Megabyte); // no limit yet
			CHECK(!FMemoryShare::IsFull());
			Core::GWholeMemoryLimit = Before + (10 * Megabyte);
			{
				FMemoryShare Two;
				Two.Hold(5 * Megabyte); // to the byte
				CHECK(FMemoryShare::IsFull());
				CHECK_ERROR(Core::NoMemoryNow, Two.Hold((5 * Megabyte) + 1));
				CHECK_EQ(FMemoryShare::AllHeld(), Before + (10 * Megabyte));
				Two.Keep(7 * Megabyte); // what is there already is not refused
				CHECK_EQ(FMemoryShare::AllHeld(), Before + (12 * Megabyte));
				Two.Hold(6 * Megabyte); // and less than before never is
				CHECK_EQ(FMemoryShare::AllHeld(), Before + (11 * Megabyte));
			}
			CHECK_EQ(FMemoryShare::AllHeld(), Before + (5 * Megabyte));
			Core::GWholeMemoryLimit = 0;
		});

		Run("work measure: what the program really holds counts too, and freed memory goes back to the system", []
		{
			Core::LimitWholeMemory(4 * Megabyte); // and 6 of all kinds
			std::vector<std::string> const NobodyCounted(12, std::string(Megabyte, 'x'));
			Core::GWholeMemoryLimit = FMemoryShare::AllHeld() + (1000 * Megabyte);
			{
				FMemoryShare Large;
				FMemoryShare Small;
				FMemoryShare Kept;
				CHECK_ERROR(Core::NoMemoryNow, Large.Hold(Megabyte));
				CHECK_ERROR(Core::NoMemoryNow, [&] { // small pieces are looked at together
					for (size_t Bytes = Megabyte / 2; Bytes <= 32 * Megabyte; Bytes += Megabyte / 2)
					{
						Small.Hold(Bytes);
					}
				}());
				Kept.Keep(20 * Megabyte); // what is there already is not refused
				Core::LimitWholeMemory(200 * Megabyte);
				Large.Hold(Megabyte);
			}
			Core::LimitWholeMemory(0);
			if (!CanBeWithoutMemory())
			{
				return; // the address sanitizer keeps freed memory for itself
			}
			// Each thread reads in its turn and stays: what one freed is not there for the next.
			Core::KeepLittleFreedMemory();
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
			Threads.reserve(Readers);
			for (int Index = 0; Index < Readers; ++Index)
			{
				Threads.emplace_back([&]
				{
					{
						const std::scoped_lock<std::mutex> Lock(Turn);
						{
							const Core::FWorkMeasure Measure;
							Core::FWorkMeasure::CountAsked(Texts);
							Read += Core::ReadOutsideJson(Texts).size() > Megabyte ? 1 : 0;
						}
						Core::GiveFreedBack();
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
			CHECK_EQ(After < Before + (100 * Megabyte) ? "" : std::to_string(Before / Megabyte) + " MB before, " + std::to_string(After / Megabyte) + " after", "");
		});

		Run("work measure: an answer is counted until it is too much, a part let go of is free again, and nothing counts without a measure", []
		{
			FWorkMeasure::CountAnswer(Megabyte);
			FWorkMeasure::CountWritten(1000, 1000);
			FWorkMeasure::AnswerIs(5);
			CHECK_EQ(FWorkMeasure::Answer(), size_t{0});
			const size_t Before = FMemoryShare::AllHeld();
			Core::GMemoryLimit = Megabyte;
			{
				const FWorkMeasure Measure;
				for (int Index = 0; Index < 9; ++Index)
				{
					FWorkMeasure::CountAnswer(100000);
				}
				CHECK_EQ(FWorkMeasure::Answer(), size_t{900000});
				CHECK(FMemoryShare::AllHeld() >= Before + 800000);
				CHECK_ERROR("more than 1 MB of memory", FWorkMeasure::CountAnswer(200000));
				CHECK_EQ(FWorkMeasure::Answer(), size_t{900000});
				{
					const FWorkMeasure Inner; // another piece of work in the middle of it
					CHECK_EQ(FWorkMeasure::Answer(), size_t{0});
					FWorkMeasure::CountAnswer(200000);
				}
				FWorkMeasure::AnswerIs(100000);
				CHECK(FMemoryShare::AllHeld() <= Before + 100000);
				FWorkMeasure::CountAnswer(900000);
				CHECK_ERROR("more than 1 MB of memory", FWorkMeasure::CountAnswer(100000));
				FWorkMeasure::AnswerIs(0);
				// What reading a body takes, told from its signs: as many as fit, and one more. What stands between two quotes is held
				// five times while it is read, and has a place of its own from 16 letters on.
				struct FSign
				{
					std::string One;
					size_t Takes, Beside;
				};
				for (const auto& [One, Takes, Beside] : std::initializer_list<FSign>{
						 {.One = ",", .Takes = 58 + 5, .Beside = 40}, {.One = ":", .Takes = 52 + 5, .Beside = 40}, {.One = "[", .Takes = 72 + 5, .Beside = 40}, {.One = "{", .Takes = 128 + 5, .Beside = 40}, {.One = "x", .Takes = 5, .Beside = 40}, {.One = "\"", .Takes = 25, .Beside = 0}, {.One = "\"" + std::string(15, 'x'), .Takes = 25, .Beside = 0}, {.One = "\"" + std::string(16, 'x'), .Takes = 25 + 40 + 16, .Beside = size_t{4} * 16}})
				{
					const FWorkMeasure Other;
					const auto Many = [&](size_t Count)
					{
						std::string Out;
						for (size_t Index = 0; Index < Count; ++Index)
						{
							Out += One;
						}
						return Out;
					};
					const size_t Fit = (Megabyte - 8192 - Beside) / Takes;
					const std::string Fits = Many(Fit);
					FWorkMeasure::CountAsked(Fits);
					FWorkMeasure::CountAsked(Fits); // read again after a clash
					const FWorkMeasure Another;
					const std::string TooMany = Many(Fit + 1);
					CHECK_ERROR("more than 1 MB of memory to read: send it in smaller parts", FWorkMeasure::CountAsked(TooMany));
					CHECK_ERROR("more than 1 MB of memory", FWorkMeasure::CountAsked(TooMany)); // each time
				}
				{ // what was counted stays, whatever else is read beside it: a large text, a small one, and the large one again
					const FWorkMeasure Other;
					const std::string Large(100000, 'x');
					const std::string Small(1000, 'x');
					const std::string Alike(110000, 'x');
					FWorkMeasure::CountAsked(Large);
					const size_t Held = FMemoryShare::AllHeld();
					FWorkMeasure::CountAsked(Small);
					const size_t Both = FMemoryShare::AllHeld();
					CHECK(Both > Held);
					FWorkMeasure::CountAsked(Large);
					CHECK_EQ(FMemoryShare::AllHeld(), Both);
					CHECK_ERROR("more than 1 MB of memory", FWorkMeasure::CountAsked(Alike)); // the same letters, and yet another text
				}
			}
			CHECK_EQ(FMemoryShare::AllHeld(), Before);
			Core::GMemoryLimit = 0;
		});

		Run("work measure: what reading a body is counted to take is never less than it takes, whatever stands in it", []
		{
			const std::string Letters(1000, 'k');
			const auto Numbered = [](const std::string& Before, size_t Index, const std::string& After)
			{ return Before + std::to_string(Index) + After; };
			// Bodies of nothing but one kind of value, by what each of them is, and how long the longest text in it is.
			struct FKind
			{
				std::string Name, Around;
				std::function<std::string(size_t)> One;
				size_t Longest;
			};
			const std::vector<FKind> Kinds{
				{.Name = "numbers", .Around = "[]", .One = [](size_t)
			{ return "1"; },
			     .Longest = 0},
				{.Name = "lists", .Around = "[]", .One = [](size_t)
			{ return "[]"; },
			     .Longest = 0},
				{.Name = "objects", .Around = "[]", .One = [](size_t)
			{ return "{}"; },
			     .Longest = 0},
				{.Name = "texts", .Around = "[]", .One = [](size_t)
			{ return "\"\""; },
			     .Longest = 0},
				{.Name = "lists of one", .Around = "[]", .One = [](size_t)
			{ return "[1]"; },
			     .Longest = 0},
				{.Name = "lists of five", .Around = "[]", .One = [](size_t)
			{ return "[1,1,1,1,1]"; },
			     .Longest = 0},
				{.Name = "objects of one", .Around = "[]", .One = [](size_t)
			{ return "{\"\":1}"; },
			     .Longest = 0},
				{.Name = "objects of one text", .Around = "[]", .One = [](size_t)
			{ return R"({"":""})"; },
			     .Longest = 0},
				{.Name = "texts of 15", .Around = "[]", .One = [&](size_t)
			{ return '"' + Letters.substr(0, 15) + '"'; },
			     .Longest = 15},
				{.Name = "texts of 16", .Around = "[]", .One = [&](size_t)
			{ return '"' + Letters.substr(0, 16) + '"'; },
			     .Longest = 16},
				{.Name = "texts of 1000", .Around = "[]", .One = [&](size_t)
			{ return '"' + Letters + '"'; },
			     .Longest = 1000},
				{.Name = "names", .Around = "{}", .One = [&](size_t Index)
			{ return Numbered("\"", Index, "\":1"); },
			     .Longest = 6},
				{.Name = "long names", .Around = "{}", .One = [&](size_t Index)
			{ return Numbered("\"" + Letters.substr(0, 200), Index, "\":1"); },
			     .Longest = 206},
				{.Name = "lists in lists", .Around = "[]", .One = [](size_t)
			{ return std::string(60, '[') + std::string(60, ']'); },
			     .Longest = 0},
				{.Name = "records", .Around = "[]", .One = [&](size_t Index)
			{ return Numbered(R"({"name":"Customer number )", Index, R"(","city":"Berlin","country_id":57,"is_company":true,"credit_limit":1500.5})"); },
			     .Longest = 22},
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
					const size_t Counted = Core::TakenByReading(Text);
					const size_t Taken = TakenFor(Text) + (2 * Longest); // the reader has a text as it was sent, too
					CHECK_EQ(Counted < Taken ? Name + " " + std::to_string(Count) + ": counted " + std::to_string(Counted) + ", taken " + std::to_string(Taken) : "", "");
				}
			}
			for (const size_t Length : std::initializer_list<size_t>{15, 16, 1000, 65536, 65537, 92171, 131073})
			{ // one long text, and one long name
				for (const auto& [Before, After] : std::vector<std::pair<std::string, std::string>>{{"[\"", "\"]"}, {"[{\"", "\":1}]"}})
				{
					std::string Text = Before;
					Text.append(Length, 'x').append(After);
					const size_t Counted = Core::TakenByReading(Text);
					const size_t Taken = TakenFor(Text) + (2 * Length);
					CHECK_EQ(Counted < Taken ? std::to_string(Length) + ": counted " + std::to_string(Counted) + ", taken " + std::to_string(Taken) : "", "");
				}
			}
		});

		Run("work measure: small additions are looked at together, and none slips past", []
		{
			Core::GMemoryLimit = Megabyte;
			const FWorkMeasure Measure;
			size_t Counted = 0;
			CHECK_ERROR("more than 1 MB of memory", [&]
			{
				for (; Counted < 2 * Megabyte; Counted += 10)
				{
					FWorkMeasure::CountAnswer(10);
				}
			}());
			CHECK(Counted > 900000 && Counted < Megabyte + 70000);
			Core::GMemoryLimit = 0;
		});

		Run("work measure: what is held for a while is let go of with whoever holds it", []
		{
			const FWorkMeasure Measure;
			FWorkMeasure::CountAnswer(5);
			{
				FWorkMeasure::FHeld Held;
				Held.Count(10);
				Held.Count(20);
				CHECK_EQ(FWorkMeasure::Answer(), size_t{35});
				const FWorkMeasure::FHeld Taken = std::move(Held);
				CHECK_EQ(FWorkMeasure::Answer(), size_t{35});
			}
			CHECK_EQ(FWorkMeasure::Answer(), size_t{5});
			FWorkMeasure::FHeld Held;
			Held.Count(10);
			Held.LetGo(20);
			CHECK_EQ(FWorkMeasure::Answer(), size_t{15});
			Held.LetGo(4);
			CHECK_EQ(FWorkMeasure::Answer(), size_t{9});
			Held.LetGo();
			CHECK_EQ(FWorkMeasure::Answer(), size_t{5});
			Held.Count(10);
			FWorkMeasure::AnswerIs(3); // the answer is begun anew, without what was held
			Held.LetGo();
			CHECK_EQ(FWorkMeasure::Answer(), size_t{0});
			Core::GMemoryLimit = Megabyte;
			CHECK_ERROR("more than 1 MB of memory", Held.Count(2 * Megabyte));
			CHECK_EQ(FWorkMeasure::Answer(), size_t{0});
			Core::GMemoryLimit = 0;
		});

		Run("work measure: work that lasts longer than it may is stopped, in the count of its answer as well", []
		{
			{
				const FWorkMeasure Endless;
				FWorkMeasure::CheckTime();
				const FWorkMeasure Long(std::chrono::hours(1));
				FWorkMeasure::CheckTime();
				const FWorkMeasure Short(std::chrono::milliseconds(1));
				std::this_thread::sleep_for(std::chrono::milliseconds(20));
				CHECK_ERROR("limit_time_request", FWorkMeasure::CheckTime());
				CHECK_ERROR("limit_time_request", FWorkMeasure::CountAnswer(Megabyte));
			}
			FWorkMeasure::CheckTime();
		});

		Run("work measure: a part of the work may have less time than the whole, never more, and the whole has its own again afterwards", []
		{
			using std::chrono::hours, std::chrono::milliseconds;
			const auto Pass = []
			{ std::this_thread::sleep_for(milliseconds(20)); };
			{
				const FWorkMeasure::FSooner OfNothing(milliseconds(1), "limit_of_nothing"); // nothing is measured: nothing ends
				Pass();
				FWorkMeasure::CheckTime();
			}
			const FWorkMeasure Endless;
			{
				const FWorkMeasure::FSooner Unlimited(milliseconds(0), "limit_none");
				Pass();
				FWorkMeasure::CheckTime();
				const FWorkMeasure::FSooner Short(milliseconds(1), "limit_short");
				Pass();
				CHECK_ERROR("limit_short", FWorkMeasure::CheckTime());
				const FWorkMeasure::FSooner Later(hours(1), "limit_later");
				const FWorkMeasure::FSooner None(milliseconds(0), "limit_none");
				CHECK_ERROR("limit_short", FWorkMeasure::CheckTime());
			}
			FWorkMeasure::CheckTime();
			const FWorkMeasure Long(hours(1));
			{
				const FWorkMeasure::FSooner Short(milliseconds(1), "limit_short");
				Pass();
				CHECK_ERROR("limit_short", FWorkMeasure::CheckTime());
			}
			FWorkMeasure::CheckTime();
		});

		Run("work measure: rows and their texts count towards what may be written, and what was written stays counted when that is said anew", []
		{
			const FWorkMeasure Measure;
			FWorkMeasure::CountWritten(1000000, 1000); // nobody said how much
			FWorkMeasure::MayWrite(10000, "too much");
			CHECK_ERROR("too much", FWorkMeasure::CountWritten(10, 801));
			FWorkMeasure::CountWritten(10, 700);
			CHECK_ERROR("too much", FWorkMeasure::CountWritten(5, 1));
			FWorkMeasure::MayWrite(0, "full");
			CHECK_ERROR("full", FWorkMeasure::CountWritten(1, 0));
			FWorkMeasure::MayWrite(10000, "too much");
			CHECK_ERROR("too much", FWorkMeasure::CountWritten(6, 0));
			FWorkMeasure::CountWritten(5, 0);
		});
	}
} // namespace

extern const FArea BasicsWorkMeasureTests;
constinit const FArea BasicsWorkMeasureTests("work measure", {}, BasicsWorkMeasureTestsEach);
