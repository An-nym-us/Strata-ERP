// Secrets the server must read again (src/basics/Secrets.cpp): they open with the same key and for the same purpose only, and the
// key is in a file beside the database, never in it.
#include "AccessRights.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/HeardLog.h"
#include "worlds/KeyFolder.h"
#include "worlds/LoginWorld.h"

#include <basics/Crypto.h>
#include <basics/Secrets.h>
#include <basics/Text.h>

#include <base/models/ir_secret.h>
#include <login/FirstLogin.h>

#include <filesystem>
#include <fstream>
#ifdef _WIN32
#	include "basics/WindowsNames.h"
#	include <minidumpapiset.h>
#	include <sddl.h>
#else
#	include <basics/SystemCalls.h>
#	include <sys/stat.h>
#	include <sys/xattr.h>
#	include <unistd.h>
#endif
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <ios>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32

namespace
{
	// The rights a file or folder has, as Windows writes them (SDDL), the list of who may do what only.
	// The rights of this account alone, none taken from the folder (P), as Windows writes them back: an account it has a
	// short name for (LA, SY) is written so.
	std::wstring OwnRightsAlone(bool bFolder)
	{
		HANDLE Token = nullptr;
		DWORD Size = 0;
		OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token);
		GetTokenInformation(Token, TokenUser, nullptr, 0, &Size);
		std::vector<TOKEN_USER> User((Size / sizeof(TOKEN_USER)) + 1);
		LPWSTR Sid = nullptr;
		LPWSTR Text = nullptr;
		PSECURITY_DESCRIPTOR Descriptor = nullptr;
		const bool bRead = (GetTokenInformation(Token, TokenUser, User.data(), Size, &Size) != 0) && (ConvertSidToStringSidW(User.front().User.Sid, &Sid) != 0) &&
		                   (ConvertStringSecurityDescriptorToSecurityDescriptorW((std::wstring(bFolder ? L"D:P(A;OICI;FA;;;" : L"D:P(A;;FA;;;") + Sid + L")").c_str(), SDDL_REVISION_1, &Descriptor, nullptr) != 0) &&
		                   (ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Text, nullptr) != 0);
		const std::wstring Out = bRead ? std::wstring(Text) : L"unreadable";
		LocalFree(Text);
		LocalFree(Descriptor);
		LocalFree(Sid);
		CloseHandle(Token);
		return Out;
	}

	std::wstring RightsOf(const std::filesystem::path& Path)
	{
		DWORD Size = 0;
		GetFileSecurityW(Path.c_str(), DACL_SECURITY_INFORMATION, nullptr, 0, &Size);
		std::vector<unsigned char> Descriptor(Size);
		LPWSTR Text = nullptr;
		if ((GetFileSecurityW(Path.c_str(), DACL_SECURITY_INFORMATION, Descriptor.data(), Size, &Size) == 0) ||
		    (ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor.data(), SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Text, nullptr) == 0))
		{
			return L"";
		}
		const std::wstring Out(Text);
		LocalFree(Text);
		return Out;
	}

	// Whether a right at it is given to everybody who has an account here.
	bool IsForEverybody(const std::filesystem::path& Path)
	{
		const std::wstring Rights = RightsOf(Path);
		return !std::ranges::search(Rights, std::wstring_view(L";;;WD)")).empty();
	}
} // namespace
#endif

using namespace Strata;

#ifdef _WIN32
namespace
{
	// In the program's own data, where a dump of it is to find this.
	constinit std::array<char, 24> GSeenInDumps{};

	// What a dump of this program contains, of the kind `Type` (MINIDUMP_TYPE); empty when none was written.
	std::string OwnDump(uint32_t Type)
	{
		const std::unique_ptr<HINSTANCE__, decltype(&FreeLibrary)> Library(LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), &FreeLibrary);
		const auto Write = Library ? Detail::FunctionAt<decltype(&MiniDumpWriteDump)>(Detail::AddressOfFunction(GetProcAddress(Library.get(), "MiniDumpWriteDump"))) : nullptr;
		const std::filesystem::path File = OwnTempPath("own dump");
		void* const Into = CreateFileW(File.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		const bool bWritten = (Write != nullptr) && Into != INVALID_HANDLE_VALUE && (Write(GetCurrentProcess(), GetCurrentProcessId(), Into, static_cast<MINIDUMP_TYPE>(Type), nullptr, nullptr, nullptr) != 0);
		CloseHandle(Into);
		std::ifstream In(File, std::ios::binary);
		std::string const Out{std::istreambuf_iterator<char>(In), {}};
		In.close();
		std::filesystem::remove(File);
		return bWritten ? Out : std::string();
	}

