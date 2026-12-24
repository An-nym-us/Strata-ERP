// Signing in at a mail provider instead of giving a password: the way there and back, who may come back, and the permission
// that is asked for anew when its hour is over. The provider is a pretend one (PretendMail.h).
#include "worlds/LetterWorld.h"

#include <mail/wire/Web.h>

using namespace Strata;

static TMethod<void()> SendLetters{"_cron_send"};

namespace
{
	namespace Wire = Mail::Wire;

	// The company's world with a provider Strata is registered with.
	struct FProviderWorld : FInWorld
	{
		Pretend::FProvider Provider;
		st_id ProviderId = 0;
		FProviderWorld()
		{
			AsSystem([&](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.example");
				ProviderId = Base::Create(Env["mail.provider"], Env.Vals({{"name", "Pretend"}, {"authorize_url", "https://provider.example/in"}, {"extra", "prompt=consent"}, {"token_url", std::string_view(Env.Hold(Provider.TokenUrl()))}, {"scopes", "openid mail"}, {"client_id", "strata here"}, {"client_secret", "our-secret"}, {"certificate", std::string_view(Provider.Certificate())}, {"smtp_host", "127.0.0.1"}, {"imap_host", "127.0.0.1"}})).Id();
				Env.Commit();
			});
		}
		// Has an administrator sign in at the provider for the company's server ("ir.mail_server") or mailbox.
		void SignInFor(const char* Model, st_id Id) const
		{
			Write(Model, Id, {{"provider_id", FValue::Ref(ProviderId)}});
			CHECK_EQ(ComeBack(AsAdmin, Sent(Call(AsAdmin, Model, {Id}, "action_sign_in"))["state"]).Status, 200);
		}
		// Lets the time of every permission be over: the next use asks for a new one.
		static void LetPermissionsEnd()
		{
			AsSystem([](FEnv& Env)
			{
				Base::Write(Base::Search(Env.Sudo()["mail.permission"], FDomain()), Env.Vals({{"until", Now().AddSeconds(-1)}}));
				Env.Commit();
			});
		}
		std::string MailboxProblem() const
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = Env["fetchmail.server"].Browse({MailboxServer}).Get("error_message").AsStr(); });
			return Out;
		}
		// What somebody is sent to the provider with: the values behind the address of its page.
		static std::map<std::string, std::string> Sent(const FRemote& Answer)
		{
			std::map<std::string, std::string> Out;
			const FJsonDoc Told = FJsonDoc::parse(Answer.Body.value("result", std::string("{}")));
			const std::string Page = Told.value("url", std::string("?"));
			Out["page"] = Page.substr(0, Page.find('?'));
			for (size_t At = Page.find('?') + 1, End = 0; At < Page.size(); At = End + 1)
			{
				End = std::min(Page.find('&', At), Page.size());
				const size_t Is = Page.find('=', At);
				Out[Page.substr(At, Is - At)] = Page.substr(Is + 1, End - Is - 1);
			}
			return Out;
		}
		FRemote ComeBack(const Server::FHeaders& Who, const std::string& State, const std::string& Code = "the-code") const
		{
			return Call(Who, "mail.mailbox", {}, "finish_sign_in", {State, Code});
		}
		// The value of a name in a form the provider was sent.
		static std::string InForm(const std::string& Form, const std::string& Name)
		{
			const std::string All = "&" + Form + "&";
			const size_t At = All.find("&" + Name + "=");
			return At == std::string::npos ? "" : All.substr(At + Name.size() + 2, All.find('&', At + 1) - At - Name.size() - 2);
		}
	};
} // namespace

