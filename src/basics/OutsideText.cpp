// A text another program or server wrote, made plain (OutsideText.h).
#include "Strata/Sdk.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Core
{

	namespace
	{

		constexpr size_t MostRead = size_t{16} << 10U; // of a text; what stands beyond is left out before anything is looked for
		constexpr std::string_view PathMark = "[path]", SecretMark = "[hidden]", CutMark = "...";

		constexpr bool IsSlash(char One) noexcept
		{
			return One == '/' || One == '\\';
		}
		constexpr bool IsQuote(char One) noexcept
		{
			return One == '\'' || One == '"' || One == '`';
		}

		// The number Unicode gives a letter of UTF-8 text: its first byte says by its length how many of its bits count, and each
		// byte after it brings six.
		uint32_t NumberOf(std::string_view Letter)
		{
			const auto First = NumberCutTo<unsigned char>(Letter.front());
			uint32_t Number = Letter.size() == 1 ? First : First & (0x7FU >> Letter.size());
			for (const char Next : Letter.substr(1))
			{
				Number = (Number << 6U) | (NumberCutTo<unsigned char>(Next) & 0x3FU);
			}
			return Number;
		}

		// Whether a letter ends a line, controls a terminal or turns the direction of writing.
		bool IsControl(std::string_view Letter)
		{
			using FRange = std::pair<uint32_t, uint32_t>;
			static constexpr std::array<FRange, 4> Ranges = {{
				{0x00U, 0x1FU},
				{0x7FU, 0x9FU},
				{0x2028U, 0x202EU}, // ends of lines and of paragraphs, and directions
				{0x2066U, 0x2069U}  // directions
			}};
			return std::ranges::any_of(Ranges, [Number = NumberOf(Letter)](const FRange& One) noexcept
			{ return Number >= One.first && Number <= One.second; });
		}

		// The text on one line, one space where there were several, or controls.
		std::string OnOneLine(const std::string& Text)
		{
			std::string Out;
			for (size_t At = 0, Next = 0; At < Text.size(); At = Next)
			{
				for (Next = At + 1; Next < Text.size() && (NumberCutTo<unsigned char>(Text.at(Next)) & 0xC0U) == 0x80;)
				{
					++Next;
				}
				const std::string_view Letter = std::string_view(Text).substr(At, Next - At);
				if (Letter != " " && !IsControl(Letter))
				{
					Out += Letter;
				}
				else if (!Out.empty() && Out.back() != ' ')
				{
					Out += ' ';
				}
			}
			return Out;
		}

		// Goes through a line once and leaves out what nobody is to read.
		// review: a secret without a word for one before it, a path with a space in its last name and no quotes around it
		// ("D:\files\one two"), and one that follows a letter ("-I/usr/include") cannot be told from other words
		class FHiding
		{
		public:
			FHiding(std::string_view InLine, EReader InReader) noexcept
				: Line(InLine), Reader(InReader)
			{
			}

			std::string Read()
			{
				while (At < Line.size())
				{
					if (!HideSecret() && !HideLogin() && !HidePath())
					{
						Out += Line.at(At++);
					}
				}
				return std::move(Out);
			}

		private:
			std::string_view Line;
			EReader Reader;
			size_t At = 0;
			std::string Out{};

			[[nodiscard]] bool StandsHere(std::string_view Word) const // Word: in small letters
			{
				return std::ranges::equal(Word, Line.substr(At, Word.size()), [](char Wanted, char Found) noexcept
				{ return Ascii::Small(Found) == Wanted; });
			}
			[[nodiscard]] size_t AfterSpaces(size_t Place) const noexcept
			{
				return std::min(Line.find_first_not_of(' ', Place), Line.size());
			}

			// Where what is given for a secret begins, when the word for it ends at `End`; none when nothing is given there.
			[[nodiscard]] std::optional<size_t> ValueAfter(size_t End) const
			{
				size_t Place = End < Line.size() && IsQuote(Line.at(End)) ? End + 1 : End; // "password": "..."
				Place = AfterSpaces(Place);
				if (Place < Line.size() && (Line.at(Place) == '=' || Line.at(Place) == ':'))
				{
					Place = Line.find_first_not_of("=:> ", Place);
					return Place == std::string_view::npos ? std::nullopt : std::optional(Place);
				}
				return Place > End && Place < Line.size() && IsQuote(Line.at(Place)) ? std::optional(Place) : std::nullopt; // PASSWORD '...'
			}
			// Where it ends: after its closing quote, or at the next space.
			[[nodiscard]] size_t EndOfValue(size_t Place) const
			{
				if (Place == Line.size() || !IsQuote(Line.at(Place)))
				{
					return std::min(Line.find(' ', Place), Line.size());
				}
				const char Quote = Line.at(Place);
				for (++Place; Place < Line.size(); ++Place)
				{
					if (Line.at(Place) == '\\' || (Line.at(Place) == Quote && Place + 1 < Line.size() && Line.at(Place + 1) == Quote))
					{
						++Place; // a sign that means itself
					}
					else if (Line.at(Place) == Quote)
					{
						return Place + 1;
					}
				}
				return Line.size();
			}
			void HideFrom(size_t Begin, size_t End, std::string_view Mark)
			{
				Out += Line.substr(At, Begin - At);
				Out += Mark;
				At = End;
			}

			bool HideSecret()
			{
				static constexpr std::array<std::string_view, 15> Words = {{"password", "passwd", "pwd", "passphrase", "passcode", "secret", "token", "api_key", "api-key", "apikey", "access_key", "private_key", "signature", "credential", "session_id"}};
				static constexpr std::array<std::string_view, 2> WholeLines = {{"authorization", "cookie"}}; // headers, of several words
				for (const std::string_view Word : WholeLines)
				{
					if (const std::optional<size_t> Value = StandsHere(Word) ? ValueAfter(At + Word.size()) : std::nullopt)
					{
						HideFrom(*Value, Line.size(), SecretMark);
						return true;
					}
				}
				for (const std::string_view Word : Words)
				{
					if (const std::optional<size_t> Value = StandsHere(Word) ? ValueAfter(At + Word.size()) : std::nullopt)
					{
						HideFrom(*Value, EndOfValue(*Value), SecretMark);
						return true;
					}
				}
				if (StandsHere("bearer "))
				{
					const size_t Value = At + std::string_view("bearer ").size();
					HideFrom(Value, EndOfValue(Value), SecretMark);
					return true;
				}
				return false;
			}

			// "postgres://user:password@host": all before the last @ of the address, as a password may hold any other sign.
			bool HideLogin()
			{
				constexpr std::string_view Begin = "://";
				if (!StandsHere(Begin))
				{
					return false;
				}
				const size_t From = At + Begin.size();
				const size_t End = std::min(Line.find(' ', From), Line.size());
				const size_t Sign = Line.substr(From, End - From).rfind('@');
				if (Sign == std::string_view::npos)
				{
					HideFrom(From, From, "");
				}
				else
				{
					HideFrom(From, From + Sign, SecretMark);
				}
				return true;
			}

			// Whether what stands before a slash makes it one inside a word ("text/html", "../views", "10.0.0.0/8").
			[[nodiscard]] bool IsJoined() const
			{
				return At > 0 && (Ascii::IsLetterOrDigit(Line.at(At - 1)) || Strata::HasPart(std::string_view("._-~%)]}*+@$"), Line.at(At - 1)));
			}
			[[nodiscard]] bool IsPath() const
			{
				if (At > 0 && Ascii::IsLetterOrDigit(Line.at(At - 1)))
				{
					return false;
				}
				const std::string_view Rest = Line.substr(At);
				if (Rest.size() > 2 && Ascii::IsLetter(Rest.at(0)) && Rest.at(1) == ':' && IsSlash(Rest.at(2))) // C:\ or C:/
				{
					return true;
				}
				return Rest.size() > 1 && IsSlash(Rest.at(0)) && !IsJoined() && !Strata::HasPart(std::string_view(" =>"), Rest.at(1));
			}

			// Whether the path is over here: at a sign after which no name goes on.
			[[nodiscard]] bool IsPathOver(size_t Place) const
			{
				return Strata::HasPart(std::string_view("'\"`<>|*?;,:"), Line.at(Place)) && (Place + 1 == Line.size() || !Ascii::IsLetterOrDigit(Line.at(Place + 1)));
			}
			// Where the path that begins here ends. A space is part of it when a slash follows a name behind it ("C:\Program Files\x").
			[[nodiscard]] size_t EndOfPath() const
			{
				for (size_t Closing = At; At > 0 && IsQuote(Line.at(At - 1)) && (Closing = Line.find(Line.at(At - 1), Closing)) != std::string_view::npos; ++Closing)
				{
					if (IsPathOver(Closing))
					{
						return Closing;
					}
				}
				size_t End = At + (IsSlash(Line.at(At)) ? 1 : 2); // after "/" or "C:"
				while (End < Line.size() && !IsPathOver(End))
				{
					if (Line.at(End) == ' ')
					{
						size_t Slash = End;
						while (Slash < Line.size() && !IsSlash(Line.at(Slash)) && !IsPathOver(Slash))
						{
							++Slash;
						}
						if (Slash == Line.size() || !IsSlash(Line.at(Slash)) || Line.at(Slash - 1) == ' ')
						{
							break;
						}
						End = Slash;
					}
					++End;
				}
				while (End > At + 1 && Strata::HasPart(std::string_view(".)]}"), Line.at(End - 1)))
				{
					--End; // of the sentence
				}
				return End;
			}
			bool HidePath()
			{
				if (Reader != EReader::Page || !IsPath())
				{
					return false;
				}
				HideFrom(At, EndOfPath(), PathMark);
				return true;
			}
		};

	} // namespace

	std::string PlainText(std::string_view Text, EReader Reader, size_t Most)
	{
		std::string_view Read = CutAtLetter(Text, MostRead);
		const bool bCut = Read.size() < Text.size();
		if (bCut)
		{ // not up to the middle of a word: of "user:password@host" only its end says that it is a login
			Read = Read.substr(0, Read.find_last_of(" \r\n\t") + 1);
		}
		std::string Out = FHiding(OnOneLine(WithValidUtf8(Read)), Reader).Read();
		Out.resize(Trimmed(Out).size()); // nothing stands before it: OnOneLine begins with no space
		if (bCut || Out.size() > Most)
		{
			Out = std::string(CutAtLetter(Out, Most - std::min(Most, CutMark.size()))) + std::string(CutMark.substr(0, Most));
		}
		return Out;
	}

} // namespace Strata::Core
