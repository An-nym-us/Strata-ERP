// Sealing the secrets kept in the database. See Secrets.h.
#include "basics/Secrets.h"
#include "Strata/Sdk.h"
#include "basics/HeldSecrets.h"
#include "basics/KeptToTheEnd.h"

#include "basics/Crypto.h"
#include "basics/OpenFile.h"
#include "basics/Text.h"

#include <openssl/evp.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdio.h>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#ifdef _WIN32
#	include "basics/WindowsNames.h"
#	include <AccCtrl.h>
#	include <corecrt_io.h>

#	include <AclAPI.h>
#	include <fcntl.h>
#	include <sddl.h>
#else
#	include "basics/SystemCalls.h"

#	include <cerrno>
#	include <fcntl.h>
#	include <pwd.h>
#	include <sys/resource.h>
#	include <sys/stat.h>
#	include <sys/xattr.h>
#	include <unistd.h>
#endif

namespace Strata::Core
{
	namespace
	{

		constexpr size_t KeyBytes = 32, NonceBytes = 12, TagBytes = 16;
		constexpr std::string_view Mark = "s1:"; // how the texts sealed this way begin, should there ever be another

		constinit std::mutex GKeyMutex;
		constexpr std::string_view HeldKey = "the key of the sealed secrets"; // in HeldSecrets(), from when it is first asked for
		std::string& KeyFolder() noexcept
		{
			static TKeptToTheEnd<std::string> const Folder;
			return *Folder; // the name of a folder: the key in it is no part of this
		}

		std::string TextIn(const std::filesystem::path& File)
		{
			const std::ifstream In(File, std::ios::binary);
			std::ostringstream Out;
			Out << In.rdbuf();
			return Out.str();
		}

		// The key in the file. Sealing makes it when it is not there; whoever made it first wins: the file is read again. Opening never
		// does: something was sealed, so the file was lost, and a new key would only hide that.
		std::string KeyFromFile(const std::filesystem::path& File, bool bSeal)
		{
			if (!std::filesystem::exists(File))
			{
				if (!bSeal)
				{
					std::cerr << "strata: there is no key of the secrets in " << Utf8Of(File) << "\n";
					throw FError("the key of the secrets in this database is missing: the server's log says which file. Put it back, or type the passwords again");
				}
				// review: a new key though the database may hold secrets sealed with a lost one: whether to ask first, above all with several servers
				MakePrivateFolder(File.parent_path());
				WritePrivateFile(File, Crypto::ToBase64(Crypto::RandomBytes(KeyBytes), Crypto::EBase64::Standard), false);
			}
			std::string Key;
			if (!Crypto::FromBase64(TextIn(File), Crypto::EBase64::Standard, Key) || Key.size() != KeyBytes)
			{
				std::cerr << "strata: the key of the secrets cannot be read from " << Utf8Of(File) << "\n";
				throw FError("the key of the secrets in this database cannot be read: the server's log says which file");
			}
			return Key;
		}

		std::string Key(bool bSeal)
		{
			const std::scoped_lock<std::mutex> Lock(GKeyMutex);
			return HeldSecrets().Get(HeldKey, [bSeal]
			{ return KeyFolder().empty() ? Crypto::RandomBytes(KeyBytes) : KeyFromFile(std::filesystem::path(KeyFolder()) / "secrets.key", bSeal); });
		}

