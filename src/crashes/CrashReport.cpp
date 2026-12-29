// Crash reports for Sentry, the pure part: reading a server's address, writing an envelope that carries one crash,
// taking personal data out of error words, and reading and writing the JSON file kept between starts.
#include "Strata/Sdk.h"
#include "crashes/CrashReport.h"
#include "json.hpp"

#include "basics/OutsideJson.h"
#include "basics/Text.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Crashes
{
	namespace
	{
		constexpr size_t MostSentryAddressCharacters = 2000;
		constexpr size_t MostReportBytes = size_t{1024} * 1024;
		constexpr size_t MostFrames = 200;
		constexpr size_t MostTextBytes = 2000;
		constexpr size_t MostScrubbedCharacters = 300;
		constexpr size_t LongRunLetters = 20;
		constexpr size_t NumberDigits = 3;
		constexpr std::string_view Ellipsis = "\xE2\x80\xA6";
		constexpr auto ReportFieldNames = std::to_array<std::string_view>({"id", "when", "type", "message", "release", "system", "frames"});
		constexpr auto FrameFieldNames = std::to_array<std::string_view>({"module", "offset", "function"});

		// Whether a character is an ASCII space, a control character or DEL.
		constexpr bool IsSpaceOrControl(char Character) noexcept
		{
			const auto Byte = NumberCutTo<unsigned char>(Character);
			return Byte <= 0x20 || Byte == 0x7F;
		}

		// Whether a non-empty host is a name of labels of letters, digits and hyphens, no label starting or ending with a hyphen.
		bool IsHostName(std::string_view Host)
		{
			if (Host.size() > 253)
			{
				return false;
			}
			size_t LabelStart = 0;
			for (size_t At = 0; At <= Host.size(); ++At)
			{
				if (At == Host.size() || Host.at(At) == '.')
				{
					if (At == LabelStart || Host.at(LabelStart) == '-' || Host.at(At - 1) == '-')
					{
						return false;
					}
					LabelStart = At + 1;
				}
				else if (!Ascii::IsLetterOrDigit(Host.at(At)) && Host.at(At) != '-')
				{
					return false;
				}
			}
			return true;
		}

		// Whether what is written between the brackets of a host is an IPv6 address: hexadecimal digits, colons and
		// dots, with at least one colon.
		bool IsIpv6Address(std::string_view Address) noexcept
		{
			bool bHasColon = false;
			for (const char Character : Address)
			{
				bHasColon = bHasColon || Character == ':';
				if (!Ascii::IsSmallHexDigit(Character) && Character != ':' && Character != '.')
				{
					return false;
				}
			}
			return bHasColon;
		}

		// The port of an address: digits only, from 1 to 65535; throws an FError saying what is wrong.
		int ReadPort(std::string_view PortText)
		{
			if (PortText.empty())
			{
				throw FError("the port is missing");
			}
			uint32_t Port = 0;
			for (const char Character : PortText)
			{
				if (!Ascii::IsDigit(Character))
				{
					throw FError("the port is not a number");
				}
				Port = (Port * 10) + NumberCutTo<uint32_t>(Character - '0');
				if (Port > 65535)
				{
					throw FError("the port is outside 1 to 65535");
				}
			}
			if (Port < 1)
			{
				throw FError("the port is outside 1 to 65535");
			}
			return NumberCutTo<int>(Port);
		}

		// The host and port read from the part of an address between @ and the first /.
		struct FAuthority
		{
			std::string Host{};
			int Port = 0;
		};

		// Reads [IPv6][:port], the host and port of an address whose host is in brackets.
		FAuthority ReadBracketedAuthority(std::string_view Authority, int DefaultPort)
		{
			const size_t Close = Authority.find(']');
			if (Close == std::string_view::npos)
			{
				throw FError("the host has no closing bracket");
			}
			FAuthority Host;
			Host.Port = DefaultPort;
			Host.Host = Ascii::Lower(Authority.substr(0, Close + 1));
			if (!IsIpv6Address(std::string_view(Host.Host).substr(1, Close - 1)))
			{
				throw FError("the host is not an IPv6 address in brackets");
			}
			if (Close + 1 < Authority.size())
			{
				if (Authority.at(Close + 1) != ':')
				{
					throw FError("the host is not a host name");
				}
				Host.Port = ReadPort(Authority.substr(Close + 2));
			}
			return Host;
		}

		// Reads name[:port], the host and port of an address whose host is not in brackets.
		FAuthority ReadPlainAuthority(std::string_view Authority, int DefaultPort)
		{
			FAuthority Host;
			Host.Port = DefaultPort;
			const size_t Colon = Authority.find(':');
			std::string_view Name = Authority;
			if (Colon != std::string_view::npos)
			{
				if (Authority.find(':', Colon + 1) != std::string_view::npos)
				{
					throw FError("the host is not a host name");
				}
				Name = Authority.substr(0, Colon);
				Host.Port = ReadPort(Authority.substr(Colon + 1));
			}
			if (Name.empty())
			{
				throw FError("the Sentry address has no host");
			}
			Host.Host = Ascii::Lower(Name);
			if (!IsHostName(Host.Host))
			{
				throw FError("the host is not a host name");
			}
			return Host;
		}

		// The host and port of an address, from what stands between @ and the first /.
		FAuthority ReadAuthority(std::string_view Authority, const std::string& Scheme)
		{
			const int DefaultPort = Scheme == "https" ? 443 : 80;
			if (!Authority.empty() && Authority.front() == '[')
			{
				return ReadBracketedAuthority(Authority, DefaultPort);
			}
			return ReadPlainAuthority(Authority, DefaultPort);
		}

		// The scheme, public key and the part after @ of a Sentry address, checked.
		struct FAddressHead
		{
			std::string Scheme{}, Key{};
			std::string_view AfterKey{};
		};

		// Reads the scheme, public key and the text after @, refusing what is wrong without ever quoting the key.
		FAddressHead ReadAddressHead(std::string_view Dsn)
		{
			const size_t SchemeEnd = Dsn.find("://");
			if (SchemeEnd == std::string_view::npos)
			{
				throw FError("the Sentry address must start with https://");
			}
			FAddressHead Head;
			Head.Scheme = Ascii::Lower(Dsn.substr(0, SchemeEnd));
			if (Head.Scheme != "https" && Head.Scheme != "http")
			{
				throw FError("the Sentry address must use https");
			}
			const std::string_view Rest = Dsn.substr(SchemeEnd + 3);
			if (Strata::HasPart(Rest, '?'))
			{
				throw FError("the Sentry address has a query");
			}
			if (Strata::HasPart(Rest, '#'))
			{
				throw FError("the Sentry address has a fragment");
			}
			const size_t AtSign = Rest.find('@');
			if (AtSign == std::string_view::npos || AtSign == 0)
			{
				throw FError("the Sentry address has no public key");
			}
			const std::string_view Key = Rest.substr(0, AtSign);
			if (Strata::HasPart(Key, ':'))
			{
				throw FError("the Sentry address has a secret; give only the public key");
			}
			for (const char Character : Key)
			{
				if (!Ascii::IsLetterOrDigit(Character))
				{
					throw FError("the public key is not letters and digits");
				}
			}
			Head.Key = std::string(Key);
			Head.AfterKey = Rest.substr(AtSign + 1);
			return Head;
		}

		// Whether a character can stand in the path before /api of a Sentry address: an unreserved address character or /.
		constexpr bool IsSentryPathCharacter(char Character) noexcept
		{
			return Ascii::IsLetterOrDigit(Character) || Character == '-' || Character == '.' || Character == '_' || Character == '~';
		}

		// Refuses a path before the project that has an empty part or a character that cannot stand in an address path.
		void CheckSentryPath(std::string_view Path)
		{
			if (Path.empty())
			{
				return;
			}
			if (Path.back() == '/')
			{
				throw FError("the Sentry address path has an empty part");
			}
			for (size_t At = 1; At < Path.size(); ++At)
			{
				if (Path.at(At) == '/')
				{
					if (Path.at(At - 1) == '/')
					{
						throw FError("the Sentry address path has an empty part");
					}
					continue;
				}
				if (!IsSentryPathCharacter(Path.at(At)))
				{
					throw FError("the Sentry address path has a character that does not belong");
				}
			}
		}

		// Reads the path before the project and the project itself from what follows the host.
		void ReadProjectAndPath(std::string_view Tail, FSentryPlace& Place)
		{
			const size_t LastSlash = Tail.rfind('/');
			const std::string_view Project = LastSlash == std::string_view::npos ? std::string_view{} : Tail.substr(LastSlash + 1);
			if (Project.empty())
			{
				throw FError("the Sentry address has no project");
			}
			for (const char Character : Project)
			{
				if (!Ascii::IsDigit(Character))
				{
					throw FError("the project is not digits");
				}
			}
			const std::string_view Path = Tail.substr(0, LastSlash);
			CheckSentryPath(Path);
			Place.Path = std::string(Path);
			Place.Project = std::string(Project);
		}

		// Whether a word with this character ends what is sent: quotes, brackets, operators and separators of paths and
		// addresses, or any byte above 0x7F.
		constexpr bool IsScrubStopCharacter(char Character) noexcept
		{
			const auto Byte = NumberCutTo<unsigned char>(Character);
			// untested: 0x7F is already a separator, and a valid UTF-8 word's first non-ASCII byte is above 0x80.
			if (Byte > 0x7F)
			{
				return true;
			}
			return Strata::HasPart(std::string_view("'\"`([{<=/\\@"), Character);
		}

		// The length of a word without the `.`, `:`, `,` or `;` kept at its end.
		constexpr size_t WordCoreEnd(std::string_view Word) noexcept
		{
			return Word.find_last_not_of(".:,;") + 1; // nothing but those: npos + 1 is 0
		}

		// Whether a word without its trailing punctuation is replaced by an ellipsis: a host, an IP address or a file
		// name (a dot or a colon between two letters or digits), three digits or more, or 20 letters and digits or more.
		bool IsPersonalWord(std::string_view Core)
		{
			size_t Digits = 0;
			size_t LettersDigits = 0;
			for (size_t At = 0; At < Core.size(); ++At)
			{
				const char Character = Core.at(At);
				if (Ascii::IsDigit(Character))
				{
					++Digits;
					++LettersDigits;
				}
				else if (Ascii::IsLetter(Character))
				{
					++LettersDigits;
				}
				// untested: a word's core never ends in . or :, which WordCoreEnd cut off, so the bound never stops it
				else if ((Character == '.' || Character == ':') && At > 0 && At + 1 < Core.size() && Ascii::IsLetterOrDigit(Core.at(At - 1)) && Ascii::IsLetterOrDigit(Core.at(At + 1)))
				{
					return true;
				}
			}
			return Digits >= NumberDigits || LettersDigits >= LongRunLetters;
		}

		// A text being scrubbed, stopped once it has the most characters that may be sent.
		struct FScrubbedText
		{
			std::string Text{};
			size_t Characters = 0;

			// Adds ASCII characters, keeping no more than the most that may be sent.
			void AddAscii(std::string_view Piece)
			{
				for (const char Character : Piece)
				{
					if (Characters >= MostScrubbedCharacters)
					{
						return;
					}
					Text += Character;
					++Characters;
				}
			}

			// Adds one ellipsis, the one character a replaced word or the stop leaves; the caller stops at the limit.
			void AddEllipsis()
			{
				Text += Ellipsis;
				++Characters;
			}
		};

		// Refuses an object that lacks one of the expected fields or has another one.
		void CheckExactFields(const nlohmann::ordered_json& Object, TListView<const std::string_view> Expected, const char* Subject)
		{
			for (const std::string_view Name : Expected)
			{
				if (!Object.contains(std::string(Name)))
				{
					throw FError(std::string(Subject) + " has no '" + std::string(Name) + "'");
				}
			}
			if (Object.size() != Expected.size())
			{
				throw FError(std::string(Subject) + " has a field that does not belong to it");
			}
		}

		// Refuses a text that is too long or not UTF-8 to keep in a crash report file.
		void CheckReportText(const std::string& Value, std::string_view Name)
		{
			if (Value.size() > MostTextBytes)
			{
				throw FError("the crash report field '" + std::string(Name) + "' is longer than 2,000 bytes");
			}
			if (!Core::IsUtf8(Value))
			{
				throw FError("the crash report field '" + std::string(Name) + "' is not valid UTF-8");
			}
		}

		// Whether an id is 32 small hexadecimal digits, as Sentry writes an event id.
		bool IsReportId(std::string_view Id)
		{
			return Id.size() == 32 && std::ranges::all_of(Id, Ascii::IsSmallHexDigit);
		}

		// Refuses a report that cannot be written in the shape of a crash report file.
		void CheckReportForWriting(const FCrashReport& Report)
		{
			if (!IsReportId(Report.Id))
			{
				throw FError("the crash report id is not 32 hex digits");
			}
			if (Report.Frames.size() > MostFrames)
			{
				throw FError("the crash report has more than 200 frames");
			}
			CheckReportText(Report.Type, "type");
			CheckReportText(Report.Message, "message");
			CheckReportText(Report.Release, "release");
			CheckReportText(Report.System, "system");
			for (const FCrashFrame& Frame : Report.Frames)
			{
				CheckReportText(Frame.Module, "module");
				CheckReportText(Frame.Function, "function");
			}
		}

		// Whether a JSON value is a whole number that fits an uint64_t, and its value.
		bool ReadUnsignedWhole(const nlohmann::ordered_json& Value, uint64_t& Number)
		{
			if (!Value.is_number_unsigned())
			{
				return false;
			}
			Number = Value.get<uint64_t>();
			return true;
		}

		// A text field of a JSON object, checked for its length and UTF-8.
		std::string ReadStoredText(const nlohmann::ordered_json& Object, const char* Name)
		{
			const nlohmann::ordered_json& Value = Object.at(std::string(Name));
			if (!Value.is_string())
			{
				throw FError(std::string("the crash report field '") + Name + "' is not text");
			}
			std::string Text = Value.get<std::string>();
			CheckReportText(Text, Name);
			return Text;
		}

		// Reads one frame object of a crash report file, refusing anything that is not exactly its shape.
		FCrashFrame ReadReportFrame(const nlohmann::ordered_json& Value)
		{
			if (!Value.is_object())
			{
				throw FError("a crash report frame is not a JSON object");
			}
			CheckExactFields(Value, FrameFieldNames, "a crash report frame");
			FCrashFrame Frame;
			Frame.Module = ReadStoredText(Value, "module");
			if (!ReadUnsignedWhole(Value.at(std::string("offset")), Frame.Offset))
			{
				throw FError("a crash report frame's 'offset' is not a non-negative whole number");
			}
			Frame.Function = ReadStoredText(Value, "function");
			return Frame;
		}

		// The last part of a module's path: its file name, without any folder that could hold a person's name.
		std::string FileNameOf(std::string_view Module)
		{
			const size_t Separator = Module.find_last_of("\\/");
			return std::string(Separator == std::string_view::npos ? Module : Module.substr(Separator + 1));
		}

		// Whether a function name may be sent: every character is an ASCII letter, a digit or one of the punctuation
		// symbols Sentry shows in a native frame; another byte keeps the name out.
		bool IsSafeFunctionName(std::string_view Function) noexcept
		{
			return !Function.empty() && std::ranges::all_of(Function, [](char Character) noexcept
			{ return Ascii::IsLetterOrDigit(Character) || Strata::HasPart(std::string_view("_:~<>,*& ()"), Character); });
		}

		// An instruction address as Sentry wants it: lowercase hexadecimal, with the 0x prefix.
		std::string HexAddress(uint64_t Offset)
		{
			return std::format("0x{:x}", Offset);
		}

		// A JSON document written without throwing over bytes that are not UTF-8: those become a replacement character.
		std::string DumpJson(const nlohmann::ordered_json& Json)
		{
			return Json.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
		}
	} // namespace

	FSentryPlace ReadSentryAddress(const std::string& Dsn)
	{
		if (Dsn.size() > MostSentryAddressCharacters)
		{
			throw FError("the Sentry address is longer than 2,000 characters");
		}
		for (const char Character : Dsn)
		{
			if (IsSpaceOrControl(Character))
			{
				throw FError("the Sentry address has a space or control character");
			}
		}
		const FAddressHead Head = ReadAddressHead(Dsn);
		const size_t Slash = Head.AfterKey.find('/');
		const FAuthority Authority = ReadAuthority(Head.AfterKey.substr(0, Slash), Head.Scheme);
		if (Head.Scheme == "http" && Authority.Host != "localhost" && Authority.Host != "127.0.0.1" && Authority.Host != "[::1]")
		{
			throw FError("http is allowed only for localhost, 127.0.0.1 and [::1]");
		}
		const std::string_view Tail = Slash == std::string_view::npos ? std::string_view{} : Head.AfterKey.substr(Slash);
		FSentryPlace Place;
		Place.Scheme = Head.Scheme;
		Place.Host = Authority.Host;
		Place.Port = Authority.Port;
		Place.PublicKey = Head.Key;
		ReadProjectAndPath(Tail, Place);
		return Place;
	}

	std::string EnvelopePath(const FSentryPlace& Place)
	{
		std::string Prefix = Place.Path;
		while (!Prefix.empty() && Prefix.back() == '/')
		{
			Prefix.pop_back();
		}
		if (!Prefix.empty() && Prefix.front() != '/')
		{
			Prefix = "/" + Prefix;
		}
		return Prefix + "/api/" + Place.Project + "/envelope/";
	}

	std::string SentryAuthorization(const FSentryPlace& Place)
	{
		return "Sentry sentry_version=7, sentry_client=strata/1.0, sentry_key=" + Place.PublicKey;
	}

	std::string EnvelopeOf(const FCrashReport& Report)
	{
		nlohmann::ordered_json Exception;
		Exception["type"] = IsSafeFunctionName(Report.Type) ? Report.Type : WithoutPersonalData(Report.Type); // a name in the code, as a frame's function
		// The error's words are never sent: no scrubber tells a person's name from a word ("no partner Ana Smith"), and
		// what failed (the type) and where (the frames) is what the owner asked Sentry for, never anybody's data (2026-12-19).
		if (!Report.Frames.empty())
		{
			nlohmann::ordered_json Frames = nlohmann::ordered_json::array();
			for (const auto& Frame : std::views::reverse(Report.Frames))
			{
				nlohmann::ordered_json One;
				One["package"] = FileNameOf(Frame.Module);
				if (IsSafeFunctionName(Frame.Function))
				{
					One["function"] = Frame.Function;
				}
				One["instruction_addr"] = HexAddress(Frame.Offset);
				Frames.push_back(std::move(One));
			}
			nlohmann::ordered_json Stacktrace;
			Stacktrace["frames"] = std::move(Frames);
			Exception["stacktrace"] = std::move(Stacktrace);
		}
		nlohmann::ordered_json Values = nlohmann::ordered_json::array();
		Values.push_back(std::move(Exception));
		nlohmann::ordered_json ExceptionField;
		ExceptionField["values"] = std::move(Values);
		// Judgement: System goes in Sentry's os context as the operating system's name; it is not scrubbed, being a
		// description of the build rather than words of an error.
		nlohmann::ordered_json OperatingSystem;
		OperatingSystem["name"] = Report.System;
		nlohmann::ordered_json Contexts;
		Contexts["os"] = std::move(OperatingSystem);
		nlohmann::ordered_json Event;
		Event["event_id"] = Report.Id;
		Event["timestamp"] = Report.When;
		Event["platform"] = "native";
		Event["level"] = "fatal";
		if (!Report.Release.empty())
		{ // of an end without a word nobody knows it
			Event["release"] = Report.Release;
		}
		Event["contexts"] = std::move(Contexts);
		Event["exception"] = std::move(ExceptionField);
		const std::string Payload = DumpJson(Event);
		nlohmann::ordered_json Header;
		Header["event_id"] = Report.Id;
		nlohmann::ordered_json Item;
		Item["type"] = "event";
		Item["length"] = Payload.size();
		return DumpJson(Header) + "\n" + DumpJson(Item) + "\n" + Payload + "\n";
	}

	std::string WithoutPersonalData(std::string Text)
	{
		if (!Core::IsUtf8(Text))
		{
			return std::string(Ellipsis);
		}
		FScrubbedText Out;
		size_t At = 0;
		while (At < Text.size() && Out.Characters < MostScrubbedCharacters)
		{
			if (IsSpaceOrControl(Text.at(At)))
			{
				while (At < Text.size() && IsSpaceOrControl(Text.at(At)))
				{
					++At;
				}
				Out.AddAscii(" ");
				continue;
			}
			const size_t Start = At;
			bool bStops = false;
			while (At < Text.size() && !IsSpaceOrControl(Text.at(At)))
			{
				bStops = bStops || IsScrubStopCharacter(Text.at(At));
				++At;
			}
			const std::string_view Word = std::string_view(Text).substr(Start, At - Start);
			if (bStops)
			{
				Out.AddEllipsis();
				break;
			}
			const size_t CoreEnd = WordCoreEnd(Word);
			const std::string_view Core = Word.substr(0, CoreEnd);
			if (IsPersonalWord(Core))
			{
				Out.AddEllipsis();
			}
			else
			{
				Out.AddAscii(Core);
			}
			Out.AddAscii(Word.substr(CoreEnd));
		}
		return Out.Text;
	}

	std::string ReportAsText(const FCrashReport& Report)
	{
		CheckReportForWriting(Report);
		nlohmann::ordered_json Frames = nlohmann::ordered_json::array();
		for (const FCrashFrame& Frame : Report.Frames)
		{
			nlohmann::ordered_json One;
			One["module"] = Frame.Module;
			One["offset"] = Frame.Offset;
			One["function"] = Frame.Function;
			Frames.push_back(std::move(One));
		}
		nlohmann::ordered_json Out;
		Out["id"] = Report.Id;
		Out["when"] = Report.When;
		Out["type"] = Report.Type;
		Out["message"] = Report.Message;
		Out["release"] = Report.Release;
		Out["system"] = Report.System;
		Out["frames"] = std::move(Frames);
		std::string Text = Out.dump();
		if (Text.size() > MostReportBytes)
		{
			throw FError("the crash report text is more than 1 MB");
		}
		return Text;
	}

	FCrashReport ReportFromText(const std::string& Text)
	{
		if (Text.size() > MostReportBytes)
		{
			throw FError("the crash report text is more than 1 MB");
		}
		// fuzzed: CrashReport
		const nlohmann::ordered_json Json = Core::ReadOutsideJson(Text);
		if (Json.is_discarded())
		{
			throw FError("the crash report text is not valid JSON");
		}
		if (!Json.is_object())
		{
			throw FError("the crash report text is not a JSON object");
		}
		CheckExactFields(Json, ReportFieldNames, "the crash report");
		const nlohmann::ordered_json& IdValue = Json.at(std::string("id"));
		if (!IdValue.is_string() || !IsReportId(IdValue.get<std::string>()))
		{
			throw FError("the crash report id is not 32 hex digits");
		}
		FCrashReport Report;
		Report.Id = IdValue.get<std::string>();
		const std::optional<int64_t> When = Core::WholeNumberIn(Json.at(std::string("when")));
		if (!When)
		{
			throw FError("the crash report 'when' is not a whole number in range");
		}
		Report.When = *When;
		Report.Type = ReadStoredText(Json, "type");
		Report.Message = ReadStoredText(Json, "message");
		Report.Release = ReadStoredText(Json, "release");
		Report.System = ReadStoredText(Json, "system");
		const nlohmann::ordered_json& Frames = Json.at(std::string("frames"));
		if (!Frames.is_array())
		{
			throw FError("the crash report 'frames' is not a list");
		}
		if (Frames.size() > MostFrames)
		{
			throw FError("the crash report has more than 200 frames");
		}
		Report.Frames.reserve(Frames.size());
		for (const nlohmann::ordered_json& One : Frames)
		{
			Report.Frames.push_back(ReadReportFrame(One));
		}
		return Report;
	}
} // namespace Strata::Crashes
