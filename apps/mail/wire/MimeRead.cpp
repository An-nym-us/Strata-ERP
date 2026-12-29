// Reading letters strangers sent. See Mime.h. Nothing here trusts a word of them: not their sizes, not their nesting.
#include "Mime.h"
#include "Strata/Sdk.h"

#include <Strata/sdk/SdkFixed.h>
#include <Strata/sdk/SdkLetters.h>
#include <Strata/sdk/SdkMemory.h>
#include <openssl/evp.h>

#include <algorithm>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Mail::Wire
{
	namespace
	{

		constexpr size_t MostParts = 200, MostDepth = 12;
		constexpr size_t MostHeader = 100000; // bytes of one header's value: what is longer is cut
		constexpr size_t MostBorder = 70;     // what stands between a letter's parts is no longer than this (RFC 2046)
		constexpr size_t MostFileName = 200, MostLetterName = 250;

		using Strata::Ascii::Lower;

		std::string_view Trimmed(std::string_view Text)
		{
			constexpr std::string_view Blank = " \t\r\n";
			const size_t From = Text.find_first_not_of(Blank);
			return From == std::string_view::npos ? std::string_view() : Text.substr(From, Text.find_last_not_of(Blank) - From + 1);
		}

		constexpr bool IsHexPair(std::string_view Text)
		{
			const std::string_view Pair = Text.substr(0, 2);
			return Pair.size() == 2 && std::ranges::all_of(Pair, Strata::Ascii::IsHexDigit);
		}

		// Bytes written as `Sign` and two hex digits ("=C3", "%C3") put back; what is none of these stays as it is.
		std::string Unhexed(std::string_view Text, char Sign)
		{
			std::string Out;
			for (size_t At = 0; At < Text.size(); ++At)
			{
				const bool bThere = Text.at(At) == Sign && IsHexPair(Text.substr(At + 1));
				Out += bThere ? Strata::NumberCutTo<char>(std::stoi(std::string(Text.substr(At + 1, 2)), nullptr, 16)) : Text.at(At);
				At += bThere ? 2 : 0;
			}
			return Out;
		}

		// How long the "=" and the line end behind it are that a text begins with; 0 when it begins with no such thing.
		constexpr size_t SoftBreakLength(std::string_view Text) noexcept
		{
			if (Text.starts_with("=\r\n"))
			{
				return 3;
			}
			return Text.starts_with("=\n") ? size_t{2} : size_t{0};
		}

		std::string FromQuotedPrintable(std::string_view Text)
		{
			std::string Joined; // a "=" at the end of a line says that the line goes on in the next
			for (size_t At = 0; At < Text.size(); ++At)
			{
				const std::string_view Rest = Text.substr(At);
				const size_t Skipped = SoftBreakLength(Rest);
				Joined += (Skipped != 0U) ? std::string_view() : Rest.substr(0, 1);
				At += (Skipped != 0U) ? Skipped - 1 : 0;
			}
			return Unhexed(Joined, '=');
		}

		// OpenSSL reads it, and stops at what is none; what it read until then is kept.
		std::string FromBase64(std::string_view Text)
		{
			const std::unique_ptr<EVP_ENCODE_CTX, decltype(&EVP_ENCODE_CTX_free)> Context(EVP_ENCODE_CTX_new(), &EVP_ENCODE_CTX_free);
			EVP_DecodeInit(Context.get()); // untested: a new context stands at its beginning already, which OpenSSL does not promise
			std::string Out;
			Out.resize((Text.size() / 4 * 3) + 128);
			size_t Done = 0;
			const auto Add = [&](std::string_view Part) // false: that was the end, or is none of it
			{
				int Length = 0;
				const int More = EVP_DecodeUpdate(Context.get(), Strata::Detail::RoomIn(Out, Done).data(), &Length, Strata::Detail::BytesOf(Part).data(), Strata::NumberAs<int>(Part.size()));
				Done += Strata::NumberAs<size_t>(Length);
				return More == 1;
			};
			bool bMore = true;
			for (size_t At = 0; bMore && At < Text.size(); At += 65536)
			{
				bMore = Add(Text.substr(At, 65536));
			}
			for (int Missing = 0; bMore && Missing < 2; ++Missing)
			{
				bMore = Add("="); // some programs leave these out at the end, and OpenSSL would leave out the last line for it
			}
			Out.resize(Done);
			return Out;
		}

		std::string Decoded(std::string_view Body, std::string_view Way)
		{
			const std::string Said = Lower(Trimmed(Way));
			if (Said == "base64")
			{
				return FromBase64(Body);
			}
			return Said == "quoted-printable" ? FromQuotedPrintable(Body) : std::string(Body);
		}

		// One encoded word's bytes: "B" or "Q", and what stands between the last question marks.
		std::string WordBytes(char Way, std::string Word)
		{
			if (Way == 'B' || Way == 'b')
			{
				return FromBase64(Word);
			}
			std::ranges::replace(Word, '_', ' ');
			return Unhexed(Word, '=');
		}

		// A header's text with its encoded words ("=?UTF-8?B?...?=") put back. Some programs cut a character in two between
		// words, so those that follow each other are read as one. `bUnread` becomes true when one of them is in a character set
		// Strata does not read, and stays as it is otherwise.
		std::string HeaderWords(std::string_view Text, bool& bUnread)
		{
			std::string Out;
			std::string Bytes;
			std::string BytesSet;
			const auto Finish = [&]
			{
				Out += ToUtf8(Bytes, BytesSet);
				bUnread = bUnread || !ReadsCharacterSet(BytesSet);
				Bytes.clear();
			};
			while (!Text.empty())
			{
				const size_t Begin = Text.find("=?");
				const size_t Set = Begin == std::string_view::npos ? Begin : Text.find('?', Begin + 2);
				const size_t Way = Set == std::string_view::npos ? Set : Text.find('?', Set + 1);
				const bool bBegins = Way == Set + 2; // never where one of the two is not there
				const size_t Close = bBegins ? Text.find("?=", Way + 1) : std::string_view::npos;
				if (Close == std::string_view::npos)
				{
					// What looks like the beginning of a word and is none is passed over. Where one begins and nothing ends it,
					// or nothing begins, no word comes any more: the rest is taken as it is, and not read once for each "=?" in it.
					// untested (always so; without): the same text comes of it, only as slowly as before
					const size_t Step = Way != std::string_view::npos && !bBegins ? Begin + 2 : Text.size();
					Finish();
					Out += Text.substr(0, Step);
					Text.remove_prefix(Step);
					continue;
				}
				const std::string_view Before = Text.substr(0, Begin);
				std::string_view SetName = Text.substr(Begin + 2, Set - Begin - 2);
				SetName = SetName.substr(0, SetName.find('*')); // a language may stand behind it
				const bool bBlank = Trimmed(Before).empty();
				const bool bGoesOn = !Bytes.empty() && bBlank;
				if (!bGoesOn || Lower(SetName) != BytesSet)
				{
					Finish();
					Out += bGoesOn ? std::string_view() : Before; // blanks between two such words are not meant
					BytesSet = Lower(SetName);
				}
				Bytes += WordBytes(Text.at(Set + 1), std::string(Text.substr(Way + 1, Close - Way - 1)));
				Text.remove_prefix(Close + 2);
			}
			Finish();
			return Out;
		}

		struct FPart
		{
			std::map<std::string, std::string> Headers{}; // by name in small letters, lines joined, not decoded yet
			std::string_view Body{};

			[[nodiscard]] std::string Header(const std::string& Name) const
			{
				const auto Found = Headers.find(Name);
				return Found == Headers.end() ? std::string() : Found->second;
			}
		};

		// The headers that are read here. Of all others a letter has, however many, nothing is kept (523).
		constexpr auto ReadHeaders = Strata::FixedSet<std::string_view>({"from", "to", "cc", "reply-to", "delivered-to", "x-original-to", "subject", "message-id", "in-reply-to", "references", "return-path", "auto-submitted", "precedence", "list-id", "list-unsubscribe", "x-auto-response-suppress", "x-autoreply", "x-autorespond", "content-type", "content-disposition", "content-transfer-encoding", "content-id"});

		// Takes the first line from `Rest`, with what ends it.
		std::string_view TakeLine(std::string_view& Rest)
		{
			const size_t Found = Rest.find('\n');
			const std::string_view Line = Rest.substr(0, Found == std::string_view::npos ? Found : Found + 1);
			Rest.remove_prefix(Line.size());
			return Line;
		}

		// Takes the first header from `Rest`: its line, and those after it that begin with a blank and go on with it.
		std::string_view TakeHeader(std::string_view& Rest)
		{
			const std::string_view All = Rest;
			TakeLine(Rest);
			while (Rest.starts_with(' ') || Rest.starts_with('\t'))
			{
				TakeLine(Rest);
			}
			return All.substr(0, All.size() - Rest.size());
		}

		// Whether a letter's headers end here: at an empty line, or with the letter.
		constexpr bool EndsHeaders(std::string_view Rest) noexcept
		{
			return Rest.empty() || Rest.starts_with('\n') || Rest.starts_with("\r\n");
		}

		// What a header is called, in small letters; empty when the line is none.
		std::string NameOfHeader(std::string_view Header)
		{
			const size_t Colon = Header.find(':');
			return Colon == std::string_view::npos ? std::string() : Lower(Trimmed(Header.substr(0, Colon)));
		}

		// A header's value, its lines joined.
		std::string ValueOfHeader(std::string_view Header)
		{
			Header.remove_prefix(Header.find(':') + 1);
			std::string Out(Trimmed(TakeLine(Header)).substr(0, MostHeader));
			while (!Header.empty())
			{
				std::string_view Line = TakeLine(Header);
				Line = Line.substr(0, Line.find_last_not_of("\r\n") + 1);
				Out += Line.substr(0, MostHeader - Out.size());
			}
			return ToUtf8(Out, ""); // some programs write other letters than these as they come
		}

		// Takes a letter's headers from `Raw`, or those of one part of it. Of two with one name the first counts.
		std::map<std::string, std::string> TakeHeaders(std::string_view& Raw)
		{
			std::map<std::string, std::string> Out;
			while (!EndsHeaders(Raw))
			{
				const std::string_view Header = TakeHeader(Raw);
				// untested (without "!Out.contains(Name)"): one that comes again is only read for nothing, as the first is kept
				if (const std::string Name = NameOfHeader(Header); ReadHeaders.contains(Name) && !Out.contains(Name))
				{
					Out.emplace(Name, ValueOfHeader(Header));
				}
			}
			TakeLine(Raw);
			return Out;
		}

		// A letter, or one part of it, cut into its headers and the rest.
		FPart Cut(std::string_view Raw)
		{
			std::string_view Rest = Raw;
			return {.Headers = TakeHeaders(Rest), .Body = Rest};
		}

		// The names of the letters a header line speaks of, each with its angle brackets.
		std::vector<std::string> IdsIn(std::string_view Line);

		// The letter as whoever reads its record gets it: what says who wrote it, about what and when, and what its parts are,
		// but none of the names of letters, for whoever knows one has letters put on its record; nor the addresses it went to
		// or its way here. What was kept as a file of its own (`Kept`: where each stands in `Raw`, one after the other) is left
		// empty in it.
		std::string ForReaders(std::string_view Raw, const std::vector<std::string_view>& Kept)
		{
			static constexpr auto Shown = Strata::FixedSet<std::string_view>({"from", "subject", "date", "mime-version", "content-type", "content-disposition", "content-transfer-encoding"});
			std::string Out;
			std::string_view Rest = Raw;
			while (!EndsHeaders(Rest))
			{
				const std::string_view Header = TakeHeader(Rest);
				Out += Shown.contains(NameOfHeader(Header)) ? Header : std::string_view();
			}
			for (const std::string_view Body : Kept)
			{
				// review: that each kept part lies in this same text, in order and without overlap, for any letter: else the length means nothing
				const auto Before = Strata::NumberAs<size_t>(Body.data() - Rest.data());
				Out += Rest.substr(0, Before);
				Rest.remove_prefix(Before + Body.size());
			}
			return Out.append(Rest);
		}

		// A letter that came as a file of another, without the headers that hold the names of letters, its own and those of
		// the letters in it, however deep they stand.
		// review: that letters' names are gone from all that readers are shown, in every form a letter can carry them
		std::string WithoutLetterNames(std::string_view Text)
		{
			static constexpr auto Names = Strata::FixedSet<std::string_view>({"message-id", "in-reply-to", "references", "resent-message-id"});
			std::string Out;
			while (!Text.empty())
			{
				const std::string_view Header = TakeHeader(Text);
				const bool bNames = Names.contains(NameOfHeader(Header)) && !IdsIn(Header).empty();
				Out += bNames ? std::string_view() : Header;
			}
			return Out;
		}

		// "text/plain; charset=utf-8; name*0*=UTF-8''a%20b": the value itself, and its parameters by name.
		struct FValueLine
		{
			std::string Value{};
			std::map<std::string, std::string> Parameters{};

			[[nodiscard]] std::string Parameter(const std::string& Name) const
			{
				const auto Found = Parameters.find(Name);
				return Found == Parameters.end() ? std::string() : Found->second;
			}
			// A name that may be in one piece or in several, encoded or not (RFC 2231), or written as encoded words. `bUnread`
			// as in HeaderWords.
			std::string Name(const std::string& Called, bool& bUnread) const
			{
				std::string Whole = Parameter(Called + "*");
				std::string Next = Whole.empty() ? "more" : "";
				for (int Piece = 0; Piece < 50 && !Next.empty(); ++Piece)
				{
					const std::string At = Called + "*" + std::to_string(Piece);
					Next = Parameter(At + "*") + Parameter(At);
					Whole += Next;
				}
				const size_t Set = Whole.find('\'');
				const size_t Language = Set == std::string::npos ? Set : Whole.find('\'', Set + 1);
				if (Language != std::string::npos)
				{
					bUnread = bUnread || !ReadsCharacterSet(Whole.substr(0, Set));
					return ToUtf8(Unhexed(std::string_view(Whole).substr(Language + 1), '%'), Whole.substr(0, Set));
				}
				return Whole.empty() ? HeaderWords(Parameter(Called), bUnread) : Whole;
			}
		};

		// A parameter's value from `At` on, which is left at the ";" after it.
		std::string ParameterValue(std::string_view Line, size_t& At)
		{
			std::string Out;
			for (bool bQuoted = false; At < Line.size() && (bQuoted || Line.at(At) != ';'); ++At)
			{
				if (Line.at(At) == '"')
				{
					bQuoted = !bQuoted;
					continue;
				}
				At += static_cast<size_t>(Line.at(At) == '\\' && bQuoted && At + 1 < Line.size());
				Out += Line.at(At);
			}
			return std::string(Trimmed(Out));
		}

		// The parameters of a header's value: `At` is where the value itself ends.
		std::map<std::string, std::string> ParametersOf(std::string_view Line, size_t At)
		{
			std::map<std::string, std::string> Out;
			while (At < Line.size() && Out.size() < 100)
			{
				const size_t Equals = Line.find('=', At + 1);
				if (Equals == std::string_view::npos)
				{
					break;
				}
				const std::string Name = Lower(Trimmed(Line.substr(At + 1, Equals - At - 1)));
				At = Equals + 1;
				Out.emplace(Name, ParameterValue(Line, At));
			}
			return Out;
		}

		FValueLine CutValue(std::string_view Line)
		{
			const size_t End = std::min(Line.find(';'), Line.size());
			return {.Value = Lower(Trimmed(Line.substr(0, End))), .Parameters = ParametersOf(Line, End)};
		}

		// Only the last part of a name a stranger gave a file, without what ends a line; of a long one its end, from a whole
		// character on.
		std::string FileName(std::string Name)
		{
			const size_t Slash = Name.find_last_of("/\\");
			Name = Slash == std::string::npos ? Name : Name.substr(Slash + 1);
			std::erase_if(Name, IsControl);
			size_t From = Name.size() - std::min(Name.size(), MostFileName);
			while (From < Name.size() && IsInsideCharacter(Name.at(From)))
			{
				++From;
			}
			return Name.substr(From);
		}

		// Goes through a letter's parts, the parts within them too, and puts what each holds where it belongs.
		class FReader
		{
			FLetter& Letter;
			const size_t MostText; // bytes kept of the text, and as many of the page
			size_t Seen = 0;
			std::vector<std::string_view> Kept{}; // where in the letter what became a file stands

		public:
			FReader(FLetter& InLetter, size_t InMostText) noexcept
				: Letter(InLetter), MostText(InMostText)
			{
			}
			FReader(const FReader&) = delete;
			FReader& operator=(const FReader&) = delete;
			FReader(FReader&&) = delete;
			FReader& operator=(FReader&&) = delete;
			~FReader() = default;

			[[nodiscard]] const std::vector<std::string_view>& KeptAsFiles() const noexcept
			{
				return Kept;
			}

			void Read(const FPart& Part, size_t Depth)
			{
				if (++Seen > MostParts || Depth > MostDepth)
				{
					Letter.bCut = true;
					return;
				}
				const std::string Said = Part.Header("content-type");
				const FValueLine Kind = CutValue(Said.empty() ? "text/plain" : std::string_view(Said));
				const std::string Border = Kind.Parameter("boundary");
				if (Kind.Value.starts_with("multipart/") && !Border.empty() && Border.size() <= MostBorder)
				{
					Letter.bBounce = Letter.bBounce || (Kind.Value == "multipart/report" && Lower(Kind.Parameter("report-type")) == "delivery-status");
					ReadSeveral(Part.Body, "--" + Border, Depth);
					return;
				}
				const FValueLine Place = CutValue(Part.Header("content-disposition"));
				const std::string InPlace = Place.Name("filename", Letter.bNotText);
				const std::string Given = InPlace.empty() ? Kind.Name("name", Letter.bNotText) : InPlace;
				const bool bText = Kind.Value == "text/plain" || Kind.Value == "text/html";
				if (bText && Place.Value != "attachment" && Given.empty())
				{
					AddText(Kind.Value == "text/html" ? Letter.Html : Letter.Text, Part, Kind.Parameter("charset"));
					return;
				}
				std::string Bytes = Decoded(Part.Body, Part.Header("content-transfer-encoding"));
				const std::string Called = FileName(Given);
				const std::string Id = Part.Header("content-id");
				Kept.push_back(Part.Body);
				const std::string Unnamed = Kind.Value == "message/rfc822" ? "letter.eml" : "file";
				Letter.Files.push_back({.Name = Called.empty() ? Unnamed : Called,
				                        .Kind = Kind.Value,
				                        .Bytes = std::move(Bytes),
				                        .ContentId = Id.size() > 2 && Id.front() == '<' && Id.back() == '>' ? Id.substr(1, Id.size() - 2) : std::string()});
			}

		private:
			// Adds what a part says to the letter's text or page, as far as there is room for it. What is beyond that is cut
			// before it is decoded and made UTF-8: a text of any length costs what a short one does (523).
			// The sizes here bound the memory one letter takes, whatever its parts say of themselves.
			void AddText(std::string& Into, const FPart& Part, const std::string& CharacterSet)
			{
				const std::string_view Between = Into.empty() ? "" : "\n";
				const size_t Room = MostText - Into.size();
				const std::string_view Encoded = Part.Body.substr(0, Room * 3); // a byte is written in three at the most; what has breaks between them is cut sooner, and says so
				const std::string Bytes = Decoded(Encoded, Part.Header("content-transfer-encoding"));
				const std::string Text = std::string(Between) + ToUtf8(std::string_view(Bytes).substr(0, Room), CharacterSet);
				const std::string Held = CutTo(Text, Room);
				Letter.bCut = Letter.bCut || Encoded.size() < Part.Body.size() || Room < Bytes.size() || Held.size() < Text.size();
				Letter.bNotText = Letter.bNotText || !ReadsCharacterSet(CharacterSet);
				Into += Held;
			}
			void ReadSeveral(std::string_view Body, const std::string& Border, size_t Depth)
			{
				std::optional<size_t> Begin;
				const std::string LastBorder = Border + "--";
				for (size_t At = 0; At < Body.size();)
				{
					const size_t Found = Body.find('\n', At);
					const size_t Next = Found == std::string_view::npos ? Body.size() : Found + 1;
					const std::string_view Line = Trimmed(Body.substr(At, Next - At));
					const bool bLast = Line == LastBorder;
					if (Line == Border || bLast)
					{
						if (Begin)
						{
							ReadBetween(Body.substr(*Begin, At - *Begin), Depth);
						}
						Begin = bLast ? std::nullopt : std::optional(Next);
					}
					At = Next;
				}
				if (Begin)
				{
					ReadBetween(Body.substr(*Begin), Depth); // the letter was cut off
				}
			}
			// The line end before a border belongs to the border.
			void ReadBetween(std::string_view Raw, size_t Depth)
			{
				Raw = Raw.ends_with('\n') ? Raw.substr(0, Raw.size() - 1) : Raw;
				Raw = Raw.ends_with('\r') ? Raw.substr(0, Raw.size() - 1) : Raw;
				Read(Cut(Raw), Depth + 1);
			}
		};

		// Whether what stands between two angle brackets, and with them, can be a letter's name: signs of ASCII one can see,
		// none of them a blank, and not too many.
		constexpr bool IsLetterName(std::string_view Name)
		{
			return Name.size() > 2 && Name.size() <= MostLetterName && std::ranges::all_of(Name.substr(1, Name.size() - 2), [](char One) noexcept
			{ return One > ' ' && One < 127; });
		}

		// A stranger's name for a letter is written into the letters we send: nothing in it ends a line there.
		std::vector<std::string> IdsIn(std::string_view Line)
		{
			std::vector<std::string> Out;
			size_t Open = std::string_view::npos; // where the last "<" stands that nothing has closed
			for (size_t At = Line.find_first_of("<>"); At != std::string_view::npos && Out.size() < 100; At = Line.find_first_of("<>", At + 1))
			{
				if (Line.at(At) == '>' && Open != std::string_view::npos && IsLetterName(Line.substr(Open, At - Open + 1)))
				{
					Out.emplace_back(Line.substr(Open, At - Open + 1));
				}
				Open = Line.at(At) == '<' ? At : std::string_view::npos;
			}
			return Out;
		}

		// Goes through a line of addresses, one character after the other.
		struct FAddressReader
		{
			std::vector<FAddress> Found{};
			std::string Name{}, Address{};
			bool bUnread = false; // somebody's name is in a character set Strata does not read
			bool bQuoted = false, bAngle = false, bHadAngle = false;
			int Comment = 0;

			void Finish()
			{
				const std::string Whole(Trimmed(bHadAngle ? Address : Name));
				const bool bWhole = std::ranges::none_of(Whole, [](char One) noexcept
				{ return IsControl(One) || One == ' ' || One == '<' || One == '>'; }); // written into a letter later, where such a character would end the line
				if (bWhole && Strata::HasPart(Whole, '@') && Found.size() < 500)
				{
					Found.push_back({.Name = bHadAngle ? HeaderWords(Trimmed(Name), bUnread) : std::string(), .Address = Whole});
				}
				Name.clear();
				Address.clear();
				bAngle = bHadAngle = false;
			}

			void ReadSign(char One)
			{
				if (One == '"' && !bAngle)
				{
					bQuoted = !bQuoted;
				}
				else if (bQuoted)
				{
					Name += One;
				}
				else if (One == '<' || One == '>')
				{
					bAngle = One == '<';
					bHadAngle = true;
				}
				else if (!bAngle && (One == ',' || One == ';'))
				{
					Finish();
				}
				else if (!bAngle && One == ':')
				{
					Name.clear(); // it was the name of a group of addresses
				}
				else
				{
					(bAngle ? Address : Name) += One;
				}
			}

			void Read(std::string_view Line)
			{
				for (size_t At = 0; At < Line.size(); ++At)
				{
					const char One = Line.at(At);
					if (One == '\\' && (bQuoted || (Comment != 0)))
					{
						Name += (Comment != 0) ? std::string_view() : Line.substr(At + 1, 1);
						++At;
					}
					else if (!bQuoted && (One == '(' || (One == ')' && (Comment != 0))))
					{
						Comment += One == '(' ? 1 : -1;
					}
					else if (Comment == 0)
					{
						ReadSign(One);
					}
				}
				Finish();
			}
		};

		// Whether a file is another letter, or what stood above the text of one.
		bool IsLetter(const FEnclosed& File) noexcept
		{
			return File.Kind == "message/rfc822" || File.Kind == "text/rfc822-headers";
		}

		// Which letter came back: a mail server sends it, or what stood above its text, along with the news.
		std::string ReturnedIn(const FLetter& News)
		{
			for (const FEnclosed& File : News.Files)
			{
				if (IsLetter(File))
				{
					const std::vector<std::string> Found = IdsIn(Cut(File.Bytes).Header("message-id"));
					return Found.empty() ? std::string() : Found.front();
				}
			}
			const size_t At = Lower(News.Text).find("message-id:");
			const std::vector<std::string> Found = IdsIn(std::string_view(News.Text).substr(std::min(At, News.Text.size()), 1000));
			return Found.empty() ? std::string() : Found.front();
		}

		// Whether nothing may answer a letter by itself: a machine wrote it, it went to a list, or it says so. Whoever answers
		// such a one writes to somebody who never asked, or to a machine that answers again.
		bool IsNotToAnswer(const FPart& Whole, std::string_view From)
		{
			static constexpr auto Marks = Strata::FixedSet<std::string_view>({"list-id", "list-unsubscribe", "x-auto-response-suppress", "x-autoreply", "x-autorespond"});
			static constexpr auto ToMany = Strata::FixedSet<std::string_view>({"bulk", "list", "junk", "auto_reply"});
			static constexpr auto Machines = Strata::FixedSet<std::string_view>({"postmaster", "mailer-daemon", "noreply", "no-reply"});
			const std::string Submitted = Lower(Whole.Header("auto-submitted"));
			const std::string Precedence = Lower(Whole.Header("precedence"));
			const std::string Sender = Lower(From.substr(0, From.find('@')));
			const bool bMarked = std::ranges::any_of(Marks, [&Whole](std::string_view Mark)
			{ return Whole.Headers.contains(std::string(Mark)); });
			return bMarked || (!Submitted.empty() && Submitted != "no") || ToMany.contains(Precedence) || Whole.Header("return-path") == "<>" || Machines.contains(Sender);
		}

	} // namespace

	std::vector<FAddress> ParseAddresses(std::string_view Line)
	{
		FAddressReader Reader;
		Reader.Read(Line);
		return Reader.Found;
	}

	FLetter Parse(std::string_view Raw, size_t MostTextBytes)
	{
		FLetter Out;
		const FPart Whole = Cut(Raw);
		FAddressReader From;
		From.Read(Whole.Header("from"));
		Out.From = From.Found.empty() ? FAddress() : From.Found.front();
		Out.bNotText = From.bUnread;
		Out.To = ParseAddresses(Whole.Header("to"));
		Out.CopiesTo = ParseAddresses(Whole.Header("cc"));
		for (const char* More : {"delivered-to", "x-original-to"})
		{ // where it really came in, when it was sent to nobody by name
			const std::vector<FAddress> Found = ParseAddresses(Whole.Header(More));
			Out.To.insert(Out.To.end(), Found.begin(), Found.end());
		}
		Out.ReplyTo = ParseAddresses(Whole.Header("reply-to"));
		Out.Subject = HeaderWords(Whole.Header("subject"), Out.bNotText);
		Out.bCut = Out.Subject.size() > SubjectBytesShown;
		const std::vector<std::string> Own = IdsIn(Whole.Header("message-id"));
		const std::vector<std::string> Answered = IdsIn(Whole.Header("in-reply-to"));
		Out.MessageId = Own.empty() ? std::string() : Own.front();
		Out.References = IdsIn(Whole.Header("references"));
		for (const std::string& One : Answered)
		{
			std::erase(Out.References, One);
			Out.References.push_back(One); // the one it answers comes last
		}
		const bool bNoReturn = Whole.Header("return-path") == "<>";
		const bool bPostmaster = Lower(Out.From.Address).starts_with("mailer-daemon@") || Lower(Out.From.Address).starts_with("postmaster@");
		Out.bAutomatic = IsNotToAnswer(Whole, Out.From.Address);
		Out.bBounce = bNoReturn && bPostmaster;
		FReader Reader(Out, MostTextBytes);
		Reader.Read(Whole, 0);
		Out.bAutomatic = Out.bAutomatic || Out.bBounce;
		Out.Returned = Out.bBounce ? ReturnedIn(Out) : std::string();
		for (FEnclosed& File : Out.Files)
		{
			if (IsLetter(File))
			{
				File.Bytes = WithoutLetterNames(File.Bytes);
			}
		}
		if (Out.Text.empty())
		{ // a page's words can be longer than the page: quoted lines are marked as such, each of them
			const std::string Words = TextOfHtml(Out.Html);
			Out.Text = CutTo(Words, MostTextBytes);
			Out.bCut = Out.bCut || Out.Text.size() < Words.size();
		}
		std::erase(Out.Text, '\r'); // lines end as they do everywhere else here
		if (Out.bCut || Out.bNotText)
		{
			Out.Files.push_back({.Name = WholeLetterName, .Kind = "message/rfc822", .Bytes = ForReaders(Raw, Reader.KeptAsFiles())});
		}
		return Out;
	}

} // namespace Mail::Wire
