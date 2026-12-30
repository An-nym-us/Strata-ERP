// Signing in at Google, Microsoft or another provider instead of giving Strata a password: the provider (mail.provider),
// and the permission it gave for one mailbox (mail.permission), which can be withdrawn there at any time. The person goes to
// the provider's own page and comes back with a word that only the one who left can use, once (MailPermission.cpp).
#pragma once
#include "Mail.h"
#include <base/models/ir_outgoing.h>
#include <base/models/ir_secret.h>

#include <mail/wire/Smtp.h>
#include <mail/wire/Web.h>

#include <functional>
#include <initializer_list>
#include <string>

#define LOCTEXT_NAMESPACE "Mail"

namespace Mail
{
	// What a person is sent to another page with: the client goes to that address (sign-in.js), once the person has said yes
	// to `Question`, if there is one.
	inline std::string GoTo(const std::string& Address, const std::string& Question)
	{
		return FDocument{{"type", "ir.actions.act_url"}, {"url", Address}, {"target", "self"}, {"question", Question}}.dump();
	}

	// Where this server may connect when a record names the address: what its settings file says, asked of the host each
	// time. No record and no setting of the database has a say in it (ROADMAP 460).
	inline Strata::Network::FOutgoingRule RuleOfTheSettings(const Strata::FEnv& Env)
	{
		return Strata::Network::ReadOutgoingRule(Strata::Base::OutgoingRule(Env));
	}
} // namespace Mail

struct FMailProvider : Strata::TModel<FMailProvider>
{
	STRATA_MODEL_CLASS(FMailProvider)
	static constexpr auto _name = "mail.provider";
	static constexpr auto _description = "Mail Provider";
	static constexpr auto _order = "name";

	Strata::FChar Name = Char("name").Required();
	Strata::FChar ClientId = Char("client_id").String("Client ID").Help("The name this Strata has with the provider. You get it when you register Strata there.");
	Strata::FChar ClientSecret = Char("client_secret").String("Client secret").Compute("_compute_nothing").Inverse("_seal_secret").Depends({"client_id"}).Help("Kept sealed, and never shown.");
	Strata::FText Sealed = Text("sealed").Copy(false).Secret();
	Strata::FBoolean HasSecret = Boolean("has_secret").String("Secret kept").Compute("_compute_has_secret").Depends({"sealed", "token_url", "certificate"});
	Strata::FChar Redirect = Char("redirect").String("Redirect address").Compute("_compute_redirect").Help("Give the provider exactly this address when you register Strata there.");
	Strata::FText Steps = Text("steps").String("How to register Strata there").Readonly();
	Strata::FChar AuthorizeUrl = Char("authorize_url").String("Sign-in page").Required();
	Strata::FChar TokenUrl = Char("token_url").String("Address for permissions").Required();
	Strata::FChar Scopes = Char("scopes").String("What is asked for").Required();
	Strata::FChar Extra = Char("extra").String("Said to the sign-in page as well").Help("Such as prompt=consent&access_type=offline");
	Strata::FChar SmtpHost = Char("smtp_host").String("Sends through");
	Strata::FSelection SmtpEncryption = Selection("smtp_encryption", {{"ssl", "TLS (465)"}, {"starttls", "STARTTLS (587)"}}).String("Encryption").Default("ssl");
	Strata::FChar ImapHost = Char("imap_host").String("Receives from");
	Strata::FText Certificate = Text("certificate").Help("Only for a server that signs its own certificate: that certificate, as a text that begins with BEGIN CERTIFICATE.");

	STRATA_METHOD("_compute_nothing", ComputeNothing)
	void ComputeNothing_Implementation()
	{
		for (const FMailProvider& One : *this)
		{
			One.Set("client_secret", "");
		}
	}
	STRATA_METHOD("_seal_secret", KeepSecret)
	void KeepSecret_Implementation()
	{
		for (const FMailProvider& One : *this)
		{
			if (const std::string Typed(Mail::Trimmed(One.ClientSecret.Get())); !Typed.empty())
			{
				One.Sudo().Set("sealed", Strata::Base::SealSecret(Env(), One.Purpose(), Typed));
			}
		}
	}
	STRATA_METHOD("_compute_has_secret", ComputeHasSecret)
	void ComputeHasSecret_Implementation()
	{
		for (const FMailProvider& One : *this)
		{
			One.Set("has_secret", !Strata::Cast<FMailProvider>(One.Sudo()).KeptSecret().empty());
		}
	}
	STRATA_METHOD("_compute_redirect", ComputeRedirect)
	void ComputeRedirect_Implementation()
	{
		const std::string Address = Strata::Cast<Strata::FIrConfigParameter>(Env().Sudo()["ir.config_parameter"]).GetParam("web.base.url", "");
		for (const FMailProvider& One : *this)
		{
			One.Set("redirect", Address.empty() ? Strata::FValue() : Strata::FValue(Env().Hold(Address + "/"))); // unknown until an administrator logged in over https
		}
	}

	// An upgrade loads the app's own providers again. The addresses of one that Strata is registered with stay as they are:
	// an administrator wrote the organisation's tenant into them, and what is sealed opens for them alone.
	STRATA_METHOD("write", KeepAddresses)
	bool KeepAddresses_Implementation(Strata::FSuper Super, Strata::FVals Vals);

