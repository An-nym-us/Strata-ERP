// What one piece of work has taken so far: how long it lasts, how large its answer has become, how much it has written.
#pragma once

#include "basics/HeldMemory.h"
#include "basics/MemoryLimits.h"

#include <Strata/Sdk.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <optional>
#include <string_view>

namespace Strata::Core
{

	extern std::atomic<int> GWholeRequestSeconds; // how long a whole request may take, all its calls together; 0: no limit
	extern std::atomic<int> GBatchSeconds;        // how long an all-or-nothing batch may take, which keeps the rows it changed from everybody else until its end; 0: no limit of its own

	// A request that would take more to read than one piece of work may hold (GMemoryLimit), and is not read (413).
	class FTooLargeToRead : public FError
	{
	public:
		FTooLargeToRead() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	// One of these lives for as long as a request with all its calls, or a background job, is worked on by its thread. What
	// the work does is counted where it does it, by whoever does it: without one of these nothing is counted or refused.
	class FWorkMeasure
	{
	public:
		// None at all, or no time: the work may take as long as it does.
		explicit FWorkMeasure(std::chrono::milliseconds Most = {}) noexcept;
		~FWorkMeasure();
		FWorkMeasure(const FWorkMeasure&) = delete;
		FWorkMeasure& operator=(const FWorkMeasure&) = delete;
		FWorkMeasure(FWorkMeasure&&) = delete;
		FWorkMeasure& operator=(FWorkMeasure&&) = delete;

		// Throws once the work has lasted as long as it may, and again each time it is asked. Asked wherever work goes to the
		// database or adds to its answer.
		static void CheckTime();
		// `Most`, or what the thread's work has left where that is less: how long a piece of it with a measure of its own may take.
		static std::chrono::milliseconds AtMost(std::chrono::milliseconds Most) noexcept;

		// While one of these lives, the thread's work ends sooner: this much time from now, unless it was to end before that
		// anyway. No time changes nothing. Afterwards it has the time it had.
		class FSooner
		{
		public:
			// `InSetting` says how long it is, for whoever is stopped.
			FSooner(std::chrono::milliseconds Most, const char* InSetting) noexcept;
			~FSooner();
			FSooner(const FSooner&) = delete;
			FSooner& operator=(const FSooner&) = delete;
			FSooner(FSooner&&) = delete;
			FSooner& operator=(FSooner&&) = delete;

		private:
			FWorkMeasure* const Work;
			const std::optional<std::chrono::steady_clock::time_point> UntilBefore;
			const char* const SettingBefore;
		};

		// Counts what the answer (or a file, a document) takes more, before or as it is made. Refused once it is past what one
		// piece of work may hold (GMemoryLimit), or the server has no more for it (NoMemoryNow).
		static void CountAnswer(size_t Bytes);
		// What was counted so far, and a part of it let go of again: AnswerIs(what it was before).
		static size_t Answer() noexcept;
		static void AnswerIs(size_t Bytes) noexcept;

		// What a piece of the work holds only for a while: counted as an answer is, before it is taken, and let go of with this.
		class FHeld
		{
		public:
			FHeld() = default;
			FHeld(FHeld&& Other) noexcept;
			~FHeld();
			FHeld(const FHeld&) = delete;
			FHeld& operator=(const FHeld&) = delete;
			FHeld& operator=(FHeld&&) = delete;

			void Count(size_t More);
			// Lets go of all but this much.
			void LetGo(size_t ButFor = 0) noexcept;

		private:
			size_t Bytes = 0;
		};

		// Counts what reading a request's text makes of it, before it is read. The work's first text counts
		// once, however often it is said (a clash has it read again); every other one is added. FTooLargeToRead
		// when it is past what the work may hold; NoMemoryNow as for an answer.
		static void CountAsked(std::string_view Text);

		// How many bytes the work may write to the database, and what it is told when it wants more. Said again, what was
		// written before still counts.
		static void MayWrite(size_t Most, const char* Refusal) noexcept;
		// Counts rows about to be written, each with this many bytes of texts: refused before a statement is sent. A row is
		// written anew when any of it changes, so each counts for something by itself.
		static void CountWritten(size_t Rows, size_t TextsOfEach);

	private:
		[[nodiscard]] bool IsTooMuch(size_t Bytes) const noexcept;
		void LookAtMemory(size_t Bytes);

		FWorkMeasure* const Before;                                   // the thread's, until this one goes
		std::optional<std::chrono::steady_clock::time_point> Until{}; // none: it does not end
		const char* Setting = "limit_time_request";                   // which one says so
		size_t AnswerBytes = 0, AskedBytes = 0, LookedAt = 0;
		std::string_view First{}; // text that was counted: only where it is and how long, it may be gone
		size_t WrittenBytes = 0;
		std::optional<size_t> MostWritten{};
		const char* WhyNoMore = "";
		FMemoryShare Share{};
		FHeldMemory Memory{}; // whatever else it takes, counted here or not
	};

} // namespace Strata::Core
