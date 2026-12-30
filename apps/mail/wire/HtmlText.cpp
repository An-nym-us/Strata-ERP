// The words of a page of HTML, and a text as such a page (Mime.h). What a stranger wrote as a tag is left out of the words,
// and nothing needs it to be well written.
#include "Mime.h"
#include "Strata/Sdk.h"

#include <Strata/sdk/SdkFixed.h>
#include <Strata/sdk/SdkLetters.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace Mail::Wire
{
	namespace
	{

		constexpr size_t MostEntity = 12;
		constexpr int MostQuotes = 20;   // quotes within quotes are marked this deep
		constexpr size_t MostGrowth = 4; // the words of a page are never longer than this many times the page

		// The character an "&amp;" or "&#8364;" stands for, without its "&" and ";"; empty for one that is not known.
		std::string EntityText(std::string_view Name)
		{
			static constexpr auto Known = Strata::FixedMap<std::string_view, std::string_view>({{"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"nbsp", " "}, {"copy", "\xC2\xA9"}, {"euro", "\xE2\x82\xAC"}, {"hellip", "..."}, {"ndash", "\xE2\x80\x93"}, {"mdash", "\xE2\x80\x94"}, {"lsquo", "\xE2\x80\x98"}, {"rsquo", "\xE2\x80\x99"}, {"ldquo", "\xE2\x80\x9C"}, {"rdquo", "\xE2\x80\x9D"}});
			if (!Name.starts_with('#'))
			{
				const auto Found = Known.find(Name);
				return Found == Known.end() ? std::string() : std::string(Found->second);
			}
			const bool bHex = Name.starts_with("#x") || Name.starts_with("#X");
			const std::string Digits(Name.substr(bHex ? size_t{2} : size_t{1}));
			if (Digits.empty() || !std::ranges::all_of(Digits, bHex ? Strata::Ascii::IsHexDigit : Strata::Ascii::IsDigit))
			{
				return {};
			}
			const uint64_t Code = std::stoull(Digits, nullptr, bHex ? 16 : 10);
			if (Code < ' ' || Code > 0x10FFFF || (Code >= 0xD800 && Code < 0xE000))
			{
				return {};
			}
			const std::array<char, 4> Bytes{{Strata::NumberCutTo<char>(Code), Strata::NumberCutTo<char>(Code >> 8U), Strata::NumberCutTo<char>(Code >> 16U), 0}}; // the lowest byte of each
			return ToUtf8(std::string_view(Bytes.data(), Bytes.size()), "UTF-32LE");
		}

		class FTextWriter
		{
			static constexpr char QuoteBegins = '\x01', QuoteEnds = '\x02';
			std::string_view Html;
			size_t At = 0;
			std::string Out{};

			void EndLine(bool bParagraph)
			{
				while (Out.ends_with(' '))
				{
					Out.pop_back();
				}
				const bool bBegun = !Out.empty() && Out.back() != QuoteBegins;
				Out += !bBegun || Out.ends_with('\n') || Out.back() == QuoteEnds ? "" : "\n";
				Out += bParagraph && bBegun && !Out.ends_with("\n\n") && Out.back() != QuoteEnds ? "\n" : "";
			}

			[[nodiscard]] std::string TagAt(size_t From, size_t Close) const
			{
				const size_t End = std::min(Html.find_first_of(" \t\r\n/>", From + 1), Close);
				return Strata::Ascii::Lower(Html.substr(From, End - From));
			}

			// Past the end of a part that is no text ("</style"), however that end is spelled; past everything where it never ends.
			void SkipTo(const std::string& Tag)
			{
				for (At = Html.find("</", At); At != std::string_view::npos; At = Html.find("</", At + 2))
				{
					if (TagAt(At + 1, Html.size()) == "/" + Tag)
					{
						return;
					}
				}
			}

			void ReadTag()
			{
				const bool bComment = Html.substr(At).starts_with("<!--");
				const size_t Close = bComment ? Html.find("-->", At) : Html.find('>', At);
				if (Close == std::string_view::npos)
				{
					At = Html.size();
					return;
				}
				const std::string Tag = bComment ? "" : TagAt(At + 1, Close);
				At = Close + (bComment ? 3 : 1);
				static constexpr auto Hidden = Strata::FixedSet<std::string_view>({"style", "script", "head", "title"});
				static constexpr auto Paragraphs = Strata::FixedSet<std::string_view>({"p", "/p", "/h1", "/h2", "/h3", "/table", "/ul", "/ol", "blockquote", "/blockquote"});
				static constexpr auto Lines = Strata::FixedSet<std::string_view>({"div", "/div", "/tr", "li", "/li"});
				if (Hidden.contains(Tag))
				{
					SkipTo(Tag);
				}
				else if (Tag == "br")
				{
					Out += '\n';
				}
				else if (Paragraphs.contains(Tag) || Lines.contains(Tag))
				{
					EndLine(Paragraphs.contains(Tag));
					NoteQuote(Tag);
					Out += Tag == "li" ? "- " : "";
				}
				else if (Tag == "/td" || Tag == "/th")
				{
					Out += ' ';
				}
			}

			// Where a quoted part begins and ends, for Write().
			void NoteQuote(const std::string& Tag)
			{
				if (Tag == "blockquote" || Tag == "/blockquote")
				{
					Out += Tag == "blockquote" ? QuoteBegins : QuoteEnds;
				}
			}
			// The lines of a quoted part with a "> " before each, as in a letter without HTML, up to `Most` bytes of them.
			// What a stranger's page becomes has a most: quotes within quotes do not multiply it.
			static std::string WithQuotes(std::string_view Text, size_t Most)
			{
				std::string Whole;
				int Depth = 0;
				for (const char One : Text)
				{
					if (One == QuoteBegins || One == QuoteEnds)
					{
						Depth = std::max(0, Depth + (One == QuoteBegins ? 1 : -1));
						continue;
					}
					if (Whole.size() >= Most && !IsInsideCharacter(One))
					{
						break;
					}
					for (int Level = 0; Level < std::min(Depth, MostQuotes) && (Level > 0 || Whole.empty() || Whole.back() == '\n'); ++Level)
					{
						Whole += "> ";
					}
					Whole += One;
				}
				return Whole;
			}

			void ReadCharacter()
			{
				const char One = Html.at(At);
				const size_t End = One == '&' ? Html.substr(At, MostEntity).find(';') : std::string_view::npos;
				const std::string Entity = End == std::string_view::npos ? std::string() : EntityText(Html.substr(At + 1, End - 1));
				if (!Entity.empty())
				{
					Out += Entity;
					At += End + 1;
					return;
				}
				const bool bBlank = Strata::NumberCutTo<unsigned char>(One) <= ' '; // what is no sign at all too: two of them have a meaning here
				const char Before = Out.empty() ? '\n' : Out.back();
				if (!bBlank || (Before != ' ' && Before != '\n' && Before != QuoteBegins && Before != QuoteEnds))
				{
					Out += bBlank ? ' ' : One;
				}
				++At;
			}

		public:
			explicit FTextWriter(std::string_view InHtml) noexcept
				: Html(InHtml)
			{
			}
			std::string Write()
			{
				while (At < Html.size())
				{
					Html.at(At) == '<' ? ReadTag() : ReadCharacter();
				}
				const size_t Last = Out.find_last_not_of(std::string(" \n") + QuoteBegins + QuoteEnds);
				return Last == std::string::npos ? std::string() : WithQuotes(std::string_view(Out).substr(0, Last + 1), Html.size() * MostGrowth);
			}
		};

		// What stands in HTML for a letter that has a meaning there; empty for every other.
		std::string_view SignFor(char One) noexcept
		{
			switch (One)
			{
				case '&':
					return "&amp;";
				case '<':
					return "&lt;";
				case '>':
					return "&gt;";
				case '"':
					return "&quot;";
				default:
					return {};
			}
		}

	} // namespace

	std::string TextOfHtml(std::string_view Html)
	{
		return FTextWriter(Html).Write();
	}

	std::string EscapeHtml(std::string_view Text)
	{
		std::string Out;
		for (const char One : Text)
		{
			const std::string_view Sign = SignFor(One);
			Sign.empty() ? Out += One : Out += Sign;
		}
		return Out;
	}

	namespace
	{

		// Where something stands next in a text that is gone through from front to back. It is looked for again only when what
		// was found is passed: looked for at every line, a text of nothing but line ends would be read to its end for each.
		class FNextPlace
		{
			std::string_view Text, Sought;
			size_t Found = 0;

			void Look(size_t At, size_t& BytesRead) noexcept
			{
				Found = std::min(Text.find(Sought, At), Text.size());
				BytesRead += Found - At;
			}

		public:
			FNextPlace(std::string_view InText, std::string_view InSought, size_t& BytesRead) noexcept
				: Text(InText), Sought(InSought)
			{
				Look(0, BytesRead);
			}
			// The first place at `At` or behind it; the text's end when there is none.
			size_t From(size_t At, size_t& BytesRead) noexcept
			{
				if (Found < At)
				{
					Look(At, BytesRead);
				}
				return Found;
			}
		};

		// The web address a text begins with. The sentence goes on, or ends, after it.
		std::string_view AddressAtStart(std::string_view Text)
		{
			std::string_view Address = Text.substr(0, Text.find_first_of(" \t\r\n<>\"'"));
			while (Address.ends_with('.') || Address.ends_with(',') || Address.ends_with(')') || Address.ends_with('!') || Address.ends_with('?'))
			{
				Address.remove_suffix(1);
			}
			return Address;
		}

	} // namespace

	std::string HtmlOfText(std::string_view Text, size_t* BytesRead)
	{
		std::string Out;
		size_t Read = 0;
		size_t At = 0;
		FNextPlace Break(Text, "\n", Read);
		FNextPlace Safe(Text, "https://", Read);
		FNextPlace Open(Text, "http://", Read);
		while (At < Text.size())
		{
			const size_t Line = Break.From(At, Read);
			const size_t Next = std::min({Line, Safe.From(At, Read), Open.From(At, Read)});
			const std::string_view Plain = Text.substr(At, Next - At);
			Out += EscapeHtml(Plain.ends_with('\r') ? Plain.substr(0, Plain.size() - 1) : Plain);
			At = Next;
			if (Next < Text.size() && Next == Line)
			{
				Out += "<br>";
				++At;
			}
			else if (Next < Text.size())
			{
				const std::string_view Address = AddressAtStart(Text.substr(Next));
				Out += "<a href=\"" + EscapeHtml(Address) + "\">" + EscapeHtml(Address) + "</a>";
				At += Address.size();
			}
		}
		if (BytesRead != nullptr)
		{
			*BytesRead = Read;
		}
		return Out;
	}

} // namespace Mail::Wire
