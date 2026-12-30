// The memory of the XML library (pugixml) running out in the middle of some work, at every place where it asks for more.
#pragma once

#include "Harness.h"

#include <pugixml.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>

// Gives the library so many pieces of memory, refuses it the next few, and gives it all others.
class FXmlMemory
{
public:
	// Does the work so. Answers whether it was refused with an `ErrorType`; where not, `Made` is what it made.
	template <typename ErrorType, typename WorkType>
	static bool IsRefused(const WorkType& Work, size_t Pieces, size_t Refusals, std::string& Made)
	{
		Held = {.Give = pugi::get_memory_allocation_function(), .Pieces = Pieces, .Refusals = Refusals, .bRefused = false};
		pugi::set_memory_management_functions(&FXmlMemory::Ask, pugi::get_memory_deallocation_function());
		bool bSaid = false;
		try
		{
			Made = Work();
		}
		catch (const ErrorType&)
		{
			bSaid = true;
		}
		catch (...)
		{
			GiveAll();
			throw;
		}
		GiveAll();
		return bSaid;
	}
	// Whether the last work asked for a piece it was refused.
	static bool WasShort() noexcept
	{
		return Held.bRefused;
	}

private:
	struct FState
	{
		pugi::allocation_function Give = nullptr;
		size_t Pieces = 0, Refusals = 0;
		bool bRefused = false;
	};
	static FState Held;
	static void GiveAll()
	{
		pugi::set_memory_management_functions(Held.Give, pugi::get_memory_deallocation_function());
	}
	static void* Ask(size_t Bytes) noexcept
	{
		if (Held.Pieces > 0)
		{
			--Held.Pieces;
		}
		else if (Held.Refusals > 0)
		{
			--Held.Refusals;
			Held.bRefused = true;
			return nullptr;
		}
		return Held.Give(Bytes);
	}
};

// Has the same work done with no memory for the library, with one piece, with two and so on until it is enough; what is
// refused is one piece, and then all that come after it too. Each time the work makes what it makes with all of its memory, or
// is refused with an `ErrorType`: never something with a part missing. Answers how often it was refused.
template <typename ErrorType, typename WorkType>
size_t RefusedOrWhole(const WorkType& Work)
{
	const std::string Whole = Work();
	size_t Refused = 0;
	for (const size_t Refusals : {size_t{1}, SIZE_MAX})
	{
		bool bEnough = false;
		for (size_t Pieces = 0; !bEnough && Pieces < 10000; ++Pieces)
		{
			std::string Made;
			const bool bSaid = FXmlMemory::IsRefused<ErrorType>(Work, Pieces, Refusals, Made);
			bEnough = !FXmlMemory::WasShort();
			Refused += bSaid ? 1 : 0;
			if (bSaid ? bEnough : Made != Whole)
			{
				CHECK_EQ("without piece " + std::to_string(Pieces) + ": " + Made.substr(0, 1000), Whole.substr(0, 1000));
				return Refused;
			}
		}
		CHECK(bEnough);
	}
	return Refused;
}
