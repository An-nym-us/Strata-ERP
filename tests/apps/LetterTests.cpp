// Letters and the servers they go to (apps/mail/wire): how one is written and read, with whom a connection is encrypted,
// and what becomes of a letter a server does not take.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "mail/wire/Connection.h"
#include "mail/wire/Mime.h"
#include "mail/wire/Smtp.h"
#include "worlds/FixedText.h"
#include "worlds/PretendMail.h"

#include <mail/wire/Imap.h>

#include <openssl/conf.h>
#include <openssl/err.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <mutex>
#include <openssl/prov_ssl.h>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using namespace Mail::Wire;

namespace
{

	FLetter Simple()
	{
		FLetter Out;
		Out.From = {.Name = "Ada Lovelace (My Company)", .Address = "mail@my.example"};
		Out.To = {{.Name = "", .Address = "bob@there.example"}};
		Out.Subject = "Your order";
		Out.MessageId = "<one@my.example>";
		Out.Text = "Hello Bob,\n\nit is on its way.";
		return Out;
	}

	std::string Line(const std::string& Raw, const std::string& Start)
	{
		const size_t At = Raw.find("\r\n" + Start);
		return At == std::string::npos ? std::string() : Raw.substr(At + 2, Raw.find("\r\n", At + 2) - At - 2);
	}

	// How long a pretended server that is to answer is waited for: longer than a busy computer keeps a thread from its turn.
	// It costs nothing while a test passes, and a test may never fail because the computer was busy. A short patience is only
	// for a server that says nothing however long one waits: being late cannot change what comes of that.
	constexpr std::chrono::minutes Unhurried{10};

	FServerAddress AddressOf(const Pretend::FPostOffice& Office, ESafety Safety)
	{
		return {.Host = Office.Address(), .Port = Office.Port(), .Safety = Safety, .Certificate = Office.Certificate(), .Patience = Unhurried};
	}

	FServerAddress AddressOf(const Pretend::FListener& Server, ESafety Safety)
	{
		return {.Host = Server.Address, .Port = Server.Port, .Safety = Safety, .Certificate = Server.Certificate, .Patience = Unhurried};
	}

	// Whether one of the lines begins with `Start`.
	bool AnyBeginsWith(const std::vector<std::string>& Lines, const std::string& Start)
	{
		return std::ranges::any_of(Lines, [&Start](const std::string& One) noexcept
		{ return One.starts_with(Start); });
	}

	// What an attempt comes to: nothing when it worked, else the trouble's number and what the server's log says of it.
	std::string TroubleOf(const std::function<void()>& Work)
	{
		try
		{
			Work();
		}
		catch (const FWireError& Problem)
		{
			return std::to_string(static_cast<int>(Problem.Trouble())) + " " + Problem.Reason();
		}
		return {};
	}
	std::string Repeated(const std::string& Part, size_t Times)
	{
		std::string Out;
		Out.reserve(Part.size() * Times);
		for (size_t Nth = 0; Nth < Times; ++Nth)
		{
			Out += Part;
		}
		return Out;
	}
	// What a failure is told as: the number of its kind, and then its words.
	consteval std::array<char, 4> NumbersOfKinds()
	{
		std::array<char, 4> Out{};
		std::ranges::generate(Out, [Next = '0']() mutable noexcept
		{ return Next++; });
		return Out;
	}
	constexpr std::array<char, 4> Numbers = NumbersOfKinds();
	consteval FFixedText NumberOf(ETrouble Kind)
	{
		return FFixedText(std::string_view(Numbers.data(), Numbers.size()).substr(static_cast<size_t>(Kind), 1));
	}
	constexpr FFixedText Later = NumberOf(ETrouble::Later), ForGood = NumberOf(ETrouble::ForGood), Unsure = NumberOf(ETrouble::Unsure), Login = NumberOf(ETrouble::Login);

	void WritingTests()
	{
		Run("letters: what is written is read back the same", []
		{
			FLetter Sent = Simple();
			Sent.Date = std::chrono::sys_days(std::chrono::year(2026) / 3 / 9) + std::chrono::hours(14);
			Sent.CopiesTo = {{.Name = R"("The" \ Boss)", .Address = "boss@there.example"}};
			Sent.ReplyTo = {{.Name = "", .Address = "catch@my.example"}, {.Name = "Ada", .Address = "ada@my.example"}};
			Sent.References = {"<zero@there.example>", "<half@there.example>"};
			Sent.Text = "Grüße = 5 €\n.\n..two dots\n" + std::string(200, 'x') + "\nends with a blank \nlast";
			Sent.Html = "<p>Gr&uuml;&szlig;e</p>";
			Sent.Subject = "Größe und " + std::string(120, 'y') + " 漢字漢字漢字漢字漢字漢字漢字漢字漢字漢字";
			Sent.Files = {{.Name = "Angebot für \"Bob\".pdf", .Kind = "application/pdf", .Bytes = std::string("%PDF\0\x01\xFF", 7) + std::string(5000, 'z')}, {.Name = "", .Kind = "bad\r\nX: y", .Bytes = "", .ContentId = "pic"}};
			const std::string Raw = Compose(Sent);
			CHECK(std::ranges::all_of(Raw, [](char One) noexcept
			{ return static_cast<unsigned char>(One) < 128; }));
			CHECK_EQ(Raw.substr(0, 39), std::string("Date: Mon, 09 Mar 2026 14:00:00 +0000\r\n"));
			for (size_t At = 0; At < Raw.size(); At = Raw.find("\r\n", At) + 2)
			{
				CHECK(Raw.find("\r\n", At) - At <= 300);
			}
			const FLetter Came = Parse(Raw);
			CHECK(Came.From.Name == Sent.From.Name && Came.From.Address == Sent.From.Address && Came.CopiesTo.at(0).Name == Sent.CopiesTo.at(0).Name);
			CHECK(Came.To.size() == 1 && Came.To.at(0).Address == "bob@there.example" && Came.ReplyTo.size() == 2 && Came.ReplyTo.at(1).Name == "Ada");
			CHECK_EQ(Came.Subject, Sent.Subject);
			CHECK_EQ(Came.MessageId, Sent.MessageId);
			CHECK_EQ(Came.References.back(), std::string("<half@there.example>"));
			CHECK_EQ(Came.References.front(), std::string("<zero@there.example>"));
			CHECK_EQ(Came.Text, Sent.Text);
			CHECK_EQ(Came.Html, Sent.Html);
			CHECK_EQ(Came.Files.size(), size_t(2));
			CHECK(Came.Files.at(0).Name == Sent.Files.at(0).Name && Came.Files.at(0).Kind == "application/pdf" && Came.Files.at(0).Bytes == Sent.Files.at(0).Bytes);
			CHECK(Came.Files.at(1).Kind == "application/octet-stream" && Came.Files.at(1).ContentId == "pic" && Came.Files.at(1).Bytes.empty());
			CHECK(!Came.bAutomatic && !Came.bBounce);
		});
		Run("letters: nothing in a name or a subject becomes a header of its own", []
		{
			FLetter Bad = Simple();
			Bad.Subject = "Hello\r\nBcc: everybody@there.example";
			Bad.From.Name = "Ada\nX-Evil: 1";
			Bad.Files = {{.Name = "a\r\nX-Evil: 1", .Kind = "text/plain", .Bytes = "x"}};
			const std::string Raw = Compose(Bad);
			CHECK(Line(Raw, "Bcc").empty() && Line(Raw, "X-Evil").empty());
			CHECK_EQ(Line(Raw, "Subject"), std::string("Subject: Hello  Bcc: everybody@there.example"));
			CHECK(Line(Raw, "In-Reply-To").empty() && Line(Raw, "Auto-Submitted").empty() && Line(Raw, "Reply-To").empty());
			Bad.bAutomatic = true;
			CHECK(Parse(Compose(Bad)).bAutomatic);
			FLetter Tricky = Simple();
			Tricky.Subject = "=?UTF-8?B?SGk=?="; // is meant as it stands, and arrives so
			CHECK_EQ(Parse(Compose(Tricky)).Subject, Tricky.Subject);
			Tricky.From.Name = Tricky.Subject;
			CHECK_EQ(Parse(Compose(Tricky)).From.Name, Tricky.From.Name);
		});
		Run("letters: a text goes out readable, and so that no server on the way changes it", []
		{
			const auto Written = [](const std::string& Text)
			{
				FLetter Letter = Simple();
				Letter.Text = Text;
				const std::string Raw = Compose(Letter);
				return Raw.substr(Raw.find("\r\n\r\n") + 4);
			};
			CHECK_EQ(Written("a\rb\nc\r\nd"), "a\r\nb\r\nc\r\nd");
			CHECK_EQ(Written("a b \nc \r\nd\t\re "), "a b=20\r\nc=20\r\nd=09\r\ne=20"); // a blank at the end of a line would be taken off
			CHECK_EQ(Written("!1=1~\x7F ü"), "!1=3D1~=7F =C3=BC");
			const std::string Long(75, 'x');
			CHECK_EQ(Written(Long), Long);
			CHECK_EQ(Written(Long + "y"), Long + "=\r\ny");
			CHECK_EQ(Written(Long.substr(1) + "ü"), Long.substr(1) + "=\r\n=C3=BC");
		});
		Run("letters: a name or a subject stands there as it is where it is plain and short", []
		{
			FLetter Letter = Simple();
			Letter.From.Name = "Größe";
			Letter.Subject = std::string(899, 'x');
			std::string Raw = Compose(Letter);
			CHECK_EQ(Line(Raw, "To"), "To: <bob@there.example>");
			CHECK_EQ("\r\n" + Line(Raw, "From"), "\r\nFrom: =?UTF-8?B?R3LDtsOfZQ==?= <mail@my.example>");
			CHECK_EQ(Line(Raw, "Subject"), "Subject: " + Letter.Subject);
			Letter.Subject += "x"; // no line may be as long as a thousand
			Raw = Compose(Letter);
			CHECK(Line(Raw, "Subject").size() < 90);
			CHECK_EQ(Parse(Raw).Subject, Letter.Subject);
			Letter.Subject = "a\x7F"
							 "b\x1F"
							 "c d";
			CHECK_EQ(Line(Compose(Letter), "Subject"), "Subject: a b c d");
		});
		Run("letters: a name beside a full address never makes a header line over 998 bytes", []
		{
			FLetter Letter = Simple();
			const std::string LongAddress = std::string(240, 'a') + "@house.example"; // 254 bytes
			CHECK_EQ(LongAddress.size(), size_t(254));
			Letter.From.Address = LongAddress;
			for (const size_t NameBytes : {size_t{899}, size_t{900}})
			{
				Letter.From.Name = std::string(NameBytes, 'x');
				Letter.To = {{.Name = Letter.From.Name, .Address = LongAddress}};
				const std::string Raw = Compose(Letter);
				for (size_t At = 0; At < Raw.size();)
				{
					const size_t End = Raw.find("\r\n", At);
					const size_t Stop = End == std::string::npos ? Raw.size() : End;
					CHECK(Stop - At <= 998);
					At = Stop + 2;
				}
				const FLetter Came = Parse(Raw);
				CHECK_EQ(Came.From.Name, Letter.From.Name);
				CHECK_EQ(Came.From.Address, LongAddress);
				CHECK_EQ(Came.To.size(), size_t(1));
				if (!Came.To.empty())
				{
					CHECK_EQ(Came.To.at(0).Name, Letter.From.Name);
					CHECK_EQ(Came.To.at(0).Address, LongAddress);
				}
			}
			Letter.From.Name = std::string(733, 'x'); // with this header and address, exactly 998 bytes as it is
			Letter.To = {{.Name = "Ada", .Address = LongAddress}};
			const std::string Fits = Compose(Letter);
			CHECK_EQ(Line(Fits, "From").size(), size_t(998));
			CHECK_EQ(Parse(Fits).From.Name, Letter.From.Name);
			Letter.From.Name = "Ada";
			Letter.To = {{.Name = "Bob", .Address = LongAddress}};
			const std::string Short = Compose(Letter);
			CHECK_EQ(Line(Short, "From"), "From: \"Ada\" <" + LongAddress + ">");
			CHECK_EQ(Line(Short, "To"), "To: \"Bob\" <" + LongAddress + ">");
		});
		Run("letters: a file's name and kind go out as every program reads them", []
		{
			const auto Written = [](const std::string& Name, const std::string& Kind)
			{
				FLetter Letter = Simple();
				Letter.Files = {{.Name = Name, .Kind = Kind, .Bytes = "x"}};
				const std::string Raw = Compose(Letter);
				const size_t At = Raw.rfind("Content-Type: ");
				return Raw.substr(At, Raw.find("\r\n\r\n", At) - At);
			};
			const std::string Between = "\r\nContent-Transfer-Encoding: base64\r\nContent-Disposition: attachment; filename=";
			CHECK_EQ(Written("AZaz09 ._-", "image/png"), "Content-Type: image/png" + Between + "\"AZaz09 ._-\";\r\n filename*=UTF-8''AZaz09%20._-");
			CHECK_EQ(Written("/:@[`{é", "image/png"), "Content-Type: image/png" + Between + "\"________\";\r\n filename*=UTF-8''%2F%3A%40%5B%60%7B%C3%A9");
			for (const char* Bad : {"", "nothing", "a/b\r\nX-Evil: 1", "a/b\x7F", "a/b\x80", "text/html; charset=x"})
			{
				CHECK(Written("x", Bad).starts_with("Content-Type: application/octet-stream" + Between));
			}
		});
	}

