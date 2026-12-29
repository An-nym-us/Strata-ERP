// Loading a library file through the system, and reading how it was built: the only place that differs between Windows and Linux.
#include "mounting/LibraryFile.h"
#include "Strata/Sdk.h"
#include "basics/AppMemory.h"
#include "basics/HeldMemory.h"
#include "basics/Text.h"

#include <Strata/sdk/SdkMemory.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _WIN32
#	define WIN32_LEAN_AND_MEAN
#	include "basics/WindowsNames.h"
#	include <corecrt_wstring.h>
#else
#	include "basics/SystemCalls.h"

#	include <dlfcn.h>
#	include <elf.h>
#	include <fcntl.h>
#	include <link.h>
#	include <span>
#	include <sys/mman.h>
#	include <sys/stat.h>
#	include <unistd.h>
#endif

namespace Strata::Core
{

	namespace
	{
		// Copies what a file's bytes have at a place into a header of the system's; where the file ends sooner the rest of the header
		// is zeros, which no mark of a library is.
		template <class T>
			requires std::is_trivially_copyable_v<T>
		void CopyFrom(std::string_view Bytes, uint64_t At, T& Into)
		{
			const std::string_view Part = Bytes.substr(static_cast<size_t>(std::min<uint64_t>(At, Bytes.size())), sizeof(T));
			std::array<char, sizeof(T)> Room{};
			std::ranges::copy(Part, Room.begin());
			Into = std::bit_cast<T>(Room); // bytes: made as the file has it, never read as bytes
		}
	} // namespace

