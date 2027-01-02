// Who may change a file or folder of this computer (OwnAccount.h): this program's own account, another ordinary one, or neither.
#include "AccessRights.h"
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/OwnAccount.h"
#include "basics/Text.h"

#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"

#	include <winioctl.h>
#else
#	include <grp.h>
#	include <pwd.h>
#	include <sys/xattr.h>
#	include <unistd.h>
#endif

using namespace Strata;

namespace
{
	namespace FileSystem = std::filesystem;

	// The answer in letters: T this account, O others, U the system does not say.
	std::string Who(const Core::FWhoChanges& Said)
	{
		return std::string(Said.bThis ? "T" : "") + (Said.bOthers ? "O" : "") + (Said.bUnknown ? "U" : "");
	}
	std::string Who(const FileSystem::path& Path)
	{
		return Who(Core::WhoCanChange(Path));
	}
	// A folder of this test's own with a file in it, for nobody but this account.
	struct FOwnFolder
	{
		FileSystem::path Path = OwnTempPath("own account"), File = Path / "sub" / "file";
		FOwnFolder() noexcept(false)
		{
			FileSystem::create_directories(File.parent_path());
			std::ofstream(File) << "x";
		}
		~FOwnFolder()
		{
			DropFolder(Path);
		}
		FOwnFolder(const FOwnFolder&) = delete;
		FOwnFolder& operator=(const FOwnFolder&) = delete;
		FOwnFolder(FOwnFolder&&) = delete;
		FOwnFolder& operator=(FOwnFolder&&) = delete;
	};

#ifdef _WIN32
	// The name the system itself has for the disk a path is on, without the signs before it: "Volume{...}\".
	std::wstring DiskOf(const FileSystem::path& Path)
	{
		std::array<wchar_t, 60> Name{};
		CHECK(GetVolumeNameForVolumeMountPointW(Path.root_path().c_str(), Name.data(), static_cast<DWORD>(Name.size())));
		return std::wstring(Name.data()).substr(4);
	}
	// Makes a link to a folder as Windows keeps a disk mounted in one: it says where it leads in the system's own way, and in none for people.
	void LinkWithoutName(const std::wstring& To, const FileSystem::path& Link)
	{
		constexpr size_t Sign = sizeof(wchar_t);
		const auto Bytes = [](size_t Count) noexcept
		{ return NumberCutTo<wchar_t>(Count); };
		// Numbers of two bytes: the kind of link (in two), how much follows, none, where each of the two names begins and how long it is.
		const std::wstring Held = std::wstring{L'\x0003', L'\xA000', Bytes((To.size() + 6) * Sign), L'\0', L'\0', Bytes(To.size() * Sign), Bytes((To.size() + 1) * Sign), L'\0'} + To + std::wstring(2, L'\0');
		FileSystem::create_directory(Link);
		auto* const Opened = CreateFileW(Link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
		DWORD Given = 0;
		CHECK(Opened != INVALID_HANDLE_VALUE && DeviceIoControl(Opened, FSCTL_SET_REPARSE_POINT, std::wstring(Held).data(), static_cast<DWORD>(Held.size() * Sign), nullptr, 0, &Given, nullptr));
		if (Opened != nullptr)
		{
			CloseHandle(Opened);
		}
	}
#endif

	void BasicsOwnAccountTestsEach()
	{
		Run("own account: what is its own it can change and others cannot, and what is the system's neither, unless it has every right", []
		{
			const FOwnFolder Own;
			CHECK_EQ(Who(Own.Path), "T");
			CHECK_EQ(Who(Own.File), "T");
			CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path)), "T");
#ifdef _WIN32
			const FileSystem::path Systems = Core::PathFrom(Core::EnvironmentValue("SystemRoot")) / "System32" / "kernel32.dll";
#else
			const FileSystem::path Systems = "/usr/bin/env";
#endif
			CHECK(FileSystem::exists(Systems));
			const std::string Rest = Core::HasFullRights() ? "T" : "";
			CHECK_EQ(Who(Systems), Rest);
			CHECK_EQ(Who(Systems.parent_path()), Rest);
			CHECK_EQ(Who(Systems.parent_path() / "strata none" / "none"), Rest); // the nearest folder there is
		});
		Run("own account: another one that may write to a file, to the folder of one, or where one is still missing is seen", []
		{
			const FOwnFolder Own;
			OpenToAll(Own.File);
			CHECK_EQ(Who(Own.File), "TO");
			CHECK_EQ(Who(Own.Path), "T"); // what is in it does not count
			CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path)), "TO");
			std::ofstream(Own.Path / "sub" / "another") << "x";
			CHECK_EQ(Who(Own.Path / "sub" / "another"), "T");
			CHECK_EQ(Who(Own.Path / "sub" / "none"), "T");
			OpenToAll(Own.Path / "sub");
			CHECK_EQ(Who(Own.Path / "sub" / "none" / "none"), "TO");
			CHECK_EQ(Who(Own.Path / "sub" / "another"), "TO"); // another can be put in its place
			CHECK_EQ(Who(Own.Path / "sub" / "." / ".." / "none"), "T");
		});
		Run("own account: a folder that is not there has nothing in it to change, and one that cannot be looked through is not known", []
		{
			const FOwnFolder Own;
			CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path / "none")), "T");
			CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.File)), "T");