	// The addresses of a line as "name|address", one after the other.
	std::string Listed(const std::string& Line)
	{
		std::string Out;
		for (const FAddress& One : ParseAddresses(Line))
		{
			Out += (Out.empty() ? "" : ", ") + One.Name + "|" + One.Address;
		}
		return Out;
	}

	std::string SubjectOf(const std::string& Written)
	{
		return Parse("Subject: " + Written + "\n\nx").Subject;
	}

	void HeaderTests()
	{
		Run("letters: the encoded words of a header, the broken ones as they stand", []
		{
			CHECK_EQ(SubjectOf("=?utf-8?b?SGk=?= =?UTF-8?q?a_b?="), "Hia b");
			CHECK_EQ(SubjectOf("=?utf-8?B?SGk?="), "Hi"); // without the sign that fills it up
			CHECK_EQ(SubjectOf("=?utf-8*en?Q?x=C3=A9?="), "xé");
			CHECK_EQ(SubjectOf("before =?utf-8?Q?a?= and =?utf-8?Q?b?="), "before a and b");
			CHECK_EQ(SubjectOf("=?utf-8?Q?=C3=A9?= =?iso-8859-1?Q?=E9?="), "éé");
			CHECK_EQ(SubjectOf("=?utf-8?Q?=1G=G1=?="), "=1G=G1=");
			CHECK_EQ(SubjectOf("=?utf-8?Q?5=A?="), "5=A");
			for (const char* Broken : {"=?utf-8?Q?no end", "=?utf-8?QQ?x?=", "=?utf-8?", "=?", "a ?= b"})
			{
				CHECK_EQ(SubjectOf(Broken), std::string(Broken));
			}
		});
		Run("letters: a header goes on in the next line, and has its limits", []
		{
			CHECK_EQ(SubjectOf("a\r\n\tb\r\n c"), "a\tb c");
			CHECK_EQ(Parse(" of nothing\r\nSubject: a\r\n\r\n").Subject, "a");
			CHECK_EQ(Parse("Subject\r\nSubject: real\r\n\r\n").Subject, "real");
			CHECK_EQ(SubjectOf(std::string(99999, 'x') + "\n y\n z").size(), size_t(100000));
			CHECK_EQ(SubjectOf(std::string(99998, 'x') + "\n y\n z"), std::string(99998, 'x') + " y");
			CHECK_EQ(SubjectOf(std::string(100001, 'x')).size(), size_t(100000)); // the first line of one is cut like the rest
			CHECK_EQ(SubjectOf(std::string(100000, 'x') + "\n y").size(), size_t(100000));
			const auto Behind = [](int Others)
			{
				std::string Raw;
				for (int Nth = 0; Nth < Others; ++Nth)
				{
					Raw += "X-" + std::to_string(Nth) + ": y\n";
				}
				return Parse(Raw + "Subject: last\n\n").Subject;
			};
			CHECK_EQ(Behind(5000), "last"); // those nobody reads take no place
			const FLetter Cut = Parse("Message-ID: <no-end\nReferences: <a@b> <c\n\n");
			CHECK(Cut.MessageId.empty() && Cut.References == std::vector<std::string>{"<a@b>"});
		});
		Run("letters: a header's words are read once, however many begin and never end", []
		{
			CHECK_EQ(SubjectOf("=?x?y =?utf-8?Q?c?= d"), "=?x?y c d"); // what only looks like a beginning is passed over
			CHECK_EQ(SubjectOf("=?utf-8?Q?a?= =?utf-8?Q?no end =?"), "a =?utf-8?Q?no end =?");
			const std::string Half = Repeated("=?a?Q?x", 600000);
			const auto Begin = std::chrono::steady_clock::now();
			CHECK(SubjectOf(Half) == Half.substr(0, 100000));
			CHECK(std::chrono::steady_clock::now() - Begin < std::chrono::seconds(30)); // read once for each beginning, it takes hours
		});
		Run("letters: the name of a letter is a few signs one can see, and nothing else is taken for one", []
		{
			const auto Names = [](const std::string& Line)
			{
				return Parse("References: " + Line + "\n\nx").References;
			};
			CHECK_EQ(Names("<a@b> <c d@e> <f\x01@g> <h\xC3\xA9@i> <> <j\x7F@k> <<l@m> n@o> <p\tq@r> <~!@s> <v<w@x> <t@u"), (std::vector<std::string>{"<a@b>", "<l@m>", "<~!@s>", "<w@x>"}));
			CHECK(Parse("Message-ID: <a\rBcc: x@y.example>\n\nx").MessageId.empty()); // some servers end a line there
			CHECK_EQ(Names("<" + std::string(248, 'x') + ">").size(), size_t(1));
			CHECK(Names("<" + std::string(249, 'x') + ">").empty());
			CHECK_EQ(Names(Repeated("<a@b> ", 101)).size(), size_t(100));
			CHECK(Names(Repeated("<", 50000) + Repeated(">", 49000)).empty());
		});
		Run("letters: the addresses of a line, sign by sign", []
		{
			CHECK_EQ(Listed("Ada <ada@b.example>, jürgen@b.example; Team: c@b.example"), "Ada|ada@b.example, |jürgen@b.example, |c@b.example");
			CHECK_EQ(Listed("\"<x\"@b.example, \"x>\"@b.example, a\x7F@b.example, ok@b.example"), "|ok@b.example");
			CHECK_EQ(Listed("<a\\b@c.example>, <\"a\"@b.example>, Ada <a:b@c.example>"), "|a\\b@c.example, |\"a\"@b.example, Ada|a:b@c.example");
			CHECK_EQ(Listed("(a \\) b) x@y.example"), "|x@y.example");
			CHECK_EQ(Listed("Bob) <b@c.example>, d@e.example"), "Bob)|b@c.example, |d@e.example");
			CHECK_EQ(Listed("\"a@b.example\\"), "|a@b.example");
			CHECK(!Strata::HasPart(Listed("<x,<hidden@b.example>"), "|hidden@b.example")); // within the brackets a comma begins no other
			std::string Many;
			for (int Nth = 0; Nth < 501; ++Nth)
			{
				Many += "a@b.example,";
			}
			CHECK_EQ(ParseAddresses(Many).size(), size_t(500));
		});
	}

