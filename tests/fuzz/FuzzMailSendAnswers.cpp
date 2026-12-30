// Fuzz target: what a mail server answers when a letter is sent (314). The input's first line is how a command begins
// ("EHLO", "AUTH", "MAIL FROM", "RCPT TO", "DATA", "." for the end of the letter); the rest is what the pretend mail server
// says to it in place of its own answer. A letter waits to go out, and the mail app sends what is due. Whatever the server
// says, the letter ends sent, or not sent or to be tried later with what went wrong written on it, never in a fault, and
// never waits longer than the mail_patience setting, which is a few seconds here.
#include "FuzzMail.h"
#include "Strata/Sdk.h"
#include "fuzz/Fuzz.h"
#include "worlds/OfTest.h"

#include <cstddef>
#include <cstdint>

using namespace Strata;

namespace
{
	struct FOffice : Fuzz::FPretendPostOffice
	{
		FOffice() noexcept(false)
			: FPretendPostOffice("mail@house.example")
		{
		}
		FOffice(const FOffice&) = delete;
		FOffice& operator=(const FOffice&) = delete;
		FOffice(FOffice&&) = delete;
		FOffice& operator=(FOffice&&) = delete;
		~FOffice() = default;
	};
	constinit TOfTest<FOffice> GOffice;
} // namespace

STRATA_FUZZ_TARGET(MailSendAnswers)
{
	Fuzz::FPretendPostOffice& Here = *GOffice;
	const size_t End = Input.find('\n');
	if (End == std::string_view::npos || End == 0)
	{
		return;
	}
	const Fuzz::FScope Scope;
	const FEnv Env = Scope.Env();
	Env.SetSetting("mail_patience", int64_t{3}); // what never ends is not waited for longer
	Here.Office.Says = {{std::string(Input.substr(0, End)), std::string(Input.substr(End + 1))}};
	Here.SendOne(Env);
	Here.Office.Says.clear();
	Env.SetSetting("mail_patience", int64_t{30});
	Env.Commit();
}
