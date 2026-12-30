// See Web.h.
#include "HttpLibrary.h"

#include "Connection.h"
#include "OutgoingRule.h"
#include "ServerConnection.h"
#include "Web.h"

#include <Strata/sdk/SdkChecks.h>
#include <Strata/sdk/SdkLetters.h>
#include <Strata/sdk/SdkMemory.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include "Strata/Sdk.h"

namespace Mail::Wire
{

	namespace
	{

		namespace Network = Strata::Network;
		using FMoment = std::chrono::steady_clock::time_point;

		constexpr size_t MostAnswer = size_t{1} << 20U;

		using FThirtyTwoBytes = std::array<unsigned char, 32>; // what is a secret, and a sum by SHA-256

		// Base64 as it stands in addresses: "-" and "_", and nothing at the end.
		std::string ForAddress(const FThirtyTwoBytes& Bytes)
		{
			std::string Out((4 * ((Bytes.size() + 2) / 3)) + 1, '\0');
			Out.resize(Strata::NumberAs<size_t>(EVP_EncodeBlock(Strata::Detail::RoomIn(Out).data(), Bytes.data(), Strata::NumberAs<int>(Bytes.size()))));
			Out.erase(std::ranges::find(Out, '='), Out.end());
			std::ranges::replace(Out, '+', '-');
			std::ranges::replace(Out, '/', '_');
			return Out;
		}

		// Ends what a client does at a moment, wherever it is with it: httplib has a time for each wait, and a server that
		// sends a byte now and then would have each anew. Gone before its client is.
		class FEndsAt
		{
		public:
			FEndsAt(httplib::SSLClient& Client, FMoment Moment)
				: Clock([&Client, Moment](const std::stop_token& Over)
			{
				std::mutex Mutex;
				std::unique_lock<std::mutex> Lock(Mutex);
				std::condition_variable_any Woken;
				const auto Never = []
				{ return false; };
				Woken.wait_until(Lock, Over, Moment, Never);
				while (!Over.stop_requested()) // more than once: a client just about to begin forgets that it was told to stop
				{
					// review: called while the request may start, run or end: httplib's promise for each, and that the client outlives this thread
					Client.stop();
					Woken.wait_for(Lock, Over, std::chrono::milliseconds(200), Never);
				}
			})
			{
			}
			FEndsAt(const FEndsAt&) = delete;
			FEndsAt& operator=(const FEndsAt&) = delete;
			FEndsAt(FEndsAt&&) = delete;
			FEndsAt& operator=(FEndsAt&&) = delete;
			~FEndsAt() = default;

		private:
			std::jthread Clock;
		};

		// A form on its way: to which server, to what of it, and until when.
		struct FFormToSend
		{
			std::string Host;
			int Port = 443;
			std::string Path;
			httplib::Params Values;
			std::string Certificate;
			FMoment Ends;
		};

		// Sends it to one address of its server. `Share`: how long that may take to answer at all.
		// review: the form goes to the address it is handed, which was judged; httplib looks no name up and follows no redirection
		httplib::Result SendTo(const Network::FFoundAddress& To, const FFormToSend& Form, std::chrono::nanoseconds Share)
		{
			httplib::SSLClient Client(Form.Host, Form.Port);
			Client.set_direct_hostname_addr_map({{Form.Host, To.Text}});
			// untested (another share): one that says nothing at all leaves its share of the time to those after it, and no address of this computer is so
			const std::chrono::milliseconds Reached = std::max(std::chrono::ceil<std::chrono::milliseconds>(Share), std::chrono::milliseconds(1));
			Client.set_connection_timeout(Reached);
			Client.set_read_timeout(Reached); // untested: FEndsAt ends it all the same, a little later
			Client.set_payload_max_length(MostAnswer);
#ifdef _WIN32
			// Windows' own check would connect to wherever the certificate says its signer's stands (ROADMAP 461).
			Client.enable_windows_certificate_verification(false);
#endif
			if (Form.Certificate.empty())
			{
				Network::JudgeAsThisComputer(static_cast<ssl_ctx_st*>(Client.tls_context()));
#ifdef _WIN32
				Client.enable_system_ca(false); // httplib takes every root Windows has, whatever it is for
#endif
			}
			else
			{
				Client.load_ca_cert_store(Form.Certificate.data(), Form.Certificate.size());
			}
			const FEndsAt Clock(Client, Form.Ends);
			return Client.Post(Form.Path, Form.Values);
		}