	void ReadingTests()
	{
		Run("letters: those of other programs are read", []
		{
			const FLetter Came = Parse("Return-Path: <>\r\nFrom: =?iso-8859-1?Q?Andr=E9_Dupont?= <andre@there.example>\r\nTo: Team: \"Lovelace, Ada\" <ada@my.example>, (a (nested) comment) bob@my.example;\r\n"
			                           "Delivered-To: catch@my.example\r\nSubject: =?UTF-8?Q?Caf=C3?=\r\n =?UTF-8?Q?=A9?= and more\r\nSubject: second\r\nPrecedence: bulk\r\nMessage-Id: <a@b>\r\nIn-Reply-To: <x@y>\r\n"
			                           "Content-Type: text/plain; charset=\"windows-1252\"\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\nA soft=\r\n break, 5 =80, a =ZZ stays\r\n");
			CHECK_EQ(Came.From.Name, std::string("André Dupont"));
			CHECK_EQ(Came.To.size(), size_t(3));
			CHECK(Came.To.at(0).Name == "Lovelace, Ada" && Came.To.at(1).Address == "bob@my.example" && Came.To.at(2).Address == "catch@my.example");
			CHECK_EQ(Came.Subject, std::string("Café and more"));
			CHECK_EQ(Came.Text, std::string("A soft break, 5 €, a =ZZ stays\n"));
			CHECK(Came.bAutomatic && !Came.bBounce && Came.References == std::vector<std::string>{"<x@y>"});
			CHECK_EQ(Parse("Subject: x\n\nonly lines\n").Text, std::string("only lines\n"));
			CHECK_EQ(Parse("Content-Type: text/html\n\n<p>One</p>Two").Text, std::string("One\n\nTwo"));
			CHECK_EQ(Parse("Content-Type: text/plain; charset=no-such-set\n\nCaf\xE9").Text, std::string("Café"));
			CHECK_EQ(Parse("Content-Transfer-Encoding: base64\n\nSGVs\nbG8=").Text, std::string("Hello"));
			CHECK_EQ(Parse("Content-Transfer-Encoding: base64\n\nSGVs\nbG8").Text, std::string("Hello")); // some leave out what fills it up
			CHECK_EQ(Parse("Content-Transfer-Encoding: base64\n\nSGk").Text, std::string("Hi"));
			const std::string Long(100000, 'z');
			CHECK(Parse("Content-Transfer-Encoding: base64\n\n" + ToBase64(Long)).Text == Long);
			CHECK_EQ(Parse("Content-Transfer-Encoding: base64\n\nSGk=" + std::string(70000, '\n') + "SGk=").Text, std::string("Hi")); // nothing counts behind the end
			CHECK_EQ(Parse("Content-Transfer-Encoding: quoted-printable\n\n5=A").Text, std::string("5=A"));
			CHECK_EQ(Parse(std::string("\na\0b", 4)).Text, std::string("ab")); // some readers of a text stop at such a sign
		});
		Run("letters: what is the text of one, and what is a file that came with it", []
		{
			CHECK_EQ(Parse("Content-Type: text/plain; nothing\n\nHi").Text, "Hi");
			CHECK_EQ(Parse("Content-Type: text/plain; boundary=x\n\n--x\n\nHi").Text, "--x\n\nHi");
			const FLetter NoBorder = Parse("Content-Type: multipart/mixed\n\nHi");
			CHECK(NoBorder.Files.size() == 1 && NoBorder.Files.at(0).Bytes == "Hi");
			const FLetter Unnamed = Parse("Content-Disposition: attachment\n\nnotes");
			CHECK(Unnamed.Text.empty() && Unnamed.Files.size() == 1 && Unnamed.Files.at(0).Bytes == "notes");
			const FLetter Named = Parse("Content-Type: text/plain; name=notes.txt\n\nnotes");
			CHECK(Named.Text.empty() && Named.Files.size() == 1 && Named.Files.at(0).Name == "notes.txt");
		});
		Run("letters: the name of a file, however it is written, and never with a folder", []
		{
			const auto FileNameFrom = [](const std::string& Header)
			{
				const FLetter Came = Parse("Content-Type: application/pdf\r\nContent-Disposition: attachment; " + Header + "\r\n\r\nx");
				return Came.Files.size() == 1 ? Came.Files.at(0).Name : std::string("none");
			};
			CHECK_EQ(FileNameFrom("filename=\"a b.pdf\""), std::string("a b.pdf"));
			CHECK_EQ(FileNameFrom("filename=plain.pdf; size=3"), std::string("plain.pdf"));
			CHECK_EQ(FileNameFrom("filename*=UTF-8''%C3%A9t%C3%A9.pdf"), std::string("été.pdf"));
			CHECK_EQ(FileNameFrom("filename*0*=utf-8''long%20; filename*1=name.pdf"), std::string("long name.pdf"));
			CHECK_EQ(FileNameFrom("filename=\"=?UTF-8?B?w6l0w6k=?=.pdf\""), std::string("été.pdf"));
			CHECK_EQ(FileNameFrom("filename=\"..\\\\..\\\\evil.exe\""), std::string("evil.exe"));
			CHECK_EQ(FileNameFrom("filename=\"/etc/passwd\""), std::string("passwd"));
			CHECK_EQ(FileNameFrom("filename=\"\""), std::string("file"));
			CHECK_EQ(FileNameFrom("filename=\"a\\\"b.pdf\""), std::string("a\"b.pdf"));
			CHECK_EQ(FileNameFrom("filename*=utf-8''a%0Ab%7F%20c.pdf"), std::string("ab c.pdf"));
			// Of a long one the end is kept, from a whole letter on.
			CHECK_EQ(FileNameFrom("filename*=utf-8''a" + Repeated("%E2%82%AC", 100) + ".pdf"), Repeated("\xE2\x82\xAC", 65) + ".pdf");
			CHECK_EQ(FileNameFrom("filename=" + std::string(201, 'n')), std::string(200, 'n'));
			CHECK_EQ(FileNameFrom("filename=" + std::string(200, 'n')), std::string(200, 'n'));
		});
		Run("letters: one that is broken or means harm is read as far as it goes", []
		{
			std::string const Nested = "Content-Type: multipart/mixed; boundary=b\r\n\r\n";
			std::string Deep;
			for (int Level = 0; Level < 100; ++Level)
			{
				Deep += "Content-Type: multipart/mixed; boundary=b" + std::to_string(Level) + "\r\n\r\n--b" + std::to_string(Level) + "\r\n";
			}
			CHECK(Parse(Deep + "\r\nthe bottom").Text.empty());
			const auto Within = [](int Levels)
			{
				std::string Raw = "Content-Type: text/plain\n\nthe bottom";
				for (int Level = 0; Level < Levels; ++Level)
				{
					const std::string Border = "b" + std::to_string(Level);
					Raw = std::format("Content-Type: multipart/mixed; boundary={0}\n\n--{0}\n{1}\n--{0}--\n", Border, Raw);
				}
				return Parse(Raw).Text;
			};
			CHECK_EQ(Within(12), "the bottom");
			CHECK_EQ(Within(13), "");
			std::string Many = Nested;
			for (int Part = 0; Part < 1000; ++Part)
			{
				Many += "--b\r\nContent-Type: image/png\r\n\r\nx\r\n";
			}
			CHECK_EQ(Parse(Many).Files.size(), size_t(200)); // the letter itself is the last: it has more parts than are read
			const FLetter CutOff = Parse(Nested + "before\r\n--b\r\n\r\nfirst\r\n--b\r\n\r\nsecond, cut o");
			CHECK_EQ(CutOff.Text, std::string("first\nsecond, cut o"));
			const FLetter Ended = Parse(Nested + "--b\r\n\r\nfirst\r\n--b--\r\nafter");
			CHECK_EQ(Ended.Text, std::string("first"));
			const auto Between = [](size_t Length)
			{
				const std::string Border(Length, 'b');
				return Parse("Content-Type: multipart/mixed; boundary=" + Border + "\n\n--" + Border + "\n\nfirst\n--" + Border + "--\n");
			};
			CHECK_EQ(Between(70).Text, "first");
			CHECK(Between(71).Text.empty() && Between(71).Files.size() == 1); // longer than any program makes it: not looked for
			CHECK(Parse("").From.Address.empty() && Parse("no header at all").Text.empty());
			CHECK(ParseAddresses("nobody, two words@x, <a@b>, \"c\" <d@e").size() == 2);
			// Nothing an address holds may end the line it is written on, and every word read is UTF-8 (found by fuzzing).
			for (const char* Bad : {"<a\r\nBcc: b@c>", "<a\tb@c>", "<a b@c>", "a@b\x01"})
			{
				for (const FAddress& One : ParseAddresses(Bad))
				{
					CHECK(std::ranges::none_of(One.Address, [](char Letter) noexcept
					{ return static_cast<unsigned char>(Letter) <= ' ' || Letter == '<' || Letter == '>'; }));
				}
			}
			const FLetter Foreign = Parse("Subject: caf\xE9\nFrom: \"\xE9\" <a@b>\n\nx");
			const std::string Written = FJsonDoc::array({Foreign.Subject, Foreign.From.Name}).dump();
			CHECK(Written.starts_with("[\"caf")); // writing it out fails on anything that is not UTF-8
		});
		Run("letters: the words of a page of HTML", []
		{
			CHECK_EQ(TextOfHtml("<html><head><title>No</title></head><body><style>p{}</style><p>One &amp; two&nbsp;&#8364;&#x41;</p>\n<p>Three<br>four</p><ul><li>a</li><li>b</li></ul><!-- <p>no --><script>bad()</script>end</body></html>"), std::string("One & two €A\n\nThree\nfour\n\n- a\n- b\n\nend"));
			CHECK_EQ(TextOfHtml("<table><tr><td>a</td><td>b</td></tr><tr><td>c</td></tr></table>"), std::string("a b\nc"));
			CHECK_EQ(TextOfHtml("5 &lt; 6 &unknown; & so on &#0; &#xD800; <b"), std::string("5 < 6 &unknown; & so on &#0; &#xD800;"));
			CHECK_EQ(TextOfHtml("<script>never ends"), std::string());
			CHECK_EQ(TextOfHtml("<DIV>a</DIV  ><div>b</div>"), std::string("a\nb"));
			CHECK_EQ(TextOfHtml("<script>'</b>'</script>x"), std::string("x"));
			CHECK_EQ(TextOfHtml("<tr><th>a</th><th>b</th></tr>"), std::string("a b"));
		});
		Run("letters: blanks in HTML, and signs written by their number", []
		{
			CHECK_EQ(TextOfHtml(" a  b\n c"), "a b c");
			CHECK_EQ(TextOfHtml("<p>a</p> b"), "a\n\nb");
			CHECK_EQ(TextOfHtml("<blockquote> a</blockquote> b"), "> a\n> \nb");
			CHECK_EQ(TextOfHtml("&#X41;a&#32;b&#xE000;&#x10FFFF;"), "Aa b\xEE\x80\x80\xF4\x8F\xBF\xBF");
			for (const char* None : {"&#;", "&#x;", "&#", "&#65a;", "&#x4G;", "&#1;b", "&#31;", "&#x110000;", "&#xD800;", "&#xDFFF;"})
			{
				CHECK_EQ(TextOfHtml(None), std::string(None));
			}
		});
		Run("letters: quotes within quotes are marked twenty deep, and the words of a page are not many times the page", []
		{
			const std::string Deepest = Repeated("> ", 20);
			const std::string Shown = Deepest + "a\n" + Deepest + "\nb";
			for (const size_t Depth : {size_t{20}, size_t{21}, size_t{5000}})
			{
				CHECK_EQ(TextOfHtml(Repeated("<blockquote>", Depth) + "a" + Repeated("</blockquote>", Depth) + "b"), Shown);
			}
			CHECK_EQ(TextOfHtml(Repeated("<blockquote>", 19) + "a"), Repeated("> ", 19) + "a");
			const std::string Page = Repeated("<blockquote>", 20) + Repeated("x<br>", 1000);
			const size_t Words = TextOfHtml(Page).size();
			CHECK(Words >= 4 * Page.size() && Words <= (4 * Page.size()) + 44);
			CHECK_EQ(TextOfHtml(Repeated("<blockquote>", 20) + Repeated("x<br>", 57)).size(), size_t(2100));  // fifty lines are four times that page to the letter
			CHECK_EQ(TextOfHtml(Repeated("<blockquote>", 4) + Repeated("x<br>", 1000)).size(), size_t(9999)); // what is within the most is whole
			for (size_t Lines = 100; Lines < 104; ++Lines)
			{ // and where it ends, it ends between two letters
				const std::string Cut = TextOfHtml(Repeated("<blockquote>", 20) + Repeated("\xE2\x82\xAC<br>", Lines));
				CHECK(ToUtf8(Cut, "utf-8") == Cut);
			}
			const std::string Hostile = Repeated("<blockquote>", 40000) + Repeated("x<br>", 100000); // a megabyte that became gigabytes
			CHECK(TextOfHtml(Hostile).size() <= (4 * Hostile.size()) + 44);
		});
		Run("letters: of a text with a great many lines nothing is told apart", []
		{
			const auto WithLines = [](size_t Lines)
			{
				return "Yes\n" + Repeated("x\n", Lines - 2) + "> Shall we?";
			};
			CHECK_EQ(SplitAnswer(WithLines(200000)).Earlier, "> Shall we?");
			CHECK_EQ(SplitAnswer(WithLines(200001)).Earlier, "");
			CHECK(SplitAnswer(WithLines(200001)).New == WithLines(200001));
		});
		Run("letters: an answer is told from the letters it quotes", []
		{
			const auto Parts = [](const std::string& Text)
			{
				const FAnswerParts Out = SplitAnswer(Text);
				return Out.New + " | " + Out.Earlier;
			};
			CHECK_EQ(Parts("Yes please\n\nOn Mon, 7 Dec 2026 Ada wrote:\n> Shall we?\n>\n> Ada\n"), "Yes please | On Mon, 7 Dec 2026 Ada wrote:\n> Shall we?\n>\n> Ada");
			CHECK_EQ(Parts("Oui\n\nLe lundi 7 d\u00e9cembre 2026, Ada\n<mail@my.example> a \u00e9crit :\n\n> Alors ?"), "Oui | Le lundi 7 d\u00e9cembre 2026, Ada\n<mail@my.example> a \u00e9crit :\n\n> Alors ?");
			CHECK_EQ(Parts("First:\nYes\n\n> Shall we?"), "First:\nYes | > Shall we?");
			CHECK_EQ(Parts("Good\n\n-----Original Message-----\nFrom: Ada <mail@my.example>\nSent: Monday\nTo: Bob\nSubject: Shall we\n\nShall we?"), "Good | -----Original Message-----\nFrom: Ada <mail@my.example>\nSent: Monday\nTo: Bob\nSubject: Shall we\n\nShall we?");
			CHECK_EQ(Parts("Gut\n\n________________________________\nVon: Ada <mail@my.example>\nGesendet: Montag\nAn: Bob\n\nSollen wir?"), "Gut | ________________________________\nVon: Ada <mail@my.example>\nGesendet: Montag\nAn: Bob\n\nSollen wir?");
			CHECK_EQ(Parts("Yes\n\nAda wrote:\n> Shall we?"), "Yes | Ada wrote:\n> Shall we?");
			CHECK_EQ(Parts("Yes\n\n*From:* Ada <mail@my.example>\n*Sent:* Monday\n*To:* Bob\n\nShall we?"), "Yes | *From:* Ada <mail@my.example>\n*Sent:* Monday\n*To:* Bob\n\nShall we?");
			const std::string Tabs = "From:\tAda\nSent:\tMonday\n" + std::string(23, 'x') + ":\tmail@my.example";
			CHECK_EQ(Parts("Yes\n\n" + Tabs), "Yes | " + Tabs);
			const std::string Wide = std::string(24, 'x') + ": mail@my.example\n"; // too long for the name of a heading
			CHECK_EQ(Parts("Yes\n" + Wide + Wide + Wide), "Yes\n" + Wide + Wide + Wide + " | ");
			// Nothing is taken away where it is not plain what was quoted.
			for (const std::string Whole : {"Hello\nthis is what I need:\n", "Hello\nI need this on the 7th:\n", "Choose\na: me@b.example\nb: you\nc: none", "Look\nhttps://a@b.example\nhttps://c.example\nhttps://d.example",
			                                "Hello\nName: Bob\nCity: Paris\nColour: red", "Hello\nFrom: a@b.example\nTo: me\nbye", "I am me@b.example\nName: Bob\nCity: Paris\nColour: red", "Ada wrote:\n> Shall we?"})
			{
				CHECK_EQ(Parts(Whole), Whole + " | ");
			}
			for (const std::string Whole : {"Hello", "", "> Shall we?\nYes\n> When?\nMonday", "> only quoted", "From: Ada <mail@my.example>\nSent: Monday\nTo: Bob\n\npassed on", "Name: Bob\nCity: Paris\nColour: red\nThanks", "From: a@b.example\nTo: me\nbye"})
			{
				CHECK_EQ(Parts(Whole), Whole + " | ");
			}
			const std::string Html = TextOfHtml("<div>Yes &amp; thanks</div><div class=\"q\">On 7 Dec Ada wrote:<br><blockquote><p>Shall <b>we</b>?</p><blockquote>Once</blockquote>Ada</blockquote></div>");
			CHECK_EQ(Html, "Yes & thanks\nOn 7 Dec Ada wrote:\n\n> Shall we?\n> \n> > Once\n> > \n> Ada");
			CHECK_EQ(SplitAnswer(Html).New, "Yes & thanks");
			CHECK_EQ(TextOfHtml("a\x01\x02 b</blockquote>c<blockquote>"), "a b\n\nc");
		});

		Run("letters: one that came back says which, and a machine's answer is no answer", []
		{
			const std::string News = "From: Mail Delivery <MAILER-DAEMON@there.example>\r\nReturn-Path: <>\r\nSubject: Undelivered\r\n";
			const FLetter Report = Parse(News + "Content-Type: multipart/report; report-type=delivery-status; boundary=x\r\n\r\n--x\r\n\r\nno such mailbox\r\n--x\r\nContent-Type: text/rfc822-headers\r\n\r\nSubject: Hi\r\nMessage-ID: <one@my.example>\r\n--x--\r\n");
			CHECK(Report.bBounce && Report.bAutomatic);
			CHECK_EQ(Report.Returned, "<one@my.example>");
			CHECK_EQ(Parse(News + "\r\nIt did not arrive:\r\nMessage-Id: <two@my.example>\r\n").Returned, "<two@my.example>");
			const FLetter Unknown = Parse(News + "\r\nIt did not arrive");
			CHECK(Unknown.bBounce && Unknown.Returned.empty());
			const FLetter Holiday = Parse("From: bob@there.example\r\nReturn-Path: <>\r\nReferences: <one@my.example>\r\n\r\nI am away. Message-ID: <x@y>");
			CHECK(!Holiday.bBounce && Holiday.bAutomatic && Holiday.Returned.empty());
			const FLetter Person = Parse("From: postmaster@there.example\r\nReturn-Path: <postmaster@there.example>\r\n\r\nHello");
			CHECK(!Person.bBounce && Person.bAutomatic); // whoever looks after a mail server is told of nothing by itself, and came back from nowhere
		});
		Run("letters: a report of a server that calls itself something else, and who answers by itself", []
		{
			const auto Report = [](const std::string& Kind)
			{
				return Parse("From: mail@there.example\nContent-Type: " + Kind + "; boundary=x\n\n--x\n\nno such mailbox\n--x\nContent-Type: message/delivery-status\n\nStatus: 5.1.1\n--x\nContent-Type: message/rfc822\n\nMessage-ID: <one@my.example>\n\nHi\n--x--\n");
			};
			const FLetter Undelivered = Report("multipart/report; report-type=Delivery-Status");
			CHECK(Undelivered.bBounce && Undelivered.bAutomatic);
			CHECK_EQ(Undelivered.Returned, "<one@my.example>");
			for (const char* Other : {"multipart/report; report-type=disposition-notification", "multipart/mixed; report-type=delivery-status"})
			{
				const FLetter Came = Report(Other);
				CHECK(!Came.bBounce && !Came.bAutomatic && Came.Returned.empty());
			}
			const auto IsAutomatic = [](const std::string& Header)
			{
				return Parse("From: bob@there.example\n" + Header + "\n\nHi").bAutomatic;
			};
			for (const char* Machine : {"Auto-Submitted: auto-replied", "Precedence: Bulk", "Precedence: auto_reply", "X-Autoreply: yes", "X-Autorespond: holiday", "Auto-Submitted: auto-generated; by=x", "Precedence: list", "Precedence: JUNK",
			                            "List-Id: <news.there.example>", "List-ID:", "List-Unsubscribe: <mailto:off@there.example>", "X-Auto-Response-Suppress: All", "Return-Path: <>"})
			{
				CHECK(IsAutomatic(Machine));
			}
			for (const char* Person : {"Auto-Submitted: No", "Precedence: first-class", "Precedence: lists", "Return-Path: <bob@there.example>", "X-List-Id: none", "Subject: List-Id: x"})
			{
				CHECK(!IsAutomatic(Person));
			}
			const auto IsFromMachine = [](const std::string& From)
			{
				return Parse("From: " + From + "\n\nHi").bAutomatic;
			};
			for (const char* Machine : {"noreply@there.example", "No-Reply@there.example", "Shop <NOREPLY@there.example>", "postmaster@there.example", "Mailer-Daemon@there.example"})
			{
				CHECK(IsFromMachine(Machine));
			}
			for (const char* Person : {"noreply2@there.example", "bob@noreply.example", "no.reply@there.example", "reply@there.example", "noreply", ""})
			{
				CHECK(!IsFromMachine(Person));
			}
		});

		Run("letters: a long text becomes a page by going through it once for each thing that is looked for, whatever it is made of", []
		{
			for (const char* Of : {"\n", "http://a.example ", "https://a.example\n", "x", "http://", "."})
			{ // counted, not timed: looked for again at every line, a megabyte of line ends was some 10^12 bytes
				const std::string Text = "a" + Repeated(Of, 100000) + "a";
				size_t BytesRead = 0;
				const std::string Page = HtmlOfText(Text, &BytesRead);
				CHECK(Page.size() >= Text.size() && BytesRead >= Text.size() && BytesRead <= 3 * Text.size());
			}
		});
		Run("letters: a person's text as HTML shows just that", []
		{
			CHECK_EQ(HtmlOfText("a < b & \"c\"\r\n<script>\nsee https://x.example/?a=1&b=2, or (http://y.example)."), std::string("a &lt; b &amp; &quot;c&quot;<br>&lt;script&gt;<br>see <a href=\"https://x.example/?a=1&amp;b=2\">https://x.example/?a=1&amp;b=2</a>, or (<a href=\"http://y.example\">http://y.example</a>)."));
			CHECK_EQ(HtmlOfText(""), std::string());
			CHECK_EQ(HtmlOfText("https://a.example\"onclick=x"), std::string("<a href=\"https://a.example\">https://a.example</a>&quot;onclick=x"));
			CHECK_EQ(HtmlOfText("http://a.example\nhttps://b.example\n\nhttp://c.example"), std::string("<a href=\"http://a.example\">http://a.example</a><br><a href=\"https://b.example\">https://b.example</a><br><br><a href=\"http://c.example\">http://c.example</a>"));
			const std::string One = MakeMessageId("mail@my.example");
			const std::string Other = MakeMessageId("nothing");
			CHECK(One.ends_with("@my.example>") && One.size() == 63 && Other.ends_with(">") && One != MakeMessageId("mail@my.example"));
		});
	}

