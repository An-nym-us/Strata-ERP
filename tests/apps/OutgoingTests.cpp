// Where the server connects when a person names the address (src/wire/OutgoingRule.h): to no address of this computer or
// its network, whichever form of the mail app names it, and with one answer for every connection that was not made.
#include "worlds/HeardLog.h"
#include "Harness.h"
#include "mail/wire/Connection.h"
#include "worlds/LetterWorld.h"
#include "worlds/PretendMail.h"

#include <mail/wire/Imap.h>
#include <mail/wire/Smtp.h>
#include <mail/wire/Web.h>
#include <server/BucketRequest.h>
#include <wire/OutgoingRule.h>
#include <wire/ServerConnection.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	using namespace Strata::Network;

	FOutgoingRule RuleNaming(std::initializer_list<const char*> Places)
	{
		FOutgoingRule Rule;
		for (const char* const Place : Places)
		{
			Rule.Inside.push_back(ReadInsidePlace(Place));
		}
		return Rule;
	}

	// Whether the rule lets a connection to this address go out. Addresses in numbers alone: nobody is asked about them.
	bool Allows(const FOutgoingRule& Rule, const std::string& Host, int Port = 25)
	{
		const FHeardLog Quiet;
		try
		{
			return !AllowedAddressesOf(Host, Port, Rule).empty();
		}
		catch (const FWireError&)
		{
			return false;
		}
	}

	std::string AllowedOf(std::initializer_list<const char*> Hosts)
	{
		std::string Out;
		for (const char* const Host : Hosts)
		{
			Out += Allows({}, Host) ? std::string(Host) + " " : std::string();
		}
		return Out;
	}

	// What a person is told of an attempt, and what the log is.
	std::pair<std::string, std::string> ToldOf(const std::function<void()>& Work)
	{
		const FHeardLog Log;
		std::string Said = "nothing";
		try
		{
			Work();
		}
		catch (const FWireError& Problem)
		{
			Said = Problem.what();
		}
		return {Said, Log.Text()};
	}

	// Networks as the settings file writes them, for a computer that is on them.
	std::vector<FNetwork> NetworksOf(std::initializer_list<const char*> Written)
	{
		std::vector<FNetwork> Out;
		for (const char* const One : Written)
		{
			Out.push_back(ReadNetwork(One));
		}
		return Out;
	}

	// Why a computer on these networks connects to no such address; empty when it does.
	std::string WhyNot(const std::string& Address, const std::optional<std::vector<FNetwork>>& Own, const FOutgoingRule& Rule = {}, int Port = 25)
	{
		return WhyRefused(Rule, Address, Port, AllowedAddressesOf(Address, Port, OperatorsOwnRule()), Own);
	}

	// Says something over and over, a tenth of a second apart, for two minutes or until the other end goes: longer than
	// anybody waits for the end of it. Whether the other end went first.
	bool SaidUntilTheyLeft(Pretend::FTalk& Talk, const std::string& Something)
	{
		for (int Nth = 0; Nth < 1200; ++Nth)
		{
			if (Talk.Wait(100))
			{
				return true;
			}
			Talk.Write(Something);
		}
		return false;
	}

	std::string WrongOf(const std::function<void()>& Work)
	{
		try
		{
			Work();
		}
		catch (const std::invalid_argument& Problem)
		{
			return Problem.what();
		}
		return {};
	}

	void RuleTests()
	{
		Run("connections out: no address of this computer or a network inside is allowed, and those beside them are (460)", []
		{
			CHECK_EQ(AllowedOf({"0.0.0.0", "0.255.255.255", "10.0.0.0", "10.255.255.255", "100.64.0.0", "100.127.255.255", "127.0.0.0", "127.0.0.1", "127.255.255.255", "169.254.0.0", "169.254.169.254", "169.254.255.255", "172.16.0.0", "172.31.255.255"}), "");
			CHECK_EQ(AllowedOf({"192.0.0.0", "192.0.0.255", "192.168.0.0", "192.168.255.255", "198.18.0.0", "198.19.255.255", "224.0.0.0", "239.255.255.255", "240.0.0.0", "255.255.255.255"}), "");
			const auto Outside = {"1.0.0.0", "9.255.255.255", "11.0.0.0", "100.63.255.255", "100.128.0.0", "126.255.255.255", "128.0.0.0", "169.253.255.255", "169.255.0.0", "172.15.255.255", "172.32.0.0", "192.0.1.0", "192.167.255.255", "192.169.0.0", "198.17.255.255", "198.20.0.0", "223.255.255.255"};
			for (const char* const One : Outside)
			{
				CHECK_EQ(std::string(One) + (Allows({}, One) ? " yes" : " no"), std::string(One) + " yes");
			}
		});
		Run("connections out: IPv6 is judged as IPv4 is, and an IPv4 address wrapped in it as what it is (460)", []
		{
			CHECK_EQ(AllowedOf({"::", "::1", "::127.0.0.1", "::8.8.8.8", "fe80::1", "febf::1", "fec0::1", "feff::1", "fc00::", "fd00:ec2::254", "fdff::1", "ff02::1", "2001:0:1::1"}), "");
			CHECK_EQ(AllowedOf({"::ffff:127.0.0.1", "::ffff:10.0.0.1", "::ffff:169.254.169.254", "::ffff:0:127.0.0.1", "64:ff9b::10.0.0.1", "64:ff9b:1::8.8.8.8", "2002:7f00:1::", "2002:c0a8:1::1"}), "");
			for (const char* const One : {"::ffff:8.8.8.8", "::ffff:0:8.8.8.8", "64:ff9b::8.8.8.8", "64:ff9b:2::1", "2002:808:808::1", "fe7f::1", "fbff::1", "2001:1::1", "2001:4860:4860::8888"})
			{
				CHECK_EQ(std::string(One) + (Allows({}, One) ? " yes" : " no"), std::string(One) + " yes");
			}
		});
		Run("connections out: a place the settings file names is open on its port alone, by its name or its address (460)", []
		{
			const FOutgoingRule Named = RuleNaming({"10.0.0.5", " [FD00::25]:2525 ", "LocalHost.:2526"});
			for (const int Port : {25, 465, 587, 143, 993})
			{
				CHECK(Allows(Named, "10.0.0.5", Port));
			}
			CHECK(!Allows(Named, "10.0.0.5", 26) && !Allows(Named, "10.0.0.5", 5432) && !Allows(Named, "10.0.0.6", 25));
			CHECK(Allows(Named, "::ffff:10.0.0.5")); // the same place, however written
			CHECK(Allows(Named, "fd00:0::25", 2525) && !Allows(Named, "fd00::25", 25) && !Allows(Named, "fd00::26", 2525));
			CHECK(Allows(Named, "localhost", 2526) && Allows(Named, "LOCALHOST.", 2526) && !Allows(Named, "localhost", 25));
			CHECK(!Allows(Named, "127.0.0.1", 2526)); // a name is allowed as that name: what else leads there is not
			CHECK(Allows(RuleNaming({"127.0.0.1", "::1"}), "localhost"));
			CHECK(Allows(RuleNaming({"::ffff:127.0.0.1"}), "127.0.0.1"));
			CHECK(Allows(OperatorsOwnRule(), "127.0.0.1", 6379)); // the settings file's own word is not asked about
			// One address that is refused refuses the name: it is not trusted for the others.
			const FOutgoingRule None;
			std::vector<FFoundAddress> Both = AllowedAddressesOf("8.8.8.8", 25, None);
			const std::optional<std::vector<FNetwork>> NoneOwn(std::in_place);
			CHECK_EQ(WhyRefused(None, "two.example", 25, Both, NoneOwn), "");
			Both.push_back(AllowedAddressesOf("127.0.0.1", 25, OperatorsOwnRule()).front());
			CHECK(Has(WhyRefused(None, "two.example", 25, Both, NoneOwn), "127.0.0.1 is an address of this computer"));
			// One the system could not write in numbers: nobody could be told where the connection went.
			std::vector<FFoundAddress> Nameless = AllowedAddressesOf("8.8.8.8", 25, None);
			Nameless.front().Text.clear();
			CHECK(Has(WhyRefused(None, "two.example", 25, Nameless, NoneOwn), "could not write"));
			CHECK(Has(WhyRefused(RuleNaming({"two.example"}), "two.example", 25, Nameless, NoneOwn), "could not write"));
		});
		Run("connections out: every address of a network this computer is on is inside, and the ones beside it are not (460)", []
		{
			const auto Own = NetworksOf({"2001:db8:1:2::7/64", "203.0.113.130/25", "198.51.100.9/32"});
			for (const char* const Neighbour : {"2001:db8:1:2::1", "2001:db8:1:2:ffff:ffff:ffff:ffff", "203.0.113.128", "203.0.113.255", "::ffff:203.0.113.200", "198.51.100.9"})
			{
				CHECK(Has(WhyNot(Neighbour, Own), std::string(Neighbour).substr(std::string(Neighbour).rfind(':') + 1) + " is an address of this computer or of a network it is on"));
			}
			for (const char* const Outside : {"2001:db8:1:1:ffff:ffff:ffff:ffff", "2001:db8:1:3::", "203.0.113.127", "203.0.114.0", "198.51.100.8", "198.51.100.10"})
			{
				CHECK_EQ(WhyNot(Outside, Own), "");
			}
			CHECK_EQ(WhyNot("203.0.113.200", Own, RuleNaming({"203.0.113.200"})), "");
			CHECK(!WhyNot("203.0.113.200", Own, RuleNaming({"203.0.113.200"}), 26).empty());
			// A computer that does not say which networks it is on connects to what is named and to nothing else.
			CHECK(Has(WhyNot("8.8.8.8", std::nullopt), "does not say which networks") && WhyNot("8.8.8.8", std::nullopt, RuleNaming({"8.8.8.8"})).empty());
			const auto Real = OwnNetworks();
			CHECK(Real && std::ranges::any_of(*Real, [](const FNetwork& One)
			{ return One.First == ReadNetwork("127.0.0.1").First; }));
			CHECK(!Allows({}, "168.63.129.16") && Allows({}, "168.63.129.15") && Allows({}, "168.63.129.17")); // what a cloud tells its machines under a public address
		});
		Run("connections out: addresses the settings file refuses are inside too, and one it names stays open (460)", []
		{
			FOutgoingRule Rule = RuleNaming({"203.0.113.7"});
			Rule.Refused = NetworksOf({"203.0.113.0/29", "2001:db8:5::/48", "198.51.100.4"});
			for (const char* const Refused : {"203.0.113.0", "203.0.113.6", "2001:db8:5:ffff::1", "198.51.100.4", "::ffff:203.0.113.1"})
			{
				CHECK(Has(WhyNot(Refused, NetworksOf({}), Rule), "is among mail_refused_addresses"));
			}
			for (const char* const Open : {"203.0.113.7", "203.0.113.8", "203.0.112.255", "2001:db8:6::", "2001:db8:4:ffff::1", "198.51.100.5"})
			{
				CHECK_EQ(WhyNot(Open, NetworksOf({}), Rule), "");
			}
			CHECK(!Allows(Rule, "198.51.100.4") && Allows(Rule, "198.51.100.5"));
			// A translator's prefix of the network's own is told by nothing but this list: 10.0.0.5 behind it (912).
			CHECK_EQ(WhyNot("2001:db8:64::a00:5", NetworksOf({}), Rule), "");
			Rule.Refused = NetworksOf({"2001:db8:64::/96"});
			CHECK(Has(WhyNot("2001:db8:64::a00:5", NetworksOf({}), Rule), "is among mail_refused_addresses"));
			for (const char* const Bad : {"", " ", "a", "mail.example", "10.0.0", "10.0.0.0/", "10.0.0.0/33", "10.0.0.0/-1", "10.0.0.0/x", "10.0.0.0/8/8", "/8", "[2001:db8::1]", "2001:db8::/129", "::ffff:10.0.0.1", "fe80::1%1"})
			{
				CHECK(!WrongOf([&]
				{ ReadNetwork(Bad); })
				           .empty());
			}
			CHECK(ReadNetwork(" 10.0.0.1/0 ").Bits == 0 && ReadNetwork("10.0.0.1").Bits == 32 && ReadNetwork("10.0.0.1/32").Bits == 32 && ReadNetwork("2001:db8::1").Bits == 128 && ReadNetwork("2001:db8::1/128").Bits == 128);
		});
		Run("connections out: a place is a name or an address with a port, and nothing else is taken for one (460)", []
		{
			for (const char* const Bad : {"", "  ", "a b", "a/b", "a\nb", "user@host", "a:0", "a:65536", "a:x", "a:25x", "a:", "a:*", "a..", "a..:25", "a..b", ".a", ".", "[::1", "[::1]25", "[]", "[", "1:2:3", "::g", "fe80::1%1", "h\xC3\xB6st"})
			{
				CHECK(!WrongOf([&]
				{ ReadInsidePlace(Bad); })
				           .empty());
			}
			CHECK_EQ(ReadInsidePlace("a:1").Port, 1);
			CHECK_EQ(ReadInsidePlace("a:65535").Port, 65535);
			CHECK_EQ(ReadInsidePlace("Mail_1.Inside-2.example.").Host, "mail_1.inside-2.example");
			CHECK(ReadInsidePlace("[fd00::25]").Host == "fd00::25" && ReadInsidePlace("fd00::25").Port == FInsidePlace::MailPorts);
			CHECK(IsPlainHostName("a.b.") && !IsPlainHostName("a..") && !IsPlainHostName(".a"));
			CHECK(IsPlainHostName(std::string(253, 'a')) && !IsPlainHostName(std::string(254, 'a')) && !IsPlainHostName(""));
			CHECK_EQ(WrongOf([]
			{ ReadInsidePlace(std::string(253, 'a') + ":25"); }),
			         "");
			CHECK(Has(WrongOf([]
			{ ReadInsidePlace(std::string(301, 'a')); }),
			          "a place is the name"));
		});
		Run("connections out: the host's rule reaches an app as it is, and no other text is taken for one (460)", []
		{
			FOutgoingRule Rule = RuleNaming({"mail.inside.example", "10.0.0.5:2525", "[fd00::25]:587"});
			Rule.Inside.push_back(ReadInsidePlace("127.0.0.1:*", true));
			Rule.SoonestRefusal = std::chrono::milliseconds(3000);
			Rule.Refused = NetworksOf({"203.0.113.0/24", "2001:db8::1"});
			const std::string Text = "[mail.inside.example],[10.0.0.5]:2525,[fd00::25]:587,[127.0.0.1]:*;203.0.113.0/24,2001:db8::1/128;3000;on";
			CHECK_EQ(WriteOutgoingRule(Rule), Text);
			CHECK_EQ(WriteOutgoingRule(ReadOutgoingRule(Text)), Text);
			CHECK_EQ(WriteOutgoingRule(ReadOutgoingRule(WriteOutgoingRule({}))), ";;0;on");
			CHECK(ReadOutgoingRule(";;600000;on").SoonestRefusal == std::chrono::minutes(10));
			Rule.bConnections = false;
			CHECK(WriteOutgoingRule(Rule).ends_with(";off") && !ReadOutgoingRule(WriteOutgoingRule(Rule)).bConnections && ReadOutgoingRule(Text).bConnections);
			std::string Many;
			std::string Networks;
			for (size_t Nth = 0; Nth < MostInsidePlaces; ++Nth)
			{
				Many += Nth ? ",a" : "a";
				Networks += Nth ? ",10.0.0.1" : "10.0.0.1";
			}
			CHECK_EQ(ReadOutgoingRule(Many + ";;0;on").Inside.size(), MostInsidePlaces);
			CHECK_EQ(ReadOutgoingRule(";" + Networks + ";0;on").Refused.size(), MostInsidePlaces);
			for (const std::string& Bad : {std::string(), std::string("a"), std::string(";0"), std::string(";;;"), std::string(";;x;on"), std::string(";;-1;on"), std::string(";;600001;on"), std::string(";;0"), std::string(";;0;yes"), std::string(";;0;on;on"), std::string("a b;;0;on"), std::string(";a;0;on"), Many + ",a;;0;on", ";" + Networks + ",10.0.0.1;0;on"})
			{
				CHECK(!WrongOf([&]
				{ ReadOutgoingRule(Bad); })
				           .empty());
			}
		});
	}

	void AnswerTests()
	{
		Run("connections out: what is refused is not connected to, and every connection that was not made is told alike (460)", []
		{
			std::atomic<int> Knocks = 0;
			const Pretend::FListener Server(false, [&](Pretend::FTalk& Talk)
			{ ++Knocks; Talk.Write("secret greeting\n"); });
			const Pretend::FPostOffice Office;
			const Pretend::FNobody Nobody;
			const FOutgoingRule Open = RuleOfTheSettings();
			const auto Try = [](const std::string& Host, int Port, const FOutgoingRule& Rule, ESafety Safety = ESafety::None)
			{ return ToldOf([&]
			  { FConnection const Never({.Host = Host, .Port = Port, .Safety = Safety, .Certificate = "", .Patience = std::chrono::minutes(10), .Rule = Rule}); }); };
			SetRuleOfTheSettings({}); // as a server is whose settings file names no place
			for (const char* const Host : {"127.0.0.1", "localhost", "LOCALHOST.", "mail.localhost", "::1", "::ffff:127.0.0.1", "0.0.0.0"})
			{
				const auto [Said, Logged] = Try(Host, Server.Port, RuleOfTheSettings());
				CHECK_EQ(Said, NoConnection);
				CHECK(Has(Logged, "strata: no connection to " + std::string(Host) + " on port " + std::to_string(Server.Port)) && Has(Logged, "mail_inside_addresses"));
			}
			CHECK_EQ(Knocks.load(), 0);
			CHECK_EQ(ToldOf([&]
			{ const FConnection Never({"127.0.0.1", Server.Port, ESafety::None}); })
			             .first,
			         NoConnection); // nobody has to say the rule for it to hold
			const auto Closed = Try("127.0.0.1", Nobody.Port, Open);
			CHECK(Closed.first == NoConnection && Has(Closed.second, "does not answer on port"));
			const auto Unknown = Try("no-such-host.invalid", 25, {}); // no name server gives such a name an address (RFC 6761), whether one is reached or not
			CHECK(Unknown.first == NoConnection && Has(Unknown.second, "There is no server called"));
			const auto Untrusted = Try("127.0.0.1", Office.Port(), Open, ESafety::Tls);
			CHECK(Untrusted.first == NoConnection && Has(Untrusted.second, "its certificate is not trusted"));
			const auto Nameless = Try("mail.example\r\nQUIT", 25, Open);
			CHECK(Nameless.first == NoConnection && Has(Nameless.second, "(no name)") && !Has(Nameless.second, "QUIT"));
			CHECK_EQ(Knocks.load(), 0);
		});
		Run("connections out: a refusal is not said sooner than the settings say, whatever it was (460)", []
		{
			const Pretend::FNobody Nobody;
			const Pretend::FPostOffice Office;
			FOutgoingRule Slow = RuleOfTheSettings();
			Slow.SoonestRefusal = std::chrono::milliseconds(400);
			FOutgoingRule Shut = Slow;
			Shut.Inside.clear();
			const auto Lasted = [](const std::function<void()>& Work)
			{
				const auto Began = std::chrono::steady_clock::now();
				CHECK_EQ(ToldOf(Work).first, NoConnection);
				return std::chrono::steady_clock::now() - Began >= std::chrono::milliseconds(400);
			};
			CHECK(Lasted([&]
			{ const FConnection Never({"127.0.0.1", Office.Port(), ESafety::None, "", std::chrono::minutes(10), Shut}); }));
			CHECK(Lasted([&]
			{ const FConnection Never({"127.0.0.1", Nobody.Port, ESafety::None, "", std::chrono::minutes(10), Slow}); }));
			CHECK(Lasted([&]
			{ const FConnection Never({"127.0.0.1", Office.Port(), ESafety::Tls, "", std::chrono::minutes(10), Slow}); }));
			CHECK(Lasted([&]
			{ Mail::Wire::PostForm("https://127.0.0.1:" + std::to_string(Office.Port()), {}, "", Shut); }));
		});
		Run("connections out: a form goes to no address inside either, and its address names a server and no more (460)", []
		{
			const Pretend::FProvider Provider;
			const auto Post = [&](const std::string& Address, const FOutgoingRule& Rule)
			{ return ToldOf([&]
			  { Mail::Wire::PostForm(Address, {{"a", "b"}}, Provider.Certificate(), Rule); }); };
			const FOutgoingRule Open = RuleOfTheSettings();
			CHECK_EQ(Post(Provider.TokenUrl(), {}).first, NoConnection);
			CHECK(Provider.Asked().empty());
			const std::string Port = Provider.TokenUrl().substr(Provider.TokenUrl().rfind(':'));
			for (const std::string Host : {"user@127.0.0.1", "127.0.0.1 ", "127.0.0.1?x", "127.0.0.1#x", "127.0.0.1\\x"})
			{
				CHECK(Has(Post(std::format("https://{}{}", Host, Port), Open).first, "https:// and the name of a server"));
			}
			CHECK(Provider.Asked().empty());
			CHECK_EQ(Post(Provider.TokenUrl(), Open).first, "nothing");
			CHECK_EQ(Provider.Asked().size(), 1U);
			// A name with two addresses, the first of which nobody answers on: the form goes to the other.
			CHECK_EQ(Post("https://localhost" + Port, Open).first, "nothing");
			CHECK_EQ(Provider.Asked().size(), 2U);
		});
		Run("connections out: nothing a server's certificate names is fetched (461)", []
		{
			std::atomic<int> Fetched = 0;
			const Pretend::FListener Bait(false, [&](Pretend::FTalk& Talk)
			{
				++Fetched;
				for (std::string Line; Talk.ReadLine(Line) && !Line.empty();)
				{
				}
				Talk.Write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
			});
			// An address of its own for each: Windows does not ask again soon where it got nothing.
			const auto Naming = [&](const char* Signer)
			{ return Pretend::ShownSignedByAnother("http://127.0.0.1:" + std::to_string(Bait.Port) + Signer); };
			const auto Hello = [](Pretend::FTalk& Talk)
			{ Talk.Write("hello\n"); };
			const Pretend::FListener Server(true, Hello, "127.0.0.1", Naming("/one.cer"));
			const Pretend::FListener Provider(true, Hello, "127.0.0.1", Naming("/two.cer"));
			const std::string Connecting = ToldOf([&]
			{ FConnection const Never({.Host = "localhost", .Port = Server.Port, .Safety = ESafety::Tls, .Certificate = "", .Patience = std::chrono::minutes(10)}); })
			                                   .second;
			CHECK(Has(Connecting, "its certificate is not trusted") && Has(Connecting, "root certificate yet"));
			CHECK_EQ(Fetched.load(), 0);
			const auto [Said, Logged] = ToldOf([&]
			{ Mail::Wire::PostForm("https://localhost:" + std::to_string(Provider.Port), {}); });
			CHECK(Said == NoConnection && Has(Logged, "root certificate yet"));
			CHECK_EQ(Fetched.load(), 0);
			// The clients of the server itself: the bucket, the authority for certificates, Sentry and the monitor go this way.
			const Pretend::FListener Another(true, Hello, "127.0.0.1", Naming("/three.cer"));
			Strata::Server::FBucketPlace Place;
			Place.Address = "https://localhost:" + std::to_string(Another.Port);
			Place.Bucket = "files";
			CHECK_ERROR("does not answer", Strata::Server::FBucket(Place).Ask({}));
			CHECK_EQ(Fetched.load(), 0);
		});
		Run("connections out: a server that says a little now and then is not listened to without end", []
		{
			std::atomic<int> Outlasted = 0; // the connections that were still there when the server had said all it had to say
			const auto Drip = [&](Pretend::FTalk& Talk, const std::string& Something)
			{ Outlasted += SaidUntilTheyLeft(Talk, Something) ? 0 : 1; };
			const auto Dripping = [&](const std::string& Something)
			{ return [&Drip, Words = std::string(Something)](Pretend::FTalk& Talk)
			  { Drip(Talk, Words); }; };
			const auto GivesUp = [&](const std::function<void()>& Work)
			{
				CHECK(ToldOf(Work).first != "nothing");
				CHECK_EQ(Outlasted.load(), 0);
			};
			const auto At = [](const Pretend::FListener& Server, ESafety Safety)
			{ return FServerAddress{.Host = "127.0.0.1", .Port = Server.Port, .Safety = Safety, .Certificate = Server.Certificate, .Patience = std::chrono::milliseconds(500)}; };
			// A greeting that goes on and on, in lines or without the end of its first.
			const Pretend::FListener Letters(false, Dripping("220-wait\r\n"));
			GivesUp([&]
			{ const Mail::Wire::FSmtp Never(At(Letters, ESafety::None), {}); });
			const Pretend::FListener Mailbox(false, Dripping("x"));
			GivesUp([&]
			{ const Mail::Wire::FImap Never(At(Mailbox, ESafety::None), {}); });
			// The beginning of an encryption that never comes to its end.
			const Pretend::FListener Handshake(false, [&](Pretend::FTalk& Talk)
			{
				const std::string Begin = Talk.ReadBytes(5);
				if (Begin.size() < 5)
				{
					return; // it left before that, on a busy computer
				}
				Talk.ReadBytes((static_cast<size_t>(static_cast<unsigned char>(Begin.at(3))) * 256) + static_cast<unsigned char>(Begin.at(4)));
				Talk.Write({"\x16\x03\x03\x40\x00", 5});
				Drip(Talk, "x");
			});
			GivesUp([&]
			{ const FConnection Never(At(Handshake, ESafety::Tls)); });
			const Pretend::FListener Provider(true, [&](Pretend::FTalk& Talk)
			{
				for (std::string Line; Talk.ReadLine(Line) && !Line.empty();)
				{
				}
				Talk.ReadBytes(3);
				Talk.Write("HTTP/1.1 200 OK\r\nContent-Length: 5000\r\n\r\n");
				Drip(Talk, "x");
			});
			GivesUp([&]
			{ Mail::Wire::PostForm("https://127.0.0.1:" + std::to_string(Provider.Port), {{"a", "b"}}, Provider.Certificate, RuleOfTheSettings(), std::chrono::seconds(2)); });
		});
		Run("connections out: a mail server is waited for as long as an administrator chose, and not for ever", []
		{
			const auto Seconds = [](int64_t Chosen)
			{ return Mail::Wire::PatienceOf(Chosen).count(); };
			CHECK(Seconds(0) == 30 && Seconds(-1) == 30 && Seconds(1) == 1 && Seconds(300) == 300 && Seconds(301) == 300);
		});
		Run("connections out: with mail_connections off nothing a person names is connected to, nor asked about (460)", []
		{
			std::atomic<int> Knocks = 0;
			const Pretend::FListener Server(false, [&](Pretend::FTalk& Talk)
			{ ++Knocks; Talk.Write("220 here\r\n"); });
			FOutgoingRule Off = RuleNaming({"127.0.0.1"});
			Off.Inside.push_back(ReadInsidePlace("127.0.0.1:*", true));
			Off.bConnections = false;
			const auto At = [&](const std::string& Host)
			{ return FServerAddress{.Host = Host, .Port = Server.Port, .Safety = ESafety::None, .Certificate = "", .Patience = std::chrono::minutes(5), .Rule = Off}; };
			for (const std::string Host : {"127.0.0.1", "no-such-host.invalid"})
			{
				for (const std::function<void()>& Work : std::initializer_list<std::function<void()>>{
						 [&]
				{ const Mail::Wire::FSmtp Never(At(Host), {}); },
						 [&]
				{ const Mail::Wire::FImap Never(At(Host), {}); },
						 [&]
				{ Mail::Wire::PostForm("https://" + Host + ":" + std::to_string(Server.Port), {}, "", Off); }})
				{
					const auto [Said, Logged] = ToldOf(Work);
					CHECK(Said == NoConnection && Has(Logged, "mail_connections is off"));
				}
			}
			CHECK_EQ(Knocks.load(), 0);
			FServerAddress Own = At("127.0.0.1"); // what the settings file itself names is no person's word
			Own.Rule.bOperators = true;
			CHECK_EQ(FConnection(Own).ReadLine(), "220 here");
		});
	}

	void FormTests()
	{
		Run("connections out: neither an administrator's Try it nor a letter reaches an address inside, until the settings file names it (460)", []
		{
			FInWorld World;
			const FOutgoingRule Open = RuleOfTheSettings();
			const int Letters = World.Office.Connections();
			const int Fetches = World.Box.Connections();
			const auto TryOut = [&]
			{ return FInWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection"); };
			const auto TryIn = [&]
			{ return FInWorld::Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection"); };
			SetRuleOfTheSettings({});
			const std::string Refused = Wrong(TryOut().Body);
			// What there is to look at is all there may be, whatever it was: which of it was wrong stands in the log alone.
			CHECK(Refused.starts_with("It does not work yet. Could not connect to the server. Why is in the server's log, for whoever runs it.\n") && Has(Refused, "TLS 465") && Has(Refused, "mail_inside_addresses"));
			const std::string RefusedIn = Wrong(TryIn().Body);
			CHECK(RefusedIn.starts_with(Refused.substr(0, Refused.find('\n') + 1)) && Has(RefusedIn, "TLS 993") && Has(RefusedIn, "mail_inside_addresses"));
			World.SendToBob();
			FInWorld::Deliver();
			FInWorld::Fetch();
			CHECK(World.Office.Connections() == Letters && World.Box.Connections() == Fetches);
			CHECK(!Has(World.Letters().at(0), "127.0.0.1") && Has(World.Letters().at(0), NoConnection));
			const Pretend::FNobody Nobody;
			FInWorld::Write("ir.mail_server", World.MailServer, {{"smtp_port", int64_t{Nobody.Port}}, {"smtp_pass", "house password"}});
			SetRuleOfTheSettings(Open);
			CHECK_EQ(Wrong(TryOut().Body), Refused); // a port nobody answers on is told as one that is refused
			FInWorld::Write("ir.mail_server", World.MailServer, {{"smtp_port", int64_t{World.Office.Port()}}, {"smtp_pass", "house password"}});
			const std::string OfficeAt = "127.0.0.1:" + std::to_string(World.Office.Port());
			SetRuleOfTheSettings(RuleNaming({OfficeAt.c_str()}));
			CHECK_EQ(TryOut().Status, 200);
			CHECK_EQ(Wrong(TryIn().Body), RefusedIn); // another port of the same address is another place
		});
	}

	void AppsOutgoingTestsEach()
	{
		RuleTests();
		AnswerTests();
		FormTests();
	}
} // namespace

extern const FArea AppsOutgoingTests;
constinit const FArea AppsOutgoingTests("connections out", {}, AppsOutgoingTestsEach);
