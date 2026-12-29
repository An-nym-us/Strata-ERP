// Crash reports for Sentry (src/crashes/CrashReport.h): the shapes kept, the address of a server and its envelope,
// the taking out of personal data, and the JSON file written and read again.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "crashes/CrashReport.h"
#include "worlds/FixedText.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Crashes;

namespace
{
	constexpr FFixedText ValidId = "0123456789abcdef0123456789abcdef";

	// A report with every field filled in plainly, for a test to change what it watches.
	FCrashReport BasicReport()
	{
		FCrashReport Report;
		Report.Id = ValidId;
		Report.When = 1700000000;
		Report.Type = "Crash";
		Report.Message = "something failed";
		Report.Release = "strata 1.0";
		Report.System = "Windows 11";
		return Report;
	}

	// Whether two reports hold the same words, time and frames in the same order.
	bool SameReport(const FCrashReport& Left, const FCrashReport& Right) noexcept
	{
		if (Left.Id != Right.Id || Left.When != Right.When || Left.Type != Right.Type || Left.Message != Right.Message || Left.Release != Right.Release || Left.System != Right.System || Left.Frames.size() != Right.Frames.size())
		{
			return false;
		}
		for (size_t At = 0; At < Left.Frames.size(); ++At)
		{
			const FCrashFrame& One = Left.Frames.at(At);
			const FCrashFrame& Two = Right.Frames.at(At);
			if (One.Module != Two.Module || One.Offset != Two.Offset || One.Function != Two.Function)
			{
				return false;
			}
		}
		return true;
	}

	// The message of a refusal, or nothing when the call did not refuse.
	std::string RefusalOf(const std::function<void()>& Action)
	{
		try
		{
			Action();
		}
		catch (const FError& Error)
		{
			return Error.what();
		}
		return {};
	}

	// Whether the call refuses with a message naming the reason and repeating none of the hidden words.
	bool Refuses(const std::function<void()>& Action, std::string_view Says, std::initializer_list<std::string_view> Hidden = {})
	{
		const std::string Message = RefusalOf(Action);
		if (Message.find(Says) == std::string::npos)
		{
			std::cout << "  refusal '" << Message << "' does not say '" << Says << "'\n";
			return false;
		}
		for (const std::string_view Word : Hidden)
		{
			if (!Word.empty() && Message.find(Word) != std::string::npos)
			{
				std::cout << "  refusal '" << Message << "' repeats a hidden word\n";
				return false;
			}
		}
		return true;
	}

	// How many UTF-8 characters a valid text holds.
	size_t CharactersOf(const std::string& Text) noexcept
	{
		size_t Count = 0;
		for (const char Character : Text)
		{
			Count += static_cast<size_t>((NumberCutTo<unsigned char>(Character) & 0xC0U) != 0x80U);
		}
		return Count;
	}

	// The lines of an envelope, without their line ends.
	std::vector<std::string> EnvelopeLines(const std::string& Envelope)
	{
		std::vector<std::string> Lines;
		size_t At = 0;
		while (At < Envelope.size())
		{
			const size_t End = Envelope.find('\n', At);
			Lines.push_back(Envelope.substr(At, End == std::string::npos ? std::string::npos : End - At));
			if (End == std::string::npos)
			{
				break;
			}
			At = End + 1;
		}
		return Lines;
	}

	// The three JSON documents of an envelope.
	struct FEnvelopeJson
	{
		FJsonDoc Header{}, Item{}, Event{};
	};

	// Parses the two header lines and the payload of an envelope, checking the common shape and the payload length.
	FEnvelopeJson ParseEnvelope(const std::string& Envelope)
	{
		FEnvelopeJson Out;
		CHECK(!Envelope.empty() && Envelope.back() == '\n');
		const std::vector<std::string> Lines = EnvelopeLines(Envelope);
		CHECK_EQ(Lines.size(), size_t{3});
		if (Lines.size() != 3)
		{
			return Out;
		}
		Out.Header = FJsonDoc::parse(Lines.at(0));
		Out.Item = FJsonDoc::parse(Lines.at(1));
		Out.Event = FJsonDoc::parse(Lines.at(2));
		CHECK(Out.Header.is_object());
		CHECK(Out.Item.is_object());
		CHECK(Out.Event.is_object());
		CHECK(!Out.Header.contains("dsn"));
		CHECK_EQ(Out.Header.size(), size_t{1});
		CHECK(Out.Item.contains("type"));
		CHECK(Out.Item.contains("length"));
		CHECK_EQ(Out.Item.size(), size_t{2});
		CHECK_EQ(Out.Item.at("length").get<size_t>(), Lines.at(2).size());
		CHECK_EQ(Out.Item.at("type").get<std::string>(), "event");
		CHECK_EQ(Out.Header.at("event_id").get<std::string>(), Out.Event.at("event_id").get<std::string>());
		return Out;
	}

