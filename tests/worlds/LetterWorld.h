// The worlds the tests of email start from: one whose company has a mail server that takes letters, and one that also has
// a mailbox letters come into.
#pragma once

#include "worlds/MailWorld.h"
#include "worlds/PretendMail.h"

inline constexpr Strata::TMethod<void()> FetchLetters{"_cron_fetch"};
inline const char* const House = "mail@house.example"; // the address the company writes from

// The chatter's world with a mail server that takes letters, an address to send from, and a customer who has one.
struct FOutWorld : FMailWorld
{
	Pretend::FPostOffice Office{};
	st_id MailServer = 0;
	explicit FOutWorld(const FStrings& Apps = {"sale", "thide", "tmail"}) noexcept(false)
		: FMailWorld(Apps)
	{
		Office.User = "house";
		Office.Password = "house password";
		MailServer = AddServer(Office, {{"smtp_user", "house"}, {"smtp_pass", "house password"}});
		AsSystem([&](Strata::FEnv& Env)
		{
			Env.SetSetting("mail_from", House);
			Env.SetSetting("mail_patience", int64_t{300}); // the pretend servers answer; on a busy computer, late (315)
			Strata::Base::Write(Env["res.partner"].Browse({Partner}), Env.Vals({{"name", "Bob"}, {"email", "bob@customer.example"}}));
			Strata::Base::Write(Env["res.users"].Browse({Sal}), Env.Vals({{"email", "sal@house.example"}}));
			Env.Commit();
		});
	}
	FOutWorld(const FOutWorld&) = delete;
	FOutWorld& operator=(const FOutWorld&) = delete;
	FOutWorld(FOutWorld&&) = delete;
	FOutWorld& operator=(FOutWorld&&) = delete;
	~FOutWorld() = default;
	static st_id AddServer(const Pretend::FPostOffice& At, std::initializer_list<std::pair<std::string_view, Strata::FValue>> More)
	{
		st_id Id = 0;
		AsSystem([&](Strata::FEnv& Env)
		{
			Strata::FVals Vals = Env.Vals(More);
			Vals.Set("name", Strata::FValue("Ours"));
			Vals.Set("smtp_host", Strata::FValue(std::string_view(At.Address())));
			Vals.Set("smtp_port", Strata::FValue(static_cast<int64_t>(At.Port())));
			Vals.Set("smtp_certificate", Strata::FValue(std::string_view(At.Certificate())));
			Id = Strata::Base::Create(Env["ir.mail_server"], Vals).Id();
			Env.Commit();
		});
		return Id;
	}
	static void Write(const char* Model, st_id Id, std::initializer_list<std::pair<std::string_view, Strata::FValue>> Values)
	{
		AsSystem([&](Strata::FEnv& Env)
		{
			Strata::Base::Write(Env[Model].Browse({Id}), Env.Vals(Values));
			Env.Commit();
		});
	}
	// What sending this letter from an order answers: the result, or what was wrong.
	static FJsonDoc Send(const Strata::Server::FHeaders& Who, st_id Order, const FJsonDoc& Letter)
	{
		const FRemote Answer = Call(Who, "sale.order", {Order}, "message_send", {Letter.dump()});
		return Answer.Status == 200 ? FJsonDoc::parse(Answer.Body["result"].get<std::string>()) : Answer.Body;
	}
	FJsonDoc SendToBob(const std::string& Text = "Hello Bob") const
	{
		return Send(AsSal, Own, {{"body", Text}, {"partners", {Partner}}});
	}
	static FJsonDoc Receivers(const Strata::Server::FHeaders& Who, st_id Order)
	{
		return FJsonDoc::parse(Call(Who, "sale.order", {Order}, "message_recipients").Body.at("result").get<std::string>());
	}
	// Lets the seconds pass in which a letter can be taken back, and the wait for the next try.
	static void LetTimePass()
	{
		AsSystem([](Strata::FEnv& Env)
		{
			Strata::Base::Write(Strata::Base::Search(Env["mail.mail"], Strata::FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "outgoing"}}), Env.Vals({{"send_at", Strata::Now().AddSeconds(-1)}}));
			Strata::Base::Write(Strata::Base::Search(Env["ir.cron.trigger"], Strata::FDomain()), Env.Vals({{"call_at", Strata::Now().AddSeconds(-1)}}));
			Env.Commit();
		});
	}
	// Does the same and sends what is due.
	static void Deliver()
	{
		LetTimePass();
		std::string Problems;
		Strata::Host::RunDueJobs(Problems);
		CHECK_EQ(Problems, "");
	}
	// The letters there are: "state tries reason", the oldest first.
	static std::vector<std::string> Letters()
	{
		std::vector<std::string> Out;
		AsSystem([&](Strata::FEnv& Env)
		{
			for (const Strata::FRecordset&& One : Strata::Base::Search(Env["mail.mail"], Strata::FDomain().OrderBy("id")))
			{
				Out.push_back(std::string(One.Get("state").AsStr()) + " " + std::to_string(One.Get("tries").AsInt()) + " " + std::string(One.Get("failure_reason").AsStr()));
			}
		});
		return Out;
	}
	// What somebody sees of where a message went by email.
	static FJsonDoc Emails(const Strata::Server::FHeaders& Who, st_id Message)
	{
		const FJsonDoc Found = On(Who, "sale.order.message", "read", {{"ids", {Message}}, {"fields", {"emails"}}}).Body.at("records");
		return Found.empty() ? FJsonDoc() : Found[0]["emails"];
	}
};

