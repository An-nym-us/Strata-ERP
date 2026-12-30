// Counting the tries to connect a mailbox with a password, so that nobody guesses one here (557). See MailServer.h.
#include "MailServer.h"
#include "Strata/Base.h"
#include "mail/Mail.h"

#include <algorithm>
#include <cstdint>
#include <string>

using namespace Strata;

namespace
{

	// After this many refused tries, the next has to wait for a time that doubles with each, up to LongestWait: a person at
	// one login, and at all logins together, for a colleague's password is guessed at one after the other too.
	constexpr int64_t FreeAtLogin = 5, FreeInAll = 20;
	constexpr int64_t FirstWait = 30, LongestWait = 3600; // seconds
	constexpr double ForgottenAfter = 86400.0;            // seconds without a refused try

	FRecordset RowOf(const FEnv& Root, const std::string& Who)
	{
		return Base::Search(Root["mail.mailbox.attempt"], FDomain{{.Field = "who", .OperatorCode = ST_EQ, .Value = Who}});
	}

	// The tries a row holds that are not forgotten.
	int64_t TriesIn(const FRecordset& Row, FDatetimeValue Moment)
	{
		return Row.IsEmpty() || Row.Get("refused_until").AsDatetime() < Moment.AddSeconds(-ForgottenAfter) ? 0 : Row.Get("failures").AsInt();
	}

	double SecondsLeft(const FRecordset& Row, FDatetimeValue Moment)
	{
		return Row.IsEmpty() ? 0.0 : Row.Get("refused_until").AsDatetime() - Moment;
	}

	// Writes how many tries there are now, and until when the next is refused for that.
	void Keep(const FEnv& Root, const FRecordset& Row, const std::string& Who, int64_t Tries, int64_t Free, FDatetimeValue Moment)
	{
		// untested (another 16): any number that keeps a very long row of tries from shifting too far
		const int64_t Wait = Tries < Free ? 0 : std::min(FirstWait * NumberAs<int64_t>(uint64_t{1} << NumberAs<unsigned>(std::min<int64_t>(Tries - Free, 16))), LongestWait);
		const FVals Kept = Root.Vals({{"who", Who}, {"failures", std::max<int64_t>(Tries, 0)}, {"refused_until", Moment.AddSeconds(static_cast<double>(Wait))}});
		if (Row.IsEmpty())
		{
			Base::Create(Root["mail.mailbox.attempt"], Kept);
		}
		else
		{
			Base::Write(Row, Kept);
		}
	}

} // namespace

// review: a try is counted before the server is asked and taken back after, never the other way round: guesses sent all at
// once are then as many as guesses sent one by one
std::string FMailMailboxAttempt::Count_Implementation(std::string_view What)
{
	// not fuzzed: written by the mail server's own code (MailServer.h)
	const Mail::FDocument Said = Mail::FDocument::parse(What);
	const FEnv Root = Env().Sudo();
	const std::string Person = "user " + std::to_string(Said.at("user").get<int64_t>());
	const std::string Now = Said.at("now").get<std::string>();
	const std::string AtLogin = Person + " server " + std::to_string(Said.at("server").get<int64_t>()) + " login " + Said.at("login").get<std::string>();
	Root.LockKey("mail.mailbox.attempt " + Person); // untested: only two tries of one person in the same instant need it
	const FRecordset Login = RowOf(Root, AtLogin);
	const FRecordset All = RowOf(Root, Person);
	const FDatetimeValue Moment = Strata::Now();
	if (const double Left = std::max(SecondsLeft(Login, Moment), SecondsLeft(All, Moment)); Now == Mail::TryBegins && Left > 0)
	{
		return std::to_string(NumberCutTo<int64_t>(Left / 60) + 1);
	}
	const int64_t Change = Now == Mail::TryBegins ? 1 : -1;
	Keep(Root, All, Person, TriesIn(All, Moment) + Change, FreeInAll, Moment); // their others stay: they may have been at other people's mailboxes
	if (Now == Mail::TryWasLetIn)
	{
		Base::Unlink(Login);
	}
	else
	{
		Keep(Root, Login, AtLogin, TriesIn(Login, Moment) + Change, FreeAtLogin, Moment);
	}
	return {};
}

void FMailMailboxAttempt::Forget() const
{
	Base::Unlink(Base::Search(*this, FDomain{{.Field = "refused_until", .OperatorCode = ST_LT, .Value = Now().AddSeconds(-ForgottenAfter)}}.Limit(1000)));
}
