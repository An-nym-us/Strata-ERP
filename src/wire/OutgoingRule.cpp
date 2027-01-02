// Where the server may connect on a person's word. See OutgoingRule.h.
#include "SocketParts.h"
#include "Strata/Sdk.h"
#include "basics/KeptToTheEnd.h"

#include "OutgoingRule.h"
#include "ServerConnection.h"
#include "SocketAddress.h"

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkLetters.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#	include <WinSock2.h>

#	include "basics/WindowsNames.h"
#	include <WS2tcpip.h>
#	include <ws2ipdef.h>
#endif

namespace Strata::Network
{
	namespace
	{

		// A network everybody knows, written as text. `Inner`: where in such an address an IPv4 address stands, for the
		// blocks that carry one.
		struct FBlock
		{
			const char* First;
			int Bits;
			size_t Inner = 0;
		};

		// Where no person's word leads: what is not an address of the internet at large (RFC 6890 and the lists it names).
		constexpr auto InsideBlocks = std::to_array<FBlock>({
			{.First = "0.0.0.0", .Bits = 8},        // this network, the address that is none among them
			{.First = "10.0.0.0", .Bits = 8},       // private
			{.First = "100.64.0.0", .Bits = 10},    // shared between a provider and its customers
			{.First = "127.0.0.0", .Bits = 8},      // this computer
			{.First = "169.254.0.0", .Bits = 16},   // link-local: a cloud tells a computer its secrets at 169.254.169.254
			{.First = "168.63.129.16", .Bits = 32}, // Azure's own service, which tells a computer there about itself, at an address that looks like any other
			{.First = "172.16.0.0", .Bits = 12},    // private
			{.First = "192.0.0.0", .Bits = 24},     // kept for protocols
			{.First = "192.168.0.0", .Bits = 16},   // private
			{.First = "198.18.0.0", .Bits = 15},    // for measuring between networks
			{.First = "224.0.0.0", .Bits = 4},      // multicast
			{.First = "240.0.0.0", .Bits = 4},      // reserved, the address of everybody among them
			{.First = "::", .Bits = 96},            // none (::), this computer (::1), and IPv4 addresses as they were once written into IPv6 ones
			{.First = "fe80::", .Bits = 10},        // link-local
			{.First = "fec0::", .Bits = 10},        // site-local, as private addresses were called before
			{.First = "fc00::", .Bits = 7},         // private
			{.First = "ff00::", .Bits = 8},         // multicast
			{.First = "2001::", .Bits = 32},        // Teredo: an IPv4 address inside, scrambled
			{.First = "64:ff9b:1::", .Bits = 48},   // through a translator of the network's own (RFC 8215): where the IPv4 address stands is its secret
		});
		// IPv6 addresses that carry the IPv4 address connected to in the end: each is what that one is.
		// review: a network may translate under a prefix of its own (RFC 6052), which nothing here can tell from any other address:
		// README.md has whoever runs the server name it in mail_refused_addresses.
		constexpr auto WrappingBlocks = std::to_array<FBlock>({
			{.First = "::ffff:0:0", .Bits = 96, .Inner = 12},   // an IPv4 address as IPv6 programs write it
			{.First = "64:ff9b::", .Bits = 96, .Inner = 12},    // through a translator (NAT64)
			{.First = "::ffff:0:0:0", .Bits = 96, .Inner = 12}, // the same as a translator without state writes it
			{.First = "2002::", .Bits = 16, .Inner = 2},        // 6to4
		});
		constexpr auto ThisComputer = std::to_array<FBlock>({{.First = "127.0.0.1", .Bits = 32}, {.First = "::1", .Bits = 128}});
		constexpr auto MailPortNumbers = std::to_array<int>({25, 465, 587, 143, 993});
		constexpr int LongestRefusalMilliseconds = 600000;

		std::optional<FAddressNumbers> NumbersOfText(const char* Text) noexcept
		{
			StartNetwork();
			FAddressNumbers Out;
			Out.Count = Strata::HasPart(std::string_view(Text), ':') ? size_t{16} : size_t{4};
			return inet_pton(Out.Count == 16 ? AF_INET6 : AF_INET, Text, Out.Bytes.data()) == 1 ? std::optional<FAddressNumbers>(Out) : std::nullopt;
		}