// Somebody's own choice in their preferences.
inline void Choose(st_id User, const char* Key, const char* Value)
{
	const Strata::Host::FEnvPtr Handle = Strata::Host::NewEnvAs(User);
	const Strata::FEnv Env(Handle.get());
	Env.SetSetting(Key, Value);
	Env.Commit();
}

// Has somebody told by email instead of in the inbox, with links that lead to the web client.
inline void HaveToldByEmail(st_id User)
{
	Choose(User, "notification_type", "email");
	AsSystem([](Strata::FEnv& Env)
	{
		Strata::Cast<Strata::FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.example");
		Env.Commit();
	});
}

// Lets everybody read a model ("mail.model_mail_mail") and change nothing of it.
inline void LetEverybodyRead(const char* Model)
{
	AsSystem([&](Strata::FEnv& Env)
	{
		Strata::Base::Create(Env["ir.model.access"], Env.Vals({{"name", "read alone"}, {"model_id", Strata::FValue::Ref(Env.Ref(Model).Id())}, {"mode", "allow"}, {"perm_read", true}, {"perm_write", false}, {"perm_create", false}, {"perm_unlink", false}}));
		Env.Commit();
	});
}

// How many entries somebody has in the inbox, with those about what they may not open any more.
inline int64_t EntriesOf(st_id User)
{
	int64_t Count = 0;
	AsSystem([&](Strata::FEnv& Env)
	{ Count = Strata::Base::SearchCount(Env["mail.notification"], Strata::FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::FValue::Ref(User)}}); });
	return Count;
}

// Makes a contact one of another company, where none of the world's users work.
inline void HideFromSal(const FLoginWorld& World, st_id Contact)
{
	AsSystem([&](Strata::FEnv& Env)
	{
		const st_id South = Strata::Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", Env["res.company"].Browse({World.Company}).Get("currency_id")}})).Id();
		Strata::Base::Write(Env["res.partner"].Browse({Contact}), Env.Vals({{"company_ids", Strata::FValue::Ids({South})}}));
		Env.Commit();
	});
}

// What a mail server sends when it could not deliver the letter of this name.
inline std::string CameBack(const std::string& MessageId)
{
	return "From: MAILER-DAEMON@customer.example\r\nTo: mail@house.example\r\nSubject: Undelivered\r\nMessage-ID: <back-" + MessageId.substr(1) + "\r\nReturn-Path: <>\r\nContent-Type: multipart/report; boundary=b\r\n\r\n--b\r\nContent-Type: text/plain\r\n\r\nNo such person here.\r\n--b\r\nContent-Type: message/rfc822\r\n\r\nMessage-ID: " + MessageId + "\r\nSubject: O-own\r\n\r\nHello\r\n--b--\r\n";
}

inline std::string Wrong(const FJsonDoc& Answer)
{
	return PartOfError(Answer, "message");
}

// The same company with a mailbox Strata reads.
struct FInWorld : FOutWorld
{
	Pretend::FMailbox Box{};
	st_id MailboxServer = 0;
	const FKeptFiles Files{};
	explicit FInWorld(const FStrings& Apps = {"sale", "thide", "tmail"}) noexcept(false)
		: FOutWorld(Apps)
	{
		Box.User = "house";
		Box.Password = "house password";
		AsSystem([&](Strata::FEnv& Env)
		{
			Strata::Cast<Strata::FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("mail.listen_seconds", "0");
			MailboxServer = Strata::Base::Create(Env["fetchmail.server"], Env.Vals({{"name", "Ours"}, {"email", "answers@house.example"}, {"server", "127.0.0.1"}, {"port", int64_t{Box.Port()}}, {"certificate", std::string_view(Box.Certificate())}, {"user", "house"}, {"password", "house password"}})).Id();
			Env.Commit();
		});
		Fetch(); // the mailbox as it is now is where it begins
	}
	FInWorld(const FInWorld&) = delete;
	FInWorld& operator=(const FInWorld&) = delete;
	FInWorld(FInWorld&&) = delete;
	FInWorld& operator=(FInWorld&&) = delete;
	~FInWorld() = default;
	// Fetches what has come.
	static void Fetch()
	{
		AsSystem([](Strata::FEnv& Env)
		{
			FetchLetters(Env["fetchmail.server"]);
			Env.Commit();
		});
	}
	// A letter from outside, as it is put into the mailbox.
	static Mail::Wire::FLetter Letter(const std::string& From, const std::string& Subject, const std::string& Text, const std::string& To = "answers@house.example")
	{
		Mail::Wire::FLetter Out;
		Out.From = Mail::Wire::ParseAddresses(From).at(0);
		Out.To = {{.Name = "", .Address = To}};
		Out.Subject = Subject;
		Out.Text = Text;
		Out.MessageId = "<letter-" + std::to_string(NextNumber()) + "@outside.example>";
		return Out;
	}
	// Lets a letter come in and fetches it.
	void Comes(const Mail::Wire::FLetter& Letter)
	{
		Box.Put(Mail::Wire::Compose(Letter));
		Fetch();
	}
	// What became of each letter: "state from subject", the oldest first.
	static std::vector<std::string> Received()
	{
		std::vector<std::string> Out;
		AsSystem([&](Strata::FEnv& Env)
		{
			for (const Strata::FRecordset&& One : Strata::Base::Search(Env.Sudo()["mail.received"], Strata::FDomain().OrderBy("id")))
			{
				Out.push_back(std::string(One.Get("state").AsStr()) + " " + std::string(One.Get("email_from").AsStr()) + " " + std::string(One.Get("subject").AsStr()));
			}
		});
		return Out;
	}
};
