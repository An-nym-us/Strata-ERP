// The library file of an app, as the system loads it, and what the file says of itself before any of its code runs.
#pragma once

#include "models/Definitions.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace Strata::Core
{

	// A library larger than this is refused unread: each is read whole before it is loaded, and none of an app comes near it.
	inline constexpr uint64_t MostLibraryBytes = uint64_t{64} * 1024 * 1024;

	// A library's file: first held, so that what is asked of it before any of its code runs (is it allowed, how was it built)
	// is asked of the very bytes that are then loaded (465); then loaded. A loaded one goes again with this object, unless it is kept.
	class FLibraryFile
	{
	public:
		FLibraryFile() = default; // none
		FLibraryFile(FLibraryFile&& Other) noexcept
			: Handle(std::exchange(Other.Handle, nullptr)), File(std::exchange(Other.File, nullptr)), Content(std::move(Other.Content)), Name(std::move(Other.Name))
		{
		}
		FLibraryFile& operator=(FLibraryFile&& Other) noexcept
		{
			std::swap(Handle, Other.Handle);
			std::swap(File, Other.File);
			std::swap(Content, Other.Content);
			std::swap(Name, Other.Name);
			return *this;
		}
		~FLibraryFile();
		FLibraryFile(const FLibraryFile&) = delete;
		FLibraryFile& operator=(const FLibraryFile&) = delete;

		// Opens a file and reads it whole; says why when that cannot be. On Windows nobody can write to the file, put another in
		// its place or take it away from here until it is loaded or let go; on Linux the bytes read are the ones loaded, whatever
		// becomes of the file.
		bool Hold(const std::string& Path, std::string& ErrorText);
		// The bytes of the file that is held; none when none is.
		[[nodiscard]] std::string_view Bytes() const noexcept
		{
			return Content;
		}
		// Loads the file that is held; says why when the system does not.
		bool Load(std::string& ErrorText);
		// Lets go of the file and its bytes: a library loaded from it stays as it is.
		void LetGoOfFile() noexcept;
		// It stays loaded until the program ends: its code and its texts are in use.
		void KeepLoaded() noexcept
		{
			Handle = nullptr;
		}
		// The function every app has; null in a library that is no app.
		[[nodiscard]] st_entry_fn Entry() const noexcept;

	private:
		// Lets go of the file, says that it could not be loaded and why; false.
		bool Refuse(std::string& ErrorText, const std::string& Why);
#ifdef _WIN32
		// Reads the open file whole; says why when that cannot be.
		bool ReadHeld(std::string& ErrorText);
#endif

		void* Handle = nullptr; // the library that is loaded
		void* File = nullptr;   // Windows: the open file, which nobody else may write to or take away meanwhile; Linux: the number of the memory file it was loaded from
		std::string Content{};  // the held file's bytes
		std::string Name{};     // Windows: its whole path, as the system itself names the open file; Linux: its file's name
	};

	// The protections this program was built with and the library was not, read from its bytes: "" for
	// none, and for bytes that are no library, which loading them says better.
	std::string WeakerThanHost(std::string_view Bytes);
#ifdef _WIN32
	// Whether a file's whole path, as the system gives it for the open file, is on a disk of this computer.
	constexpr bool IsOnOwnDisk(std::wstring_view Whole) noexcept
	{
		return Whole.starts_with(L"\\\\?\\") && Whole.find(L":\\") == 5;
	}
#endif
	// Called first in main(): a library this program or one it uses asks for by its bare name is looked for beside the program and
	// in the system's folder, not in the folder it is started from or those PATH names, where others may put one (466). What the
	// program itself is linked with is found the same way (/DEPENDENTLOADFLAG, strata_target_flags). Nothing to do on Linux.
	void LoadLibrariesFromOwnFolders() noexcept;
	// Whether a library's file is there no more.
	bool IsGone(const std::string& Path);
	// The files in a folder that end as a library does (.dll, .so), by their paths, in order. `FileError` says why the folder
	// could not be looked through.
	std::vector<std::string> LibraryFilesIn(const std::string& FolderPath, std::error_code& FileError);

} // namespace Strata::Core
