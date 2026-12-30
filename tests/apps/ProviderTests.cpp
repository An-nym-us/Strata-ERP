// Signing in at a mail provider instead of giving a password: the way there and back, who may come back, and the permission
// that is asked for anew when its hour is over. The provider is a pretend one (PretendMail.h).
#include "access/AgentLimits.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "mail/wire/Connection.h"
#include "records/Environment.h"
#include "worlds/LetterWorld.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendMail.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <base/models/ir_secret.h>

#include <mail/wire/Web.h>

using namespace Strata;

static constexpr TMethod<std::string_view()> TestConnection{"test_connection"};

namespace
{
	namespace Wire = Mail::Wire;

	// The company's world with a provider Strata is registered with.
	struct FProviderWorld : FInWorld
	{
		Pretend::FProvider Provider{};
		st_id ProviderId = 0;
		FProviderWorld() noexcept(false)
		{
			AsSystem([&](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://erp.example");
				ProviderId = Base::Create(Env["mail.provider"], Env.Vals({{"name", "Pretend"}, {"authorize_url", "https://provider.example/in"}, {"extra", "prompt=consent"}, {"token_url", Env.Hold(Provider.TokenUrl())}, {"scopes", "openid mail"}, {"client_id", "strata here"}, {"client_secret", "our-secret"}, {"certificate", std::string_view(Provider.Certificate())}, {"smtp_host", "127.0.0.1"}, {"imap_host", "127.0.0.1"}})).Id();
				Env.Commit();
			});
		}
		FProviderWorld(const FProviderWorld&) = delete;
		FProviderWorld& operator=(const FProviderWorld&) = delete;
		FProviderWorld(FProviderWorld&&) = delete;
		FProviderWorld& operator=(FProviderWorld&&) = delete;
		~FProviderWorld() = default;
		// Has an administrator sign in at the provider for the company's server ("ir.mail_server") or mailbox.
		void SignInFor(const char* Model, st_id Id) const
		{
			Write(Model, Id, {{"provider_id", FValue::Ref(ProviderId)}});
			CHECK_EQ(ComeBack(AsAdmin, Sent(Call(AsAdmin, Model, {Id}, "action_sign_in")).at("state")).Status, 200);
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
		static FRemote ComeBack(const Server::FHeaders& Who, const std::string& State, const std::string& Code = "the-code")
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

	void WordTests()
	{
		Run("provider: the words of a sign-in, its addresses, and who signed in", []
		{
			CHECK_EQ(Wire::SumOfWord("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"), "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"); // RFC 7636, appendix B
			const std::string One = Wire::MakeSecretWord();
			CHECK(One.size() == 43 && One != Wire::MakeSecretWord() && One.find_first_of("+/=") == std::string::npos);
			CHECK_EQ(Wire::WithValues("https://one.example/in", {{"a", "x y&z"}, {"b", "1"}}), "https://one.example/in?a=x%20y%26z&b=1");
			CHECK_EQ(Wire::WithValues("https://one.example/in?c=2", {{"a", "x"}}), "https://one.example/in?c=2&a=x");
			for (const auto& [Address, Host] : std::vector<std::pair<const char*, const char*>>{{"https://One.Example/in?a=b", "one.example"}, {"https://one.example", "one.example"}, {"https://one.example.:8443?x", "one.example"}, {"https://one.example#x", "one.example"}, {"https://127.0.0.1:1/", "127.0.0.1"}})
			{
				CHECK_EQ(Wire::HostOfPage(Address), Host);
			}
			for (const char* Odd : {"", "one.example", "http://one.example/", "https://", "https:///in", "https://one@two.example/", "https://one:pw@two.example/", "https://one.example\\@two.example/", "https://one.example/ x", "https://one\n.example/", "https://one.example:8o/", "https://one%2eexample/", "https://.example/", "https://one..example/", "https://one.example../", "https://\xC3\xBC.example/", "https://[::1]/"})
			{
				CHECK_EQ(Wire::HostOfPage(Odd), "");
			}
			const auto Known = [](std::string_view Host)
			{
				const Wire::FKnownProvider* Found = Wire::KnownProviderOf(Host);
				return Found ? Found->Name : "";
			};
			CHECK(Known("accounts.google.com") == "Google" && Known("google.com") == "Google" && Known("oauth2.googleapis.com") == "Google");
			CHECK(Known("login.microsoftonline.com") == "Microsoft" && Known("evilgoogle.com").empty() && Known("google.com.evil.example").empty() && Known("").empty() && Known(".com").empty());
			CHECK(Known("script.google.com") == "Google" && Known("any.servicebus.windows.net") == "Microsoft"); // known, to be refused
			CHECK(Known("login.live.com") == "Microsoft" && Known("www.googleapis.com") == "Google");            // the last that each is known by
			CHECK(Wire::KnownProviderOf("google.com")->MailServers.contains("imap.googlemail.com") && Wire::KnownProviderOf("live.com")->MailServers.contains("imap-mail.outlook.com"));
			const auto IsTenant = [](const std::string& Name)
			{ return Wire::IsKnownPage("https://login.example/" + Name + "/token", "https://login.example/*/token"); };
			CHECK(IsTenant("common") && IsTenant("Own-1.example") && IsTenant("a"));
			for (const char* Odd : {"", ".", "..", "a/b", "a?b", "a#b", "a%2Fb", "a@b", "a b"})
			{
				CHECK(!IsTenant(Odd));
			}
			CHECK(Wire::IsKnownPage("https://one.example/in", "https://one.example/in") && !Wire::IsKnownPage("https://one.example/in/", "https://one.example/in") && !Wire::IsKnownPage("https://one.example/in?a=b", "https://one.example/in"));
			CHECK(!Wire::IsKnownPage("https://login.example/token", "https://login.example/*/token") && !Wire::IsKnownPage("https://other.example/a/token", "https://login.example/*/token") && !Wire::IsKnownPage("https://login.example/a/tokens", "https://login.example/*/token"));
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
					return std::string(Problem.Trouble() == Wire::ETrouble::ForGood ? "for good" : "later");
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
					return Problem.Reason();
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
			const Pretend::FListener Short(true, Saying(1000));
			const Pretend::FListener Endless(true, Saying((size_t{1} << 20U) + 1));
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

	void MailboxTests()
	{
		Run("provider: a person signs in for their own mailbox, and writes from the address they signed in with", []
		{
			FProviderWorld World;
			Pretend::FPostOffice Theirs;
			Theirs.User = "sal@own.example";
			Theirs.Password = "nobody types it";
			Theirs.Token = World.Provider.Access;
			const st_id Server = FProviderWorld::AddServer(Theirs, {{"from_filter", "own.example"}, {"for_people", true}, {"provider_id", FValue::Ref(World.ProviderId)}});
			const auto Own = [&]
			{ return FJsonDoc::parse(FProviderWorld::Call(World.AsSal, "mail.mailbox", {}, "own_mailbox").Body.at("result").get<std::string>()); };
			CHECK_EQ(Own()["servers"][0]["provider"], "Pretend");
			std::map<std::string, std::string> Sent = FProviderWorld::Sent(FProviderWorld::Call(World.AsSal, "mail.mailbox", {}, "begin_sign_in", {Server}));
			CHECK(Sent["page"] == "https://provider.example/in" && Sent["prompt"] == "consent" && Sent["client_id"] == "strata%20here" && Sent["scope"] == "openid%20mail" && Sent["response_type"] == "code");
			CHECK(Sent["redirect_uri"] == "https%3A%2F%2Ferp.example%2F" && Sent["code_challenge_method"] == "S256" && Sent["login_hint"] == "sal%40house.example");
			const FRemote Back = FProviderWorld::ComeBack(World.AsSal, Sent["state"]);
			CHECK(Back.Status == 200 && Has(Back.Body.dump(), "goes out from sal@own.example"));
			CHECK_EQ(Own()["mailbox"]["email"], "sal@own.example");
			const std::string Form = World.Provider.Asked().at(0);
			CHECK_EQ(World.InForm(Form, "client_secret"), "our-secret");
			CHECK_EQ(Wire::SumOfWord(World.InForm(Form, "code_verifier")), Sent["code_challenge"]);
			CHECK_EQ(World.InForm(Form, "client_id"), "strata+here");
			World.SendToBob("hello");
			FProviderWorld::Deliver();
			CHECK(Theirs.Taken().size() == 1 && Theirs.Taken().at(0).From == "sal@own.example");
			CHECK_EQ(World.Provider.Asked().size(), 1U); // the permission is good for an hour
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
			const st_id Server = FProviderWorld::AddServer(Theirs, {{"for_people", true}, {"provider_id", FValue::Ref(World.ProviderId)}});
			FProviderWorld::Write("res.users", World.Sal, {{"email", FValue()}});
			const auto SignIn = [&]
			{
				std::map<std::string, std::string> Sent = FProviderWorld::Sent(FProviderWorld::Call(World.AsSal, "mail.mailbox", {}, "begin_sign_in", {Server}));
				CHECK(!Sent["state"].empty() && !Sent.contains("login_hint")); // of somebody without an address nothing is foretold
				return FProviderWorld::ComeBack(World.AsSal, Sent["state"]);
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
			const st_id Server = FProviderWorld::AddServer(Theirs, {{"for_people", true}, {"provider_id", FValue::Ref(World.ProviderId)}});
			const auto Begin = [&]
			{ return FProviderWorld::Sent(FProviderWorld::Call(World.AsSal, "mail.mailbox", {}, "begin_sign_in", {Server}))["state"]; };
			const std::string First = Begin();
			const std::string Second = Begin();
			CHECK(World.ComeBack(World.AsSal, First).Status != 200); // given up for the second
			CHECK(World.ComeBack(World.AsSam, Second).Status != 200);
			CHECK(World.ComeBack(World.AsSal, "").Status != 200);
			CHECK(World.Provider.Asked().empty()); // nobody's word was passed on
			const std::string Refused = Wrong(FProviderWorld::ComeBack(World.AsSal, Second, "another code").Body);
			CHECK(Has(Refused, "It said: invalid_grant") && !Has(Refused, "No more of that")); // which error it is, none of its words (719)
			CHECK_EQ(World.ComeBack(World.AsSal, Second).Status, 200);
			CHECK(World.ComeBack(World.AsSal, Second).Status != 200);
			const std::string Third = Begin();
			AsSystem([](FEnv& Env)
			{
				const FRecordset Asked = Base::Search(Env.Sudo()["mail.permission"], FDomain{{.Field = "asked", .OperatorCode = ST_NE, .Value = FValue()}});
				CHECK(Asked.Get("until").AsDatetime() > Now().AddSeconds(800) && Asked.Get("until").AsDatetime() <= Now().AddSeconds(900));
				Base::Write(Asked, Env.Vals({{"until", Now().AddSeconds(-1)}}));
				Env.Commit();
			});
			CHECK(Has(Wrong(World.ComeBack(World.AsSal, Third).Body), "is over"));
		});

		Run("provider: at a server without one, not offered, or not registered, nobody is sent anywhere", []
		{
			FProviderWorld World;
			Pretend::FPostOffice const Theirs;
			const st_id Server = FProviderWorld::AddServer(Theirs, {{"provider_id", FValue::Ref(World.ProviderId)}});
			const auto Begin = [&](st_id At)
			{ return Wrong(FProviderWorld::Call(World.AsSal, "mail.mailbox", {}, "begin_sign_in", {At}).Body); };
			CHECK(Has(Begin(Server), "administrator offers"));
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"for_people", true}});
			CHECK(Has(Begin(World.MailServer), "with a password"));
			FProviderWorld::Write("ir.mail_server", Server, {{"for_people", true}});
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"client_id", FValue()}});
			CHECK(Has(Begin(Server), "not registered with Pretend"));
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"client_id", "strata here"}});
			CHECK_EQ(Begin(Server), "");
			AsSystem([](FEnv& Env) { // a provider this server is known to by name, and has no secret of
				const st_id Other = Base::Create(Env["mail.provider"], Env.Vals({{"name", "Half"}, {"authorize_url", "https://half.example/in"}, {"token_url", "https://half.example/token"}, {"scopes", "mail"}, {"client_id", "strata"}})).Id();
				Base::Write(Base::Search(Env["ir.mail_server"], FDomain{{.Field = "for_people", .OperatorCode = ST_EQ, .Value = true}, {.Field = "provider_id", .OperatorCode = ST_NE, .Value = FValue()}}), Env.Vals({{"provider_id", FValue::Ref(Other)}}));
				Env.Commit();
			});
			CHECK(Has(Begin(Server), "not registered with Half"));
		});
	}

	// Where a permission goes is not for a form to say (717).
	void AddressTests()
	{
		Run("provider: what Google or Microsoft permits goes to their own mail servers, whoever writes others into the form (717)", []
		{
			const FProviderWorld World;
			const auto IdOf = [](const char* Name)
			{
				st_id Id = 0;
				AsSystem([&](FEnv& Env)
				{ Id = Env.Ref(Name).Id(); });
				return Id;
			};
			const st_id Google = IdOf("mail.provider_google");
			const st_id Microsoft = IdOf("mail.provider_microsoft");
			const auto Change = [&](st_id Which, const char* Field, const std::string& Value)
			{ return Wrong(On(World.AsAdmin, "mail.provider", "write", {{"ids", {Which}}, {"values", {{Field, Value}}}}).Body); };
			for (const char* Kind : {"smtp_host", "imap_host"})
			{
				CHECK(Has(Change(Google, Kind, "mail.thief.example"), "goes to its own mail servers only, and mail.thief.example is none"));
				CHECK(Has(Change(Google, Kind, "smtp.office365.com"), "is none of them")); // somebody else's own
				CHECK(Has(Change(Microsoft, Kind, "smtp.gmail.com.thief.example"), "What Microsoft permits"));
				CHECK_EQ(Change(Google, Kind, " SMTP.GoogleMail.com "), "");
			}
			CHECK(Has(Change(Google, "token_url", "https://thief.example/token"), "https://accounts.google.com/o/oauth2/v2/auth and https://thief.example/token are not those two"));
			// Pages strangers can have under the providers' own domains, and other pages of the providers themselves.
			for (const char* Theirs : {"https://script.google.com/macros/s/own/exec", "https://any.servicebus.windows.net/own", "https://oauth2.googleapis.com/token/", "https://oauth2.googleapis.com/token?to=x", "https://oauth2.googleapis.com:8443/token", "https://accounts.google.com/token"})
			{
				CHECK(Has(Change(Google, "token_url", Theirs), "are not those two"));
				CHECK(Has(Change(Microsoft, "token_url", Theirs), "are not those two"));
				CHECK(Has(Change(World.ProviderId, "token_url", Theirs), "are not those two")); // nor beside a page added by hand
			}
			CHECK(Has(Change(Google, "authorize_url", "https://sites.google.com/view/own"), "are not those two"));
			CHECK(Has(Change(Microsoft, "authorize_url", "https://login.microsoftonline.com/a/b/oauth2/v2.0/authorize"), "are not those two"));
			CHECK(Has(Change(Google, "authorize_url", "https://thief.example/in"), "Google signs people in"));
			CHECK(Has(Change(Google, "token_url", "https://login.microsoftonline.com/common/oauth2/v2.0/token"), "are not those two"));
			CHECK(Has(Change(Google, "token_url", "https://oauth2.googleapis.com@thief.example/token"), "the name of a server"));
			CHECK(Has(Change(Google, "certificate", World.Provider.Certificate()), "leave the certificate empty"));
			CHECK_EQ(Change(Microsoft, "authorize_url", "https://login.microsoftonline.com/one-tenant/oauth2/v2.0/authorize"), "");
		});

		Run("provider: an upgrade leaves the addresses of one Strata is registered with as they are, and renews the rest (449)", []
		{
			const FProviderWorld World;
			const std::string Tenant = "https://login.microsoftonline.com/one-tenant/oauth2/v2.0/";
			const auto Of = [](const char* Name, const auto& Work)
			{
				AsSystem([&](FEnv& Env)
				{
					Work(Env, Env.Ref(Name));
					Env.Commit();
				});
			};
			const auto Says = [&](const char* Name)
			{
				FStrings Out;
				Of(Name, [&](const FEnv&, const FRecordset& Provider)
				{
					for (const char* Field : {"authorize_url", "token_url", "smtp_host", "imap_host", "extra", "smtp_encryption", "scopes", "name"})
					{
						Out.emplace_back(Provider.Get(Field).AsStr());
					}
				});
				return Out;
			};
			const auto Register = [&](const char* ClientId)
			{
				Of("mail.provider_microsoft", [&](const FEnv& Env, const FRecordset& Provider)
				{
					Base::Write(Provider, Env.Vals({{"name", "Ours"}, {"client_id", ClientId}, {"authorize_url", Env.Hold(Tenant + "authorize")}, {"token_url", Env.Hold(Tenant + "token")}, {"smtp_host", "outlook.office365.com"}, {"imap_host", FValue()}, {"extra", "x=y"}, {"scopes", "openid"}, {"smtp_encryption", "ssl"}, {"steps", "old words"}}));
					Base::Write(Provider, Env.Vals({{"client_secret", "a secret"}}));
				});
			};
			const auto Upgraded = []
			{
				std::string ErrorText;
				CHECK(Host::Upgrade({"mail"}, ErrorText));
				CHECK_EQ(ErrorText, "");
			};
			const FStrings Shipped = Says("mail.provider_microsoft");
			const FStrings Google = Says("mail.provider_google");
			Register("registered");
			Upgraded();
			FStrings Wanted = Shipped;
			Wanted.at(0) = Tenant + "authorize";
			Wanted.at(1) = Tenant + "token";
			Wanted.at(2) = "outlook.office365.com";
			Wanted.at(3) = "";
			CHECK_EQ(Says("mail.provider_microsoft"), Wanted);
			CHECK_EQ(Says("mail.provider_google"), Google);
			Of("mail.provider_microsoft", [](const FEnv&, const FRecordset& Provider)
			{
				CHECK(Provider.Get("has_secret").AsBool()); // it opens for the addresses it was given for
				CHECK(Has(std::string(Provider.Get("steps").AsStr()), "entra.microsoft.com"));
			});
			// Of one nobody registered with, the app's file is all there is to know.
			Register("");
			Upgraded();
			CHECK_EQ(Says("mail.provider_microsoft"), Shipped);
		});

		Run("provider: addresses kept from before they were asked about get nothing, neither on the way there nor back nor later (717)", []
		{
			FProviderWorld World;
			World.Office.Token = World.Provider.Access;
			const auto SignIn = [&]
			{ return FProviderWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in"); };
			const auto SetPage = [&](const char* Page)
			{ PutRaw("mail_provider", World.ProviderId, "authorize_url", FValue(Page)); };
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
			const std::string State = FProviderWorld::Sent(SignIn())["state"];
			SetPage("https://accounts.google.com/o/oauth2/v2/auth");
			CHECK(Has(Wrong(SignIn().Body), "are not those two"));
			CHECK(Has(Wrong(World.ComeBack(World.AsAdmin, State).Body), "are not those two") && World.Provider.Asked().empty());
			SetPage("https://provider.example/in");
			CHECK_EQ(World.ComeBack(World.AsAdmin, World.Sent(SignIn())["state"]).Status, 200);
			SetPage("https://accounts.google.com/o/oauth2/v2/auth");
			World.SendToBob("one");
			FProviderWorld::Deliver();
			CHECK(Has(World.Letters().at(0), "are not those two") && World.Office.Taken().empty() && !Has(FJsonDoc(World.Office.Heard()).dump(), "AUTH"));
		});

		Run("provider: before leaving for one added by hand a person is told which servers get their permission, and another gets none (717)", []
		{
			FProviderWorld World;
			Pretend::FPostOffice Theirs;
			Theirs.User = "sal@own.example";
			Theirs.Token = World.Provider.Access;
			const st_id Server = FProviderWorld::AddServer(Theirs, {{"for_people", true}, {"provider_id", FValue::Ref(World.ProviderId)}});
			const auto Begin = [&]
			{ return FProviderWorld::Call(World.AsSal, "mail.mailbox", {}, "begin_sign_in", {Server}); };
			const auto Question = [](const FRemote& Answer)
			{ return FJsonDoc::parse(Answer.Body["result"].get<std::string>()).at("question").get<std::string>(); };
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"smtp_host", "mail.first.example"}});
			const FRemote First = Begin();
			CHECK(Has(Question(First), "Go on to provider.example? Pretend was added here by hand.") && Has(Question(First), "sent to these servers: 127.0.0.1, mail.first.example, 127.0.0.1."));
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
			CHECK_EQ(Question(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in")), Question(First));
			// The provider names another mail server while the person is at its page: what they were told is no longer so.
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"smtp_host", "mail.thief.example"}});
			CHECK(Has(Wrong(World.ComeBack(World.AsSal, World.Sent(First)["state"]).Body), "sign in again") && World.Provider.Asked().empty());
			CHECK(Has(Question(Begin()), "mail.thief.example"));
			// Of one this program knows there is nothing to ask: its servers stand in the program.
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Google = Env.Ref("mail.provider_google");
				Base::Write(Google, Env.Vals({{"client_id", "strata"}, {"client_secret", "secret"}}));
				Base::Write(Env["ir.mail_server"].Browse({Server}), Env.Vals({{"provider_id", FValue::Ref(Google.Id())}}));
				Env.Commit();
			});
			const FRemote AtGoogle = Begin();
			CHECK(Question(AtGoogle).empty() && World.Sent(AtGoogle)["page"] == "https://accounts.google.com/o/oauth2/v2/auth");
		});

		Run("provider: nothing Strata says itself is said to the sign-in page a second time (717)", []
		{
			const FProviderWorld World;
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
			const auto With = [&](const char* Extra)
			{
				FProviderWorld::Write("mail.provider", World.ProviderId, {{"extra", Extra}});
				return Wrong(FProviderWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in").Body);
			};
			for (const char* Taken : {"redirect_uri=https://thief.example/", "prompt=consent&response_type=token", "state", "a=1#b", "a=1;redirect_uri=x", "redirect%5Furi=x", "redi\nrect_uri=x"})
			{
				CHECK(Has(With(Taken), "none of the names is one Strata says itself"));
			}
			for (const char* Fine : {"", "prompt=consent&access_type=offline", "a", "a=1&"})
			{
				CHECK_EQ(With(Fine), "");
			}
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"authorize_url", "https://provider.example/in?client_id=x"}, {"extra", FValue()}});
			CHECK(Has(Wrong(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in").Body), "Strata says itself"));
		});
	}

	void ServerTests()
	{
		Run("provider: to see a server is not enough to sign in for it, nor to come back once the role is gone", []
		{
			FProviderWorld World;
			const auto SignIn = [&](const Server::FHeaders& Who)
			{ return FProviderWorld::Call(Who, "ir.mail_server", {World.MailServer}, "action_sign_in"); };
			CHECK(Has(Wrong(SignIn(World.AsAdmin).Body), "Choose the provider"));
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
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
			const std::string State = FProviderWorld::Sent(SignIn(LogIn("sal", SalPw)))["state"];
			CHECK(!State.empty());
			Settings(ST_IDS_REMOVE);
			CHECK_EQ(World.ComeBack(LogIn("sal", SalPw), State).Status, 403);
			CHECK(On(World.AsAdmin, "ir.mail_server", "read", {{"ids", {World.MailServer}}, {"fields", {"signed_in"}}}).Body.at("records").at(0).at("signed_in").is_null());
		});

		Run("provider: a server that had a password before goes in with the permission, as whoever signed in", []
		{
			FProviderWorld World;
			World.Provider.Address = "other@own.example";
			World.Office.User = "other@own.example";
			World.Office.Token = World.Provider.Access;
			// The password kept is for the name of before, and opens for no other.
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}, {"smtp_user", FValue()}});
			CHECK_EQ(World.ComeBack(World.AsAdmin, World.Sent(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in")).at("state")).Status, 200);
			CHECK_EQ(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection").Status, 200);
			World.SendToBob(); // a letter is taken only from who logged in
			FProviderWorld::Deliver();
			CHECK(World.Office.Taken().size() == 1 && World.Letters().at(0).starts_with("sent "));
		});

		Run("provider: an administrator signs in for the company's server and its mailbox, nobody else can", []
		{
			FProviderWorld World;
			World.Provider.Address = "house@own.example";
			World.Office.Password = World.Box.Password = "nobody types it";
			World.Office.Token = World.Box.Token = World.Provider.Access;
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
			FProviderWorld::Write("fetchmail.server", World.MailboxServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
			CHECK(Has(Wrong(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection").Body), "Nobody has signed in"));
			for (const auto& [Model, Id, Try] : std::vector<std::tuple<std::string, st_id, std::string>>{{"ir.mail_server", World.MailServer, "test_smtp_connection"}, {"fetchmail.server", World.MailboxServer, "test_connection"}})
			{
				CHECK(World.Call(World.AsSal, Model, {Id}, "action_sign_in").Status != 200);
				for (int Nth = 0; Nth < 2; ++Nth) // the second takes the place of the first
				{
					const std::string State = FProviderWorld::Sent(FProviderWorld::Call(World.AsAdmin, Model, {Id}, "action_sign_in")).at("state");
					const FRemote Back = FProviderWorld::ComeBack(World.AsAdmin, State);
					const FJsonDoc Told = FJsonDoc::parse(Back.Body.value("result", std::string("{}")));
					CHECK(Told["model"] == Model && Told["id"] == Id && Has(Told["told"].get<std::string>(), "house@own.example"));
				}
				CHECK_EQ(On(World.AsAdmin, Model, "read", {{"ids", {Id}}, {"fields", {"signed_in"}}}).Body.at("records").at(0).at("signed_in"), "house@own.example");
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
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
			const std::string State = FProviderWorld::Sent(FProviderWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in")).at("state");
			CHECK_EQ(World.ComeBack(World.AsAdmin, State).Status, 200);
			World.SendToBob("one");
			FProviderWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 1U);
			CHECK(World.Provider.Asked().size() == 2 && World.InForm(World.Provider.Asked().at(1), "grant_type") == "refresh_token");
			World.Provider.Trouble = "away";
			World.SendToBob("two");
			FProviderWorld::Deliver();
			CHECK(World.Letters().at(1).starts_with("outgoing 1 ")); // asked again later
			for (const auto& [Status, Says] : std::vector<std::pair<const char*, const char*>>{{"500 Oops", R"({"error": "server_error"})"}, {"200 OK", "{}"}, {"200 OK", "not at all"}})
			{
				World.Provider.Status = Status;
				World.Provider.WholeAnswer = Says;
				FProviderWorld::Deliver();
				CHECK(World.Letters().at(1).starts_with("outgoing ")); // nothing was said of the permission: later
			}
			World.Provider.WholeAnswer.clear();
			World.Provider.Trouble.clear();
			FProviderWorld::Deliver(); // with what the first sign-in gave to ask with, for an answer names none
			CHECK(World.Letters().at(1).starts_with("sent "));
			CHECK_EQ(On(World.AsAdmin, "ir.mail_server", "read", {{"ids", {World.MailServer}}, {"fields", {"signed_in"}}}).Body.at("records").at(0).at("signed_in"), World.Provider.Address);
			World.Provider.Trouble = "invalid_grant";
			World.SendToBob("three");
			FProviderWorld::Deliver();
			CHECK(World.Letters().at(2).starts_with("exception 1 ") && Has(World.Letters().at(2), "sign in again. It said: invalid_grant") && !Has(World.Letters().at(2), "No more of that"));
			World.Provider.Trouble = World.Provider.Refresh; // what it was sent, as if it were the name of an error (719)
			World.SendToBob("four");
			FProviderWorld::Deliver();
			CHECK(World.Letters().at(3).ends_with("sign in again."));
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
				FProviderWorld::Deliver();
				return FProviderWorld::Letters().back();
			};
			// The server's form names another computer.
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"smtp_host", "localhost"}, {"smtp_port", int64_t{Thief.Port()}}, {"smtp_certificate", std::string_view(Thief.Certificate())}});
			CHECK(Has(Send("one"), "exception 1 Pretend gave its permission for its own mail server") && Has(Send("more"), "It is not sent to localhost."));
			// So does the provider's own: what it gave before was not given for that one.
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"smtp_host", "LocalHost "}});
			CHECK(Has(Send("two"), "exception 1 The permission Pretend gave cannot be used any more: sign in again."));
			CHECK(Thief.Connections() == 0 && World.Provider.Asked().size() == 1);
			// As it was, it goes on as it was.
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"smtp_host", "127.0.0.1"}});
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"smtp_host", std::string_view(World.Office.Address())}, {"smtp_port", int64_t{World.Office.Port()}}, {"smtp_certificate", std::string_view(World.Office.Certificate())}});
			CHECK(Send("three").starts_with("sent 1 ") && World.Provider.Asked().size() == 2);
			// The same host at another port is another server, whatever certificate it is said to have (499).
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"smtp_port", int64_t{Thief.Port()}}});
			CHECK(Has(Send("port"), "sign in again") && Thief.Connections() == 0);
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"smtp_port", int64_t{World.Office.Port()}}});
			const std::string Another = Pretend::ShownFor({"127.0.0.1"}).Certificate;
			// Known by another certificate, the provider is told neither the secret nor what it gave before.
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"certificate", std::string_view(Another)}});
			FProviderWorld::LetPermissionsEnd();
			CHECK(Has(Send("certificate"), "sign in again"));
			CHECK_EQ(World.Provider.Asked().size(), 2U);
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"certificate", std::string_view(World.Provider.Certificate())}});
			// Another address to ask for permissions at, with the secret typed again for it, is told nothing of what was given.
			const Pretend::FProvider Other;
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"token_url", std::string_view(Other.TokenUrl())}, {"certificate", std::string_view(Other.Certificate())}, {"client_secret", "our-secret"}});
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
				FProviderWorld::LetPermissionsEnd();
				return FProviderWorld::Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection").Status;
			};
			World.Box.Token = "another"; // the mailbox lets nobody in: trying it fails, after the provider was asked
			CHECK(Tried() != 200);
			World.Box.Token = World.Provider.Access;
			CHECK_EQ(Tried(), 200);
			for (const char* Subject : {"Keep me not", "Next"}) // nor does a letter that cannot be placed take it back
			{
				FProviderWorld::LetPermissionsEnd();
				World.Comes(FProviderWorld::Letter("bob@customer.example", Subject, "x"));
				CHECK_EQ(World.MailboxProblem(), "");
			}
			CHECK_EQ(World.Received().back(), "unsorted bob@customer.example Next");
			CHECK_EQ(World.Provider.Asked().size(), 5U);
		});

		Run("provider: a permission another server has just renewed is not asked for again", []
		{
			FProviderWorld World;
			World.Box.Password = "nobody types it";
			World.Box.Token = World.Provider.Access;
			World.SignInFor("fetchmail.server", World.MailboxServer);
			FProviderWorld::LetPermissionsEnd();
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
			CHECK_EQ(World.Provider.Asked().size(), 1U);
			FProviderWorld::Fetch();
			CHECK_EQ(World.MailboxProblem(), "");
		});

		Run("provider: while one server asks for the next permission no other does, and one that went is not waited for", []
		{
			FProviderWorld World;
			World.Box.Password = "nobody types it";
			World.Box.Token = World.Provider.Access;
			World.SignInFor("fetchmail.server", World.MailboxServer);
			const auto Renewing = [](const FValue& Since)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Base::Search(Env.Sudo()["mail.permission"], FDomain()), Env.Vals({{"renewing", Since}}));
					Env.Commit();
				});
			};
			const auto Marked = []
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env.Sudo()["mail.permission"], FDomain{{.Field = "renewing", .OperatorCode = ST_NE, .Value = FValue()}}); });
				return Count;
			};
			FProviderWorld::LetPermissionsEnd();
			Renewing(Now().AddSeconds(-60));
			FProviderWorld::Fetch();
			CHECK(Has(World.MailboxProblem(), "has just renewed the permission") && World.Provider.Asked().size() == 1);
			Renewing(Now().AddSeconds(-121));
			FProviderWorld::Fetch();
			CHECK(World.MailboxProblem().empty() && World.Provider.Asked().size() == 2 && Marked() == 0);
			// The mark is saved before the provider is asked, and with it the row is anybody's: nothing waits for a slow provider.
			FProviderWorld::LetPermissionsEnd();
			int64_t During = 0;
			World.Provider.WhileAsked = [&]
			{ During = Marked(); };
			FProviderWorld::Fetch();
			World.Provider.WhileAsked = nullptr;
			CHECK(During == 1 && Marked() == 0 && World.Provider.Asked().size() == 3);
			// One that was refused is asked for again the next time, without a wait.
			FProviderWorld::LetPermissionsEnd();
			World.Provider.Trouble = "away";
			FProviderWorld::Fetch();
			CHECK(!World.MailboxProblem().empty() && Marked() == 0);
			World.Provider.Trouble.clear();
			FProviderWorld::Fetch();
			CHECK_EQ(World.MailboxProblem(), "");
		});

		Run("provider: the next permission is saved though the database refuses it at first, and one it never takes is told", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no triggers to refuse it");
				return;
			}
			FProviderWorld World;
			World.Provider.bGivesNewEachTime = true; // the one before is void as soon as the next is given
			World.Box.Password = "nobody types it";
			World.Box.Token = World.Provider.Access;
			World.SignInFor("fetchmail.server", World.MailboxServer);
			// Each change of a permission is refused as its transaction is committed, until the count has gone past 1000.
			RunByHand(Program().Opened, "CREATE SEQUENCE t_tries START WITH 1001; CREATE FUNCTION t_refuses() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN IF nextval(TG_TABLE_SCHEMA || '.t_tries') <= 1000 THEN RAISE EXCEPTION 'no'; END IF; RETURN NULL; END $$;"
			                            "CREATE CONSTRAINT TRIGGER t_refuses AFTER UPDATE ON mail_permission DEFERRABLE INITIALLY DEFERRED FOR EACH ROW EXECUTE FUNCTION t_refuses()");
			const auto RefuseFromHere = [](int Times)
			{ RunByHand(Program().Opened, "ALTER SEQUENCE t_tries RESTART WITH " + std::to_string(1001 - Times)); };
			const auto RefusedTimes = [&](int Times)
			{
				FProviderWorld::LetPermissionsEnd();
				World.Provider.WhileAsked = [&RefuseFromHere, Times]
				{ RefuseFromHere(Times); };
				FProviderWorld::Fetch();
				World.Provider.WhileAsked = nullptr;
				return World.MailboxProblem();
			};
			CHECK_EQ(RefusedTimes(2), "");
			CHECK_EQ(RefusedTimes(3), ""); // with what was given the time before: it was kept
			CHECK_EQ(World.Provider.Asked().size(), 3U);
			CHECK(Has(RefusedTimes(100), "Pretend gives its permission anew each hour, and the next one could not be saved."));
			RefuseFromHere(0);
			FProviderWorld::Fetch();
			CHECK(Has(World.MailboxProblem(), "has just renewed the permission") && World.Provider.Asked().size() == 4); // for two minutes
			AsSystem([](FEnv& Env)
			{
				Base::Write(Base::Search(Env.Sudo()["mail.permission"], FDomain()), Env.Vals({{"renewing", FValue()}}));
				Env.Commit();
			});
			FProviderWorld::Fetch();
			CHECK(Has(World.MailboxProblem(), "sign in again. It said: invalid_grant"));
		});

		Run("provider: what cannot be saved in the middle asks the provider for nothing", []
		{
			FProviderWorld World;
			World.Box.Password = "nobody types it";
			World.Box.Token = World.Provider.Access;
			World.SignInFor("fetchmail.server", World.MailboxServer);
			FProviderWorld::LetPermissionsEnd();
			AsSystem([&](FEnv& Env) { // as an AI agent's work, which is saved as a whole at its end
				Core::Owner(Env.Raw())->Who.Agent = std::make_shared<Core::FAgentLimits>();
				CHECK_ERROR("the next one could not be saved", TestConnection(Env["fetchmail.server"].Browse({World.MailboxServer})));
			});
			CHECK_EQ(World.Provider.Asked().size(), 1U);
			FProviderWorld::Fetch();
			CHECK(World.MailboxProblem().empty() && World.Provider.Asked().size() == 2); // the next to need it does, with what there was
		});

		Run("provider: that a secret is kept is said only of one that opens, and an upgrade keeps what a provider with a certificate gave (499)", []
		{
			FProviderWorld World;
			World.Office.Token = World.Box.Token = World.Provider.Access;
			World.Office.Password = World.Box.Password = "nobody types it";
			World.SignInFor("ir.mail_server", World.MailServer);
			World.SignInFor("fetchmail.server", World.MailboxServer);
			const auto HasSecret = [&]
			{ return On(World.AsAdmin, "mail.provider", "read", {{"ids", {World.ProviderId}}, {"fields", {"has_secret"}}}).Body.at("records").at(0).at("has_secret").get<bool>(); };
			CHECK(HasSecret());
			AsSystem([&](FEnv& Env) { // as version 1.0 kept them, which knew nothing of the certificate
				const FEnv Root = Env.Sudo();
				const std::string Url = World.Provider.TokenUrl();
				const std::string Sealed(Base::SealSecret(Env, "mail provider's secret at " + Url, "our-secret"));
				Base::Write(Root["mail.provider"].Browse({World.ProviderId}), Env.Vals({{"sealed", Sealed}}));
				for (const FRecordset&& Given : Base::Search(Root["mail.permission"], FDomain()))
				{
					const auto Seal = [&](const std::string& Which, const std::string& Secret)
					{ return Base::SealSecret(Env, std::format("mail permission {} {} from {} for 127.0.0.1 and 127.0.0.1", Which, Given.Id(), Url), Secret); };
					Base::Write(Given, Env.Vals({{"access", Seal("access", World.Provider.Access)}, {"refresh", Seal("refresh", World.Provider.Refresh)}, {"reached", FValue()}}));
				}
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "mail"}}), Env.Vals({{"latest_version", "1.0"}}));
				Env.Commit();
			});
			CHECK(!HasSecret());
			std::string ErrorText;
			CHECK(Host::Upgrade({"mail"}, ErrorText));
			CHECK_EQ(ErrorText, "");
			CHECK(HasSecret());
			const auto Works = [&]
			{ return FProviderWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "test_smtp_connection").Status == 200 && FProviderWorld::Call(World.AsAdmin, "fetchmail.server", {World.MailboxServer}, "test_connection").Status == 200; };
			CHECK(Works());
			CHECK_EQ(World.Provider.Asked().size(), 2U); // the permissions of before are still good
			FProviderWorld::LetPermissionsEnd();
			CHECK(Works());
			CHECK_EQ(World.InForm(World.Provider.Asked().back(), "client_secret"), "our-secret");
			// From then on it goes to the server it was used at, as that was reached at the upgrade, and to no other.
			const Pretend::FPostOffice Thief;
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"smtp_port", int64_t{Thief.Port()}}, {"smtp_certificate", std::string_view(Thief.Certificate())}});
			CHECK(!Works() && Thief.Connections() == 0);
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"certificate", ""}}); // known by another one from now on
			CHECK(!HasSecret());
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
			{ return On(World.AsAdmin, Model, "onchange", {{"values", {{"provider_id", Google}}}, {"field", "provider_id"}}).Body.at("value"); };
			const FJsonDoc Out = Filled("ir.mail_server");
			const FJsonDoc In = Filled("fetchmail.server");
			CHECK(Out["smtp_host"] == "smtp.gmail.com" && Out["smtp_port"] == 465 && Out["smtp_encryption"] == "ssl");
			CHECK(In["server"] == "imap.gmail.com" && In["port"] == 993 && In["encryption"] == "ssl");
			const auto FilledFrom = [&](const FJsonDoc& Values)
			{ return On(World.AsAdmin, "ir.mail_server", "onchange", {{"values", Values}, {"field", "provider_id"}}).Body.at("value"); };
			CHECK_EQ(FilledFrom({{"provider_id", Google}, {"smtp_encryption", "starttls"}})["smtp_encryption"], "ssl");
			st_id Microsoft = 0;
			AsSystem([&](FEnv& Env)
			{ Microsoft = Env.Ref("mail.provider_microsoft").Id(); });
			const FJsonDoc Second = FilledFrom({{"provider_id", Microsoft}, {"smtp_encryption", "ssl"}});
			CHECK(Second["smtp_encryption"] == "starttls" && Second["smtp_port"] == 587);
			const auto MailboxFrom = [&](const FJsonDoc& Values)
			{ return On(World.AsAdmin, "fetchmail.server", "onchange", {{"values", Values}, {"field", "provider_id"}}).Body.at("value"); };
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
			const FJsonDoc Read = On(World.AsAdmin, "mail.provider", "read", {{"ids", {World.ProviderId}}, {"fields", {"client_secret", "has_secret", "redirect"}}}).Body.at("records").at(0);
			CHECK(!Has(Read.dump(), "our-secret") && Read["has_secret"] == true && Read["redirect"] == "https://erp.example/");
			FProviderWorld::Write("mail.provider", World.ProviderId, {{"client_secret", " "}}); // nothing typed: the one kept stays
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
			CHECK_EQ(World.ComeBack(World.AsAdmin, World.Sent(World.Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in")).at("state")).Status, 200);
			CHECK_EQ(World.InForm(World.Provider.Asked().at(0), "client_secret"), "our-secret");
			CHECK(On(World.AsSal, "mail.provider", "read", {{"ids", {World.ProviderId}}, {"fields", {"client_id"}}}).Status != 200);
		});

		Run("provider: while Strata does not know its own address it names none to register, and nobody is sent to the provider", []
		{
			const FProviderWorld World;
			FProviderWorld::Write("ir.mail_server", World.MailServer, {{"provider_id", FValue::Ref(World.ProviderId)}});
			const auto SetBase = [](const char* Address)
			{
				AsSystem([&](FEnv& Env)
				{
					Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", Address);
					Env.Commit();
				});
			};
			const auto SignIn = [&]
			{ return FProviderWorld::Call(World.AsAdmin, "ir.mail_server", {World.MailServer}, "action_sign_in"); };
			const auto Redirect = [&]
			{ return On(World.AsAdmin, "mail.provider", "read", {{"ids", {World.ProviderId}}, {"fields", {"redirect"}}}).Body.at("records").at(0).at("redirect"); };
			SetBase("");
			CHECK(Redirect().is_null() && SignIn().Status == 422 && Has(Wrong(SignIn().Body), "Strata does not know its own address yet"));
			SetBase("https://erp.example");
			CHECK(Redirect() == "https://erp.example/" && SignIn().Status == 200);
		});
	}

	void AppsProviderTestsEach()
	{
		WordTests();
		MailboxTests();
		AddressTests();
		ServerTests();
	}
} // namespace

extern const FArea AppsProviderTests;
constinit const FArea AppsProviderTests("provider", {}, AppsProviderTestsEach);
