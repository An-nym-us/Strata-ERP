// The servers letters go out through: those an administrator sets up for everybody (ir.mail_server, Odoo's name), and the
// mailbox a person connects for their own letters (mail.mailbox), at one of those servers only, so that nobody has
// Strata talk to a computer of their choice.
#pragma once
#include "MailPermission.h"

#include <string>

#define LOCTEXT_NAMESPACE "Mail"

namespace Mail
{

	// What a password is sealed for: the name and the server it is sent to. Once either is changed it does not open any
	// more and is asked for again, so that nobody sends it elsewhere by writing another server's name beside it.
	inline std::string PasswordPurpose(std::string_view Host, std::string_view Login)
	{
		return "mail password of " + std::string(Login) + " at " + std::string(Host);
	}

	inline std::string_view SealPassword(const Strata::FEnv& Env, std::string_view Host, std::string_view Login, std::string_view Password)
	{
		return Password.empty() ? Password : Strata::Base::SealSecret(Env, PasswordPurpose(Host, Login), Password);
	}

	// What the fields of a server are called: those of outgoing mail have Odoo's names, those of incoming mail too.
	// `ProviderHost`: the field of a provider that names its own server of this kind.
	struct FServerFields
	{
		const char *Host, *Port, *Encryption, *User, *Password, *Sealed, *Certificate, *ProviderHost;
	};
	inline constexpr FServerFields OutgoingFields{"smtp_host", "smtp_port", "smtp_encryption", "smtp_user", "smtp_pass", "smtp_sealed", "smtp_certificate", "smtp_host"};

	// The password field of a server reads as empty, and what is typed into it is sealed.
	inline void ShowNoPassword(const Strata::FRecordset& Servers, const FServerFields& Fields)
	{
		for (const Strata::FRecordset Server : Servers)
		{
			Server.Set(Fields.Password, "");
		}
	}
	inline void SealTyped(const Strata::FRecordset& Servers, const FServerFields& Fields)
	{
		for (const Strata::FRecordset Server : Servers)
		{
			if (const std::string Typed(Server.Get(Fields.Password).AsStr()); !Typed.empty())
			{
				Server.Sudo().Set(Fields.Sealed, SealPassword(Servers.Env(), Server.Get(Fields.Host).AsStr(), Server.Get(Fields.User).AsStr(), Typed));
			}
		}
	}
	inline void SayWhetherKept(const Strata::FRecordset& Servers, const FServerFields& Fields)
	{
		for (const Strata::FRecordset Server : Servers)
		{
			Server.Set("has_password", !Server.Sudo().Get(Fields.Sealed).AsStr().empty());
		}
	}

	// With what somebody gets in at a server: a sealed password, or the permission a provider gave.
	struct FEntrance
	{
		std::string_view User, Sealed;
		Strata::FRecordset Permission = {};
	};

	// How to reach a server and get in. `Server` is read under sudo.
	struct FRoute
	{
		Wire::FServerAddress Address;

		FRoute(const Strata::FRecordset& Server, const FEntrance& Entrance, const FServerFields& Fields = OutgoingFields)
			: Permission(Entrance.Permission), ProviderHost(Fields.ProviderHost), bProvider(!Server.Related("provider_id").IsEmpty()), bSilent(Server.Env().Setting("database_silent").AsBool())
		{
			const std::string Safety(Server.Get(Fields.Encryption).AsStr());
			Address.Host = Server.Get(Fields.Host).AsStr();
			Address.Port = static_cast<int>(Server.Get(Fields.Port).AsInt());
			Address.Safety = Safety == "ssl" ? Wire::ESafety::Tls : Safety == "starttls" ? Wire::ESafety::StartTls
			                                                                             : Wire::ESafety::None;
			Address.Certificate = Server.Get(Fields.Certificate).AsStr();
			// The administrator's choice (FMailSettings), 30 seconds where none was made: a server under load may be slow (315).
			const int64_t Patience = Server.Env().Setting("mail_patience").AsInt();
			Address.Patience = std::chrono::seconds(Patience > 0 ? Patience : 30); // untested (without "> 0 ?"): only a setting of none, or of 0
			Login.User = Entrance.User;
			if (!Entrance.Sealed.empty() && !bProvider)
			{
				Login.Password = Strata::Base::OpenSecret(Server.Env(), PasswordPurpose(Address.Host, Entrance.User), Entrance.Sealed);
			}
		}
		// As the server's own account.
		explicit FRoute(const Strata::FRecordset& Server, const FServerFields& Fields = OutgoingFields)
			: FRoute(Server, {Server.Get(Fields.User).AsStr(), Server.Get(Fields.Sealed).AsStr(), Server.Related("permission_id")}, Fields)
		{
		}

