// Every kept input of the fuzz targets (tests/fuzz), read again.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "fuzz/Fuzz.h"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <stdexcept>
#include <string>

using namespace Strata;

namespace
{
	// A fuzz target's work that fails inside a callback the host runs (ForEachBatch): with a bug, or with a refusal.
	void FuzzBatches(bool bBug)
	{
		const Fuzz::FScope Scope;
		Scope.Env()["fuzz.thing"].ForEachBatch(FDomain(), 10, [&](const FRecordset&)
		{
			if (bBug)
			{
				throw std::out_of_range("vector subscript out of range");
			}
			throw FError("refused");
		});
	}

	// Every input a fuzz target starts from, and every one that found a bug, is read again on each
	// check: still only refused or taken, and in a few seconds. The fuzz programs are in tests/fuzz.
	void FuzzTests()
	{
		Run("fuzzing: every kept input is refused or taken, never more, in a few seconds", [&]
		{
			namespace fs = std::filesystem;
			Fuzz::Setup(Storage("fuzz"));
			size_t Replayed = 0;
			for (const Fuzz::FEntry* const Listed : Fuzz::Targets())
			{
				const Fuzz::FEntry& Target = RequirePointed(Listed);
				CHECK(fs::exists(fs::path(STRATA_FUZZ_DIR) / "seeds" / Target.Key)); // every target has something to start from
				for (const char* Kind : {"seeds", "finds"})
				{
					const fs::path Folder = fs::path(STRATA_FUZZ_DIR) / Kind / Target.Key;
					if (!fs::exists(Folder))
					{
						continue;
					}
					for (const fs::directory_entry& File : fs::directory_iterator(Folder))
					{
						const std::string Name = std::string(Kind) + "/" + Target.Key + "/" + File.path().filename().string();
						std::ifstream In(File.path(), std::ios::binary);
						const std::string Input((std::istreambuf_iterator<char>(In)), std::istreambuf_iterator<char>());
						const double Began = Worked();
						try
						{
							Fuzz::RunOne(Target, Input);
						}
						catch (const Fuzz::FFound& Find)
						{
							Fail(__FILE__, __LINE__, Name + ": " + Find.What);
						}
						const double Seconds = Worked() - Began;
						if (Seconds > 5 * Slower)
						{
							Fail(__FILE__, __LINE__, Name + " took " + std::to_string(Seconds) + " s");
						}
						++GChecks;
						++Replayed;
					}
				}
			}
			CHECK(Fuzz::Targets().size() >= 8 && Replayed > Fuzz::Targets().size());
		});

		Run("fuzzing: an exception that is not a refusal is a find, also once a model method made it an error", [&]
		{
			const Fuzz::FEntry Buggy{.Key = "Buggy", .FunctionPointer = [](std::string_view)
			{ FuzzBatches(true); }};
			const Fuzz::FEntry Refusing{.Key = "Refusing", .FunctionPointer = [](std::string_view)
			{ FuzzBatches(false); }};
			std::string Found;
			try
			{
				Fuzz::RunOne(Buggy, "");
			}
			catch (const Fuzz::FFound& Find)
			{
				Found = Find.What;
			}
			CHECK(Has(Found, "out of range"));
			Fuzz::RunOne(Refusing, ""); // a refusal is allowed
		});
	}

	void BasicsFuzzTestsEach()
	{
		FuzzTests();
	}
} // namespace

extern const FArea BasicsFuzzTests;
constinit const FArea BasicsFuzzTests("fuzz inputs", {}, BasicsFuzzTestsEach);
