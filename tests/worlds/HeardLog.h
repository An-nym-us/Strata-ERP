// What the server's log (std::cerr) is told, for tests of what whoever runs the server learns and nobody else does.
#pragma once

#include <basics/WithoutThrowing.h>

#include <iostream>
#include <sstream>
#include <string>

// What the server's log is told while it lives.
class FHeardLog
{
public:
	FHeardLog() noexcept(false)
		: Usual(std::cerr.rdbuf(Log.rdbuf()))
	{
	}
	~FHeardLog()
	{
		Strata::Core::WithoutThrowing("giving the log back", [this]
		{ std::cerr.rdbuf(Usual); });
	}
	FHeardLog(const FHeardLog&) = delete;
	FHeardLog(FHeardLog&&) = delete;
	FHeardLog& operator=(const FHeardLog&) = delete;
	FHeardLog& operator=(FHeardLog&&) = delete;
	[[nodiscard]] std::string Text() const
	{
		return Log.str();
	}

private:
	std::ostringstream Log{};
	std::streambuf* Usual;
};
