// Reading text that came from outside: the rows of a CSV file, and whether a text is UTF-8 at all (basics/Text.h).
#include "basics/Text.h"
#include "Strata/Sdk.h"
#include "basics/UnicodeLibrary.h"

#include <Strata/sdk/SdkChecks.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// Takes a CSV text apart, character by character.
		class FCsvReader
		{
		public:
			using FRows = std::vector<std::vector<std::string>>;

			FCsvReader(std::string_view Text, char Between, bool bKeepEmptyLines) noexcept
				: Bytes(Text), Separator(Between), bEmptyLines(bKeepEmptyLines)
			{
			}
			FCsvReader(const FCsvReader&) = delete;
			FCsvReader& operator=(const FCsvReader&) = delete;
			FCsvReader(FCsvReader&&) = delete;
			FCsvReader& operator=(FCsvReader&&) = delete;
			~FCsvReader() = default;

			FRows Read(size_t Most)
			{
				size_t Count = 0; // values and lines so far
				for (size_t At = 0; At < Bytes.size() && Count <= Most; ++At)
				{
					const char Character = Bytes.at(At);
					Count += !bQuoted && (Character == Separator || Character == '\n') ? 1 : 0; // untested: room made ahead, and where to stop in a file far too long
					if (bQuoted)
					{
						TakeQuoted(At);
					}
					else
					{
						Take(Character);
					}
				}
				if (bAny)
				{
					EndRow();
				}
				return std::move(Rows);
			}

		private:
			// The character at `At` in a quoted value, or both of two quotes, which stand for one.
			void TakeQuoted(size_t& At)
			{
				if (Bytes.substr(At).starts_with("\"\""))
				{
					Cell += '"';
					++At;
				}
				else if (Bytes.at(At) == '"')
				{
					bQuoted = false;
				}
				else
				{
					Cell += Bytes.at(At);
				}
			}

			void Take(char Character)
			{
				if (Character == '"' && Cell.empty())
				{ // elsewhere it is a character like any other: 5" pipe
					bQuoted = bAny = true;
				}
				else if (Character == Separator)
				{
					Row.push_back(std::exchange(Cell, {}));
					bAny = true;
				}
				else if (Character == '\n')
				{
					EndRow();
				}
				else if (Character != '\r')
				{
					Cell += Character;
					bAny = true;
				}
			}

			void EndRow()
			{
				Row.push_back(std::exchange(Cell, {}));
				if (bAny)
				{
					Rows.push_back(std::move(Row));
				}
				else if (bEmptyLines)
				{
					Rows.emplace_back();
				}
				Row.clear();
				bAny = false;
			}

			const std::string_view Bytes;
			const char Separator;
			const bool bEmptyLines;
			FRows Rows{};
			std::vector<std::string> Row{};
			std::string Cell{};
			bool bQuoted = false; // inside a quoted value
			bool bAny = false;    // the line has something on it
		};

	} // namespace

	std::vector<std::vector<std::string>> ParseCsv(std::string_view Bytes, char Separator, bool bEmptyLines, size_t Most)
	{
		if (Bytes.starts_with("\xEF\xBB\xBF"))
		{
			Bytes.remove_prefix(3);
		}
		return FCsvReader(Bytes, Separator, bEmptyLines).Read(Most);
	}

	namespace
	{
		// How many bytes a UTF-8 character has that begins with this one; 0 when none begins so.
		size_t LengthByLead(unsigned char Lead) noexcept
		{
			if (Lead < 0x80)
			{
				return 1;
			}
			if ((Lead >> 5U) == 0x6)
			{
				return 2;
			}
			if ((Lead >> 4U) == 0xE)
			{
				return 3;
			}
			return (Lead >> 3U) == 0x1E ? 4 : 0;
		}
	} // namespace

	bool IsUtf8(std::string_view Text)
	{
		static constexpr std::array<uint32_t, 5> Least{{0, 0, 0x80, 0x800, 0x10000}}; // the smallest code each length may hold
		for (size_t At = 0; At < Text.size();)
		{
			const auto Lead = NumberCutTo<unsigned char>(Text.at(At));
			const size_t Size = LengthByLead(Lead);
			if (Size == 0 || At + Size > Text.size())
			{
				return false;
			}
			uint32_t Code = Size == 1 ? Lead : Lead & (0x7FU >> Size);
			for (size_t Index = 1; Index < Size; ++Index)
			{
				const auto Next = NumberCutTo<unsigned char>(Text.at(At + Index));
				if ((Next & 0xC0U) != 0x80)
				{
					return false;
				}
				Code = (Code << 6U) | (Next & 0x3FU);
			}
			if (Code < Least.at(Size) || Code > 0x10FFFF || (Code >= 0xD800 && Code <= 0xDFFF))
			{
				return false;
			}
			At += Size;
		}
		return true;
	}

	// review: by ICU, which puts one U+FFFD where a letter is cut short or a byte is none: the text comes from programs and
	// PostgreSQL, and goes where only UTF-8 is taken
	std::string WithValidUtf8(std::string_view Text)
	{
		if (Text.size() > static_cast<size_t>(INT32_MAX / 3)) // untested (always so): a text of 700 MB
		{
			Text = Text.substr(0, INT32_MAX / 3);
		}
		const TListView<const char> Given = Detail::ListOf(Text.data(), Text.size());
		const auto Length = NumberAs<int32_t>(Given.size());
		UErrorCode Trouble = U_ZERO_ERROR;
		int32_t Units = 0;
		u_strFromUTF8WithSub(nullptr, 0, &Units, Given.data(), Length, 0xFFFD, nullptr, &Trouble);
		std::vector<UChar> Wide(static_cast<size_t>(Units) + 1);
		Trouble = U_ZERO_ERROR;
		u_strFromUTF8WithSub(Wide.data(), Units + 1, nullptr, Given.data(), Length, 0xFFFD, nullptr, &Trouble);
		int32_t Bytes = 0;
		Trouble = U_ZERO_ERROR;
		u_strToUTF8(nullptr, 0, &Bytes, Wide.data(), Units, &Trouble);
		std::string Out(static_cast<size_t>(Bytes) + 1, '\0');
		Trouble = U_ZERO_ERROR;
		u_strToUTF8(Out.data(), Bytes + 1, nullptr, Wide.data(), Units, &Trouble);
		Out.resize(static_cast<size_t>(Bytes));
		return Out;
	}

} // namespace Strata::Core