		// The login as it is now: the provider may have to be asked first. Throws an FWireError.
		Wire::FLogin Enter() const
		{
			Wire::FLogin Out = Login;
			if (bSilent)
			{ // asked here, where every connection to a mail server begins
				throw Wire::FWireError(Wire::ETrouble::Later, LOCTEXT("SilentCopy", "This database is a silent copy: it sends and fetches no mail until an administrator ends that in the Settings.").ToString());
			}
			if (bProvider && Permission.IsEmpty())
			{
				throw Wire::FWireError(Wire::ETrouble::Login, LOCTEXT("NobodySignedIn", "Nobody has signed in with the provider yet.").ToString());
			}
			if (bProvider)
			{
				Out.Token = Strata::Cast<FMailPermission>(Permission).WordFor(Address.Host, ProviderHost);
				Out.User = Out.User.empty() ? std::string(Permission.Get("login").AsStr()) : Out.User;
			}
			return Out;
		}

		// Connects and logs in, and says in the person's words why that does not work.
		template <typename ConnectionType = Wire::FSmtp>
		void Try() const
		{
			try
			{
				const ConnectionType Connection(Address, Enter());
			}
			catch (const Wire::FWireError& Problem)
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("ServerTrouble", "It does not work yet. {0}"), std::string_view(Problem.what())));
			}
		}

	private:
		Wire::FLogin Login;
		Strata::FRecordset Permission;
		const char* ProviderHost;
		bool bProvider, bSilent;
	};

	// Sends the person to the provider's page, to sign in for this server.
	inline std::string SignInFor(const Strata::FRecordset& Server, const FServerFields& Fields)
	{
		Server.CheckAccess(Strata::EPerm::Write);
		const Strata::FRecordset Provider = Server.Sudo().Related("provider_id");
		if (Provider.IsEmpty())
		{
			throw Strata::FError(LOCTEXT("ChooseProvider", "Choose the provider to sign in with first."));
		}
		return GoTo(Strata::Cast<FMailPermission>(Server.Env().Sudo()["mail.permission"]).Begin(Provider, Server.Model(), Server.Id(), Server.Get(Fields.User).AsStr()));
	}
	inline void SayWhoSignedIn(const Strata::FRecordset& Servers)
	{
		for (const Strata::FRecordset Server : Servers)
		{
			const Strata::FRecordset Permission = Server.Sudo().Related("permission_id");
			Server.Set("signed_in", Permission.IsEmpty() ? Strata::FValue() : Permission.Get("login"));
		}
	}

} // namespace Mail

struct FIrMailServer : Strata::TModel<FIrMailServer>
{
	static constexpr auto _name = "ir.mail_server";
	static constexpr auto _description = "Outgoing Mail Server";
	static constexpr auto _order = "sequence, id";

