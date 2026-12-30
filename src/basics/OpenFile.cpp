// Files that are on the disk itself, and names that are a device's on Windows. See OpenFile.h.
#include "basics/OpenFile.h"
#include "Strata/Sdk.h"
#include "basics/Crypto.h"

#ifdef _WIN32
#	define WIN32_LEAN_AND_MEAN
#	include "basics/WindowsNames.h"
#	include <corecrt_io.h>
#else
#	include <cerrno>
#	include <fcntl.h>
#	include <unistd.h>
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <stdio.h>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace Strata::Core
{

	static constexpr const char* HalfCopy = ".new"; // after the name of a copy that is not whole yet

	// The most the system is asked for at once: Windows takes a number of 32 bits.
	static constexpr size_t MostAtOnce = size_t{1} << 30U;

	bool GoTo(std::FILE* File, uint64_t At) noexcept
	{
#ifdef _WIN32
		return _lseeki64(_fileno(File), NumberCutTo<int64_t>(At), SEEK_SET) >= 0;
#else
		return lseek(fileno(File), NumberCutTo<off_t>(At), SEEK_SET) >= 0;
#endif
	}

	bool WriteBytes(std::FILE* File, std::string_view Bytes) noexcept
	{
		while (!Bytes.empty())
		{
#ifdef _WIN32
			const int Done = _write(_fileno(File), Bytes.data(), NumberCutTo<unsigned>(std::min(Bytes.size(), MostAtOnce)));
#else
			const ssize_t Done = write(fileno(File), Bytes.data(), std::min(Bytes.size(), MostAtOnce));
			if (Done < 0 && errno == EINTR)
			{
				continue; // untested: a signal just then
			}
#endif
			if (Done <= 0)
			{
				return false; // untested: a full disk, or one that fails
			}
			Bytes.remove_prefix(NumberCutTo<size_t>(Done)); // untested (all of it): a system that took a part alone
		}
		return true;
	}

	std::optional<size_t> ReadBytes(std::FILE* File, TListView<char> Into)
	{
		size_t Read = 0;
		while (Read < Into.size())
		{
			const TListView<char> Left = Into.subspan(Read);
#ifdef _WIN32
			const int Done = _read(_fileno(File), Left.data(), NumberAs<unsigned>(std::min(Left.size(), MostAtOnce)));
#else
			const ssize_t Done = read(fileno(File), Left.data(), std::min(Left.size(), MostAtOnce));
			if (Done < 0 && errno == EINTR)
			{
				continue; // untested: a signal just then
			}
#endif
			if (Done < 0)
			{
				return std::nullopt; // untested: a disk that fails, or a share that is gone in the middle of it
			}
			if (Done == 0)
			{
				break;
			}
			Read += NumberAs<size_t>(Done);
		}
		return Read;
	}

	bool OnDisk(std::FILE* File) noexcept
	{
#ifdef _WIN32
		return std::fflush(File) == 0 && _commit(_fileno(File)) == 0; // untested: only a power cut shows what was not on the disk yet
#else
		return std::fflush(File) == 0 && fsync(fileno(File)) == 0;
#endif
	}

	bool NamedOnDisk([[maybe_unused]] const std::filesystem::path& Folder) noexcept
	{
#ifdef _WIN32
		return true; // the file system writes a new name with the file
#else
		const int Opened = open(Folder.empty() ? "." : Folder.c_str(), O_RDONLY | O_DIRECTORY); // untested: Linux only
		const bool bDone = Opened >= 0 && fsync(Opened) == 0;                                   // untested: Linux only
		if (Opened >= 0)                                                                        // untested: Linux only
		{
			close(Opened); // untested: Linux only
		}
		return bDone; // untested: Linux only
#endif
	}

	bool IsHalfCopy(std::string_view Name)
	{
		const std::string_view Start = Name.substr(0, Name.find('.'));
		return Name.substr(Start.size()) == HalfCopy && (Start.size() == 16 || Start.size() == 64) && Start.find_first_not_of("0123456789abcdef") == std::string_view::npos;
	}

	void CopyToDisk(const std::filesystem::path& From, const std::filesystem::path& To)
	{
		// A name of its own: two servers may copy the same file at once, and neither renames what the other has half written.
		const std::filesystem::path Beside = To.parent_path() / (Crypto::Hex(Crypto::RandomBytes(8)) + HalfCopy);
		const auto Size = std::filesystem::file_size(From); // somebody may be adding to it: then there is more
		std::error_code Problem;
		std::filesystem::copy_file(From, Beside, Problem);
		const bool bWhole = [&]
		{
			const FOpenFile Written = OpenFile(Beside, "r+b");
			return Written && OnDisk(Written.get()) && std::filesystem::file_size(Beside) >= Size; // untested (without the size): a share that loses some of it
		}();
		if (Problem || !bWhole) // untested: a disk that is full, or gone halfway
		{
			std::error_code Ignored;                                                                                                                   // untested: as above
			std::filesystem::remove(Beside, Ignored);                                                                                                  // untested: as above
			throw std::filesystem::filesystem_error("the copy is not on the disk", To, Problem ? Problem : std::make_error_code(std::errc::io_error)); // untested: as above
		}
		std::filesystem::rename(Beside, To);
		if (!NamedOnDisk(To.parent_path())) // untested: as OnDisk
		{
			throw std::filesystem::filesystem_error("the copy is not on the disk", To, std::make_error_code(std::errc::io_error)); // untested: as OnDisk
		}
	}

	std::filesystem::path OfAnyLength(const std::filesystem::path& Folder)
	{
#ifdef _WIN32
		constexpr size_t MostBelow = 110; // a place, two letters, a key, and what stands between them
		const std::wstring Whole = std::filesystem::absolute(Folder).native();
		if (Whole.size() + MostBelow >= MAX_PATH && !Whole.starts_with(L"\\\\?\\") && !Whole.starts_with(L"\\\\.\\")) // untested (>= as >): a letter sooner or later, either opens
		{
			return Whole.starts_with(L"\\\\") ? L"\\\\?\\UNC" + Whole.substr(1) : L"\\\\?\\" + Whole; // untested (the first): a folder another computer shares
		}
#endif
		return Folder;
	}

	bool IsDeviceName(const std::filesystem::path& Path)
	{
#ifdef _WIN32
		// A device's full name is \\.\ and the device, wherever the name stood ("C:\data\con" is "\\.\con").
		const DWORD Needed = GetFullPathNameW(Path.c_str(), 0, nullptr, nullptr);
		if (Needed == 0)
		{
			return false; // untested: a name Windows cannot make whole is refused when it is opened
		}
		std::vector<wchar_t> Full(Needed);
		const DWORD Written = GetFullPathNameW(Path.c_str(), Needed, Full.data(), nullptr);
		return Written > 0 && Written < Needed && std::wstring_view(Full.data(), Written).starts_with(L"\\\\.\\");
#else
		(void)Path;
		return false;
#endif
	}

} // namespace Strata::Core
