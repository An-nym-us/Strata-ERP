// A text that may grow longer than the memory it should take (src/basics/LongText.h).
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/LongText.h"
#include "basics/MemoryLimits.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace Strata;

namespace
{
	void LongTextTests()
	{
		Run("long text: held in memory while it is short, in a file beyond that, and the same text either way", []
		{
			Core::FLongText::SetMostInMemory(10);
			Core::FLongText Text;
			CHECK(Text.Size() == 0 && Text.Read(0, 5).empty());
			Text.Add("01234");
			Text.Add("56789");
			CHECK(Text.IsInMemory() && Text.Size() == 10);
			CHECK_EQ(Text.Read(0, 100), std::string("0123456789"));
			CHECK_EQ(Text.Read(3, 4), std::string("3456"));
			Text.Add("a");
			CHECK(!Text.IsInMemory() && Text.Size() == 11);
			CHECK_EQ(Text.Read(0, 100), std::string("0123456789a"));
			Text.Add("bcd"); // after what is there, wherever was read last
			CHECK_EQ(Text.Read(8, 4), std::string("89ab"));
			CHECK_EQ(Text.Read(13, 4), std::string("d"));
			CHECK(Text.Read(14, 4).empty() && Text.Read(99, 4).empty());
			std::string Long;
			for (int Index = 0; Index < 100'000; ++Index)
			{
				const std::string Some = std::to_string(Index) + (Index % 1000 != 0 ? "," : "\r\n"); // written as it is
				Long += Some;
				Text.Add(Some);
			}
			CHECK_EQ(Text.Size(), 14 + Long.size());
			CHECK(Text.Read(14, Long.size() + 1) == Long);
			Core::FLongText::SetMostInMemory(0);
		});

		Run("long text: one the disk has too little room for is refused, and what was there of it stays", []
		{
			Core::FLongText::SetMostInMemory(10);
			Core::FLongText::SetMostOnDisk(1);
			Core::FLongText Text;
			Text.Add("0123456789"); // in memory it needs no disk
			CHECK_ERROR(Core::NoRoomForText, Text.Add("a"));
			CHECK(Text.IsInMemory() && Text.Read(0, 100) == "0123456789");
			Core::FLongText::SetMostOnDisk(0);
			Text.Add("b");
			CHECK_EQ(Text.Read(0, 100), std::string("0123456789b"));
			Core::FLongText::SetMostInMemory(0);
		});

		Run("long text: of the room for all of them one person's take a quarter, and it is free again when they are gone", []
		{
			Core::FLongText::SetMostInMemory(10);
			Core::FLongText::SetMostOnDisk(1000);
			const auto Written = [](int64_t Person, size_t Bytes)
			{
				const Core::FLongText::FWriter Writer(Person);
				auto Text = std::make_unique<Core::FLongText>();
				Text->Add(std::string(Bytes, 'x'));
				return Text;
			};
			std::vector<std::unique_ptr<Core::FLongText>> Texts;
			Texts.push_back(Written(1, 125));
			Texts.push_back(Written(1, 125)); // to the byte
			CHECK_ERROR(Core::NoRoomForText, Written(1, 11));
			CHECK_EQ(Written(1, 10)->Size(), uint64_t{10}); // in memory
			for (const int64_t Person : {2, 3, 4})
			{
				Texts.push_back(Written(Person, 250));
			}
			CHECK_ERROR(Core::NoRoomForText, Written(5, 11)); // all of it is taken
			CHECK_ERROR(Core::NoRoomForText, Texts.at(0)->Add("y"));
			Texts.erase(Texts.begin());
			Texts.push_back(Written(5, 125));
			CHECK_ERROR(Core::NoRoomForText, Written(1, 11));
			Texts.clear();
			CHECK_EQ(Written(1, 250)->Size(), uint64_t{250});
			{ // whoever writes within somebody's work does so for them, and then the one before again
				const Core::FLongText::FWriter Outer(1);
				const auto Held = Written(2, 250);
				CHECK_ERROR(Core::NoRoomForText, Written(2, 11));
				Core::FLongText Own;
				Own.Add(std::string(250, 'z'));
				CHECK_ERROR(Core::NoRoomForText, Written(1, 11));
			}
			Core::FLongText::SetMostOnDisk(0);
			Core::FLongText::SetMostInMemory(0);
		});

		Run("long text: one customer's networks take half of the room together, and leave the rest to others (887)", []
		{
			constexpr int64_t Customer = 7;
			constexpr int64_t Another = 8;
			Core::FLongText::SetMostInMemory(10);
			Core::FLongText::SetMostOnDisk(1000);
			const auto Written = [](const Core::FTurnHolder& Person, size_t Bytes)
			{
				const Core::FLongText::FWriter Writer(Person);
				auto Text = std::make_unique<Core::FLongText>();
				Text->Add(std::string(Bytes, 'x'));
				return Text;
			};
			std::vector<std::unique_ptr<Core::FLongText>> Texts;
			Texts.push_back(Written({1, Customer}, 250));
			Texts.push_back(Written({2, Customer}, 239));
			CHECK_ERROR(Core::NoRoomForText, Written({3, Customer}, 12)); // one more than half
			Texts.push_back(Written({3, Customer}, 11));
			CHECK_ERROR(Core::NoRoomForText, Written({4, Customer}, 11));
			Texts.push_back(Written({4, Another}, 11)); // the others have theirs
			Texts.push_back(Written(5, 250));
			Texts.push_back(Written(6, 239)); // those of no group are not counted together
			CHECK_ERROR(Core::NoRoomForText, Written(7, 11));
			Texts.clear();
			Texts.push_back(Written({4, Customer}, 250)); // what is gone gives its group's room back
			Texts.push_back(Written({5, Customer}, 250));
			Texts.clear();
			Core::FLongText::SetMostOnDisk(0);
			Core::FLongText::SetMostInMemory(0);
		});

		Run("long text: room is taken before it is written into, as much again as there is and 32 MB at the most (887)", []
		{
			constexpr uint64_t Megabyte = uint64_t{1} << 20U;
			const auto Letters = [](uint64_t Count)
			{ return std::string(NumberAs<size_t>(Count), 'x'); };
			Core::FLongText::SetMostInMemory(10);
			Core::FLongText::SetMostOnDisk(400); // of which a person's are 100
			{
				Core::FLongText One;
				Core::FLongText Two;
				One.Add(Letters(40));
				One.Add("x"); // 80 are its own now
				Two.Add(Letters(20));
				CHECK_ERROR(Core::NoRoomForText, Two.Add("x"));
				One.Add(Letters(39)); // what it took is there for it
				CHECK_EQ(One.Size(), uint64_t{80});
				CHECK_ERROR(Core::NoRoomForText, One.Add("x"));
			}
			Core::FLongText::SetMostOnDisk(uint64_t{4} * 75 * Megabyte);
			{
				Core::FLongText Long;
				Core::FLongText Short;
				Long.Add(Letters(40 * Megabyte));
				Long.Add("x"); // 72 MB, not 80, which there are not
				CHECK_ERROR(Core::NoRoomForText, Short.Add(Letters(4 * Megabyte)));
				Short.Add(Letters(2 * Megabyte));
			}
			Core::FLongText::SetMostOnDisk(0);
			Core::FLongText::SetMostInMemory(0);
		});

		Run("long text: what is in memory counts with everybody's memory until it is on the disk, whose room is free again when its texts are gone", []
		{
			const size_t Before = Core::FMemoryShare::AllHeld();
			Core::FLongText::SetMostInMemory(1000);
			{
				Core::FLongText One;
				Core::FLongText Two;
				Core::FLongText Three;
				One.Add(std::string(600, 'x'));
				One.Add(std::string(400, 'x'));
				CHECK_EQ(Core::FMemoryShare::AllHeld(), Before + 1000);
				Core::FLongText::SetMostOnDisk(12'000); // of which one person's may be a quarter
				One.Add("x");
				CHECK_EQ(Core::FMemoryShare::AllHeld(), Before); // it is on the disk now
				Two.Add(std::string(1999, 'x'));
				CHECK_ERROR(Core::NoRoomForText, Three.Add(std::string(1001, 'x')));
			}
			Core::FLongText Again; // those before are gone, and what they took is free
			Again.Add(std::string(3000, 'x'));
			CHECK_EQ(Again.Read(0, 5000).size(), size_t{3000});
			CHECK_ERROR(Core::NoRoomForText, Again.Add("x"));
			Core::FLongText::SetMostOnDisk(0);
			Again.Add("x");
			CHECK_EQ(Again.Size(), size_t{3001});
			Core::FLongText::SetMostInMemory(0);
		});
	}

	void BasicsLongTextTestsEach()
	{
		LongTextTests();
	}
} // namespace

extern const FArea BasicsLongTextTests;
constinit const FArea BasicsLongTextTests("long text", {}, BasicsLongTextTestsEach);