	Strata::FChar Name = Char("name").Required();
	Strata::FChar SmtpHost = Char("smtp_host").String("Server").Required().Help("The name of the mail server, such as smtp.example.com.");
	Strata::FInteger SmtpPort = Integer("smtp_port").String("Port").Required().Default(465);
	Strata::FSelection SmtpEncryption = Selection("smtp_encryption", {{"ssl", "TLS (465)"}, {"starttls", "STARTTLS (587)"}, {"none", "None"}}).String("Encryption").Required().Default("ssl").Help("Without encryption no password is sent, except to a server on this computer.");
	Strata::FChar SmtpUser = Char("smtp_user").String("Login").Help("Empty: the server takes letters without a login.");
	Strata::FText SealedPassword = Text("smtp_sealed").Copy(false).Secret();
	// What somebody types as the password: it is sealed, and reads as empty from then on.
	Strata::FChar SmtpPass = Char("smtp_pass").String("Password").Compute("_compute_nothing").Inverse("_seal_password").Depends({"smtp_user"}).Help("Kept sealed, and never shown.");
	Strata::FBoolean HasPassword = Boolean("has_password").String("Password kept").Compute("_compute_has_password").Depends({"smtp_sealed"});
	Strata::FMany2one ProviderId = Many2one("provider_id", "mail.provider").String("Sign in with").OnDelete(Strata::Restrict).Help("Instead of a password: the provider asks whether Strata may use the mailbox, and can be told at any time that it may not.");
	Strata::FMany2one PermissionId = Many2one("permission_id", "mail.permission").Copy(false).Secret().OnDelete(Strata::SetNull);
	Strata::FChar SignedIn = Char("signed_in").String("Signed in as").Compute("_compute_signed_in").Depends({"permission_id"});
	Strata::FText SmtpCertificate = Text("smtp_certificate").String("Certificate").Help("Only for a server that signs its own certificate: that certificate, as a text that begins with BEGIN CERTIFICATE.");
	Strata::FChar FromFilter = Char("from_filter").String("Sends for").Help("The addresses or the domains this server sends for, with commas between them. Empty: for all.");
	Strata::FBoolean ForPeople = Boolean("for_people").String("People may connect their own mailbox").Default(false).Help("Whoever has a mailbox at this server may connect it in their preferences. What they write to customers then goes out from their own address.");
	Strata::FInteger Sequence = Integer("sequence").String("Priority").Default(10).Help("The first server that sends for an address is taken.");
	Strata::FBoolean Active = Boolean("active").Default(true);

	Strata::FConstraint PortInRange = Check("check_port", Strata::FDomain{{"smtp_port", ST_GT, 0}, {"smtp_port", ST_LT, 65536}}, "A port is a number from 1 to 65535.");

	STRATA_METHOD("_compute_nothing", ComputeNothing)
	void ComputeNothing_Implementation()
	{
		Mail::ShowNoPassword(*this, Mail::OutgoingFields);
	}
	STRATA_METHOD("_seal_password", KeepPassword)
	void KeepPassword_Implementation()
	{
		Mail::SealTyped(*this, Mail::OutgoingFields);
	}
	STRATA_METHOD("_compute_has_password", ComputeHasPassword)
	void ComputeHasPassword_Implementation()
	{
		Mail::SayWhetherKept(*this, Mail::OutgoingFields);
	}

	// The port such servers usually listen on.
	STRATA_ONCHANGE("_onchange_encryption", OnchangeEncryption, "smtp_encryption")
	void OnchangeEncryption_Implementation()
	{
		for (FIrMailServer& Server : *this)
		{
			const std::string Safety(Server.SmtpEncryption.Get());
			Server.SmtpPort = int64_t{Safety == "ssl" ? 465 : Safety == "starttls" ? 587
			                                                                       : 25};
		}
	}

	// Connects and logs in, and sends nothing. Throws what is wrong.
	STRATA_METHOD("test_smtp_connection", TestConnection)
	std::string TestConnection_Implementation()
	{
		CheckAccess(Strata::EPerm::Write);
		Mail::FRoute(Sudo()).Try();
		return LOCTEXT("ServerWorks", "It works: the server lets Strata in.").ToString();
	}

	STRATA_METHOD("_compute_signed_in", ComputeSignedIn)
	void ComputeSignedIn_Implementation()
	{
		Mail::SayWhoSignedIn(*this);
	}
	STRATA_METHOD("action_sign_in", SignIn)
	std::string SignIn_Implementation()
	{
		return Mail::SignInFor(*this, Mail::OutgoingFields);
	}
	STRATA_ONCHANGE("_onchange_provider", OnchangeProvider, "provider_id")
	void OnchangeProvider_Implementation()
	{
		for (FIrMailServer& Server : *this)
		{
			if (const Strata::FRecordset Provider = Server.Sudo().Related("provider_id"); !Provider.IsEmpty() && !Provider.Get("smtp_host").AsStr().empty())
			{
				const bool bTls = Provider.Get("smtp_encryption").AsStr() == "ssl";
				Server.SmtpHost = Provider.Get("smtp_host").AsStr();
				Server.SmtpEncryption = bTls ? "ssl" : "starttls";
				Server.SmtpPort = int64_t{bTls ? 465 : 587};
			}
		}
	}

