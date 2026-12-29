// The servers letters go out through: those an administrator sets up for everybody (ir.mail_server, Odoo's name), and the
// mailbox a person connects for their own letters (mail.mailbox), at one of those servers only, so that nobody has
// Strata talk to a computer of their choice.
#pragma once
#include "MailPermission.h"
#include <base/models/ir_apart.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#define LOCTEXT_NAMESPACE "Mail"

namespace Mail
{

	// What the fields of a server are called: those of outgoing mail have Odoo's names, those of incoming mail too.
	// `ProviderHost`: the field of a provider that names its own server of this kind.
	struct FServerFields
	{
		const char *Host, *Port, *Encryption, *User, *Password, *Sealed, *Certificate, *ProviderHost;
	};
	inline constexpr FServerFields OutgoingFields{.Host = "smtp_host", .Port = "smtp_port", .Encryption = "smtp_encryption", .User = "smtp_user", .Password = "smtp_pass", .Sealed = "smtp_sealed", .Certificate = "smtp_certificate", .ProviderHost = "smtp_host"};

	// How a server is reached: its address, its port, how the connection is encrypted and the certificate it is known by.
	// The address is told apart by its length: no two servers have one text.
	inline std::string ReachedAs(const Strata::FRecordset& Server, const FServerFields& Fields)
	{
		const std::string_view Host = Server.Get(Fields.Host).AsStr();
		const std::string_view Safety = Server.Get(Fields.Encryption).AsStr();
		return std::to_string(Host.size()) + ":" + std::string(Host) + " port " + std::to_string(Server.Get(Fields.Port).AsInt()) + " encrypted " + std::string(Safety) + " certificate " + Strata::Sha256Hex(Server.Get(Fields.Certificate).AsStr());
	}

	// What a password is sealed for: the name, and the server it is sent to as it is reached. Once any of that is changed
	// the password does not open any more and is asked for again, so that nobody has it sent elsewhere, or sent where
	// others read it, by writing something else beside it (499).
	inline std::string PasswordPurpose(const Strata::FRecordset& Server, const FServerFields& Fields, std::string_view Login)
	{
		return "mail password of " + std::to_string(Login.size()) + ":" + std::string(Login) + " at " + ReachedAs(Server, Fields);
	}

	// `Server` is read under sudo.
	inline std::string_view SealPassword(const Strata::FRecordset& Server, const FServerFields& Fields, std::string_view Login, std::string_view Password)
	{
		return Password.empty() ? Password : Strata::Base::SealSecret(Server.Env(), PasswordPurpose(Server, Fields, Login), Password);
	}

	inline Strata::FLocText TypePasswordAgain()
	{
		return LOCTEXT("TypePasswordAgain", "The password was kept for this login at the server's address, port, encryption and certificate as they were then, and one of them has changed since (or this server has another key file). Type it again.");
	}

	// The password as it was typed. Throws an FWireError when it was kept for a server that was reached otherwise than this
	// one is now: whoever it is for hears of it as of a password the server refuses.
	inline std::string OpenPassword(const Strata::FRecordset& Server, const FServerFields& Fields, std::string_view Login, std::string_view Sealed)
	{
		try
		{
			return std::string(Strata::Base::OpenSecret(Server.Env(), PasswordPurpose(Server, Fields, Login), Sealed));
		}
		catch (const Strata::FError&)
		{
			throw Wire::FWireError(Wire::ETrouble::Login, TypePasswordAgain().ToString());
		}
	}

	// The password field of a server reads as empty, and what is typed into it is sealed.
	inline void ShowNoPassword(const Strata::FRecordset& Servers, const FServerFields& Fields)
	{
		for (const Strata::FRecordset&& Server : Servers)
		{
			Server.Set(Fields.Password, "");
		}
	}
	inline void SealTyped(const Strata::FRecordset& Servers, const FServerFields& Fields)
	{
		for (const Strata::FRecordset&& Server : Servers)
		{
			if (const std::string Typed(Server.Get(Fields.Password).AsStr()); !Typed.empty())
			{
				Server.Sudo().Set(Fields.Sealed, SealPassword(Server.Sudo(), Fields, Server.Get(Fields.User).AsStr(), Typed));
			}
		}
	}
	// A password is kept when there is one that still opens: one kept for another address, port, encryption or
	// certificate than the server has now is none, and the form asks for it again.
	inline void SayWhetherKept(const Strata::FRecordset& Servers, const FServerFields& Fields)
	{
		for (const Strata::FRecordset&& Server : Servers)
		{
			const Strata::FRecordset Kept = Server.Sudo();
			bool bOpens = !Kept.Get(Fields.Sealed).AsStr().empty();
			try
			{
				bOpens = bOpens && !OpenPassword(Kept, Fields, Kept.Get(Fields.User).AsStr(), Kept.Get(Fields.Sealed).AsStr()).empty();
			}
			catch (const Wire::FWireError&)
			{
				bOpens = false;
			}
			Server.Set("has_password", bOpens);
		}
	}

