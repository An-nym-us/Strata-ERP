// A text another program or server wrote, made plain (src/basics/OutsideText.h).
#include "Harness.h"
#include "basics/OutsideText.h"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>

using namespace Strata;

namespace
{
	std::string OnPage(std::string_view Text)
	{
		return Core::PlainText(Text, Core::EReader::Page);
	}
	std::string InLog(std::string_view Text)
	{
		return Core::PlainText(Text, Core::EReader::Log);
	}

	void PlainTests()
	{
		Run("outside text: it stands on one line, without signs that control a terminal or turn the writing around, and in UTF-8", []
		{
			CHECK(OnPage("").empty() && OnPage(" \r\n\t ").empty());
			CHECK_EQ(OnPage("  one\r\ntwo\tthree \x1B[2J four\n"), "one two three [2J four");
			CHECK_EQ(InLog("one\nstrata: made up"), "one strata: made up"); // no line of its own in the log
			CHECK_EQ(OnPage(std::string_view("a\0b", 3)), "a b");
			CHECK_EQ(OnPage("\x1F"
			                "a\x20"
			                "b~\x7F"
			                "c"),
			         "a b~ c");
			// U+0080, U+009F and U+00A0; U+2027, U+2028, U+202E and U+202F; U+2065, U+2066, U+2069 and U+206A.
			CHECK_EQ(OnPage("a\xC2\x80"
			                "b\xC2\x9F"
			                "c\xC2\xA0"
			                "d"),
			         "a b c\xC2\xA0"
			         "d");
			CHECK_EQ(OnPage("a\xE2\x80\xA7"
			                "b\xE2\x80\xA8"
			                "c\xE2\x80\xAE"
			                "d\xE2\x80\xAF"
			                "e"),
			         "a\xE2\x80\xA7"
			         "b c d\xE2\x80\xAF"
			         "e");
			CHECK_EQ(OnPage("a\xE2\x81\xA5"
			                "b\xE2\x81\xA6"
			                "c\xE2\x81\xA9"
			                "d\xE2\x81\xAA"
			                "e"),
			         "a\xE2\x81\xA5"
			         "b c d\xE2\x81\xAA"
			         "e");
			CHECK_EQ(OnPage("f\xFCr \xC3\xA9"), "f\xEF\xBF\xBDr \xC3\xA9");
		});
		Run("outside text: it is never longer than asked for, and cut where a letter begins", []
		{
			CHECK_EQ(Core::PlainText("0123456789", Core::EReader::Log, 10), "0123456789");
			CHECK_EQ(Core::PlainText("0123456789a", Core::EReader::Log, 10), "0123456...");
			CHECK_EQ(Core::PlainText("012345\xC3\xA9"
			                         "789",
			                         Core::EReader::Log, 10),
			         "012345...");
			CHECK_EQ(Core::PlainText("0123", Core::EReader::Log, 2), "..");
			CHECK(Core::PlainText("0123", Core::EReader::Log, 0).empty());
			const std::string Long = OnPage(std::string(5000, 'a'));
			CHECK(Long.size() == Core::MostOutsideText && Long.ends_with("a..."));
			// Of one that is longer than is looked at, no word that is cut in two is said.
			CHECK_EQ(OnPage("a " + std::string(size_t{1} << 20U, 'b')), "a...");
			CHECK_EQ(OnPage("postgres://strata:" + std::string(size_t{1} << 20U, 'b') + "@localhost"), "...");
		});
		Run("outside text: what follows a word for a secret is left out, however it is written", []
		{
			for (const auto& [Text, Plain] : std::map<std::string, std::string>{
					 {"host=db password=hunter2 user=strata", "host=db password=[hidden] user=strata"},
					 {"PGPASSWORD=hunter2", "PGPASSWORD=[hidden]"},
					 {"password='two words' user=strata", "password=[hidden] user=strata"},
					 {"password='it''s \\' one' user=strata", "password=[hidden] user=strata"},
					 {"password='never closed user=strata", "password=[hidden]"},
					 {R"({"db_password": "hunter2", "a": 1})", R"({"db_password": [hidden], "a": 1})"},
					 {"ALTER ROLE strata PASSWORD 'hunter2' LOGIN", "ALTER ROLE strata PASSWORD [hidden] LOGIN"},
					 {"Client_Secret : hunter2 x", "Client_Secret : [hidden] x"},
					 {"https://a.example/b?access_token=hunter2&c=d next", "https://a.example/b?access_token=[hidden] next"},
					 {"GET / Authorization: Bearer hunter2 and more", "GET / Authorization: [hidden]"},
					 {"Cookie: a=b; c=d", "Cookie: [hidden]"},
					 {"it sent bearer hunter2 to it", "it sent bearer [hidden] to it"},
					 {"postgres://strata:hunter2@localhost:5432/one", "postgres://[hidden]@localhost:5432/one"},
					 {"postgres://strata:hun@t/er2@localhost", "postgres://[hidden]@localhost"}})
			{
				CHECK_EQ(InLog(Text), Plain);
				CHECK_EQ(OnPage(Text), Plain);
			}
			// Nothing is given here, so nothing is left out.
			for (const char* const Same : {"password authentication failed for user \"strata\"", "enter the password:", "two tokens = more", "https://a.example:8443/b", "write to a@b.example"})
			{
				CHECK_EQ(OnPage(Same), Same);
			}
		});
		Run("outside text: a page says no absolute path of this computer, and the log does", []
		{
			for (const auto& [Text, Plain] : std::map<std::string, std::string>{
					 {R"(cannot open C:\Program Files (x86)\Strata\a.conf: denied)", "cannot open [path]: denied"},
					 {"d:/data/one is full.", "[path] is full."},
					 {R"(the share \\house\files\one, too)", "the share [path], too"},
					 {"cannot open \"/srv/two words/one file\" (denied)", "cannot open \"[path]\" (denied)"},
					 {"cannot open '/data/O'Brien/x'", "cannot open '[path]'"},
					 {"cannot open '/data/one", "cannot open '[path]"},
					 {"cannot rename /srv/a.tar.gz to /srv/b.", "cannot rename [path] to [path]."},
					 {"PATH=/usr/bin:/bin", "PATH=[path]:[path]"},
					 {"(see /var/log/x)", "(see [path])"},
					 {"file:///data/one is gone", "file://[path] is gone"},
					 {"/", "/"}})
			{
				CHECK_EQ(OnPage(Text), Plain);
				CHECK_EQ(InLog(Text), Text);
			}
			// These are of no folder of this computer.
			for (const char* const Same : {"text/html", "10.0.0.0/8", "either / or", "filestore/acme in data_dir: under ab", "../views and ./a", "https://a.example/b/c", "at 12:30, a:b"})
			{
				CHECK_EQ(OnPage(Same), Same);
			}
		});
	}
} // namespace

extern const FArea BasicsOutsideTextTests;
constinit const FArea BasicsOutsideTextTests("outside text", {}, PlainTests);