	// Whether this server sends for an address: the address itself, or its domain, is in the list, or there is no list.
	// Either is matched without regard to case, as mail addresses are.
	bool SendsFor(std::string_view Address) const
	{
		return IsListed(Address, false);
	}
	// Whether the list names this very address, not its domain only: an administrator's word that people who sign in
	// here with another login may write from it (S30).
	bool NamesAddress(std::string_view Address) const
	{
		return IsListed(Address, true);
	}
	// Whether one who signs in here as `Login` may write from `Address` (S30): the server sends for it, and it is the
	// login's own address or one an administrator names. Asked when a mailbox is connected and each time it sends.
	bool MayWriteAs(std::string_view Address, std::string_view Login) const
	{
		return SendsFor(Address) && (Mail::InSmallLetters(Address) == Mail::InSmallLetters(Login) || NamesAddress(Address));
	}
	bool IsListed(std::string_view Address, bool bWholeOnly) const
	{
		std::string_view Rest = Sudo().Get("from_filter").AsStr();
		const std::string_view Domain = Address.substr(std::min(Address.rfind('@') + 1, Address.size()));
		const std::string SmallAddress = Mail::InSmallLetters(Address), SmallDomain = Mail::InSmallLetters(Domain);
		bool bAny = !bWholeOnly && Mail::Trimmed(Rest).empty();
		while (!Rest.empty())
		{
			const size_t Comma = std::min(Rest.find(','), Rest.size());
			const std::string SmallOne = Mail::InSmallLetters(Mail::Trimmed(Rest.substr(0, Comma)));
			bAny = bAny || SmallOne == SmallAddress || (!bWholeOnly && SmallOne == SmallDomain);
			Rest.remove_prefix(std::min(Comma + 1, Rest.size()));
		}
		return bAny;
	}
};

// A person's own mailbox: what they write to customers goes out through it, from their own address.
struct FMailMailbox : Strata::TModel<FMailMailbox>
{
	static constexpr auto _name = "mail.mailbox";
	static constexpr auto _description = "Own Mailbox";
	static constexpr auto _rec_name = "email";
	static constexpr bool _by_code = true;

	Strata::FMany2one UserId = Many2one("user_id", "res.users").String("User").Required().OnDelete(Strata::Cascade).Index();
	Strata::FMany2one ServerId = Many2one("server_id", "ir.mail_server").String("Server").Required().OnDelete(Strata::Cascade);
	Strata::FChar Email = Char("email").String("Address").Required();
	Strata::FChar Login = Char("login").Required();
	Strata::FText SealedPassword = Text("sealed").Copy(false).Secret();
	Strata::FMany2one PermissionId = Many2one("permission_id", "mail.permission").Copy(false).Secret().OnDelete(Strata::SetNull);
	Strata::FText Problem = Text("problem").String("What went wrong").Help("Why the last letter could not be sent through it.");

	Strata::FConstraint OneEach = Unique("mailbox_user", {"user_id"}, "You have connected a mailbox already.");
	Strata::FRecordRule OwnRule = Rule("mail_mailbox_own_rule", LOCTEXT("RuleOwnMailbox", "The user's own mailbox"), Strata::FDomain{{"user_id", ST_EQ, Strata::UserId}}).OnFor({"base.group_user"});

	// The mailbox the person has connected and where they could connect one:
	// {"mailbox": {"server", "email", "problem"} or null, "servers": [{"id", "name", "provider"}]}:
	// at a server with a provider one signs in there instead of giving a password.
	STRATA_METHOD("own_mailbox", OwnMailbox)
	std::string OwnMailbox_Implementation()
	{
		const Strata::FRecordset Own = ConnectedMailbox();
		Mail::FDocument Out{{"mailbox", nullptr}, {"servers", Mail::FDocument::array()}};
		if (!Own.IsEmpty())
		{
			Out["mailbox"] = {{"server", std::string(Own.Related("server_id").Get("name").AsStr())}, {"email", std::string(Own.Get("email").AsStr())}, {"problem", std::string(Own.Get("problem").AsStr())}};
		}
		for (const Strata::FRecordset Server : Offered())
		{
			Out["servers"].push_back(Mail::LinkAsNumberAndName(Server));
			const Strata::FRecordset Provider = Server.Related("provider_id");
			Out["servers"].back()["provider"] = Provider.IsEmpty() ? std::string() : std::string(Provider.Get("name").AsStr());
		}
		return Out.dump();
	}