	// What came of a try to connect a mailbox with a password, as FMailMailboxAttempt counts it.
	inline constexpr const char *TryBegins = "begins", *TryWasLetIn = "let in", *TryWasNone = "none";

	// A try to connect a mailbox with a password (557). It is counted before the server is asked, for the person at this
	// login and for the person at all logins together: a try counts whichever server of this database answers, and
	// however the request ends, for it is saved apart from the request. Nobody's tries count for anybody else, so nobody
	// keeps a colleague out of their own mailbox by trying on.
	class FCountedTry
	{
	public:
		// Counts a try of the person at work; throws when there were too many.
		FCountedTry(const Strata::FRecordset& Server, std::string_view Login)
			: Env(Server.Env()), What{{"server", Server.Id()}, {"user", Env.Uid()}, {"login", Strata::Sha256Hex(Strata::Ascii::Lower(Login))}} // the login's sum: what somebody typed by mistake is not kept
		{
			if (const std::string Minutes = Count(TryBegins); !Minutes.empty())
			{
				throw Strata::FError(Strata::FLocText::Format(LOCTEXT("TooManyTries", "Too many tries that did not work. Try again in {0} minutes: the wait grows with every try."), Minutes));
			}
		}
		// Says what came of it. Only a login the server refused was a wrong try: that it is away, that it is not connected to
		// or that it asks to come again later says nothing of the password.
		void End(const std::optional<Wire::FWireError>& Problem)
		{
			if (!Problem || Problem->Trouble() != Wire::ETrouble::Login)
			{
				Count(Problem ? TryWasNone : TryWasLetIn);
			}
		}

	private:
		Strata::FEnv Env;
		FDocument What;

		std::string Count(const char* Now)
		{
			What["now"] = Now;
			return Strata::Base::RunApart(Env, "mail.mailbox.attempt", "_count", What.dump());
		}
	};

	// What a person is told of trouble with a server. That no connection could be made is said in their language; what a
	// mail server answered stands as it came.
	inline std::string ToldOf(const Wire::FWireError& Problem)
	{
		return std::string_view(Problem.what()) == Strata::Network::NoConnection ? LOCTEXT("NoConnection", "Could not connect to the server. Why is in the server's log, for whoever runs it.").ToString() : std::string(Problem.what());
	}

	// With what somebody gets in at a server: a sealed password, or the permission a provider gave.
	struct FEntrance
	{
		std::string_view User, Sealed;
		Strata::FRecordset Permission = {};
	};

	// What a server's record says of its encryption.
	inline Wire::ESafety SafetyOf(std::string_view Encryption) noexcept
	{
		if (Encryption == "ssl")
		{
			return Wire::ESafety::Tls;
		}
		return Encryption == "starttls" ? Wire::ESafety::StartTls : Wire::ESafety::None;
	}

	// How to reach a server and get in. `Server` is read under sudo.
	struct FRoute
	{
		Wire::FServerAddress Address{};

		// Throws an FWireError when the password kept does not open.
		FRoute(const Strata::FRecordset& Server, const FEntrance& Entrance, const FServerFields& Fields = OutgoingFields)
			: Permission(Entrance.Permission), ProviderHost(Fields.ProviderHost), bProvider(!Server.Related("provider_id").IsEmpty()), bSilent(Server.Env().Setting("database_silent").AsBool())
		{
			const std::string Safety(Server.Get(Fields.Encryption).AsStr());
			Address.Host = Server.Get(Fields.Host).AsStr();
			Address.Port = Strata::NumberAs<int>(Server.Get(Fields.Port).AsInt());
			Address.Safety = SafetyOf(Safety);
			Address.Certificate = Server.Get(Fields.Certificate).AsStr();
			Address.Rule = RuleOfTheSettings(Server.Env());                                     // the settings file's, never a record's
			Address.Patience = Wire::PatienceOf(Server.Env().Setting("mail_patience").AsInt()); // the administrator's choice (FMailSettings)
			Reached = ReachedAs(Server, Fields);
			Login.User = Entrance.User;
			if (!Entrance.Sealed.empty() && !bProvider)
			{
				Login.Password = OpenPassword(Server, Fields, Entrance.User, Entrance.Sealed);
			}
		}
		// As the server's own account.
		explicit FRoute(const Strata::FRecordset& Server, const FServerFields& Fields = OutgoingFields)
			: FRoute(Server, {.User = Server.Get(Fields.User).AsStr(), .Sealed = Server.Get(Fields.Sealed).AsStr(), .Permission = Server.Related("permission_id")}, Fields)
		{
		}
		~FRoute() = default;
		FRoute(const FRoute&) = default;
		FRoute& operator=(const FRoute&) = default;
		FRoute(FRoute&&) = default;
		FRoute& operator=(FRoute&&) = default;

