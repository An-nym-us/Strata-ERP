// What a person reads when a mail server is trouble. See MailWords.h.
#include "MailWords.h"
#include "Strata/Model.h"
#include "mail/Mail.h"
#include "mail/wire/Mime.h"
#include "mail/wire/Smtp.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Mail"

using namespace Strata;

namespace
{

	// What there is to look at when a server says this.
	enum class ELook : uint8_t
	{
		Nothing,    // the words say it
		Connection, // everything a connection needs
		Port,       // it answered, and then not as such a server does
		Login,
	};
	struct FWireWords
	{
		FLocText Pattern{};
		ELook Look = ELook::Nothing;
	};

	// What the wire says, which knows nothing of languages, and with it how each is said here: {0} is a server's name, or
	// what it answered. What is not among them is shown as it stands.
	constexpr auto WireWords = std::to_array<FWireWords>({
		{.Pattern = LOCTEXT("NoConnection", "Could not connect to the server. Why is in the server's log, for whoever runs it."), .Look = ELook::Connection},
		{.Pattern = LOCTEXT("WireClosed", "{0} closed the connection."), .Look = ELook::Port},
		{.Pattern = LOCTEXT("WireSilent", "{0} stopped answering."), .Look = ELook::Port},
		{.Pattern = LOCTEXT("WireSlow", "{0} takes too long to answer."), .Look = ELook::Port},
		{.Pattern = LOCTEXT("WireNoMailServer", "What answers there is no mail server."), .Look = ELook::Port},
		{.Pattern = LOCTEXT("WireNoMailbox", "What answers there is no mailbox."), .Look = ELook::Port},
		{.Pattern = LOCTEXT("WireNotLetIn", "The mail server did not let Strata in ({0})."), .Look = ELook::Login},
		{.Pattern = LOCTEXT("WireMailboxShut", "The mailbox did not let Strata in."), .Look = ELook::Login},
		{.Pattern = LOCTEXT("WireBroke", "The connection to {0} broke.")},
		{.Pattern = LOCTEXT("WireSpokeBefore", "{0} spoke before the connection was encrypted: somebody may be between it and this server.")},
		{.Pattern = LOCTEXT("WireNoEnd", "{0} sent a line without an end.")},
		{.Pattern = LOCTEXT("WireNoCertificate", "What was given as the server's certificate is none.")},
		{.Pattern = LOCTEXT("WireNotNow", "The mail server does not take letters now: {0}")},
		{.Pattern = LOCTEXT("WireServerSaid", "The mail server said: {0}")},
		{.Pattern = LOCTEXT("WireMailboxSaid", "The mailbox said: {0}")},
		{.Pattern = LOCTEXT("WireNotEncrypted", "A password is not sent over a connection that is not encrypted. Choose TLS or STARTTLS for this server.")},
		{.Pattern = LOCTEXT("WireNoPasswords", "The mail server takes no login with a password.")},
		{.Pattern = LOCTEXT("WireNoPermissions", "The mail server takes no login with a provider's permission.")},
		{.Pattern = LOCTEXT("WirePlainLogin", "This mail server takes plain letters only in a name or a password.")},
		{.Pattern = LOCTEXT("WireMailboxNoPassword", "This mailbox takes no password. Sign in with the provider instead.")},
		{.Pattern = LOCTEXT("WireMailboxEncrypt", "This mailbox takes no password while the connection is not encrypted. Choose TLS or STARTTLS for this server.")},
		{.Pattern = LOCTEXT("WireMailboxNotNow", "The mailbox cannot be opened now.")},
		{.Pattern = LOCTEXT("WirePlainAddresses", "The mail server takes no addresses with letters like those in {0}.")},
	});

	// What stands in a text where the pattern has {0}, an empty text where it has none; nothing when the text is not the pattern's.
	std::optional<std::string_view> Filling(std::string_view Pattern, std::string_view Text)
	{
		const size_t At = std::min(Pattern.find("{0}"), Pattern.size());
		const std::string_view Before = Pattern.substr(0, At);
		const std::string_view After = Pattern.substr(std::min(At + 3, Pattern.size()));
		const bool bAround = Text.size() >= Before.size() + After.size() && Text.starts_with(Before) && Text.ends_with(After);
		if (!bAround || (At == Pattern.size() && Text != Pattern))
		{
			return std::nullopt;
		}
		return Text.substr(At, Text.size() - Before.size() - After.size());
	}

