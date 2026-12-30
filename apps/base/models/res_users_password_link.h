// The links that let somebody choose a password: an invitation for someone new, or a new password for someone who forgot theirs.
#pragma once

#include <base/models/res_users.h>

namespace Strata
{

	// A link works once and for a day (the owner, 2026-12-15). Only the SHA-256 of its key is kept, so a copy of the
	// table lets nobody in. A user has one at a time: a new one takes the place of the last once it reached them (721). No role reads them; the
	// host does (src/login/PasswordLinks.cpp).
	struct FResUsersPasswordLink : TModel<FResUsersPasswordLink>
	{
		STRATA_MODEL_CLASS(FResUsersPasswordLink)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.password_link";
		static constexpr auto _description = "Password Link";
		static constexpr auto _order = "id";

		TMany2one<FResUsers> UserId = Many2one("user_id", "res.users").Required().Index().OnDelete(Cascade);
		FChar KeyHash = Char("key_hash").Required().Copy(false).Secret();
		// "invite": the person has never had a password; "reset": they forgot it.
		FSelection Kind = Selection("kind", {{"invite", "Invitation"}, {"reset", "Forgotten password"}}).Required();
		// Where its letter went; none when it was handed over. One that went to an address the user has no more opens nothing:
		// somebody else may read there.
		FChar Email = Char("email").Copy(false).Secret();
		FDatetime Expires = Datetime("expires").Required().Index();

		FConstraint KeyHashUnique = Unique("key_hash_uniq", {"key_hash"}, "A password link is given once.");
	};

} // namespace Strata
