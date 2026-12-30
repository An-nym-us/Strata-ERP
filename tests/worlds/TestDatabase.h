// The end of a database that a test made on the server the tests use.
#pragma once
#include "Harness.h"
#include "storage/PostgresDatabases.h"

#include <chrono>
#include <optional>
#include <string>
#include <thread>

// Removes it, waiting without hurry for whoever is in it still, or holds the server's list of databases: a test beside
// this one may lock that. One that stays fails the test and is not thrown, as a world's end may not throw (757).
inline void RemoveTestDatabase(const std::string& Name)
{
	const auto Until = std::chrono::steady_clock::now() + std::chrono::minutes(10);
	for (;; std::this_thread::sleep_for(std::chrono::milliseconds(500)))
	{
		bool bRemoved = false;
		std::string Why;
		try
		{
			Strata::Core::RemoveDatabase(Program().Postgres, Name, std::nullopt, std::chrono::minutes(10));
			bRemoved = true;
		}
		catch (const std::exception& Problem)
		{
			Why = Problem.what();
		}
		if (bRemoved)
		{
			return;
		}
		if (std::chrono::steady_clock::now() >= Until)
		{
			Fail(__FILE__, __LINE__, Why);
			return;
		}
	}
}