		bool IsIn(const FAddressNumbers& One, const FNetwork& Network)
		{
			const FAddressNumbers& First = Network.First;
			if (First.Count != One.Count)
			{
				return false;
			}
			const size_t Whole = static_cast<size_t>(Network.Bits) / 8;
			const auto Mask = NumberCutTo<unsigned char>(0xFF00U >> (NumberCutTo<uint32_t>(Network.Bits) % 8U));
			return std::ranges::equal(TListView<const uint8_t>(One.Bytes).first(Whole), TListView<const uint8_t>(First.Bytes).first(Whole)) && (Whole == One.Count || (One.Bytes.at(Whole) & Mask) == (First.Bytes.at(Whole) & Mask));
		}

		bool IsIn(const FAddressNumbers& One, const FBlock& Block)
		{
			const std::optional<FAddressNumbers> First = NumbersOfText(Block.First);
			return First && IsIn(One, FNetwork{.First = *First, .Bits = Block.Bits}); // untested (without "First &&"): the blocks above are all addresses
		}

		bool IsInOneOf(const FAddressNumbers& One, const std::vector<FNetwork>& Networks)
		{
			return std::ranges::any_of(Networks, [&One](const FNetwork& Network)
			{ return IsIn(One, Network); });
		}

		template <size_t Count>
		bool IsInAny(const FAddressNumbers& One, const std::array<FBlock, Count>& Blocks)
		{
			return std::any_of(std::begin(Blocks), std::end(Blocks), [&One](const FBlock& Block)
			{ return IsIn(One, Block); });
		}

		// The address a connection ends at: the IPv4 address an IPv6 one carries, or the address itself.
		FAddressNumbers Unwrapped(const FAddressNumbers& One)
		{
			for (const FBlock& Block : WrappingBlocks)
			{
				if (IsIn(One, Block))
				{
					FAddressNumbers Inner;
					Inner.Count = 4;
					std::ranges::copy(TListView<const uint8_t>(One.Bytes).subspan(NumberAs<size_t>(Block.Inner)).first(4), Inner.Bytes.begin());
					return Inner;
				}
			}
			return One;
		}

		std::string_view Trimmed(std::string_view Text) noexcept
		{
			const auto IsSpace = [](unsigned char One) noexcept
			{ return std::isspace(One) != 0; };
			while (!Text.empty() && IsSpace(static_cast<unsigned char>(Text.front())))
			{
				Text.remove_prefix(1);
			}
			while (!Text.empty() && IsSpace(static_cast<unsigned char>(Text.back())))
			{
				Text.remove_suffix(1);
			}
			return Text;
		}

		// A name as it is compared: in small letters, without the dot some write at its end.
		std::string ComparedName(std::string_view Host)
		{
			std::string Out = Ascii::Lower(Host);
			if (Out.ends_with('.'))
			{
				Out.pop_back();
			}
			return Out;
		}

		std::optional<int> WholeNumberIn(std::string_view Text, int Least, int Most) noexcept
		{
			int Out = 0;
			return ReadNumber(Text, Out).bWholeText && Out >= Least && Out <= Most ? std::optional<int>(Out) : std::nullopt;
		}

		// The pieces of a text between `Separator`; none of an empty text.
		std::vector<std::string_view> PiecesOf(std::string_view Text, char Separator)
		{
			std::vector<std::string_view> Out;
			while (!Trimmed(Text).empty())
			{
				const size_t End = std::min(Text.find(Separator), Text.size());
				Out.push_back(Trimmed(Text.substr(0, End)));
				Text.remove_prefix(std::min(End + 1, Text.size()));
			}
			return Out;
		}

		struct FHostAndPort
		{
			std::string_view Host;
			std::optional<std::string_view> Port;
		};
		// The host and, where one is written, the port of "host", "host:port", "[address]" and "[address]:port". An IPv6
		// address without brackets is a host alone.
		FHostAndPort HostAndPortOf(std::string_view Text)
		{
			if (Text.starts_with('['))
			{
				const size_t End = std::min(Text.find(']'), Text.size() - 1);
				const std::string_view After = Text.substr(End + 1);
				if (After.empty() && Text.ends_with(']'))
				{
					return {.Host = Text.substr(1, End - 1), .Port = std::nullopt};
				}
				return {.Host = Text.substr(1, End - 1), .Port = After.starts_with(':') ? After.substr(1) : std::string_view("?")};
			}
			const size_t Colon = Text.find(':');
			if (Colon == std::string_view::npos || Text.find(':', Colon + 1) != std::string_view::npos)
			{
				return {.Host = Text, .Port = std::nullopt};
			}
			return {.Host = Text.substr(0, Colon), .Port = Text.substr(Colon + 1)};
		}