#ifdef _WIN32
			SetAccessList(Own.Path / "sub", L"D:P(A;;0x1f01fe;;;OW)"); // all but to see what is in it
			const std::string Said = Who(Core::WhoCanChangeWithin(Own.Path / "sub"));
			SetAccessList(Own.Path / "sub", L"D:P(A;;FA;;;OW)"); // so that it can be removed
			constexpr bool bLooksAnywhere = false;               // an administrator is held to the list as well
#else
			FileSystem::permissions(Own.Path / "sub", FileSystem::perms::owner_write | FileSystem::perms::owner_exec);
			const std::string Said = Who(Core::WhoCanChangeWithin(Own.Path / "sub"));
			FileSystem::permissions(Own.Path / "sub", FileSystem::perms::owner_all);
			const bool bLooksAnywhere = Core::HasFullRights(); // root sees what is in every folder
#endif
			CHECK_EQ(Said, bLooksAnywhere ? "T" : "TU");
		});
		Run("own account: forty links one after another are followed, as Linux does, and no more", []
		{
			const FOwnFolder Own;
			std::vector<std::pair<FileSystem::path, FileSystem::path>> Links{{Own.Path / "sub", Own.Path / "link 1"}};
			while (Links.size() < 41)
			{
				Links.emplace_back(Links.back().second, Own.Path / ("link " + std::to_string(Links.size() + 1)));
			}
			LinkFolders(Links);
			CHECK_EQ(Who(Own.Path / "link 40"), "T");
			CHECK_EQ(Who(Own.Path / "link 41"), "TU");
		});
		Run("own account: a link is asked about where it is as well as where it leads", []
		{
			const FOwnFolder Own;
			FileSystem::create_directories(Own.Path / "open" / "in");
			LinkFolder(Own.Path / "sub", Own.Path / "open" / "link"); // whoever may write to `open` leads it elsewhere
			LinkFolder(Own.Path / "open", Own.Path / "closed");
			CHECK_EQ(Who(Own.Path / "open" / "link" / "file"), "T");
			OpenToAll(Own.Path / "open");
			CHECK_EQ(Who(Own.File), "T");
			CHECK_EQ(Who(Own.Path / "open" / "link" / "file"), "TO");
			CHECK_EQ(Who(Own.Path / "closed"), "TO"); // it is closed itself, and leads to what is open
			FileSystem::create_directories(Own.Path / "client");
			CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path / "client")), "T");
			LinkFolder(Own.Path / "open", Own.Path / "client" / "link");
			CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path / "client")), "TO");
			CloseToOthers(Own.Path / "open");
			CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path / "client")), "T");
			LinkFolder(Own.Path / "client", Own.Path / "open" / "back"); // round and round
			OpenToAll(Own.File);
			CHECK_EQ(Who(Own.Path / "client" / "link"), "T");
			CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path / "client")), "TO"); // two links further
			LinkFolder(Own.Path / "round", Own.Path / "round");
			CHECK_EQ(Who(Own.Path / "round" / "file"), "TU"); // it leads to itself
		});
