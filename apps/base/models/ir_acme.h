// Certificates by themselves (ACME): the account at the certificate authority, and the answers to its challenges, kept in
// the database so that every server of it answers the same, whichever one the authority reaches.
#pragma once

#include <Strata/Model.h>

namespace Strata
{
	// Strata's own: only the server writes and reads these (src/server/AcmeRenewal.cpp), and nobody from outside, not even
	// an administrator. One record for each authority asked.
	struct FIrAcmeAccount : TModel<FIrAcmeAccount>
	{
		STRATA_MODEL_CLASS(FIrAcmeAccount)
		static constexpr auto _name = "ir.acme.account";
		static constexpr auto _description = "Certificate Authority Account";
		static constexpr auto _rec_name = "directory";
		static constexpr bool _by_code = true;
		FChar Directory = Char("directory").String("Directory").Required();
		FChar Address = Char("address").String("Account"); // at the authority, once it has one
		Strata::FText SealedKey = Text("sealed_key").Required().Copy(false).Secret();
		FDatetime AskingUntil = Datetime("asking_until").String("Asked by a server until"); // one server of several asks at a time
		FChar LastProblem = Char("last_problem").String("What went wrong the last time");
		FInteger Failures = Integer("failures").String("Failures in a row"); // the wait after one doubles with each
	};

	// What the authority is shown at /.well-known/acme-challenge/<token> while it checks: nothing secret, and gone again
	// once it has checked.
	struct FIrAcmeChallenge : TModel<FIrAcmeChallenge>
	{
		STRATA_MODEL_CLASS(FIrAcmeChallenge)
		static constexpr auto _name = "ir.acme.challenge";
		static constexpr auto _description = "Certificate Authority Challenge";
		static constexpr auto _rec_name = "token";
		static constexpr bool _by_code = true;
		FChar Token = Char("token").Required().Index();
		FChar Answer = Char("answer").Required();
		FDatetime Until = Datetime("until").Required();
	};
} // namespace Strata
