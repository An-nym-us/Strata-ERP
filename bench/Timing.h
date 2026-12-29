// How the benchmarks take time.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>

// What a measured loop worked out goes here, so that the compiler cannot leave the loop out.
extern volatile int64_t GSink;
extern volatile double GFsink;

inline double Seconds() noexcept
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The quickest of five runs of Body(Count), in nanoseconds for each of its `Count` steps.
template <class F>
double NsPer(uint64_t Count, const F& Body)
{
	double Best = 1e300;
	for (int Round = 0; Round < 5; ++Round)
	{
		const double Began = Seconds();
		Body(Count);
		Best = std::min(Best, (Seconds() - Began) * 1e9 / static_cast<double>(Count));
	}
	return Best;
}
