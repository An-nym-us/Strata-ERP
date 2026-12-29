// The mail app as a library Strata mounts: registers the models declared in Mail.h.
#include "MailIn.h"
#include "MailJobs.h"
#include "MailNotices.h"
#include "OutgoingRule.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "base/models/ir_secret.h"
#include "mail/Mail.h"
#include "mail/MailOut.h"
#include "mail/MailPermission.h"
#include "mail/MailServer.h"
#include "mail/MailTemplate.h"
#include "mail/MailWrite.h"
#include "mail/wire/Connection.h"

#include <cstddef>
#include <iostream>
#include <string>
#include <tuple>

using namespace Strata;

namespace
{
	// How many of the secrets kept for mail opened with the key that is here, and how many did not.
	struct FKeptSecrets
	{
		size_t Opened = 0, Shut = 0;
	};

	// Seals what `Kept` holds in `Field` again: version 1.1 seals for `Purpose` what was sealed for `Before` (499). One that
	// does not open is kept as it is, and the log names it; false then, and somebody has to give it again.
	// review: without the key, or with that of another server, nothing opens at all, and that is no reason to give anything
	// up: the upgrade is refused (here, and in SealPasswordsAnew)
	bool SealAnew(const FRecordset& Kept, const char* Field, const std::string& Before, const std::string& Purpose, FKeptSecrets& Secrets)
	{
		const std::string Sealed(Kept.Get(Field).AsStr());
		if (Sealed.empty())
		{
			return true;
		}
		if (!Base::HasSecretsKey(Kept.Env()))
		{
			throw FError("the passwords kept for mail have to be sealed anew, and the key they were sealed with is not here: nothing was changed. Give this command the folder with the server's secrets.key (--secrets <folder>, or secrets_dir in strata.conf)");
		}
		std::string_view Secret;
		try
		{
			Secret = Base::OpenSecret(Kept.Env(), Before, Sealed);
		}
		catch (const FError&)
		{
			std::cerr << "strata: what " << Kept.Model() << " " << Kept.Id() << " keeps in " << Field << " was sealed with another key or for another server, and does not open: it has to be given again\n";
			++Secrets.Shut;
			return false;
		}
		++Secrets.Opened;
		Base::Write(Kept, Kept.Env().Vals({{Field, Base::SealSecret(Kept.Env(), Purpose, Secret)}}));
		return true;
	}

	bool SealPasswordAnew(const FRecordset& Kept, const char* Sealed, const char* Login, const FRecordset& Server, const Mail::FServerFields& Fields, FKeptSecrets& Secrets)
	{
		const std::string Name(Kept.Get(Login).AsStr());
		return SealAnew(Kept, Sealed, "mail password of " + Name + " at " + std::string(Server.Get(Fields.Host).AsStr()), Mail::PasswordPurpose(Server, Fields, Name), Secrets);
	}

	// Whether mail may go to a server. One that is inside has to be named in the settings file from this version on (460): the log
	// is told, with the setting that allows it.
	bool MayBeReached(const FRecordset& Server, const Mail::FServerFields& Fields)
	{
		try
		{
			Network::AllowedAddressesOf(std::string(Server.Get(Fields.Host).AsStr()), NumberAs<int>(Server.Get(Fields.Port).AsInt()), Mail::RuleOfTheSettings(Server.Env()));
			return true;
		}
		catch (const Mail::Wire::FWireError&)
		{
			return false;
		}
	}

	// What a provider was given, and what it gave: sealed for its own certificate as well, where it has one.
	void SealProvidersAnew(const FEnv& Root, FKeptSecrets& Secrets)
	{
		for (const FRecordset&& Provider : Base::Search(Root["mail.provider"], FDomain()))
		{
			SealAnew(Provider, "sealed", "mail provider's secret at " + std::string(Provider.Get("token_url").AsStr()), Cast<FMailProvider>(Provider).Purpose(), Secrets);
		}
		for (const FRecordset&& Permission : Base::Search(Root["mail.permission"], FDomain()))
		{
			for (const char* const Which : {"access", "refresh", "verifier"})
			{
				const FMailPermission& Given = Cast<FMailPermission>(Permission);
				SealAnew(Permission, Which, Given.Purpose(Which, true), Given.Purpose(Which), Secrets);
			}
		}
	}

	void SealPasswordsAnew(const FEnv& Env)
	{
		const FEnv Root = Env.Sudo();
		FKeptSecrets Secrets;
		SealProvidersAnew(Root, Secrets);
		for (const auto& [Model, Sealed, Login, Fields] : {std::tuple{"ir.mail_server", "smtp_sealed", "smtp_user", &Mail::OutgoingFields}, std::tuple{"fetchmail.server", "sealed", "user", &FFetchServer::Fields}})
		{
			for (const FRecordset&& Server : Base::Search(Root[Model], FDomain().WithArchived()))
			{
				SealPasswordAnew(Server, Sealed, Login, Server, *Fields, Secrets);
				Cast<FMailPermission>(Server.Related("permission_id")).SendOnlyTo(Mail::ReachedAs(Server, *Fields));
				if (Server.Get("active").AsBool())
				{
					static_cast<void>(MayBeReached(Server, *Fields)); // for the line in the log
				}
			}
		}
		for (const FRecordset&& Mailbox : Base::Search(Root["mail.mailbox"], FDomain().WithArchived()))
		{
			const FRecordset Server = Mailbox.Related("server_id");
			Cast<FMailPermission>(Mailbox.Related("permission_id")).SendOnlyTo(Mail::ReachedAs(Server, Mail::OutgoingFields));
			if (!SealPasswordAnew(Mailbox, "sealed", "login", Server, Mail::OutgoingFields, Secrets))
			{ // whose it is reads this in their preferences
				Base::Write(Mailbox, Root.Vals({{"problem", Root.Hold(Mail::TypePasswordAgain().ToString())}}));
			}
		}
		if ((Secrets.Shut != 0U) && (Secrets.Opened == 0U))
		{
			throw FError("none of the passwords kept for mail opens with the key that is here, so it is not the one they were sealed with: nothing was changed. Give this command the folder with the server's own secrets.key (--secrets <folder>, or secrets_dir in strata.conf). If that file is lost for good, type one mail password again in the version before, and upgrade then");
		}
	}

} // namespace

STRATA_APP()
{
	App.Migrate("1.1", [](FEnv Env)
	{ SealPasswordsAnew(Env); });
	App.Register<FMailMessage, FMailActivityType, FMailActivity, FMailThread, FMailActivityMixin, FMailNotification, FMailJob, FMailNotice, FMailProvider, FMailPermission, FIrMailServer, FMailMailbox, FMailMailboxAttempt, FMailMail, FMailTemplate, FMailTemplateOther, FMailSettings, FMailUserSettings, FMailUsers, FMailMessageOut, FMailThreadOut, FFetchServer, FMailAliasMixin, FMailAlias, FMailReceived, FMailThreadIn>();
}
