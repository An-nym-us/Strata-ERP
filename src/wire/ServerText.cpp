// Text another server sent, in one of the character sets Strata reads, made UTF-8. See ServerText.h and ServerConnection.h.
#ifdef _WIN32

#	include <icu.h>
#else
#	include <bit>
#	include <iconv.h>
#	include <limits>
#endif

#include "ServerConnection.h"
#include "ServerText.h"
#include "Strata/Sdk.h"
#include "Strata/sdk/SdkFixed.h"

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkLetters.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Network
{

	namespace
	{

		// Whether a name is `Family` and one whole number from `Least` to `Most`, written as numbers are: "iso-8859-7".
		bool IsOneOfFamily(std::string_view Name, std::string_view Family, int Least, int Most)
		{
			const std::string_view Digits = Name.substr(std::min(Family.size(), Name.size()));
			int Number = -1;
			ReadNumber(Digits, Number);
			return Name.starts_with(Family) && Number >= Least && Number <= Most && std::to_string(Number) == Digits;
		}

		// The name the system's library has for a character set a letter names; empty for one that is not on the list.
		// The list is closed (475): no other name reaches ICU or iconv.
		std::string ConverterNamed(std::string_view Name)
		{
			// Mail's own names, and what reads them: the western sets as Windows' own, which every mail program means by them.
			static constexpr auto Named = FixedMap<std::string_view, std::string_view>({{"", "utf-8"}, {"utf-8", "utf-8"}, {"utf8", "utf-8"}, {"us-ascii", "utf-8"}, {"ascii", "utf-8"}, {"iso-8859-1", "windows-1252"}, {"latin1", "windows-1252"}, {"koi8-r", "koi8-r"}, {"koi8-u", "koi8-u"}, {"shift_jis", "shift_jis"}, {"euc-jp", "euc-jp"}, {"iso-2022-jp", "iso-2022-jp"}, {"gbk", "gbk"}, {"gb2312", "gbk"}, {"gb18030", "gb18030"}, {"big5", "big5"}, {"euc-kr", "euc-kr"}, {"ks_c_5601-1987", "euc-kr"}, {"x-sjis", "shift_jis"}, {"windows-31j", "shift_jis"}, {"windows-874", "windows-874"}, {"tis-620", "windows-874"}, {"iso-8859-8-i", "iso-8859-8"}, {"utf-32le", "utf-32le"}}); // the last: a character by its number (HtmlText.cpp)
			std::string Set = Ascii::Lower(Name);
			const auto Found = Named.find(Set);
			if (Found != Named.end())
			{
				return std::string(Found->second);
			}
			Set = IsOneOfFamily(Set, "cp125", 0, 8) ? "windows-" + Set.substr(2) : Set; // as some programs call Windows' own
			const bool bNumbered = (IsOneOfFamily(Set, "iso-8859-", 2, 15) && Set != "iso-8859-12") || IsOneOfFamily(Set, "windows-125", 0, 8);
			return bNumbered ? Set : std::string();
		}

#ifdef _WIN32
		// The bytes as UTF-8, read by the system's converter of this name; none when it has no such converter.
		std::optional<std::string> Converted(std::string_view Bytes, const std::string& Converter)
		{
			UErrorCode Wrong = U_ZERO_ERROR;
			const TListView<const char> Given(Bytes);
			std::string Out((Bytes.size() * 4) + 16, '\0');
			const int32_t Length = ucnv_convert("UTF-8", Converter.c_str(), Out.data(), NumberAs<int32_t>(Out.size()), Given.data(), NumberAs<int32_t>(Given.size()), &Wrong);
			if (U_FAILURE(Wrong) != 0) // untested: every set on the list is one Windows' ICU has ("letters: each character set Strata reads")
			{
				return std::nullopt; // untested: as above
			}
			Out.resize(NumberAs<size_t>(Length));
			return Out;
		}
#else
		constexpr std::string_view NoTextMark = "\xEF\xBF\xBD"; // stands for a byte that is none of its character set

		std::optional<std::string> Converted(std::string_view Bytes, const std::string& Converter)
		{
			const iconv_t Way = iconv_open("UTF-8", Converter.c_str());
			if (Way == std::bit_cast<iconv_t>(intptr_t{-1})) // bytes: what iconv_open() gives for none, a number as a pointer; untested: every set on the list is one the system has ("letters: each character set Strata reads")
			{
				return std::nullopt; // untested: as above
			}
			std::string Out(Bytes.size() * 4 + 16, '\0');
			std::string Given(Bytes); // iconv() asks for bytes it may change, though it changes none
			char *From = Given.data(), *To = Out.data();
			size_t Left = Given.size(), Room = Out.size();
			// The Hebrew and the Vietnamese set hold a letter back, as the next byte may be a sign that belongs on it, until they
			// are told that nothing more comes. The others are not told in between: Japanese mail's set would forget where it is.
			const bool bHoldsBack = Converter == "windows-1255" || Converter == "windows-1258";
			while (Left > 0 && iconv(Way, &From, &Left, &To, &Room) == std::numeric_limits<size_t>::max() && Room >= NoTextMark.size() && Left > 0)
			{ // a byte that is none of its set: a mark stands for it, and the next one is read
				if (bHoldsBack)
				{
					iconv(Way, nullptr, nullptr, &To, &Room);
				}
				To = std::copy(NoTextMark.begin(), NoTextMark.end(), To);
				Room -= NoTextMark.size();
				From = std::next(From);
				--Left;
			}
			iconv(Way, nullptr, nullptr, &To, &Room);
			iconv_close(Way);
			Out.resize(Out.size() - Room);
			return Out;
		}
#endif

	} // namespace

	bool ReadsCharacterSet(std::string_view Name)
	{
		return !ConverterNamed(Name).empty();
	}

	std::string ToUtf8(std::string_view Bytes, const std::string& CharacterSet)
	{
		const std::string Converter = ConverterNamed(CharacterSet);
		const std::string_view Read = Bytes.substr(0, MostTextBytes);
		std::optional<std::string> Text = Converted(Read, Converter.empty() ? "windows-1252" : Converter);
		std::string Out = Text ? std::move(*Text) : std::string();
		if (!Text) // untested: every set on the list is one the system has ("letters: each character set Strata reads")
		{
			std::ranges::copy_if(Read, std::back_inserter(Out), [](char One) noexcept // untested: as above
			{ return NumberCutTo<unsigned char>(One) < 128; });
		}
		std::erase(Out, '\0'); // some readers of a text stop at one
		Out.shrink_to_fit();   // the converter was given room for four times as much, and many of these are kept side by side
		return Out;
	}

} // namespace Strata::Network