	// Where permissions are asked for, and the certificate that server is known by when it has one of its own.
	[[nodiscard]] std::string AskedAt() const
	{
		const std::string_view Own = Get("certificate").AsStr();
		return std::string(Get("token_url").AsStr()) + (Own.empty() ? "" : " certificate " + Strata::Sha256Hex(Own));
	}
	// What is wrong with the addresses: a provider this program knows gives permissions at its own servers and for its own
	// mail servers alone (717). Empty: nothing. Asked when it is saved, and each time before a permission is asked for or used.
	[[nodiscard]] std::string WrongAddresses() const;
	STRATA_CONSTRAINS("_check_addresses", CheckAddresses, "authorize_url", "token_url", "smtp_host", "imap_host", "certificate")
	void CheckAddresses_Implementation();
	// What somebody is asked before they leave for the sign-in page of a provider added by hand: which servers get what
	// they allow there. Empty for one this program knows.
	[[nodiscard]] std::string WhereItGoes() const;
	// A secret opens only for the address it is sent to: nobody has it sent elsewhere by writing another one here.
	[[nodiscard]] std::string Purpose() const
	{
		return "mail provider's secret at " + AskedAt();
	}
	// The secret, read under sudo; empty when there is none that opens for the provider's address as it is now.
	[[nodiscard]] std::string KeptSecret() const
	{
		try
		{
			const std::string Kept(Get("sealed").AsStr());
			return Kept.empty() ? Kept : std::string(Strata::Base::OpenSecret(Env(), Purpose(), Kept));
		}
		catch (const Strata::FError&)
		{
			return {};
		}
	}
};

struct FMailPermission : Strata::TModel<FMailPermission>
{
	STRATA_MODEL_CLASS(FMailPermission)
	static constexpr auto _name = "mail.permission";
	static constexpr auto _description = "Permission for a Mailbox";
	static constexpr auto _rec_name = "login";
	static constexpr bool _by_code = true;

	Strata::FMany2one ProviderId = Many2one("provider_id", "mail.provider").Required().OnDelete(Strata::Cascade);
	Strata::FMany2one UserId = Many2one("user_id", "res.users").Required().OnDelete(Strata::Cascade); // who signed in
	Strata::FChar Login = Char("login").Help("The address the provider says it is for.");
	// What it is for: a server, or a person's own mailbox at one.
	Strata::FChar ResModel = Char("res_model").Required();
	Strata::FInteger ResId = Integer("res_id").Required();
	// While the person is at the provider's page: what they have to come back with, as its sum, and the word that proves
	// to the provider that it is the same Strata.
	Strata::FChar Asked = Char("asked").Index().Secret();
	Strata::FText Verifier = Text("verifier").Secret();
	// The permission itself, for an hour (or until when the person has to be back), and the one to get the next with.
	Strata::FText Access = Text("access").Secret();
	Strata::FDatetime Until = Datetime("until").Secret();
	Strata::FText Refresh = Text("refresh").Secret();
	// The mail server somebody signed in for, as that was reached then (Mail::ReachedAs): it is sent to no other.
	Strata::FText Reached = Text("reached").Secret();
	Strata::FDatetime Renewing = Datetime("renewing").Secret(); // since when a server is asking for the next one

	Strata::FRecordRule NoneRule = Rule("mail_permission_none_rule", LOCTEXT("RulePermission", "Permissions are used, nobody reads them"), Strata::FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = 0}}).Global();

	// Begins a sign-in for a record: gives the address of the provider's page. `Hint`: the address they will sign in with.
	[[nodiscard]] std::string Begin(const Strata::FRecordset& Provider, std::string_view For, st_id Record, std::string_view Hint) const;
	// Ends it, for the one who began it: gives the permission that came of it.
	[[nodiscard]] Strata::FRecordset Finish(std::string_view State, std::string_view Code) const;
	// From now on it is sent to the server that is reached this way (Mail::ReachedAs), and to no other.
	void SendOnlyTo(const std::string& Way) const;
	// The permission as a mail server takes it, asked for anew when the hour is over. `Host`: the server it is sent to,
	// which has to be the provider's own, the one its field `Kind` names ("smtp_host", "imap_host"). `Way`: how it is
	// reached, which has to be as it was when somebody signed in for it (499). Throws an FWireError.
	std::string WordFor(std::string_view Host, const char* Kind, const std::string& Way) const;

	// What the provider gave is sealed for: this permission, and the provider's addresses as they were when it gave it.
	// `bAsBefore`: as version 1.0 sealed it, which knew nothing of the provider's certificate.
	std::string Purpose(const char* Which, bool bAsBefore = false) const;

private:
	std::string Opened(const char* Field) const;
	[[noreturn]] void SayShut() const; // that it cannot be used any more
	void RequireAddresses() const;     // throws an FWireError when the provider's addresses are none a permission is sent to
	// What a provider answered: the permission, how long it lasts, and what it says beside it, empty where it says nothing.
	struct FGiven
	{
		std::string Permission, Next, Address;
		int64_t Seconds = 0;
	};
	// Asks the provider.
	[[nodiscard]] FGiven Ask(Mail::Wire::FFormValues Values) const;
	// Writes what it gave, sealed.
	void Keep(const FGiven& Given) const;
	// Asks for the permission of the next hour, and saves it at once.
	void Renew() const;
};

namespace Mail
{

	// Has `Write` write what nobody could work out a second time, and saves it. What the database refuses is taken back and
	// written again onto what is there then, after each of the pauses, whatever the reason, as an app cannot tell a clash
	// apart. The last refusal goes on to the caller, with nothing of it saved.
	void SaveInTries(const Strata::FEnv& Env, std::initializer_list<int> PauseSeconds, const std::function<void()>& Write);

} // namespace Mail

#undef LOCTEXT_NAMESPACE