		// AES-256-GCM over the whole text, one way or the other. `Tag` is written when sealing and checked when opening.
		bool Run(bool bSeal, const std::string& Secret, std::string_view Purpose, std::string_view Nonce, std::string_view In, std::string& Out, std::string& Tag)
		{
			const std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> Context(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
			Out.assign(In.size() + TagBytes, '\0');
			int Length = 0;
			int Rest = 0;
			// untested (without "Context"): only when memory runs out
			const bool bRun = Context && EVP_CipherInit_ex2(Context.get(), EVP_aes_256_gcm(), Detail::BytesOf(Secret).data(), Detail::BytesOf(Nonce).data(), static_cast<int>(bSeal), nullptr) == 1 &&
			                  EVP_CipherUpdate(Context.get(), nullptr, &Length, Detail::BytesOf(Purpose).data(), NumberAs<int>(Purpose.size())) == 1 &&
			                  EVP_CipherUpdate(Context.get(), Detail::RoomIn(Out).data(), &Length, Detail::BytesOf(In).data(), NumberAs<int>(In.size())) == 1 &&
			                  (bSeal || EVP_CIPHER_CTX_ctrl(Context.get(), EVP_CTRL_AEAD_SET_TAG, NumberAs<int>(TagBytes), Tag.data()) == 1) &&
			                  EVP_CipherFinal_ex(Context.get(), Detail::RoomIn(Out, NumberAs<size_t>(Length)).data(), &Rest) == 1 &&
			                  (!bSeal || EVP_CIPHER_CTX_ctrl(Context.get(), EVP_CTRL_AEAD_GET_TAG, NumberAs<int>(TagBytes), Tag.data()) == 1);
			Out.resize(bRun ? NumberAs<size_t>(Length) + NumberAs<size_t>(Rest) : 0);
			return bRun;
		}

		FLocText NotOurs()
		{
			return {"Base", "SecretNotOurs", "This password was kept by a server with another key file. Type it again."};
		}

		// What the system said of the last thing it refused.
		std::string LastProblem()
		{
#ifdef _WIN32
			return std::system_category().message(NumberCutTo<int>(GetLastError()));
#else
			return std::system_category().message(errno);
#endif
		}

#ifdef _WIN32
		// The rights of a file this account alone may use, and nobody it would take from its folder: "D:P(A;;FA;;;<its SID>)".
		// A folder's are handed on to what is made in it (OICI).
		std::wstring OwnRights(bool bFolder)
		{
			HANDLE Token = nullptr;
			if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token) == 0)
			{
				throw FError("cannot ask Windows who runs the server"); // untested: Windows always tells a process its own account
			}
			const std::unique_ptr<void, decltype(&CloseHandle)> Owned(Token, &CloseHandle);
			DWORD Size = 0;
			GetTokenInformation(Token, TokenUser, nullptr, 0, &Size);
			std::vector<TOKEN_USER> User((Size / sizeof(TOKEN_USER)) + 1); // the account, and after it what it points to
			LPWSTR Sid = nullptr;
			if ((GetTokenInformation(Token, TokenUser, User.data(), Size, &Size) == 0) || (ConvertSidToStringSidW(User.front().User.Sid, &Sid) == 0))
			{
				throw FError("cannot ask Windows who runs the server"); // untested: as above
			}
			const std::unique_ptr<void, decltype(&LocalFree)> Freed(Sid, &LocalFree);
			return std::wstring(bFolder ? L"D:P(A;OICI;FA;;;" : L"D:P(A;;FA;;;") + Sid + L")";
		}

		// The rights of OwnRights, as Windows takes them when a file or folder is made.
		class FOwnRights
		{
		public:
			explicit FOwnRights(bool bFolder)
			{
				if (ConvertStringSecurityDescriptorToSecurityDescriptorW(OwnRights(bFolder).c_str(), SDDL_REVISION_1, &Descriptor, nullptr) == 0)
				{
					throw FError("Windows did not take the rights of a private file"); // untested: the text is always the same
				}
				Attributes = {.nLength = sizeof(SECURITY_ATTRIBUTES), .lpSecurityDescriptor = Descriptor, .bInheritHandle = FALSE};
			}
			~FOwnRights()
			{
				LocalFree(Descriptor);
			}
			FOwnRights(const FOwnRights&) = delete;
			FOwnRights& operator=(const FOwnRights&) = delete;
			FOwnRights(FOwnRights&&) = delete;
			FOwnRights& operator=(FOwnRights&&) = delete;
			SECURITY_ATTRIBUTES* Get() const noexcept
			{
				return &Attributes;
			}

