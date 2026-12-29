// Small work on text that several parts share: cutting it up, reading a number, a path or a CSV file in it.
#pragma once

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkLetters.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace Strata::Core
{

	// The rows of a CSV text: values between `Separator`, quoted with "" where they need it. Lines with
	// nothing on them are left out, or with `bEmptyLines` kept as rows without values. It stops after
	// `Most` values and lines, so that a file made of nothing but commas does not take the memory.
	std::vector<std::vector<std::string>> ParseCsv(std::string_view Bytes, char Separator = ',', bool bEmptyLines = false, size_t Most = SIZE_MAX);
	// Whether a text is UTF-8 as JSON readers and PostgreSQL take it: no stray or overlong bytes, no
	// surrogates, nothing past U+10FFFF.
	bool IsUtf8(std::string_view Text);
	// The text with U+FFFD where a letter is cut short or a byte is no part of one, by ICU.
	std::string WithValidUtf8(std::string_view Text);
	// The start of a text, up to `Most` bytes, cut where a letter begins, never inside one: cut inside, the
	// bytes would no longer be UTF-8.
	inline std::string_view CutAtLetter(std::string_view Text, size_t Most)
	{
		size_t Length = (std::min)(Most, Text.size());
		while (Length > 0 && Length < Text.size() && (NumberCutTo<unsigned char>(Text.at(Length)) & 0xC0U) == 0x80)
		{
			--Length;
		}
		return Text.substr(0, Length);
	}
	// A text without the space before and after it.
	inline std::string_view Trimmed(std::string_view Text) noexcept
	{
		while (!Text.empty() && Ascii::IsSpace(Text.front()))
		{
			Text.remove_prefix(1);
		}
		while (!Text.empty() && Ascii::IsSpace(Text.back()))
		{
			Text.remove_suffix(1);
		}
		return Text;
	}
	// The pieces of a text between separators, without the spaces around them and without empty pieces: "a, b,,c" at
	// ',' is a, b, c; "C:\Program Files; x" at ';' keeps the space inside "Program Files".
	inline std::vector<std::string> Split(std::string_view Text, char SeparatorCharacter)
	{
		std::vector<std::string> Out;
		for (size_t At = 0; At <= Text.size();)
		{
			const size_t End = (std::min)(Text.find(SeparatorCharacter, At), Text.size());
			if (const std::string_view Piece = Trimmed(Text.substr(At, End - At)); !Piece.empty())
			{
				Out.emplace_back(Piece);
			}
			At = End + 1;
		}
		return Out;
	}
	// A whole number written in digits and nothing else ("42", "-7"); none for any other text.
	inline std::optional<int64_t> WholeNumber(std::string_view Text) noexcept
	{
		int64_t Number = 0;
		return ReadNumber(Text, Number).bWholeText ? std::optional(Number) : std::nullopt;
	}
	// The double nearest to a number written like -12.5e3: infinity past the largest there is, and nothing (0) nearer to
	// nothing than a double goes. std::from_chars says "out of range" of both alike and gives neither.
	inline double DecimalNumber(std::string_view Text)
	{
		double Number = 0;
		if (ReadNumber(Text, Number).Error == std::errc::result_out_of_range)
		{
			const std::string_view Digits = Text.substr(0, Text.find_first_of("eE"));
			const std::string_view Power = Digits.size() < Text.size() ? Text.substr(Digits.size() + 1) : std::string_view();
			const int64_t Furthest = Power.starts_with('-') ? -INT32_MAX : INT32_MAX; // of a power with more digits than fit
			// Bounded on both sides: a power near the largest whole number would run over in the sum below, and look like its opposite.
			const int64_t Tens = std::clamp<int64_t>(WholeNumber(Power.substr(Power.starts_with('+') ? 1 : 0)).value_or(Power.empty() ? 0 : Furthest), -INT32_MAX, INT32_MAX);
			const auto Point = NumberCutTo<int64_t>((std::min)(Digits.find('.'), Digits.size()));
			const auto First = NumberCutTo<int64_t>(Digits.find_first_of("123456789")); // none: -1
			constexpr double Largest = std::numeric_limits<double>::infinity();
			if (Tens + Point < First)
			{
				return 0.0;
			}
			return Text.starts_with('-') ? -Largest : Largest;
		}
		return Number;
	}
	// A path is kept as UTF-8, whatever letters the folder or the file has: what Windows calls "the" narrow
	// text of a path is in an alphabet of the computer's country and cannot say every name.
	// With the separators of the system: below a folder with a long path Windows knows no other (OfAnyLength in OpenFile.h), and a
	// file named "ab/key" there would be said not to exist.
	inline std::filesystem::path PathFrom(const std::string& Utf8)
	{
		return std::filesystem::path(InLettersOf<char8_t>(Utf8)).make_preferred();
	}
	inline std::string Utf8Of(const std::filesystem::path& Path)
	{
		return InLettersOf<char>(Path.u8string());
	}
#ifdef _WIN32
	// A text that is no path in the letters Windows wants, as it is: PathFrom would turn each "/" in it round.
	inline std::wstring WideTextOf(const std::string& Utf8)
	{
		return std::filesystem::path(InLettersOf<char8_t>(Utf8)).wstring();
	}
#endif
	// The value of an environment variable, empty when it is not set. The text is copied out at once:
	// the pointer std::getenv gives may be freed by another thread changing the environment, which is
	// why cl's /sdl refuses std::getenv. On Windows the narrow text of one is in an alphabet of the computer's country, as a path's is.
	inline std::string EnvironmentValue(const char* Name)
	{
#ifdef _WIN32
		const std::wstring Wide = WideTextOf(Name);
		std::wstring Value(1, L'\0');
		size_t Size = 0; // with the zero behind it; 0: it is not set
		while (_wgetenv_s(&Size, Value.data(), Value.size(), Wide.c_str()) == ERANGE)
		{
			Value.resize(Size);
		}
		Value.resize(Size > 0 ? Size - 1 : 0);
		return Utf8Of(Value);
#else
		const char* Value = std::getenv(Name);
		return Value ? Value : "";
#endif
	}
} // namespace Strata::Core
