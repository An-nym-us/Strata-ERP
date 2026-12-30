// Which logins and keys the front door has been told are somebody's, and whose (FrontDoor.cpp): only those count apart from
// the network they come from, as anybody can write a cookie.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>

namespace Strata::Databases
{
	class FKnownSenders
	{
	public:
		FKnownSenders() noexcept(false) = default; // the map asks for memory
		FKnownSenders(const FKnownSenders&) = delete;
		FKnownSenders& operator=(const FKnownSenders&) = delete;
		FKnownSenders(FKnownSenders&&) = delete;
		FKnownSenders& operator=(FKnownSenders&&) = delete;
		~FKnownSenders() = default;

		using FMoment = std::chrono::steady_clock::time_point;
		static constexpr size_t MostKnown = 100000;
		// So long a login is taken for its person's without asking again. It decides whose turns a request takes and nothing else:
		// what it may do is asked of the database's server each time.
		static constexpr std::chrono::minutes For{5};

		// Whose a login is, 0 when that is not known (any more).
		int64_t PersonOf(int64_t Login, FMoment Now);
		void Remember(int64_t Login, int64_t Person, FMoment Now);

	private:
		struct FKnown
		{
			int64_t Person = 0;
			FMoment Until{};
		};
		std::mutex Mutex{}; // of all below
		std::map<int64_t, FKnown> ByLogin{};
	};
} // namespace Strata::Databases