		// Whether a request ended before anything of it was sent, so that another address of the same server may have it.
		constexpr bool WasNotReached(httplib::Error Problem) noexcept
		{
			return Problem == httplib::Error::Connection || Problem == httplib::Error::ConnectionTimeout; // untested (without the second): an address nobody answers on at all is in no test
		}

	} // namespace

	// review: the form goes to an address the rule allows and to no other: the name is looked up once, by AllowedAddressesOf
	FWebAnswer PostForm(const std::string& Address, const FFormValues& Values, const std::string& Certificate, const Network::FOutgoingRule& Rule, std::chrono::milliseconds Most)
	{
		const std::string Start = "https://";
		const size_t Slash = std::min(Address.find('/', Start.size()), Address.size());
		Network::FInsidePlace Place;
		try
		{ // a web address names its server as a place of the rule is written: a name or an address, and a port where one is meant
			Place = Network::ReadInsidePlace(Address.starts_with(Start) ? std::string_view(Address).substr(Start.size(), Slash - Start.size()) : std::string_view());
		}
		catch (const std::invalid_argument&)
		{
			throw FWireError(ETrouble::ForGood, "A permission is only asked for at an address that begins with https:// and the name of a server.");
		}
		const FMoment Began = std::chrono::steady_clock::now();
		FFormToSend Form{.Host = Place.Host, .Port = Place.Port == Network::FInsidePlace::MailPorts ? 443 : Place.Port, .Path = Slash < Address.size() ? Address.substr(Slash) : "/", .Values = {}, .Certificate = Certificate, .Ends = Began + Most};
		for (const auto& [Name, Value] : Values)
		{
			Form.Values.emplace(Name, Value);
		}
		try
		{
			const std::vector<Network::FFoundAddress> Found = Network::AllowedAddressesOf(Form.Host, Form.Port, Rule);
			httplib::Error Problem = httplib::Error::Connection;
			for (size_t At = 0; At < Found.size() && WasNotReached(Problem); ++At)
			{
				const httplib::Result Answer = SendTo(Found.at(At), Form, (Form.Ends - std::chrono::steady_clock::now()) / Strata::NumberAs<int64_t>(Found.size() - At));
				if (Answer)
				{
					return {.Status = Answer->status, .Body = Answer->body};
				}
				Problem = Answer.error();
			}
			const bool bUnknownSigner = Problem == httplib::Error::SSLServerVerification;
			Network::FailToConnect(ETrouble::Later, Form.Host, Form.Port, Address.substr(0, Slash) + " does not answer (" + httplib::to_string(Problem) + ")." + (bUnknownSigner ? Network::MissingRootRemedy : ""));
		}
		catch (const FWireError&)
		{
			Network::WaitToRefuse(Began, Rule);
			throw;
		}
	}

	std::string HostOfPage(std::string_view Address)
	{
		constexpr std::string_view Start = "https://";
		constexpr std::string_view Digits = "0123456789";
		constexpr std::string_view Letters = "abcdefghijklmnopqrstuvwxyz0123456789.-";
		if (!Address.starts_with(Start) || std::ranges::any_of(Address, [](char One) noexcept
		{ return One <= ' ' || One > '~' || One == '\\'; }))
		{
			return {};
		}
		const std::string_view Rest = Address.substr(Start.size());
		const std::string_view Place = Rest.substr(0, Rest.find_first_of("/?#"));
		const size_t Colon = std::min(Place.find(':'), Place.size());
		const std::string_view Port = Place.substr(std::min(Colon + 1, Place.size()));
		std::string Host = Strata::Ascii::Lower(Place.substr(0, Colon));
		if (Host.ends_with('.'))
		{
			Host.pop_back(); // "a.example." is a.example
		}
		const bool bPlain = !Host.empty() && !Host.starts_with('.') && !Host.ends_with('.') && !Strata::HasPart(Host, "..") && Host.find_first_not_of(Letters) == std::string::npos && Port.find_first_not_of(Digits) == std::string_view::npos;
		return bPlain ? Host : std::string();
	}

