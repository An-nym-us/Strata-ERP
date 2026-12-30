// Which library files may be loaded as apps: those the server's operator named with the SHA-256 of their bytes (`strata apps
// allow` writes the list), so that a file is not code by lying in an apps folder (465).
#pragma once

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <string_view>

namespace Strata::Core
{

	// A list is not read past this many bytes: thousands of libraries fit, and a file put in its place does not fill the memory.
	inline constexpr size_t MostAllowedListBytes = size_t{1024} * 1024;

	class FAllowedLibraries
	{
	public:
		// Reads a list as its file keeps it, and as sha256sum writes one: on each line the 64 hex digits of a SHA-256, a space,
		// a space or a star, and a file's name. A folder before the name is left out, so a release's strata.sha256 is such a
		// list. Lines that are empty or begin with # say nothing. Throws FError, with the line's number, for a line that is
		// none of these, and for a text of more than MostAllowedListBytes.
		explicit FAllowedLibraries(std::string_view Text);
		FAllowedLibraries() noexcept(false) = default; // nothing is allowed

		// Allows a file of this name ("sale.dll") whose bytes have this SHA-256, 64 hex digits.
		void Allow(const std::string& File, const std::string& Sha256Hex);
		// Why a file of this name with these bytes is not loaded; "" when the list allows it.
		[[nodiscard]] std::string WhyRefused(const std::string& File, std::string_view Bytes) const;
		// The list as a file keeps it: a line for each library, in the order of their names.
		[[nodiscard]] std::string AsText() const;
		// The SHA-256 of what is allowed, by the file's name.
		[[nodiscard]] const std::map<std::string, std::set<std::string>>& HashesByFile() const noexcept
		{
			return HashesOf;
		}

	private:
		std::map<std::string, std::set<std::string>> HashesOf{};
	};

	// The text of the list a file holds, a byte more than a list may have at the most. Throws FError when the file cannot be read.
	std::string TextOfAllowedList(const std::string& ListFile);
	// The list a file holds. Throws FError when the file cannot be read, and as reading its text does.
	FAllowedLibraries ReadAllowedLibraries(const std::string& ListFile);

} // namespace Strata::Core