	// The words that say this, with what stands in them; null when they are none of the wire's.
	struct FFound
	{
		const FWireWords* Words = nullptr;
		std::string_view Inside{};
	};
	FFound WordsOf(std::string_view Said)
	{
		for (const FWireWords& One : WireWords)
		{
			if (const std::optional<std::string_view> Inside = Filling(One.Pattern.GetSource(), Said))
			{
				return {.Words = &One, .Inside = *Inside};
			}
		}
		return {};
	}

} // namespace

std::string Mail::InWords(std::string_view Said)
{
	const FFound Found = WordsOf(Said);
	return Found.Words != nullptr ? FLocText::Format(Found.Words->Pattern, Found.Inside) : std::string(Said);
}

std::string Mail::AdviceFor(std::string_view Said, std::string_view Ports)
{
	const FWireWords* const Words = WordsOf(Said).Words;
	const ELook Look = Words != nullptr ? Words->Look : ELook::Nothing;
	if (Look == ELook::Connection)
	{
		return FLocText::Format(LOCTEXT("AdviceConnection", "Look at these, one after the other:\n1. The server's name and port, as the provider's help pages give them.\n2. The encryption that belongs to the port: {0}.\n3. A server in your own network has to be named under mail_inside_addresses in the settings file, by whoever runs Strata.\n4. A server that signs its own certificate needs that certificate here."), Ports);
	}
	if (Look == ELook::Port)
	{
		return FLocText::Format(LOCTEXT("AdvicePort", "Often the encryption is not the one that belongs to the port: {0}."), Ports);
	}
	if (Look == ELook::Login)
	{
		return LOCTEXT("AdviceLogin", "Look at the login, which is the whole address for most providers, and type the password again. Many providers ask for an app password, made in the account there.").ToString();
	}
	return {};
}

bool Mail::IsServerName(std::string_view Text)
{
	const auto Colons = std::ranges::count(Text, ':'); // two and more are an address of IPv6
	return !Text.empty() && Text.size() <= 253 && Colons != 1 && Text.find_first_of(" /\\@,;\"'<>?#") == std::string_view::npos && std::ranges::none_of(Text, Wire::IsControl);
}

void Mail::RequireServerName(std::string_view Text)
{
	if (!IsServerName(Trimmed(Text)))
	{
		throw FError(FLocText::Format(LOCTEXT("NoServerName", "\"{0}\" is not the name of a server. Write the name alone, such as mail.example.com: no https:// before it and no port behind it."), Text));
	}
}

void Mail::RequireAddress(std::string_view Text)
{
	if (!Wire::IsAddress(Text))
	{
		throw FError(FLocText::Format(LOCTEXT("NotAnAddress", "\"{0}\" is not an email address. Write it whole and alone, such as office@example.com."), Text));
	}
}

std::vector<std::string> Mail::ListedIn(std::string_view List)
{
	std::vector<std::string> Out;
	while (!List.empty())
	{
		const size_t End = std::min(List.find_first_of(",; \t\r\n"), List.size());
		std::string_view One = List.substr(0, End);
		One.remove_prefix(One.starts_with('@') ? 1U : 0U);
		if (!One.empty())
		{
			Out.push_back(Ascii::Lower(One));
		}
		List.remove_prefix(std::min(End + 1, List.size()));
	}
	return Out;
}

void Mail::RequireAddressesOrDomains(std::string_view List)
{
	for (const std::string& One : ListedIn(List))
	{
		if (!Wire::IsAddress(One) && !IsServerName(One))
		{
			throw FError(FLocText::Format(LOCTEXT("NoAddressNorDomain", "\"{0}\" is neither an address nor a domain. Write office@example.com, or example.com for everybody there."), One));
		}
	}
}

#undef LOCTEXT_NAMESPACE
