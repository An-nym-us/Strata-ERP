// What one piece of work has taken so far (WorkMeasure.h).
#include "basics/WorkMeasure.h"
#include "basics/HeldMemory.h"
#include "basics/MemoryLimits.h"
#include "basics/OutsideJson.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Core
{
	const char* FTooLargeToRead::what() const noexcept
	{
		return FError::what();
	}

	namespace
	{
		thread_local FWorkMeasure* GMeasure = nullptr;

		// The limits are looked at again after this much more, not for every value.
		constexpr size_t LookEvery = size_t{64} * 1024;

		std::string LimitInMegabytes()
		{
			return std::to_string(GMemoryLimit.load(std::memory_order_relaxed) / (size_t{1024} * 1024));
		}
	} // namespace

	std::atomic<int> GWholeRequestSeconds{0};
	std::atomic<int> GBatchSeconds{0};

	FWorkMeasure::FWorkMeasure(std::chrono::milliseconds Most) noexcept
		: Before(GMeasure)
	{
		if (Most.count() > 0)
		{
			Until = std::chrono::steady_clock::now() + Most;
		}
		GMeasure = this;
	}

	FWorkMeasure::~FWorkMeasure()
	{
		GMeasure = Before;
	}

	void FWorkMeasure::CheckTime()
	{
		if ((GMeasure != nullptr) && GMeasure->Until && std::chrono::steady_clock::now() > *GMeasure->Until) // untested (> as >=): to the tick, either way is a limit
		{
			throw FError(std::string("This took longer than one request may, and was stopped. Ask for less at once; whoever runs the server says how long that is (") + GMeasure->Setting + ").");
		}
	}

	std::chrono::milliseconds FWorkMeasure::AtMost(std::chrono::milliseconds Most) noexcept
	{
		if (GMeasure == nullptr || !GMeasure->Until)
		{
			return Most;
		}
		const auto Left = std::chrono::duration_cast<std::chrono::milliseconds>(*GMeasure->Until - std::chrono::steady_clock::now());
		return std::min(std::max(Left, std::chrono::milliseconds(1)), Most); // none left is no limit to a measure: the shortest there is
	}

	FWorkMeasure::FSooner::FSooner(std::chrono::milliseconds Most, const char* InSetting) noexcept
		: Work(GMeasure), UntilBefore((Work != nullptr) ? Work->Until : std::nullopt), SettingBefore((Work != nullptr) ? Work->Setting : "")
	{
		const auto End = std::chrono::steady_clock::now() + Most;
		if ((Work != nullptr) && Most.count() > 0 && (!UntilBefore || End < *UntilBefore)) // untested (< as <=): to the tick, either way is a limit
		{
			Work->Until = End;
			Work->Setting = InSetting;
		}
	}

	FWorkMeasure::FSooner::~FSooner()
	{
		if (Work != nullptr)
		{
			Work->Until = UntilBefore;
			Work->Setting = SettingBefore;
		}
	}

	bool FWorkMeasure::IsTooMuch(size_t Bytes) const noexcept
	{
		const size_t Limit = GMemoryLimit.load(std::memory_order_relaxed);
		return (Limit != 0U) && AskedBytes + AnswerBytes + Bytes > Limit; // untested (> as >=): to the byte, either way is a limit
	}

	void FWorkMeasure::LookAtMemory(size_t Bytes)
	{
		if (IsTooMuch(Bytes))
		{
			throw FError("this answer would take more than " + LimitInMegabytes() + " MB of memory: ask for fewer records or fields at once, or raise the limit");
		}
		const size_t All = AskedBytes + AnswerBytes + Bytes;
		Share.Hold(All);
		FHeldMemory::Check();
		LookedAt = All;
	}

	void FWorkMeasure::CountAnswer(size_t Bytes)
	{
		if (GMeasure == nullptr)
		{
			return;
		}
		FWorkMeasure& Here = *GMeasure;
		if (Here.AskedBytes + Here.AnswerBytes + Bytes > Here.LookedAt + LookEvery) // untested (> as >=): a look a byte sooner
		{
			CheckTime();
			Here.LookAtMemory(Bytes);
		}
		Here.AnswerBytes += Bytes;
	}

	size_t FWorkMeasure::Answer() noexcept
	{
		return (GMeasure != nullptr) ? GMeasure->AnswerBytes : 0;
	}

	void FWorkMeasure::AnswerIs(size_t Bytes) noexcept
	{
		if (GMeasure != nullptr)
		{
			GMeasure->AnswerBytes = Bytes;
			GMeasure->LookedAt = std::min(GMeasure->LookedAt, GMeasure->AskedBytes + Bytes);
			GMeasure->Share.Keep(GMeasure->LookedAt);
		}
	}

	FWorkMeasure::FHeld::FHeld(FHeld&& Other) noexcept
		: Bytes(std::exchange(Other.Bytes, size_t{0}))
	{
	}

	FWorkMeasure::FHeld::~FHeld()
	{
		LetGo();
	}

	void FWorkMeasure::FHeld::Count(size_t More)
	{
		CountAnswer(More);
		Bytes += More;
	}

	void FWorkMeasure::FHeld::LetGo(size_t ButFor) noexcept
	{
		const size_t Less = Bytes - std::min(Bytes, ButFor);
		AnswerIs(Answer() - std::min(Answer(), Less)); // an answer begun anew has let go of it already
		Bytes -= Less;
	}

	void FWorkMeasure::CountAsked(std::string_view Text)
	{
		if (GMeasure == nullptr)
		{
			return;
		}
		FWorkMeasure& Here = *GMeasure;
		if (std::equal_to<const void*>{}(Here.First.data(), Text.data()) && Here.First.size() == Text.size())
		{
			return;
		}
		const size_t Taken = TakenByReading(Text);
		if (Here.IsTooMuch(Taken))
		{
			throw FTooLargeToRead("this request would take more than " + LimitInMegabytes() + " MB of memory to read: send it in smaller parts, or ask whoever runs the server for more (limit_memory_mb)");
		}
		Here.LookAtMemory(Taken);
		Here.AskedBytes += Taken;
		if (Here.First.data() == nullptr)
		{ // only now: one that was refused is refused each time
			Here.First = Text;
		}
	}

	void FWorkMeasure::MayWrite(size_t Most, const char* Refusal) noexcept
	{
		if (GMeasure != nullptr)
		{
			GMeasure->MostWritten = Most;
			GMeasure->WhyNoMore = Refusal;
		}
	}

	void FWorkMeasure::CountWritten(size_t Rows, size_t TextsOfEach)
	{
		if ((GMeasure == nullptr) || !GMeasure->MostWritten)
		{
			return;
		}
		constexpr size_t OfOneRow = 200;
		const size_t Bytes = Rows * (OfOneRow + TextsOfEach);
		if (GMeasure->WrittenBytes + Bytes > *GMeasure->MostWritten)
		{
			throw FError(GMeasure->WhyNoMore);
		}
		GMeasure->WrittenBytes += Bytes;
	}

} // namespace Strata::Core