	bool FLibraryFile::Refuse(std::string& ErrorText, const std::string& Why)
	{
		ErrorText = "the system could not load it (" + Why + ")";
		LetGoOfFile();
		return false;
	}

#ifdef _WIN32
	// review: the file stays open, shared for reading alone, from before its bytes are read until the system has loaded it by the
	// path the system itself gives for the open file: nobody can write to it, rename it or a folder above it, or put a link in
	// its way meanwhile. Nor is a file held that somebody still has in memory to write to, though they closed it (error 32 too): the
	// disk's own part of Windows sees to that, NTFS for certain ("libraries: one that somebody has in memory" asks it). On another
	// computer's disk only that computer sees to it, so none is loaded from there. Windows has no way to load a library from an open
	// file; is anything left between the two? One thing is known: under the path of a library that is loaded already Windows gives
	// that one again, whatever the file holds by now. It was allowed when it was loaded, and runs anyway.
	bool FLibraryFile::Hold(const std::string& Path, std::string& ErrorText)
	{
		LetGoOfFile();
		std::error_code PathError;
		const std::wstring Wide = std::filesystem::absolute(PathFrom(Path), PathError).wstring(); // untested: a path that is whole already stays as it is
		auto* const Opened = CreateFileW(Wide.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (Opened == INVALID_HANDLE_VALUE)
		{
			return Refuse(ErrorText, "it cannot be opened so that nobody changes it meanwhile: error " + std::to_string(GetLastError()));
		}
		File = Opened;
		std::wstring Whole(32768, L'\0'); // as long as a path of Windows can be
		Whole.resize(GetFinalPathNameByHandleW(Opened, Whole.data(), NumberAs<DWORD>(Whole.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS));
		Name = Utf8Of(Whole);
		if (!IsOnOwnDisk(Whole))
		{
			return Refuse(ErrorText, "it is not on a disk of this computer: another computer could give other bytes when it is loaded");
		}
		if (_wcsicmp(PathFrom(Name).filename().c_str(), PathFrom(Path).filename().c_str()) != 0)
		{
			return Refuse(ErrorText, "it is a link to a file of another name");
		}
		return ReadHeld(ErrorText);
	}

	// review: Windows loads the library from the file itself, not from these bytes, so a file whose bytes cannot be read is
	// refused: with none, nothing says that it was built without the protections.
	bool FLibraryFile::ReadHeld(std::string& ErrorText)
	{
		LARGE_INTEGER Size{};
		if (GetFileSizeEx(File, &Size) == 0) // untested (always so, never so): a file of a disk has a size
		{
			return Refuse(ErrorText, "its size cannot be read: error " + std::to_string(GetLastError()));
		}
		const auto Bytes = std::bit_cast<uint64_t>(Size);
		if (Bytes > MostLibraryBytes)
		{
			return Refuse(ErrorText, "it is larger than any library of an app");
		}
		Content.resize(NumberAs<size_t>(Bytes));
		DWORD Got = 0;
		if ((ReadFile(File, Content.data(), NumberAs<DWORD>(Content.size()), &Got, nullptr) == 0) || Got != Content.size()) // untested (without "Got != Content.size()"): nobody can make the file shorter meanwhile
		{
			return Refuse(ErrorText, "its bytes cannot be read: error " + std::to_string(GetLastError()));
		}
		return true;
	}

	bool FLibraryFile::Load(std::string& ErrorText)
	{
		// For a damaged file Windows would open a window on the server's screen and wait for somebody to
		// close it, with every request behind it.
		DWORD Was = 0;
		SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &Was); // untested: what it prevents is a window on the server's screen
		// What the library needs itself is looked for beside this program and in the system's folders: never beside the library,
		// where a file is not allowed by being there (465), nor in the current folder or PATH.
		Handle = LoadLibraryExW(PathFrom(Name).c_str(), nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
		const DWORD Why = GetLastError();
		if (auto* const Use = (Handle != nullptr) ? GetProcAddress(static_cast<HMODULE>(Handle), Counted::UseHostMemoryName) : nullptr)
		{ // before any code of the app runs but what the system ran while it loaded it
			Detail::FunctionAt<Counted::FUseHostMemory>(Detail::AddressOfFunction(Use))(MemoryForApps());
		}
		SetThreadErrorMode(Was, nullptr); // untested: puts back how this thread shows errors, which nothing here asks for
		LetGoOfFile();
		return (Handle != nullptr) || Refuse(ErrorText, "error " + std::to_string(Why));
	}

	void FLibraryFile::LetGoOfFile() noexcept
	{
		if (auto* const Opened = std::exchange(File, nullptr)) // untested (always so): the system is asked to close nothing then, and does nothing
		{
			CloseHandle(Opened);
		}
		Content = std::string(); // untested: gives memory back, which no test sees
		Name.clear();
	}

	st_entry_fn FLibraryFile::Entry() const noexcept
	{
		return Detail::FunctionAt<st_entry_fn>(Detail::AddressOfFunction(GetProcAddress(static_cast<HMODULE>(Handle), STRATA_ENTRY_SYMBOL)));
	}
	FLibraryFile::~FLibraryFile()
	{
		LetGoOfFile();
		if (Handle != nullptr) // untested (always so): the system is asked to let go of no library then, and does nothing
		{
			FreeLibrary(static_cast<HMODULE>(Handle));
		}
	}

	namespace
	{
		// What a program or library is built with, as its own header says it (strata_target_flags).
		std::vector<const char*> ProtectionsMissing(uint32_t Has)
		{
			std::vector<const char*> Out;
			struct FProtection
			{
				uint32_t Bit;
				const char* Name;
			};
			for (const auto& [Bit, Name] : {FProtection{.Bit = IMAGE_DLLCHARACTERISTICS_GUARD_CF, .Name = "control-flow guard"},
			                                {.Bit = IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE, .Name = "a random address"},
			                                {.Bit = IMAGE_DLLCHARACTERISTICS_HIGH_ENTROPY_VA, .Name = "a random address over the whole range"},
			                                {.Bit = IMAGE_DLLCHARACTERISTICS_NX_COMPAT, .Name = "data that never runs as code"}})
			{
				if ((Has & Bit) == 0U)
				{
					Out.push_back(Name);
				}
			}
			return Out;
		}
	} // namespace

	std::string WeakerThanHost(std::string_view Bytes)
	{
		IMAGE_DOS_HEADER DosHeader{};
		IMAGE_NT_HEADERS64 NtHeaders{};
		CopyFrom(Bytes, 0, DosHeader);
		CopyFrom(Bytes, NumberCutTo<uint32_t>(DosHeader.e_lfanew), NtHeaders);
		if (DosHeader.e_magic != IMAGE_DOS_SIGNATURE || NtHeaders.Signature != IMAGE_NT_SIGNATURE || NtHeaders.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
		{
			return {};
		}
		// This program's own, which Windows has read to load it: they are whole, and start where the handle points.
		const void* const Self = GetModuleHandleW(nullptr);
		const void* const Further = std::next(static_cast<const char*>(Self), static_cast<const IMAGE_DOS_HEADER*>(Self)->e_lfanew);
		const auto* const Mine = static_cast<const IMAGE_NT_HEADERS64*>(Further);
		std::string Out;
		// What this program lacks itself (a build made to measure a protection) is not asked of an app.
		for (const char* Missing : ProtectionsMissing(NtHeaders.OptionalHeader.DllCharacteristics | ~NumberAs<uint32_t>(Mine->OptionalHeader.DllCharacteristics)))
		{
			Out += (Out.empty() ? "" : ", ") + std::string(Missing);
		}
		return Out;
	}
#else
	namespace
	{
		// Whether `Size` bytes from `Offset` are inside a file of `Whole` bytes, without a sum that could wrap round.
		bool IsInside(uint64_t Offset, uint64_t Size, uint64_t Whole)
		{
			return Offset <= Whole && Size <= Whole - Offset;
		}

		// A reader of a file of the apps folder, which only the server's administrator fills; bounded by e_phnum, not fuzzed
		// Whether bytes that say they are a library hold all their header says they do; what does not say so is the system's to
		// refuse. Linux maps a library's parts straight from the file, and a part
		// past the end of a cut-off file (one half copied) ends this whole program with SIGBUS the moment it is read; Windows
		// refuses such a file by itself.
		bool IsWholeLibrary(std::string_view Bytes)
		{
			const uint64_t Whole = Bytes.size();
			Elf64_Ehdr Header{};
			CopyFrom(Bytes, 0, Header);
			if (!Bytes.starts_with(ELFMAG) || Header.e_ident[EI_CLASS] != ELFCLASS64)
			{
				return true; // no library of this system's kind: dlopen says so
			}
			if (Header.e_phentsize != sizeof(Elf64_Phdr))
			{
				return false;
			}
			if (!IsInside(Header.e_phoff, uint64_t{Header.e_phnum} * sizeof(Elf64_Phdr), Whole) || !IsInside(Header.e_shoff, uint64_t{Header.e_shnum} * Header.e_shentsize, Whole))
			{
				return false;
			}
			for (uint16_t Index = 0; Index < Header.e_phnum; ++Index)
			{
				Elf64_Phdr Part{};
				CopyFrom(Bytes, Header.e_phoff + uint64_t{Index} * sizeof(Elf64_Phdr), Part);
				if (!IsInside(Part.p_offset, Part.p_filesz, Whole))
				{
					return false;
				}
			}
			return true;
		}

		// Reads an open file whole, up to the most a library may have; false when it has more, is no file, or cannot be read.
		bool ReadWhole(int Opened, std::string& Into)
		{
			struct stat About{};
			if (fstat(Opened, &About) != 0 || !S_ISREG(About.st_mode) || static_cast<uint64_t>(About.st_size) > MostLibraryBytes)
			{
				return false;
			}
			Into.resize(static_cast<size_t>(About.st_size));
			size_t Had = 0;
			for (ssize_t Got = 1; Had < Into.size() && Got > 0; Had += static_cast<size_t>(std::max<ssize_t>(Got, 0)))
			{
				const std::span<char> Left = std::span(Into).subspan(Had);
				Got = read(Opened, Left.data(), Left.size());
			}
			return Had == Into.size(); // untested: only a disk that fails in the middle of a file gives less
		}

		// A file in this program's own memory with these bytes, which nothing can change any more; -1 when the system gives none.
		int SealedMemoryFile(const std::string& Name, std::string_view Bytes)
		{
			int Memory = memfd_create(Name.c_str(), MFD_CLOEXEC | MFD_ALLOW_SEALING | MFD_EXEC);
			if (Memory < 0) // untested: a Linux before 6.3 does not know the word that says code is loaded from it
			{
				Memory = memfd_create(Name.c_str(), MFD_CLOEXEC | MFD_ALLOW_SEALING);
			}
			size_t Written = 0;
			for (ssize_t Put = 1; Memory >= 0 && Written < Bytes.size() && Put > 0; Written += static_cast<size_t>(std::max<ssize_t>(Put, 0)))
			{
				const std::string_view Left = Bytes.substr(Written);
				Put = write(Memory, Left.data(), Left.size());
			}
			if (Memory >= 0 && (Written != Bytes.size() || !SealForGood(Memory)))
			{ // untested: memory that ran out while it was filled
				close(Memory);
				return -1;
			}
			return Memory;
		}
	} // namespace

	bool FLibraryFile::Hold(const std::string& Path, std::string& ErrorText)
	{
		const int Opened = OpenNumbered(PathFrom(Path).c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK); // a pipe named as a library would be waited for without the last
		const bool bRead = Opened >= 0 && ReadWhole(Opened, Content);
		if (Opened >= 0)
		{
			close(Opened);
		}
		if (!bRead)
		{
			return Refuse(ErrorText, "it cannot be read, or is larger than any library of an app");
		}
		Name = Utf8Of(PathFrom(Path).filename());
		return true;
	}

	// review: the library is loaded from a file in this program's own memory, sealed, that holds the bytes read before: what was
	// allowed is what runs, whatever is done to the file on disk meanwhile or later (on Linux a loaded library otherwise changes
	// with its file). The memory file stays open while the library is loaded: its number is the library's name to the system,
	// which gives back a library it has under a name instead of loading the one asked for.
	bool FLibraryFile::Load(std::string& ErrorText)
	{
		if (!IsWholeLibrary(Content))
		{ // untested (always so) on Windows; on Linux "one whose file was cut short" (AllowedLibraryTests) ends in SIGBUS without it
			return Refuse(ErrorText, "it ends before what its header says it holds");
		}
		const int Memory = SealedMemoryFile(Name.substr(0, 200), Content); // the system takes no name of 250 bytes
		LetGoOfFile();
		if (Memory < 0)
		{ // untested: a system that gives this program no memory file
			return Refuse(ErrorText, "it gives this server no file in memory to load it from: memfd_create");
		}
		Handle = dlopen(("/proc/self/fd/" + std::to_string(Memory)).c_str(), RTLD_NOW | RTLD_LOCAL);
		if (!Handle)
		{
			const std::string Why = dlerror();
			close(Memory);
			return Refuse(ErrorText, Why);
		}
		// bytes: no structure, only the number of the memory file, kept where Windows keeps its handle; read back below the same way
		File = std::bit_cast<void*>(static_cast<intptr_t>(Memory));
		return true;
	}

	void FLibraryFile::LetGoOfFile() noexcept
	{
		Content = std::string();
	}

	st_entry_fn FLibraryFile::Entry() const noexcept
	{
		return Detail::FunctionAt<st_entry_fn>(dlsym(Handle, STRATA_ENTRY_SYMBOL));
	}
	FLibraryFile::~FLibraryFile()
	{
		if (!Handle)
		{
			return;
		}
		dlclose(Handle);
		// review: the system keeps some libraries after that (gcc's unique symbols, a thread's variables that are still to be cleared).
		// Its name must not go to the next one then, which would come out as this one: the memory file stays open.
		const int Memory = static_cast<int>(std::bit_cast<intptr_t>(File)); // bytes: the number put there when it was read
		if (void* const Kept = dlopen(("/proc/self/fd/" + std::to_string(Memory)).c_str(), RTLD_NOW | RTLD_NOLOAD))
		{
			dlclose(Kept);
			return;
		}
		close(Memory);
	}

	namespace
	{
		// What a program or library is built with (strata_target_flags), a bit each.
		enum : uint32_t
		{
			HasBranchTargets = 1,
			HasReturnChecks = 2,
			HasFixedCallTable = 4,
			HasStillData = 8
		};

		// The marks in the note a linker writes of what every object file of a program was compiled with.
		uint32_t MarksOfNote(std::string_view Note)
		{
#	ifdef __aarch64__
			constexpr uint32_t Features = 0xc0000000; // GNU_PROPERTY_AARCH64_FEATURE_1_AND: bit 0 branch targets, bit 1 signed returns
#	else
			constexpr uint32_t Features = 0xc0000002; // GNU_PROPERTY_X86_FEATURE_1_AND: bit 0 branch targets, bit 1 the shadow stack
#	endif
			constexpr size_t NoteHead = sizeof(Elf64_Nhdr) + 4; // its three numbers and "GNU" with a zero
			for (size_t At = NoteHead; At + 12 <= Note.size();)
			{
				std::array<uint32_t, 3> Property{}; // its kind, the size of what it says, and the first four bytes of that
				CopyFrom(Note, At, Property);
				if (Property[0] == Features)
				{
					return Property[2] & (HasBranchTargets | HasReturnChecks);
				}
				At += 8 + (uint64_t{Property[1]} + 7) / 8 * 8; // no wrap: the size has 32 bits
			}
			return 0;
		}

		// Whether every address of others' functions is found at the start, so that the table of them can be closed to writing.
		bool FindsAllAtStart(std::string_view Dynamic)
		{
			for (size_t At = 0; At < Dynamic.size(); At += sizeof(Elf64_Dyn))
			{
				Elf64_Dyn Entry{};
				CopyFrom(Dynamic, At, Entry);
				const uint64_t Said = std::bit_cast<uint64_t>(Entry.d_un);
				if (Entry.d_tag == DT_BIND_NOW || (Entry.d_tag == DT_FLAGS && (Said & DF_BIND_NOW)) || (Entry.d_tag == DT_FLAGS_1 && (Said & DF_1_NOW)))
				{
					return true;
				}
			}
			return false;
		}

		// The protections of a program or library by the list of its parts; `Of` gives the bytes of one.
		template <typename FBytesOf>
		uint32_t ProtectionsOf(const std::vector<Elf64_Phdr>& Parts, const FBytesOf& Of)
		{
			uint32_t Out = 0;
			bool bClosed = false, bAtStart = false;
			for (const Elf64_Phdr& Part : Parts)
			{
				Out |= Part.p_type == PT_GNU_STACK && !(Part.p_flags & PF_X) ? uint32_t{HasStillData} : 0;
				Out |= Part.p_type == PT_GNU_PROPERTY ? MarksOfNote(Of(Part)) : 0;
				bClosed = bClosed || Part.p_type == PT_GNU_RELRO;
				bAtStart = bAtStart || (Part.p_type == PT_DYNAMIC && FindsAllAtStart(Of(Part)));
			}
			return Out | (bClosed && bAtStart ? uint32_t{HasFixedCallTable} : 0);
		}

		// This program's own, from its parts in memory: the first the system names.
		uint32_t OwnProtections()
		{
			uint32_t Out = 0;
			dl_iterate_phdr([](dl_phdr_info* Program, size_t, void* Into)
			{
				const std::vector<Elf64_Phdr> Parts(Program->dlpi_phdr, std::next(Program->dlpi_phdr, Program->dlpi_phnum));
				// bytes: an address the system gives as a number
				*static_cast<uint32_t*>(Into) = ProtectionsOf(Parts, [Program](const Elf64_Phdr& Part)
				                                              // bytes: what the system loaded of this program's own file, whose notes are bytes in the file too; it is only read here
				{ return std::string_view(std::bit_cast<const char*>(Program->dlpi_addr + Part.p_vaddr), Part.p_memsz); });
				return 1; // no more of them
			}, &Out);
			return Out;
		}
	} // namespace

	std::string WeakerThanHost(std::string_view Bytes)
	{
		std::string Out;
		Elf64_Ehdr Header{};
		CopyFrom(Bytes, 0, Header);
		if (!Bytes.starts_with(ELFMAG) || Header.e_ident[EI_CLASS] != ELFCLASS64)
		{
			return Out;
		}
		std::vector<Elf64_Phdr> Parts(Header.e_phnum);
		for (size_t Index = 0; Index < Parts.size(); ++Index)
		{ // past the end of the file a part stays all zeros, which is none that is asked for
			CopyFrom(Bytes, IsInside(Header.e_phoff, 0, Bytes.size()) ? Header.e_phoff + Index * sizeof(Elf64_Phdr) : Bytes.size(), Parts[Index]);
		}
		const uint32_t Has = ProtectionsOf(Parts, [Bytes](const Elf64_Phdr& Part)
		{ return Bytes.substr(static_cast<size_t>(std::min<uint64_t>(Part.p_offset, Bytes.size())), Part.p_filesz); });
		// What this program lacks itself (a build made to measure a protection) is not asked of an app.
		const uint32_t Lacks = OwnProtections() & ~Has;
		for (const auto& [Bit, Missing] : {std::pair<uint32_t, const char*>{HasBranchTargets, "control-flow guard"},
		                                   {HasReturnChecks, "checked returns"},
		                                   {HasFixedCallTable, "a table of calls nothing can write to"},
		                                   {HasStillData, "data that never runs as code"}})
		{
			if (Lacks & Bit)
			{
				Out += (Out.empty() ? "" : ", ") + std::string(Missing);
			}
		}
		return Out;
	}
#endif

	void LoadLibrariesFromOwnFolders() noexcept
	{
#ifdef _WIN32
		SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
#endif
	}

	bool IsGone(const std::string& Path)
	{
		std::error_code FileError;
		return !std::filesystem::exists(PathFrom(Path), FileError);
	}

	std::vector<std::string> LibraryFilesIn(const std::string& FolderPath, std::error_code& FileError)
	{
		std::vector<std::string> Files;
		for (const auto& Entry : std::filesystem::directory_iterator(PathFrom(FolderPath), FileError))
		{
			const std::filesystem::path Extension = Entry.path().extension();
			if (Extension == ".dll" || Extension == ".so") // untested (without "Extension == ".so""): there are no such files on Windows
			{
				Files.push_back(Utf8Of(Entry.path()));
			}
		}
		std::ranges::stable_sort(Files);
		return Files;
	}

} // namespace Strata::Core
