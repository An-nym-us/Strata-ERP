// Finding a library's keys in its memory. See LibraryKeys.h.
#include "mounting/LibraryKeys.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iostream>
#include <iterator>
#include <set>
#include <string_view>
#include <vector>
#ifdef _WIN32
#	include "basics/WindowsNames.h"
#else
#	include <algorithm>
#	include <link.h>
#	include <unistd.h>
#endif

// The address sanitizer keeps places between a program's own data that nobody may touch. The two functions that look through all of it
// have to: what they read lies inside the library, by its own headers, and they only compare it.
#if defined(_MSC_VER) && !defined(__clang__)
#	define STRATA_LOOKS_THROUGH __declspec(no_sanitize_address)
#else
#	define STRATA_LOOKS_THROUGH __attribute__((no_sanitize("address")))
#endif

namespace Strata::Core
{

	namespace
	{
		using Detail::FKey;

		constexpr auto Mark = std::bit_cast<std::array<std::byte, 2 * sizeof(uint64_t)>>(std::array<uint64_t, 2>{{FKey::MarkFirst, FKey::MarkSecond}}); // bytes: two whole numbers have none that are unused

		// Whether the mark begins at `At`, with room for a whole key behind it.
		STRATA_LOOKS_THROUGH bool IsKeyAt(TListView<const std::byte> Bytes, size_t At)
		{
			for (const std::byte Wanted : Mark)
			{
				const volatile std::byte& Letter = Bytes.at(At++); // volatile: never read by a function of the library's that is watched
				if (Letter != Wanted)
				{
					return false;
				}
			}
			return true;
		}

		// Whether a text begins in one of the parts and ends, with its zero, before that part does.
		STRATA_LOOKS_THROUGH bool IsTextOf(TListView<const FLibraryPart> Parts, const char* Text) noexcept
		{
			const auto From = std::bit_cast<uintptr_t>(Text); // bytes: an address, looked at as a number here and below
			for (const FLibraryPart& Part : Parts)
			{
				const auto Begin = std::bit_cast<uintptr_t>(Part.Bytes.data());
				if (From < Begin || From - Begin >= Part.Bytes.size())
				{
					continue;
				}
				for (const volatile std::byte& Letter : Part.Bytes.subspan(From - Begin))
				{
					if (Letter == std::byte{0})
					{
						return true;
					}
				}
			}
			return false;
		}
	} // namespace

	// review: that nothing outside the library is read, whatever its data holds. The parts come from the headers the system itself
	// loaded it by; the code of a library that is loaded has run already, so this guards against mistakes and not against that code.
	std::vector<FFoundKey> KeysInParts(TListView<const FLibraryPart> Parts)
	{
		std::vector<FFoundKey> Out;
		for (const FLibraryPart& Part : Parts)
		{
			if (!Part.bWritten)
			{
				continue;
			}
			const auto Begin = std::bit_cast<uintptr_t>(Part.Bytes.data()); // bytes: an address as a number
			const auto Bytes = Detail::ListOf(Part.Bytes.data(), Part.Bytes.size());
			for (size_t At = (alignof(FKey) - (Begin % alignof(FKey))) % alignof(FKey); At + sizeof(FKey) <= Bytes.size(); At += alignof(FKey))
			{
				if (IsKeyAt(Bytes, At))
				{
					const void* const Here = &Bytes.at(At);
					const auto* const Key = static_cast<const FKey*>(Here);
					Out.push_back({.Key = Key, .bOwnName = IsTextOf(Parts, Key->Text)});
				}
			}
		}
		return Out;
	}

#ifdef _WIN32
	std::vector<FLibraryPart> PartsOf(const void* Inside)
	{
		HMODULE Module = nullptr;
		if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(Inside), &Module) == 0)
		{
			return {}; // untested: what is asked of is a function of a library that is loaded
		}
		const void* const Start = Module; // bytes: a program file as Windows has loaded it, looked through for its keys
		const auto* const Begin = static_cast<const std::byte*>(Start);
		const void* const Headers = std::next(Begin, static_cast<const IMAGE_DOS_HEADER*>(Start)->e_lfanew);
		const auto* const Library = static_cast<const IMAGE_NT_HEADERS*>(Headers);
		std::vector<FLibraryPart> Out;
		for (const IMAGE_SECTION_HEADER& Section : Detail::ListOf(IMAGE_FIRST_SECTION(Library), Library->FileHeader.NumberOfSections))
		{
			if (((Section.Characteristics & IMAGE_SCN_MEM_READ) != 0U) && ((Section.Characteristics & IMAGE_SCN_MEM_DISCARDABLE) == 0U)) // one that may be thrown away is not there any more
			{
				Out.push_back({.Bytes = Detail::ListOf(std::next(Begin, static_cast<ptrdiff_t>(Section.VirtualAddress)), std::bit_cast<uint32_t>(Section.Misc)), .bWritten = (Section.Characteristics & IMAGE_SCN_MEM_WRITE) != 0});
			}
		}
		return Out;
	}
