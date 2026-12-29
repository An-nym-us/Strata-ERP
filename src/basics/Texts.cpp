// The texts of the apps in other languages: reading .po files, and the text kept for a language,
// a namespace and a key.
#include "basics/Texts.h"
#include "Strata/Sdk.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Text.h"

#include <Strata/Host.h>

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// ---- .po files: one language's texts ------------------------------------------

		// What a letter behind a backslash stands for: the end of a line, a tab, a return, or itself.
		constexpr char Unescaped(char Letter) noexcept
		{
			switch (Letter)
			{
				case 'n':
					return '\n';
				case 't':
					return '\t';
				case 'r':
					return '\r';
				default:
					return Letter;
			}
		}

		// What a line holds between its first and last quote.
		std::string PoString(std::string_view Line)
		{
			const size_t First = Line.find('"');
			const size_t Last = Line.rfind('"');
			std::string Out;
			if (First == std::string_view::npos || Last <= First)
			{
				return Out;
			}
			for (size_t At = First + 1; At < Last; ++At)
			{
				char Character = Line.at(At);
				if (Character == '\\' && At + 1 < Last)
				{
					Character = Unescaped(Line.at(++At));
				}
				Out += Character;
			}
			return Out;
		}

		// Reads a .po file, line by line: an entry is whole when the next one starts, or at the end.
		class FPoReader
		{
			std::vector<FPoEntry> Entries{};
			FPoEntry Entry{};
			std::string* Into = nullptr; // what a line of only a quoted text goes on with
			bool bHasText = false;

			void Finish()
			{
				Entries.push_back(std::move(Entry)); // without a text at the end of a file cut short: AddTexts leaves it out
				Entry = FPoEntry{};
				Into = nullptr;
				bHasText = false;
			}
			// A context or a source starts: the entry before it is whole if it has its text.
			void Start(std::string& Part, std::string_view Line)
			{
				if (bHasText)
				{
					Finish();
				}
				Part = PoString(Line);
				Into = &Part;
			}
			void Read(std::string_view Line)
			{
				if (Line.starts_with("msgctxt"))
				{
					Start(Entry.Context, Line);
				}
				else if (Line.starts_with("msgid_plural"))
				{
					Into = nullptr;
				}
				else if (Line.starts_with("msgid"))
				{
					Start(Entry.Source, Line);
				}
				else if (Line.starts_with("msgstr"))
				{
					Entry.Text = PoString(Line);
					Into = &Entry.Text;
					bHasText = true;
				}
				else if (Line.starts_with('"') && (Into != nullptr))
				{
					*Into += PoString(Line);
				}
			}

		public:
			std::vector<FPoEntry> ReadAll(std::string_view Bytes)
			{
				if (Bytes.starts_with("\xEF\xBB\xBF"))
				{
					Bytes.remove_prefix(3);
				}
				for (size_t At = 0; At <= Bytes.size();)
				{
					const size_t End = std::min(Bytes.find('\n', At), Bytes.size());
					Read(Trimmed(Bytes.substr(At, End - At)));
					At = End + 1;
				}
				Finish();
				return std::move(Entries);
			}
		};
	} // namespace

	std::vector<FPoEntry> ReadPoEntries(std::string_view Bytes)
	{
		return FPoReader().ReadAll(Bytes);
	}

	thread_local FLanguageName GLang; // no constinit: Visual Studio 2022 refuses it for a thread's own object with a constructor

	void SetLanguage(std::string_view Name)
	{
		GLang.Set(IsLanguageName(Name) ? Name : std::string_view());
	}

	void FTranslations::Add(const std::string& Lang, std::string_view PoText)
	{
		std::unique_lock<std::shared_mutex> const Lock(Mutex);
		auto& Table = Tables[Lang];
		for (FPoEntry& Entry : ReadPoEntries(PoText))
		{
			if (!Entry.Context.empty() && !Entry.Text.empty())
			{
				Table[Entry.Context] = {.Source = std::move(Entry.Source), .Text = &Given.emplace_back(std::move(Entry.Text))};
			}
		}
	}

	// review: the only shape of a language's name that reaches the lookup below and ICU: at most 13 letters and digits
	bool IsLanguageName(std::string_view Name)
	{
		for (size_t Parts = 1; Parts <= 3; ++Parts)
		{
			const std::string_view Part = Name.substr(0, Name.find('_'));
			if (Part.size() < 2 || !(Parts == 1 ? Part.size() <= 3 && std::ranges::all_of(Part, Ascii::IsSmallLetter) : Part.size() <= 4 && std::ranges::all_of(Part, Ascii::IsLetterOrDigit)))
			{
				return false;
			}
			if (Part.size() == Name.size())
			{
				return true;
			}
			Name.remove_prefix(Part.size() + 1);
		}
		return false;
	}

	const std::string* FTranslations::Find(std::string_view Lang, std::string_view Namespace, std::string_view Key, std::string_view Source) const
	{
		std::string Name(Namespace);
		Name += ',';
		Name += Key;
		std::shared_lock<std::shared_mutex> const Lock(Mutex);
		for (std::string Try(Lang); !Try.empty();)
		{
			const auto Table = Tables.find(Try);
			if (Table != Tables.end())
			{
				const auto Found = Table->second.find(Name);
				if (Found != Table->second.end() && Found->second.Source == Source)
				{
					return Found->second.Text;
				}
			}
			const size_t Cut = Try.rfind('_');
			Try.resize(Cut == std::string::npos ? 0 : Cut); // fr_BE falls back to fr
		}
		return nullptr;
	}

	std::vector<std::string> FTranslations::Languages() const
	{
		std::shared_lock<std::shared_mutex> const Lock(Mutex);
		std::vector<std::string> Out;
		Out.reserve(Tables.size());
		for (const auto& Table : Tables)
		{
			Out.push_back(Table.first);
		}
		std::ranges::stable_sort(Out);
		return Out;
	}

	FTranslations& Translations()
	{
		static TKeptToTheEnd<FTranslations> const Every;
		return *Every; // texts
	}

	const std::string* TextFor(std::string_view Lang, std::string_view Namespace, std::string_view Key, std::string_view Source)
	{
		return Translations().Find(Lang, Namespace, Key, Source);
	}
} // namespace Strata::Core

namespace Strata::Host
{

	std::string Translate(const std::string& Lang, const std::string& Namespace, const std::string& Key, const std::string& Source)
	{
		const std::string* Text = Core::TextFor(Lang, Namespace, Key, Source);
		return (Text != nullptr) ? *Text : Source;
	}

	std::vector<std::string> Languages()
	{
		return Core::Translations().Languages();
	}

} // namespace Strata::Host
