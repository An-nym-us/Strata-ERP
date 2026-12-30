// What a test and the methods of its models share, for as long as the test runs: made when it is first asked for, and
// ended with the test, the last one made first. A fuzz program ends them at its end (tests/fuzz/Harness.cpp).
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

// Runs `Work` when the test that runs now is over: before what was handed in earlier.
void AtTestEnd(std::function<void()> Work);

// static constinit TOfTest<FStrings> GTold;   then   GTold->push_back("draft")   and   *GTold = {}
template <class T>
class TOfTest
{
public:
	constexpr TOfTest() = default;
	TOfTest(const TOfTest&) = delete;
	TOfTest& operator=(const TOfTest&) = delete;
	TOfTest(TOfTest&&) = delete;
	TOfTest& operator=(TOfTest&&) = delete;
	~TOfTest() = default;

	T& operator*()
	{
		if (T* const There = Held.load())
		{
			return *There;
		}
		return Make();
	}
	T* operator->()
	{
		return &**this;
	}

private:
	// Threads of a server may be the first to ask, several at once.
	T& Make()
	{
		static constinit std::mutex Making;
		const std::scoped_lock<std::mutex> Lock(Making);
		if (!Held)
		{
			auto Made = std::make_shared<T>();
			T* const There = Made.get();
			AtTestEnd([this, Kept = std::move(Made)]() mutable noexcept
			{
				Held = nullptr;
				Kept.reset();
			});
			Held = There;
		}
		return *Held;
	}

	std::atomic<T*> Held{nullptr};
};