	void DumpTests()
	{
		Run("secrets: a small dump of the program has neither the key of the sealed ones nor the code of a first login", []
		{
			const FKeyFolder Ours("dumped");
			const std::string Mark = Core::Crypto::RandomBytes(GSeenInDumps.size());
			std::ranges::copy(Mark, GSeenInDumps.begin());
			static_cast<void>(Core::SealSecret("a", "kept"));
			std::ifstream In(Ours.File(), std::ios::binary);
			std::string Key;
			CHECK(Core::Crypto::FromBase64(std::string{std::istreambuf_iterator<char>(In), {}}, Core::Crypto::EBase64::Standard, Key) && Key.size() == 32);
			const FLoginWorld World(false);
			const std::string Code = Core::Auth::FirstLoginCode();
			CHECK_EQ(Code.size(), size_t{20});
			constexpr uint32_t DataOfProgram = MiniDumpWithDataSegs;
			// Without MiniDumpWithProcessThreadData: that takes 32 KB of the ordinary memory along, wherever Windows likes (952).
			for (const uint32_t Type : {DataOfProgram, DataOfProgram | uint32_t{MiniDumpWithUnloadedModules}})
			{
				const std::string Dump = OwnDump(Type);
				CHECK(Has(Dump, Mark)); // it does have the program's data
				CHECK(!Has(Dump, Key));
				CHECK(!Has(Dump, Code));
			}
		});
	}
} // namespace
#endif