		bool IsOpenOn(const FInsidePlace& Place, int Port)
		{
			return Place.Port == FInsidePlace::EveryPort || Place.Port == Port || (Place.Port == FInsidePlace::MailPorts && std::ranges::find(MailPortNumbers, Port) != MailPortNumbers.end());
		}

		// Whether the settings file names this address of `Host`: by the name the server is written with, or by the address.
		bool IsNamedInside(const FOutgoingRule& Rule, std::string_view Host, int Port, const FAddressNumbers& Address)
		{
			const std::string Name = ComparedName(Host);
			return std::ranges::any_of(Rule.Inside, [&](const FInsidePlace& Place)
			{
				const std::optional<FAddressNumbers> Written = NumbersOfText(Place.Host.c_str());
				return IsOpenOn(Place, Port) && (Place.Host == Name || (Written && Unwrapped(*Written) == Address));
			});
		}

		// Every address the system knows `Host` by; none when nobody is called so.
		std::vector<FFoundAddress> AddressesOf(const std::string& Host, int Port)
		{
			std::vector<FFoundAddress> Out;
			StartNetwork();
			addrinfo Wanted{};
			Wanted.ai_family = AF_UNSPEC;
			Wanted.ai_socktype = SOCK_STREAM;
			addrinfo* Found = nullptr;
			// localhost and every name under it is this computer and nobody is asked about it (RFC 6761): some systems answer it
			// themselves, others ask the network, for "localhost." with its dot too.
			const std::string Name = ComparedName(Host);
			const bool bThisComputer = Name == "localhost" || Name.ends_with(".localhost"); // untested: Windows 10 answers these by itself; GitHub's Windows Server and a Linux container, where the tests run too, do not
			if (getaddrinfo(bThisComputer ? "localhost" : Host.c_str(), std::to_string(Port).c_str(), &Wanted, &Found) != 0)
			{
				return Out;
			}
			const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> Free(Found, &freeaddrinfo);
			for (const addrinfo* One = Found; One != nullptr; One = One->ai_next)
			{
				std::array<char, NI_MAXHOST> Text{};
				const bool bWritten = getnameinfo(One->ai_addr, NumberAs<socklen_t>(One->ai_addrlen), Text.data(), NI_MAXHOST, nullptr, 0, NI_NUMERICHOST) == 0;
				const TListView<const char> Bytes = BytesOfAddress(One->ai_addr, One->ai_addrlen);
				// untested (never ""): an address the system gave can be written in numbers; that one which cannot is refused is tested (WhyRefused)
				Out.push_back({.Bytes = std::vector<char>(Bytes.begin(), Bytes.end()), .Family = One->ai_family, .SocketType = One->ai_socktype, .Protocol = One->ai_protocol, .Text = bWritten ? Text.data() : ""});
			}
			return Out;
		}

		std::string TextOf(const FNetwork& Network)
		{
			std::array<char, INET6_ADDRSTRLEN> Text{};
			static_cast<void>(inet_ntop(Network.First.Count == 16 ? AF_INET6 : AF_INET, Network.First.Bytes.data(), Text.data(), INET6_ADDRSTRLEN));
			return std::string(Text.data()) + "/" + std::to_string(Network.Bits);
		}

		constexpr std::string_view On = "on", Off = "off";

		std::mutex GRuleMutex;
		FOutgoingRule& KeptRule() noexcept
		{
			static Core::TKeptToTheEnd<FOutgoingRule> const Rule;
			return *Rule; // names and addresses the settings file holds
		}

	} // namespace

	void StartNetwork() noexcept
	{
#ifdef _WIN32
		static std::once_flag Once;
		std::call_once(Once, []() noexcept
		{
			WSADATA Data;
			// Refused, the first connection fails and says so.
			static_cast<void>(WSAStartup(MAKEWORD(2, 2), &Data)); // untested: a program with httplib in it has started it before
		});
#endif
	}

	const sockaddr& FFoundAddress::Raw() const
	{
		return AddressOver(Bytes); // whole, as the system wrote it: AddressesOf()
	}

	FAddressNumbers NumbersOf(const sockaddr& Address)
	{
		FAddressNumbers Out;
		if (const sockaddr_in* const Four = Version4Of(Address))
		{
			Out.Count = 4;
			// bytes: an address of version 4 is four bytes and nothing else, as the network sends them
			std::ranges::copy(std::bit_cast<std::array<unsigned char, 4>>(Four->sin_addr), Out.Bytes.begin());
		}
		else if (const sockaddr_in6* const Six = Version6Of(Address))
		{
			Out.Count = 16;
			// bytes: and one of version 6 is sixteen
			Out.Bytes = std::bit_cast<std::array<unsigned char, 16>>(Six->sin6_addr);
		}
		return Out;
	}

