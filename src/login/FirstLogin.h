// The first login of a new database. Its administrator has a password everybody knows, which opens nothing: in its place counts
// a code that this server writes on its own console, so that only whoever is at the server's computer can begin (462).
#pragma once
#include <Strata/Sdk.h>

#include <string>
#include <string_view>

namespace Strata::Core::Auth
{
	// The password a new database's administrator is made with. Nobody logs in with it.
	inline constexpr const char* StartingPassword = "admin";

	// The code the administrator logs in with until they have chosen a password, another each time a server starts. Empty when
	// they have one already.
	std::string FirstLoginCode();
	// Whether `Given` is that code, and `Kept` (KeptPasswordOf) the password a new database is made with. Whether the user is
	// the administrator it is for is another question: IsNewAdministrator, asked once the user is kept.
	bool IsFirstLoginCode(std::string_view Given, const std::string& Kept);
	// Whether this is the administrator every database is made with, who has not chosen a password yet.
	bool IsNewAdministrator(const FRecordset& User);
} // namespace Strata::Core::Auth