namespace
{
	void Tests()
	{
		Run("sealed: one opens as it was, only for its purpose, and not when anything in it was changed", []
		{
			for (const std::string& Text : {std::string(), std::string("a password"), std::string("\0\xFF zero", 7), std::string(5000, 'x')})
			{
				const std::string Sealed = Core::SealSecret("mailbox 1", Text);
				CHECK_EQ(Core::OpenSecret("mailbox 1", Sealed), Text);
				CHECK(Text.empty() || Sealed.find(Text) == std::string::npos);
				CHECK_ERROR("another key file", Core::OpenSecret("mailbox 2", Sealed));
				CHECK_ERROR("another key file", Core::OpenSecret("", Sealed));
				for (const size_t At : {size_t{0}, size_t{3}, Sealed.size() / 2, Sealed.size() - 6})
				{
					std::string Changed = Sealed;
					Changed.at(At) = Changed.at(At) == 'A' ? 'B' : 'A';
					CHECK_ERROR("another key file", Core::OpenSecret("mailbox 1", Changed));
				}
				CHECK_ERROR("another key file", Core::OpenSecret("mailbox 1", Sealed.substr(0, Sealed.size() - 4)));
			}
			CHECK(Core::SealSecret("a", "same") != Core::SealSecret("a", "same")); // whoever reads the table cannot tell that two are alike
			for (const char* Wrong : {"", "s1:", "s1:AAAA", "a password", "s1:not base64!"})
			{
				CHECK_ERROR("another key file", Core::OpenSecret("a", Wrong));
			}
		});

		Run("sealed: the key is made once in its file, and whoever has another file opens nothing", []
		{
			std::string Sealed;
			{
				const FKeyFolder Ours("ours");
				CHECK(!std::filesystem::exists(Ours.File()));
				Sealed = Core::SealSecret("a", "kept");
				CHECK(std::filesystem::exists(Ours.File()));
				CHECK_EQ(std::distance(std::filesystem::directory_iterator(Ours.Path), {}), 1); // and nothing beside it
				Core::SetSecretsFolder(Ours.Path.string());                                     // the server is started again
				CHECK(Core::HasSecretsKey());                                                   // read from the file
				CHECK_EQ(Core::OpenSecret("a", Sealed), "kept");
			}
			{
				const FKeyFolder Theirs("theirs");
				CHECK(!Core::HasSecretsKey());
				{ // who asks learns of no folder of this computer, and whoever runs the server which file it is (463)
					const FHeardLog Log;
					CHECK_ERROR("is missing: the server's log says which file. Put it back", Core::OpenSecret("a", Sealed));
					CHECK(Has(Log.Text(), "strata: there is no key of the secrets in " + Core::Utf8Of(Theirs.File())));
				}
				CHECK(!std::filesystem::exists(Theirs.File())); // lost, and not hidden by a new one
				(void)Core::SealSecret("a", "typed again");
				CHECK_ERROR("another key file", Core::OpenSecret("a", Sealed));
			}
			for (const char* Broken : {"", "AAAA", "no key at all !"})
			{
				const FKeyFolder Damaged("damaged");
				std::filesystem::create_directories(Damaged.Path);
				{
					std::ofstream Out(Damaged.File(), std::ios::binary);
					Out << Broken;
				}
				CHECK(!Core::HasSecretsKey());
				const FHeardLog Log;
				CHECK_ERROR("cannot be read: the server's log says which file", Core::SealSecret("a", "kept")); // not made anew: what was sealed before would be lost
			}
		});

		Run("sealed: with a key handed in one opens as it was, whatever key this server has, and with no other key or purpose", []
		{
			const std::string Key(32, 'k');
			const std::string Other(32, 'o');
			const std::string Sealed = Core::SealWith(Key, "note", "told");
			CHECK(Core::IsSealed(Sealed) && !Core::IsSealed("told") && !Core::IsSealed("") && !Has(Sealed, "told"));
			const FKeyFolder None("handed-in");
			CHECK_EQ(Core::OpenWith(Key, "note", Sealed), "told");
			CHECK(!std::filesystem::exists(None.File())); // the server's own is not asked for
			CHECK_ERROR("another key file", Core::OpenWith(Other, "note", Sealed));
			CHECK_ERROR("another key file", Core::OpenWith(Key, "letter", Sealed));
			CHECK_ERROR("another key file", Core::OpenWith(Key, "note", "told"));
			CHECK_ERROR("another key file", Core::OpenSecret("note", Sealed.empty() ? "" : "told")); // no key is looked for where nothing was sealed
		});

		Run("sealed: a server whose key is not the one its database was sealed with says so, in the log each time and to the operator once (606)", []
		{
			const FLoginWorld World;
			const auto Asked = []
			{
				const FHeardLog Log;
				bool bSame = false;
				AsSystem([&](FEnv& Env)
				{
					bSame = Cast<FIrSecret>(Env["ir.secret"]).CheckKey();
					Env.Commit();
				});
				CHECK_EQ(Has(Log.Text(), "is not the one this database was sealed with"), !bSame);
				return bSame;
			};
			const auto Notices = []
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "secrets.key_check"}}); });
				return Count;
			};
			const auto Seals = []
			{
				const FHeardLog Log;
				AsSystem([](FEnv& Env)
				{
					Base::SealSecret(Env, "a", "kept");
					Env.Commit();
				});
				return Has(Log.Text(), "is not the one this database was sealed with");
			};
			const FKeyFolder First("first");
			CHECK(Asked()); // no key yet, and nothing sealed
			CHECK(!std::filesystem::exists(First.File()));
			CHECK(!Seals() && Asked() && !Seals());
			Core::SetSecretsFolder(First.Path.string()); // started again
			CHECK(Asked());
			CHECK_EQ(Notices(), int64_t{0});
			{
				const FKeyFolder Second("second");
				CHECK(!Asked()); // a server without the file, though something was sealed
				CHECK_EQ(Notices(), int64_t{1});
				CHECK(Seals()); // with a new key
				CHECK(!Asked());
				CHECK_EQ(Notices(), int64_t{1});
				std::filesystem::copy_file(First.File(), Second.File(), std::filesystem::copy_options::overwrite_existing); // as the log says to do
				Core::SetSecretsFolder(Second.Path.string());
				CHECK(Asked() && !Seals());
			}
		});

		Run("sealed: a file only the server may read is replaced only where that is asked for", []
		{
			const FKeyFolder Folder("file");
			std::filesystem::create_directories(Folder.Path);
#ifdef _WIN32
			SetAccessList(Folder.Path, L"D:(A;OICI;FA;;;WD)"); // what is made there would be everybody's, but for the file's rights of its own (282)
			CHECK(IsForEverybody(Folder.Path));
#endif
			const std::filesystem::path File = Folder.Path / "note";
			const auto Holds = [&]
			{
				std::ifstream In(File, std::ios::binary);
				return std::string(std::istreambuf_iterator<char>(In), {});
			};
			Core::WritePrivateFile(File, "one", false);
			CHECK_EQ(Holds(), "one");
			Core::WritePrivateFile(File, "two", false);
			CHECK_EQ(Holds(), "one");
			Core::WritePrivateFile(File, "three");
			CHECK_EQ(Holds(), "three");
			CHECK_EQ(std::distance(std::filesystem::directory_iterator(Folder.Path), {}), 1);
			CHECK_ERROR(".new: ", Core::WritePrivateFile(Folder.Path / "none" / "note", "x")); // and why
			// A folder made for the server alone, its parents as they come; one that is there is left as it is (247).
			const std::filesystem::path Own = Folder.Path / "made" / "own";
			CHECK(Core::MakePrivateFolder(Own));
			CHECK(!Core::MakePrivateFolder(Own) && !Core::MakePrivateFolder(Folder.Path));
			Core::WritePrivateFile(Own / "inside", "x");
#ifdef _WIN32
			CHECK(RightsOf(Own) == OwnRightsAlone(true));
			CHECK(IsForEverybody(Folder.Path));
#else
			CHECK(std::filesystem::status(Own).permissions() == std::filesystem::perms::owner_all);
#endif
			CHECK_ERROR("cannot make the folder", Core::MakePrivateFolder(File / "under a file"));
			// Whatever the process makes later is private as well, however it is made (S17, S38).
#ifdef _WIN32
			SetErrorMode(0); // as a service is started
#endif
			Core::KeepNewFilesPrivate();
			const std::filesystem::path Plain = Folder.Path / "plain";
			std::filesystem::create_directories(Plain / "below");
			std::ofstream(Plain / "below" / "file") << "x";
#ifndef _WIN32
			CHECK(std::filesystem::status(Plain / "below").permissions() == std::filesystem::perms::owner_all);
			CHECK(std::filesystem::status(Plain / "below" / "file").permissions() == (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
			CHECK(Core::IsMemoryKeptToMyself()); // and nobody is given what is in it, when it breaks or before
#else                                            // on Windows a file takes the rights of its folder
			CHECK(std::filesystem::exists(Plain / "below" / "file"));
			CHECK((GetErrorMode() & SEM_NOGPFAULTERRORBOX) != 0); // and Windows writes nothing of this process down when it breaks
#endif
#ifdef _WIN32 // one right, of this account, and none taken from the folder (P)
			CHECK(RightsOf(File) == OwnRightsAlone(false));
#else
			CHECK(std::filesystem::status(File).permissions() == (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
#endif
		});

		Run("files: one that is written anew stays whose it is, and whoever could read it still can (893)", []
		{
			const FKeyFolder Folder("rewritten");
			std::filesystem::create_directories(Folder.Path / "a folder" / "in it");
			const std::filesystem::path File = Folder.Path / Core::PathFrom("café.conf");
			std::ofstream(File) << "one";
			const auto RightsAfter = [&File](const std::string& Text)
			{
				Core::RewriteFile(File, Text);
				std::ifstream In(File, std::ios::binary);
				CHECK_EQ(std::string(std::istreambuf_iterator<char>(In), {}), Text);
#ifdef _WIN32
				return RightsOf(File);
#else
				struct stat Said{};
				CHECK_EQ(stat(File.c_str(), &Said), 0);
				std::array<char, 200> List{};
				const ssize_t Size = getxattr(File.c_str(), "system.posix_acl_access", List.data(), List.size());
				return std::to_string(Said.st_mode & 07777U) + " " + std::to_string(Said.st_gid) + " " + std::to_string(Size);
#endif
			};
#ifdef _WIN32
			for (const wchar_t* List : {L"D:P(A;;FA;;;OW)(A;;0x1200a9;;;WD)", L"D:(A;;FA;;;OW)(A;;0x1200a9;;;BG)", L"D:P(A;;FA;;;OW)"})
			{
				SetAccessList(File, List);
				const std::wstring Before = RightsOf(File);
				CHECK(RightsAfter("two") == Before);
			}
			// One that may be written and not taken away: the new one, which would have those rights too, is not left beside it.
			std::filesystem::create_directory(Folder.Path / "held");
			std::ofstream(Folder.Path / "held" / "file") << "one";
			SetAccessList(Folder.Path / "held" / "file", L"D:P(A;;0x12019f;;;WD)");
			SetAccessList(Folder.Path / "held", L"D:P(A;;0x1201bf;;;WD)");
			CHECK_ERROR("the owner and the rights of", Core::RewriteFile(Folder.Path / "held" / "file", "two"));
			CHECK_EQ(std::distance(std::filesystem::directory_iterator(Folder.Path / "held"), {}), 1);
			SetAccessList(Folder.Path / "held", L"D:P(A;OICI;FA;;;WD)");
			std::filesystem::remove_all(Folder.Path / "held");
#else
			std::vector<gid_t> Groups(NumberAs<size_t>(getgroups(0, nullptr)));
			CHECK_EQ(getgroups(NumberAs<int>(Groups.size()), Groups.data()), NumberAs<int>(Groups.size()));
			Groups.push_back(getegid());
			for (const gid_t Group : Groups)
			{ // whichever this account may give it
				for (const mode_t Mode : {mode_t{0640}, mode_t{0444}})
				{
					if (chown(File.c_str(), geteuid(), Group) == 0)
					{
						CHECK_EQ(chmod(File.c_str(), Mode), 0);
						CHECK_EQ(RightsAfter("two"), std::to_string(Mode) + " " + std::to_string(Group) + " -1");
					}
				}
			}
			// One account named besides, as the system keeps such a list: its version, then for each line a kind, what it may, and whom.
			const std::array<uint16_t, 22> Named{{2, 0, 1, 6, 0xFFFF, 0xFFFF, 2, 4, 65534, 0, 4, 4, 0xFFFF, 0xFFFF, 16, 4, 0xFFFF, 0xFFFF, 32, 0, 0xFFFF, 0xFFFF}};
			if (setxattr(File.c_str(), "system.posix_acl_access", Named.data(), sizeof(Named), 0) == 0)
			{ // a disk that keeps such lists
				CHECK_EQ(RightsAfter("three"), std::to_string(mode_t{0640}) + " " + std::to_string(getegid()) + " " + std::to_string(sizeof(Named)));
				// Whom the folder names for all that is made in it may not read a file that names nobody.
				CHECK_EQ(removexattr(File.c_str(), "system.posix_acl_access"), 0);
				CHECK_EQ(setxattr(Folder.Path.c_str(), "system.posix_acl_default", Named.data(), sizeof(Named), 0), 0);
				CHECK_EQ(chmod(File.c_str(), 0640), 0);
				CHECK_EQ(RightsAfter("four"), std::to_string(mode_t{0640}) + " " + std::to_string(getegid()) + " -1");
			}
#endif
			// Where it cannot be done nothing is left beside it, and what is there stays.
			CHECK_ERROR("the owner and the rights of", Core::RewriteFile(Folder.Path / "none", "x"));
			CHECK_ERROR("cannot write", Core::RewriteFile(Folder.Path / "a folder", "x"));
			CHECK_EQ(std::distance(std::filesystem::directory_iterator(Folder.Path), {}), 2);
		});

		Run("sealed: an app seals and opens through its environment, and nobody does from outside", []
		{
			const FLoginWorld World(true);
			const Server::FHeaders AsAdmin = LogIn("admin", AdminPw);
			AsSystem([](FEnv& Env)
			{
				const std::string Sealed(Base::SealSecret(Env, "app", "kept"));
				CHECK(Sealed.starts_with("s1:"));
				CHECK_EQ(Base::OpenSecret(Env, "app", Sealed), "kept");
				CHECK(Base::HasSecretsKey(Env)); // of this process alone, and it has sealed with it
				CHECK_ERROR("another key file", Base::OpenSecret(Env, "other", Sealed));
			});
			for (const char* Method : {"_seal", "_open"})
			{
				CHECK(On(AsAdmin, "ir.secret", std::string("call/") + Method, {{"ids", FJsonDoc::array()}, {"args", {"app", "kept"}}}).Status >= 400);
			}
			CHECK(On(AsAdmin, "ir.secret", "call/_has_key", {{"ids", FJsonDoc::array()}, {"args", FJsonDoc::array()}}).Status >= 400);
		});
	}

	void BasicsSecretTestsEach()
	{
		Tests();
#ifdef _WIN32
		DumpTests();
#endif
	}
} // namespace

extern const FArea BasicsSecretTests;
constinit const FArea BasicsSecretTests("sealed", {}, BasicsSecretTestsEach);