		private:
			PSECURITY_DESCRIPTOR Descriptor = nullptr;
			mutable SECURITY_ATTRIBUTES Attributes{};
		};
#endif

		// Makes `File` empty, for this account alone from its first moment, and fails when it is there: on Linux with the rights
		// 0600 as it is made, on Windows with rights of its own that name this account only, whatever its folder allows (282). It is
		// given open, and written that way: its name may lead elsewhere a moment later, where others may write to the folder.
		// `bGiveAway`: its owner and rights are changed through it afterwards (GiveRightsOf). That is asked for only then: a folder of
		// another computer may let files be made in it and nobody's rights be changed.
		FOpenFile MakeOwnFile(const std::filesystem::path& File, [[maybe_unused]] bool bGiveAway)
		{
#ifdef _WIN32
			const FOwnRights Rights(false);
			constexpr DWORD Write = GENERIC_WRITE;
			constexpr DWORD GiveAway = WRITE_DAC | WRITE_OWNER;
			const DWORD Wanted = bGiveAway ? Write | GiveAway : Write; // untested (always so): only a folder of another computer says no
			auto* const Made = CreateFileW(File.c_str(), Wanted, 0, Rights.Get(), CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
			const int Number = Made == INVALID_HANDLE_VALUE ? -1 : _open_osfhandle(std::bit_cast<intptr_t>(Made), _O_BINARY); // bytes: a handle as the number the C library takes it for
			FOpenFile Out(Number == -1 ? nullptr : _fdopen(Number, "wb"), &std::fclose);
#else
			const int Number = OpenNumbered(File.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC);
			FOpenFile Out(Number == -1 ? nullptr : ::fdopen(Number, "wb"), &std::fclose);
#endif
			if (!Out)
			{
				throw FError("cannot write " + File.string() + ": " + LastProblem());
			}
			return Out;
		}

		// Gives a new file the owner, the group and the rights of the one whose place it is to take.
		// review: whoever may write to the folder may put another file there just then: the rights are given to the open file, never to a name
		void GiveRightsOf(const std::filesystem::path& Old, std::FILE* New)
		{
#ifdef _WIN32
			constexpr DWORD All = OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION;
			// DELETE: with the rights of one that may not be taken away the new one could neither have its name nor be deleted again
			auto* const Found = CreateFileW(Old.c_str(), READ_CONTROL | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
			const std::unique_ptr<void, decltype(&CloseHandle)> Opened(Found == INVALID_HANDLE_VALUE ? nullptr : Found, &CloseHandle);
			DWORD Size = 0; // read as it is kept: the calls that name a kind of thing change what they give out
			if (Opened)
			{
				GetKernelObjectSecurity(Opened.get(), All, nullptr, 0, &Size);
			}
			std::string Descriptor(Size, '\0');
			const bool bGiven = Opened && (GetKernelObjectSecurity(Opened.get(), All, Descriptor.data(), Size, &Size) != 0) && (SetKernelObjectSecurity(std::bit_cast<HANDLE>(_get_osfhandle(_fileno(New))), All, Descriptor.data()) != 0); // bytes: the handle, as the C library keeps it
#else
			constexpr const char* AccessList = "system.posix_acl_access"; // accounts and groups that are named one by one
			struct stat Said{};
			std::string List(size_t{64} * 1024, '\0'); // more than the system keeps
			const int Number = fileno(New);
			const auto IsNone = []() noexcept
			{ return errno == ENODATA || errno == EOPNOTSUPP; };
			bool bGiven = ::stat(Old.c_str(), &Said) == 0 && ::fchown(Number, Said.st_uid, Said.st_gid) == 0;
			if (bGiven)
			{ // the list first: a new file may have one from its folder, and what the mode gives the group would count for all whom that names
				const ssize_t Size = ::getxattr(Old.c_str(), AccessList, List.data(), List.size());
				const bool bList = Size < 0 ? IsNone() && (::fremovexattr(Number, AccessList) == 0 || IsNone()) : ::fsetxattr(Number, AccessList, List.data(), NumberAs<size_t>(Size), 0) == 0;
				bGiven = bList && ::fchmod(Number, Said.st_mode & (S_IRWXU | S_IRWXG | S_IRWXO)) == 0;
			}
#endif
			if (!bGiven)
			{
				throw FError("cannot give a new file the owner and the rights of " + Utf8Of(Old) + ": " + LastProblem());
			}
		}

		// Whose a file or folder is, by name where the system has one.
		std::string OwnerOf(const std::filesystem::path& Path)
		{
#ifdef _WIN32
			PSID Sid = nullptr;
			PSECURITY_DESCRIPTOR Descriptor = nullptr;
			const DWORD Asked = GetNamedSecurityInfoW(Path.c_str(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &Sid, nullptr, nullptr, nullptr, &Descriptor);
			const std::unique_ptr<void, decltype(&LocalFree)> Freed(Descriptor, &LocalFree);
			std::array<wchar_t, 256> Name{};
			std::array<wchar_t, 256> Domain{};
			auto NameSize = NumberAs<DWORD>(Name.size());
			auto DomainSize = NumberAs<DWORD>(Domain.size());
			SID_NAME_USE Kind = SidTypeUnknown;
			if (Asked != ERROR_SUCCESS || (Sid == nullptr) || (LookupAccountSidW(nullptr, Sid, Name.data(), &NameSize, Domain.data(), &DomainSize, &Kind) == 0))
			{
				return "nobody Windows can name";
			}
			return std::filesystem::path(std::wstring(Domain.data()) + L"/" + Name.data()).string();
#else
			struct stat Said{};
			if (::stat(Path.c_str(), &Said) != 0)
			{
				return "nobody";
			}
			const passwd* const Who = ::getpwuid(Said.st_uid); // untested: Linux
			return Who && Who->pw_name ? std::string(Who->pw_name) : "the user numbered " + std::to_string(Said.st_uid);
#endif
		}
		// How whoever runs the computer gives a folder to the server's account.
		std::string HowToGive([[maybe_unused]] const std::filesystem::path& Folder)
		{
#ifdef _WIN32
			return "icacls \"" + Folder.string() + "\" /grant <account>:(OI)(CI)F /T";
#else
			return "chown -R " + std::to_string(::geteuid()) + " '" + Folder.string() + "'";
#endif
		}

		// Puts `File` where `Final` is, unless something is there already: false then. Asked of the file system in one step,
		// so of two servers that make the file at the same moment one wins and the other reads what it made (282).
		bool MoveIntoPlaceIfNone(const std::filesystem::path& File, const std::filesystem::path& Final)
		{
#ifdef _WIN32
			if (MoveFileExW(File.c_str(), Final.c_str(), MOVEFILE_WRITE_THROUGH) != 0) // no MOVEFILE_REPLACE_EXISTING
			{
				return true;
			}
			const bool bThere = GetLastError() == ERROR_ALREADY_EXISTS || GetLastError() == ERROR_FILE_EXISTS;
#else
			if (::link(File.c_str(), Final.c_str()) == 0) // a link fails where a name is taken; a rename would replace it
			{
				::unlink(File.c_str());
				return true;
			}
			const bool bThere = errno == EEXIST;
#endif
			if (!bThere)
			{
				throw FError("cannot write " + Final.string()); // untested: a folder that went away just then
			}
			return false;
		}

		// Writes a file beside `Final`, whole, and gives its name; with `bSameRights` it is whose `Final` is, otherwise this account's alone.
		std::filesystem::path WriteBeside(const std::filesystem::path& Final, const std::string& Text, bool bSameRights)
		{
			std::filesystem::path File = Final;
			File += "." + Crypto::Hex(Crypto::RandomBytes(4)) + ".new";
			FOpenFile Out = MakeOwnFile(File, bSameRights); // empty, and nobody else can open it
			try
			{
				if (!WriteBytes(Out.get(), Text)) // untested (never so): only when the disk is full
				{
					throw FError("cannot write " + File.string()); // untested: as above
				}
				if (bSameRights)
				{
					GiveRightsOf(Final, Out.get());
				}
				// On the disk itself before it has its name: what is sealed with a key is in the database a moment later, and would open no more if a power cut took the key (720).
				if (!OnDisk(Out.get())) // untested (never so): only by a power cut
				{
					throw FError("cannot write " + File.string()); // untested: as above
				}
			}
			catch (...)
			{ // nothing half made is left, which may hold a secret
				Out.reset();
				std::error_code Ignored;
				std::filesystem::remove(File, Ignored);
				throw;
			}
			return File;
		}

		// A new name of a file is on the disk too.
		void RequireNamed(const std::filesystem::path& Final)
		{
			if (!NamedOnDisk(Final.parent_path())) // untested (never so): a folder that went away just then
			{
				throw FError("cannot write " + Final.string()); // untested: as above
			}
		}

	} // namespace

	bool MakePrivateFolder(const std::filesystem::path& Folder)
	{
		// review: a folder that is there is taken as it is: whether who may read or write one made earlier or by hand is asked elsewhere
		if (std::filesystem::is_directory(Folder))
		{
			return false;
		}
		std::error_code SaidBelow; // a parent that cannot be made leaves this one unmade, which says why
		std::filesystem::create_directories(Folder.parent_path(), SaidBelow);
#ifdef _WIN32
		const FOwnRights Rights(true);
		const bool bMade = CreateDirectoryW(Folder.c_str(), Rights.Get()) != 0;
		const bool bThere = !bMade && GetLastError() == ERROR_ALREADY_EXISTS;
#else
		const bool bMade = ::mkdir(Folder.c_str(), 0700) == 0;
		const bool bThere = !bMade && errno == EEXIST;
#endif
		if (!bMade && !bThere) // untested: a folder whose parent cannot be written to
		{
			throw FError("cannot make the folder " + Folder.string() + ": " + LastProblem());
		}
		return bMade;
	}

	std::string WhyNotWritable(const std::filesystem::path& Folder)
	{
		const std::filesystem::path Tried = Folder / (Crypto::Hex(Crypto::RandomBytes(8)) + ".new");
		try
		{
			MakeOwnFile(Tried, false).reset();
			std::filesystem::remove(Tried);
			return "";
		}
		catch (const std::exception& Problem)
		{
			return std::string(Problem.what()) + ". The folder " + Folder.string() + " belongs to " + OwnerOf(Folder) + ": give it, with all in it, to the account the server runs as (" + HowToGive(Folder) + ")";
		}
	}

	void KeepNewFilesPrivate() noexcept
	{
#ifdef _WIN32
		// review: tried with a fault, a fast fail, an abort, a broken heap, a stack overflow and an uncaught exception, on Windows 10
		// from a console: without it Windows Error Reporting took each up, with it none. Not tried as a service.
		SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#else
		::umask(S_IRWXG | S_IRWXO);
		const rlimit None{0, 0};
		::setrlimit(RLIMIT_CORE, &None); // untested: Linux; nothing smaller than none can be refused
		// That limit counts for files alone: where a program is given what broke (core_pattern begins with "|", as with apport and
		// systemd-coredump) it is given the whole memory all the same, unless the process says no itself.
		// review: tried on Linux as an ordinary account: a library loads from /proc/self/fd as before, the leak sanitizer works, and
		// /proc/<pid>/mem and environ are closed to other programs of the account. Not tried in a container
		static_cast<void>(KeepMemoryToMyself()); // no system we run on refuses it
#endif
	}

	void WritePrivateFile(const std::filesystem::path& Final, const std::string& Text, bool bReplace)
	{
		const std::filesystem::path File = WriteBeside(Final, Text, false);
		if (bReplace)
		{
			std::filesystem::rename(File, Final);
		}
		else if (!MoveIntoPlaceIfNone(File, Final))
		{
			std::filesystem::remove(File);
		}
		RequireNamed(Final);
	}

	void RewriteFile(const std::filesystem::path& File, const std::string& Text)
	{
		const std::filesystem::path New = WriteBeside(File, Text, true);
		std::error_code Refused;
		std::error_code Ignored;
		std::filesystem::rename(New, File, Refused);
		if (Refused)
		{
			std::filesystem::remove(New, Ignored);
			throw FError("cannot write " + Utf8Of(File) + ": " + Refused.message());
		}
		RequireNamed(File);
	}

	void SetSecretsFolder(const std::string& Folder)
	{
		const std::scoped_lock<std::mutex> Lock(GKeyMutex);
		KeyFolder() = Folder;
		HeldSecrets().Forget(HeldKey);
	}

	bool HasSecretsKey()
	{
		const std::scoped_lock<std::mutex> Lock(GKeyMutex);
		try
		{ // a key of this process alone counts once something was sealed with it
			if (!KeyFolder().empty())
			{
				static_cast<void>(HeldSecrets().Get(HeldKey, []
				{ return KeyFromFile(std::filesystem::path(KeyFolder()) / "secrets.key", false); }));
			}
		}
		catch (const FError&)
		{ // no file, or one that holds no key
			return false;
		}
		return HeldSecrets().Has(HeldKey);
	}

	// The purpose is sealed in with the text (as associated data): what was sealed for one opens for no other. The key itself
	// never gets into the database, a message or a log, only its file's path does.
	std::string SealSecret(std::string_view Purpose, std::string_view Text)
	{
		return SealWith(Key(true), Purpose, Text);
	}

	std::string OpenSecret(std::string_view Purpose, std::string_view Sealed)
	{
		if (!IsSealed(Sealed)) // which has nothing to do with any key: none is looked for
		{
			throw FError(NotOurs());
		}
		return OpenWith(Key(false), Purpose, Sealed);
	}

	bool IsSealed(std::string_view Text) noexcept
	{
		return Text.starts_with(Mark);
	}

	// OpenSSL reads 32 bytes of the key, however many there are: so a shorter one is refused.
	std::string SealWith(const std::string& Key, std::string_view Purpose, std::string_view Text)
	{
		const std::string Nonce = Crypto::RandomBytes(NonceBytes);
		std::string Out;
		std::string Tag(TagBytes, '\0');
		if (Key.size() != KeyBytes || !Run(true, Key, Purpose, Nonce, Text, Out, Tag)) // untested (without "Key.size()"): every key there is has 32 bytes
		{
			throw FError("OpenSSL could not seal a secret"); // untested: OpenSSL without its best known cipher
		}
		return std::string(Mark) + Crypto::ToBase64(Nonce + Out + Tag, Crypto::EBase64::Standard);
	}

	std::string OpenWith(const std::string& Key, std::string_view Purpose, std::string_view Sealed)
	{
		std::string Whole;
		std::string Out;
		if (Key.size() == KeyBytes && IsSealed(Sealed) && Crypto::FromBase64(Sealed.substr(Mark.size()), Crypto::EBase64::Standard, Whole) && Whole.size() >= NonceBytes + TagBytes) // untested (without "Key.size()"): every key there is has 32 bytes
		{
			const std::string_view All = Whole;
			std::string Tag(All.substr(All.size() - TagBytes));
			if (Run(false, Key, Purpose, All.substr(0, NonceBytes), All.substr(NonceBytes, All.size() - NonceBytes - TagBytes), Out, Tag))
			{
				return Out;
			}
		}
		throw FError(NotOurs());
	}

	// A key is made of the one in the file for each purpose first, so that the one that seals is never used on a text.
	std::string NameByKey(std::string_view Purpose, std::string_view Text)
	{
		return Crypto::Sealed(Crypto::SealBytes(Key(true), "name by key: " + std::string(Purpose)), Text);
	}

} // namespace Strata::Core