	void CharacterSetTests()
	{
		Run("letters: each character set Strata reads is read as its own", []
		{
			const std::vector<std::tuple<const char*, const char*, const char*>> Each = {
				{"", "\xC3\xA9", "é"}, {"UTF-8", "\xC3\xA9", "é"}, {"utf8", "\xC3\xA9", "é"}, {"us-ascii", "\xC3\xA9", "é"}, {"ASCII", "\xC3\xA9", "é"}, {"ISO-8859-1", "\xE9 \x80", "é €"}, {"latin1", "\xE9 \x80", "é €"}, {"iso-8859-2", "\xB1", "ą"}, {"iso-8859-3", "\xA1", "Ħ"}, {"iso-8859-4", "\xA1", "Ą"}, {"iso-8859-5", "\xB0", "А"}, {"iso-8859-6", "\xC7", "ا"}, {"iso-8859-7", "\xC1", "Α"}, {"iso-8859-8", "\xE0", "א"}, {"iso-8859-9", "\xDD", "İ"}, {"iso-8859-10", "\xA1", "Ą"}, {"iso-8859-11", "\xA1", "ก"}, {"iso-8859-13", "\xC0", "Ą"}, {"iso-8859-14", "\xA1", "Ḃ"}, {"iso-8859-15", "\xA4", "€"}, {"windows-1250", "\xA5", "Ą"}, {"Windows-1251", "\xC0", "А"}, {"windows-1252", "\x80", "€"}, {"windows-1253", "\xC1", "Α"}, {"windows-1254", "\xDD", "İ"}, {"windows-1255", "\xE0", "א"}, {"windows-1256", "\xC7", "ا"}, {"windows-1257", "\xC0", "Ą"}, {"windows-1258", "\xD0", "Đ"}, {"KOI8-R", "\xE1", "А"}, {"koi8-u", "\xA4", "є"}, {"Shift_JIS", "\x82\xA0", "あ"}, {"euc-jp", "\xA4\xA2", "あ"}, {"iso-2022-jp", "\x1B$B$\"\x1B(B", "あ"}, {"gbk", "\xD6\xD0", "中"}, {"gb2312", "\xD6\xD0", "中"}, {"gb18030", "\xD6\xD0", "中"}, {"big5", "\xA4\xA4", "中"}, {"euc-kr", "\xB0\xA1", "가"}, {"ks_c_5601-1987", "\xB0\xA1", "가"}, {"windows-874", "\xA1", "ก"}, {"TIS-620", "\xA1", "ก"}, {"iso-8859-8-i", "\xE0", "א"}, {"x-sjis", "\x82\xA0", "あ"}, {"windows-31j", "\x82\xA0", "あ"}, {"cp1250", "\xA5", "Ą"}, {"CP1252", "\x80", "€"}, {"cp1258", "\xD0", "Đ"}};
			for (const auto& [Set, Bytes, Text] : Each)
			{
				CHECK_EQ(std::string(Set) + ": " + ToUtf8(Bytes, Set), std::string(Set) + ": " + Text);
				CHECK(ReadsCharacterSet(Set));
			}
			CHECK_EQ(ToUtf8(std::string("a\0b", 3), "utf-8"), std::string("ab"));
			// Linux holds a Hebrew letter back until it knows what follows: it comes before the mark for a byte that is none, and
			// the last one of a text is not lost.
			CHECK_EQ(ToUtf8("\xF9\xEC\xE5\xED", "windows-1255"), std::string("שלום"));
			CHECK_EQ(ToUtf8("\xE0\xFF\xE1", "windows-1255"), std::string("א\xEF\xBF\xBDב"));
		});

		Run("letters: a stranger's letter chooses no converter but those, and is then read as most mail with a wrong name is", []
		{
			for (const char* Set : {"ISO-2022-CN-EXT", "ISO-2022-CN", "UTF-7", "IBM930", "SCSU", "BOCU-1", "LMBCS-1", "HZ", "utf-16", "utf-32", "iso-8859-0", "iso-8859-12", "iso-8859-16", "iso-8859-02", "iso-8859-2x", "iso-8859-", "iso-8859", "windows-1259", "windows-12511", "windows-125", "cp1259", "cp12511", "cp125", "cp874", "utf-8//TRANSLIT", " utf-8", "utf-8 ", "../../utf-8", "no-such-set"})
			{
				CHECK_EQ(std::string(Set) + (ReadsCharacterSet(Set) ? " is read" : ""), std::string(Set));
				CHECK_EQ(std::string(Set) + ": " + ToUtf8("A\xE9+AGE- ~{VP~}", Set), std::string(Set) + ": Aé+AGE- ~{VP~}");
			}
			const std::string Endless(100000, 'x');
			CHECK(!ReadsCharacterSet(Endless) && ToUtf8("A", Endless) == "A");
		});

		Run("letters: of one text at most four megabytes are read", []
		{
			constexpr size_t Most = size_t{4} << 20U;
			CHECK_EQ(ToUtf8(std::string(Most, 'x'), "utf-8").size(), Most);
			CHECK_EQ(ToUtf8(std::string(Most + 1, 'x'), "utf-8").size(), Most);
			CHECK(ToUtf8(std::string(100000, 'x'), "utf-8").capacity() < 110000); // and no more memory is held than the text takes
		});
	}

	// "text/page/cut/not text/files" of a letter of which this many bytes are kept.
	std::string KeptOf(const std::string& Raw, size_t Most)
	{
		const FLetter Came = Parse(Raw, Most);
		std::string Out = std::to_string(Came.Text.size()) + "/" + std::to_string(Came.Html.size()) + (Came.bCut ? "/cut" : "") + (Came.bNotText ? "/not text" : "");
		for (const FEnclosed& File : Came.Files)
		{
			const bool bWhole = File.Name == WholeLetterName && File.Bytes == Raw && File.Kind == "message/rfc822";
			Out += "/" + File.Name + (bWhole ? " whole" : "");
		}
		return Out;
	}

