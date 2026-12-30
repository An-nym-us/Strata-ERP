// A user's second step at login.
#pragma once

#include <base/models/res_users.h>

namespace Strata
{

	// A user's second step at login (Odoo's totp_secret and its wizard): the secret their phone makes
	// codes from, and the codes to write down. No role changes it; src/login/TwoFactor.cpp alone works with it.
	struct FResUsersTwofactor : TModel<FResUsersTwofactor>
	{
		STRATA_MODEL_CLASS(FResUsersTwofactor)
		static constexpr bool _by_code = true; // made, changed and ended by the login code alone (src/login)
		static constexpr auto _name = "res.users.twofactor";
		static constexpr auto _description = "Two-Factor Login";
		static constexpr auto _order = "id";

		TMany2one<FResUsers> UserId = Many2one("user_id", "res.users").Required().Index().OnDelete(Cascade);
		// In base32, as the phone is given it, sealed with the server's key (src/basics/Secrets.h): whoever reads the database
		// makes no codes from it. Empty: not switched on.
		FChar Secret = Char("secret").Copy(false).Secret();
		// Being set up, sealed too: it becomes the secret once a code made from it was typed.
		FChar WaitingSecret = Char("waiting_secret").Copy(false).Secret();
		// When that began, and the wrong codes typed since: it lapses, so that nobody else finishes what was left lying.
		FDatetime WaitingSince = Datetime("waiting_since");
		FInteger WaitingWrong = Integer("waiting_wrong").Default(0);
		// The half minute the last code taken was made for: none is taken twice.
		FInteger LastStep = Integer("last_step").Default(0);
		// Wrong codes since the last right one, and when the last of them came.
		FInteger WrongCodes = Integer("wrong_codes").Default(0);
		FDatetime WrongAt = Datetime("wrong_at");
		// SHA-256 of each code written down that was not used yet.
		FJson BackupCodes = Json("backup_codes").Secret();

		FConstraint UserUnique = Unique("user_uniq", {"user_id"}, "Two-factor login was just changed somewhere else. Try again.");
	};

} // namespace Strata
