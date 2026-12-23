// Secrets the server must read again (src/basics/Secrets.cpp): they open with the same key and for the same purpose only, and the
// key is in a file beside the database, never in it.
#include "worlds/LoginWorld.h"

#include <basics/Secrets.h>

#include <base/models/ir_secret.h>

#include <filesystem>
#include <fstream>
#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>

#	include <sddl.h>

// The rights a file or folder has, as Windows writes them (SDDL), the list of who may do what only.
// The rights of this account alone, none taken from the folder (P), as Windows writes them back: an account it has a
// short name for (LA, SY) is written so.
static std::wstring OwnRightsAlone(bool bFolder)
{
	HANDLE Token = nullptr;
	DWORD Size = 0;
	OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token);
	GetTokenInformation(Token, TokenUser, nullptr, 0, &Size);
	std::vector<unsigned char> User(Size);
	LPWSTR Sid = nullptr, Text = nullptr;
	PSECURITY_DESCRIPTOR Descriptor = nullptr;
	const bool bRead = GetTokenInformation(Token, TokenUser, User.data(), Size, &Size) && ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(User.data())->User.Sid, &Sid) &&
	                   ConvertStringSecurityDescriptorToSecurityDescriptorW((std::wstring(bFolder ? L"D:P(A;OICI;FA;;;" : L"D:P(A;;FA;;;") + Sid + L")").c_str(), SDDL_REVISION_1, &Descriptor, nullptr) &&
	                   ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Text, nullptr);
	const std::wstring Out = bRead ? std::wstring(Text) : L"unreadable";
	LocalFree(Text);
	LocalFree(Descriptor);
	LocalFree(Sid);
	CloseHandle(Token);
	return Out;
}

static std::wstring RightsOf(const std::filesystem::path& Path)
{
	DWORD Size = 0;
	GetFileSecurityW(Path.c_str(), DACL_SECURITY_INFORMATION, nullptr, 0, &Size);
	std::vector<unsigned char> Descriptor(Size);
	LPWSTR Text = nullptr;
	if (!GetFileSecurityW(Path.c_str(), DACL_SECURITY_INFORMATION, Descriptor.data(), Size, &Size) ||
	    !ConvertSecurityDescriptorToStringSecurityDescriptorW(Descriptor.data(), SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &Text, nullptr))
	{
		return L"";
	}
	const std::wstring Out(Text);
	LocalFree(Text);
	return Out;
}
// Lets everybody do everything in the folder and what is made in it.
static void OpenToEverybody(const std::filesystem::path& Folder)
{
	PSECURITY_DESCRIPTOR Descriptor = nullptr;
	CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;OICI;FA;;;WD)", SDDL_REVISION_1, &Descriptor, nullptr));
	CHECK(SetFileSecurityW(Folder.c_str(), DACL_SECURITY_INFORMATION, Descriptor));
	LocalFree(Descriptor);
}
#endif

using namespace Strata;

namespace
{
	// A folder for the key file, gone with the test; the key is one of this process alone again after it.
	struct FKeyFolder
	{
		std::filesystem::path Path;
		explicit FKeyFolder(const char* Name)
			: Path(std::filesystem::temp_directory_path() / ("strata-key-" + std::string(Name) + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
		{
			Core::SetSecretsFolder(Path.string());
		}
		~FKeyFolder()
		{
			Core::SetSecretsFolder("");
			std::error_code Ignored;
			std::filesystem::remove_all(Path, Ignored);
		}
		FKeyFolder(const FKeyFolder&) = delete;
		FKeyFolder& operator=(const FKeyFolder&) = delete;
		std::filesystem::path File() const
		{
			return Path / "secrets.key";
		}
	};
} // namespace

static void Tests()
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
				Changed[At] = Changed[At] == 'A' ? 'B' : 'A';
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
			CHECK_EQ(Core::OpenSecret("a", Sealed), "kept");
		}
		{
			const FKeyFolder Theirs("theirs");
			CHECK_ERROR("is missing. Put the file back", Core::OpenSecret("a", Sealed));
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
			CHECK_ERROR("cannot be read from", Core::SealSecret("a", "kept")); // not made anew: what was sealed before would be lost
		}
	});

	Run("sealed: a file only the server may read is replaced only where that is asked for", []
	{
		const FKeyFolder Folder("file");
		std::filesystem::create_directories(Folder.Path);
#ifdef _WIN32
		OpenToEverybody(Folder.Path); // what is made there would be everybody's, but for the file's rights of its own (282)
		CHECK(RightsOf(Folder.Path).find(L";;;WD)") != std::wstring::npos);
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
		CHECK(RightsOf(Folder.Path).find(L";;;WD)") != std::wstring::npos);
#else
		CHECK(std::filesystem::status(Own).permissions() == std::filesystem::perms::owner_all);
#endif
		CHECK_ERROR("cannot make the folder", Core::MakePrivateFolder(File / "under a file"));
		// Whatever the process makes later is private as well, however it is made (S17, S38).
		Core::KeepNewFilesPrivate();
		const std::filesystem::path Plain = Folder.Path / "plain";
		std::filesystem::create_directories(Plain / "below");
		std::ofstream(Plain / "below" / "file") << "x";
#ifndef _WIN32
		CHECK(std::filesystem::status(Plain / "below").permissions() == std::filesystem::perms::owner_all);
		CHECK(std::filesystem::status(Plain / "below" / "file").permissions() == (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
#else // on Windows it does nothing: a file takes the rights of its folder
		CHECK(std::filesystem::exists(Plain / "below" / "file"));
#endif
#ifdef _WIN32 // one right, of this account, and none taken from the folder (P)
		CHECK(RightsOf(File) == OwnRightsAlone(false));
#else
		CHECK(std::filesystem::status(File).permissions() == (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
#endif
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
			CHECK_ERROR("another key file", Base::OpenSecret(Env, "other", Sealed));
		});
		for (const char* Method : {"_seal", "_open"})
		{
			CHECK(On(AsAdmin, "ir.secret", std::string("call/") + Method, {{"ids", FJsonDoc::array()}, {"args", {"app", "kept"}}}).Status >= 400);
		}
	});
}

static const FArea GArea("sealed", {}, []
{ Tests(); });