	// review: the servers of the providers that come with Strata, as their own pages name them (717): one left out here only
	// keeps people from using it, one too many would be given their permissions. A domain alone allows nothing: anybody can
	// have a page at script.google.com or servicebus.windows.net
	const FKnownProvider* KnownProviderOf(std::string_view Host)
	{
		static constexpr auto Known = std::to_array<FKnownProvider>({
			{.Name = "Google", .Domains = {"google.com", "googleapis.com"}, .SignInPage = "https://accounts.google.com/o/oauth2/v2/auth", .TokenPage = "https://oauth2.googleapis.com/token", .MailServers = {"smtp.gmail.com", "smtp-relay.gmail.com", "smtp.googlemail.com", "imap.gmail.com", "imap.googlemail.com"}},
			{.Name = "Microsoft", .Domains = {"microsoftonline.com", "microsoft.com", "windows.net", "live.com"}, .SignInPage = "https://login.microsoftonline.com/*/oauth2/v2.0/authorize", .TokenPage = "https://login.microsoftonline.com/*/oauth2/v2.0/token", .MailServers = {"smtp.office365.com", "smtp-mail.outlook.com", "outlook.office365.com", "outlook.office.com", "imap-mail.outlook.com"}},
		});
		for (const FKnownProvider& One : Known)
		{
			for (const std::string_view Domain : One.Domains.All())
			{
				if (Host == Domain || (Host.ends_with(Domain) && Host.substr(0, Host.size() - Domain.size()).ends_with('.')))
				{
					return &One;
				}
			}
		}
		return nullptr;
	}

	bool IsKnownPage(std::string_view Address, std::string_view Page)
	{
		const size_t Star = Page.find('*');
		if (Star == std::string_view::npos)
		{
			return Address == Page;
		}
		const std::string_view Before = Page.substr(0, Star);
		const std::string_view After = Page.substr(Star + 1);
		if (Address.size() <= Before.size() + After.size() || !Address.starts_with(Before) || !Address.ends_with(After))
		{
			return false;
		}
		const std::string_view Name = Address.substr(Before.size(), Address.size() - Before.size() - After.size());
		return !Name.starts_with('.') && Strata::Ascii::AreLettersDigitsOr(Name, "-.");
	}

	std::string WithValues(const std::string& Address, const FFormValues& Values)
	{
		std::string Out = Address;
		for (const auto& [Name, Value] : Values)
		{
			Out += (!Strata::HasPart(Out, '?') ? "?" : "&") + Name + "=" + httplib::encode_uri_component(Value);
		}
		return Out;
	}

	std::string MakeSecretWord()
	{
		FThirtyTwoBytes Random{};
		if (RAND_bytes(Random.data(), Strata::NumberAs<int>(Random.size())) != 1)
		{
			throw FWireError(ETrouble::Later, "This computer gives no random numbers now."); // untested: it always does
		}
		return ForAddress(Random);
	}

	std::string SumOfWord(std::string_view Word)
	{
		FThirtyTwoBytes Sum{};
		unsigned int Count = 0;
		// A sum that was not made is no sum: empty, it would be the same for every word (611).
		if (EVP_Digest(Word.data(), Word.size(), Sum.data(), &Count, EVP_sha256(), nullptr) != 1 || Count != Sum.size()) // untested (never so): only memory running out at this very call
		{
			throw FWireError(ETrouble::Later, "This computer makes no sums now."); // untested: as above
		}
		return ForAddress(Sum);
	}

	std::string ReadIdentity(std::string_view Token)
	{
		const size_t Begin = std::min(Token.find('.'), Token.size());
		const size_t End = Token.find('.', Begin + 1);
		std::string Out;
		if (End == std::string_view::npos)
		{
			return Out;
		}
		std::string Middle(Token.substr(Begin + 1, End - Begin - 1));
		std::ranges::replace(Middle, '-', '+');
		std::ranges::replace(Middle, '_', '/');
		const size_t Padding = (4 - (Middle.size() % 4)) % 4;
		Middle.append(Padding, '=');
		Out.assign((Middle.size() / 4 * 3) + 1, '\0');
		const int Count = Padding == 3 || Middle.empty() ? -1 : EVP_DecodeBlock(Strata::Detail::RoomIn(Out).data(), Strata::Detail::BytesOf(Middle).data(), Strata::NumberAs<int>(Middle.size()));
		Out.resize(Count < 0 ? 0 : Strata::NumberAs<size_t>(Count) - Padding);
		return Out;
	}

} // namespace Mail::Wire
