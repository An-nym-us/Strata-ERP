// Strata/SdkLetters.h
//
// Letters one at a time (part of Strata/Sdk.h): of what kind one is, small and capital, and a text in letters of another C++ type.
//
// Ascii knows the letters of ASCII and no others: every byte of a letter beyond them is of no kind and stays as it is, whatever the
// computer's language. So names that decide something (a host, a header, a file) are read alike everywhere. They take a `char` as a
// text holds it, where the C library's isalpha() wants the caller to make an unsigned one of it first.
//
//   std::ranges::all_of(Port, Ascii::IsDigit)       whether there are digits only
//   Ascii::AreLettersDigitsOr(Name, ".-_")          letters, digits and those three; an empty text has nothing else either
//   Ascii::Lower(Host) == "localhost"               a text with its capital letters made small
#pragma once

#include "SdkNumbers.h"

#include <algorithm>
#include <string>
#include <string_view>

namespace Strata
{

	// Whether a text, or a letter, stands anywhere in this one; the empty text stands in every one.
	constexpr bool HasPart(std::string_view Text, std::string_view Part) noexcept
	{
		return Text.find(Part) <= Text.size();
	}
	constexpr bool HasPart(std::string_view Text, char Letter) noexcept
	{
		return Text.find(Letter) < Text.size();
	}

	namespace Ascii
	{
		constexpr bool IsDigit(char Letter) noexcept
		{
			return Letter >= '0' && Letter <= '9';
		}
		constexpr bool IsSmallLetter(char Letter) noexcept
		{
			return Letter >= 'a' && Letter <= 'z';
		}
		constexpr bool IsCapitalLetter(char Letter) noexcept
		{
			return Letter >= 'A' && Letter <= 'Z';
		}
		constexpr bool IsLetter(char Letter) noexcept
		{
			return IsSmallLetter(Letter) || IsCapitalLetter(Letter);
		}
		constexpr bool IsLetterOrDigit(char Letter) noexcept
		{
			return IsLetter(Letter) || IsDigit(Letter);
		}
		// A capital letter made small; anything else stays as it is.
		constexpr char Small(char Letter) noexcept
		{
			return IsCapitalLetter(Letter) ? static_cast<char>(Letter - 'A' + 'a') : Letter;
		}
		// A small letter made a capital one; anything else stays as it is.
		constexpr char Capital(char Letter) noexcept
		{
			return IsSmallLetter(Letter) ? static_cast<char>(Letter - 'a' + 'A') : Letter;
		}
		// A hexadecimal digit as Strata writes them: 0 to 9 and a to f.
		constexpr bool IsSmallHexDigit(char Letter) noexcept
		{
			return IsDigit(Letter) || (Letter >= 'a' && Letter <= 'f');
		}
		// A hexadecimal digit with small or capital letters.
		constexpr bool IsHexDigit(char Letter) noexcept
		{
			return IsSmallHexDigit(Small(Letter));
		}
		// The space, the tab and what ends a line or a page.
		constexpr bool IsSpace(char Letter) noexcept
		{
			return Letter == ' ' || (Letter >= '\t' && Letter <= '\r');
		}
		// What is no sign at all but an order to a terminal or a printer: below the space, and DEL.
		constexpr bool IsControl(char Letter) noexcept
		{
			return (Letter >= '\0' && Letter < ' ') || Letter == '\x7F';
		}

		// Whether a text has nothing in it but letters, digits and the signs in `Others`; true of an empty one.
		constexpr bool AreLettersDigitsOr(std::string_view Text, std::string_view Others) noexcept
		{
			return std::ranges::all_of(Text, [Others](char Letter) noexcept
			{ return IsLetterOrDigit(Letter) || Strata::HasPart(Others, Letter); });
		}

		// A text with its letters A to Z made small; other letters stay.
		inline std::string Lower(std::string_view Text)
		{
			std::string Out(Text);
			std::ranges::transform(Out, Out.begin(), Small);
			return Out;
		}
		// A text with its letters a to z made capital ones; other letters stay.
		inline std::string Upper(std::string_view Text)
		{
			std::string Out(Text);
			std::ranges::transform(Out, Out.begin(), Capital);
			return Out;
		}
	} // namespace Ascii

	// The same text in letters of another C++ type, one for one: UTF-8 is char in Strata and char8_t in a path of the standard library, and
	// Windows wants wchar_t for names that are ASCII.
	template <typename TLetter, typename TText>
	std::basic_string<TLetter> InLettersOf(const TText& Text)
	{
		std::basic_string<TLetter> Same(Text.size(), TLetter{});
		std::ranges::transform(Text, Same.begin(), [](const auto Letter) noexcept
		{ return NumberCutTo<TLetter>(Letter); });
		return Same;
	}

} // namespace Strata
