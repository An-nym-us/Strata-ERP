// Which library files become code of the server (AllowedLibraries.h, LibraryFile.h): those the list names with their bytes, and
// a library stays for as long as anything of it is known.
#include "Harness.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "basics/ChildProcess.h"
#include "basics/Crypto.h"
#include "basics/HeldMemory.h"
#include "basics/Text.h"
#include "crashes/CrashCatcher.h"
#include "mounting/AllowedLibraries.h"
#include "mounting/LibraryFile.h"
#include "mounting/MountedApps.h"
#include "worlds/SmallMemory.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <iterator>
#include <new>
#include <stdexcept>
#include <string>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#else
#	include "basics/SystemCalls.h"

#	include <dlfcn.h>
#	include <elf.h>
#	include <fcntl.h>
#	include <sys/stat.h>
#	include <unistd.h>

#	include <algorithm>
#	include <array>
#	include <bit>
#	include <functional>
#	include <span>
#endif

using namespace Strata;

namespace
{
	// On Linux a library uses the new of the program that loads it.
#ifdef _WIN32
	constexpr bool bOneNewForAll = false;
#else
	constexpr bool bOneNewForAll = true;
#endif

#ifndef _WIN32
	// A structure of the system's as it stands in a file, and one put back.
	template <class PartType>
	PartType PartAt(std::span<const char> Bytes, size_t At)
	{
		std::array<char, sizeof(PartType)> Held{};
		std::ranges::copy(Bytes.subspan(At, sizeof(PartType)), Held.begin());
		return std::bit_cast<PartType>(Held);
	}
	template <class PartType>
	void PutPartAt(std::span<char> Bytes, size_t At, const PartType& Part)
	{
		std::ranges::copy(std::bit_cast<std::array<char, sizeof(PartType)>>(Part), Bytes.subspan(At, sizeof(PartType)).begin());
	}

	// The bytes of a library after `Change` was given each of its parts of one kind: the part's header and what the part holds.
	std::string WithParts(std::string Bytes, uint32_t Kind, const std::function<void(Elf64_Phdr&, std::span<char>)>& Change)
	{
		const auto Header = PartAt<Elf64_Ehdr>(Bytes, 0);
		for (size_t Index = 0; Index < Header.e_phnum; ++Index)
		{
			const size_t At = Header.e_phoff + Index * sizeof(Elf64_Phdr);
			auto Part = PartAt<Elf64_Phdr>(Bytes, At);
			if (Part.p_type == Kind)
			{
				Change(Part, std::span(Bytes).subspan(Part.p_offset, Part.p_filesz));
				PutPartAt(Bytes, At, Part);
			}
		}
		return Bytes;
	}

	// The bytes of a library where of the marks that say "find every function at the start" only the one numbered `Left` stays.
	std::string WithOneStartMark(const std::string& Bytes, int Left, int& Marks)
	{
		Marks = 0;
		return WithParts(Bytes, PT_DYNAMIC, [&](const Elf64_Phdr& Part, std::span<char> Holds)
		{
			for (size_t At = 0; At < Part.p_filesz; At += sizeof(Elf64_Dyn))
			{
				auto Entry = PartAt<Elf64_Dyn>(Holds, At);
				const bool bSays = Entry.d_tag == DT_BIND_NOW || (Entry.d_tag == DT_FLAGS && (Entry.d_un.d_val & DF_BIND_NOW)) || (Entry.d_tag == DT_FLAGS_1 && (Entry.d_un.d_val & DF_1_NOW));
				if (bSays && Marks++ != Left)
				{
					Entry.d_tag = DT_DEBUG; // which says nothing
					PutPartAt(Holds, At, Entry);
				}
			}
		});
	}
#endif

	namespace FileSystem = std::filesystem;

	std::string BytesOf(const FileSystem::path& Path)
	{
		std::ifstream In(Path, std::ios::binary);
		return {std::istreambuf_iterator<char>(In), {}};
	}

