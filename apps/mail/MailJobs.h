// A background job that failed for good is something to do for whoever holds Settings: it stands in their list of
// activities until it runs again or somebody puts it aside.
#pragma once
#include "Mail.h"
#include <base/models/ir_job.h>

#include <algorithm>
#include <vector>

#define LOCTEXT_NAMESPACE "Mail"

struct FMailJob : Strata::TModel<FMailJob>
{
	STRATA_MODEL_CLASS(FMailJob)
	static constexpr auto _name = "ir.job";
	static constexpr auto _inherit = "ir.job, mail.activity.mixin";

	STRATA_METHOD("_tell_failed", TellFailed)
	void TellFailed_Implementation(Strata::FSuper Super)
	{
		Super();
		for (const Strata::FRecordset& Job : *this)
		{
			for (const Strata::FRecordset&& Person : Strata::Base::HoldersOf(Env(), "base.group_system"))
			{
				Strata::Base::Create(Env()["ir.job.activity"], Env().Vals({{"res_id", Strata::FValue::Ref(Job.Id())}, {"user_id", Strata::FValue::Ref(Person.Id())}, {"summary", LOCTEXT("JobFailed", "A background job failed").ToString()}}));
			}
		}
	}
	STRATA_METHOD("_tell_settled", TellSettled)
	void TellSettled_Implementation(Strata::FSuper Super)
	{
		Super();
		Strata::Base::Unlink(Sudo().Mapped("activity_ids"));
	}
	// The letters that waited in the database this one was made of do not go out from here as well.
	STRATA_METHOD("_settle_copy", SettleCopy)
	void SettleCopy_Implementation(Strata::FSuper Super); // MailOut.cpp
};

#undef LOCTEXT_NAMESPACE
