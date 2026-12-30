// What a person reads when a mail server is trouble: what the wire says (src/wire, apps/mail/wire), in their language, and for
// whoever sets a server up what to look at.
#pragma once
#include "Mail.h"

#include <mail/wire/Smtp.h>

#include <string>
#include <string_view>
#include <vector>

namespace Mail
{

	// Trouble in the words of the person at work. What a server itself answered stands as it came, behind who says it.
	std::string InWords(std::string_view Said);
	inline std::string ToldOf(const Wire::FWireError& Problem)
	{
		return InWords(Problem.what());
	}

	// What whoever sets a server up can look at, by what kind of trouble it was; empty when the words say it already. `Ports`:
	// on which port each encryption usually is. When no connection could be made it is the same whatever the reason: the
	// reason stands in the log alone, or whoever tries addresses here would learn what the network inside holds (460).
	std::string AdviceFor(std::string_view Said, std::string_view Ports);

	// Whether a text can be the name of a server: no web address, no port with it, no spaces inside.
	bool IsServerName(std::string_view Text);
	// Throws when it is none.
	void RequireServerName(std::string_view Text);

	// Throws when a text is no email address.
	void RequireAddress(std::string_view Text);

	// The addresses and domains of a list, in small letters: what stands between commas, semicolons or spaces. A domain may
	// have its @ in front.
	std::vector<std::string> ListedIn(std::string_view List);
	// Throws when something in such a list is neither an address nor a domain.
	void RequireAddressesOrDomains(std::string_view List);

} // namespace Mail