	bool IsPlainHostName(std::string_view Host) noexcept
	{
		// A name with nothing between two of its dots is none, and an app reads what is left of "a.." otherwise than the system does.
		return !Host.empty() && Host.size() <= 253 && !Host.starts_with('.') && !Strata::HasPart(Host, "..") && Ascii::AreLettersDigitsOr(Host, ".-_:");
	}

	bool IsInsideAddress(const sockaddr& Address, const std::vector<FNetwork>& Own)
	{
		const FAddressNumbers Meant = Unwrapped(NumbersOf(Address));
		return Meant.Count == 0 || IsInAny(Meant, InsideBlocks) || IsInOneOf(Meant, Own);
	}

	bool IsThisComputerItself(const sockaddr& Address)
	{
		return IsInAny(Unwrapped(NumbersOf(Address)), ThisComputer);
	}

	FInsidePlace ReadInsidePlace(std::string_view Given, bool bEveryPortToo)
	{
		const std::string_view Text = Trimmed(Given);
		if (Text.empty() || Text.size() > LongestPlaceText)
		{
			throw std::invalid_argument("a place is the name or the address of a server, with a colon and its port behind it where only one port is meant");
		}
		const auto [Host, Port] = HostAndPortOf(Text);
		FInsidePlace Out;
		Out.Host = ComparedName(Host);
		if (!IsPlainHostName(Host) || (Strata::HasPart(Out.Host, ':') && !NumbersOfText(Out.Host.c_str())))
		{
			throw std::invalid_argument("\"" + std::string(Text.substr(0, 60)) + "\" names no server: a name (mail.inside.example), an address (10.0.0.5, [fd00::25]), and a port behind a colon where one is meant");
		}
		if (Port && *Port == "*" && bEveryPortToo)
		{
			Out.Port = FInsidePlace::EveryPort;
		}
		else if (Port)
		{
			const std::optional<int> Number = WholeNumberIn(*Port, 1, 65535);
			if (!Number)
			{
				throw std::invalid_argument("the port of \"" + std::string(Text.substr(0, 60)) + "\" is a number from 1 to 65535");
			}
			Out.Port = *Number;
		}
		return Out;
	}

	FNetwork ReadNetwork(std::string_view Given)
	{
		const std::string_view Text = Trimmed(Given);
		const size_t Slash = std::min(Text.find('/'), Text.size());
		const std::string Address(Text.substr(0, Slash));
		const std::optional<FAddressNumbers> First = IsPlainHostName(Address) ? NumbersOfText(Address.c_str()) : std::nullopt;
		const int Most = First ? static_cast<int>(First->Count) * 8 : 0;
		const std::optional<int> Bits = Slash == Text.size() ? Most : WholeNumberIn(Text.substr(Slash + 1), 0, Most);
		// An IPv4 address written into an IPv6 one is judged as what it is, so a network of such would never match.
		if (!First || !Bits || Unwrapped(*First) != *First)
		{
			throw std::invalid_argument("\"" + std::string(Text.substr(0, 60)) + "\" is no address and no network: 203.0.113.5, 203.0.113.0/24 and 2001:db8:1::/48 are, and an IPv4 address is written as one");
		}
		return {.First = *First, .Bits = *Bits};
	}

	namespace
	{
		// The port of such a place as it stands behind the name; nothing for those of mail.
		std::string WrittenPort(int Port)
		{
			if (Port == FInsidePlace::MailPorts)
			{
				return "";
			}
			return Port == FInsidePlace::EveryPort ? ":*" : ":" + std::to_string(Port);
		}
	} // namespace

	std::string WriteOutgoingRule(const FOutgoingRule& Rule)
	{
		std::string Text;
		std::string Networks;
		for (const FInsidePlace& Place : Rule.Inside)
		{
			Text += (Text.empty() ? "[" : ",[") + Place.Host + "]" + WrittenPort(Place.Port);
		}
		for (const FNetwork& Network : Rule.Refused)
		{
			Networks += (Networks.empty() ? "" : ",") + TextOf(Network);
		}
		return Text + ";" + Networks + ";" + std::to_string(Rule.SoonestRefusal.count()) + ";" + std::string(Rule.bConnections ? On : Off);
	}

