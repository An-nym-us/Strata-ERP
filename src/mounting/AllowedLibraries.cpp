// The list of library files that may be loaded as apps, read and written as text (AllowedLibraries.h).
#include "mounting/AllowedLibraries.h"
#include "basics/Crypto.h"
#include "basics/Text.h"
#include "basics/Values.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <ios>
#include <string>
#include <string_view>

namespace Strata::Core
{

	// review: the list decides which code the server runs. A line counts only in the one form; is anything read as allowed that
	// its writer did not mean? (fuzzed: tests/fuzz/FuzzAllowedLibraries.cpp)
	FAllowedLibraries::FAllowedLibraries(std::string_view Text)
	{
		if (Text.size() > MostAllowedListBytes)
		{
			throw FError("the list of allowed libraries is longer than a list of them can be");
		}
		constexpr size_t HashLetters = 64;
		int Number = 0;
		for (size_t At = 0; At < Text.size();)
		{
			const size_t End = std::min(Text.find('\n', At), Text.size());
			const std::string_view Line = Trimmed(Text.substr(At, End - At));
			At = End + 1;
			++Number;
			if (Line.empty() || Line.front() == '#')
			{
				continue;
			}
			const std::string_view Hash = Line.substr(0, HashLetters);
			const std::string_view Named = Line.substr(std::min(Line.size(), HashLetters + 2));
			const bool bHash = std::ranges::all_of(Hash, Ascii::IsHexDigit);
			const std::string_view Between = Line.substr(std::min(Line.size(), HashLetters), 2);
			const bool bBetween = Between == "  " || Between == " *";
			const std::string_view File = Named.substr(Named.find_last_of("/\\") + 1); // without a folder: all of it
			if (!bHash || !bBetween || File.empty())
			{
				throw FError("line " + std::to_string(Number) + " of the list of allowed libraries is not the 64 hex digits of a SHA-256, two spaces and a file's name");
			}
			Allow(std::string(File), std::string(Hash));
		}
	}

	void FAllowedLibraries::Allow(const std::string& File, const std::string& Sha256Hex)
	{
		const bool bPlain = std::ranges::none_of(File, [](char Letter) noexcept
		{ return Ascii::IsControl(Letter) || Letter == '/' || Letter == '\\'; });
		if (!bPlain || File.empty() || Trimmed(File) != File)
		{ // written into a list, it would be read as another name, or as more than one line
			throw FError("a library's name on the list of allowed ones has no control characters, no slashes and no blanks at its ends");
		}
		HashesOf[File].insert(Lower(Sha256Hex));
	}

	std::string FAllowedLibraries::WhyRefused(const std::string& File, std::string_view Bytes) const
	{
		const auto Found = HashesOf.find(File);
		if (Found == HashesOf.end())
		{
			return "it is not on the list of libraries this server may load";
		}
		if (!Found->second.contains(Crypto::Sha256Hex(Bytes)))
		{
			return "its bytes are not the ones this server may load: the file changed since it was listed";
		}
		return {};
	}

	std::string FAllowedLibraries::AsText() const
	{
		std::string Text = "# The libraries this Strata server may load as apps, each with the SHA-256 of its bytes. `strata apps allow` writes this\n"
						   "# file; only whoever runs the server's computer should be able to change it, never the server's own account.\n";
		for (const auto& [File, Hashes] : HashesOf)
		{
			for (const std::string& Hash : Hashes)
			{
				Text.append(Hash).append("  ").append(File).append("\n");
			}
		}
		return Text;
	}

	std::string TextOfAllowedList(const std::string& ListFile)
	{
		std::ifstream In(PathFrom(ListFile), std::ios::binary);
		if (!In)
		{
			throw FError("there is no list of the libraries this server may load");
		}
		std::string Text(MostAllowedListBytes + 1, '\0'); // one more than a list may have, so that a longer one is seen
		In.read(Text.data(), NumberAs<std::streamsize>(Text.size()));
		Text.resize(NumberAs<size_t>(In.gcount()));
		return Text;
	}

	FAllowedLibraries ReadAllowedLibraries(const std::string& ListFile)
	{
		return FAllowedLibraries(TextOfAllowedList(ListFile));
	}

} // namespace Strata::Core
