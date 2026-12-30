// The passkeys users log in with.
#pragma once

#include <base/models/res_users.h>

namespace Strata
{

	// A passkey of a user (Odoo's auth.passkey.key): the public half of a key their device keeps. No role changes it;
	// src/login/Passkeys.cpp alone works with it.
	struct FResUsersPasskey : TModel<FResUsersPasskey>
	{
		STRATA_MODEL_CLASS(FResUsersPasskey)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.passkey";
		static constexpr auto _description = "Passkey";
		static constexpr auto _order = "id";

		FChar Name = Char("name").Required();
		TMany2one<FResUsers> UserId = Many2one("user_id", "res.users").Required().Index().OnDelete(Cascade);
		// Both in base64 as URLs take it. The id is the device's name for the key.
		FChar CredentialId = Char("credential_id").Required().Copy(false).Secret();
		FChar PublicKey = Char("public_key").Required().Copy(false).Secret();
		// The server name it was made for: it works under no other.
		FChar Host = Char("host").String("Server name").Required();
		// How often the device says it was used; 0 for one that does not count.
		FInteger SignCount = Integer("sign_count").Default(0);
		FDatetime LastUsed = Datetime("last_used");

		FConstraint CredentialUnique = Unique("credential_uniq", {"credential_id"}, "This passkey is already known.");
	};

	// The questions passkeys answered, until they are over: each is good once, whichever server of the database it is
	// answered at. Nothing is kept of a question before it is answered. No role reads it; src/login/Passkeys.cpp alone does.
	struct FResUsersPasskeyAnswered : TModel<FResUsersPasskeyAnswered>
	{
		STRATA_MODEL_CLASS(FResUsersPasskeyAnswered)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.passkey.answered";
		static constexpr auto _description = "Passkey Question Answered";
		static constexpr auto _order = "id";

		FChar Question = Char("question").Required().Copy(false).Secret();
		FInteger Ends = Integer("ends").Required().Index().Help("The second it is over, since 1970.");

		FConstraint QuestionUnique = Unique("question_uniq", {"question"}, "This question was answered already.");
	};

} // namespace Strata
