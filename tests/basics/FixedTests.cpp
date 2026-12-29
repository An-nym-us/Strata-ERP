// What stands in the program itself: sets and maps put in order while it is built (Strata/sdk/SdkFixed.h), short texts that
// need no memory (src/basics/FixedLetters.h), and the program's run, which there is one of.
#include "Harness.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "basics/ChildProcess.h"
#include "basics/FixedLetters.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Secrets.h"
#include "mounting/Runtime.h"
#include "worlds/LoginWorld.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <vector>

using namespace Strata;

// An app's service that lives as long as the program's run, and asks the host for something as it goes.
struct FLast
{
	FLast() = default;
	~FLast()
	{
		TakeDown("a last word", []
		{
			const std::string_view Found = Core::TheRuntime().Apps.Find("tending") ? "found " : "lost ";
			const std::string Sum = Sha256Hex("abc").substr(0, 8);
			std::cout << "going: " << Found << Sum << "\n";
		});
	}
	FLast(const FLast&) = delete;
	FLast& operator=(const FLast&) = delete;
	FLast(FLast&&) = delete;
	FLast& operator=(FLast&&) = delete;
};

namespace
{
	constexpr auto Three = FixedSet<std::string_view>({"week", "day", "month"});
	constexpr auto Alone = FixedSet<int>({7});
	constexpr auto Ways = FixedMap<std::string_view, int>({{"<=", 3}, {"=", 1}, {"<", 2}});

	static_assert(Three.contains("day") && !Three.contains("year"));

	struct FLine
	{
		std::string_view Name;
		TFixedList<std::string_view, 3> Words;
	};
	constexpr auto Lines = std::to_array<FLine>({{.Name = "none", .Words = {}}, {.Name = "one", .Words = {"a"}}, {.Name = "full", .Words = {"a", "b", "c"}}});
} // namespace
STRATA_STATIC_APP(AppTending, "tending", "1.0", "")
{
	App.Service<FLast>("t.last", ST_SCOPE_PROCESS);
}

int EndRunOnPurpose()
{
	{
		const Host::FProgramRun Run;
		std::string ErrorText;
		if (!Host::RegisterStatic(&AppTending, ErrorText) || !Host::Open("memory", ErrorText) || !Host::Install({"tending"}, ErrorText))
		{
			std::cout << ErrorText << "\n";
			return 1;
		}
		AsSystem([](const FEnv& Env)
		{ static_cast<void>(Env.Service<FLast>("t.last")); });
	}
	const std::string Sum = Sha256Hex("abc").substr(0, 8); // through the table of the host's functions
	std::cout << "after: " << Sum << "\n";
	return 0;
}

namespace
{
	void FixedTests()
	{
		Run("fixed: a set finds each of its own and nothing else, and goes through them in order", []
		{
			for (const std::string_view One : {"day", "week", "month"})
			{
				CHECK(Three.contains(One));
			}
			for (const std::string_view Other : {"", "a", "daz", "Day", "days", "zzz"}) // before the first, between two, behind the last
			{
				CHECK(!Three.contains(Other));
			}
			CHECK((std::vector<std::string_view>(Three.begin(), Three.end()) == std::vector<std::string_view>{"day", "month", "week"}));
			CHECK(Alone.contains(7) && !Alone.contains(6) && !Alone.contains(8));
		});

		Run("fixed: a map gives what belongs to a key, and says when it has no such key", []
		{
			CHECK_EQ(Ways.at("<"), 2);
			CHECK_EQ(Ways.at("<="), 3);
			CHECK_EQ(Ways.find("=")->second, 1);
			for (const std::string_view Other : {"", "<<", "==", ">"})
			{
				CHECK(!Ways.contains(Other));
				const auto Found = Ways.find(Other);
				CHECK(Found == Ways.end());
				CHECK_THROWS(std::out_of_range, "no such key", static_cast<void>(Ways.at(Other)));
			}
			CHECK_EQ(Ways.end() - Ways.begin(), 3);
		});

		Run("fixed: a list inside a table has all that was written there, none and as many as fit", []
		{
			std::string Out;
			for (const FLine& Line : Lines)
			{
				Out += std::string(Line.Name) + ":";
				for (const std::string_view Word : Line.Words.All())
				{
					Out += std::string(Word) + ",";
				}
			}
			CHECK_EQ(Out, "none:one:a,full:a,b,c,");
		});

		Run("fixed: a short text holds as many letters as it has room for, zeros among them, and refuses one more", []
		{
			Core::TFixedLetters<4> Text;
			CHECK(Text.IsEmpty() && std::string_view(Text).empty());
			Text.Set(std::string_view("a\0bc", 4));
			CHECK(!Text.IsEmpty() && std::string_view(Text) == std::string_view("a\0bc", 4));
			CHECK_THROWS(std::length_error, "a text of 5 letters where 4 have room", Text.Set("12345"));
			CHECK_EQ(std::string_view(Text).size(), size_t{4}); // as it was
			Text.Set("x");
			CHECK_EQ(std::string_view(Text), "x"); // nothing of the longer one before it
			Text.Set("");
			CHECK(Text.IsEmpty());
		});

		Run("the program's run is one: a second is refused, and the first goes on", []
		{
			const std::string Sealed = Core::SealSecret("a run", "kept");
			CHECK_ERROR("works with Strata already", std::ignore = Host::FProgramRun());
			CHECK(!Host::Apps().empty());
			CHECK_EQ(Core::OpenSecret("a run", Sealed), "kept"); // the first one's secrets are its own
		});

		Run("what is kept to the end lies in the program itself, so that the first use of it asks for no memory", []
		{
			static const Core::TKeptToTheEnd<std::array<int, 3>> Kept(std::array<int, 3>{{1, 2, 3}});
			const auto Within = std::bit_cast<uintptr_t>(&*Kept);
			const auto Begin = std::bit_cast<uintptr_t>(&Kept);
			CHECK(Within >= Begin && Within + sizeof(*Kept) <= Begin + sizeof(Kept));
			CHECK_EQ((*Kept).at(2), 3);
		});

		Run("the program's run is found until all of it is gone, and what the host gives without it is there after it", []
		{
			const Core::FProgramResult Went = Core::RunToEnd(Core::OwnProgram(), {"--end-run"}, {}, {}, []() noexcept
			{ return true; });
			CHECK_EQ(Went.Code, 0);
			CHECK_EQ(Went.Lines, (FStrings{"going: found ba7816bf", "after: ba7816bf"}));
		});
	}

	void BasicsFixedTestsEach()
	{
		FixedTests();
	}
} // namespace

extern const FArea BasicsFixedTests;
constinit const FArea BasicsFixedTests("what stands in the program", {}, BasicsFixedTestsEach);
