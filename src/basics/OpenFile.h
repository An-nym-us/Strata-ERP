// A file opened through the C library, which closes by itself: for what reads and writes pieces of large files, and for what
// has to be on the disk itself before somebody relies on it.
#pragma once

#include "basics/Text.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace Strata::Core
{

	using FOpenFile = std::unique_ptr<std::FILE, int (*)(std::FILE*)>;

	// Whether Windows takes this name for a device (con, nul, com1 and the like; before Windows 11 also with a dot after) and not
	// for a file or folder: Windows itself is asked, since what it reserves has changed between its versions. Never so
	// elsewhere.
	bool IsDeviceName(const std::filesystem::path& Path);

	// A folder in which files are kept in folders of their own, written so that Windows opens what lies below it however long the
	// whole path is: without that it takes 259 letters, and a file's name in the store takes 105 of them. As it was given where it
	// is short enough, and elsewhere than on Windows.
	std::filesystem::path OfAnyLength(const std::filesystem::path& Folder);

	// Opened as fopen() does it, under any name the system takes; none when it cannot be.
	inline FOpenFile OpenFile(const std::filesystem::path& Path, const char* Mode)
	{
#ifdef _WIN32
		std::FILE* Opened = nullptr;
		_wfopen_s(&Opened, Path.c_str(), InLettersOf<wchar_t>(std::string_view(Mode)).c_str());
		return {Opened, &std::fclose};
#else
		return FOpenFile(std::fopen(Path.c_str(), Mode), &std::fclose);
#endif
	}

	// Everything written is on the disk itself, not on its way there.
	bool OnDisk(std::FILE* File) noexcept;
	// A file just made or renamed is in its folder on the disk itself too: on Linux the folder's entry is written apart from
	// the file.
	bool NamedOnDisk(const std::filesystem::path& Folder) noexcept;
	// Copies a file, in place of one that is there: its new name only ever leads to all of it, also after a power cut. Throws
	// when it cannot.
	void CopyToDisk(const std::filesystem::path& From, const std::filesystem::path& To);
	// Whether a name is one that CopyToDisk writes under until the copy is whole: a server that stopped by then leaves it. It
	// was once the file's own name with ".new" after it, too.
	bool IsHalfCopy(std::string_view Name);

	// Goes to a byte of it, past 4 GB as well. This and the next two go to the system itself, past what the C library would
	// keep of the file: a file is read and written with these alone, or with the C library's functions alone.
	bool GoTo(std::FILE* File, uint64_t At) noexcept;
	// Writes all of it; false when the system did not take it, as on a full disk.
	bool WriteBytes(std::FILE* File, std::string_view Bytes) noexcept;
	// Reads until `Into` is full or the file ends, and gives how much that was; none when it could not be read.
	std::optional<size_t> ReadBytes(std::FILE* File, TListView<char> Into);

} // namespace Strata::Core
