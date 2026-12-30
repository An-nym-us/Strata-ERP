// Fuzz target: a password's hash as it is kept (CheckPassword, CryptoPasswords.cpp; 314), as it could be found in a
// database that was changed by hand or brought in. Whatever is kept, the check says yes or no, and only the very hash
// of that password says yes.
#include "Fuzz.h"

#include "Strata/Sdk.h"
#include "basics/Crypto.h"

STRATA_FUZZ_TARGET(PasswordHash)
{
	bool bReplace = false;
	const bool bMatches = Strata::Core::Crypto::CheckPassword("correct horse", Input, bReplace); // refused: a kept text that is no hash, or one too costly to check
	Strata::Fuzz::Expect(!bMatches || Strata::HasPart(Input, '$'), "a password matched a kept text that is no hash");
}
