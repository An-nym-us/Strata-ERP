// A library that takes twenty megabytes of memory with `new` when it is asked what it is, and says in its summary whether it was
// given them, or why not. Asked again it gives them back.
#include <Strata/Abi.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <new>
#include <string_view>

extern "C" STRATA_EXPORT const st_app_info* STRATA_CALL strata_app_entry(void);
extern "C" STRATA_EXPORT const st_app_info* STRATA_CALL strata_app_entry(void)
{
	static st_app_info Info{};
	static std::array<char, 200> Said{};
	static std::byte* Kept = nullptr;
	constexpr std::size_t Much = std::size_t{20} << 20U;
	std::allocator<std::byte> Memory; // it asks `new` of this library
	const auto Say = [](std::string_view Words)
	{
		Said.fill('\0');
		std::ranges::copy(Words.substr(0, Said.size() - 1), Said.begin());
	};
	try
	{
		if (Kept == nullptr)
		{
			Kept = Memory.allocate(Much);
			Say("given");
		}
		else
		{
			Memory.deallocate(Kept, Much);
			Kept = nullptr;
			Say("given back");
		}
	}
	catch (const std::bad_alloc& Problem)
	{
		Say(Problem.what());
	}
	Info.name = "takes";
	Info.summary = Said.data();
	return &Info;
}