	// Connects it, once the server has let the person in with what they gave. One connected before is replaced.
	STRATA_METHOD("connect_mailbox", Connect)
	bool Connect_Implementation(int64_t Server, std::string_view Address, std::string_view User, std::string_view Password)
	{
		const Strata::FRecordset Where = RequireOffered(Server);
		const std::string_view From = Mail::Trimmed(Address), Name = Mail::Trimmed(User).empty() ? From : Mail::Trimmed(User);
		if (!Mail::Wire::IsAddress(From))
		{
			throw Strata::FError(LOCTEXT("NoAddress", "That is not an email address."));
		}
		// Whoever signs in with one login may not write as somebody else (S30): the server lets in the login, not the address.
		const FIrMailServer& Sending = Strata::Cast<FIrMailServer>(Where);
		if (!Sending.MayWriteAs(From, Name))
		{
			throw Strata::FError(LOCTEXT("NotTheirs", "This server sends from an address only for its own login, or when an administrator names the address under Sends for."));
		}
		const std::string_view Sealed = Mail::SealPassword(Env(), Where.Get("smtp_host").AsStr(), Name, Password);
		Replace(Where, From, {Name, Sealed});
		return true;
	}

	// The same at a server with a provider: gives the page to sign in at, and is connected once the person comes back.
	STRATA_METHOD("begin_sign_in", BeginSignIn)
	std::string BeginSignIn_Implementation(int64_t Server)
	{
		const Strata::FRecordset Provider = RequireOffered(Server).Related("provider_id");
		if (Provider.IsEmpty())
		{
			throw Strata::FError(LOCTEXT("NoProvider", "One signs in at this server with a password."));
		}
		const Strata::FRecordset Person = Env().Sudo()["res.users"].Browse({Env().Uid()});
		return Mail::GoTo(Strata::Cast<FMailPermission>(Env().Sudo()["mail.permission"]).Begin(Provider, _name, Server, Person.Get("email").AsStr()));
	}
	// Back from the provider's page, for a mailbox or for a server of the settings (MailPermission.cpp).
	STRATA_METHOD("finish_sign_in", FinishSignIn)
	std::string FinishSignIn_Implementation(std::string_view State, std::string_view Code);
	void ConnectAt(st_id Server, const std::string& Address, const Strata::FRecordset& Permission)
	{ // the address is the one the provider signed the person in with
		if (!Strata::Cast<FIrMailServer>(RequireOffered(Server)).SendsFor(Address))
		{
			throw Strata::FError(LOCTEXT("NotSentFor", "This server does not send for the address you signed in with."));
		}
		Replace(RequireOffered(Server), Address, {Address, "", Permission});
	}

	STRATA_METHOD("disconnect_mailbox", Disconnect)
	bool Disconnect_Implementation()
	{
		const Strata::FRecordset Own = ConnectedMailbox();
		if (!Own.IsEmpty())
		{
			const Strata::FRecordset Permission = Own.Related("permission_id");
			Strata::Base::Unlink(Own);
			Strata::Base::Unlink(Permission);
		}
		return true;
	}

	Strata::FRecordset ConnectedMailbox() const
	{
		return Strata::Base::Search(Sudo(), Strata::FDomain{{"user_id", ST_EQ, Env().Uid()}});
	}

private:
	Strata::FRecordset RequireOffered(st_id Server) const
	{
		if (!Offered().Contains(Server))
		{
			throw Strata::FAccessError(LOCTEXT("NotOffered", "Own mailboxes can only be connected at the servers an administrator offers for it."));
		}
		return Offered().Browse({Server});
	}
	// Connects the mailbox once the server lets the person in, in place of the one before.
	void Replace(const Strata::FRecordset& Server, std::string_view Address, const Mail::FEntrance& Entrance)
	{
		Mail::FRoute(Server, Entrance).Try();
		Disconnect_Implementation();
		Strata::Base::Create(Sudo(), Env().Vals({{"user_id", Strata::FValue::Ref(Env().Uid())}, {"server_id", Strata::FValue::Ref(Server.Id())}, {"email", Address}, {"login", Entrance.User}, {"sealed", Entrance.Sealed}, {"permission_id", Entrance.Permission.IsEmpty() ? Strata::FValue() : Strata::FValue::Ref(Entrance.Permission.Id())}}));
	}
	Strata::FRecordset Offered() const
	{
		return Strata::Base::Search(Env().Sudo()["ir.mail_server"], Strata::FDomain{{"for_people", ST_EQ, true}});
	}
};

#undef LOCTEXT_NAMESPACE
