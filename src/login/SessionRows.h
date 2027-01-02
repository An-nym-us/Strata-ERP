// Strata: what is kept of the places people are logged in at (res.users.session), for the files that let somebody in or
// shut them out: the logins, and the browsers somebody logged in with before.
#pragma once
#include "records/Environment.h"

#include <Strata/Sdk.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace Strata::Core::Auth
{
	// The browser a login comes from, when somebody logged in there before.
	struct FKnownBrowser
	{
		st_id Id = 0, Uid = 0;
		int64_t TrustedUntil = 0; // microseconds since 1970: a login there is not asked for a code before that
	};
	// The browser of a device token, when it is known still; else none. Read in `System`, or in an environment of its own.
	FKnownBrowser KnownBrowser(const Strata::FEnv& System, std::string_view Device);
	FKnownBrowser KnownBrowser(std::string_view Device);
	// The same, when it is this user who logged in there before: whom a name is close to is not enough.
	FKnownBrowser KnownBrowserOf(const Strata::FEnv& System, std::string_view Device, st_id Uid);
	FKnownBrowser KnownBrowserOf(std::string_view Device, st_id Uid);

	// Where a login was made, as its owner knows it: "Edge", "Windows" and the network address.
	struct FWhere
	{
		std::string Browser, System, Address;
	};
	// The names a browser's description (User-Agent) gives, and the address.
	FWhere WhereFrom(std::string_view Agent, std::string_view Address);

	// What a login is opened with.
	struct FNewLogin
	{
		int64_t Seconds = 0;           // how long it lasts unused (LifeOf)
		st_id Device = 0, Passkey = 0; // the browser's row it was made in, and the passkey that opened it; 0: none
		FWhere Where;
	};
	// A row added: the token it is known by from now on, and the row.
	struct FAddedRow
	{
		std::string Token;
		st_id Id = 0;
	};

	// The logins and the known browsers as an environment of the system's sees them. It has to outlive this.
	class FSessionRows
	{
	public:
		explicit FSessionRows(const Strata::FEnv& InSystem) noexcept
			: System(InSystem)
		{
		}
		FSessionRows(const FSessionRows&) = delete;
		FSessionRows& operator=(const FSessionRows&) = delete;
		FSessionRows(FSessionRows&&) = delete;
		FSessionRows& operator=(FSessionRows&&) = delete;
		~FSessionRows() = default;
		// The row of a login's token, and of a browser's; empty when there is none.
		[[nodiscard]] FRecordset Login(std::string_view Token) const;
		[[nodiscard]] FRecordset Browser(std::string_view Device) const;
		// The same login, its user kept to this transaction before it is read (LockUser): somebody may be
		// logging in with it, or changing their password in it, at this moment.
		[[nodiscard]] FRecordset KeptLogin(std::string_view Token) const;
		// The login or browser of this number, kept in the same way.
		[[nodiscard]] FRecordset Kept(st_id Id) const;
		// The logins of a user that have not ended, the last used first.
		[[nodiscard]] FRecordset OpenOf(st_id Uid) const;
		// The browsers of theirs that are trusted to come back without a code.
		[[nodiscard]] FRecordset TrustedOf(st_id Uid) const;

		// Opens a login for a user, or keeps a browser of theirs as known, each in one statement. `TrustedUntil`: for a
		// browser let off the second step.
		[[nodiscard]] FAddedRow AddLogin(st_id Uid, const FNewLogin& What) const;
		[[nodiscard]] FAddedRow AddBrowser(st_id Uid, int64_t TrustedUntil, const FWhere& Where) const;
		// A wrong code was typed in this browser. After TwoFactor::FreeTries of them it is a stranger, held up by the lock every
		// stranger meets: a kept cookie of it is no way to go on trying (505).
		void CountWrongCode(st_id Browser) const;
		// How long a user's login lasts without being used, in seconds: what their roles say, else the settings, a day at the
		// least. Worked out in this transaction.
		[[nodiscard]] int64_t LifeOf(st_id Uid) const;

	private:
		FRecordset OfToken(std::string_view Token, const char* Kind) const;
		[[nodiscard]] FRecordset KeptWhere(const FDomain& Which) const;
		[[nodiscard]] FAddedRow Add(FVals Values, int64_t Seconds) const;
		const Strata::FEnv& System;
	};
} // namespace Strata::Core::Auth