#ifdef _WIN32
		Run("own account: a disk mounted in a folder is followed by the name the system has for it, and what leads nowhere is not known (892)", []
		{
			const FOwnFolder Own;
			const std::wstring Disk = DiskOf(Own.Path);
			LinkWithoutName(L"\\??\\" + Disk + (Own.Path / "sub").relative_path().wstring(), Own.Path / "disk");
			CHECK_EQ(Who(Own.Path / "disk" / "file"), "T");
			OpenToAll(Own.File);
			CHECK_EQ(Who(Own.Path / "disk"), "T");
			CHECK_EQ(Who(Own.Path / "disk" / "file"), "TO");
			OpenToAll(Own.Path / "sub");
			CHECK_EQ(Who(Own.Path / "disk" / "none"), "TO");
			// The first folder of a disk is asked, however the disk is named, and not the device.
			const std::string First = Who(Own.Path.root_path() / "strata none");
			CHECK_EQ(Who(FileSystem::path(L"\\\\?\\" + Disk) / "strata none"), First);
			CHECK_EQ(Who(FileSystem::path(L"\\\\?\\" + Own.Path.root_path().wstring()) / "strata none"), First);
			// Back to it from a folder in it, too.
			LinkWithoutName(L"\\??\\" + Disk + Own.Path.relative_path().begin()->wstring() + L"\\..\\strata none", Own.Path / "back");
			Core::FWhoChanges Both = Core::WhoCanChange(Own.Path);
			Both.Add(Core::WhoCanChange(Own.Path.root_path() / "strata none"));
			CHECK_EQ(Who(Own.Path / "back"), Who(Both));
			LinkWithoutName(L"\\??\\Volume{00000000-0000-0000-0000-000000000001}\\", Own.Path / "gone");
			LinkWithoutName(L"C:sub", Own.Path / "half");
			for (const char* Link : {"gone", "half"})
			{
				CHECK_EQ(Who(Own.Path / Link), "TU");
				CHECK_EQ(Who(Own.Path / Link / "file"), "TU");
				CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path / Link)), "TU");
			}
		});
		Run("own account: whoever may only write to a link, or to its marks, can make it lead elsewhere (892)", []
		{
			const FOwnFolder Own;
			for (const auto& [Right, Said] : {std::pair{L"0x1200a9", "T"}, std::pair{L"0x2", "TO"}, std::pair{L"0x4", "TO"}, std::pair{L"0x100", "TO"}})
			{
				const FileSystem::path Link = Own.Path / Right;
				FileSystem::create_directory(Link);
				SetAccessList(Link, std::wstring(L"D:P(A;;FA;;;OW)(A;;") + Right + L";;;WD)");
				LinkWithoutName(L"\\??\\" + (Own.Path / "sub").wstring(), Link);
				CHECK_EQ(Who(Link / "file"), std::string(Said));
			}
		});
		Run("own account: each right that lets another account change a file counts, and one that is taken away or only reads does not", []
		{
			const FOwnFolder Own;
			const std::wstring Mine = L"D:P(A;;FA;;;OW)"; // to its owner, and nobody else
			SetAccessList(Own.Path / "sub", Mine);
			// Writing, writing at the end, taking away, giving rights, taking it over; all of them; the same under a condition.
			for (const wchar_t* Entry : {L"(A;;0x2;;;WD)", L"(A;;0x4;;;WD)", L"(A;;0x10000;;;WD)", L"(A;;0x40000;;;WD)", L"(A;;0x80000;;;WD)", L"(A;;GA;;;WD)", L"(XA;;FA;;;WD;(Member_of {SID(BA)}))"})
			{
				SetAccessList(Own.File, Mine + Entry);
				CHECK_EQ(Who(Own.File), "TO");
				CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path)), "TO");
			}
			for (const wchar_t* Entry : {L"", L"(A;;0x1200a9;;;WD)", L"(A;;FA;;;BA)", L"(D;;0x2;;;BG)"})
			{
				SetAccessList(Own.File, Mine + Entry);
				CHECK_EQ(Who(Own.File), "T");
				CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path)), "T");
			}
			SetAccessList(Own.Path / "sub", Mine + L"(A;;0x40;;;WD)"); // to take away what is in the folder
			CHECK_EQ(Who(Own.File), "TO");
		});
		Run("own account: a file it may only read is changed all the same where it can put another in its place", []
		{
			const FOwnFolder Own;
			SetAccessList(Own.File, L"D:P(A;;0x1200a9;;;OW)"); // the whole list: a file an administrator makes can have entries of its own beside what its folder gives it
			CHECK(!std::ofstream(Own.File).is_open());
			CHECK_EQ(Who(Own.File), "T");
			RunIcacls({Core::Utf8Of(Own.Path), "/grant", "*S-1-15-2-1:(M)", "/grant", "*S-1-1-0:(OI)(CI)(IO)(M)"}); // to packaged apps this account runs, and for what will be in it
			CHECK_EQ(Who(Own.Path), "T");
		});
		Run("own account: where the system does not say who may write, that is said and not taken for nobody", []
		{
			const FOwnFolder Own;
			RunIcacls({Core::Utf8Of(Own.File), "/inheritance:r", "/grant:r", "*S-1-3-4:(R,WDAC)", "/deny", "*S-1-3-4:(RC)"});
			CHECK_EQ(Who(Own.File), "TU");
			std::ofstream(Own.Path / "sub" / "last") << "x";
			CHECK_EQ(Who(Core::WhoCanChangeWithin(Own.Path)), "TU"); // whatever is known of those after it
		});
