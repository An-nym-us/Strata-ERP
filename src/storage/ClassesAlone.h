// How a store gets the classes of its database for one transaction alone (IStore::BeginWithClassesAlone): in short tries with a
// pause between them, and with limits on how long everybody else may have to wait for it.
#pragma once

#include <atomic>
#include <chrono>
#include <functional>

namespace Strata::Core
{

	// In milliseconds. Tests set others.
	struct FClassesAloneLimits
	{
		FClassesAloneLimits() = default;
		FClassesAloneLimits(const FClassesAloneLimits&) = delete;
		FClassesAloneLimits& operator=(const FClassesAloneLimits&) = delete;
		FClassesAloneLimits(FClassesAloneLimits&&) = delete;
		FClassesAloneLimits& operator=(FClassesAloneLimits&&) = delete;
		~FClassesAloneLimits() = default;

		std::atomic<int> OneTry{1000};      // while one waits, whoever begins a transaction waits behind it
		std::atomic<int> Pause{200};        // between two tries: those begin
		std::atomic<int> Standstill{60000}; // for a statement, and for doing nothing: a server that stops lets go
		std::atomic<int> Table{2000};       // for what somebody beside this transaction holds
	};
	FClassesAloneLimits& ClassesAloneLimits() noexcept;

	// The time limit that stands where `Asked` is asked for (0: none) and `Standing` is not to be exceeded.
	constexpr int ShorterLimit(int Asked, int Standing) noexcept
	{
		return Asked <= 0 || Asked > Standing ? Standing : Asked;
	}

	// Calls `TryOnce` with how long it may wait, again and again until it says that it got them, for as long as `AtMost` in all;
	// once at least. False when it never did.
	bool TryForClassesAlone(std::chrono::milliseconds AtMost, const std::function<bool(std::chrono::milliseconds)>& TryOnce);

} // namespace Strata::Core
