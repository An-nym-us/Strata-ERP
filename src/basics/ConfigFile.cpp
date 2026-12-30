// Reading a settings file, line by line.
#include "Strata/Sdk.h"
#include "basics/ConfigFile.h"

#include "basics/Text.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		class FConfigReader
		{
		public:
			void Read(std::string_view Line)
			{
				++Number;
				const std::string_view Words = Trimmed(Line);
				if (Words.empty() || Words.front() == '#' || Words.front() == ';')
				{
					return;
				}
				if (Line.front() == ' ' || Line.front() == '\t')
				{
					GoOn(Words);
				}
				else if (Words.front() == '[' && Words.back() == ']')
				{
					Section = std::string(Words.substr(1, Words.size() - 2));
				}
				else
				{
					Add(Words);
				}
			}
			std::vector<FConfigEntry> Entries{};

		private:
			int Number = 0;
			std::string Section{};

			[[noreturn]] void Refuse(const std::string& Why) const
			{
				throw FError("line " + std::to_string(Number) + ": " + Why);
			}
			// An indented line: it belongs to the list above it, which ended with a comma.
			void GoOn(std::string_view Words)
			{
				if (Section != "options" && !Section.empty())
				{
					return;
				}
				if (Entries.empty() || !Entries.back().Value.ends_with(','))
				{
					Refuse("it starts with a space, as only a list does that goes on after a comma");
				}
				Entries.back().Value += Words;
			}
			void Add(std::string_view Words)
			{
				if (Section.empty())
				{
					Refuse("[options] is missing above it");
				}
				if (Section != "options")
				{
					return;
				}
				const size_t At = Words.find_first_of("=:");
				if (At == std::string_view::npos || At == 0)
				{
					Refuse("it has to be `name = value`");
				}
				FConfigEntry Entry{.Name = Ascii::Lower(Trimmed(Words.substr(0, At))), .Value = std::string(Trimmed(Words.substr(At + 1))), .Line = Number};
				if (const auto Same = std::ranges::find(Entries, Entry.Name, &FConfigEntry::Name); Same != Entries.end())
				{
					Refuse(Entry.Name + " is given already, in line " + std::to_string(Same->Line));
				}
				Entries.push_back(std::move(Entry));
			}
		};
	} // namespace

	std::string WithConfigValue(std::string_view Text, const std::string& Name, const std::string& Value)
	{
		const std::vector<FConfigEntry> Entries = ReadConfigText(Text);
		const auto Kept = std::ranges::find(Entries, Name, &FConfigEntry::Name);
		const bool bCrLf = Strata::HasPart(Text, "\r\n");
		const std::string Written = Name + " = " + Value + (bCrLf ? "\r\n" : "\n");
		std::string Out;
		bool bWritten = false;
		bool bGoesOn = false;
		for (int Line = 1; !Text.empty(); ++Line)
		{
			const std::string_view One = Text.substr(0, std::min(Text.find('\n'), Text.size() - 1) + 1);
			Text.remove_prefix(One.size());
			const bool bIndented = One.front() == ' ' || One.front() == '\t';
			bGoesOn = bGoesOn && bIndented; // the rest of a list goes with its beginning
			if (Kept != Entries.end() && Line == Kept->Line)
			{
				Out += Written;
				bWritten = bGoesOn = true;
			}
			else if (!bGoesOn)
			{
				Out += One;
			}
			if (Kept == Entries.end() && !bWritten && Trimmed(One) == "[options]")
			{
				Out += (Out.ends_with('\n') ? "" : "\n") + Written;
				bWritten = true;
			}
		}
		return bWritten ? Out : Out + (Out.empty() || Out.ends_with('\n') ? "" : "\n") + "[options]\n" + Written;
	}

	std::vector<FConfigEntry> ReadConfigText(std::string_view Text)
	{
		constexpr std::string_view ByteOrderMark = "\xEF\xBB\xBF"; // Windows' Notepad may put one first
		if (Text.starts_with(ByteOrderMark))
		{
			Text.remove_prefix(ByteOrderMark.size());
		}
		FConfigReader Reader;
		while (!Text.empty())
		{
			const size_t End = std::min(Text.find('\n'), Text.size());
			Reader.Read(Text.substr(0, End));
			Text.remove_prefix(std::min(End + 1, Text.size()));
		}
		return std::move(Reader.Entries);
	}

} // namespace Strata::Core
