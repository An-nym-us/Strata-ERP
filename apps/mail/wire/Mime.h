// Letters as they travel (RFC 5322 and MIME): writing one from its parts, and reading one somebody sent.
#pragma once

#include <ServerConnection.h> // src/wire: ToUtf8
#include <ServerText.h>       // src/wire: which character sets are read
#include <Strata/sdk/SdkChecks.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <string_view>
#include <vector>

namespace Mail::Wire
{

	struct FAddress
	{
		std::string Name{};    // what a person is called; may be empty
		std::string Address{}; // "ada@example.com"
	};

	struct FEnclosed
	{
		std::string Name;
		std::string Kind; // "application/pdf"
		std::string Bytes;
		std::string ContentId = {}; // of a picture the text shows ("cid:...")
	};

	struct FLetter
	{
		FAddress From{};
		std::vector<FAddress> To{}, CopiesTo{}, ReplyTo{};
		std::string Subject{};
		std::string MessageId{};               // with its angle brackets, as the next
		std::vector<std::string> References{}; // the letters before it in the conversation, the oldest first; the last is the one answered
		std::chrono::sys_seconds Date{};
		std::string Text{}, Html{};
		std::vector<FEnclosed> Files{};
		std::string Returned = {}; // which: the name of the letter that came back
		bool bAutomatic = false;   // written by a machine, sent to a list, or asking for it: nothing answers it by itself
		bool bBounce = false;      // a mail server tells that a letter did not arrive
		bool bCut = false;         // its text or its page was longer than what is kept of it here, its subject than what is shown, or it has more parts than are read
		bool bNotText = false;     // some of its text, its subject, its writer's name or a file's name is in a character set Strata does not read, and may be shown wrongly
	};

	// How many bytes are kept of a letter's text, and as many of its page, unless Parse is told otherwise (523).
	inline constexpr size_t TextBytesKept = size_t{1} << 20U;

	// How many bytes of a letter's subject and of its writer's name are shown on a record: what a line there holds.
	inline constexpr size_t SubjectBytesShown = 1000, NameBytesShown = 250;

	// The file a letter is among its own files as when its text here shows less than it says: all of its text as it came. Left
	// out of it are what stands above it beyond who wrote, when and about what (the names of letters above all, for whoever
	// knows one has letters put on its record), and what is one of its files already.
	inline constexpr const char* WholeLetterName = "original.eml";

	// A sign that is none to read, and can end a line: below the blank, or the one called delete.
	constexpr bool IsControl(char One) noexcept
	{
		return Strata::NumberCutTo<unsigned char>(One) < ' ' || One == 127;
	}

	// Whether a text holds only the signs every mail server takes as they are: ASCII's, and none that IsControl names.
	constexpr bool IsPlain(std::string_view Text)
	{
		return std::ranges::all_of(Text, [](char One) noexcept
		{ return !IsControl(One) && Strata::NumberCutTo<unsigned char>(One) < 128; });
	}

	// Whether a byte stands in the middle of a UTF-8 character: a text is not cut before it.
	constexpr bool IsInsideCharacter(char One) noexcept
	{
		return (Strata::NumberCutTo<unsigned char>(One) & 0xC0U) == 0x80U;
	}

	// How many bytes of a UTF-8 text fit, without cutting a character in two.
	constexpr size_t WholeCharacters(std::string_view Text, size_t Most)
	{
		size_t Length = (std::min)(Most, Text.size()); // in brackets: windows.h may have made min a macro
		while (Length > 1 && Length < Text.size() && IsInsideCharacter(Text.at(Length)))
		{
			--Length;
		}
		return Length;
	}

	// A text of UTF-8 without what stands beyond its first `Most` bytes, cut between two characters.
	std::string CutTo(std::string Text, size_t Most);

	std::string ToBase64(std::string_view Bytes);

	// The letter as it is handed to a mail server, every line ending in "\r\n" and nothing in it beyond ASCII.
	std::string Compose(const FLetter& Letter);

	// A name for a letter that nobody guesses and no other letter has: "<...@my.example>".
	std::string MakeMessageId(std::string_view Address);

	// Reads a letter from outside (MimeRead.cpp). What is broken in it is left out or read as well as it can be: it never
	// throws for what a stranger sent. Of its text and of its page at most `MostTextBytes` each are read and kept, and of what
	// stands above them the few headers read here, so that a long letter costs little more memory than its own bytes. Its
	// files stay whole but for the names of letters in one that is a letter itself, and nothing it says is lost: a letter of
	// which something is not shown is one of its own files (WholeLetterName).
	FLetter Parse(std::string_view Raw, size_t MostTextBytes = TextBytesKept);

	// The addresses in a header line, as "Ada <ada@example.com>, bob@example.com" names them; what is no address is left out.
	std::vector<FAddress> ParseAddresses(std::string_view Line);

	using Strata::Network::ReadsCharacterSet; // src/wire/ServerText.h
	using Strata::Network::ToUtf8;            // src/wire/ServerConnection.h

	// The words of a page of HTML, its paragraphs as lines: what a letter says, without how it looks.
	std::string TextOfHtml(std::string_view Html);

	// An answer, and the letters before it that mail programs put below what is new. Where that cannot be told, all is new.
	struct FAnswerParts
	{
		std::string New, Earlier;
	};
	FAnswerParts SplitAnswer(std::string_view Text);

	// A text whose signs mean nothing in HTML.
	std::string EscapeHtml(std::string_view Text);

	// A person's text as HTML that shows just that: its signs are no tags, its lines stay lines, its web addresses are links.
	// `BytesRead`: how many bytes were gone through to find them, for a test that a long text costs no more than its length.
	std::string HtmlOfText(std::string_view Text, size_t* BytesRead = nullptr);

} // namespace Mail::Wire