		// The login as it is now: the provider may have to be asked first. Throws an FWireError.
		[[nodiscard]] Wire::FLogin Enter() const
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
				Out.Token = Strata::Cast<FMailPermission>(Permission).WordFor(Address.Host, ProviderHost, Reached);
				Out.User = Out.User.empty() ? std::string(Permission.Get("login").AsStr()) : Out.User;
			}
			return Out;
		}

		// Connects and logs in, and gives what went wrong, if anything did.
		template <typename ConnectionType = Wire::FSmtp>
		[[nodiscard]] std::optional<Wire::FWireError> Trouble() const
		{
			try
			{
				const ConnectionType Connection(Address, Enter());
				return std::nullopt;
			}
			catch (const Wire::FWireError& Problem)
			{
				return Problem;
			}
		}

	private:
		Wire::FLogin Login{};
		Strata::FRecordset Permission;
		const char* ProviderHost;
		std::string Reached{};
		bool bProvider, bSilent;
	};

	[[noreturn]] inline void SayItDoesNotWork(const Wire::FWireError& Problem)
	{
		throw Strata::FError(Strata::FLocText::Format(LOCTEXT("ServerTrouble", "It does not work yet. {0}"), std::string_view(ToldOf(Problem))));
	}

	// Tries a server of the settings, for whoever set it up: says in their words why it does not work, with what the server
	// answered. `Fields`: of which kind of server.
	template <typename ConnectionType = Wire::FSmtp>
	void TryServer(const Strata::FRecordset& Server, const FServerFields& Fields = OutgoingFields)
	{
		std::optional<Wire::FWireError> Problem;
		try
		{
			Problem = FRoute(Server, Fields).Trouble<ConnectionType>();
		}
		catch (const Wire::FWireError& Unopened) // the password kept
		{
			Problem = Unopened;
		}
		if (Problem)
		{
			SayItDoesNotWork(*Problem);
		}
	}

	// Sends the person to the provider's page, to sign in for this server.
	inline std::string SignInFor(const Strata::FRecordset& Server, const FServerFields& Fields)
	{
		Server.CheckAccess(Strata::EPerm::Write);
		const Strata::FRecordset Provider = Server.Sudo().Related("provider_id");
		if (Provider.IsEmpty())
		{
			throw Strata::FError(LOCTEXT("ChooseProvider", "Choose the provider to sign in with first."));
		}
		return GoTo(Strata::Cast<FMailPermission>(Server.Env().Sudo()["mail.permission"]).Begin(Provider, Server.Model(), Server.Id(), Server.Get(Fields.User).AsStr()), Strata::Cast<FMailProvider>(Provider).WhereItGoes());
	}
	inline void SayWhoSignedIn(const Strata::FRecordset& Servers)
	{
		for (const Strata::FRecordset&& Server : Servers)
		{
			const Strata::FRecordset Permission = Server.Sudo().Related("permission_id");
			Server.Set("signed_in", Permission.IsEmpty() ? Strata::FValue() : Permission.Get("login"));
		}
	}

} // namespace Mail