	void CrashesCrashReportTestsEach()
	{
		Run("crash reports: a frame and a report hold what a crash was, with frames innermost first", []
		{
			const FCrashFrame Inner{.Module = "strata.exe", .Offset = 0x1234, .Function = "CrashHere"};
			const FCrashFrame Outer{.Module = "/opt/strata/libstrata.so", .Offset = 0, .Function = ""};
			CHECK_EQ(Inner.Module, "strata.exe");
			CHECK_EQ(Inner.Offset, uint64_t{0x1234});
			CHECK_EQ(Inner.Function, "CrashHere");
			CHECK(Outer.Function.empty());
			FCrashReport Report;
			Report.Id = ValidId;
			Report.When = -42;
			Report.Type = "AccessViolation";
			Report.Message = "read at an address that was not mapped";
			Report.Release = "strata 1.0";
			Report.System = "Linux";
			Report.Frames = {Inner, Outer};
			CHECK_EQ(Report.Id, ValidId);
			CHECK_EQ(Report.When, int64_t{-42});
			CHECK_EQ(Report.Type, "AccessViolation");
			CHECK_EQ(Report.Message, "read at an address that was not mapped");
			CHECK_EQ(Report.Release, "strata 1.0");
			CHECK_EQ(Report.System, "Linux");
			CHECK_EQ(Report.Frames.size(), size_t{2});
			CHECK_EQ(Report.Frames.front().Function, "CrashHere");
			CHECK_EQ(Report.Frames.back().Module, "/opt/strata/libstrata.so");
		});

		Run("crash reports: a Sentry address is read, and refuses what is wrong without repeating the key", []
		{
			struct FGoodAddress
			{
				std::string Dsn, Scheme, Host;
				int Port;
				std::string Path, PublicKey, Project;
			};
			const std::vector<FGoodAddress> Good = {
				{.Dsn = "https://abc123@sentry.example.com/42", .Scheme = "https", .Host = "sentry.example.com", .Port = 443, .Path = "", .PublicKey = "abc123", .Project = "42"},
				{.Dsn = "https://abc123@sentry.example.com:8443/sentry/42", .Scheme = "https", .Host = "sentry.example.com", .Port = 8443, .Path = "/sentry", .PublicKey = "abc123", .Project = "42"},
				{.Dsn = "https://abc123@sentry.example.com/monitoring/errors/7", .Scheme = "https", .Host = "sentry.example.com", .Port = 443, .Path = "/monitoring/errors", .PublicKey = "abc123", .Project = "7"},
				{.Dsn = "HTTPS://AbC123@Sentry.Example.COM/7", .Scheme = "https", .Host = "sentry.example.com", .Port = 443, .Path = "", .PublicKey = "AbC123", .Project = "7"},
				{.Dsn = "https://12345@host:1/0", .Scheme = "https", .Host = "host", .Port = 1, .Path = "", .PublicKey = "12345", .Project = "0"},
				{.Dsn = "https://abc123@host:65535/9", .Scheme = "https", .Host = "host", .Port = 65535, .Path = "", .PublicKey = "abc123", .Project = "9"},
				{.Dsn = "http://abc123@localhost/1", .Scheme = "http", .Host = "localhost", .Port = 80, .Path = "", .PublicKey = "abc123", .Project = "1"},
				{.Dsn = "http://abc123@127.0.0.1:8080/1", .Scheme = "http", .Host = "127.0.0.1", .Port = 8080, .Path = "", .PublicKey = "abc123", .Project = "1"},
				{.Dsn = "http://abc123@[::1]/1", .Scheme = "http", .Host = "[::1]", .Port = 80, .Path = "", .PublicKey = "abc123", .Project = "1"},
				{.Dsn = "https://abc123@[2001:DB8::1]:9443/x-y_z.~1/2", .Scheme = "https", .Host = "[2001:db8::1]", .Port = 9443, .Path = "/x-y_z.~1", .PublicKey = "abc123", .Project = "2"},
				{.Dsn = "https://abc123@[::ffff:192.0.2.1]/2", .Scheme = "https", .Host = "[::ffff:192.0.2.1]", .Port = 443, .Path = "", .PublicKey = "abc123", .Project = "2"},
				{.Dsn = "https://abc123@AZ.example/1", .Scheme = "https", .Host = "az.example", .Port = 443, .Path = "", .PublicKey = "abc123", .Project = "1"},
				{.Dsn = "https://abc123@sentry-ingest.example/1", .Scheme = "https", .Host = "sentry-ingest.example", .Port = 443, .Path = "", .PublicKey = "abc123", .Project = "1"},
				{.Dsn = "https://abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@host/1", .Scheme = "https", .Host = "host", .Port = 443, .Path = "", .PublicKey = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", .Project = "1"},
			};
			for (const FGoodAddress& One : Good)
			{
				const FSentryPlace Place = ReadSentryAddress(One.Dsn);
				CHECK_EQ(Place.Scheme, One.Scheme);
				CHECK_EQ(Place.Host, One.Host);
				CHECK_EQ(Place.Port, One.Port);
				CHECK_EQ(Place.Path, One.Path);
				CHECK_EQ(Place.PublicKey, One.PublicKey);
				CHECK_EQ(Place.Project, One.Project);
			}
			const std::string Key = "UniqueKey987";
			struct FBadAddress
			{
				std::string Dsn;
				const char* Says;
			};
			const std::vector<FBadAddress> Bad = {
				{.Dsn = "ftp://" + Key + "@host/1", .Says = "must use https"},
				{.Dsn = Key + "@host/1", .Says = "must start with https"},
				{.Dsn = "", .Says = "must start with https"},
				{.Dsn = "https://host/1", .Says = "no public key"},
				{.Dsn = "https://" + Key + "/1", .Says = "no public key"},
				{.Dsn = "https://@host/1", .Says = "no public key"},
				{.Dsn = "https://" + Key + "_extra@host/1", .Says = "not letters and digits"},
				{.Dsn = "https://UniqueKey987-bad@host/1", .Says = "not letters and digits"},
				{.Dsn = "https://" + Key + "@:443/1", .Says = "no host"},
				{.Dsn = "https://" + Key + "@/1", .Says = "no host"},
				{.Dsn = "https://" + Key + "@host/abc", .Says = "project is not digits"},
				{.Dsn = "https://" + Key + "@host/12x", .Says = "project is not digits"},
				{.Dsn = "https://" + Key + "@host", .Says = "no project"},
				{.Dsn = "https://" + Key + "@host/", .Says = "no project"},
				{.Dsn = "https://" + Key + "@host/1 ", .Says = "space or control"},
				{.Dsn = "https://" + Key + "@host/1\n", .Says = "space or control"},
				{.Dsn = "https://" + Key + "@host/1\t", .Says = "space or control"},
				{.Dsn = "https://" + Key + "@host/1?key=value", .Says = "has a query"},
				{.Dsn = "https://" + Key + "@host/1#fragment", .Says = "has a fragment"},
				{.Dsn = "https://" + Key + "@host:0/1", .Says = "outside 1 to 65535"},
				{.Dsn = "https://" + Key + "@host:65536/1", .Says = "outside 1 to 65535"},
				{.Dsn = "https://" + Key + "@host:999999999999999999999/1", .Says = "outside 1 to 65535"},
				{.Dsn = "https://" + Key + "@host:/1", .Says = "port is missing"},
				{.Dsn = "https://" + Key + "@host:12a/1", .Says = "port is not a number"},
				{.Dsn = "https://" + Key + "@host:-1/1", .Says = "port is not a number"},
				{.Dsn = "http://" + Key + "@example.com/1", .Says = "http is allowed only"},
				{.Dsn = "http://" + Key + "@localhost.example.com/1", .Says = "http is allowed only"},
				{.Dsn = "https://" + Key + "@host_name/1", .Says = "host is not a host name"},
				{.Dsn = "https://" + Key + "@-bad.example/1", .Says = "host is not a host name"},
				{.Dsn = "https://" + Key + "@bad-.example/1", .Says = "host is not a host name"},
				{.Dsn = "https://" + Key + "@host../1", .Says = "host is not a host name"},
				{.Dsn = "https://" + Key + "@[::1/1", .Says = "no closing bracket"},
				{.Dsn = "https://" + Key + "@[gg::1]/1", .Says = "not an IPv6 address"},
				{.Dsn = "https://" + Key + "@[]/1", .Says = "not an IPv6 address"},
				{.Dsn = "https://" + Key + "@[123]/1", .Says = "not an IPv6 address"},
				{.Dsn = "https://" + Key + "@2001:db8::1/1", .Says = "host is not a host name"},
				{.Dsn = "https://" + Key + "@[::1]x/1", .Says = "host is not a host name"},
				{.Dsn = "https://" + Key + "@host//1", .Says = "path has an empty part"},
				{.Dsn = "https://" + Key + "@host/a//1", .Says = "path has an empty part"},
				{.Dsn = "https://" + Key + "@host/a//b/1", .Says = "path has an empty part"},
				{.Dsn = "https://" + Key + "@host/a$b/1", .Says = "path has a character that does not belong"},
				{.Dsn = "https://" + Key + "@host/1\x7F", .Says = "space or control"},
			};
			for (const FBadAddress& One : Bad)
			{
				CHECK(Refuses([&]
				{ ReadSentryAddress(One.Dsn); }, One.Says, {Key}));
			}
			const std::string Secret = "HiddenSecret";
			CHECK(Refuses([&]
			{ ReadSentryAddress("https://" + Key + ":" + Secret + "@host/1"); }, "has a secret", {Key, Secret}));
			const std::string LongKey(1985, 'a');
			const std::string Longest = "https://" + LongKey + "@host/1";
			CHECK_EQ(Longest.size(), size_t{2000});
			const FSentryPlace LongPlace = ReadSentryAddress(Longest);
			CHECK_EQ(LongPlace.PublicKey, LongKey);
			CHECK_EQ(LongPlace.Project, "1");
			const std::string TooLong = "https://" + LongKey + "a@host/1";
			CHECK_EQ(TooLong.size(), size_t{2001});
			CHECK(Refuses([&]
			{ ReadSentryAddress(TooLong); }, "longer than 2,000 characters", {LongKey}));
			const std::string Host253(253, 'h');
			const FSentryPlace LongHost = ReadSentryAddress("https://abc123@" + Host253 + "/1");
			CHECK_EQ(LongHost.Host, Host253);
			const std::string Host254(254, 'h');
			CHECK(Refuses([&]
			{ ReadSentryAddress("https://abc123@" + Host254 + "/1"); }, "host is not a host name"));
		});

		Run("crash reports: the envelope path and authorization name the project and the public key", []
		{
			const FSentryPlace Plain = ReadSentryAddress("https://key123@sentry.example.com/42");
			CHECK_EQ(EnvelopePath(Plain), "/api/42/envelope/");
			CHECK_EQ(SentryAuthorization(Plain), "Sentry sentry_version=7, sentry_client=strata/1.0, sentry_key=key123");
			const FSentryPlace Prefix = ReadSentryAddress("https://key123@sentry.example.com:8443/company/sentry/42");
			CHECK_EQ(EnvelopePath(Prefix), "/company/sentry/api/42/envelope/");
			CHECK_EQ(SentryAuthorization(Prefix), "Sentry sentry_version=7, sentry_client=strata/1.0, sentry_key=key123");
			const FSentryPlace Local = ReadSentryAddress("http://another456@localhost:8080/7");
			CHECK_EQ(EnvelopePath(Local), "/api/7/envelope/");
			CHECK_EQ(SentryAuthorization(Local), "Sentry sentry_version=7, sentry_client=strata/1.0, sentry_key=another456");
			CHECK(!Strata::HasPart(SentryAuthorization(Local), "sentry_secret"));
			CHECK(Strata::HasPart(SentryAuthorization(Local), "another456"));
			const FSentryPlace Trailing{.Scheme = "https", .Host = "host", .Port = 443, .Path = "/base/", .PublicKey = "key123", .Project = "9"};
			CHECK_EQ(EnvelopePath(Trailing), "/base/api/9/envelope/");
			const FSentryPlace NoSlash{.Scheme = "https", .Host = "host", .Port = 443, .Path = "base", .PublicKey = "key123", .Project = "9"};
			CHECK_EQ(EnvelopePath(NoSlash), "/base/api/9/envelope/");
			const FSentryPlace Bare{.Scheme = "https", .Host = "host", .Port = 443, .Path = "", .PublicKey = "key123", .Project = "9"};
			CHECK_EQ(EnvelopePath(Bare), "/api/9/envelope/");
		});

		Run("crash reports: an envelope holds one fatal native event with its frames outermost first", []
		{
			FCrashReport Report = BasicReport();
			Report.When = 1700000000;
			Report.Type = "Crash 'alice' 500"; // not a name in the code: its words are scrubbed
			Report.Message = "failed for 'alice' at 1234";
			Report.Release = "strata@1.0+build";
			Report.System = "Windows 11";
			Report.Frames = {
				{.Module = R"(D:\tools\alice\bin\strata.exe)", .Offset = 0x1a2b, .Function = "CrashHere"},
				{.Module = "/opt/strata/lib/libstrata.so", .Offset = 0, .Function = ""},
			};
			const FEnvelopeJson Envelope = ParseEnvelope(EnvelopeOf(Report));
			CHECK_EQ(Envelope.Header.at("event_id").get<std::string>(), Report.Id);
			CHECK_EQ(Envelope.Event.at("event_id").get<std::string>(), Report.Id);
			CHECK_EQ(Envelope.Event.at("timestamp").get<int64_t>(), Report.When);
			CHECK_EQ(Envelope.Event.at("platform").get<std::string>(), "native");
			CHECK_EQ(Envelope.Event.at("level").get<std::string>(), "fatal");
			CHECK_EQ(Envelope.Event.at("release").get<std::string>(), Report.Release);
			CHECK_EQ(Envelope.Event.at("contexts").at("os").at("name").get<std::string>(), Report.System);
			const FJsonDoc& Exception = Envelope.Event.at("exception").at("values").at(0);
			CHECK_EQ(Exception.at("type").get<std::string>(), "Crash …");
			CHECK(!Exception.contains("value"));  // the error's words stay on the server
			Report.Type = "class Strata::FError"; // a name in the code goes as it is
			CHECK_EQ(ParseEnvelope(EnvelopeOf(Report)).Event.at("exception").at("values").at(0).at("type").get<std::string>(), "class Strata::FError");
			const FJsonDoc& Frames = Exception.at("stacktrace").at("frames");
			CHECK_EQ(Frames.size(), size_t{2});
			CHECK_EQ(Frames.at(0).at("package").get<std::string>(), "libstrata.so");
			CHECK(!Frames.at(0).contains("function"));
			CHECK_EQ(Frames.at(0).at("instruction_addr").get<std::string>(), "0x0");
			CHECK_EQ(Frames.at(0).size(), size_t{2});
			CHECK_EQ(Frames.at(1).at("package").get<std::string>(), "strata.exe");
			CHECK_EQ(Frames.at(1).at("function").get<std::string>(), "CrashHere");
			CHECK_EQ(Frames.at(1).at("instruction_addr").get<std::string>(), "0x1a2b");
			CHECK_EQ(Frames.at(1).size(), size_t{3});
			FCrashReport const EmptyReport = BasicReport();
			const FEnvelopeJson EmptyEnvelope = ParseEnvelope(EnvelopeOf(EmptyReport));
			const FJsonDoc& EmptyException = EmptyEnvelope.Event.at("exception").at("values").at(0);
			CHECK(!EmptyException.contains("stacktrace"));
			FCrashReport OneFrame = BasicReport();
			OneFrame.Frames = {{.Module = R"(D:\tools\alice\one.dll)", .Offset = 16, .Function = "Only"}};
			const FEnvelopeJson OneEnvelope = ParseEnvelope(EnvelopeOf(OneFrame));
			const FJsonDoc& OneFrames = OneEnvelope.Event.at("exception").at("values").at(0).at("stacktrace").at("frames");
			CHECK_EQ(OneFrames.size(), size_t{1});
			CHECK_EQ(OneFrames.at(0).at("package").get<std::string>(), "one.dll");
			CHECK_EQ(OneFrames.at(0).at("function").get<std::string>(), "Only");
			CHECK_EQ(OneFrames.at(0).at("instruction_addr").get<std::string>(), "0x10");
			FCrashReport SafeFunction = BasicReport();
			SafeFunction.Frames = {{.Module = "safe.dll", .Offset = 1, .Function = "aZ09_:~<>,*& ()"}};
			const FEnvelopeJson SafeEnvelope = ParseEnvelope(EnvelopeOf(SafeFunction));
			const FJsonDoc& SafeFrames = SafeEnvelope.Event.at("exception").at("values").at(0).at("stacktrace").at("frames");
			CHECK_EQ(SafeFrames.at(0).at("function").get<std::string>(), "aZ09_:~<>,*& ()");
			const std::vector<std::string> UnsafeFunctions = {
				"",
				"bad-name",
				"bad.name",
				"bad?name",
				"bad#name",
				"bad!name",
				"bad%name",
				"bad+name",
				"bad=name",
				"bad/name",
				"bad\\name",
				"bad@name",
				"bad'name",
				R"case(bad"name)case",
				R"case(bad`name)case",
				"bad[name]",
				"bad{name}",
				"bad;name",
				"bad|name",
				"bad$name",
				"bad^name",
				"bad\nname",
				"bad\tname",
				"café",
			};
			for (const std::string& Function : UnsafeFunctions)
			{
				FCrashReport Unsafe = BasicReport();
				Unsafe.Frames = {{.Module = "m.dll", .Offset = 1, .Function = Function}};
				const FEnvelopeJson UnsafeEnvelope = ParseEnvelope(EnvelopeOf(Unsafe));
				const FJsonDoc& UnsafeFrames = UnsafeEnvelope.Event.at("exception").at("values").at(0).at("stacktrace").at("frames");
				CHECK_EQ(UnsafeFrames.at(0).size(), size_t{2});
				CHECK(!UnsafeFrames.at(0).contains("function"));
			}
			for (const size_t Count : {size_t{200}, size_t{201}})
			{
				FCrashReport Many = BasicReport();
				for (size_t Index = 0; Index < Count; ++Index)
				{
					Many.Frames.push_back({.Module = "m" + std::to_string(Index) + ".dll", .Offset = Index, .Function = "f" + std::to_string(Index)});
				}
				const FEnvelopeJson Parsed = ParseEnvelope(EnvelopeOf(Many));
				const FJsonDoc& ManyFrames = Parsed.Event.at("exception").at("values").at(0).at("stacktrace").at("frames");
				CHECK_EQ(ManyFrames.size(), Count);
				CHECK_EQ(ManyFrames.at(0).at("package").get<std::string>(), "m" + std::to_string(Count - 1) + ".dll");
				CHECK_EQ(ManyFrames.at(Count - 1).at("package").get<std::string>(), "m0.dll");
			}
		});

		Run("crash reports: personal data is taken out of error words", []
		{
			const std::vector<std::pair<std::string, std::string>> Cases = {
				{"plain words stay", "plain words stay"},
				{"out of memory", "out of memory"},
				{"out   of\tmemory\nnow", "out of memory now"},
				{"  padded   text  ", " padded text "},
				{"   ", " "},
				{R"case(relation "res_partner" does not exist)case", "relation …"},
				{"don't delete 'Bob Smith'", "…"},
				{R"case(invalid input: "a"Bob Smith"b")case", "invalid input: …"},
				{"Failing row contains (12, Bob Smith, x)", "Failing row contains …"},
				{"Key (email)=(bob)", "Key …"},
				{"cannot open C:\\Users\\Bob Smith", "cannot open …"},
				{"/srv/files/Bob Smith.pdf", "…"},
				{"connection from 10.0.0.7", "connection from …"},
				{"no answer from mail.smithfamily.example", "no answer from …"},
				{R"case(relation »Bob Smith« does not exist)case", "relation …"},
				{R"case(relation « Bob Smith » does not exist)case", "relation …"},
				{R"case(Spalte »name« ist ungültig)case", "Spalte …"},
				{R"case(colonne «nom» inconnue)case", "colonne …"},
				{"before 'x' after", "before …"},
				{R"case(before "x" after)case", "before …"},
				{R"case(before `x` after)case", "before …"},
				{"before (x) after", "before …"},
				{"before [x] after", "before …"},
				{"before {x} after", "before …"},
				{"before <x> after", "before …"},
				{"before x=y after", "before …"},
				{"before x/y after", "before …"},
				{R"case(before x\y after)case", "before …"},
				{"before x@y after", "before …"},
				{"before café after", "before …"},
				{"safe bad word Qzorblat/x after", "safe bad word …"},
				{"closing ) ] } > stay", "closing ) ] } > stay"},
				{"deadlock detected: process 88123 waits", "deadlock detected: process … waits"},
				{"Error 404 while reading row 12", "Error … while reading row 12"},
				{"order 123456 done", "order … done"},
				{"three digits 100 and more 9999", "three digits … and more …"},
				{"code 42 stays", "code 42 stays"},
				{"short abcdefghijklmnopqrs stays", "short abcdefghijklmnopqrs stays"},
				{"long abcdefghijklmnopqrst goes", "long … goes"},
				{"word abcdefghij1234567890x ends", "word … ends"},
				{"word abcdefghijklmnopqr12 ends", "word … ends"},
				{"abc12x stays", "abc12x stays"},
				{"abc123x goes", "… goes"},
				{".abc stays", ".abc stays"},
				{":abc stays", ":abc stays"},
				{"keep a-.b here", "keep a-.b here"},
				{"keep a.-b here", "keep a.-b here"},
				{"host example.com is down", "host … is down"},
				{"ip 10.0.0.7 seen", "ip … seen"},
				{"file report.txt saved", "file … saved"},
				{"port host:5432 open", "port … open"},
				{"version a:1 ok", "version … ok"},
				{"time 12:34:56 ok", "time … ok"},
				{"ratio a:b ok", "ratio … ok"},
				{"A:B ratio", "… ratio"},
				{"trailing detected: stays", "trailing detected: stays"},
				{"trailing comma, stays", "trailing comma, stays"},
				{"still comma, word", "still comma, word"},
				{"dots ... and .. stay", "dots ... and .. stay"},
				{"semicolon foo; bar", "semicolon foo; bar"},
				{"trailing colon : here", "trailing colon : here"},
				{"address 10.0.0.7, failed", "address …, failed"},
				{"port host:5432. open", "port …. open"},
				{"end period 123.", "end period …."},
				{"double trailing 123,;", "double trailing …,;"},
				{"list a,b ok", "list a,b ok"},
				{"word with-dash stays", "word with-dash stays"},
				{"long-with-hyphens abcdefghij-klmnopqrst ends", "long-with-hyphens … ends"},
				{"token underscore_no_stop stays", "token underscore_no_stop stays"},
				{"under_score tokens stay", "under_score tokens stay"},
			};
			for (const auto& [Given, Expected] : Cases)
			{
				const std::string Clean = WithoutPersonalData(Given);
				CHECK_EQ(Clean, Expected);
				CHECK(CharactersOf(Clean) <= 300);
				for (const char Character : Clean)
				{
					if (Character != '\xE2' && Character != '\x80' && Character != '\xA6')
					{
						CHECK(!Strata::HasPart(std::string_view("'\"`([{<=/\\@"), Character));
					}
				}
			}
			CHECK_EQ(WithoutPersonalData(""), "");
			std::string Invalid = "before ";
			Invalid.push_back(NumberCutTo<char>(0xFF));
			Invalid += " after";
			CHECK_EQ(WithoutPersonalData(Invalid), "…");
			CHECK_EQ(WithoutPersonalData("\xC0\xAF"), "…");
			CHECK_EQ(WithoutPersonalData("\x80"), "…");
			const std::string AtLimit(300, '!');
			CHECK_EQ(WithoutPersonalData(AtLimit), AtLimit);
			const std::string OverLimit(301, '!');
			CHECK_EQ(WithoutPersonalData(OverLimit), AtLimit);
			const std::string EllipsisAtLimit = std::string(298, '!') + " 123 x";
			CHECK_EQ(WithoutPersonalData(EllipsisAtLimit), std::string(298, '!') + " …");
			CHECK_EQ(CharactersOf(WithoutPersonalData(EllipsisAtLimit)), size_t{300});
			const std::string EllipsisPastLimit = std::string(299, '!') + " 123";
			CHECK_EQ(WithoutPersonalData(EllipsisPastLimit), std::string(299, '!') + " ");
		});

		Run("crash reports: a name after a quote, bracket, equals sign, slash or at sign is not in the envelope", []
		{
			const std::vector<std::string> Sentences = {
				R"case(relation "Qzorblat" does not exist)case",
				R"case(invalid input: "a"Qzorblat"b")case",
				"don't delete 'Qzorblat Smith'",
				"Failing row contains (12, Qzorblat, x)",
				"list [Qzorblat, x] is too long",
				"value = Qzorblat was refused",
				"Key (email)=Qzorblat",
				"cannot open /srv/files/Qzorblat.pdf",
				"cannot open C:\\Users\\Qzorblat",
				"rejected for Qzorblat@example.com",
			};
			CHECK_EQ(Sentences.size(), size_t{10});
			for (const std::string& Sentence : Sentences)
			{
				FCrashReport Report = BasicReport();
				Report.Message = Sentence;
				const std::string Envelope = EnvelopeOf(Report);
				CHECK(!Strata::HasPart(Envelope, "Qzorblat"));
				CHECK(!Strata::HasPart(WithoutPersonalData(Sentence), "Qzorblat"));
			}
			// A name the scrubber cannot tell from a word: the error's words are not in the envelope at all.
			FCrashReport Plain = BasicReport();
			Plain.Message = "no partner Qzorblat Smith";
			CHECK(!Strata::HasPart(EnvelopeOf(Plain), "Qzorblat") && Strata::HasPart(WithoutPersonalData(Plain.Message), "Qzorblat"));
		});
		Run("crash reports: a report is written as JSON and read back, and damaged text is refused", []
		{
			FCrashReport Report = BasicReport();
			Report.When = -1700000000;
			Report.Type = "CrashReport";
			Report.Message = "line one\nline \"two\" \\ café 😀";
			Report.Release = "strata@1.0+build";
			Report.System = "Windows 11";
			Report.Frames = {{.Module = R"(C:\Program Files\Strata\strata.exe)", .Offset = 0x1a2b, .Function = "main"}, {.Module = "", .Offset = 0, .Function = ""}, {.Module = "big.dll", .Offset = std::numeric_limits<uint64_t>::max(), .Function = "largest"}};
			const std::string Text = ReportAsText(Report);
			CHECK(Core::IsUtf8(Text));
			const FJsonDoc Json = FJsonDoc::parse(Text);
			CHECK(Json.is_object());
			CHECK_EQ(Json.size(), size_t{7});
			CHECK_EQ(Json.at("id").get<std::string>(), ValidId);
			CHECK_EQ(Json.at("when").get<int64_t>(), Report.When);
			CHECK_EQ(Json.at("type").get<std::string>(), Report.Type);
			CHECK_EQ(Json.at("message").get<std::string>(), Report.Message);
			CHECK_EQ(Json.at("release").get<std::string>(), Report.Release);
			CHECK_EQ(Json.at("system").get<std::string>(), Report.System);
			CHECK_EQ(Json.at("frames").size(), size_t{3});
			CHECK_EQ(Json.at("frames").at(0).size(), size_t{3});
			CHECK_EQ(Json.at("frames").at(0).at("module").get<std::string>(), "C:\\Program Files\\Strata\\strata.exe");
			CHECK_EQ(Json.at("frames").at(0).at("offset").get<uint64_t>(), uint64_t{0x1a2b});
			CHECK_EQ(Json.at("frames").at(0).at("function").get<std::string>(), "main");
			CHECK_EQ(Json.at("frames").at(2).at("offset").get<uint64_t>(), std::numeric_limits<uint64_t>::max());
			CHECK(SameReport(ReportFromText(Text), Report));
			for (const int64_t When : {std::numeric_limits<int64_t>::max(), std::numeric_limits<int64_t>::min()})
			{
				FCrashReport Moment = BasicReport();
				Moment.When = When;
				CHECK(SameReport(ReportFromText(ReportAsText(Moment)), Moment));
			}
			for (const size_t Count : {size_t{0}, size_t{1}, size_t{200}})
			{
				FCrashReport Many = BasicReport();
				for (size_t Index = 0; Index < Count; ++Index)
				{
					Many.Frames.push_back({.Module = "m" + std::to_string(Index) + ".so", .Offset = Index, .Function = "frame" + std::to_string(Index)});
				}
				CHECK(SameReport(ReportFromText(ReportAsText(Many)), Many));
			}
			FCrashReport TooMany = BasicReport();
			for (size_t Index = 0; Index < 201; ++Index)
			{
				TooMany.Frames.push_back({.Module = "m.so", .Offset = Index, .Function = "f"});
			}
			CHECK(Refuses([&]
			{ ReportAsText(TooMany); }, "more than 200 frames"));
			TooMany.Frames.pop_back();
			const std::string TwoHundred = ReportAsText(TooMany);
			FJsonDoc ManyJson = FJsonDoc::parse(TwoHundred);
			FJsonDoc ExtraFrame = FJsonDoc::object();
			ExtraFrame["module"] = "m.so";
			ExtraFrame["offset"] = 201;
			ExtraFrame["function"] = "f";
			ManyJson["frames"].push_back(ExtraFrame);
			CHECK(Refuses([&]
			{ ReportFromText(ManyJson.dump()); }, "more than 200 frames"));
			struct FReportTextField
			{
				const char* Name;
				void (*Set)(FCrashReport&, const std::string&);
			};
			const std::vector<FReportTextField> ReportTexts = {
				{.Name = "type", .Set = [](FCrashReport& Into, const std::string& NewValue)
			{ Into.Type = NewValue; }},
				{.Name = "message", .Set = [](FCrashReport& Into, const std::string& NewValue)
			{ Into.Message = NewValue; }},
				{.Name = "release", .Set = [](FCrashReport& Into, const std::string& NewValue)
			{ Into.Release = NewValue; }},
				{.Name = "system", .Set = [](FCrashReport& Into, const std::string& NewValue)
			{ Into.System = NewValue; }},
			};
			for (const FReportTextField& One : ReportTexts)
			{
				FCrashReport AtLimit = BasicReport();
				One.Set(AtLimit, std::string(2000, 'x'));
				const std::string Written = ReportAsText(AtLimit);
				CHECK(SameReport(ReportFromText(Written), AtLimit));
				FCrashReport TooLong = BasicReport();
				One.Set(TooLong, std::string(2001, 'x'));
				CHECK(Refuses([&]
				{ ReportAsText(TooLong); }, "longer than 2,000 bytes"));
				FJsonDoc FromText = FJsonDoc::parse(Written);
				FromText[One.Name] = std::string(2001, 'x');
				CHECK(Refuses([&]
				{ ReportFromText(FromText.dump()); }, "longer than 2,000 bytes"));
			}
			struct FFrameTextField
			{
				const char* Name;
				void (*Set)(FCrashFrame&, const std::string&);
			};
			const std::vector<FFrameTextField> FrameTexts = {
				{.Name = "module", .Set = [](FCrashFrame& Frame, const std::string& Value)
			{ Frame.Module = Value; }},
				{.Name = "function", .Set = [](FCrashFrame& Frame, const std::string& Value)
			{ Frame.Function = Value; }},
			};
			for (const FFrameTextField& One : FrameTexts)
			{
				FCrashReport AtLimit = BasicReport();
				AtLimit.Frames.push_back({.Module = "m.dll", .Offset = 1, .Function = "f"});
				One.Set(AtLimit.Frames.front(), std::string(2000, 'y'));
				const std::string Written = ReportAsText(AtLimit);
				CHECK(SameReport(ReportFromText(Written), AtLimit));
				FCrashReport TooLong = BasicReport();
				TooLong.Frames.push_back({.Module = "m.dll", .Offset = 1, .Function = "f"});
				One.Set(TooLong.Frames.front(), std::string(2001, 'y'));
				CHECK(Refuses([&]
				{ ReportAsText(TooLong); }, "longer than 2,000 bytes"));
				FJsonDoc FromText = FJsonDoc::parse(Written);
				FromText["frames"][0][One.Name] = std::string(2001, 'y');
				CHECK(Refuses([&]
				{ ReportFromText(FromText.dump()); }, "longer than 2,000 bytes"));
			}
			const std::vector<std::string> BadIds = {
				"",
				"abc",
				std::string(31, 'a'),
				std::string(33, 'a'),
				std::string(32, 'A'),
				"0123456789abcdef0123456789abcdeg",
				"01234567-89ab-4def-8123-456789abcdef",
			};
			for (const std::string& Id : BadIds)
			{
				FCrashReport Bad = BasicReport();
				Bad.Id = Id;
				CHECK(Refuses([&]
				{ ReportAsText(Bad); }, "id is not 32 hex digits"));
				FJsonDoc FromText = FJsonDoc::parse(Text);
				FromText["id"] = Id;
				CHECK(Refuses([&]
				{ ReportFromText(FromText.dump()); }, "id is not 32 hex digits"));
			}
			{
				FJsonDoc BadId = FJsonDoc::parse(Text);
				BadId["id"] = 42;
				CHECK(Refuses([&]
				{ ReportFromText(BadId.dump()); }, "id is not 32 hex digits"));
			}
			FCrashReport Broken = BasicReport();
			Broken.Type = std::string("bad ") + NumberCutTo<char>(0xFF);
			CHECK(Refuses([&]
			{ ReportAsText(Broken); }, "not valid UTF-8"));
			CHECK(Refuses([&]
			{ ReportFromText("not json"); }, "not valid JSON"));
			CHECK(Refuses([&]
			{ ReportFromText(""); }, "not valid JSON"));
			CHECK(Refuses([&]
			{ ReportFromText(Text + " trailing"); }, "not valid JSON"));
			CHECK(Refuses([&]
			{ ReportFromText("[]"); }, "not a JSON object"));
			CHECK(Refuses([&]
			{ ReportFromText("\"text\""); }, "not a JSON object"));
			const FJsonDoc Base = FJsonDoc::parse(Text);
			for (const char* Name : {"id", "when", "type", "message", "release", "system", "frames"})
			{
				FJsonDoc Missing = Base;
				Missing.erase(Name);
				CHECK(Refuses([&]
				{ ReportFromText(Missing.dump()); }, std::string("has no '") + Name + "'"));
			}
			{
				FJsonDoc Extra = Base;
				Extra["extra"] = 1;
				CHECK(Refuses([&]
				{ ReportFromText(Extra.dump()); }, "does not belong"));
			}
			{
				FJsonDoc WrongWhen = Base;
				WrongWhen["when"] = "yesterday";
				CHECK(Refuses([&]
				{ ReportFromText(WrongWhen.dump()); }, "not a whole number"));
				WrongWhen["when"] = 1.5;
				CHECK(Refuses([&]
				{ ReportFromText(WrongWhen.dump()); }, "not a whole number"));
				WrongWhen["when"] = std::numeric_limits<uint64_t>::max();
				CHECK(Refuses([&]
				{ ReportFromText(WrongWhen.dump()); }, "not a whole number"));
			}
			{
				FJsonDoc NotList = Base;
				NotList["frames"] = 7;
				CHECK(Refuses([&]
				{ ReportFromText(NotList.dump()); }, "not a list"));
			}
			{
				FJsonDoc NotFrame = Base;
				NotFrame["frames"][0] = "frame";
				CHECK(Refuses([&]
				{ ReportFromText(NotFrame.dump()); }, "frame is not a JSON object"));
			}
			{
				FJsonDoc MissingField = Base;
				MissingField["frames"][0].erase("offset");
				CHECK(Refuses([&]
				{ ReportFromText(MissingField.dump()); }, "frame has no 'offset'"));
			}
			{
				FJsonDoc ExtraField = Base;
				ExtraField["frames"][0]["colour"] = "blue";
				CHECK(Refuses([&]
				{ ReportFromText(ExtraField.dump()); }, "frame has a field that does not belong"));
			}
			{
				FJsonDoc BadOffset = Base;
				BadOffset["frames"][0]["offset"] = -1;
				CHECK(Refuses([&]
				{ ReportFromText(BadOffset.dump()); }, "not a non-negative whole number"));
				BadOffset["frames"][0]["offset"] = 1.25;
				CHECK(Refuses([&]
				{ ReportFromText(BadOffset.dump()); }, "not a non-negative whole number"));
				BadOffset["frames"][0]["offset"] = "one";
				CHECK(Refuses([&]
				{ ReportFromText(BadOffset.dump()); }, "not a non-negative whole number"));
			}
			{
				FJsonDoc BadText = Base;
				BadText["type"] = false;
				CHECK(Refuses([&]
				{ ReportFromText(BadText.dump()); }, "field 'type' is not text"));
				BadText["frames"][0]["module"] = 12;
				BadText["type"] = "CrashReport";
				CHECK(Refuses([&]
				{ ReportFromText(BadText.dump()); }, "field 'module' is not text"));
			}
			const std::string AtLimit(size_t{1024} * 1024, ' ');
			CHECK(Refuses([&]
			{ ReportFromText(AtLimit); }, "not valid JSON"));
			const std::string OverLimit((1024 * 1024) + 1, ' ');
			CHECK(Refuses([&]
			{ ReportFromText(OverLimit); }, "more than 1 MB"));
			FCrashReport Huge = BasicReport();
			const std::string Control(2000, '\x01');
			for (int Index = 0; Index < 50; ++Index)
			{
				Huge.Frames.push_back({.Module = Control, .Offset = static_cast<uint64_t>(Index), .Function = Control});
			}
			CHECK(Refuses([&]
			{ ReportAsText(Huge); }, "more than 1 MB"));
			FCrashReport Full = BasicReport();
			const std::string Long(2000, 'x');
			for (size_t Index = 0; Index < 200; ++Index)
			{
				Full.Frames.push_back({.Module = Long, .Offset = Index, .Function = Long});
			}
			const std::string FullText = ReportAsText(Full);
			CHECK(FullText.size() <= size_t{1024} * 1024);
			CHECK(SameReport(ReportFromText(FullText), Full));
			FCrashReport Exact = BasicReport();
			Exact.Message.clear();
			for (size_t Index = 0; Index < 200; ++Index)
			{
				Exact.Frames.push_back({.Module = std::string(2000, 'a'), .Offset = Index, .Function = std::string(2000, 'a')});
			}
			const size_t Rough = ReportAsText(Exact).size();
			const size_t Remainder = ((size_t{1024} * 1024) - Rough) % 5;
			Exact.Message = std::string(Remainder, 'a');
			size_t Replace = ((size_t{1024} * 1024) - ReportAsText(Exact).size()) / 5;
			for (FCrashFrame& Frame : Exact.Frames)
			{
				for (std::string* Field : {&Frame.Module, &Frame.Function})
				{
					for (size_t At = 0; At < Field->size() && Replace > 0; ++At)
					{
						(*Field).at(At) = '\x01';
						--Replace;
					}
				}
			}
			CHECK_EQ(Replace, size_t{0});
			const std::string ExactText = ReportAsText(Exact);
			CHECK_EQ(ExactText.size(), size_t{1024} * 1024);
			CHECK(SameReport(ReportFromText(ExactText), Exact));
		});
	}
} // namespace

extern const FArea CrashesCrashReportTests;
constinit const FArea CrashesCrashReportTests("crash reports", {}, CrashesCrashReportTestsEach);