#else
		Run("own account: in a folder everybody writes to, a sticky mark leaves what is there to its owner", []
		{
			const FOwnFolder Own;
			OpenToAll(Own.Path / "sub");
			CHECK_EQ(Who(Own.File), "TO");
			FileSystem::permissions(Own.Path / "sub", FileSystem::perms::sticky_bit, FileSystem::perm_options::add);
			CHECK_EQ(Who(Own.File), "T");
			CHECK_EQ(Who(Own.Path / "sub" / "none"), "TO"); // anybody can make it
			FileSystem::permissions(Own.File, FileSystem::perms::none);
			CHECK_EQ(Who(Own.File), "T"); // its owner gives itself the right
		});
		Run("own account: a group that may write is others, but for the group that is this account alone; one account named in an access list too", []
		{
			const FOwnFolder Own;
			FileSystem::permissions(Own.File, FileSystem::perms::group_write, FileSystem::perm_options::add);
			CHECK_EQ(chown(Own.File.c_str(), static_cast<uid_t>(-1), getegid()), 0);
			const group* const Mine = getgrgid(getegid());
			const passwd* const Account = getpwuid(geteuid());
			const bool bAlone = Mine && Account && std::string(Mine->gr_name) == Account->pw_name && !*Mine->gr_mem;
			CHECK_EQ(Who(Own.File), bAlone || getegid() == 0 ? "T" : "TO"); // "alone" is how Linux sets up a user
			std::vector<gid_t> Groups(static_cast<size_t>(getgroups(0, nullptr)));
			CHECK_EQ(getgroups(static_cast<int>(Groups.size()), Groups.data()), static_cast<int>(Groups.size()));
			for (const gid_t Other : Groups)
			{ // those this account is in besides, which other accounts are in or can be
				if (Other != getegid() && Other != 0 && chown(Own.File.c_str(), static_cast<uid_t>(-1), Other) == 0)
				{
					CHECK_EQ(Who(Own.File), "TO");
				}
			}
			CHECK_EQ(chown(Own.File.c_str(), static_cast<uid_t>(-1), getegid()), 0);
			// An access list as the system keeps it: version 2, then a kind, what it may, and whom for each line. The owner reads and
			// writes, account 65534 too, the group reads, nobody gets more than reading and writing, and the rest nothing.
			struct FLine
			{
				uint16_t Kind, May;
				uint32_t Whom;
			};
			struct
			{
				uint32_t Version = 2;
				FLine Lines[5] = {{1, 6, ~0U}, {2, 6, 65534}, {4, 4, ~0U}, {16, 6, ~0U}, {32, 0, ~0U}};
			} const Named;
			CHECK_EQ(setxattr(Own.File.c_str(), "system.posix_acl_access", &Named, sizeof(Named), 0), 0);
			CHECK_EQ(Who(Own.File), "TO");
		});
#endif
	}
} // namespace

extern const FArea BasicsOwnAccountTests;
constinit const FArea BasicsOwnAccountTests("own account", {}, BasicsOwnAccountTestsEach);
