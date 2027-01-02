// What a database keeps about its apps, read and written straight in the store: it is asked before any class is built.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>

namespace Strata::Core
{

	struct IStore;

	struct FStoredApps
	{
		std::set<std::string> Installed{};             // switched-off apps included, and any whose own row says so (base among them)
		std::map<std::string, std::string> Versions{}; // the version each app was last set up at (ir.module.module)
		std::map<std::string, std::string> Choices{};  // the admin's choice per app: "off", or "run anyway: <what was accepted>"
		int64_t ClassesNumber = 0;                     // which classes the database is worked with (IStore::ClassesNumber)
		std::map<std::string, std::string> Builds{};   // the build each app was last set up with (AppBuilds.h), where one was noted

		// The version the database has an installed app at; "" when it has none.
		[[nodiscard]] std::string VersionOf(const std::string& App) const;
	};
	FStoredApps ReadStoredApps(IStore& Store);
	// The apps the database says a server should run: those installed, less those its admin switched off, base always.
	std::set<std::string> AppsToRun(const FStoredApps& Stored, const std::set<std::string>& Off);
	// Keeps these choices of the admin ("" takes one away), all of them or none.
	void KeepChoices(IStore& Store, const std::map<std::string, std::string>& Choices);

	// What a choice to run a library without protections is kept as: it ends when the library lacks something else.
	std::string WeakChoice(const std::string& Missing);
	// And one to run a library though it was built against other apps: `Mismatch` as BuildProblems() gives it.
	std::string AnywayChoice(const std::string& Mismatch);

} // namespace Strata::Core