struct FIrMailServer : Strata::TModel<FIrMailServer>
{
	STRATA_MODEL_CLASS(FIrMailServer)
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
	Strata::FBoolean HasPassword = Boolean("has_password").String("Password kept").Compute("_compute_has_password").Depends({"smtp_sealed", "smtp_host", "smtp_port", "smtp_encryption", "smtp_user", "smtp_certificate"});
	Strata::FMany2one ProviderId = Many2one("provider_id", "mail.provider").String("Sign in with").OnDelete(Strata::Restrict).Help("Instead of a password: the provider asks whether Strata may use the mailbox, and can be told at any time that it may not.");
	Strata::FMany2one PermissionId = Many2one("permission_id", "mail.permission").Copy(false).Secret().OnDelete(Strata::SetNull);
	Strata::FChar SignedIn = Char("signed_in").String("Signed in as").Compute("_compute_signed_in").Depends({"permission_id"});
	Strata::FText SmtpCertificate = Text("smtp_certificate").String("Certificate").Help("Only for a server that signs its own certificate: that certificate, as a text that begins with BEGIN CERTIFICATE.");
	Strata::FChar FromFilter = Char("from_filter").String("Sends for").Help("The addresses or the domains this server sends for, with commas between them. Empty: for all.");
	Strata::FBoolean ForPeople = Boolean("for_people").String("People may connect their own mailbox").Default(false).Help("Whoever has a mailbox at this server may connect it in their preferences. What they write to customers then goes out from their own address.");
	Strata::FInteger Sequence = Integer("sequence").String("Priority").Default(10).Help("The first server that sends for an address is taken.");
	Strata::FBoolean Active = Boolean("active").Default(true);

	Strata::FConstraint PortInRange = Check("check_port", Strata::FDomain{{.Field = "smtp_port", .OperatorCode = ST_GT, .Value = 0}, {.Field = "smtp_port", .OperatorCode = ST_LT, .Value = 65536}}, "A port is a number from 1 to 65535.");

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
		for (const FIrMailServer& Server : *this)
		{
			const std::string Safety(Server.SmtpEncryption.Get());
			int64_t Port = 25;
			if (Safety == "ssl")
			{
				Port = 465;
			}
			else if (Safety == "starttls")
			{
				Port = 587;
			}
			Server.SmtpPort = Port;
		}
	}

	// Connects and logs in, and sends nothing. Throws what is wrong.
	STRATA_METHOD("test_smtp_connection", TestConnection)
	std::string TestConnection_Implementation()
	{
		CheckAccess(Strata::EPerm::Write);
		Mail::TryServer(Sudo());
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
		for (const FIrMailServer& Server : *this)
		{
			if (const Strata::FRecordset Provider = Server.Sudo().Related("provider_id"); !Provider.IsEmpty() && !Provider.Get("smtp_host").AsStr().empty())
			{
				const bool bTls = Provider.Get("smtp_encryption").AsStr() == "ssl";
				Server.SmtpHost = Provider.Get("smtp_host").AsStr();
				Server.SmtpEncryption = bTls ? "ssl" : "starttls";
				Server.SmtpPort = bTls ? int64_t{465} : int64_t{587};
			}
		}
	}

	// Whether this server sends for an address: the address itself, or its domain, is in the list, or there is no list.
	// Either is matched without regard to case, as mail addresses are.
	[[nodiscard]] bool SendsFor(std::string_view Address) const
	{
		return IsListed(Address, false);
	}
	// Whether the list names this very address, not its domain only: an administrator's word that people who sign in
	// here with another login may write from it (S30).
	[[nodiscard]] bool NamesAddress(std::string_view Address) const
	{
		return IsListed(Address, true);
	}
	// Whether one who signs in here as `Login` may write from `Address` (S30): the server sends for it, and it is the
	// login's own address or one an administrator names. Asked when a mailbox is connected and each time it sends.
	// review: the rule for every kind of server, and for an empty or unusual address: whether anybody can write as somebody else
	[[nodiscard]] bool MayWriteAs(std::string_view Address, std::string_view Login) const
	{
		return SendsFor(Address) && (Strata::Ascii::Lower(Address) == Strata::Ascii::Lower(Login) || NamesAddress(Address));
	}
	[[nodiscard]] bool IsListed(std::string_view Address, bool bWholeOnly) const
	{
		std::string_view Rest = Sudo().Get("from_filter").AsStr();
		const std::string SmallAddress = Strata::Ascii::Lower(Address);
		const std::string SmallDomain = Strata::Ascii::Lower(Mail::DomainOf(Address));
		bool bAny = !bWholeOnly && Mail::Trimmed(Rest).empty();
		while (!Rest.empty())
		{
			const size_t Comma = std::min(Rest.find(','), Rest.size());
			const std::string SmallOne = Strata::Ascii::Lower(Mail::Trimmed(Rest.substr(0, Comma)));
			bAny = bAny || SmallOne == SmallAddress || (!bWholeOnly && SmallOne == SmallDomain);
			Rest.remove_prefix(std::min(Comma + 1, Rest.size()));
		}
		return bAny;
	}
};

