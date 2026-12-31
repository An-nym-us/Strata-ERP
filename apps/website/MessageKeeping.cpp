// Deleting messages that were kept long enough, and forgetting who sent them (MessageKeeping.h).
#include "MessageKeeping.h"
#include "Messages.h"
#include "Page.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"

#include <Strata/Base.h>

#include <algorithm>
#include <cstdint>
#include <string_view>

using namespace Strata;

namespace
{
	constexpr double SenderKeptDays = 2;
	constexpr uint32_t AtOnce = 500; // messages in one turn: others can work between two of them
	constexpr int MostTurns = 200;   // in one run; the next one takes the rest

	FRecordset TheWebsite(const FEnv& Env)
	{
		return Base::Search(Env["website"], FDomain().OrderBy("id").Limit(1));
	}

	// The same day so many months ago. One the month may not have is taken as its 28th: some messages stay three days longer.
	FDatetimeValue MonthsAgo(int Months)
	{
		const FDateValue Today = FDateValue::Today();
		const int Month = (Today.Year() * 12) + Today.Month() - 1 - Months;
		return FDatetimeValue::Of(Month / 12, (Month % 12) + 1, std::min(Today.Day(), 28));
	}
} // namespace

std::string_view FWebsiteMessageKeeping::DefaultKeepMessages_Implementation()
{
	return TheWebsite(Env()).Get("keep_messages").AsStr();
}

bool FWebsiteMessageKeeping::KeepSoLong_Implementation()
{
	EnsureOne();
	Website::RequireEditorRole(Env());
	return Base::Write(TheWebsite(Env()), Env().Vals({{"keep_messages", Get("keep_messages")}}));
}

// review: it deletes for good, and nobody is asked. Only what somebody marked as done, and what nobody changed since; a contact made
// from a message is a record of its own and stays.
void FWebsiteMessage::DeleteOld_Implementation()
{
	const FEnv Root = Env().Sudo();
	int Months = 0;
	if (!ReadNumber(TheWebsite(Root).Get("keep_messages").AsStr(), Months).bWholeText || Months <= 0) // "never"
	{
		return;
	}
	const FDatetimeValue Before = MonthsAgo(Months);
	const FDomain Old{{.Field = "is_done", .OperatorCode = ST_EQ, .Value = true}, {.Field = "write_date", .OperatorCode = ST_LT, .Value = Before}};
	for (int Turn = 0; Turn < MostTurns; ++Turn)
	{
		const FRecordset Found = Base::Search(Root["website.message"], FDomain(Old).OrderBy("id").Limit(AtOnce));
		if (Found.IsEmpty())
		{
			return;
		}
		Found.LockForChange();
		// untested (without the second look): somebody would have to open one again in the same instant
		Base::Unlink(Base::Search(Root["website.message"], Old && FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Found)}}));
		Env().Commit(); // these are let go of before the next
	}
}

void FWebsiteMessage::ForgetSenders_Implementation()
{
	const FRecordset Messages = Env().Sudo()["website.message"];
	const FDomain Known{{.Field = "sender", .OperatorCode = ST_NE, .Value = FValue()}, {.Field = "create_date", .OperatorCode = ST_LT, .Value = Now().AddDays(-SenderKeptDays)}};
	for (int Turn = 0; Turn < MostTurns; ++Turn)
	{
		const FRecordset Found = Base::Search(Messages, FDomain(Known).Limit(AtOnce));
		if (Found.IsEmpty())
		{
			return;
		}
		Base::Write(Found, Env().Vals({{"sender", FValue()}}));
		Env().Commit();
	}
}
