// Strata: API keys: what a program sends in place of a login, for the user who made it.
#pragma once
#include "login/Auth.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core::Auth
{
	// The user of an API key. A key that is revoked, expired, an archived user's, or of a user
	// who must change their password is no one's.
	FWho ByKey(std::string_view Key);

	struct FKey
	{
		EResult Result = EResult::Wrong;
		st_id Id = 0;
		std::string Key{}; // shown once; only its hash is kept
		std::string Name{};
		int64_t Created = 0, Expires = 0; // microseconds since 1970; 0: none
	};
	// Makes an API key for a user, who gives their password again. Expires: microseconds since
	// 1970, 0 for a key that does not expire.
	FKey NewKey(const FAsker& By, std::string_view Password, std::string_view Name, int64_t Expires);
	// A user's keys, without the keys.
	std::vector<FKey> Keys(st_id Uid);
	// Deletes a key: the user's own, or with bAny that of a user they may change. False when there is no such key for them.
	bool RevokeKey(st_id Uid, st_id KeyId, bool bAny);
} // namespace Strata::Core::Auth
