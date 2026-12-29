// Fuzz target: a letter as a stranger sends it, from the mailbox to where it belongs (314). The input is put into a pretend
// mailbox as it is; the mail app fetches it over IMAP as it does every minute, reads it, and places it: a new help desk
// ticket by the team's address, an answer on the record it answers, or the tray. Whatever the letter is, one thing is kept
// of it (mail.received), once per Message-ID: no letter is lost or taken twice, and none ends in a fault of the server's. Slower than the
// other targets: each input is an encrypted connection.
#include "FuzzMail.h"
#include "Strata/Base.h"
#include "fuzz/Fuzz.h"
#include "mail/wire/Mime.h"
#include "worlds/OfTest.h"

#include <cstdint>
#include <string>

using namespace Strata;

namespace
{
	// The mailbox, and the help desk team whose address makes tickets.
	struct FLetters : Fuzz::FPretendMailbox
	{
		FLetters() noexcept(false)
			: FPretendMailbox("Letters")
		{
			const Fuzz::FScope Scope;
			Base::Write(Scope.Env().Ref("helpdesk.helpdesk_team1"), Scope.Env().Vals({{"alias_name", "help@house.example"}}));
			Scope.Env().Commit();
		}
		FLetters(const FLetters&) = delete;
		FLetters& operator=(const FLetters&) = delete;
		FLetters(FLetters&&) = delete;
		FLetters& operator=(FLetters&&) = delete;
		~FLetters() = default;
	};
	constinit TOfTest<FLetters> GLetters;

	uint32_t HowManyKept(const FEnv& Env)
	{
		return Base::Search(Env.Sudo()["mail.received"], FDomain()).Num();
	}

	// How many times the letter is to be kept: none when it is empty (deleted before it was fetched), or when a letter of
	// its Message-ID came already or went out from here; once otherwise.
	uint32_t ToKeep(const FEnv& Env, std::string_view Input)
	{
		const std::string Id = Mail::Wire::Parse(Input).MessageId;
		const FDomain Same{{.Field = "message_ref", .OperatorCode = ST_EQ, .Value = Env.Hold(Id)}};
		const bool bKnown = !Id.empty() && (Base::SearchCount(Env.Sudo()["mail.received"], Same) > 0 || Base::SearchCount(Env.Sudo()["mail.mail"], Same) > 0);
		return Input.empty() || bKnown ? 0 : 1;
	}
} // namespace

STRATA_FUZZ_TARGET(Mailbox)
{
	Fuzz::FPretendMailbox& Here = *GLetters;
	const Fuzz::FScope Scope;
	const FEnv Env = Scope.Env();
	const uint32_t Before = HowManyKept(Env);
	const uint32_t Expected = ToKeep(Env, Input);
	Here.Box.Put(std::string(Input));
	Here.Fetch(Env);
	const uint32_t After = HowManyKept(Env);
	if (After != Before + Expected)
	{
		Fuzz::Found("a letter was kept " + std::to_string(After - Before) + " times");
	}
}
