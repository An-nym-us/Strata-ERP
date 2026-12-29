// What the fuzz targets of mail share: a pretend mailbox and the record that reads it, a pretend mail server and the record
// that sends through it; one of each per target, so that what one target's inputs do does not reach another's.
#pragma once

#include "Fuzz.h"

#include <Strata/Base.h>
#include <base/models/ir_config_parameter.h>

#include "Strata/Sdk.h"
#include "worlds/PretendMail.h"

namespace Strata::Fuzz
{
	inline constexpr TMethod<void()> FetchLetters{"_cron_fetch"};
	inline constexpr TMethod<void()> SendDue{"_cron_send"};

	// The help desk and the mail app beneath it, which the harness's own apps do not need.
	inline void InstallHelpdesk()
	{
		std::string ErrorText;
		if (!Host::Install({"helpdesk"}, ErrorText))
		{
			Found("the help desk could not be installed: " + ErrorText);
		}
	}

	struct FPretendMailbox
	{
		Pretend::FMailbox Box{};
		st_id Server = 0;

		// The help desk installed, and a mailbox called `Name` read from where it stands now.
		explicit FPretendMailbox(const std::string& Name)
		{
			Box.User = "house";
			Box.Password = "house password";
			KeepFiles(); // a letter's files are kept with it
			InstallHelpdesk();
			const FScope Scope;
			const FEnv Env = Scope.Env();
			Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("mail.listen_seconds", "0");
			Server = Base::Create(Env["fetchmail.server"], Env.Vals({{"name", Env.Hold(Name)}, {"email", "answers@house.example"}, {"server", "127.0.0.1"}, {"port", Strata::NumberAs<int64_t>(Box.Port())}, {"certificate", std::string_view(Box.Certificate())}, {"user", "house"}, {"password", "house password"}})).Id();
			Env.Commit();
			Fetch(Env);
		}
		FPretendMailbox(const FPretendMailbox&) = delete;
		FPretendMailbox& operator=(const FPretendMailbox&) = delete;
		FPretendMailbox(FPretendMailbox&&) = delete;
		FPretendMailbox& operator=(FPretendMailbox&&) = delete;
		~FPretendMailbox() = default;

		// Fetches what came, as the mail app does every minute, and keeps it.
		void Fetch(const FEnv& Env) const
		{
			FetchLetters(Env.Sudo()["fetchmail.server"].Browse({Server}));
			Env.Commit();
		}
	};

	// A mail server letters from `From` go out through, and a help desk ticket they are about.
	struct FPretendPostOffice
	{
		Pretend::FPostOffice Office{};
		st_id Server = 0, Ticket = 0;
		std::string From;

		explicit FPretendPostOffice(std::string InFrom)
			: From(std::move(InFrom))
		{
			Office.User = "house";
			Office.Password = "house password";
			InstallHelpdesk();
			const FScope Scope;
			const FEnv Env = Scope.Env();
			Env.SetSetting("mail_from", "mail@house.example");
			Ticket = Base::Create(Env["helpdesk.ticket"], Env.Vals({{"name", "The printer"}})).Id();
			Server = Base::Create(Env["ir.mail_server"], Env.Vals({{"name", Env.Hold(From)}, {"from_filter", Env.Hold(From)}, {"smtp_host", std::string_view(Office.Address())}, {"smtp_port", Strata::NumberAs<int64_t>(Office.Port())}, {"smtp_certificate", std::string_view(Office.Certificate())}, {"smtp_user", "house"}, {"smtp_pass", "house password"}})).Id();
			Env.Commit();
		}
		FPretendPostOffice(const FPretendPostOffice&) = delete;
		FPretendPostOffice& operator=(const FPretendPostOffice&) = delete;
		FPretendPostOffice(FPretendPostOffice&&) = delete;
		FPretendPostOffice& operator=(FPretendPostOffice&&) = delete;
		~FPretendPostOffice() = default;

		// Sends a letter due now, with what is due, and asks that it ends sent, or not sent or to be tried later with
		// what was wrong written on it; never as if the server had stopped. The letter is gone after.
		void SendOne(const FEnv& Env) const
		{
			FRecordset Letter;
			try
			{
				Letter = Base::Create(Env.Sudo()["mail.mail"], Env.Vals({{"kind", "customer"}, {"res_model", "helpdesk.ticket"}, {"res_id", int64_t{Ticket}}, {"message_ref", "<fuzz@house.example>"}, {"email_from", Env.Hold(From)}, {"email_to", "bob@customer.example"}, {"subject", "Hello"}, {"body", "Hello Bob"}, {"send_at", FValue(Now())}}));
				Env.Commit();
			}
			catch (const FError& Problem)
			{ // a fault of the target's, not a refusal of the input's
				Found(std::string("the letter could not be made: ") + Problem.what());
			}
			SendDue(Env.Sudo()["mail.mail"]);
			Env.Commit();
			const std::string State(Letter.Get("state").AsStr());
			const std::string Why(Letter.Get("failure_reason").AsStr());
			if (State != "sent" && (Why.empty() || Strata::HasPart(Why, "the server stopped")))
			{
				Found("a letter has no outcome: " + State + " " + Why);
			}
			Base::Unlink(Letter);
			Env.Commit();
		}
	};
} // namespace Strata::Fuzz
