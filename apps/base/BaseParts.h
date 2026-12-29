// What the files of the base app share with each other and nobody else.
#pragma once

#include "base/BaseApp.h"
#include "records/Environment.h"

#include <map>
#include <string>
#include <string_view>

namespace Strata::Core
{
	// What happens when users are made, changed and deleted (models/res_users.cpp).
	void DefineUserMethods(FAppDef& App);
	// What base adds to contacts: their address as it is written, and the system's own contact kept as it is (models/res_partner.cpp).
	void DefinePartnerMethods(FAppDef& App);
	// How who manages users stands by the address a user's links to choose a password go to (models/login_address.cpp).
	void DefineLoginAddress(FAppDef& App);

	// The users whose contact one of these is, archived ones too: who is one is not for the rules of whoever asks to hide.
	FRecordset UsersWithContact(const FRecordset& Partners);
	// Refuses these records as a record rule would, unless whoever works here manages users or skips the checks.
	void RequireManager(const FRecordset& Refused);
	// Those of `Users` who have another contact than this one. Only who manages users ties somebody to another contact: a
	// user's address is where their links go, and another contact has another.
	FRecordset KeepUsersContacts(const FRecordset& Users, st_id Contact);
	// Ends the links to choose a password these users were sent.
	void EndLinksOf(const FRecordset& Users);

	// Users (under sudo) whose address is about to change: made before the change, it keeps them and their contacts to this
	// work, and settles after it which address their links to choose a password go to.
	class FAddressChange
	{
	public:
		// `NewContact`: the one they are tied to by the change, if any.
		explicit FAddressChange(const FRecordset& Users, const FRecordset& NewContact = {});
		// `Writer`: the environment of whoever made the change.
		void Settle(const st_env* Writer) const;

	private:
		struct FWas
		{
			std::string Shown{}, LinksTo{};
		};
		FRecordset Users;
		std::map<st_id, FWas> Were{};
	};

	// What a language calls a country; its two letters where it has no word for it (models/res_country.cpp).
	std::string CountryIn(const std::string& Lang, std::string_view Code);
} // namespace Strata::Core