	void SizeTests()
	{
		Run("letters: of a text no more than the most is kept, and what is cut is one of the letter's files", []
		{
			const std::string Html = "Content-Type: text/html\n\n";
			const std::string Base64 = "Content-Transfer-Encoding: base64\n\n";
			const std::string Quoted = "Content-Transfer-Encoding: quoted-printable\n\n";
			CHECK_EQ(KeptOf("\n", 100), "0/0");
			CHECK_EQ(KeptOf("\n" + std::string(100, 'x'), 100), "100/0");
			CHECK_EQ(KeptOf("\n" + std::string(101, 'x'), 100), "100/0/cut/original.eml whole");
			CHECK_EQ(KeptOf("\n" + std::string(5000, 'x'), 100), "100/0/cut/original.eml whole");
			CHECK_EQ(KeptOf("\n" + std::string(98, 'x') + "é", 100), "100/0");
			CHECK_EQ(KeptOf("Content-Type: text/plain; charset=iso-8859-1\n\nx" + std::string(50, '\xE9'), 100), "99/0/cut/original.eml whole"); // longer here than it came, and cut between two letters
			CHECK_EQ(KeptOf(Base64 + ToBase64(std::string(100, 'x')), 100), "100/0");
			CHECK_EQ(KeptOf(Base64 + ToBase64(std::string(101, 'x')), 100), "100/0/cut/original.eml whole");
			CHECK_EQ(KeptOf(Quoted + Repeated("=41", 100), 100), "100/0");
			CHECK_EQ(KeptOf(Quoted + Repeated("=41", 101), 100), "100/0/cut/original.eml whole");
			CHECK_EQ(KeptOf(Html + std::string(100, 'x'), 100), "100/100");
			CHECK_EQ(KeptOf(Html + std::string(101, 'x'), 100), "100/100/cut/original.eml whole");
			const std::string Page = Repeated("<blockquote>", 20) + Repeated("x<br>", 200); // its words are longer than it is
			CHECK_EQ(KeptOf(Html + Page, Page.size()), "1240/1240/cut/original.eml whole");
			CHECK(!Parse(Html + Page, (4 * Page.size()) + 44).bCut);
		});

		Run("letters: the parts of a text are counted together, and the page apart from them", []
		{
			const auto Of = [](const std::vector<std::string>& Parts)
			{
				std::string Raw = "Content-Type: multipart/mixed; boundary=b\n\n";
				for (const std::string& One : Parts)
				{
					Raw += "--b\n" + One + "\n";
				}
				return Raw + "--b--\n";
			};
			const std::string Sixty = "\n" + std::string(60, 'x');
			const std::string Hundred = "\n" + std::string(100, 'x');
			CHECK_EQ(KeptOf(Of({Sixty, "\n" + std::string(39, 'x')}), 100), "100/0");
			CHECK_EQ(KeptOf(Of({Sixty, "\n" + std::string(40, 'x')}), 100), "100/0/cut/original.eml whole");
			const std::string Full = Of({Sixty, "\n" + std::string(39, 'x'), "\n"});
			const std::string Fits = Of({Sixty, "\n" + std::string(38, 'x'), "\n"});
			CHECK(Parse(Full, 100).bCut && !Parse(Fits, 100).bCut && Parse(Fits, 100).Text == Parse(Fits).Text); // an empty part's line counts like any other
			CHECK_EQ(KeptOf(Of({Hundred, "\nx"}), 100), "100/0/cut/original.eml whole");
			for (const size_t Before : {size_t{98}, size_t{97}}) // room for one byte, or two, of a character of three
			{
				const std::string Text = Parse(Of({"\n" + std::string(Before, 'x'), "\n€"}), 100).Text;
				CHECK_EQ(Text, std::string(Before, 'x') + "\n");
			}
			CHECK_EQ(KeptOf(Of({Hundred, "Content-Type: text/html\n\n" + std::string(100, 'y')}), 100), "100/100");
			CHECK_EQ(KeptOf(Of({Sixty, "Content-Disposition: attachment; filename=big.txt\n\n" + std::string(5000, 'x')}), 100), "60/0/big.txt"); // a file is whole
			CHECK(KeptOf(Of(std::vector<std::string>(300, "Content-Type: application/x\n\nx")), 100).starts_with("0/0/cut/"));                    // more parts than are read
		});

		Run("letters: one in a character set Strata does not read says so, and is one of its own files", []
		{
			CHECK_EQ(KeptOf("Content-Type: text/plain; charset=utf-7\n\n+AOk-", 100), "5/0/not text/original.eml whole");
			CHECK_EQ(KeptOf("Content-Type: text/plain; charset=koi8-r\n\nabc", 100), "3/0");
			CHECK_EQ(KeptOf("Content-Type: multipart/mixed; boundary=b\n\n--b\nContent-Type: text/plain; charset=utf-7\n\nx\n--b\n\ny\n--b--\n", 100), "3/0/not text/original.eml whole");
			// Also when only its subject, its writer's name or a file's name is in one.
			CHECK_EQ(KeptOf("Subject: =?utf-7?Q?+AOk-?=\n\nabc", 100), "3/0/not text/original.eml whole");
			CHECK_EQ(KeptOf("Subject: =?koi8-r?Q?=E1?= =?utf-7?Q?x?= b\n\nabc", 100), "3/0/not text/original.eml whole");
			CHECK_EQ(KeptOf("From: =?utf-7?Q?+AOk-?= <a@b.example>\n\nabc", 100), "3/0/not text/original.eml whole");
			CHECK_EQ(KeptOf("Subject: =?windows-874?Q?=A1?=\nFrom: =?iso-8859-1?Q?=E9?= <a@b.example>\n\nabc", 100), "3/0");
			const auto WithFile = [](const std::string& Kind, const std::string& Place)
			{ return "Content-Type: application/x" + Kind + "\nContent-Disposition: attachment" + Place + "\n\nabc"; };
			CHECK(Parse(WithFile("", "; filename=\"=?utf-7?Q?a?=\"")).bNotText);
			CHECK(Parse(WithFile("; name=\"=?utf-7?Q?a?=\"", "")).bNotText);
			CHECK(Parse(WithFile("", "; filename*=utf-7''a")).bNotText);
			CHECK(!Parse(WithFile("; name=\"=?koi8-r?Q?a?=\"", "; filename*=koi8-r''a")).bNotText);
			CHECK(Parse("Subject: =?utf-7?Q?a?=\n" + WithFile("", "; filename*=koi8-r''a")).bNotText); // one that is read after it changes nothing
		});

		Run("letters: the copy of one that is not shown whole names no letter and nobody it went to, and holds no file twice", []
		{
			const std::string File(3000, 'x');
			const std::string Within = "Message-ID: <inner@our.example>\r\nSubject: Before\r\nReferences:\r\n\t<first@our.example>\r\n <second@our.example>\r\nTo: Ada <ada@our.example>\r\n\r\nReferences: see page 4\r\nIn-Reply-To: <deep@our.example>\r\nThe end\r\n";
			const std::string Long(200, 'y');
			const FLetter Came = Parse("Received: from there\r\nMessage-ID: <own@outside.example>\r\nFrom: Bob <bob@customer.example>\r\nTo: ours@our.example,\r\n secret@our.example\r\nCc: copy@our.example\r\nDelivered-To: tray@our.example\r\nSubject: Hello\r\n there\r\nIn-Reply-To: <ours@our.example>\r\nReferences: <ours@our.example>\r\nContent-Type: multipart/mixed; boundary=b\r\nX-Other: <ours@our.example>\r\n\r\n--b\r\n\r\n" + Long + "\r\n--b\r\nContent-Type: application/x; name=a.x\r\n\r\n" + File + "\r\n--b\r\nContent-Type: message/rfc822\r\n\r\n" + Within + "\r\n--b\r\n\r\nLast\r\n--b--\r\n", 100);
			CHECK(Came.bCut && Came.MessageId == "<own@outside.example>" && Came.References == std::vector<std::string>{"<ours@our.example>"});
			CHECK_EQ(Came.Files.size(), 3U);
			CHECK_EQ(Came.Files.at(0).Bytes, File);
			CHECK_EQ(Came.Files.at(1).Bytes, "Subject: Before\r\nTo: Ada <ada@our.example>\r\n\r\nReferences: see page 4\r\nThe end\r\n");
			CHECK_EQ(Came.Files.at(2).Bytes, "From: Bob <bob@customer.example>\r\nSubject: Hello\r\n there\r\nContent-Type: multipart/mixed; boundary=b\r\n\r\n--b\r\n\r\n" + Long + "\r\n--b\r\nContent-Type: application/x; name=a.x\r\n\r\n\r\n--b\r\nContent-Type: message/rfc822\r\n\r\n\r\n--b\r\n\r\nLast\r\n--b--\r\n");
			// What stood above the text of one that came back is a letter's too.
			CHECK_EQ(Parse("Content-Type: text/rfc822-headers\n\nMessage-ID: <a@b>\nDate: today").Files.at(0).Bytes, "Date: today");
			CHECK_EQ(Parse("Content-Type: application/x\n\nMessage-ID: <a@b>").Files.at(0).Bytes, "Message-ID: <a@b>"); // no letter: as it came
		});

		Run("letters: of what stands above a letter only the headers read here take memory, however many there are", []
		{
			std::string Raw;
			for (int At = 0; At < 600; ++At)
			{
				Raw += "X-" + std::to_string(At) + ": <x>\n";
			}
			CHECK_EQ(Parse(Raw + "Message-ID: <a@b>\nSubject: Hello\n\nabc").MessageId + Parse(Raw + "Subject: Hello\n\nabc").Subject, "<a@b>Hello"); // they push none out that is read
			std::string Large;
			Large.reserve(size_t{51} << 20U);
			for (int At = 0; At < 500; ++At)
			{
				Large.append("X-" + std::to_string(At) + ": ").append(100000, 'x').append("\n");
			}
			const double Before = PeakMegabytes();
			CHECK(Parse(Large).Text.empty());
			CHECK(PeakMegabytes() - Before < 25); // half of what they are long
			CHECK_EQ(Parse("Subject: one\nSubject: two\n\n").Subject, "one");
			CHECK_EQ(Parse("Subject: " + std::string(150000, 'x') + "\n y\n\n").Subject.size(), 100000U);
			CHECK_EQ(Parse("Subject: " + std::string(99999, 'x') + "\n yz\n\n").Subject.size(), 100000U);
		});

		Run("letters: a megabyte of a text is kept unless said otherwise, and a subject longer than is shown says so", []
		{
			constexpr size_t Megabyte = size_t{1} << 20U;
			CHECK(!Parse("\n" + std::string(Megabyte, 'x')).bCut);
			const FLetter Long = Parse("\n" + std::string(Megabyte + 1, 'x'));
			CHECK(Long.bCut && Long.Text.size() == Megabyte);
			CHECK_EQ(KeptOf("Subject: " + std::string(1000, 'x') + "\n\nHello", 100), "5/0");
			CHECK_EQ(KeptOf("Subject: " + std::string(1001, 'x') + "\n\nHello", 100), "5/0/cut/original.eml whole");
		});
	}

	void SendingTests()
	{
		Run("sending: a letter is handed over encrypted, with the name and password or the permission", []
		{
			using EOffice = Pretend::FPostOffice::ESafety;
			for (const auto& [Theirs, Ours] : {std::pair{EOffice::Tls, ESafety::Tls}, std::pair{EOffice::StartTls, ESafety::StartTls}, std::pair{EOffice::None, ESafety::None}})
			{
				Pretend::FPostOffice Office(Theirs);
				Office.User = "ada";
				Office.Password = "secret";
				Office.Token = "a-token";
				const FServerAddress Address = AddressOf(Office, Ours);
				{
					FSmtp Smtp(Address, {.User = "ada", .Password = "secret", .Token = ""});
					Smtp.Send("mail@my.example", "bob@there.example", Compose(Simple()));
					FLetter Dots = Simple();
					Dots.Text = ".hidden\n.\n..";
					Smtp.Send("mail@my.example", "eve@there.example", Compose(Dots)); // a second one on the same connection
				}
				Office.Offers = "AUTH LOGIN XOAUTH2";
				FSmtp(Address, {.User = "ada", .Password = "secret", .Token = ""}).Send("mail@my.example", "c@there.example", "Subject: no end");
				FSmtp(Address, {.User = "ada", .Password = "", .Token = "a-token"}).Send("mail@my.example", "d@there.example", "x\r\n");
				const std::vector<Pretend::FTaken> Taken = Office.Taken();
				CHECK_EQ(Taken.size(), size_t(4));
				CHECK(Taken.at(0).From == "mail@my.example" && Taken.at(0).To == "bob@there.example" && Taken.at(0).Letter().Text == "Hello Bob,\n\nit is on its way.\n");
				CHECK_EQ(Taken.at(1).Letter().Text, std::string(".hidden\n.\n..\n"));
				CHECK_EQ(Taken.at(2).Raw, std::string("Subject: no end\r\n"));
				CHECK_EQ(Taken.at(3).Raw, std::string("x\r\n"));
				CHECK(TroubleOf([&]
				{ std::ignore = FSmtp(Address, {"ada", "wrong", ""}); })
				          .starts_with(Login + " The mail server did not let Strata in (535)"));
				CHECK(TroubleOf([&]
				{ std::ignore = FSmtp(Address, {"ada", "", "old"}); })
				          .starts_with(Login));
				Office.Offers = "AUTH PLAIN";
				CHECK(TroubleOf([&]
				{ std::ignore = FSmtp(Address, {"ada", "wrong", ""}); })
				          .starts_with(Login));
			}
		});
		Run("sending: a server that takes too long over one answer is not waited for, however often it says a little (S29)", []
		{
			const auto Serve = [](Pretend::FTalk& Talk)
			{
				for (int Nth = 0; Nth < 20; ++Nth)
				{
					Talk.Write("220-still here\r\n");
					std::this_thread::sleep_for(std::chrono::milliseconds(50));
				}
				Talk.Write("220 hello\r\n");
			};
			const Pretend::FListener Server(true, Serve);
			CHECK_EQ(TroubleOf([&]
			{ std::ignore = FSmtp(AddressOf(Server, ESafety::Tls), {}, std::chrono::milliseconds(200)); }),
			         Later + " " + Server.Address + " takes too long to answer.");
			CHECK(!Strata::HasPart(TroubleOf([&]
			{ std::ignore = FSmtp(AddressOf(Server, ESafety::Tls), {}); }),
			                       "too long")); // with time enough, the greeting is read and it goes on
		});
		Run("sending: what a server refuses, and what it only puts off", []
		{
			Pretend::FPostOffice Office;
			Office.Unknown = "nobody@there.example";
			const FServerAddress Address = AddressOf(Office, ESafety::Tls);
			FSmtp Smtp(Address, {});
			CHECK_EQ(TroubleOf([&]
			{ Smtp.Send("a@my.example", "nobody@there.example", "x"); }),
			         ForGood + " The mail server said: 550 5.1.1 no such mailbox here");
			Smtp.Send("a@my.example", "bob@there.example", "x"); // the next one is not held up by it
			Office.bBusy = true;
			CHECK(TroubleOf([&]
			{ Smtp.Send("a@my.example", "bob@there.example", "x"); })
			          .starts_with(Later + " The mail server said: 451"));
			Office.bBusy = false;
			for (const char* Bad : {"", "bob", "bob@", "@there", "bob@there> NOTIFY=x", "a@b\r\nRCPT TO:<c@d", "a b@c", "two@a.example,three@a.example"})
			{
				CHECK(TroubleOf([&]
				{ Smtp.Send("a@my.example", Bad, "x"); })
				          .starts_with(ForGood));
			}
			CHECK(TroubleOf([&]
			{ Smtp.Send("a@my.example", "jürgen@there.example", "x"); })
			          .starts_with(ForGood)); // it did not say it takes such letters
			CHECK_EQ(Office.Taken().size(), size_t(1));
			Office.bHangsUp = true; // it may have arrived: nobody knows
			CHECK(TroubleOf([&]
			{ Smtp.Send("a@my.example", "bob@there.example", "x"); })
			          .starts_with(Unsure));
			Office.bHangsUp = false;
			FSmtp Next(Address, {});
			Office.Verdict = "554 5.7.1 looks like advertising"; // read, and not taken
			CHECK_EQ(TroubleOf([&]
			{ Next.Send("a@my.example", "bob@there.example", "x"); }),
			         ForGood + " The mail server said: 554 5.7.1 looks like advertising");
			Office.Verdict = "452 4.2.2 full";
			CHECK_EQ(TroubleOf([&]
			{ Next.Send("a@my.example", "bob@there.example", "x"); }),
			         Later + " The mail server said: 452 4.2.2 full");
		});
		Run("sending: who logs in, in which way, and who does not", []
		{
			Pretend::FPostOffice Open;
			FSmtp(AddressOf(Open, ESafety::Tls), {}).Send("a@my.example", "bob@there.example", "x");
			CHECK(Becomes([&]
			{ return Open.Heard().back() == "QUIT"; }));
			CHECK(!AnyBeginsWith(Open.Heard(), "AUTH"));
			Pretend::FPostOffice Office;
			Office.User = "ada";
			Office.Password = "secret";
			const auto Enter = [&](const FLogin& Who)
			{
				return TroubleOf([&]
				{ std::ignore = FSmtp(AddressOf(Office, ESafety::Tls), Who); });
			};
			Office.Offers = "AUTH LOGIN\r\n250-NOPLAIN"; // the second line speaks of no login
			CHECK_EQ(Enter({"ada", "secret", ""}), "");
			Office.Offers = "AUTH PLAIN LOGIN";
			CHECK_EQ(Enter({"ada", "secret", ""}), "");
			CHECK(AnyBeginsWith(Office.Heard(), "AUTH PLAIN "));
			Office.Token = "a-token";
			Office.Offers = "AUTH XOAUTH2";
			for (const bool bAsks : {true, false})
			{
				Office.bAsksWhy = bAsks;
				CHECK_EQ(Enter({"ada", "", "old"}), Login + " The mail server did not let Strata in (535).");
				CHECK_EQ(Enter({"ada", "", "a-token"}), "");
			}
		});
		Run("sending: no password goes to a server that offers no login, and none is repeated in what is said of a refusal (719)", []
		{
			Pretend::FPostOffice Office;
			Office.User = "ada";
			Office.Password = "secret";
			Office.Token = "a-token";
			const auto Enter = [&](const FLogin& Who)
			{
				return TroubleOf([&]
				{ std::ignore = FSmtp(AddressOf(Office, ESafety::Tls), Who); });
			};
			Office.Offers = "AUTH CRAM-MD5"; // none that is known here
			CHECK_EQ(Enter({"ada", "secret", ""}), Login + " The mail server takes no login with a password.");
			CHECK_EQ(Enter({"ada", "", "a-token"}), Login + " The mail server takes no login with a provider's permission.");
			Office.Offers = "AUTH XOAUTH2";
			CHECK_EQ(Enter({"ada", "secret", ""}), Login + " The mail server takes no login with a password.");
			Office.Offers = "AUTH PLAIN LOGIN";
			CHECK_EQ(Enter({"ada", "", "a-token"}), Login + " The mail server takes no login with a provider's permission.");
			CHECK(!AnyBeginsWith(Office.Heard(), "AUTH")); // nothing was sent to any of them
			// Whatever it answers a login with, and in whatever writing it repeats what it was sent: the number alone is passed on.
			const std::string Password = "secret";
			const std::string Backwards(Password.rbegin(), Password.rend());
			for (const std::string& Words : {Password, ToBase64(Password), Backwards, std::string("5.7.8 736563726574")})
			{
				Office.Offers = "AUTH PLAIN";
				Office.Says = {{"AUTH", std::format("535-{0}\r\n535 {0}\r\n", Words)}};
				CHECK_EQ(Enter({"ada", Password, ""}), Login + " The mail server did not let Strata in (535).");
				Office.Offers = "AUTH LOGIN XOAUTH2";
				CHECK_EQ(Enter({"ada", Password, ""}), Login + " The mail server did not let Strata in (535).");
				Office.Says = {{"AUTH", "454 later, " + Words}};
				CHECK_EQ(Enter({"ada", "", Password}), Later + " The mail server did not let Strata in (454).");
			}
		});
		Run("sending: what can be an address in a letter", []
		{
			for (const char* Good : {"a@b", "o'neill+x~y!@there.example", "jürgen@there.example"})
			{
				CHECK(IsAddress(Good));
			}
			for (const char* Bad : {"a<b@c", "a>b@c", "a,b@c", "a;b@c", "a\"b@c", "a\x7F@b", "a b@c", "a\nb@c", "@b", "a@", "a"})
			{
				CHECK(!IsAddress(Bad));
			}
		});
		Run("sending: addresses with letters of other alphabets, where the server takes them", []
		{
			Pretend::FPostOffice Office;
			Office.Offers = "SMTPUTF8";
			FSmtp(AddressOf(Office, ESafety::Tls), {}).Send("a@my.example", "jürgen@there.example", "x");
			CHECK_EQ(Office.Taken().at(0).To, std::string("jürgen@there.example"));
			CHECK(Office.Taken().at(0).bLetters);
			FSmtp(AddressOf(Office, ESafety::Tls), {}).Send("a@my.example", "bob@there.example", "x");
			CHECK(!Office.Taken().at(1).bLetters); // said only where it is so: not every server on the way takes it
			Pretend::FPostOffice Less(Pretend::FPostOffice::ESafety::StartTls);
			Less.OffersOpen = "SMTPUTF8"; // what was said before the encryption, by whomever, counts for nothing
			FSmtp Smtp(AddressOf(Less, ESafety::StartTls), {});
			for (const auto& Both : {std::pair{"a@my.example", "jürgen@there.example"}, std::pair{"jürgen@my.example", "b@there.example"}})
			{
				CHECK(TroubleOf([&]
				{ Smtp.Send(Both.first, Both.second, "x"); })
				          .starts_with(ForGood + " The mail server takes no addresses with letters like those in "));
			}
		});
	}

