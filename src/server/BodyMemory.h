// The memory requests' bodies take, on their way and when they are read, counted before it is taken.
#pragma once
#include "Strata/Server.h"

#include <cstddef>
#include <optional>
#include <string_view>

namespace Strata::Server
{
	// A body of this many bytes at the most is read from strangers too, and is never refused for want of memory: nobody's large
	// requests keep others from logging in and working.
	inline constexpr size_t SmallBody = size_t{64} * 1024;

	// How many bytes all bodies under way may take together, those on their way and those that are read: half of what the
	// computer has unless said. And how many the whole program may hold with them, whatever else it holds: three quarters.
	void SetMostForBodies(size_t Bytes, size_t WithAllElse);
	void SetMostForBodies(); // as it is unless said

	// What one body takes, for as long as this lives. It is made before the body is and ends after it: what the body took goes back
	// to the system then, and only then may the next one count on it.
	class FBodyMemory
	{
	public:
		FBodyMemory() = default;
		~FBodyMemory();
		FBodyMemory(const FBodyMemory&) = delete;
		FBodyMemory& operator=(const FBodyMemory&) = delete;

		// Counts the bytes of a body on its way, before the next of them are taken in: `Length`, with them. False: there is no room.
		bool HasRoomFor(size_t Length);
		// Counts what reading it takes, before it is read. The answer instead of reading it: it takes more than there is for all
		// (413), or than is left at this moment (503).
		std::optional<FReply> Refuses(std::string_view Body);

	private:
		size_t Taken = 0;
		bool Take(size_t Bytes);
	};
	// The answer to a body there is no room for at this moment.
	FReply NoRoomForBody();
} // namespace Strata::Server
