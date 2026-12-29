// Who may change a file or folder (OwnAccount.h), as Windows says it and as Linux does.
#include "basics/OwnAccount.h"

#include <deque>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>

#ifdef _WIN32
#	include "basics/WindowsNames.h"
#	include <AccCtrl.h>
#	include <AclAPI.h>
#	include <memory>
#	include <sddl.h>
#	include <vector>
#else
#	include <fcntl.h>
#	include <grp.h>
#	include <pwd.h>
#	include <sys/stat.h>
#	include <sys/xattr.h>
#	include <unistd.h>
#endif

namespace Strata::Core
{

	// How a path of Windows begins that says the disk behind it, by its letter or by a name of its own ("\\?\Volume{...}\").
	static constexpr const char* LongNames = "\\\\?";

#ifdef _WIN32
	namespace
	{
		struct FHandleCloser
		{
			void operator()(HANDLE Open) const noexcept
			{
				CloseHandle(Open);
			}
		};
		using FOpenHandle = std::unique_ptr<void, FHandleCloser>;
		struct FLocalFree
		{
			void operator()(void* Kept) const noexcept
			{
				LocalFree(Kept); // untested: gives memory back, which no test sees
			}
		};
		using FKeptLocal = std::unique_ptr<void, FLocalFree>;

		// This program's own rights, as the system keeps them for it; none when it does not say.
		FOpenHandle OwnToken(DWORD Wanted) noexcept
		{
			HANDLE Token = nullptr;
			OpenProcessToken(GetCurrentProcess(), Wanted, &Token);
			return FOpenHandle(Token);
		}

		// Who may do what with one file, folder or link: the rights of this account, and those of all others together.
		struct FRights
		{
			DWORD This = 0, Others = 0;
			bool bKnown = false;
		};

		// The account this program runs as.
		bool IsOwnAccount(PSID Account)
		{
			DWORD Size = 0;
			const FOpenHandle Token = OwnToken(TOKEN_QUERY);
			GetTokenInformation(Token.get(), TokenUser, nullptr, 0, &Size);
			std::vector<TOKEN_USER> Own((Size / sizeof(TOKEN_USER)) + 1); // the account, and after it what it points to
			GetTokenInformation(Token.get(), TokenUser, Own.data(), Size, &Size);
			BOOL bMember = FALSE;
			// A service that shares its account with others has a name of its own, which is no group others are in.
			// untested (never so; without): the tests run as no service
			const bool bService = *GetSidSubAuthority(Account, 0) == SECURITY_SERVICE_ID_BASE_RID && (CheckTokenMembership(nullptr, Account, &bMember) != 0) && (bMember != 0);
			const PSID Mine = Own.front().User.Sid;
			// none when Windows does not say who this is: it then counts as another's, so more is said than is so, never less
			return bService || ((Mine != nullptr) && (EqualSid(Account, Mine) != 0)); // untested (without "bService"; without "Mine"): as above, and Windows always says it
		}

