// The context of an environment: values that hold for the work below the place they were given at, the newest winning.
#pragma once

#include "basics/Values.h"

#include <deque>
#include <optional>
#include <utility>
#include <vector>

namespace Strata::Core
{

	class FContextValues
	{
	public:
		using FFrame = std::vector<std::pair<st_name, FVal>>; // what one WithContext() gave

		// Puts values in force; gives how many frames there are now, which Pop() takes to end this one.
		uint32_t Push(FFrame Frame)
		{
			Frames.push_back(std::move(Frame));
			return NumberAs<uint32_t>(Frames.size());
		}
		// Takes the newest frame off when it is the one numbered `Pushed` or came after it; nothing when those are gone.
		std::optional<FFrame> Pop(uint32_t Pushed) noexcept
		{
			if ((Pushed == 0U) || Frames.size() < Pushed)
			{
				return std::nullopt;
			}
			FFrame Last = std::move(Frames.back());
			Frames.pop_back();
			return Last;
		}
		[[nodiscard]] const FFrame& Newest() const noexcept
		{
			return Frames.back();
		}
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return Frames.empty();
		}
		// The value in force for a name; null when nothing gave one.
		[[nodiscard]] const FVal* Find(st_name Key) const;
		// The one that was in force before the newest values were given.
		[[nodiscard]] const FVal* FindBelowNewest(st_name Key) const;
		// The frame with this number came with a request: whoever sent it chose what it holds, so its default_<field> values are
		// checked before use (ContextDefault). 0: none did. Gives the one marked before.
		uint32_t MarkAsked(uint32_t Frame) noexcept
		{
			return std::exchange(Asked, Frame);
		}
		// Goes through what was given for a name, the newest first, until `Take(Value, bAsked)` says yes; gives that value.
		template <typename FTake>
		[[nodiscard]] const FVal* FindWhere(st_name Key, const FTake& Take) const
		{
			for (size_t At = Frames.size(); At-- > 0;)
			{
				for (const auto& [Name, Value] : Frames.at(At))
				{
					if (Name == Key)
					{
						if (Take(Value, At + 1 == Asked))
						{
							return &Value;
						}
						break;
					}
				}
			}
			return nullptr;
		}

	private:
		std::deque<FFrame> Frames{}; // the newest last
		uint32_t Asked = 0;          // counted from 1
	};

} // namespace Strata::Core
