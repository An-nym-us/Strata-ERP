// What went wrong where nothing may be thrown, for the log (WithoutThrowing.h).
#include "basics/WithoutThrowing.h"
#include "basics/OutsideText.h"

#include <atomic>
#include <cstdio>
#include <exception>
#include <iostream>
#include <string>
#include <string_view>
#include <typeinfo>

namespace Strata::Core
{

	namespace
	{
		struct FTrouble
		{
			std::string Kind;
			std::string Words;
		};
		// What the exception being dealt with is, and says.
		FTrouble TroubleMet()
		{
			try
			{
				throw;
			}
			catch (const std::exception& Why)
			{
				return {.Kind = KindOf(Why), .Words = ForLog(Why)};
			}
			catch (...)
			{
				return {.Kind = "an exception of no known kind", .Words = "something that says nothing of itself"};
			}
		}
		std::atomic<FKeepTrouble>& KeepsTroubles() noexcept
		{
			static std::atomic<FKeepTrouble> Keep = nullptr;
			return Keep;
		}
	} // namespace

	const char* KindOf(const std::exception& Why) noexcept
	{
		const std::type_info& Kind = typeid(Why);
		const char* const Name = Kind.name();
		return (Name != nullptr) ? Name : "an exception there was no memory to name";
	}

	void TellInLog(const char* Doing) noexcept
	{
		try
		{
			std::cerr << "strata: " << Doing << ": " << TroubleMet().Words << "\n";
		}
		catch (...)
		{
			constexpr std::string_view Words = "strata: something went wrong, and there was no memory left to say what\n";
			for (const char Letter : Words) // untested: memory running out cannot be brought about in a test
			{
				static_cast<void>(std::fputc(Letter, stderr)); // asks for no memory
			}
		}
	}

	void KeepTroublesWith(FKeepTrouble Keep) noexcept
	{
		KeepsTroubles() = Keep;
	}

	void TellAndKeep(const char* Doing, EAfterTrouble After) noexcept
	{
		TellInLog(Doing);
		WithoutThrowing("keeping a crash report", [Doing, After]
		{
			if (const FKeepTrouble Keep = KeepsTroubles())
			{
				const FTrouble Met = TroubleMet();
				Keep(Met.Kind.c_str(), (std::string(Doing) + ": " + Met.Words).c_str(), After);
			}
		});
	}

} // namespace Strata::Core
