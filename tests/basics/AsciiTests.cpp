// Of what kind a letter is, and small and capital ones (Strata/sdk/SdkLetters.h): every byte a text can hold.
#include "Harness.h"
#include "Strata/Sdk.h"

#include <cctype>
#include <climits>
#include <string>

using namespace Strata;

namespace
{
	// Every byte that `Ours` and the C library, which knows ASCII alone as no language is set, do not see alike.
	std::string SeenOtherwise(bool (&Ours)(char), int (&Theirs)(int))
	{
		std::string Out;
		for (int Byte = 0; Byte <= UCHAR_MAX; ++Byte)
		{
			Out += Ours(NumberCutTo<char>(Byte)) == (Theirs(Byte) != 0) ? "" : std::to_string(Byte) + " ";
		}
		return Out;
	}
	int IsSmallHexDigitOfC(int Byte) noexcept
	{
		return std::isxdigit(Byte) != 0 && std::isupper(Byte) == 0 ? 1 : 0;
	}
	std::string EveryByte()
	{
		std::string Out;
		for (int Byte = 0; Byte <= UCHAR_MAX; ++Byte)
		{
			Out += NumberCutTo<char>(Byte);
		}
		return Out;
	}

	void BasicsAsciiTestsEach()
	{
		Run("ascii: each byte is of the kinds the C library gives it, and none beyond ASCII is of any", []
		{
			CHECK_EQ(SeenOtherwise(Ascii::IsDigit, std::isdigit), "");
			CHECK_EQ(SeenOtherwise(Ascii::IsSmallLetter, std::islower), "");
			CHECK_EQ(SeenOtherwise(Ascii::IsCapitalLetter, std::isupper), "");
			CHECK_EQ(SeenOtherwise(Ascii::IsLetter, std::isalpha), "");
			CHECK_EQ(SeenOtherwise(Ascii::IsLetterOrDigit, std::isalnum), "");
			CHECK_EQ(SeenOtherwise(Ascii::IsHexDigit, std::isxdigit), "");
			CHECK_EQ(SeenOtherwise(Ascii::IsSmallHexDigit, IsSmallHexDigitOfC), "");
			CHECK_EQ(SeenOtherwise(Ascii::IsSpace, std::isspace), "");
			CHECK_EQ(SeenOtherwise(Ascii::IsControl, std::iscntrl), "");
		});

		Run("ascii: a text in small or capital letters changes A to Z alone, and no byte of another letter", []
		{
			std::string Small;
			std::string Capital;
			for (int Byte = 0; Byte <= UCHAR_MAX; ++Byte)
			{
				Small += NumberCutTo<char>(std::tolower(Byte));
				Capital += NumberCutTo<char>(std::toupper(Byte));
			}
			CHECK_EQ(Ascii::Lower(EveryByte()), Small);
			CHECK_EQ(Ascii::Upper(EveryByte()), Capital);
			CHECK_EQ(Ascii::Lower("Stra\xC3\x9F"
			                      "E \xC3\x89"),
			         "stra\xC3\x9F"
			         "e \xC3\x89");
			CHECK_EQ(Ascii::Lower(""), "");
		});

		Run("ascii: a text of letters, digits and some signs has nothing else in it, wherever that would stand", []
		{
			CHECK(Ascii::AreLettersDigitsOr("aZ09", ""));
			CHECK(Ascii::AreLettersDigitsOr("a.example-1", "-."));
			CHECK(Ascii::AreLettersDigitsOr("", ""));
			CHECK(!Ascii::AreLettersDigitsOr("a.example", "-"));
			CHECK(!Ascii::AreLettersDigitsOr(" a", "-."));
			CHECK(!Ascii::AreLettersDigitsOr("a\n", "-."));
			CHECK(!Ascii::AreLettersDigitsOr(std::string_view("a\0b", 3), "-."));
			CHECK(!Ascii::AreLettersDigitsOr("caf\xC3\xA9", "-."));
		});

		Run("ascii: a text in letters of another type has as many, each with the number it had", []
		{
			const std::u8string Other = InLettersOf<char8_t>(EveryByte());
			CHECK_EQ(Other.size(), EveryByte().size());
			CHECK_EQ(static_cast<int>(Other.back()), UCHAR_MAX);
			CHECK_EQ(InLettersOf<char>(Other), EveryByte());
			CHECK(InLettersOf<wchar_t>(std::string("a.example")) == L"a.example");
		});
	}
} // namespace

extern const FArea BasicsAsciiTests;
constinit const FArea BasicsAsciiTests("ascii", {}, BasicsAsciiTestsEach);
