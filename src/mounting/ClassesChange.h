// Changing the classes of the database while servers work with it: somebody writes what an app declares out of records, the classes
// are made with it, and all of it is saved in one transaction or nothing is. The request or the background job that wants it does
// its own part through functions (src/server/ServerClassRoutes.h); what goes for both is here.
#pragma once

#include "Strata/sdk/SdkText.h"
#include "models/Registry.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace Strata::Core
{
	class FClassesTry;
	struct FEnv;

	// The method by which a background job says that it is one of these (ir.job's method_name).
	inline constexpr const char* ClassesJob = "/classes";

	// Tests set others.
	struct FClassesChangeLimits
	{
		FClassesChangeLimits() = default;
		FClassesChangeLimits(const FClassesChangeLimits&) = delete;
		FClassesChangeLimits& operator=(const FClassesChangeLimits&) = delete;
		FClassesChangeLimits(FClassesChangeLimits&&) = delete;
		FClassesChangeLimits& operator=(FClassesChangeLimits&&) = delete;
		~FClassesChangeLimits() = default;

		std::atomic<int> Patience{5000};         // milliseconds, for the gate, for the classes of this server, and for the turn of the apps: each
		std::atomic<int> TimeOfRequest{60000};   // milliseconds in all, in which everybody waits
		std::atomic<int> TimeOfJob{600000};      // the same for a background job
		std::atomic<int> ValuesOfRequest{20000}; // the most values a request may have written into records that are there
	};
	FClassesChangeLimits& ClassesChangeLimits() noexcept;

	// What is declared cannot be: another try would end the same way. What it says is for whoever wrote it.
	class FClassesRefused final : public FError
	{
	public:
		FClassesRefused() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};
	// Something of what it takes was not free in time: nothing has changed, and a later try may do it.
	class FClassesBusy final : public FError
	{
	public:
		FClassesBusy() = delete; // as above
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	// Whoever has the classes changed.
	struct FClassesAsker
	{
		std::string App{};      // whose route it is, and what it declares must all fit
		int64_t MostValues = 0; // written into records that are there; 0: as many as there are
		// Makes an environment for whoever asks, asks in it whether they may, and calls what it is given with it. Called once the
		// classes are held alone: its first transaction is the one all of this is done in.
		std::function<void(const std::function<void(FEnv&)>&)> InTheirName{};
		// Writes what is declared, with the classes there are. False: all is to be taken back.
		std::function<bool(FEnv&)> Before{};
		// Does the rest with the new ones, in an environment of theirs, for the same person in the same transaction. False: as above.
		std::function<bool(FEnv&)> After{};
	};

	// The classes of the apps with nothing declared, for RehearseClasses. Made before a transaction is open (Runtime.h says why).
	std::shared_ptr<FRegistry> ClassesOfCode();
	// Does the first half in `Around`, whose work is taken back afterwards, and makes the classes in memory alone: what is refused
	// here stops nobody. Throws what does not fit; false where Before said so.
	bool RehearseClasses(FEnv& Around, const std::shared_ptr<FRegistry>& Plain, const FClassesAsker& Asker);
	// Changes the classes, for this server and the database; the others take it up as they do any change of apps. Called by
	// whoever is alone at this server's gate, with no transaction open. False: Before or After said so, and nothing has changed, as
	// after everything that is thrown. `Try` is noted before another one's turn comes.
	bool ChangeClasses(const FClassesAsker& Asker, FClassesTry& Try);
} // namespace Strata::Core
