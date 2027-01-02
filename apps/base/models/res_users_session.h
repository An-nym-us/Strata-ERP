// The logins people have open, and the browsers that logged in before.
#pragma once

#include <base/models/res_users_passkey.h>

namespace Strata
{

	// The sessions people are logged in with (Strata's own: Odoo keeps them in
	// files). Only the SHA-256 of a session's token is kept, so a copy of the
	// table logs no one in. A "device" row marks a browser that logged in before.
	struct FResUsersSession : TModel<FResUsersSession>
	{
		STRATA_MODEL_CLASS(FResUsersSession)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.session";
		static constexpr auto _description = "User Session";
		static constexpr auto _order = "id";

		TMany2one<FResUsers> UserId = Many2one("user_id", "res.users").Required().Index().OnDelete(Cascade);
		// A login: the row of the browser it was made in, which is a stranger again when somebody ends the login.
		TMany2one<FResUsersSession> DeviceId = Many2one("device_id", "res.users.session").Index().OnDelete(SetNull);
		FChar TokenHash = Char("token_hash").Required().Copy(false).Secret();
		FSelection Kind = Selection("kind", {{"session", "Session"}, {"device", "Device"}}).Default("session").Required();
		FDatetime LastSeen = Datetime("last_seen");
		FDatetime Expires = Datetime("expires").Index();
		// Where it was logged in from, for the person to know it by: "Edge", "Windows" and the network address.
		FChar Browser = Char("browser");
		FChar System = Char("system");
		FChar Address = Char("address");
		// A device row: until when a login there is not asked for a second code.
		FDatetime TrustedUntil = Datetime("trusted_until");
		// A device row: the wrong codes of two-factor login typed there since the last login. It is known no longer after a few.
		FInteger WrongCodes = Integer("wrong_codes").Default(0);
		// The passkey that opened it, if one did: it is then held to have passed the second step, whatever the settings
		// ask, and ends when the passkey is taken away.
		TMany2one<FResUsersPasskey> PasskeyId = Many2one("passkey_id", "res.users.passkey").Index().OnDelete(SetNull);
		// The companies the user ticked to work in, the current one first: a list of ids. Kept
		// here, on the server, so that what a browser works in is not the browser's to say.
		FJson Companies = Json("companies");

		FConstraint TokenHashUnique = Unique("token_hash_uniq", {"token_hash"}, "A session token is given once.");
	};

} // namespace Strata
