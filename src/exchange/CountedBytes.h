// Bytes that grow while a file is written, counted before they are taken (WorkMeasure.h).
#pragma once

#include "basics/WorkMeasure.h"

#include <algorithm>
#include <string>
#include <string_view>

namespace Strata::Core::Sheets
{

	class FCountedBytes
	{
	public:
		FCountedBytes() noexcept = default;
		explicit FCountedBytes(std::string_view First)
		{
			Add(First);
		}
		FCountedBytes(const FCountedBytes&) = delete;
		FCountedBytes& operator=(const FCountedBytes&) = delete;
		FCountedBytes(FCountedBytes&&) = delete;
		FCountedBytes& operator=(FCountedBytes&&) = delete;
		~FCountedBytes() = default;

		// They are moved to a wider place when there is no more room: until that is done, both are held.
		void Add(std::string_view More)
		{
			const size_t Needed = Bytes.size() + More.size();
			if (Needed > Bytes.capacity())
			{ // untested (> as >=): a move sooner
				const size_t Wider = std::max(Needed, 2 * Bytes.capacity());
				Held.Count(Wider);
				Bytes.reserve(Wider);
				Held.LetGo(Wider);
			}
			Bytes += More;
		}
		[[nodiscard]] std::string_view View() const noexcept
		{
			return Bytes;
		}
		// What there is, counted from now on as a part of the answer, which whoever gets it makes.
		std::string Take()
		{
			Held.LetGo();
			FWorkMeasure::CountAnswer(Bytes.capacity());
			return std::move(Bytes);
		}
		void Clear() noexcept
		{
			std::string().swap(Bytes);
			Held.LetGo();
		}

	private:
		std::string Bytes{};
		FWorkMeasure::FHeld Held{};
	};

} // namespace Strata::Core::Sheets
