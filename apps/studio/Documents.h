// Reading the JSON an editor sends, and writing text into XML and HTML: shared by Studio and the apps that build on it.
#pragma once

#include <Strata/Sdk.h>
#include <json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace Studio
{
	using FDocument = nlohmann::json;

	inline constexpr size_t LongestContent = 1000000; // characters one arrangement may take: far more than any screen or page needs

	inline constexpr int64_t MostParts = 150000; // commas and opening brackets: each part of a document takes 16 bytes or more once read, however short it was written

	inline constexpr int DeepestContent = 32; // brackets within brackets: what reads and copies a document calls itself for each

	[[noreturn]] inline void RefuseUnreadable()
	{
		throw Strata::FError(NSLOCTEXT("Studio", "NotRead", "This arrangement cannot be read."));
	}

	// A text read as JSON; what is none, or is too deep, is refused.
	inline FDocument Parsed(std::string_view Text)
	{
		FDocument Document = Strata::ReadJson(Text, DeepestContent);
		if (Document.is_discarded())
		{
			RefuseUnreadable();
		}
		return Document;
	}

	// The same for a text that somebody sends: one that is too long, or of too many parts, is refused. What was kept may read
	// longer than it came, because PostgreSQL writes JSON with spaces, so kept content is read by Parsed.
	inline FDocument Received(std::string_view Text, size_t Most = LongestContent)
	{
		const auto IsPart = [](const char Letter) noexcept
		{ return Letter == ',' || Letter == '[' || Letter == '{'; };
		if (Text.size() > Most || std::ranges::count_if(Text, IsPart) > MostParts)
		{
			RefuseUnreadable();
		}
		return Parsed(Text);
	}

	// A text without what is blank before and behind it.
	inline std::string_view Trimmed(std::string_view Text)
	{
		constexpr std::string_view Blank = " \t\r\n";
		const size_t From = Text.find_first_not_of(Blank);
		return From == std::string_view::npos ? std::string_view() : Text.substr(From, Text.find_last_not_of(Blank) - From + 1);
	}

	// Whether a number is greater than any reader of whole numbers holds, the database's own among them.
	inline bool IsTooGreat(const FDocument& Value)
	{
		return Value.is_number_unsigned() && Value.get<uint64_t>() > static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
	}

	// The member of a document by its name, null where there is none; what is no document has no members and is refused.
	inline const FDocument* MemberOf(const FDocument& Document, const char* Key)
	{
		if (!Document.is_object())
		{
			RefuseUnreadable();
		}
		const auto Found = Document.find(Key);
		return Found == Document.end() ? nullptr : &*Found;
	}

	// The text, the whole number, the list a member holds: empty, `Otherwise` and an empty one where it is missing. A member
	// of another kind is refused: read as missing it would mean something nobody said.
	inline std::string TextOf(const FDocument& Document, const char* Key)
	{
		const FDocument* Member = MemberOf(Document, Key);
		if ((Member != nullptr) && !Member->is_string())
		{
			RefuseUnreadable();
		}
		return (Member != nullptr) ? Member->get<std::string>() : std::string();
	}
	inline int64_t NumberOf(const FDocument& Document, const char* Key, int64_t Otherwise = 0)
	{
		const FDocument* Member = MemberOf(Document, Key);
		if ((Member != nullptr) && !Member->is_number_integer())
		{
			RefuseUnreadable();
		}
		return (Member != nullptr) ? Member->get<int64_t>() : Otherwise;
	}
	const FDocument& ListOf(const FDocument& Document, const char* Key, const FDocument&& None) = delete; // it may be given back
	// The list of this name; `None` when there is none.
	inline const FDocument& ListOf(const FDocument& Document, const char* Key, const FDocument& None)
	{
		const FDocument* Member = MemberOf(Document, Key);
		if ((Member != nullptr) && !Member->is_array())
		{
			RefuseUnreadable();
		}
		return (Member != nullptr) ? *Member : None;
	}

	// A text as XML and HTML write it, between tags and within quotes alike. A control character has no place in either.
	// review: every place this is used in: between tags, in quotes, but not in a script, a style or an address; and what is written without it
	inline std::string Escaped(std::string_view Text)
	{
		std::string Out;
		for (const char Letter : Text)
		{
			if (const size_t At = std::string_view("&<>\"'").find(Letter); At != std::string_view::npos)
			{
				static constexpr std::array<std::string_view, 5> Written{{"&amp;", "&lt;", "&gt;", "&quot;", "&#39;"}};
				Out += Written.at(At);
			}
			else if (Strata::NumberCutTo<unsigned char>(Letter) >= 0x20 || Letter == '\n' || Letter == '\t')
			{
				Out += Letter;
			}
		}
		return Out;
	}
} // namespace Studio