#else
	// A loaded piece that may be written to, but for its beginning when that is closed once the library's addresses are in it
	// (PT_GNU_RELRO): constants that hold an address lie there, and among them what a key made inside a function is copied from.
	static void AddWritten(std::vector<FLibraryPart>& Out, std::span<const std::byte> Piece, uintptr_t ClosedUpTo)
	{
		const uintptr_t Begin = std::bit_cast<uintptr_t>(Piece.data()); // bytes: an address as a number
		const size_t Closed = ClosedUpTo > Begin ? std::min<size_t>(ClosedUpTo - Begin, Piece.size()) : 0;
		if (Closed > 0)
		{
			Out.push_back({Piece.first(Closed), false});
		}
		if (Closed < Piece.size())
		{
			Out.push_back({Piece.subspan(Closed), true});
		}
	}

	// Up to where the system closes what a library's own headers tell it to; whole pages alone. 0: nothing.
	static uintptr_t ClosedUpTo(const dl_phdr_info& Library)
	{
		for (const auto& Part : Detail::ListOf(Library.dlpi_phdr, Library.dlpi_phnum))
		{
			if (Part.p_type == PT_GNU_RELRO)
			{
				const uintptr_t End = Library.dlpi_addr + Part.p_vaddr + Part.p_memsz;
				return End - End % NumberAs<uintptr_t>(sysconf(_SC_PAGESIZE));
			}
		}
		return 0;
	}

	std::vector<FLibraryPart> PartsOf(const void* Inside)
	{
		struct FLooking
		{
			uintptr_t Inside;
			std::vector<FLibraryPart> Out;
		} Looking{std::bit_cast<uintptr_t>(Inside), {}}; // bytes: an address as a number
		dl_iterate_phdr([](dl_phdr_info* Library, size_t, void* Into)
		{
			FLooking& For = *static_cast<FLooking*>(Into);
			std::vector<FLibraryPart> Parts;
			bool bIsIt = false;
			for (const auto& Part : Detail::ListOf(Library->dlpi_phdr, Library->dlpi_phnum))
			{
				if (Part.p_type == PT_LOAD && (Part.p_flags & PF_R))
				{
					const uintptr_t Begin = Library->dlpi_addr + Part.p_vaddr;
					const auto Piece = Detail::ListOf(std::bit_cast<const std::byte*>(Begin), Part.p_memsz); // bytes: an address the system gives as a number
					if (Part.p_flags & PF_W)
					{
						AddWritten(Parts, Piece, ClosedUpTo(*Library));
					}
					else
					{
						Parts.push_back({Piece, false});
					}
					bIsIt = bIsIt || (For.Inside >= Begin && For.Inside - Begin < Part.p_memsz);
				}
			}
			if (bIsIt)
			{
				For.Out = std::move(Parts);
			}
			return bIsIt ? 1 : 0; // 1: no further one is wanted
		}, &Looking);
		return std::move(Looking.Out);
	}
#endif

	bool IsOfThisProgram(const void* Inside)
	{
		static constexpr char Here = 0;
		const std::vector<FLibraryPart> Theirs = PartsOf(Inside);
		const std::vector<FLibraryPart> Ours = PartsOf(&Here);
		return !Theirs.empty() && !Ours.empty() && Theirs.front().Bytes.data() == Ours.front().Bytes.data();
	}

	std::set<uint32_t> CallsNobodyDeclared(const FMethodsDeclaredHere& Here)
	{
		std::set<uint32_t> Out;
		for (const uint32_t Method : Here.Asked())
		{
			const EMethodState State = StateOfMethod(Method);
			if (State == EMethodState::DeclaredOtherwise)
			{ // asked for first and declared after, in one app
				throw FError("method '" + NameToText(MethodName(Method)) + "' is already declared with a different signature");
			}
			if (State == EMethodState::Unknown)
			{
				Out.insert(Method);
			}
		}
		return Out;
	}

	void BindKeysOf(const void* Inside, std::string_view App)
	{
		const std::vector<FLibraryPart> Parts = PartsOf(Inside);
		for (const auto& [Key, bOwnName] : KeysInParts(Parts))
		{
			if (bOwnName)
			{
				static_cast<void>(Key->Ask()); // again, when it has its numbers from an earlier try: the method may be declared otherwise since
				continue;
			}
			Key->Kept = 0;                                                                                           // as above
			const auto Place = std::bit_cast<uintptr_t>(Key) - std::bit_cast<uintptr_t>(Parts.front().Bytes.data()); // bytes: two addresses as numbers
			std::cerr << std::format("strata: app '{}': the key {} bytes behind the start of its library has a name that does not lie in the library. Whether it is called as it is declared is checked when it is first used, not now\n", App, Place);
		}
	}

} // namespace Strata::Core
