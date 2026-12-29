// Where the server may connect when a person names the address: a mail server in the settings, a provider's address for
// permissions. Never this computer, the network it stands in or what the server itself runs on, unless the settings file
// names the place: whoever administers the application may write any address into a record, and that is no reason to
// connect to it (ROADMAP 460). The name is looked up once, every address it has is asked about here, and the connection
// goes to an address that was asked about. Built into the host and into the mail app, as the connection is.
#pragma once

#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct sockaddr;

namespace Strata::Network
{

	// A place inside that the settings file allows (mail_inside_addresses): "mail.inside.example", "10.0.0.5:2525",
	// "[fd00::25]:587". A place without a port is open on the ports mail servers answer on, and on no other.
	struct FInsidePlace
	{
		static constexpr int MailPorts = 0;  // 25, 465, 587, 143 and 993
		static constexpr int EveryPort = -1; // written "*": only a test's pretended servers are allowed so, never the settings file

		std::string Host{}; // the name as it is written for the server, in small letters, or an address
		int Port = MailPorts;
	};

	// An address in numbers: four bytes of IPv4 or sixteen of IPv6; none of anything else.
	struct FAddressNumbers
	{
		std::array<unsigned char, 16> Bytes{};
		size_t Count = 0;
		bool operator==(const FAddressNumbers&) const = default;
	};
	FAddressNumbers NumbersOf(const sockaddr& Address);

	// Every address whose first `Bits` bits are those of `First`: one address when they are all of its bits.
	struct FNetwork
	{
		FAddressNumbers First;
		int Bits = 0;
	};

	struct FOutgoingRule
	{
		std::vector<FInsidePlace> Inside{}; // none: nothing inside is connected to
		// Addresses that count as inside though this computer cannot tell (mail_refused_addresses): the public address its
		// router or its Docker host has, a network of the company elsewhere.
		std::vector<FNetwork> Refused{};
		// A connection that cannot be made is not said to have failed sooner than this after it began: an unknown name, a
		// refused address and a closed port take about the same time, so that the time tells nobody which it was.
		std::chrono::milliseconds SoonestRefusal{0};
		bool bConnections = true; // off (mail_connections = False): nothing people name is connected to, inside or outside
		// The address is the settings file's own word (Redis): whoever runs the server chose it, and it is not asked about.
		bool bOperators = false;
	};

	// The rule for an address the settings file itself names, such as Redis's.
	inline FOutgoingRule OperatorsOwnRule() noexcept
	{
		FOutgoingRule Rule;
		Rule.bOperators = true;
		return Rule;
	}

	// The most a rule holds of either list, and the longest a place's text is: a rule is a line of the settings file.
	inline constexpr size_t MostInsidePlaces = 64;
	inline constexpr size_t LongestPlaceText = 300;

	// One place as the settings file writes it. Throws std::invalid_argument saying what is wrong; "*" for the port is
	// refused unless `bEveryPortToo`.
	FInsidePlace ReadInsidePlace(std::string_view Given, bool bEveryPortToo = false);
	// An address or a network as the settings file writes it: "203.0.113.5", "203.0.113.0/24", "2001:db8:1::/48". Throws
	// std::invalid_argument saying what is wrong.
	FNetwork ReadNetwork(std::string_view Given);
	// The rule as one text and back, as the host hands it to an app that connects (the model ir.outgoing):
	// "<place>,<place>;<network>,<network>;<milliseconds>;<on or off>". Reading throws std::invalid_argument for what
	// WriteOutgoingRule cannot have written.
	std::string WriteOutgoingRule(const FOutgoingRule& Rule);
	FOutgoingRule ReadOutgoingRule(std::string_view Text);

	// The rule of this server's settings file, for the connections people name. Until it is set nothing inside is allowed.
	void SetRuleOfTheSettings(const FOutgoingRule& Rule);
	FOutgoingRule RuleOfTheSettings();

	// Whether a text can be the name or the address of a server at all: letters, digits, dots, hyphens and the colons of
	// an IPv6 address, 253 at the most. Anything else (a line break, a space, a slash) is never looked up or sent anywhere.
	bool IsPlainHostName(std::string_view Host) noexcept;

	// The networks this computer's interfaces are on, each with the address it has there: asked of the system each time,
	// for they come and go. None when the system does not say (OwnNetworks.cpp).
	std::optional<std::vector<FNetwork>> OwnNetworks();

	// An address of this computer or of the network around it, where no person's word leads: loopback, link-local (the
	// cloud's metadata address among them), private, carrier-shared, unspecified, multicast, reserved, an IPv4 address
	// wrapped in an IPv6 one that is any of these, and every address in a network this computer is on (`Own`): its
	// neighbours have addresses of the internet at large where IPv6 is used, and are inside all the same.
	bool IsInsideAddress(const sockaddr& Address, const std::vector<FNetwork>& Own);
	// Whether the address is this computer itself, 127.0.0.1 or ::1: nobody is on the way to it.
	bool IsThisComputerItself(const sockaddr& Address);

	// One address of a server, as the system gave it, ready to connect to.
	struct FFoundAddress
	{
		std::vector<char> Bytes; // a sockaddr
		int Family = 0, SocketType = 0, Protocol = 0;
		std::string Text; // the address in numbers, for a client that takes it so and for the log; empty: the system could not write it
		[[nodiscard]] const sockaddr& Raw() const;
	};

	// Why the rule lets nobody connect to these addresses of `Host` on `Port`; empty when it does. One address that is
	// refused refuses them all: a name that leads outside and inside is not trusted for either. `Own`: the networks this
	// computer is on; not known, only a place the settings file names is connected to.
	std::string WhyRefused(const FOutgoingRule& Rule, std::string_view Host, int Port, const std::vector<FFoundAddress>& Addresses, const std::optional<std::vector<FNetwork>>& Own);

	// Looks the name up, once, and gives the addresses the rule allows a connection to. Throws through FailToConnect
	// (ServerConnection.h) when the text is no name, nobody is called so, or the rule refuses an address of it. Where the
	// rule allows no connections at all nobody is asked about the name either.
	std::vector<FFoundAddress> AllowedAddressesOf(const std::string& Host, int Port, const FOutgoingRule& Rule);

	// Waits until a refusal may be said (FOutgoingRule::SoonestRefusal), for a connection that began at `Began`.
	void WaitToRefuse(std::chrono::steady_clock::time_point Began, const FOutgoingRule& Rule);

} // namespace Strata::Network
