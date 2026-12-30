// Work that may go wrong where nothing may be thrown: what ends with an object, and what answers a plain C interface. An
// exception let go there would end the whole server, and with it the work of everybody else.
#pragma once
#include "basics/StackRoom.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <type_traits>
#include <utility>

namespace Strata::Core
{

	// The class of an exception, as the compiler names it. Windows makes that name when it is asked for the first time, and has none
	// to give when there is no memory left: it is then said that there is none.
	const char* KindOf(const std::exception& Why) noexcept;

	// Says in the log what the exception being dealt with is, after `Doing`. Without memory for its words it says that.
	void TellInLog(const char* Doing) noexcept;

	// Does the work; what goes wrong is said in the log and goes no further.
	template <typename WorkType>
	void WithoutThrowing(const char* Doing, WorkType&& Work) noexcept
	{
		try
		{
			std::forward<WorkType>(Work)();
		}
		catch (...)
		{
			TellInLog(Doing);
		}
	}

	// What becomes of the process after a trouble that is kept as a crash report.
	enum class EAfterTrouble : std::uint8_t
	{
		GoesOn,
		Ends
	};
	// Keeps a trouble as a crash report: its kind, and its words. src/crashes knows how, which is built on this part.
	using FKeepTrouble = void (*)(const char* Kind, const char* Words, EAfterTrouble After) noexcept;
	// Who keeps them from now on; none: they are only said in the log.
	void KeepTroublesWith(FKeepTrouble Keep) noexcept;
	// As TellInLog(), and kept as a crash report.
	void TellAndKeep(const char* Doing, EAfterTrouble After) noexcept;

	// Does the work; whether it ended without a trouble. One is said in the log and kept as a crash report.
	template <typename WorkType>
	bool EndsWell(const char* Doing, WorkType& Work, EAfterTrouble After) noexcept
	{
		try
		{
			Work();
			return true;
		}
		catch (...)
		{
			TellAndKeep(Doing, After);
			return false;
		}
	}

	// What a thread does that has an end of its own: what goes wrong in it is said in the log, and ends that thread alone.
	// Not for one the server cannot do without (ForLastingThread, ForVitalThread): nobody would notice that it is gone.
	template <typename WorkType>
	auto ForThread(const char* Doing, WorkType Work)
	{
		return [Doing, Body = std::move(Work)]() mutable noexcept
		{
			const FRoomForCrash Room;
			WithoutThrowing(Doing, Body);
		};
	}

	// How long a lasting thread rests after a trouble: at first, and at most. A job whose server says nothing of it for two
	// minutes is taken over, so the thread that says it must be back sooner.
	inline constexpr std::chrono::milliseconds FirstRest{1000}, MostRest{30000};

	// What a thread does that has to live as long as the server: what goes wrong is said in the log and kept as a crash
	// report, and after a rest, twice as long each time, the work begins anew. `RestFor` waits that long, and says whether
	// it is time to stop. An end of the work without a trouble is the thread's too.
	template <typename WorkType, typename RestType>
	auto ForLastingThread(const char* Doing, WorkType Work, RestType RestFor)
	{
		return [Doing, Body = std::move(Work), Waits = std::move(RestFor)]() mutable noexcept(std::is_nothrow_invocable_v<RestType&, std::chrono::milliseconds>)
		{
			const FRoomForCrash Room;
			std::chrono::milliseconds Rest = FirstRest;
			while (!EndsWell(Doing, Body, EAfterTrouble::GoesOn) && !Waits(Rest))
			{
				Rest = (std::min)(Rest * 2, MostRest); // in brackets: windows.h has a macro of this name
			}
		};
	}

	// What a thread does without which the process is of no use, and which cannot begin anew: after a trouble the process ends
	// with an error, so that whoever keeps it running starts it again, and the crash report is read at that start.
	template <typename WorkType>
	auto ForVitalThread(const char* Doing, WorkType Work) noexcept(std::is_nothrow_move_constructible_v<WorkType>)
	{
		return [Doing, Body = std::move(Work)]() mutable noexcept
		{
			const FRoomForCrash Room;
			if (!EndsWell(Doing, Body, EAfterTrouble::Ends))
			{
				std::terminate(); // ends: main() waits for this thread, and cannot be told; the crash report is written
			}
		};
	}

} // namespace Strata::Core