// A person's own mailbox: what they write to customers goes out through it, from their own address.
struct FMailMailbox : Strata::TModel<FMailMailbox>
{
	STRATA_MODEL_CLASS(FMailMailbox)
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
	Strata::FRecordRule OwnRule = Rule("mail_mailbox_own_rule", LOCTEXT("RuleOwnMailbox", "The user's own mailbox"), Strata::FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}}).OnFor({"base.group_user"});

	// The mailbox the person has connected and where they could connect one:
	// {"mailbox": {"server", "host", "email", "problem"} or null, "servers": [{"id", "name", "provider", "host"}]}:
	// at a server with a provider one signs in there instead of giving a password. `host` is where the letters, and the
	// password or the permission, are sent.
	STRATA_METHOD("own_mailbox", OwnMailbox)
	std::string OwnMailbox_Implementation()
	{
		const Strata::FRecordset Own = ConnectedMailbox();
		Mail::FDocument Out{{"mailbox", nullptr}, {"servers", Mail::FDocument::array()}};
		if (!Own.IsEmpty())
		{
			Out["mailbox"] = {{"server", std::string(Own.Related("server_id").Get("name").AsStr())}, {"host", std::string(Own.Related("server_id").Get("smtp_host").AsStr())}, {"email", std::string(Own.Get("email").AsStr())}, {"problem", std::string(Own.Get("problem").AsStr())}};
		}
		for (const Strata::FRecordset&& Server : Offered())
		{
			Out["servers"].push_back(Mail::LinkAsNumberAndName(Server));
			const Strata::FRecordset Provider = Server.Related("provider_id");
			Out["servers"].back()["provider"] = Provider.IsEmpty() ? std::string() : std::string(Provider.Get("name").AsStr());
			Out["servers"].back()["host"] = std::string(Server.Get("smtp_host").AsStr());
		}
		return Out.dump();
	}

	// Connects it, once the server has let the person in with what they gave. One connected before is replaced. `Shown`: the
	// host of the server as own_mailbox() gave it to them: their password is sent to the one they were shown (717).
	STRATA_METHOD("connect_mailbox", Connect)
	bool Connect_Implementation(int64_t Server, std::string_view Address, std::string_view User, std::string_view Password, std::string_view Shown)
	{
		const Strata::FRecordset Where = RequireOffered(Server);
		if (Shown != Where.Get("smtp_host").AsStr())
		{
			throw Strata::FError(Strata::FLocText::Format(LOCTEXT("AnotherServer", "This server is {0} by now, which is not the one you were shown. Look at it again before you give your password."), Where.Get("smtp_host").AsStr()));
		}
		const std::string_view From = Mail::Trimmed(Address);
		const std::string_view Name = Mail::Trimmed(User).empty() ? From : Mail::Trimmed(User);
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
		const std::string_view Sealed = Mail::SealPassword(Where, Mail::OutgoingFields, Name, Password);
		Mail::FCountedTry Counted(Where, Name); // refused here when there were too many
		const Mail::FEntrance Entrance{.User = Name, .Sealed = Sealed};
		const std::optional<Mail::Wire::FWireError> Trouble = Mail::FRoute(Where, Entrance).Trouble();
		Counted.End(Trouble);
		if (Trouble)
		{ // that they were not let in, or that it is no matter of theirs: what a server answers is for whoever set it up (557)
			SayNotConnected(Where, *Trouble);
		}
		Replace(Where, From, Entrance);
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
		return Mail::GoTo(Strata::Cast<FMailPermission>(Env().Sudo()["mail.permission"]).Begin(Provider, _name, Server, Person.Get("email").AsStr()), Strata::Cast<FMailProvider>(Provider).WhereItGoes());
	}
	// Back from the provider's page, for a mailbox or for a server of the settings (MailPermission.cpp).
	STRATA_METHOD("finish_sign_in", FinishSignIn)
	std::string FinishSignIn_Implementation(std::string_view State, std::string_view Code);
	void ConnectAt(st_id Server, const std::string& Address, const Strata::FRecordset& Permission)
	{ // the address is the one the provider signed the person in with
		const Strata::FRecordset Where = RequireOffered(Server);
		if (!Strata::Cast<FIrMailServer>(Where).SendsFor(Address))
		{
			throw Strata::FError(LOCTEXT("NotSentFor", "This server does not send for the address you signed in with."));
		}
		Strata::Cast<FMailPermission>(Permission).SendOnlyTo(Mail::ReachedAs(Where, Mail::OutgoingFields));
		const Mail::FEntrance Entrance{.User = Address, .Sealed = "", .Permission = Permission};
		if (const std::optional<Mail::Wire::FWireError> Trouble = Mail::FRoute(Where, Entrance).Trouble())
		{ // the server's words with it: no password is guessed this way
			Mail::SayItDoesNotWork(*Trouble);
		}
		Replace(Where, Address, Entrance);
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

	[[nodiscard]] Strata::FRecordset ConnectedMailbox() const
	{
		return Strata::Base::Search(Sudo(), Strata::FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Env().Uid()}});
	}