		// review: whoever is named here may change everything on the computer anyway. Is one of them an account that may not?
		bool IsAdministrators(PSID Account) noexcept
		{
			for (const WELL_KNOWN_SID_TYPE Kind : {WinLocalSystemSid, WinBuiltinAdministratorsSid, WinAccountAdministratorSid, WinAccountDomainAdminsSid, WinAccountEnterpriseAdminsSid, WinCreatorOwnerRightsSid})
			{ // the last: whoever the owner is, which is asked by itself
				if (IsWellKnownSid(Account, Kind) != 0)
				{
					return true;
				}
			}
			PSID Installer = nullptr; // the account that owns Windows' own files
			ConvertStringSidToSidW(L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464", &Installer);
			const FKeptLocal Kept(Installer);
			return Kept && (EqualSid(Account, Kept.get()) != 0); // untested (without "Kept"): there is none only when memory has run out
		}

		constexpr BYTE PackagedApps = 15;
		constexpr GENERIC_MAPPING Meanings{.GenericRead = FILE_GENERIC_READ, .GenericWrite = FILE_GENERIC_WRITE, .GenericExecute = FILE_GENERIC_EXECUTE, .GenericAll = FILE_ALL_ACCESS};

		// What the access list gives accounts other than this one and the administrators. What it takes away again from some of them
		// (a refusal in the list) is not counted: more is said then than is so, never less.
		DWORD RightsOfOthers(PACL List, PSID Owner)
		{
			if (List == nullptr) // untested (never so): a disk without access rights (a USB stick), where everybody may do everything
			{
				return FILE_ALL_ACCESS;
			}
			const auto IsOther = [](PSID Account) { // a right of a packaged app (S-1-15-...) counts only beside the one of the account that runs it, which is asked by itself
				return GetSidIdentifierAuthority(Account)->Value[5] != PackagedApps && !IsAdministrators(Account) && !IsOwnAccount(Account);
			};
			DWORD Out = IsOther(Owner) ? WRITE_DAC : 0; // the owner can always give itself the rest
			for (DWORD Index = 0; Index < List->AceCount; ++Index)
			{
				void* Entry = nullptr;
				if ((GetAce(List, Index, &Entry) == 0) || (Entry == nullptr)) // untested: a list that is broken, which Windows does not give out
				{
					return FILE_ALL_ACCESS; // untested: as above
				}
				auto* const Allows = static_cast<ACCESS_ALLOWED_ACE*>(Entry);
				const bool bAllows = Allows->Header.AceType == ACCESS_ALLOWED_ACE_TYPE || Allows->Header.AceType == ACCESS_ALLOWED_CALLBACK_ACE_TYPE;
				const bool bHere = (Allows->Header.AceFlags & INHERIT_ONLY_ACE) == 0; // otherwise it is for what will be made in the folder
				if (bAllows && bHere && IsOther(&Allows->SidStart))
				{
					DWORD Rights = Allows->Mask;
					GENERIC_MAPPING Mapping = Meanings;
					MapGenericMask(&Rights, &Mapping); // untested: Windows does so itself as it writes a list; one that another system wrote on the disk may hold them
					Out |= Rights;
				}
			}
			return Out;
		}

		// Whether a path names a disk alone ("\\?\Volume{...}", "\\?\C:"): the system takes that for the device, whose rights are others than
		// those of the folder all of the disk is in.
		bool IsBareDisk(const std::filesystem::path& Path)
		{
			return Path.root_name() == LongNames && Path.has_filename() && Path.parent_path() == Path.root_path();
		}

		// review: the access list is read from the file, folder or link itself (not from where a link leads), and what this account
		// may do is asked of the system (AccessCheck), so a file that is in use, or marked read-only, is judged as what it is.
		FRights RightsTo(const std::filesystem::path& Path)
		{
			const std::filesystem::path Asked = IsBareDisk(Path) ? Path / "" : Path; // the stroke at its end makes it the folder
			auto* const Opened = CreateFileW(Asked.c_str(), READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
			if (Opened == INVALID_HANDLE_VALUE)
			{
				return {};
			}
			const FOpenHandle File(Opened);
			PSECURITY_DESCRIPTOR Read = nullptr;
			PSID Owner = nullptr;
			PACL List = nullptr;
			if (GetSecurityInfo(Opened, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &Owner, nullptr, &List, nullptr, &Read) != ERROR_SUCCESS)
			{ // untested: what may be opened for it says it
				return {};
			}
			const FKeptLocal Descriptor(Read);
			HANDLE Copy = nullptr;
			DuplicateToken(OwnToken(TOKEN_QUERY | TOKEN_DUPLICATE).get(), SecurityIdentification, &Copy);
			const FOpenHandle Token(Copy);
			GENERIC_MAPPING Mapping = Meanings;
			PRIVILEGE_SET Privileges{};
			DWORD Size = sizeof(Privileges);
			DWORD Granted = 0;
			BOOL bAllowed = FALSE;
			FRights Out;
			Out.bKnown = AccessCheck(Descriptor.get(), Token.get(), MAXIMUM_ALLOWED, &Mapping, &Privileges, &Size, &Granted, &bAllowed) != FALSE;
			Out.This = Granted;
			Out.Others = RightsOfOthers(List, Owner);
			return Out;
		}

		FWhoChanges Holding(const FRights& Rights, DWORD Any) noexcept
		{
			return {.bThis = (Rights.This & Any) != 0, .bOthers = (Rights.Others & Any) != 0, .bUnknown = !Rights.bKnown};
		}

		FWhoChanges WhoWrites(const std::filesystem::path& Path)
		{
			return Holding(RightsTo(Path), FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_DELETE_CHILD | WRITE_DAC | WRITE_OWNER);
		}

		FWhoChanges WhoTakesAway(const std::filesystem::path& Path)
		{
			FWhoChanges Out = Holding(RightsTo(Path), DELETE | WRITE_DAC | WRITE_OWNER);
			Out.Add(Holding(RightsTo(Path.parent_path()), FILE_DELETE_CHILD | WRITE_DAC | WRITE_OWNER));
			return Out;
		}

		// Who may make a link lead elsewhere where it stands, without taking it away: to write to it, or to its marks, is enough.
		FWhoChanges WhoPointsElsewhere(const std::filesystem::path& Link)
		{
			return Holding(RightsTo(Link), FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES);
		}

		// Where a link leads, from the folder it is in; nothing when it cannot be read. One without a name for people, as a disk
		// mounted in a folder is, says the system's own ("\??\Volume{...}\"), which programs write with another second sign.
		std::filesystem::path LeadsTo(const std::filesystem::path& Link)
		{
			std::error_code Problem;
			std::wstring Where = std::filesystem::read_symlink(Link, Problem).wstring();
			if (Where.starts_with(L"\\??\\"))
			{
				Where.at(1) = L'\\';
			}
			return Where;
		}

		bool IsLink(const std::filesystem::file_status& Status) noexcept
		{
			// untested (without "Status.type() == std::filesystem::file_type::symlink"): only an administrator may make one on Windows
			return Status.type() == std::filesystem::file_type::symlink || Status.type() == std::filesystem::file_type::junction;
		}
	} // namespace

	bool HasFullRights() noexcept
	{
		TOKEN_ELEVATION Elevation{};
		DWORD Size = 0;
		// bytes: Windows fills its own structure
		GetTokenInformation(OwnToken(TOKEN_QUERY).get(), TokenElevation, &Elevation, sizeof(Elevation), &Size); // untested: the tests run without an administrator's rights
		return Elevation.TokenIsElevated != 0;                                                                  // untested (never so): as above
	}
#else
	namespace
	{
		// Whether an account is another than root and this program's own.
		bool IsOther(uid_t Account)
		{
			return Account != 0 && Account != geteuid();
		}

		// Whether a group is this program's own account under another name, as Linux makes one for each user: nobody else is in it.
		bool IsOwnGroup(gid_t Group)
		{
			const passwd* const Account = getpwuid(geteuid());
			const std::string Own = Account ? Account->pw_name : "";
			const group* const Found = getgrgid(Group);
			return Found && Own == Found->gr_name && !*Found->gr_mem;
		}

		// Whether a file's own marks let another account write: its owner (who can always give itself the right), everybody, or a
		// group. The group's mark also stands for accounts named one by one (an access list), whatever the group is.
		bool OthersWrite(const std::filesystem::path& Path, const struct stat& About)
		{
			const bool bNamed = getxattr(Path.c_str(), "system.posix_acl_access", nullptr, 0) > 0;
			const bool bGroup = (About.st_mode & S_IWGRP) != 0 && (bNamed || (About.st_gid != 0 && !IsOwnGroup(About.st_gid)));
			// untested (without the owner): only root can make a file of another account, and no test runs as root
			return IsOther(About.st_uid) || (About.st_mode & S_IWOTH) != 0 || bGroup;
		}

		FWhoChanges WhoWrites(const std::filesystem::path& Path)
		{
			struct stat About{};
			if (lstat(Path.c_str(), &About) != 0)
			{
				return {false, false, true};
			}
			return {About.st_uid == geteuid() || faccessat(AT_FDCWD, Path.c_str(), W_OK, AT_EACCESS) == 0, OthersWrite(Path, About), false};
		}

		// review: in a folder everybody writes to (/tmp) the sticky mark leaves a file or link to its owner, and the folder's.
		FWhoChanges WhoTakesAway(const std::filesystem::path& Path)
		{
			struct stat About{}, Above{};
			const std::filesystem::path Folder = Path.parent_path();
			if (lstat(Path.c_str(), &About) != 0 || lstat(Folder.c_str(), &Above) != 0)
			{ // untested: it was there a moment ago
				return {false, false, true};
			}
			FWhoChanges Out = WhoWrites(Folder);
			if ((Above.st_mode & S_ISVTX) != 0)
			{
				Out.bThis = Above.st_uid == geteuid() || (Out.bThis && About.st_uid == geteuid());
				// untested (always no): as above, neither the folder nor what is in it can be another account's in a test
				Out.bOthers = IsOther(Above.st_uid) || (Out.bOthers && IsOther(About.st_uid));
			}
			return Out;
		}

		// Nobody: a link is never written to here, only taken away, and its own marks say nothing.
		FWhoChanges WhoPointsElsewhere(const std::filesystem::path& /*Link*/) noexcept
		{
			return {};
		}

		std::filesystem::path LeadsTo(const std::filesystem::path& Link)
		{
			std::error_code Problem;
			return std::filesystem::read_symlink(Link, Problem);
		}

		bool IsLink(const std::filesystem::file_status& Status) noexcept
		{
			return Status.type() == std::filesystem::file_type::symlink;
		}
	} // namespace

	bool HasFullRights() noexcept
	{
		return geteuid() == 0;
	}
#endif

	namespace
	{
		// Puts the steps of a path before those still to go, and gives the folder they begin in: `From` when the path says none.
		std::filesystem::path BeginOf(const std::filesystem::path& Path, const std::filesystem::path& From, std::deque<std::filesystem::path>& Steps)
		{
			const std::filesystem::path Further = Path.relative_path();
			Steps.insert(Steps.begin(), Further.begin(), Further.end());
			std::filesystem::path Begin = From;
			if (!Path.has_root_directory())
			{
				return Begin;
			}
			Begin = (From / Path).root_path(); // of a path that says no disk it is the one of `From`
			if (Begin.root_name() == LongNames && !Steps.empty())
			{ // only what comes next says the disk
				Begin = Begin / Steps.front() / "";
				Steps.pop_front();
			}
			return Begin;
		}
	} // namespace

	// review: every step of the path as it is written is asked about, and a link is followed one step at a time: whoever may put
	// another in the place of a link, or of a folder above it, decides what is found there. Is a step missing?
	FWhoChanges WhoCanChange(const std::filesystem::path& Path)
	{
		constexpr int MostLinks = 40; // as Linux follows them
		std::error_code Problem;
		std::deque<std::filesystem::path> Steps;
		std::filesystem::path At = BeginOf(std::filesystem::absolute(Path, Problem), {}, Steps);
		FWhoChanges Out;
		for (int Links = 0; !Steps.empty();)
		{
			const std::filesystem::path Step = Steps.front();
			Steps.pop_front();
			// An empty one, at the end of a path that ends in a slash, is the folder itself once more.
			// untested (without): Windows has made the path whole, but for what a link says; there and on Linux ".." is tested, the others on Linux.
			if (Step == ".." || Step == "." || Step.empty())
			{
				At = Step == ".." ? At.parent_path() : At;
				continue;
			}
			const std::filesystem::path Next = At / Step;
			const std::filesystem::file_status Status = std::filesystem::symlink_status(Next, Problem);
			if (Status.type() == std::filesystem::file_type::not_found)
			{
				break; // whoever may write to the folder above can make it
			}
			Out.Add(WhoTakesAway(Next));
			if (!IsLink(Status))
			{
				At = Next;
				continue;
			}
			Out.Add(WhoPointsElsewhere(Next));
			const std::filesystem::path Target = LeadsTo(Next);
			const bool bNowhere = Target.empty() || (Target.has_root_name() && !Target.has_root_directory()); // "C:x" is where a program happens to be on that disk
			if (bNowhere || ++Links > MostLinks)                                                              // untested (without "Target.empty()"): a link that went a moment ago
			{
				Out.bUnknown = true;
				return Out;
			}
			At = BeginOf(Target, At, Steps);
		}
		Out.Add(WhoWrites(At));
		return Out;
	}

	namespace
	{
		// Asks about a folder and what is in it, and of a link in it about where that leads as well; `Asked`: the folders already asked
		// about, for links may lead round.
		void AskWithin(const std::filesystem::path& Folder, std::set<std::filesystem::path>& Asked, FWhoChanges& Out)
		{
			Out.Add(WhoCanChange(Folder));
			std::error_code Problem;
			const std::filesystem::path Real = std::filesystem::weakly_canonical(Folder, Problem); // a link's own marks say nothing of the folder
			if (!Asked.insert(Real).second || !std::filesystem::is_directory(Real, Problem))       // of a file, or of nothing, WhoCanChange() has said all
			{
				return;
			}
			for (std::filesystem::recursive_directory_iterator At(Real, Problem), End; !Problem && At != End; At.increment(Problem))
			{
				std::error_code Gone;
				if (IsLink(At->symlink_status(Gone)))
				{
					AskWithin(At->path(), Asked, Out);
					continue; // untested: on Linux alone a link's own marks say that all may write to it, and there it is tested
				}
				Out.Add(WhoTakesAway(At->path()));
				Out.Add(WhoWrites(At->path()));
			}
			Out.bUnknown = Out.bUnknown || Problem;
		}
	} // namespace

	FWhoChanges WhoCanChangeWithin(const std::filesystem::path& Folder)
	{
		FWhoChanges Out;
		std::set<std::filesystem::path> Asked;
		AskWithin(Folder, Asked, Out);
		return Out;
	}

} // namespace Strata::Core
