// Errors kept apart from the place they were caught at (std::exception_ptr), as a thread's or a copy's are.
#include "Harness.h"
#include "Strata/Sdk.h"

#include <cstdint>
#include <exception>
#include <string>
#include <type_traits>

using namespace Strata;

namespace
{
	// Throws one of this kind from the header, as it is thrown everywhere, and gives it back kept.
	std::exception_ptr KeptError(uint32_t Kind, const std::string& Words)
	{
		try
		{
			Detail::Throw(Kind, Words);
		}
		catch (const FError&)
		{
			return std::current_exception();
		}
	}
} // namespace

// Copied by the runtime while it is thrown and kept: a copy that could throw would end the program.
static_assert(std::is_nothrow_copy_constructible_v<FError> && std::is_nothrow_copy_assignable_v<FError>);
static_assert(std::is_nothrow_copy_constructible_v<FAccessError> && std::is_nothrow_copy_constructible_v<FValidationError>);
static_assert(std::is_nothrow_copy_constructible_v<FMissingError> && std::is_nothrow_copy_constructible_v<FFault>);

namespace
{
	void KeptErrorTests()
	{
		// Where a compiler loses how an error is copied, two of them own one text and it is freed twice: clang on Windows did with
		// a precompiled header (828, cmake/StrataApp.cmake).
		Run("errors: one that is kept has its words when the one it was caught as is gone, of every kind", []
		{
			const std::string Words = "words longer than what a text holds in itself, so that they are on the heap";
			for (const uint32_t Kind : {uint32_t{ST_ERROR_REFUSAL}, uint32_t{ST_ERROR_ACCESS}, uint32_t{ST_ERROR_FAULT}, uint32_t{ST_ERROR_INVALID}, uint32_t{ST_ERROR_MISSING}})
			{
				const std::exception_ptr Kept = KeptError(Kind, Words);
				for (int Time = 0; Time < 2; ++Time)
				{
					try
					{
						std::rethrow_exception(Kept);
					}
					catch (const FError& Again)
					{
						CHECK_EQ(std::string(Again.what()), Words);
					}
				}
			}
		});
	}
} // namespace

extern const FArea BasicsExceptionTests;
constinit const FArea BasicsExceptionTests("errors", {}, KeptErrorTests);