	// A folder of apps with a list of the allowed ones beside it, and this program working in it.
	struct FListed
	{
		FileSystem::path Path = OwnTempPath("listed"), Before = FileSystem::current_path();
		FListed() noexcept(false)
		{
			FileSystem::create_directories(Path / "apps");
			FileSystem::current_path(Path);
			Host::LoadOnlyListed(Core::Utf8Of(Path / "allowed"));
		}
		~FListed()
		{ // what is loaded stays on Windows
			TakeDown("loading what is not listed again", [this]
			{
				Host::LoadOnlyListed("");
				FileSystem::current_path(Before);
			});
			DropFolder(Path);
		}
		FListed(const FListed&) = delete;
		FListed& operator=(const FListed&) = delete;
		FListed(FListed&&) = delete;
		FListed& operator=(FListed&&) = delete;
		static std::string File(const std::string& Name)
		{
			return Name + STRATA_LIB_EXT;
		}
		FileSystem::path Put(const std::string& Name) const
		{
			const FileSystem::path Into = Path / "apps" / File(Name);
			FileSystem::copy_file(FileSystem::path(STRATA_FIXTURES_DIR) / File(Name), Into);
			return Into;
		}
		void Write(const std::string& List) const
		{
			std::ofstream(Path / "allowed", std::ios::binary) << List;
		}
		// What is wrong with the libraries in the folder, looked at anew.
		std::string Look() const
		{
			FStrings Errors;
			Host::MountDir(Core::Utf8Of(Path / "apps"), Errors);
			std::string Out;
			for (const std::string& Error : Errors)
			{
				Out += Error + "\n";
			}
			return Out;
		}
	};
	bool IsMounted(const std::string& Name)
	{
		const std::vector<Host::FAppInfo> Apps = Host::Apps();
		return std::ranges::any_of(Apps, [&](const Host::FAppInfo& App) noexcept
		{ return App.Name == Name; });
	}

