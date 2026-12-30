// A word of the environment that a test sets for this program.
#pragma once

#include "Harness.h"

#include <cstdlib>
#include <string>
#include <utility>

// A word of this program's own environment, for as long as this lives.
struct FOwnWord
{
	std::string Name;
	FOwnWord(std::string Of, const std::string& Value) noexcept
		: Name(std::move(Of))
	{
		Set(Name, Value.c_str());
	}
	~FOwnWord()
	{
		TakeDown("forgetting a word of the environment", [this]() noexcept
		{ Set(Name, ""); });
	}
	FOwnWord(const FOwnWord&) = delete;
	FOwnWord& operator=(const FOwnWord&) = delete;
	FOwnWord(FOwnWord&&) = delete;
	FOwnWord& operator=(FOwnWord&&) = delete;
	static void Set(const std::string& Of, const char* Value) noexcept
	{
#ifdef _WIN32
		_putenv_s(Of.c_str(), Value);
#else
		*Value == '\0' ? unsetenv(Of.c_str()) : setenv(Of.c_str(), Value, 1);
#endif
	}
};
