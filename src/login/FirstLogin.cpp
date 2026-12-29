// The code of a new database's first login (FirstLogin.h).
#include "login/FirstLogin.h"
#include "Strata/Sdk.h"
#include "basics/HeldSecrets.h"

#include "basics/Crypto.h"
#include "login/AuthParts.h"

#include <string>

namespace Strata::Core::Auth
{
	namespace
	{
		// review: kept in this process alone, never in the database: another server of the same database has a code of its own.
		std::string OwnCode()
		{
			return HeldSecrets().Get("the code of a first login", []
			{ return Crypto::Hex(Crypto::RandomBytes(10)); });
		}

		bool IsStartingPassword(const std::string& Kept)
		{
			bool bReplace = false;
			return IsPasswordKept(StartingPassword, Kept, bReplace);
		}
	} // namespace

	std::string FirstLoginCode()
	{
		FSystem const System;
		const FRecordset User = System.Env.Ref("base.user_admin");
		return IsNewAdministrator(User) && IsStartingPassword(KeptPasswordOf(User)) ? OwnCode() : std::string();
	}

	bool IsFirstLoginCode(std::string_view Given, const std::string& Kept)
	{
		return Crypto::SameSecret(Given, OwnCode()) && IsStartingPassword(Kept);
	}

	bool IsNewAdministrator(const FRecordset& User)
	{
		return User.Get("must_change_password").AsBool() && User.Id() == User.Env().Ref("base.user_admin").Id();
	}
} // namespace Strata::Core::Auth