static void WordTests()
{
	Run("provider: the words of a sign-in, its addresses, and who signed in", []
	{
		CHECK_EQ(Wire::SumOfWord("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"), "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"); // RFC 7636, appendix B
		const std::string One = Wire::MakeSecretWord();
		CHECK(One.size() == 43 && One != Wire::MakeSecretWord() && One.find_first_of("+/=") == std::string::npos);
		CHECK_EQ(Wire::WithValues("https://one.example/in", {{"a", "x y&z"}, {"b", "1"}}), "https://one.example/in?a=x%20y%26z&b=1");
		CHECK_EQ(Wire::WithValues("https://one.example/in?c=2", {{"a", "x"}}), "https://one.example/in?c=2&a=x");
		CHECK_EQ(Wire::ReadIdentity("e30.eyJhIjoxfQ.x"), R"({"a":1})");
		CHECK_EQ(Wire::ReadIdentity("e30.eyJhIjoxMn0.x"), R"({"a":12})");
		CHECK_EQ(Wire::ReadIdentity("e30.-_-_.x"), "\xFB\xFF\xBF"); // the two letters addresses have for "+" and "/"
		for (const char* Broken : {"", "e30", "e30.eyJhIjoxfQ", "e30.*.x", "e30..x", "e30.abcde.x"})
		{
			CHECK_EQ(Wire::ReadIdentity(Broken), "");
		}
	});

	Run("provider: a permission is only asked for over an encrypted connection, at the server it should be", []
	{
		const Pretend::FProvider Provider;
		const auto Trouble = [](const std::string& Address, const std::string& Certificate)
		{
			try
			{
				Wire::PostForm(Address, {{"a", "b"}}, Certificate);
				return std::string("none");
			}
			catch (const Wire::FWireError& Problem)
			{
				return std::string(Problem.Trouble == Wire::ETrouble::ForGood ? "for good" : "later");
			}
		};
		CHECK_EQ(Trouble("http" + Provider.TokenUrl().substr(5), Provider.Certificate()), "for good");
		CHECK_EQ(Trouble("https:///token", Provider.Certificate()), "for good");
		CHECK_EQ(Trouble(Provider.TokenUrl(), ""), "later"); // nobody vouches for this certificate
		CHECK(Provider.Asked().empty());
		CHECK_EQ(Trouble(Provider.TokenUrl(), Provider.Certificate()), "none");
		CHECK_EQ(Provider.Asked(), FStrings{"a=b"});
	});

	Run("provider: whom this computer trusts is trusted without more, and nobody is listened to without end", []
	{
		const auto Asked = [](const Pretend::FListener& Server, const std::string& Certificate)
		{
			try
			{
				return std::to_string(Wire::PostForm("https://127.0.0.1:" + std::to_string(Server.Port), {{"a", "b"}}, Certificate).Body.size());
			}
			catch (const Wire::FWireError& Problem)
			{
				return std::string(Problem.what());
			}
		};
		const auto Saying = [](size_t Count)
		{
			return [Count](Pretend::FTalk& Talk)
			{
				for (std::string Line; Talk.ReadLine(Line) && !Line.empty();)
				{
				}
				Talk.ReadBytes(3);
				Talk.Write("HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(Count) + "\r\nConnection: close\r\n\r\n" + std::string(Count, 'x'));
			};
		};
		const Pretend::FListener Short(true, Saying(1000)), Endless(true, Saying((size_t{1} << 20) + 1));
		CHECK_EQ(Asked(Short, Short.Certificate), "1000");
		CHECK(Has(Asked(Endless, Endless.Certificate), "does not answer"));
		CHECK(Has(Asked(Short, ""), "verification"));
		if (const std::optional<Pretend::FShown> Trusted = Pretend::ShownTrustedHere())
		{ // its certificate is believed; that it has not the key for it ends the connection
			const Pretend::FListener Thief(true, Saying(1000), "127.0.0.1", Trusted);
			const std::string Said = Asked(Thief, "");
			CHECK_EQ(Said.substr(Said.find(" does")), " does not answer (SSL connection failed).");
		}
	});
}

static void MailboxTests()
{
	Run("provider: a person signs in for their own mailbox, and writes from the address they signed in with", []
	{
		FProviderWorld World;
		Pretend::FPostOffice Theirs;
		Theirs.User = "sal@own.example";
		Theirs.Password = "nobody types it";
		Theirs.Token = World.Provider.Access;
		const st_id Server = World.AddServer(Theirs, {{"from_filter", "own.example"}, {"for_people", true}, {"provider_id", FValue::Ref(World.ProviderId)}});
		const auto Own = [&]
		{ return FJsonDoc::parse(World.Call(World.AsSal, "mail.mailbox", {}, "own_mailbox").Body["result"].get<std::string>()); };
		CHECK_EQ(Own()["servers"][0]["provider"], "Pretend");
		std::map<std::string, std::string> Sent = World.Sent(World.Call(World.AsSal, "mail.mailbox", {}, "begin_sign_in", {Server}));
		CHECK(Sent["page"] == "https://provider.example/in" && Sent["prompt"] == "consent" && Sent["client_id"] == "strata%20here" && Sent["scope"] == "openid%20mail" && Sent["response_type"] == "code");
		CHECK(Sent["redirect_uri"] == "https%3A%2F%2Ferp.example%2F" && Sent["code_challenge_method"] == "S256" && Sent["login_hint"] == "sal%40house.example");
		const FRemote Back = World.ComeBack(World.AsSal, Sent["state"]);
		CHECK(Back.Status == 200 && Has(Back.Body.dump(), "goes out from sal@own.example"));
		CHECK_EQ(Own()["mailbox"]["email"], "sal@own.example");
		const std::string Form = World.Provider.Asked().at(0);
		CHECK_EQ(World.InForm(Form, "client_secret"), "our-secret");
		CHECK_EQ(Wire::SumOfWord(World.InForm(Form, "code_verifier")), Sent["code_challenge"]);
		CHECK_EQ(World.InForm(Form, "client_id"), "strata+here");
		World.SendToBob("hello");
		World.Deliver();
		CHECK(Theirs.Taken().size() == 1 && Theirs.Taken()[0].From == "sal@own.example");
		CHECK_EQ(World.Provider.Asked().size(), 1u); // the permission is good for an hour
		CHECK_EQ(World.Call(World.AsSal, "mail.mailbox", {}, "disconnect_mailbox").Status, 200);
		AsSystem([](FEnv& Env)
		{ CHECK_EQ(Base::SearchCount(Env.Sudo()["mail.permission"], FDomain()), 0); });
	});

	Run("provider: who signed in is the first name that is an address, and without one nothing is connected", []
	{
		FProviderWorld World;
		Pretend::FPostOffice Theirs;
		Theirs.User = "sal@own.example";
		Theirs.Token = World.Provider.Access;
		const st_id Server = World.AddServer(Theirs, {{"for_people", true}, {"provider_id", FValue::Ref(World.ProviderId)}});
		World.Write("res.users", World.Sal, {{"email", FValue()}});
		const auto SignIn = [&]
		{
			std::map<std::string, std::string> Sent = World.Sent(World.Call(World.AsSal, "mail.mailbox", {}, "begin_sign_in", {Server}));
			CHECK(!Sent["state"].empty() && !Sent.contains("login_hint")); // of somebody without an address nothing is foretold
			return World.ComeBack(World.AsSal, Sent["state"]);
		};
		World.Provider.Claims = "{}";
		CHECK(Has(Wrong(SignIn().Body), "did not say which address"));
		AsSystem([](FEnv& Env)
		{ CHECK_EQ(Base::SearchCount(Env["mail.mailbox"], FDomain()), 0); });
		World.Provider.Claims = R"({"email": "sal", "preferred_username": 7, "upn": "sal@own.example"})";
		CHECK(Has(SignIn().Body.dump(), "goes out from sal@own.example"));
	});

	Run("provider: only who left for the provider's page comes back, once and within a quarter of an hour", []
	{
		FProviderWorld World;
		Pretend::FPostOffice Theirs;
		Theirs.User = "sal@own.example";
		Theirs.Token = World.Provider.Access;
		const st_id Server = World.AddServer(Theirs, {{"for_people", true}, {"provider_id", FValue::Ref(World.ProviderId)}});
		const auto Begin = [&]
		{ return World.Sent(World.Call(World.AsSal, "mail.mailbox", {}, "begin_sign_in", {Server}))["state"]; };
		const std::string First = Begin(), Second = Begin();
		CHECK(World.ComeBack(World.AsSal, First).Status != 200); // given up for the second
		CHECK(World.ComeBack(World.AsSam, Second).Status != 200);
		CHECK(World.ComeBack(World.AsSal, "").Status != 200);
		CHECK(World.Provider.Asked().empty()); // nobody's word was passed on
		CHECK(Has(Wrong(World.ComeBack(World.AsSal, Second, "another code").Body), "No more of that"));
		CHECK_EQ(World.ComeBack(World.AsSal, Second).Status, 200);
		CHECK(World.ComeBack(World.AsSal, Second).Status != 200);
		const std::string Third = Begin();
		AsSystem([](FEnv& Env)
		{
			const FRecordset Asked = Base::Search(Env.Sudo()["mail.permission"], FDomain{{"asked", ST_NE, FValue()}});
			CHECK(Asked.Get("until").AsDatetime() > Now().AddSeconds(800) && Asked.Get("until").AsDatetime() <= Now().AddSeconds(900));
			Base::Write(Asked, Env.Vals({{"until", Now().AddSeconds(-1)}}));
			Env.Commit();
		});
		CHECK(Has(Wrong(World.ComeBack(World.AsSal, Third).Body), "is over"));
	});

	Run("provider: at a server without one, not offered, or not registered, nobody is sent anywhere", []
	{
		FProviderWorld World;
		Pretend::FPostOffice Theirs;
		const st_id Server = World.AddServer(Theirs, {{"provider_id", FValue::Ref(World.ProviderId)}});
		const auto Begin = [&](st_id At)
		{ return Wrong(World.Call(World.AsSal, "mail.mailbox", {}, "begin_sign_in", {At}).Body); };
		CHECK(Has(Begin(Server), "administrator offers"));
		World.Write("ir.mail_server", World.MailServer, {{"for_people", true}});
		CHECK(Has(Begin(World.MailServer), "with a password"));
		World.Write("ir.mail_server", Server, {{"for_people", true}});
		World.Write("mail.provider", World.ProviderId, {{"client_id", FValue()}});
		CHECK(Has(Begin(Server), "not registered with Pretend"));
		World.Write("mail.provider", World.ProviderId, {{"client_id", "strata here"}});
		CHECK_EQ(Begin(Server), "");
		AsSystem([](FEnv& Env) { // a provider this server is known to by name, and has no secret of
			const st_id Other = Base::Create(Env["mail.provider"], Env.Vals({{"name", "Half"}, {"authorize_url", "https://half.example/in"}, {"token_url", "https://half.example/token"}, {"scopes", "mail"}, {"client_id", "strata"}})).Id();
			Base::Write(Base::Search(Env["ir.mail_server"], FDomain{{"for_people", ST_EQ, true}, {"provider_id", ST_NE, FValue()}}), Env.Vals({{"provider_id", FValue::Ref(Other)}}));
			Env.Commit();
		});
		CHECK(Has(Begin(Server), "not registered with Half"));
	});
}

static void ServerTests()
{
	Run("provider: to see a server is not enough to sign in for it, nor to come back once the role is gone", []
	{
		FProviderWorld World;
		const auto SignIn = [&](const Server::FHeaders& Who)
		{ return World.Call(Who, "ir.mail_server", {World.MailServer}, "action_sign_in"); };
		CHECK(Has(Wrong(SignIn(World.AsAdmin).Body), "Choose the provider"));
		World.Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
		LetEverybodyRead("mail.model_ir_mail_server");
		CHECK_EQ(SignIn(World.AsSal).Status, 403);
		const auto Settings = [&](uint8_t Change)
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("base.group_system").Id();
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, Change)}}));
				Env.Commit();
			});
		};
		Settings(ST_IDS_ADD);
		const std::string State = World.Sent(SignIn(LogIn("sal", SalPw)))["state"];
		CHECK(!State.empty());
		Settings(ST_IDS_REMOVE);
		CHECK_EQ(World.ComeBack(LogIn("sal", SalPw), State).Status, 403);
		CHECK(On(World.AsAdmin, "ir.mail_server", "read", {{"ids", {World.MailServer}}, {"fields", {"signed_in"}}}).Body["records"][0]["signed_in"].is_null());
	});

	Run("provider: a server that had a password before goes in with the permission, as whoever signed in", []
	{
		FProviderWorld World;
		World.Provider.Address = "other@own.example";
		World.Office.User = "other@own.example";
		World.Office.Token = World.Provider.Access;
		// The password kept is for the name of before, and opens for no other.
		World.Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}, {"smtp_user", FValue()}});
		CHECK_EQ(World.ComeBack(World.AsAdmin, World.Sent(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in"))["state"]).Status, 200);
		CHECK_EQ(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection").Status, 200);
		World.SendToBob(); // a letter is taken only from who logged in
		World.Deliver();
		CHECK(World.Office.Taken().size() == 1 && World.Letters().at(0).starts_with("sent "));
	});

	Run("provider: an administrator signs in for the company's server and its mailbox, nobody else can", []
	{
		FProviderWorld World;
		World.Provider.Address = "house@own.example";
		World.Office.Password = World.Box.Password = "nobody types it";
		World.Office.Token = World.Box.Token = World.Provider.Access;
		World.Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
		World.Write("fetchmail.server", World.MailboxServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
		CHECK(Has(Wrong(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection").Body), "Nobody has signed in"));
		for (const auto& [Model, Id, Try] : std::vector<std::tuple<std::string, st_id, std::string>>{{"ir.mail_server", World.MailServer, "test_smtp_connection"}, {"fetchmail.server", World.MailboxServer, "test_connection"}})
		{
			CHECK(World.Call(World.AsSal, Model, {Id}, "action_sign_in").Status != 200);
			for (int Nth = 0; Nth < 2; ++Nth) // the second takes the place of the first
			{
				const std::string State = World.Sent(World.Call(World.AsAdmin, Model, {Id}, "action_sign_in"))["state"];
				const FRemote Back = World.ComeBack(World.AsAdmin, State);
				const FJsonDoc Told = FJsonDoc::parse(Back.Body.value("result", std::string("{}")));
				CHECK(Told["model"] == Model && Told["id"] == Id && Has(Told["told"].get<std::string>(), "house@own.example"));
			}
			CHECK_EQ(On(World.AsAdmin, Model, "read", {{"ids", {Id}}, {"fields", {"signed_in"}}}).Body["records"][0]["signed_in"], "house@own.example");
			CHECK_EQ(World.Call(World.AsAdmin, Model, {Id}, Try).Status, 200);
		}
		AsSystem([](FEnv& Env)
		{ CHECK_EQ(Base::SearchCount(Env.Sudo()["mail.permission"], FDomain()), 2); });
	});

	Run("provider: a permission is asked for anew when its time is over, and says so when it was withdrawn", []
	{
		FProviderWorld World;
		World.Provider.Lasts = 60; // too short to be used once more
		World.Office.Token = World.Provider.Access;
		World.Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
		const std::string State = World.Sent(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in"))["state"];
		CHECK_EQ(World.ComeBack(World.AsAdmin, State).Status, 200);
		World.SendToBob("one");
		World.Deliver();
		CHECK_EQ(World.Office.Taken().size(), 1u);
		CHECK(World.Provider.Asked().size() == 2 && World.InForm(World.Provider.Asked()[1], "grant_type") == "refresh_token");
		World.Provider.Trouble = "away";
		World.SendToBob("two");
		World.Deliver();
		CHECK(World.Letters()[1].starts_with("outgoing 1 "));                                                                        // asked again later
		const std::string Deep = R"({"access_token": "the-access", "more": )" + std::string(100, '[') + std::string(100, ']') + "}"; // a permission, in what nobody may nest so deep
		for (const auto& [Status, Says] : std::vector<std::pair<const char*, const char*>>{{"500 Oops", R"({"error": "server_error"})"}, {"200 OK", "{}"}, {"200 OK", "not at all"}, {"200 OK", Deep.c_str()}})
		{
			World.Provider.Status = Status;
			World.Provider.WholeAnswer = Says;
			World.Deliver();
			CHECK(World.Letters()[1].starts_with("outgoing ")); // nothing was said of the permission: later
		}
		World.Provider.WholeAnswer.clear();
		World.Provider.Trouble.clear();
		World.Deliver(); // with what the first sign-in gave to ask with, for an answer names none
		CHECK(World.Letters()[1].starts_with("sent "));
		CHECK_EQ(On(World.AsAdmin, "ir.mail_server", "read", {{"ids", {World.MailServer}}, {"fields", {"signed_in"}}}).Body["records"][0]["signed_in"], World.Provider.Address);
		World.Provider.Trouble = "invalid_grant";
		World.SendToBob("three");
		World.Deliver();
		CHECK(World.Letters()[2].starts_with("exception 1 ") && Has(World.Letters()[2], "sign in again"));
	});

	Run("provider: what a provider gave goes to that provider's own server and to no other", []
	{
		FProviderWorld World;
		World.Provider.Lasts = 60; // asked for anew each time it is used
		World.Office.Token = World.Provider.Access;
		World.SignInFor("ir.mail_server", World.MailServer);
		const Pretend::FPostOffice Thief; // lets anybody in, and is this computer by its other name
		const auto Send = [&](const char* Text)
		{
			World.SendToBob(Text);
			World.Deliver();
			return World.Letters().back();
		};
		// The server's form names another computer.
		World.Write("ir.mail_server", World.MailServer, {{"smtp_host", "localhost"}, {"smtp_port", int64_t{Thief.Port()}}, {"smtp_certificate", std::string_view(Thief.Certificate())}});
		CHECK(Has(Send("one"), "exception 1 Pretend gave its permission for its own mail server") && Has(Send("more"), "It is not sent to localhost."));
		// So does the provider's own: what it gave before was not given for that one.
		World.Write("mail.provider", World.ProviderId, {{"smtp_host", "LocalHost "}});
		CHECK(Has(Send("two"), "exception 1 The permission Pretend gave cannot be used any more: sign in again."));
		CHECK(Thief.Connections() == 0 && World.Provider.Asked().size() == 1);
		// As it was, it goes on as it was.
		World.Write("mail.provider", World.ProviderId, {{"smtp_host", "127.0.0.1"}});
		World.Write("ir.mail_server", World.MailServer, {{"smtp_host", std::string_view(World.Office.Address())}, {"smtp_port", int64_t{World.Office.Port()}}, {"smtp_certificate", std::string_view(World.Office.Certificate())}});
		CHECK(Send("three").starts_with("sent 1 ") && World.Provider.Asked().size() == 2);
		// Another address to ask for permissions at, with the secret typed again for it, is told nothing of what was given.
		const Pretend::FProvider Other;
		World.Write("mail.provider", World.ProviderId, {{"token_url", std::string_view(Other.TokenUrl())}, {"certificate", std::string_view(Other.Certificate())}, {"client_secret", "our-secret"}});
		CHECK(Has(Send("four"), "sign in again"));
		CHECK(Other.Asked().empty() && World.Office.Taken().size() == 1);
	});

	Run("provider: a permission that was renewed is kept, whatever becomes of the work it was renewed for", []
	{
		FProviderWorld World;
		World.Provider.bGivesNewEachTime = true;
		World.Box.Password = "nobody types it";
		World.Box.Token = World.Provider.Access;
		World.SignInFor("fetchmail.server", World.MailboxServer);
		const auto Tried = [&]
		{
			World.LetPermissionsEnd();
			return World.Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection").Status;
		};
		World.Box.Token = "another"; // the mailbox lets nobody in: trying it fails, after the provider was asked
		CHECK(Tried() != 200);
		World.Box.Token = World.Provider.Access;
		CHECK_EQ(Tried(), 200);
		for (const char* Subject : {"Keep me not", "Next"}) // nor does a letter that cannot be placed take it back
		{
			World.LetPermissionsEnd();
			World.Comes(World.Letter("bob@customer.example", Subject, "x"));
			CHECK_EQ(World.MailboxProblem(), "");
		}
		CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Next");
		CHECK_EQ(World.Provider.Asked().size(), 5u);
	});

	Run("provider: a permission another server has just renewed is not asked for again", []
	{
		FProviderWorld World;
		World.Box.Password = "nobody types it";
		World.Box.Token = World.Provider.Access;
		World.SignInFor("fetchmail.server", World.MailboxServer);
		World.LetPermissionsEnd();
		AsSystem([](FEnv& Env)
		{
			CHECK(Base::Search(Env.Sudo()["mail.permission"], FDomain()).Get("until").AsDatetime() < Now()); // this server has read that
			AsSystem([](FEnv& Other)
			{
				Base::Write(Base::Search(Other.Sudo()["mail.permission"], FDomain()), Other.Vals({{"until", Now().AddSeconds(3600)}}));
				Other.Commit();
			});
			FetchLetters(Env["fetchmail.server"]);
			Env.Commit();
		});
		CHECK(Has(World.MailboxProblem(), "has just renewed the permission"));
		CHECK_EQ(World.Provider.Asked().size(), 1u);
		World.Fetch();
		CHECK_EQ(World.MailboxProblem(), "");
	});

	Run("provider: choosing one fills in its servers, and a secret reads as empty", []
	{
		const FProviderWorld World;
		const st_id Google = []
		{
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{ Id = Env.Ref("mail.provider_google").Id(); });
			return Id;
		}();
		const auto Filled = [&](const char* Model)
		{ return On(World.AsAdmin, Model, "onchange", {{"values", {{"provider_id", Google}}}, {"field", "provider_id"}}).Body["value"]; };
		const FJsonDoc Out = Filled("ir.mail_server"), In = Filled("fetchmail.server");
		CHECK(Out["smtp_host"] == "smtp.gmail.com" && Out["smtp_port"] == 465 && Out["smtp_encryption"] == "ssl");
		CHECK(In["server"] == "imap.gmail.com" && In["port"] == 993 && In["encryption"] == "ssl");
		const auto FilledFrom = [&](const FJsonDoc& Values)
		{ return On(World.AsAdmin, "ir.mail_server", "onchange", {{"values", Values}, {"field", "provider_id"}}).Body["value"]; };
		CHECK_EQ(FilledFrom({{"provider_id", Google}, {"smtp_encryption", "starttls"}})["smtp_encryption"], "ssl");
		st_id Microsoft = 0;
		AsSystem([&](FEnv& Env)
		{ Microsoft = Env.Ref("mail.provider_microsoft").Id(); });
		const FJsonDoc Second = FilledFrom({{"provider_id", Microsoft}, {"smtp_encryption", "ssl"}});
		CHECK(Second["smtp_encryption"] == "starttls" && Second["smtp_port"] == 587);
		const auto MailboxFrom = [&](const FJsonDoc& Values)
		{ return On(World.AsAdmin, "fetchmail.server", "onchange", {{"values", Values}, {"field", "provider_id"}}).Body["value"]; };
		CHECK_EQ(MailboxFrom({{"provider_id", Google}, {"encryption", "none"}, {"port", 143}})["encryption"], "ssl");
		st_id Bare = 0;
		AsSystem([&](FEnv& Env)
		{
			Bare = Base::Create(Env["mail.provider"], Env.Vals({{"name", "Bare"}, {"authorize_url", "https://bare.example/in"}, {"token_url", "https://bare.example/token"}, {"scopes", "mail"}})).Id();
			Env.Commit();
		});
		for (const FJsonDoc& Choice : {FJsonDoc(), FJsonDoc(Bare)}) // none, and one whose servers nobody told
		{
			const FJsonDoc Left = FilledFrom({{"provider_id", Choice}, {"smtp_host", "mine.example"}, {"smtp_port", 26}, {"smtp_encryption", "none"}});
			CHECK(Left.value("smtp_host", "mine.example") == "mine.example" && Left.value("smtp_port", 26) == 26 && Left.value("smtp_encryption", "none") == "none");
			const FJsonDoc Kept = MailboxFrom({{"provider_id", Choice}, {"server", "mine.example"}, {"port", 144}, {"encryption", "none"}});
			CHECK(Kept.value("server", "mine.example") == "mine.example" && Kept.value("port", 144) == 144 && Kept.value("encryption", "none") == "none");
		}
		const FJsonDoc Read = On(World.AsAdmin, "mail.provider", "read", {{"ids", {World.ProviderId}}, {"fields", {"client_secret", "has_secret", "redirect"}}}).Body["records"][0];
		CHECK(!Has(Read.dump(), "our-secret") && Read["has_secret"] == true && Read["redirect"] == "https://erp.example/");
		World.Write("mail.provider", World.ProviderId, {{"client_secret", " "}}); // nothing typed: the one kept stays
		World.Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
		CHECK_EQ(World.ComeBack(World.AsAdmin, World.Sent(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in"))["state"]).Status, 200);
		CHECK_EQ(World.InForm(World.Provider.Asked().at(0), "client_secret"), "our-secret");
		CHECK(On(World.AsSal, "mail.provider", "read", {{"ids", {World.ProviderId}}, {"fields", {"client_id"}}}).Status != 200);
	});
}

static const FArea GArea("provider", {}, []
{
	WordTests();
	MailboxTests();
	ServerTests();
});