	void MountingAllowedLibraryTestsEach()
	{
		Run("libraries: a list is read as sha256sum writes one, and any other line refuses all of it", []
		{
			const std::string Hash = Core::Crypto::Sha256Hex("x");
			const std::string Other = Core::Crypto::Sha256Hex("y");
			const std::string Capitals = Ascii::Upper(Hash);
			const Core::FAllowedLibraries List("# for people\n\n" + Capitals + "  apps/sub/sale.dll\r\n" + Other + " *sale.dll\n" + Other + "  c:\\apps\\mail.dll");
			CHECK_EQ(List.WhyRefused("sale.dll", "x"), "");
			CHECK_EQ(List.WhyRefused("sale.dll", "y"), "");
			CHECK_EQ(List.WhyRefused("mail.dll", "y"), "");
			CHECK(Has(List.WhyRefused("mail.dll", "x"), "its bytes are not the ones"));
			CHECK(Has(List.WhyRefused("sale", "x"), "not on the list") && Has(List.WhyRefused("", "x"), "not on the list"));
			CHECK(Has(Core::FAllowedLibraries("").WhyRefused("sale.dll", "x"), "not on the list"));
			CHECK(Core::FAllowedLibraries(List.AsText()).HashesByFile() == List.HashesByFile());
			for (const std::string& Wrong : {Hash, Hash + "  ", Hash + "  apps/", Hash + " sale.dll", Hash.substr(1) + "  sale.dll", Hash + "0  sale.dll", "g" + Hash.substr(1) + "  sale.dll", std::string("sale.dll"), Hash + "\tasale.dll"})
			{
				CHECK_ERROR("line 2 of the list", std::ignore = Core::FAllowedLibraries(std::format("{}  mail.dll\n{}", Other, Wrong)));
			}
			Core::FAllowedLibraries Named;
			for (const char* Name : {"a.so\nb.so", "a\x7f.so", "sub/a.so", "sub\\a.so", " a.so", "a.so ", ""})
			{ // written as a line, it would be read as another
				CHECK_ERROR("has no control characters", Named.Allow(Name, Hash));
			}
			CHECK_ERROR("has no control characters", std::ignore = Core::FAllowedLibraries(Hash + "  a\tb.so"));
			CHECK(Named.HashesByFile().empty());
			const std::string Full(Core::MostAllowedListBytes, '#');
			CHECK(Core::FAllowedLibraries(Full).HashesByFile().empty());
			CHECK_ERROR("longer than a list", std::ignore = Core::FAllowedLibraries(Full + "#"));
		});
		Run("libraries: one the list does not name with its bytes is not loaded, and none of its code runs", []
		{
			const FListed Folder;
			const std::string Name = FListed::File("leaves");
			const std::string Hash = Core::Crypto::Sha256Hex(BytesOf(Folder.Put("leaves")));
			CHECK(Has(Folder.Look(), "there is no list of the libraries"));
			Folder.Write("");
			CHECK(Has(Folder.Look(), "not on the list"));
			Folder.Write(Core::Crypto::Sha256Hex("another") + "  " + Name + "\n");
			CHECK(Has(Folder.Look(), "its bytes are not the ones"));
			Folder.Write(Hash + "  other" + Name + "\n");
			CHECK(Has(Folder.Look(), "not on the list"));
			Folder.Write(Hash + "  " + Name + "\nnot a line of a list\n");
			CHECK(Has(Folder.Look(), "line 2 of the list"));
			std::ofstream(Folder.Path / "allowed", std::ios::binary) << Hash << "  " << Name << "\n"
																	 << std::string(Core::MostAllowedListBytes, '#');
			CHECK(Has(Folder.Look(), "longer than a list"));
			CHECK(!FileSystem::exists("start code ran"));
			Folder.Write(Hash + "  " + Name + "\n");
			CHECK(Has(Folder.Look(), "not a Strata app"));
			CHECK(FileSystem::exists("start code ran"));
		});
		Run("libraries: what an app's model classes make goes with its library, however often it comes and goes", []
		{
			const FileSystem::path Folder(STRATA_FIXTURES_DIR);
#ifdef _WIN32
			const FileSystem::path Program = Folder / "strata_letgo.exe";
#else
			const FileSystem::path Program = Folder / "strata_letgo";
#endif
			const Core::FProgramResult Went = Core::RunToEnd(Program, {Core::Utf8Of(Folder / FListed::File("classes")), Core::Utf8Of(Folder / FListed::File("noclasses"))}, {}, {}, []() noexcept
			{ return true; });
			CHECK(Went.Lines.size() == 2 && Has(Went.Lines.at(1), "bytes lost in ten visits"));
			CHECK_EQ(Went.Code, 0);
		});
		Run("libraries: an app the list allows is mounted, also once it is allowed while the server runs", []
		{
			const FListed Folder;
			const std::string Hash = Core::Crypto::Sha256Hex(BytesOf(Folder.Put("grown-1.0")));
			Folder.Write("");
			CHECK(Has(Folder.Look(), "not on the list") && !IsMounted("grown"));
			const std::vector<Host::FRefused> Refused = Host::Refused();
			CHECK(Refused.size() == 1 && Refused.at(0).bUnlisted);
			Folder.Write(Hash + "  " + FListed::File("grown-1.0") + "\n");
			CHECK_EQ(Folder.Look(), "");
			CHECK(IsMounted("grown") && Host::Refused().empty());
		});
		Run("libraries: one refused for its protections can be chosen until the list does not allow it, whatever becomes of another", []
		{
			const FListed Folder;
			const std::string Weak = Core::Utf8Of(Folder.Put("weak"));
			const std::string Other = Core::Utf8Of(Folder.Put("grown-1.0"));
			const auto CanBeChosen = []
			{
				const std::vector<Host::FRefused> Refused = Host::Refused();
				return std::ranges::any_of(Refused, [](const Host::FRefused& One)
				{ return One.Name == "weak" && One.bWeak; });
			};
			std::string Why;
			Host::LoadOnlyListed("");
			CHECK(!Host::LoadApp(Weak, Why) && CanBeChosen());
			Folder.Write("");
			Host::LoadOnlyListed(Core::Utf8Of(Folder.Path / "allowed"));
			CHECK(!Host::LoadApp(Other, Why) && Has(Why, "not on the list") && CanBeChosen());
			CHECK(!Host::LoadApp(Weak, Why) && Has(Why, "not on the list") && !CanBeChosen());
		});
		Run("libraries: once the list and the folders are read no more, neither what is put on the one nor into the other counts", []
		{
			const FListed Folder;
			const std::string Hash = Core::Crypto::Sha256Hex(BytesOf(Folder.Put("grown-1.0")));
			Folder.Write("");
			CHECK(Has(Folder.Look(), "not on the list") && Host::LooksForNewApps());
			Host::ReadAppsNoMore();
			Folder.Write(Hash + "  " + FListed::File("grown-1.0") + "\n");
			CHECK(!Host::LooksForNewApps());
			FStrings Errors;
			CHECK(Host::LookAgain(Errors).empty() && Errors.empty());
			CHECK(Has(Folder.Look(), "not on the list") && !IsMounted("grown"));
			FileSystem::remove(Folder.Path / "allowed"); // no list at all then
			Host::LoadOnlyListed(Core::Utf8Of(Folder.Path / "allowed"));
			CHECK(Host::LooksForNewApps());
			Host::ReadAppsNoMore();
			Folder.Write(Hash + "  " + FListed::File("grown-1.0") + "\n");
			CHECK(Has(Folder.Look(), "not on the list"));
			Host::LoadOnlyListed("");
			Host::ReadAppsNoMore();
			CHECK_EQ(Folder.Look(), "");
			CHECK(IsMounted("grown"));
		});
		Run("libraries: a crash report names the file of the library it happened in, however that was loaded", []
		{
			const FListed Folder;
			Core::FLibraryFile Library;
			std::string Why;
			CHECK(Library.Hold(Core::Utf8Of(Folder.Put("grown-1.0")), Why) && Library.Load(Why));
			CHECK_EQ(Crashes::ModuleNameAt(Detail::AddressOfFunction(Library.Entry())), FListed::File("grown-1.0"));
			CHECK_EQ(Crashes::ModuleNameAt(nullptr), "");
#ifndef _WIN32
			FileSystem::create_symlink(Folder.Path / "apps" / FListed::File("grown-1.0"), Folder.Path / "linked.so");
			void* const Linked = dlopen((Folder.Path / "linked.so").c_str(), RTLD_NOW | RTLD_LOCAL);
			CHECK_EQ(Crashes::ModuleNameAt(dlsym(Linked, STRATA_ENTRY_SYMBOL)), "linked.so"); // the name it was loaded by
			dlclose(Linked);
#endif
		});
		Run("libraries: what one takes with a new of its own is on the account of the work it does", []
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FListed Folder;
			Core::FLibraryFile Counts;
			Core::FLibraryFile Uncounted;
			std::string Why;
			CHECK(Counts.Hold(Core::Utf8Of(Folder.Put("takes")), Why) && Counts.Load(Why));
			CHECK(Uncounted.Hold(Core::Utf8Of(Folder.Put("takes-uncounted")), Why) && Uncounted.Load(Why)); // loads and works as it did
			const auto Said = [](const Core::FLibraryFile& Library)
			{ return std::string(Library.Entry()()->summary); };
			constexpr int64_t Taken = 20 * NumberAs<int64_t>(Megabyte);
			{
				const Core::FHeldMemory Work;
				CHECK_EQ(Said(Counts), "given");
				CHECK(Core::FHeldMemory::OfWork() >= Taken);
				CHECK_EQ(Said(Counts), "given back");
				CHECK(Core::FHeldMemory::OfWork() < Taken / 2);
			}
			const FSmallMemory Small(Megabyte);
			const Core::FHeldMemory Work;
			CHECK_EQ(Said(Counts), Core::TooMuchHeld);
			CHECK_EQ(Said(Uncounted), bOneNewForAll ? Core::TooMuchHeld : "given");
		});
#ifdef _WIN32
		Run("libraries: one on another computer's disk is not loaded, nor one a link of another name leads to", []
		{
			CHECK(Core::IsOnOwnDisk(L"\\\\?\\C:\\apps\\sale.dll") && Core::IsOnOwnDisk(L"\\\\?\\C:\\"));
			for (const wchar_t* Whole : {L"\\\\?\\UNC\\server\\share\\sale.dll", L"\\\\?\\C:", L"\\\\server\\share\\sale.dll", L"C:\\apps\\sale.dll", L"\\\\.\\C:\\apps\\sale.dll", L""})
			{
				CHECK(!Core::IsOnOwnDisk(Whole));
			}
			const FListed Folder;
			const std::string File = Core::Utf8Of(Folder.Put("notanapp"));
			Core::FLibraryFile Library;
			std::string Why;
			CHECK(!Library.Hold("NUL", Why) && Has(Why, "it is not on a disk of this computer"));
			CHECK(!Library.Hold(File + ".", Why) && Has(Why, "it is a link to a file of another name")); // Windows opens it without the dot
			CHECK(!Library.Hold(File + "x", Why) && Has(Why, "it cannot be opened so that nobody changes it meanwhile: error 2"));
			const std::ofstream Writing(File, std::ios::app);
			CHECK(!Library.Hold(File, Why) && Has(Why, "it cannot be opened so that nobody changes it meanwhile: error 32"));
		});
		Run("libraries: one that somebody has in memory to write to is not loaded, though they closed the file", []
		{
			const FListed Folder;
			const FileSystem::path File = Folder.Put("notanapp");
			Core::FLibraryFile Library;
			std::string Why;
			const auto IsHeld = [&]
			{
				const bool bHeld = Library.Hold(Core::Utf8Of(File), Why);
				Library.LetGoOfFile();
				return bHeld;
			};
			auto* const Opened = CreateFileW(File.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			auto* const Memory = CreateFileMappingW(Opened, nullptr, PAGE_READWRITE, 0, 0, nullptr);
			CloseHandle(Opened);
			CHECK(!IsHeld() && Has(Why, "error 32")); // they could still look at it, and write
			if (!Memory)
			{
				throw std::runtime_error("Windows did not take the file into memory");
			}
			void const* const Seen = MapViewOfFile(Memory, FILE_MAP_WRITE, 0, 0, 0);
			CloseHandle(Memory);
			if (!Seen)
			{
				throw std::runtime_error("Windows did not show the file in memory");
			}
			CHECK(!IsHeld() && Has(Why, "error 32"));
			UnmapViewOfFile(Seen);
			CHECK(IsHeld());
		});
		Run("libraries: one whose bytes cannot be read is refused, as nothing says then how it was built", []
		{
			const FListed Folder;
			const FileSystem::path File = Folder.Put("notanapp");
			Core::FLibraryFile Library;
			std::string Why;
			auto* const Reading = CreateFileW(File.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			CHECK(LockFile(Reading, 0, 0, 1, 0)); // others may open the file, and not read its first byte
			CHECK(!Library.Hold(Core::Utf8Of(File), Why) && Has(Why, "its bytes cannot be read: error 33") && Library.Bytes().empty());
			CHECK(UnlockFile(Reading, 0, 0, 1, 0) && Library.Hold(Core::Utf8Of(File), Why) && !Library.Bytes().empty());
			CloseHandle(Reading);
		});
		Run("libraries: nobody holds a file any more once it is loaded, refused or given up", []
		{
			const FListed Folder;
			const FileSystem::path Real = Folder.Put("notanapp");
			const FileSystem::path Aside = Folder.Path / "aside.dll";
			const FileSystem::path Text = Folder.Path / "text.dll";
			const FileSystem::path Moved = Folder.Path / "moved.dll";
			std::ofstream(Text) << "no library";
			// There and back.
			const auto Moves = [](const FileSystem::path& From, const FileSystem::path& To) noexcept
			{ return MoveFileW(From.c_str(), To.c_str()) && MoveFileW(To.c_str(), From.c_str()); };
			std::string Why;
			{
				Core::FLibraryFile Library;
				CHECK(Library.Hold(Core::Utf8Of(Text), Why) && !Moves(Text, Moved));
				CHECK(!Library.Load(Why) && Moves(Text, Moved));
				CHECK(Library.Hold(Core::Utf8Of(Text), Why) && Library.Hold(Core::Utf8Of(Real), Why) && Moves(Text, Moved)); // the one held before
				CHECK(!Moves(Real, Aside) && Library.Load(Why) && Moves(Real, Aside));                                       // so a newer one can be put in its place
				CHECK(!Library.Hold(Core::Utf8Of(Text) + ".", Why) && Moves(Text, Moved));
				CHECK(Library.Hold(Core::Utf8Of(Text), Why));
			}
			CHECK(Moves(Text, Moved));
		});
#else
		Run("libraries: a pipe named as a library is refused, and nobody waits for what never comes out of it", []
		{
			const FListed Folder;
			CHECK_EQ(mkfifo((Folder.Path / "apps" / "pipe.so").c_str(), 0600), 0);
			CHECK(Has(Folder.Look(), "it cannot be read"));
		});
		Run("libraries: one the system keeps when it is let go of is not taken for the next one", []
		{
			const FListed Folder;
			std::string Why;
			{
				Core::FLibraryFile Stays;
				CHECK(Stays.Hold(Core::Utf8Of(Folder.Put("stays")), Why) && Stays.Load(Why) && !Stays.Entry());
			}
			Core::FLibraryFile Next;
			CHECK(Next.Hold(Core::Utf8Of(Folder.Put("grown-1.0")), Why) && Next.Load(Why) && Next.Entry());
		});
		Run("libraries: one is loaded from a file in memory that nobody can change, however long its own name is", []
		{
			const FListed Folder;
			const FileSystem::path Long = Folder.Path / (std::string(250, 'n') + ".so"); // the system takes 249 bytes for a file in memory
			FileSystem::copy_file(Folder.Put("notanapp"), Long);
			Core::FLibraryFile Library;
			std::string Why;
			CHECK(Library.Hold(Core::Utf8Of(Long), Why) && Library.Load(Why));
			CHECK_EQ(Why, "");
			int Found = 0;
			for (int File = 3; File < 256; ++File)
			{
				std::error_code None;
				if (Has(FileSystem::read_symlink("/proc/self/fd/" + std::to_string(File), None).string(), "memfd:nnn"))
				{
					++Found;
					CHECK(Core::IsSealedForGood(File));
					CHECK_EQ(write(File, "x", 1), -1);
				}
			}
			CHECK_EQ(Found, 1);
		});
		Run("libraries: one whose file was cut short is refused, and the system is not asked to load it", []
		{
			const FListed Folder;
			const FileSystem::path File = Folder.Put("notanapp");
			FileSystem::resize_file(File, 4096); // its parts are named, and lie past the end: whoever touches them is stopped
			Core::FLibraryFile Library;
			std::string Why;
			CHECK(Library.Hold(Core::Utf8Of(File), Why) && !Library.Load(Why) && !Library.Entry() && Library.Bytes().empty());
			CHECK(Has(Why, "it ends before what its header says it holds"));
		});
		Run("libraries: each protection a library was built without is named, and one that has them all lacks nothing (474)", []
		{
			const std::string Whole = BytesOf(FileSystem::path(STRATA_FIXTURES_DIR) / FListed::File("notanapp"));
			CHECK_EQ(Core::WeakerThanHost(Whole), "");
			CHECK_EQ(Core::WeakerThanHost(BytesOf(FileSystem::path(STRATA_FIXTURES_DIR) / FListed::File("weak"))), bGuardsCalls ? "control-flow guard, checked returns, a table of calls nothing can write to" : FirstLackedByWeak);
			const auto Gone = [](Elf64_Phdr& Part, std::span<char> /*Holds*/) noexcept
			{ Part.p_type = PT_NULL; };
			CHECK_EQ(Core::WeakerThanHost(WithParts(Whole, PT_GNU_STACK, [](Elf64_Phdr& Part, std::span<char> /*Holds*/) noexcept
			{ Part.p_flags |= PF_X; })),
			         "data that never runs as code");
			CHECK_EQ(Core::WeakerThanHost(WithParts(Whole, PT_GNU_STACK, Gone)), "data that never runs as code"); // the system then lets it
			CHECK_EQ(Core::WeakerThanHost(WithParts(Whole, PT_GNU_RELRO, Gone)), "a table of calls nothing can write to");
			CHECK_EQ(Core::WeakerThanHost(WithParts(Whole, PT_GNU_PROPERTY, Gone)), bGuardsCalls ? "control-flow guard, checked returns" : "");
			// The note: 16 bytes of its own, the property's kind and size, and then its marks.
			for (const auto& [Mark, Missing] : {std::pair<char, const char*>{1, "control-flow guard"}, {2, "checked returns"}})
			{
				CHECK_EQ(Core::WeakerThanHost(WithParts(Whole, PT_GNU_PROPERTY, [Mark](const Elf64_Phdr&, std::span<char> Holds) noexcept
				{ Holds[24] = NumberCutTo<char>(Holds[24] & ~Mark); })),
				         bGuardsCalls ? Missing : "");
			}
			int Marks = 0;
			CHECK_EQ(Core::WeakerThanHost(WithOneStartMark(Whole, -1, Marks)), "a table of calls nothing can write to");
			CHECK(Marks > 0);
			for (int Left = Marks; Left > 0; --Left)
			{ // any one of them is enough
				CHECK_EQ(Core::WeakerThanHost(WithOneStartMark(Whole, Left - 1, Marks)), "");
			}
		});
#endif
		Run("libraries: what is loaded is the bytes that were asked about, whatever happens to the file meanwhile", []
		{
			const FListed Folder;
			const FileSystem::path File = Folder.Put("grown-1.0");
			const std::string Bytes = BytesOf(File);
			Core::FLibraryFile Library;
			std::string Why;
			CHECK(!Library.Hold(Core::Utf8Of(Folder.Path / "none"), Why) && Has(Why, "could not load it") && Library.Bytes().empty());
			CHECK(Library.Hold(Core::Utf8Of(File), Why) && Library.Bytes() == Bytes);
			std::error_code Ignored;
			std::ofstream(File, std::ios::binary) << "something else";
			FileSystem::rename(Folder.Path / "apps", Folder.Path / "aside", Ignored);
			FileSystem::create_directories(Folder.Path / "apps", Ignored);
			FileSystem::copy_file(FileSystem::path(STRATA_FIXTURES_DIR) / FListed::File("notanapp"), File, Ignored);
			CHECK(Library.Load(Why) && Library.Entry());
			CHECK(Library.Bytes().empty());
		});
		Run("libraries: one that is held goes along when its object is moved, and one let go of is not loaded", []
		{
			const FListed Folder;
			const std::string File = Core::Utf8Of(Folder.Put("grown-1.0"));
			Core::FLibraryFile To;
			std::string Why;
			{
				Core::FLibraryFile From;
				CHECK(From.Hold(File, Why));
				const std::string Bytes(From.Bytes());
				To = std::move(From);
				CHECK(To.Bytes() == Bytes && !Bytes.empty());
			}
			std::error_code Kept;
			FileSystem::rename(File, File + ".aside", Kept);
#ifdef _WIN32
			CHECK(Kept); // the file itself is held; on Linux its bytes are
#endif
			CHECK(To.Load(Why) && To.Entry());
			CHECK(To.Hold(File + (Kept ? "" : ".aside"), Why));
			To.LetGoOfFile();
			CHECK(!To.Load(Why));
		});
		Run("libraries: a file larger than any library of an app is refused unread, and one just as large is not", []
		{
			const FListed Folder;
			const std::string File = Core::Utf8Of(Folder.Path / "large");
			std::ofstream(File, std::ios::binary) << "x";
			FileSystem::resize_file(File, Core::MostLibraryBytes);
			Core::FLibraryFile Library;
			std::string Why;
			CHECK(Library.Hold(File, Why) && Library.Bytes().size() == Core::MostLibraryBytes);
			Library.LetGoOfFile();
			FileSystem::resize_file(File, Core::MostLibraryBytes + 1);
			CHECK(!Library.Hold(File, Why) && Has(Why, "larger than any library") && Library.Bytes().empty());
			FileSystem::remove(File); // nobody holds it any more
			CHECK(!FileSystem::exists(File));
		});
#ifdef _WIN32
		Run("libraries: one asked for by its bare name is not taken from the folder worked in, nor from PATH (466)", []
		{
			const FListed Folder;
			std::filesystem::copy_file(Folder.Put("notanapp"), Folder.Path / "strata_planted.dll");
			std::filesystem::create_directories(Folder.Path / "in path");
			std::filesystem::copy_file(Folder.Path / "strata_planted.dll", Folder.Path / "in path" / "strata_planted_too.dll");
			SetEnvironmentVariableW(L"PATH", (Folder.Path / "in path").c_str());
			const auto Loads = [](const wchar_t* Name) noexcept
			{
				auto* const Found = LoadLibraryW(Name);
				return Found && FreeLibrary(Found);
			};
			CHECK(Loads(L"strata_planted.dll") && Loads(L"strata_planted_too.dll")); // as Windows has it by itself
			Core::LoadLibrariesFromOwnFolders();
			CHECK(!Loads(L"strata_planted.dll") && !Loads(L"strata_planted_too.dll"));
			CHECK(Loads(L"version.dll")); // the system's
		});
#endif
		Run("libraries: one whose mounting is cut short when memory runs out stays loaded, as its app is known (515)", []
		{
			const FListed Folder;
			Host::LoadOnlyListed("");
			Folder.Put("grown-1.0");
			Core::FMountedApps::RunOutOfMemoryOnceForTests();
			bool bRanOut = false;
			try
			{
				Folder.Look();
			}
			catch (const std::bad_alloc&)
			{
				bRanOut = true;
			}
			CHECK(bRanOut && IsMounted("grown"));
			CHECK_EQ(Folder.Look(), ""); // it is there: its file is not read a second time, nor refused beside the app that runs
			// Its texts, its steps and its methods are in the library: without it, this reads and calls memory that is gone.
			std::string ErrorText;
			CHECK(Host::Open(Storage("cut_short"), ErrorText) && Host::Install({"grown"}, ErrorText));
			CHECK_EQ(ErrorText, "");
			CHECK(Host::Close(ErrorText));
		});
	}
} // namespace

extern const FArea MountingAllowedLibraryTests;
constinit const FArea MountingAllowedLibraryTests("libraries", {}, MountingAllowedLibraryTestsEach);