	FOutgoingRule ReadOutgoingRule(std::string_view Text)
	{
		const std::vector<std::string_view> Parts = PiecesOf(Text, ';');
		if (Parts.size() != 4 || (Parts.at(3) != On && Parts.at(3) != Off))
		{
			throw std::invalid_argument("a rule for connections has four parts, the last of them on or off");
		}
		FOutgoingRule Rule;
		const std::vector<std::string_view> Places = PiecesOf(Parts.at(0), ',');
		const std::vector<std::string_view> Networks = PiecesOf(Parts.at(1), ',');
		const std::optional<int> Milliseconds = WholeNumberIn(Parts.at(2), 0, LongestRefusalMilliseconds);
		if (Places.size() > MostInsidePlaces || Networks.size() > MostInsidePlaces || !Milliseconds)
		{
			throw std::invalid_argument("a rule for connections holds more than it can");
		}
		for (const std::string_view Place : Places)
		{
			Rule.Inside.push_back(ReadInsidePlace(Place, true));
		}
		for (const std::string_view Network : Networks)
		{
			Rule.Refused.push_back(ReadNetwork(Network));
		}
		Rule.bConnections = Parts.at(3) == On;
		Rule.SoonestRefusal = std::chrono::milliseconds(*Milliseconds);
		return Rule;
	}

	void SetRuleOfTheSettings(const FOutgoingRule& Rule)
	{
		const std::scoped_lock<std::mutex> Lock(GRuleMutex);
		KeptRule() = Rule;
	}

	FOutgoingRule RuleOfTheSettings()
	{
		const std::scoped_lock<std::mutex> Lock(GRuleMutex);
		return KeptRule();
	}

	// review: what counts as inside, and that nothing but the settings file's own word opens it
	std::string WhyRefused(const FOutgoingRule& Rule, std::string_view Host, int Port, const std::vector<FFoundAddress>& Addresses, const std::optional<std::vector<FNetwork>>& Own)
	{
		const std::string Unnamed = ", and mail_inside_addresses in the settings file does not name it with this port";
		for (const FFoundAddress& One : Addresses)
		{
			const FAddressNumbers Given = NumbersOf(One.Raw());
			const FAddressNumbers Meant = Unwrapped(Given);
			if (One.Text.empty())
			{ // nobody could be told where a connection to it went
				return "the system could not write one of its addresses in numbers";
			}
			if (IsNamedInside(Rule, Host, Port, Meant))
			{
				continue;
			}
			if (!Own)
			{
				return "the system does not say which networks this computer is on, so nobody knows whether " + One.Text + " is one of its neighbours";
			}
			if (IsInsideAddress(One.Raw(), *Own))
			{
				return One.Text + " is an address of this computer or of a network it is on" + Unnamed;
			}
			if (IsInOneOf(Given, Rule.Refused) || IsInOneOf(Meant, Rule.Refused))
			{
				return One.Text + " is among mail_refused_addresses in the settings file" + Unnamed;
			}
		}
		return {};
	}

	std::vector<FFoundAddress> AllowedAddressesOf(const std::string& Host, int Port, const FOutgoingRule& Rule)
	{
		if (!IsPlainHostName(Host))
		{
			FailToConnect(ETrouble::Later, "(no name)", Port, "what is written as the server is no name and no address (" + std::to_string(Host.size()) + " bytes)");
		}
		if (!Rule.bConnections && !Rule.bOperators)
		{
			FailToConnect(ETrouble::Later, Host, Port, "mail_connections is off in the settings file, or this is a public demo: this server connects to nothing people name");
		}
		const std::vector<FFoundAddress> Found = AddressesOf(Host, Port);
		if (Found.empty())
		{
			FailToConnect(ETrouble::Later, Host, Port, "There is no server called " + Host + ".");
		}
		// review: that every address under bOperators comes from the settings file, none from a record or another server: no rule holds for it
		if (const std::string Why = Rule.bOperators ? std::string() : WhyRefused(Rule, Host, Port, Found, OwnNetworks()); !Why.empty())
		{
			FailToConnect(ETrouble::Later, Host, Port, Why);
		}
		return Found;
	}

	void WaitToRefuse(std::chrono::steady_clock::time_point Began, const FOutgoingRule& Rule)
	{
		std::this_thread::sleep_until(Began + Rule.SoonestRefusal);
	}

} // namespace Strata::Network
