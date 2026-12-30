// A new notice to the operator (ir.notice) is told: in the bell of everyone who holds Settings, by email to those of them who
// asked for that, and in a letter to the address chosen for notices on the Settings screen.
#pragma once
#include "MailOut.h"
#include <base/models/ir_notice.h>

#include <format>
#include <set>

#define LOCTEXT_NAMESPACE "Mail"

struct FMailNotice : Strata::TModel<FMailNotice>
{
	STRATA_MODEL_CLASS(FMailNotice)
	static constexpr auto _name = "ir.notice";
	static constexpr auto _inherit = "ir.notice, mail.thread";

	STRATA_METHOD("_tell_operator", TellOperator)
	void TellOperator_Implementation(Strata::FSuper Super)
	{
		Super(); // untested (left out): the base tells nobody
		const Strata::FEnv Root = Env().Sudo();
		std::set<st_id> Holders;
		for (const st_id Person : Strata::Base::HoldersOf(Root, "base.group_system").Ids())
		{
			Holders.insert(Person);
		}
		const std::string Address(Mail::Trimmed(Root.Setting("notice_address").AsStr()));
		const Mail::FSender Sender = Mail::CompanySender(Root.Company());
		for (const Strata::FRecordset& Notice : *this)
		{
			const std::string Said(Notice.Get("name").AsStr());
			const Strata::FRecordset Message = Strata::Cast<FMailThread>(Notice.Sudo()).AddMessage({{"kind", Mail::Note}, {"body", Root.Hold(Said)}});
			Mail::PutInInboxes(Notice.Sudo(), Holders, "notice", Message.Id());
			if (Mail::Wire::IsAddress(Address) && !Sender.Address.empty())
			{
				const std::string Title = LOCTEXT("NoticeTitle", "A notice about the server").ToString();
				const std::string Below = LOCTEXT("NoticeBelow", "Every notice is on the Settings screen, under Notices.").ToString();
				Strata::Cast<FMailMail>(Root["mail.mail"]).Queue(Notice, Message.Id(), Sender, {{.Name = "", .Address = Address, .Partner = 0, .User = 0}}, {.Kind = "automatic", .Reason = "", .Subject = Title, .Body = std::format("{}\n\n{}", Said, Below), .Page = Mail::PageOf(Said, Below)});
			}
		}
	}
};

#undef LOCTEXT_NAMESPACE
