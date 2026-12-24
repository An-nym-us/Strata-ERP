// How much memory requests' bodies take, and which are refused for it (BodyMemory.h).
#include "server/BodyMemory.h"
#include "basics/ComputerMemory.h"
#include "basics/OutsideJson.h"
#include "server/ServerReply.h"

#include <algorithm>
#include <atomic>
#include <string>

namespace Strata::Server
{
	namespace
	{
		struct FMost
		{
			std::atomic<size_t> ForBodies{Core::MemoryOfComputer() / 2}, WithAllElse{Core::MemoryOfComputer() / 4 * 3};
		};
		FMost& Most()
		{
			static FMost Made;
			return Made;
		}
		std::atomic<size_t> GTakenByAll{0};
		std::atomic<size_t> GFreed{0}; // since memory was last given back

		// Gives it back, one thread at a time: the others would only wait for the first.
		void GiveBack()
		{
			static std::atomic_flag bGiving;
			if (!bGiving.test_and_set())
			{
				GFreed = 0;
				Core::GiveMemoryBack();
				bGiving.clear();
			}
		}

		// Whether the program has room for all that bodies were promised, whatever it holds already. What was freed and is still held
		// counts as held. Some of what was promised is held as well and counts twice: it refuses too early rather than too late.
		bool IsThereRoom()
		{
			return Core::MemoryHeld() + GTakenByAll <= Most().WithAllElse;
		}
	} // namespace

	void SetMostForBodies(size_t Bytes, size_t WithAllElse)
	{
		Most().ForBodies = Bytes;
		Most().WithAllElse = WithAllElse;
	}

	void SetMostForBodies()
	{
		SetMostForBodies(Core::MemoryOfComputer() / 2, Core::MemoryOfComputer() / 4 * 3);
	}

	FReply NoRoomForBody()
	{
		return Problem(503, "the server is reading as many large requests as it can: try again in a moment", "busy");
	}

	// review: the sum is raised first and looked at after, so two that come at once may both be refused, but never both pass.
	bool FBodyMemory::Take(size_t Bytes)
	{
		GTakenByAll += Bytes;
		Taken += Bytes;
		if (GTakenByAll <= Most().ForBodies)
		{
			if (IsThereRoom())
			{
				return true;
			}
			GiveBack();
			if (IsThereRoom())
			{
				return true;
			}
		}
		GTakenByAll -= Bytes;
		Taken -= Bytes;
		return false;
	}

	bool FBodyMemory::HasRoomFor(size_t Length)
	{
		if (Length <= SmallBody)
		{
			return true;
		}
		constexpr size_t Step = size_t{1} << 20;                    // the program's own memory is not looked at for every piece that comes
		const size_t Needs = (2 * Length + Step - 1) / Step * Step; // a text that grows has room for up to twice its letters
		return Needs <= Taken || Take(Needs - Taken);
	}

	std::optional<FReply> FBodyMemory::Refuses(std::string_view Body)
	{
		const size_t Takes = Core::TakenByReading(Body);
		if (Body.size() <= SmallBody)
		{ // counted, never refused
			GTakenByAll += Takes;
			Taken += Takes;
			return std::nullopt;
		}
		if (Taken + Takes > Most().ForBodies)
		{
			return Problem(413, "this request would take more than " + std::to_string(Most().ForBodies >> 20) + " MB of memory to read: send it in smaller parts");
		}
		return Take(Takes) ? std::nullopt : std::optional(NoRoomForBody());
	}

	FBodyMemory::~FBodyMemory()
	{
		constexpr size_t Often = size_t{64} << 20; // small requests do not pay for it each time
		if ((GFreed += Taken) >= Often)
		{
			GiveBack();
		}
		GTakenByAll -= Taken;
	}
} // namespace Strata::Server