private:
	[[nodiscard]] Strata::FRecordset RequireOffered(st_id Server) const
	{
		if (!Offered().Contains(Server))
		{
			throw Strata::FAccessError(LOCTEXT("NotOffered", "Own mailboxes can only be connected at the servers an administrator offers for it."));
		}
		return Offered().Browse({Server});
	}
	// Throws why somebody's own mailbox could not be connected. What a server says of a password may repeat it: that is
	// written down nowhere.
	[[noreturn]] static void SayNotConnected(const Strata::FRecordset& Server, const Mail::Wire::FWireError& Problem)
	{
		if (Problem.Trouble() == Mail::Wire::ETrouble::Login)
		{
			throw Strata::FError(LOCTEXT("NotLetIn", "The mail server did not let you in with this name and password."));
		}
		if (std::string_view(Problem.what()) != Strata::Network::NoConnection) // that one is in the log already
		{
			Strata::Network::NoteInLog(std::string(Server.Get("smtp_host").AsStr()), Strata::NumberAs<int>(Server.Get("smtp_port").AsInt()), Problem.Reason());
		}
		throw Strata::FError(LOCTEXT("NotNow", "The mail server cannot be used right now. Why is in the server's log, for whoever runs it."));
	}
	// Keeps the mailbox the server let the person into, in place of the one before.
	void Replace(const Strata::FRecordset& Server, std::string_view Address, const Mail::FEntrance& Entrance)
	{
		Disconnect_Implementation();
		Strata::Base::Create(Sudo(), Env().Vals({{"user_id", Strata::FValue::Ref(Env().Uid())}, {"server_id", Strata::FValue::Ref(Server.Id())}, {"email", Address}, {"login", Entrance.User}, {"sealed", Entrance.Sealed}, {"permission_id", Entrance.Permission.IsEmpty() ? Strata::FValue() : Strata::FValue::Ref(Entrance.Permission.Id())}}));
	}
	[[nodiscard]] Strata::FRecordset Offered() const
	{
		return Strata::Base::Search(Env().Sudo()["ir.mail_server"], Strata::FDomain{{.Field = "for_people", .OperatorCode = ST_EQ, .Value = true}});
	}
};

// How often connecting a mailbox was tried and refused, by whom and for which login (Mail::FCountedTry). Nobody reads it.
struct FMailMailboxAttempt : Strata::TModel<FMailMailboxAttempt>
{
	STRATA_MODEL_CLASS(FMailMailboxAttempt)
	static constexpr auto _name = "mail.mailbox.attempt";
	static constexpr auto _description = "Tries to Connect a Mailbox";
	static constexpr auto _rec_name = "who";
	static constexpr bool _by_code = true;

	// Whose tries: "user 7" for all of theirs, "user 7 server 3 login <the sum of the login>" for those at one. A text and no
	// link: it is counted apart from the request, which may have made the server just now.
	Strata::FChar Who = Char("who").Required().Index();
	Strata::FInteger Failures = Integer("failures").Default(0);
	// Until when the next try is refused; with no wait, when the last one was.
	Strata::FDatetime RefusedUntil = Datetime("refused_until");

	Strata::FRecordRule NoneRule = Rule("mail_mailbox_attempt_none_rule", LOCTEXT("RuleAttempts", "Tries are counted, nobody reads them"), Strata::FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = 0}}).Global();

	// Counts a try, or takes it back: `What` is what Mail::FCountedTry says of it. Gives how many minutes the person has to
	// wait first when there were too many, and then counts nothing; else an empty text. Done apart from the request.
	STRATA_METHOD("_count", Count)
	std::string Count_Implementation(std::string_view What);
	// Deletes those whose tries are forgotten, some at a time.
	void Forget() const;
};

#undef LOCTEXT_NAMESPACE
