// The fuzz harness: what every fuzz target shares. A target is one reader of outside text,
// given bytes; the rule for each is that only the reader's own refusal (Strata::FError)
// may come out: never a crash, never another exception, never more than a few seconds.
//
// Each target file is built twice: alone with libFuzzer and AddressSanitizer
// (tests/fuzz/CMakeLists.txt, tools/test.ps1 -Fuzz), and inside strata_tests, which
// replays every saved input (tests/fuzz/seeds/<Key>, tests/fuzz/finds/<Key>) on each check.
#pragma once

#include "worlds/OfTest.h"

#include <Strata/Host.h>
#include <Strata/Sdk.h>

#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Fuzz
{
	using FTarget = void (*)(std::string_view Input);

	struct FEntry
	{
		const char* Key; // the folder its inputs are kept in
		FTarget FunctionPointer;
	};

	// Every target of this program, by the names of their files: the build writes the list (strata_list_fuzz_targets).
	TListView<const FEntry* const> Targets() noexcept;

	// Runs one input through a target: Strata::FError is the reader's refusal and passes;
	// anything else is a find, an FFault too (another exception that came out of a model
	// method as an error). In a fuzz program a find aborts, so libFuzzer keeps the input.
	void RunOne(const FEntry& Target, std::string_view Input);

	// What the reader did is wrong although nothing crashed: a find.
	[[noreturn]] void Found(const std::string& What);
	inline void Expect(bool bHolds, const char* What)
	{
		if (!bHolds)
		{
			Found(What);
		}
	}

	// Does work in which a reader may refuse the input, for a target that goes on afterwards; whether it was done to its end.
	template <typename RefusalType, typename WorkType>
	bool WasTaken(const WorkType& Work)
	{
		try
		{
			Work();
			return true;
		}
		catch (const RefusalType&)
		{
			return false;
		}
	}

	// The database every target works on, made once per process where the first call says, with the contacts and sale apps and
	// the harness's own app (a model with every kind of field). strata_tests names what its tests use: what PostgreSQL gives
	// back is read too.
	void Setup(const std::string& Storage = "memory");
	// Files are kept in a folder of the computer's temporary ones, where nothing else said where.
	void KeepFiles();
	// A fresh environment for one input. Whatever it wrote is undone when it goes, so the
	// store is as the input found it and a find replays the same way.
	struct FScope
	{
		FScope() noexcept(false);
		~FScope();
		FScope(const FScope&) = delete;
		FScope& operator=(const FScope&) = delete;
		FScope(FScope&&) = delete;
		FScope& operator=(FScope&&) = delete;
		[[nodiscard]] Strata::FEnv Env() const noexcept
		{
			return Strata::FEnv(Handle.get());
		}
		[[nodiscard]] st_env* Raw() const noexcept
		{
			return Handle.get();
		}

	private:
		Host::FEnvPtr Handle;
	};

	// While it lives, whatever is saved on fuzz.thing is refused once all of it is done: for requests, which
	// keep what they did by themselves.
	struct FTakenBack
	{
		FTakenBack() noexcept;
		~FTakenBack();
		FTakenBack(const FTakenBack&) = delete;
		FTakenBack& operator=(const FTakenBack&) = delete;
		FTakenBack(FTakenBack&&) = delete;
		FTakenBack& operator=(FTakenBack&&) = delete;
	};

	// The administrator, logged in with a password made for this.
	inline constexpr const char* Password = "a password for fuzzing";
	const std::string& AdministratorsCookie();

	// A request written as text: "METHOD /path", then a header a line ("Name: value") up to an empty line, then the body.
	struct FWrittenRequest
	{
		std::string Method{}, Path{}, Body{};
		std::vector<std::pair<std::string, std::string>> Headers{};
	};
	FWrittenRequest ReadRequest(std::string_view Input);

	// Splits an input into parts at a line holding only "====", for targets that take several texts.
	std::vector<std::string_view> Parts(std::string_view Input, size_t Most);

	// What a client is sent for a view (get_view), plainly and in French: it must be well-formed
	// XML, and every condition the server adds as JSON (domain-json, context-json) must be JSON.
	void ShowView(const Strata::FEnv& Env, const char* Model, int64_t ViewId);

	// Raised in strata_tests instead of aborting, so a replayed find is reported and the run goes on.
	struct FFound : std::exception
	{
		explicit FFound(std::string InWhat) noexcept
			: What(std::move(InWhat))
		{
		}
		[[nodiscard]] const char* what() const noexcept override;
		std::string What;
	};
} // namespace Strata::Fuzz

// Declares the fuzz target of the file FuzzPyValue.cpp: STRATA_FUZZ_TARGET(PyValue) { ... Input ... }
#define STRATA_FUZZ_TARGET(Key)                                     \
	namespace                                                       \
	{                                                               \
		struct FTakes##Key                                          \
		{                                                           \
			static void Take(std::string_view Input);               \
		};                                                          \
	}                                                               \
	namespace Strata::Fuzz                                          \
	{                                                               \
		extern const FEntry Fuzz##Key;                              \
		constinit const FEntry Fuzz##Key{#Key, &FTakes##Key::Take}; \
	}                                                               \
	void FTakes##Key::Take(std::string_view Input)