	void ConnectionTests()
	{
		Run("connections: only with the server that was meant, and only encrypted", []
		{
			Pretend::FPostOffice const Office;
			FServerAddress Address = AddressOf(Office, ESafety::Tls);
			Address.Host = "localhost"; // the certificate is for this name too
			FSmtp(Address, {}).Send("a@my.example", "b@there.example", "x");
			FServerAddress Stranger = Address;
			Stranger.Certificate.clear(); // nobody this computer trusts has signed it
			CHECK(TroubleOf([&]
			{ std::ignore = FSmtp(Stranger, {}); })
			          .starts_with(ForGood + " No encrypted connection to localhost: its certificate is not trusted"));
			Stranger.Certificate = "nonsense";
			CHECK(TroubleOf([&]
			{ std::ignore = FSmtp(Stranger, {}); })
			          .starts_with(ForGood + " What was given as the server's certificate is none."));
			const Pretend::FPostOffice Other(Pretend::FPostOffice::ESafety::Tls, "127.0.0.2"); // shows the certificate of 127.0.0.1
			CHECK(Strata::HasPart(TroubleOf([&]
			{ std::ignore = FSmtp(AddressOf(Other, ESafety::Tls), {}); }),
			                      "mismatch"));
			CHECK_EQ(Office.Taken().size(), size_t(1));
		});
		Run("connections: what somebody in between slips in before the encryption is not read", []
		{
			Pretend::FPostOffice Office(Pretend::FPostOffice::ESafety::StartTls);
			Office.Injected = "250 AUTH PLAIN\r\n";
			CHECK(Strata::HasPart(TroubleOf([&]
			{ std::ignore = FSmtp(AddressOf(Office, ESafety::StartTls), {"ada", "secret", ""}); }),
			                      "spoke before"));
		});
		Run("connections: a certificate is asked for the server's name, and only that", []
		{
			std::mutex Mutex;
			std::vector<std::string> Names;
			const auto Serve = [&](Pretend::FTalk& Talk)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Names.push_back(Talk.AskedName());
				Talk.Write("hello\n");
			};
			const auto Enter = [](const Pretend::FListener& Server, const char* Host)
			{
				FServerAddress Address = AddressOf(Server, ESafety::Tls);
				Address.Host = Host;
				return TroubleOf([&]
				{ FConnection(Address).ReadLine(); });
			};
			{
				const Pretend::FListener Server(true, Serve);
				CHECK_EQ(Enter(Server, "localhost"), "");
				CHECK_EQ(Enter(Server, "127.0.0.1"), "");
			}
			CHECK_EQ(Names, (std::vector<std::string>{"localhost", ""})); // an address is no name to ask for
			const Pretend::FListener Another(true, Serve, "127.0.0.1", Pretend::ShownFor({"other.example"}));
			CHECK(Strata::HasPart(Enter(Another, "localhost"), "ostname mismatch"));
			const Pretend::FListener Part(true, Serve, "127.0.0.1", Pretend::ShownFor({"ma*.host.localhost"})); // only a whole part of a name may be left open
			CHECK(Strata::HasPart(Enter(Part, "mail.host.localhost"), "ostname mismatch"));
			const Pretend::FListener Whole(true, Serve, "127.0.0.1", Pretend::ShownFor({"*.host.localhost"}));
			CHECK_EQ(Enter(Whole, "mail.host.localhost"), "");
		});
		Run("connections: what this computer trusts, and the one certificate that was given", []
		{
			const auto Serve = [](Pretend::FTalk& Talk)
			{
				Talk.Write("hello\n");
			};
			const Pretend::FListener Signed(true, Serve, "127.0.0.1", Pretend::ShownSignedByAnother());
			FServerAddress Address = AddressOf(Signed, ESafety::Tls);
			Address.Host = "localhost";
			CHECK_EQ(FConnection(Address).ReadLine(), "hello"); // whoever signed it: it was given as this server's
			Address.Certificate.clear();
			const std::string Untrusted = TroubleOf([&]
			{ FConnection Never(Address); });
			CHECK(Untrusted.starts_with(ForGood + " No encrypted connection to localhost: its certificate is not trusted (unable to get local issuer certificate; the last certificate it sent is signed by /"));
			const std::optional<Pretend::FShown> Trusted = Pretend::ShownTrustedHere();
			if (!Trusted)
			{
				return;
			}
			const Pretend::FListener Thief(true, Serve, "127.0.0.1", Trusted);
			Address = AddressOf(Thief, ESafety::Tls);
			Address.Certificate.clear();
			const std::string Said = TroubleOf([&]
			{ FConnection Never(Address); });
			CHECK_EQ(Said, ForGood + " No encrypted connection to 127.0.0.1: its certificate is not trusted (IP address mismatch)."); // it is for somebody else; who signed it is trusted
		});
		Run("connections: no encryption older than TLS 1.2, even where this computer's settings allow it", []
		{
			const std::filesystem::path Settings = OwnTempPath("openssl.cnf");
			std::ofstream(Settings) << "openssl_conf = all\n[all]\nssl_conf = kinds\n[kinds]\nsystem_default = weak\n[weak]\nMinProtocol = TLSv1\nCipherString = DEFAULT:@SECLEVEL=0\n";
			CHECK_EQ(CONF_modules_load_file(Settings.string().c_str(), nullptr, 0), 1);
			std::filesystem::remove(Settings);
			const auto Enter = [](int Newest)
			{
				Pretend::FShown Shown = Pretend::ShownFor({"127.0.0.1"});
				Shown.Newest = Newest;
				const Pretend::FListener Server(true, [](Pretend::FTalk& Talk)
				{ Talk.Write("hello\n"); }, "127.0.0.1", Shown);
				return TroubleOf([&]
				{ FConnection(AddressOf(Server, ESafety::Tls)).ReadLine(); });
			};
			CHECK_EQ(Enter(TLS1_2_VERSION), "");
			CHECK(Enter(TLS1_1_VERSION).starts_with(Later + " No encrypted connection to 127.0.0.1"));
		});
		Run("connections: what one knows of itself, and how it ends", []
		{
			std::atomic<int> Ends = 0;
			std::mutex Mutex;
			std::vector<std::string> Lines;
			const Pretend::FListener Server(true, [&](Pretend::FTalk& Talk)
			{
				Talk.Write("one\ntwo\n");
				for (std::string Line; Talk.ReadLine(Line);)
				{
					const std::scoped_lock<std::mutex> Lock(Mutex);
					Lines.push_back(Line);
				}
				Ends += Talk.SaidItEnds() ? 1 : 100;
			}, "127.0.0.2", Pretend::ShownFor({"127.0.0.2"}));
			{
				FConnection Connection(AddressOf(Server, ESafety::Tls));
				CHECK(Connection.IsEncrypted() && Connection.IsPrivate());
				CHECK_EQ(Connection.ReadLine(), "one");
				CHECK(Connection.Wait(std::chrono::milliseconds(0))); // the second has come with the first
				CHECK_EQ(Connection.ReadLine(), "two");
				CHECK(!Connection.Wait(std::chrono::milliseconds(30)));
				Connection.Write("H");
				Connection.Write("i\r\n");
			}
			CHECK(Becomes([&]() noexcept
			{ return Ends > 0; }));
			CHECK_EQ(Ends.load(), 1); // it says that it ends: the other side knows that nothing was cut off
			CHECK_EQ(Lines, std::vector<std::string>{"Hi"});
			const Pretend::FPostOffice Stranger(Pretend::FPostOffice::ESafety::StartTls);
			FServerAddress Address = AddressOf(Stranger, ESafety::StartTls);
			Address.Certificate.clear();
			FConnection Refused(Address);
			Refused.ReadLine();
			Refused.Write("STARTTLS\r\n");
			Refused.ReadLine();
			CHECK(TroubleOf([&]
			{ Refused.Encrypt(); })
			          .starts_with(ForGood));
			CHECK(!Refused.IsEncrypted());
		});
		Run("connections: a line has a most, and a server that takes nothing is not waited for without end", []
		{
			std::atomic<bool> bOver = false;
			const Pretend::FListener Server(false, [&](Pretend::FTalk& Talk)
			{
				Talk.Write("one\nhello");
				std::string Line;
				Talk.ReadLine(Line);
				Talk.Write("\nhello!");
				Becomes([&]() noexcept
				{ return bOver.load(); }); // not for ever: a test that stops early would wait for this server without end
			});
			FConnection Connection(AddressOf(Server, ESafety::None));
			CHECK_EQ(Connection.ReadLine(), "one");
			Connection.Write("go on\n");
			CHECK_EQ(Connection.ReadLine(5), "hello");
			CHECK_EQ(TroubleOf([&]
			{ Connection.ReadLine(5); }),
			         ForGood + " 127.0.0.1 sent a line without an end.");
			// One that takes nothing of what is written to it, however long: only for it is the patience short.
			const Pretend::FListener Deaf(false, [&](Pretend::FTalk&)
			{ Becomes([&]() noexcept
			  { return bOver.load(); }); });
			FServerAddress Impatient = AddressOf(Deaf, ESafety::None);
			Impatient.Patience = std::chrono::milliseconds(500);
			FConnection Unread(Impatient);
			CHECK_EQ(TroubleOf([&]
			{ Unread.Write(std::string(size_t{256} << 20U, 'x')); }),
			         Later + " The connection to 127.0.0.1 broke.");
			bOver = true;
		});
		Run("connections: those that failed leave nothing behind", []
		{
			const Pretend::FListener Plain(false, [](Pretend::FTalk& Talk)
			{
				Talk.Write("220 I speak in the open\r\n");
				for (std::string Line; Talk.ReadLine(Line);) // gone too early, what it said would be lost
				{
				}
			});
			const Pretend::FListener Short(true, [](Pretend::FTalk& Talk)
			{ Talk.Write("one\n"); });
			const auto Enter = [](FServerAddress Address, const std::string& Certificate)
			{
				Address.Certificate = Certificate;
				ERR_raise(ERR_LIB_USER, ERR_R_INTERNAL_ERROR); // somebody's before, which is not why this fails
				return TroubleOf([&]
				{
					FConnection Connection(Address);
					Connection.ReadLine();
					Connection.ReadLine();
				});
			};
			CHECK_EQ(Enter(AddressOf(Plain, ESafety::Tls), Plain.Certificate), Later + " No encrypted connection to 127.0.0.1: wrong version number.");
			CHECK_EQ(ERR_peek_error(), 0UL);
			CHECK(Enter(AddressOf(Short, ESafety::Tls), Short.Certificate).starts_with(Later + " 127.0.0.1 "));
			CHECK_EQ(ERR_peek_error(), 0UL);
			CHECK(Enter(AddressOf(Short, ESafety::Tls), "nonsense").starts_with(ForGood));
			CHECK_EQ(ERR_peek_error(), 0UL);
			const Pretend::FNobody Nobody;
			const int Before = Pretend::OpenHandles();
			for (int Try = 0; Try < 40; ++Try)
			{
				CHECK(TroubleOf([&]
				{ FConnection Never({"127.0.0.1", Nobody.Port, ESafety::None, "", std::chrono::milliseconds(10)}); })
				          .starts_with(Later));
			}
			CHECK(Pretend::OpenHandles() - Before < 20);
		});
		Run("connections: a server that is not there, is none, or does not answer", []
		{
			// Nobody there, a name that is none, and one that says nothing: what comes of these is the same however late
			// it comes, so the patience is short.
			Pretend::AllowPretendServers();
			const Pretend::FNobody Nobody;
			FServerAddress Address{.Host = "127.0.0.1", .Port = Nobody.Port, .Safety = ESafety::None, .Certificate = "", .Patience = std::chrono::milliseconds(300)};
			CHECK(TroubleOf([&]
			{ std::ignore = FSmtp(Address, {}); })
			          .starts_with(Later + " 127.0.0.1 does not answer"));
			Address.Host = "no-such-host.invalid";
			CHECK(TroubleOf([&]
			{ std::ignore = FSmtp(Address, {}); })
			          .starts_with(Later + " There is no server called"));
			const Pretend::FListener Silent(false, [](Pretend::FTalk& Talk)
			{ std::string Line; Talk.ReadLine(Line); });
			Address = {.Host = "127.0.0.1", .Port = Silent.Port, .Safety = ESafety::None, .Certificate = "", .Patience = std::chrono::milliseconds(300)};
			CHECK(TroubleOf([&]
			{ std::ignore = FSmtp(Address, {}); })
			          .starts_with(Later + " 127.0.0.1 stopped answering"));
			Address.Patience = Unhurried; // from here on the servers answer, and are waited for (it failed once on a busy computer)
			const Pretend::FListener Web(false, [](Pretend::FTalk& Talk)
			{ Talk.Write("HTTP/1.1 400 Bad Request\r\n"); });
			Address.Port = Web.Port;
			CHECK(TroubleOf([&]
			{ std::ignore = FSmtp(Address, {}); })
			          .starts_with(ForGood + " What answers there is no mail server"));
			for (const std::string Hello : {"", "25", "2x0 hello", "220"})
			{
				Pretend::FPostOffice Short(Pretend::FPostOffice::ESafety::None);
				Short.Hello = Hello;
				CHECK_EQ(TroubleOf([&]
				{ std::ignore = FSmtp(AddressOf(Short, ESafety::None), {}); }),
				         Hello == "220" ? "" : ForGood + " What answers there is no mail server.");
			}
			const Pretend::FListener Leaving(false, [](Pretend::FTalk&) noexcept {});
			Address.Port = Leaving.Port;
			CHECK_EQ(TroubleOf([&]
			{ std::ignore = FSmtp(Address, {}); }),
			         Later + " 127.0.0.1 closed the connection.");
			const Pretend::FListener Endless(false, [](Pretend::FTalk& Talk)
			{ for (int Part = 0; Part < 100; ++Part) { Talk.Write(std::string(4096, 'x')); } });
			Address.Port = Endless.Port;
			CHECK_EQ(TroubleOf([&]
			{ std::ignore = FSmtp(Address, {}); }),
			         ForGood + " 127.0.0.1 sent a line without an end.");
			Pretend::FPostOffice Full(Pretend::FPostOffice::ESafety::None);
			Full.Hello = "421 full";
			Address.Port = Full.Port();
			CHECK(TroubleOf([&]
			{ std::ignore = FSmtp(Address, {}); })
			          .starts_with(Later + " The mail server does not take letters now: full"));
		});
		Run("connections: no password goes to another computer unencrypted", []
		{
			const Pretend::FPostOffice Office(Pretend::FPostOffice::ESafety::None);
			const Pretend::FPostOffice Other(Pretend::FPostOffice::ESafety::None, "127.0.0.2"); // the second stands in for another computer
			{
				const FConnection Here(AddressOf(Office, ESafety::None));
				CHECK(Here.IsPrivate() && !Here.IsEncrypted());
				const Pretend::FPostOffice Long(Pretend::FPostOffice::ESafety::None, "::1");
				CHECK(FConnection(AddressOf(Long, ESafety::None)).IsPrivate()); // this computer by its other address
			}
			CHECK(TroubleOf([&]
			{ std::ignore = FSmtp(AddressOf(Other, ESafety::None), {"ada", "secret", ""}); })
			          .starts_with(ForGood + " A password is not sent"));
			const Pretend::FMailbox Box(Pretend::FPostOffice::ESafety::None, "127.0.0.2");
			CHECK(TroubleOf([&]
			{ std::ignore = FImap({"127.0.0.2", Box.Port(), ESafety::None, "", Unhurried}, {"in", "secret", ""}); })
			          .starts_with(ForGood + " A password is not sent"));
			CHECK(!AnyBeginsWith(Other.Heard(), "AUTH") && Box.Heard().size() == 1);
		});
	}

	FServerAddress AddressOf(const Pretend::FMailbox& Box, ESafety Safety)
	{
		return {.Host = "localhost", .Port = Box.Port(), .Safety = Safety, .Certificate = Box.Certificate(), .Patience = Unhurried};
	}

	void MailboxTests()
	{
		using EPretend = Pretend::FPostOffice::ESafety;
		Run("mailbox: letters are fetched once, in their order, and marked as read", []
		{
			for (const auto& [Theirs, Ours] : std::vector<std::pair<EPretend, ESafety>>{{EPretend::None, ESafety::None}, {EPretend::StartTls, ESafety::StartTls}, {EPretend::Tls, ESafety::Tls}})
			{
				Pretend::FMailbox Box(Theirs);
				std::string First = "Subject: one\r\n\r\nUID 99 {5}\r\n";
				for (int Nth = 0; Nth < 30; ++Nth)
				{
					First += "s" + std::to_string(Nth) + " NO\r\n"; // none of it is the server's word, whatever the command is called
				}
				const std::string Second = "Subject: two\r\n\r\n" + std::string(100000, 'x');
				Box.Put("Subject: before\r\n\r\n");
				FImap Reader(AddressOf(Box, Ours), {.User = "in", .Password = "secret", .Token = ""});
				CHECK(Reader.Edition == 7 && Reader.Next == 2 && Reader.CanListen());
				CHECK(Reader.From(Reader.Next).empty()); // though the server names the last one
				Box.Put(First);
				Box.Put(Second);
				const std::vector<FImap::FWaiting> Waiting = Reader.From(2);
				CHECK(Waiting.size() == 2 && Waiting.at(0).Number == 2 && Waiting.at(0).Bytes == First.size() && Waiting.at(1).Number == 3);
				CHECK(Reader.Fetch(2) == First && Reader.Fetch(3) == Second && Reader.Fetch(3, true) == "Subject: two\r\n\r\n");
				CHECK(Box.Read().empty());
				Reader.MarkRead(3);
				CHECK(Box.Read() == std::vector<uint32_t>{3});
				Box.Remove(2);
				CHECK_EQ(Reader.Fetch(2), std::string());
			}
		});
		Run("mailbox: it says by itself when a letter comes", []
		{
			Pretend::FMailbox Box;
			FImap Reader(AddressOf(Box, ESafety::Tls), {.User = "in", .Password = "secret", .Token = ""});
			Reader.BeginListening();
			CHECK(!Reader.Hears(std::chrono::milliseconds(30)));
			Box.Put("Subject: one\r\n\r\n");
			CHECK(Reader.Hears(Unhurried) && Reader.Hears(std::chrono::milliseconds(0)));
			Reader.EndListening();
			CHECK_EQ(Reader.From(1).size(), size_t(1));
			Reader.BeginListening();
			CHECK(!Reader.Hears(std::chrono::milliseconds(30)));
			Pretend::FMailbox Deaf;
			Deaf.Offers = "";
			CHECK(!FImap(AddressOf(Deaf, ESafety::Tls), {"in", "secret", ""}).CanListen());
			Deaf.Offers = "IDLE";
			Deaf.OffersWithin = "QUOTA"; // what counts is what is offered to somebody who is let in
			CHECK(!FImap(AddressOf(Deaf, ESafety::Tls), {"in", "secret", ""}).CanListen());
		});
		Run("mailbox: what it says before it listens, that it does not, and how one leaves", []
		{
			Pretend::FMailbox Box;
			const FLogin Who{.User = "in", .Password = "secret", .Token = ""};
			CHECK(FImap(AddressOf(Box, ESafety::Tls), Who).CanListen());
			CHECK(Becomes([&]
			{ return Box.Heard().back().ends_with(" LOGOUT"); }));
			CHECK(!AnyBeginsWith(Box.Heard(), "DONE"));
			Box.BeforeListening = "* 3 EXISTS\r\n";
			{
				FImap Reader(AddressOf(Box, ESafety::Tls), Who);
				Reader.BeginListening();
				CHECK(Reader.Hears(std::chrono::milliseconds(0))); // a letter came just before
			}
			CHECK(Becomes([&]
			{ return AnyBeginsWith(Box.Heard(), "DONE"); }));
			Box.Says["IDLE"] = "% NO not now\r\n";
			FImap Reader(AddressOf(Box, ESafety::Tls), Who);
			CHECK_EQ(TroubleOf([&]
			{ Reader.BeginListening(); }),
			         ForGood + " The mailbox said: s5 NO not now");
		});
		Run("mailbox: of a server's answers only what is a letter that was asked for", []
		{
			Pretend::FMailbox Box;
			FImap Reader(AddressOf(Box, ESafety::Tls), {.User = "in", .Password = "secret", .Token = ""});
			Box.Says["UID FETCH"] = "* 3 FETCH (UID 7 RFC822.SIZE 70)\r\n* 1 FETCH (UID 5 RFC822.SIZE 50)\r\n* 2 FETCH (UID 6 RFC822.SIZE 60)\r\n* 4 FETCH (UID 8 FLAGS ())\r\n* 5 FETCH (RFC822.SIZE 90)\r\n* 6 FETCH (UID 4 RFC822.SIZE 40)\r\n% OK UID 9 RFC822.SIZE 99\r\n";
			std::string Found;
			for (const FImap::FWaiting& One : Reader.From(5))
			{
				Found += std::to_string(One.Number) + ":" + std::to_string(One.Bytes) + " ";
			}
			CHECK_EQ(Found, "5:50 6:60 7:70 ");
			// 4294967301 cut to 32 bits would be letter 5.
			Box.Says["UID FETCH"] = "* 1 FETCH (UID 4294967301 RFC822.SIZE 50)\r\n% OK\r\n";
			CHECK_EQ(TroubleOf([&]
			{ Reader.From(5); }),
			         ForGood + " The mailbox gave a number larger than mailboxes have.");
			Box.Says["UID FETCH"] = "* 1 FETCH (UID 4294967295 RFC822.SIZE 50)\r\n% OK\r\n";
			CHECK_EQ(Reader.From(5).at(0).Number, UINT32_MAX);
			// A mailbox's own number is only compared, so one past 32 bits keeps nobody from reading it; the number of its next letter does.
			const auto Opened = [](const std::string& Edition, const std::string& Next)
			{
				Pretend::FMailbox Numbered; // one of its own: a mailbox speaks with one at a time
				Numbered.Says["SELECT"] = "* OK [UIDVALIDITY " + Edition + "] same numbers\r\n* OK [UIDNEXT " + Next + "] next\r\n% OK\r\n";
				const FImap Again(AddressOf(Numbered, ESafety::Tls), {.User = "in", .Password = "secret", .Token = ""});
				return std::to_string(Again.Edition) + " " + std::to_string(Again.Next);
			};
			CHECK_EQ(Opened("4294967303", "4294967295"), "7 4294967295");
			CHECK_EQ(TroubleOf([&]
			{ Opened("7", "4294967296"); }),
			         ForGood + " The mailbox gave a number larger than mailboxes have.");
			Box.Says["UID FETCH"] = "* 2 FETCH (UID 2 FLAGS (\\Seen))\r\n* 1 FETCH (UID 9 BODY[] {5}\r\nother)\r\n* 2 FETCH (UID 2 BODY[] {3}\r\nown)\r\n% OK\r\n";
			CHECK_EQ(Reader.Fetch(2), "own");
			Box.Says["UID FETCH"] = "+ more?\r\n* 2 FETCH (UID 2 BODY[] {3}\r\nown)\r\n% OK\r\n";
			CHECK_EQ(Reader.Fetch(2), "own");
		});
		Run("mailbox: more than a letter can be is not read, however it is cut", []
		{
			constexpr size_t Most = size_t{64} << 20U;
			Pretend::FMailbox Box;
			const auto Fetched = [&](const std::string& Answer)
			{
				Box.Says["UID FETCH"] = Answer;
				return TroubleOf([&]
				{ FImap(AddressOf(Box, ESafety::Tls), {.User = "in", .Password = "secret", .Token = ""}).Fetch(1); });
			};
			const std::string Before = "* 1 FETCH (UID 1 BODY[] {";
			const std::string TooMuch = ForGood + " The mailbox sent more than a letter can be.";
			const size_t Line = Before.size() + std::to_string(Most).size() + 3; // with its "}" and its end
			CHECK_EQ(Fetched(Before + std::to_string(Most - Line + 1) + "}\r\n"), TooMuch);
			CHECK_EQ(Fetched(Before + std::to_string(~size_t{0}) + "}\r\n"), TooMuch);
			CHECK_EQ(Fetched(Before + "5}\r\nhello {" + std::to_string(Most - Line) + "}\r\n"), TooMuch);
			std::string Endless;
			for (int Nth = 0; Nth < 200001; ++Nth)
			{
				Endless += "* x\r\n";
			}
			CHECK_EQ(Fetched(Endless), ForGood + " What answers there is no mailbox.");
		});
		Run("mailbox: a letter of exactly the most there can be is read", []
		{
			Pretend::FMailbox Box(EPretend::None);
			const size_t Most = (size_t{64} << 20U) - std::string("* 1 FETCH (UID 1 BODY[] {67108864}\r\n)\r\ns5 OK fetched\r\n").size();
			Box.Put(std::string(Most, 'x'));
			CHECK_EQ(FImap(AddressOf(Box, ESafety::None), {"in", "secret", ""}).Fetch(1).size(), Most);
		});
		Run("mailbox: all that is said to one command comes out of one count, its lines and their ends too", []
		{
			const std::string TooMuch = ForGood + " The mailbox sent more than a letter can be.";
			Pretend::FMailbox Box;
			Box.Put(std::string(1000, 'x'));
			const FLogin Who{.User = "in", .Password = "secret", .Token = ""};
			const size_t Whole = std::string("* 1 FETCH (UID 1 BODY[] {1000}\r\n)\r\ns5 OK fetched\r\n").size() + 1000;
			for (const size_t Given : {Whole, Whole - 1})
			{
				FImap Reader(AddressOf(Box, ESafety::Tls), Who);
				Reader.CommandBytes = Given;
				const std::string Trouble = TroubleOf([&]
				{ CHECK_EQ(Reader.Fetch(1).size(), size_t(1000)); });
				CHECK_EQ(Trouble, Given == Whole ? "" : TooMuch);
			}
			// A server that goes on talking is listened to as long, and no longer: before it answers, and before it listens.
			const std::string Talk = Repeated("* 1 EXISTS\r\n", 100);
			Box.Says["UID FETCH"] = Talk + "% OK\r\n";
			Box.BeforeListening = Talk;
			for (const size_t Given : {Talk.size() + 7, Talk.size() + 6})
			{
				FImap Reader(AddressOf(Box, ESafety::Tls), Who);
				Reader.CommandBytes = Given;
				CHECK_EQ(TroubleOf([&]
				{ Reader.Fetch(1); }),
				         Given == Talk.size() + 7 ? "" : TooMuch);
			}
			for (const size_t Given : {Talk.size() + 10, Talk.size() + 9})
			{
				FImap Reader(AddressOf(Box, ESafety::Tls), Who);
				Reader.CommandBytes = Given;
				CHECK_EQ(TroubleOf([&]
				{ Reader.BeginListening(); }),
				         Given == Talk.size() + 10 ? "" : TooMuch);
			}
		});
		Run("mailbox: a server that takes too long over one command is not waited for, however often it says something", []
		{
			Pretend::FMailbox Box;
			Box.Put("Subject: one\r\n\r\n");
			Box.WhileFetched = [](Pretend::FTalk& Talk)
			{
				for (int Nth = 0; Nth < 20; ++Nth)
				{
					Talk.Write("* 1 EXISTS\r\n");
					std::this_thread::sleep_for(std::chrono::milliseconds(50));
				}
			};
			{
				FImap Reader(AddressOf(Box, ESafety::Tls), {.User = "in", .Password = "secret", .Token = ""});
				Reader.CommandTime = std::chrono::milliseconds(200);
				CHECK_EQ(TroubleOf([&]
				{ Reader.Fetch(1); }),
				         Later + " localhost takes too long to answer.");
			}
			FImap Patient(AddressOf(Box, ESafety::Tls), {.User = "in", .Password = "secret", .Token = ""}); // each command has its own time
			CHECK_EQ(Patient.Fetch(1), "Subject: one\r\n\r\n");
			CHECK_EQ(std::string(FWireError(ETrouble::Later, "The mailbox said: NO caf\xE9 \xFF").what()).substr(0, 24), "The mailbox said: NO caf");
			CHECK(FJsonDoc(std::string(FWireError(ETrouble::Later, "NO caf\xE9 \xFF").what())).dump().size() > 8); // writing it out fails on anything that is not UTF-8
		});
		Run("mailbox: whom it does not let in, and what is no mailbox", []
		{
			Pretend::FMailbox Box;
			const auto Enter = [&](const FLogin& Who, ESafety Safety = ESafety::Tls)
			{
				return TroubleOf([&]
				{ std::ignore = FImap(AddressOf(Box, Safety), Who); });
			};
			CHECK(Enter({"in", "wrong", ""}).starts_with(Login + " The mailbox did not let Strata in."));
			// Whatever it says of a login, it may repeat the password it answers: none of its words are passed on (719).
			for (const std::string& Way : {std::string("LOGIN "), std::string("AUTHENTICATE ")})
			{
				for (const auto& [Says, Trouble] : {std::pair{"% NO ", Login}, std::pair{"% NO [UNAVAILABLE] ", Later}, std::pair{"% BAD ", Login}})
				{
					const std::string Said = Says + ToBase64("secret") + " secret\r\n";
					Box.Says = {{Way, Said}};
					CHECK_EQ(Enter(Way == "LOGIN " ? FLogin{"in", "secret", ""} : FLogin{"in", "", "secret"}), Trouble + " The mailbox did not let Strata in.");
				}
			}
			Box.Says.clear();
			for (const char* Odd : {"two\r\nlines", "jürgen", "a\x7F"})
			{
				CHECK_EQ(Enter({Odd, "secret", ""}), Login + " This mail server takes plain letters only in a name or a password.");
				CHECK_EQ(Enter({"in", Odd, ""}), Login + " This mail server takes plain letters only in a name or a password.");
			}
			CHECK(!AnyBeginsWith(Box.Heard(), "lines"));
			Box.Password = " ~";
			CHECK_EQ(Enter({"in", " ~", ""}), "");
			Box.Password = "with \\ and \"";
			CHECK(Enter({"in", "with \\ and \"", ""}).starts_with(Login)); // the pretend one compares what is sent
			Box.Password = R"(with \\ and \")";
			CHECK_EQ(Enter({"in", "with \\ and \"", ""}), "");
			Box.Token = "a-token";
			CHECK_EQ(Enter({"in", "", "a-token"}), "");
			CHECK(Enter({"in", "", "old"}).starts_with(Login));
			Box.Offers = "IDLE LOGINDISABLED";
			CHECK(Strata::HasPart(Enter({"in", "secret", ""}), "takes no password"));
			Box.Offers = "";
			Box.Password = "secret";
			Box.LieAboutSize = size_t{1} << 40U;
			Box.Put("Subject: one\r\n\r\n");
			CHECK(Strata::HasPart(TroubleOf([&]
			{ FImap(AddressOf(Box, ESafety::Tls), {"in", "secret", ""}).Fetch(1); }),
			                      "more than a letter can be"));
			const Pretend::FPostOffice Other;
			CHECK(TroubleOf([&]
			{ std::ignore = FImap(AddressOf(Other, ESafety::Tls), {"in", "secret", ""}); })
			          .starts_with(Later + " The mailbox cannot be opened"));
		});

		Run("mailbox: a name or a password with a sign that is not plain is never sent", []
		{
			Pretend::FMailbox Box;
			for (const char* Odd : {"two\r\nlines", "j\xC3\xBCrgen", "a\x7F"})
			{
				CHECK_EQ(TroubleOf([&]
				{ std::ignore = FImap(AddressOf(Box, ESafety::Tls), {Odd, "secret", ""}); }),
				         Login + " This mail server takes plain letters only in a name or a password.");
			}
			CHECK(!AnyBeginsWith(Box.Heard(), "lines"));
		});

		Run("mailbox: a name or a password with a quote or a backslash goes between quotes as it is", []
		{
			Pretend::FMailbox Box;
			Box.User = "a \\\" name";
			Box.Password = "p \\\\ w";
			CHECK_EQ(TroubleOf([&]
			{ std::ignore = FImap(AddressOf(Box, ESafety::Tls), {"a \" name", "p \\ w", ""}); }),
			         "");
		});

		Run("mailbox: one that does not say it is open is not asked for anything", []
		{
			const Pretend::FListener Server(false, [](Pretend::FTalk& Talk)
			{
				Talk.Write("* NO not today\r\n");
				for (std::string Line; Talk.ReadLine(Line);)
				{
					Talk.Write(Line.substr(0, Line.find(' ')) + " NO nope\r\n");
				}
			});
			const FServerAddress Address{.Host = "127.0.0.1", .Port = Server.Port, .Safety = ESafety::None, .Certificate = "", .Patience = Unhurried};
			CHECK_EQ(TroubleOf([&]
			{ std::ignore = FImap(Address, {}); }),
			         Later + " The mailbox cannot be opened now.");
		});

		Run("mailbox: one that takes no password says to sign in with the provider", []
		{
			Pretend::FMailbox Box;
			Box.Offers = "IDLE LOGINDISABLED";
			CHECK_EQ(TroubleOf([&]
			{ std::ignore = FImap(AddressOf(Box, ESafety::Tls), {"in", "secret", ""}); }),
			         Login + " This mailbox takes no password. Sign in with the provider instead.");
		});

		Run("mailbox: one that takes a password only once the connection is encrypted says that", []
		{
			Pretend::FMailbox Box(Pretend::FPostOffice::ESafety::None);
			Box.Offers = "IDLE STARTTLS LOGINDISABLED";
			CHECK_EQ(TroubleOf([&]
			{ std::ignore = FImap(AddressOf(Box, ESafety::None), {"in", "secret", ""}); }),
			         Login + " This mailbox takes no password while the connection is not encrypted. Choose TLS or STARTTLS for this server.");
		});
	}

	void AppsLetterTestsEach()
	{
		WritingTests();
		HeaderTests();
		ReadingTests();
		CharacterSetTests();
		SizeTests();
		SendingTests();
		ConnectionTests();
		MailboxTests();
	}
} // namespace

extern const FArea AppsLetterTests;
constinit const FArea AppsLetterTests("letters", {}, AppsLetterTestsEach);
