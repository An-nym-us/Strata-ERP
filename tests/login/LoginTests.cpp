// Logins, sessions, passwords and API keys: who gets in, what ends a session, what slows a guesser.
#include "login/AuthParts.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "base/models/ir_config_parameter.h"
#include "login/Auth.h"
#include "login/LoginSlowdown.h"
#include "login/PasswordLinks.h"
#include "login/Passwords.h"
#include "login/Sessions.h"
#include "server/SessionParts.h"
#include "worlds/LoginWorld.h"

#include <Strata/BaseModels.h>
#include <login/Passkeys.h>

#include "basics/Crypto.h"
#include "login/FirstLogin.h"
#include "login/TwoFactor.h"
#include "server/MonitorReport.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <streambuf>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// One password tried at a login nobody guessed at before, from an address: what was answered.
	int TryOne(const std::string& Address)
	{
		static std::atomic<int> Tried = 0;
		return In("person" + std::to_string(++Tried), "Winter2026", {{"Remote-Address", Address}}).Status;
	}

	void LoginTests()
	{
		// That every path wants a session, and a chosen password, is walked in EveryModelTests.cpp.
		Run("logins: what is no session or key is no one, and a session is its user (L1)", [&]
		{
			FLoginWorld World;

			const Server::FHeaders None;
			CHECK_EQ(CodeOf(AskAs(None, "GET", "/api")), std::string("login_required"));
			CHECK_EQ(AskAs(None, "POST", "/api/session/logout", FJsonDoc::object()).Status, 200);
			CHECK_EQ(AskAs(None, "GET", "/api/session/logout").Status, 405);
			CHECK_EQ(AskAs(None, "GET", "/api/session/login").Status, 405);
			CHECK_EQ(AskAs(None, "GET", "/api/session/nothing").Status, 404);
			CHECK_EQ(AskAs(None, "GET", "/elsewhere").Status, 404);
			// A cookie that is no session's and a key that is no one's are no one.
			CHECK_EQ(AskAs(With("nothing"), "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"Authorization", "Bearer 0123456789abcdef0123456789abcdef01234567"}}, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"Authorization", "Basic c2FsOnNhbA=="}}, "GET", "/api").Status, 401);

			const Server::FHeaders Sal = LogIn("sal", SalPw);
			CHECK(!Sal.empty());
			CHECK_EQ(AskAs(Sal, "GET", "/api").Status, 200);
			const FRemote Me = AskAs(Sal, "GET", "/api/session");
			CHECK(Me.Status == 200 && Me.Body["uid"] == World.Sal && Me.Body["login"] == "sal" && Me.Body["name"] == "sal" && Me.Body["company_id"] == World.Company);
			CHECK(Me.Body["is_admin"] == false && Me.Body["must_change_password"] == false);
			AsSystem([&](FEnv& Env)
			{
				CHECK(Me.Body["partner_id"] == Env["res.users"].Browse({World.Sal}).Related("partner_id").Id());
				CHECK(Me.Body["groups"] == IdList({Env.Ref("sale.group_sale_salesman").Id()}));
			});

			// Read among what a browser also sends: other headers, other cookies, one with a longer name, one with no value.
			const std::string Cookie = Sal.empty() ? std::string() : Sal.front().second;
			const std::string Token = Cookie.substr(Cookie.find('=') + 1);
			CHECK_EQ(AskAs({{"Accept", "*/*"}, {"COOKIE", "theme=dark;  session_id2=x; session_id; " + Cookie + "; last=1"}}, "GET", "/api").Status, 200);
			CHECK_EQ(AskAs({{"Cookie", "session_id"}}, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"Cookie", "xsession_id=" + Token}}, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"X-Copied", Cookie}}, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"Cookie", "session_ix=" + Token}}, "GET", "/api").Status, 401); // as many letters, another name
			CHECK_EQ(AskAs(Sal, "PUT", "/api/session", FJsonDoc::object()).Status, 405);
			// A body nested deeper than any request here needs is not read at all.
			CHECK_EQ(Server::Handle("POST", "/api/session/login", FJsonDoc{{"login", "sal"}, {"password", SalPw}, {"x", ParseJson("[[[[[[[[[1]]]]]]]]]")}}.dump(), {}).Status, 401);
			// Logging out takes the cookie back as well as the session.
			const Server::FReply Left = Server::Handle("POST", "/api/session/logout", "{}", Sal);
			CHECK(Has(Left.Header("Set-Cookie"), "session_id=; Path=/api; Max-Age=0"));
			CHECK_EQ(AskAs(Sal, "GET", "/api").Status, 401);
			// A user with no role may log in and know who they are, and no more.
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			CHECK_EQ(AskAs(Nia, "GET", "/api/session").Status, 200);
			CHECK_EQ(On(Nia, "sale.order", "search").Status, 404); // allowed nothing on it: for her it is not there
		});

		Run("logins: a tab still showing somebody else, after another person logged in in the same browser, is refused before anything is done (problem 364)", [&]
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto ShowingAs = [&](st_id Uid)
			{
				Server::FHeaders Headers = Sal;
				Headers.emplace_back(Server::AskedForUser, std::to_string(Uid));
				return Headers;
			};
			const auto Ghosts = [&]
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = static_cast<int64_t>(Base::Search(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Ghost"}}).Num()); });
				return Count;
			};
			const FJsonDoc Ghost{{"values", {{"name", "Ghost"}}}};
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 200); // a page that names nobody, as an API client
			const FRemote Refused = On(ShowingAs(World.Sal + 1), "res.partner", "create", Ghost);
			CHECK(Refused.Status == 409 && CodeOf(Refused) == "user_changed");
			CHECK_EQ(Ghosts(), 0); // nothing of what the refused tab sent landed on sal
			CHECK_EQ(CodeOf(AskAs(ShowingAs(World.Sal + 1), "GET", "/api/session/apikeys")), std::string("user_changed"));
			CHECK_EQ(AskAs(ShowingAs(World.Sal), "GET", "/api/session/apikeys").Status, 200);
			CHECK_EQ(AskAs(ShowingAs(World.Sal + 1), "GET", "/api/session").Status, 409); // loaded again, the page asks naming nobody
			CHECK_EQ(CodeOf(AskAs(ShowingAs(0), "POST", "/api/models/sale.order/count", FJsonDoc::object())), std::string("user_changed"));
			CHECK_EQ(On(ShowingAs(World.Sal), "res.partner", "create", Ghost).Status, 200);
			CHECK_EQ(Ghosts(), 1);
			// The header comes through the server's front, as a browser sends it.
			Server::FServer Server;
			std::string ErrorText;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "GET", "/api/session/apikeys", "", ShowingAs(World.Sal + 1)).Status, 409);
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "GET", "/api/session/apikeys", "", ShowingAs(World.Sal)).Status, 200);
		});
		Run("logins: admin starts with the code of the first login, reaches nothing until the password is changed, and the change ends every other session (L8)", [&]
		{
			FLoginWorld World(false);
			const std::string Code = Core::Auth::FirstLoginCode();
			const Server::FReply First = In("admin", Code);
			CHECK_EQ(First.Status, 200);
			CHECK(JsonOf(First).at("must_change_password") == true);
			const Server::FHeaders A = With(CookieSet(First, "session_id"));
			const Server::FHeaders B = LogIn("admin", Code);
			const FRemote Held = AskAs(A, "GET", "/api");
			CHECK_EQ(Held.Status, 403);
			CHECK_EQ(CodeOf(Held), std::string("password_change_required"));
			CHECK_EQ(AskAs(A, "GET", "/api/session").Status, 200);
			// Nothing but the password: not a record, a key, a setting, an app or a file, and nothing that would outlast it.
			for (const char* Path : {"/api/models/res.partner/search", "/api/session/apikeys", "/api/session/agents", "/api/session/passkeys/begin", "/api/session/password/give", "/api/session/companies", "/api/apps/sale/uninstall", "/api/files", "/api/certificate", "/api/rpc", "/api/live"})
			{
				CHECK_EQ(CodeOf(AskAs(A, "POST", Path, FJsonDoc{{"password", Code}, {"name", "kept"}})), std::string("password_change_required"));
			}
			// What others may read of the server does not say the code.
			const std::optional<Server::FMonitorFacts> Facts = Server::ReadMonitorFacts();
			CHECK(Facts && !Has(Server::MonitorReport({}, std::chrono::system_clock::now(), ".", {}, Facts), Code));
			CHECK(!Has(First.Body, Code) && !Has(AskAs(A, "GET", "/api/session").Body.dump(), Code) && !Has(AskAs({}, "GET", "/api/session").Body.dump(), Code));

			const auto Change = [](const Server::FHeaders& Who, const char* Old, const char* New)
			{ return Server::Handle("POST", "/api/session/password", FJsonDoc{{"old", Old}, {"new", New}}.dump(), Who); };
			const auto Choose = [](const Server::FHeaders& Who, const char* New)
			{ return Server::Handle("POST", "/api/session/password", FJsonDoc{{"new", New}}.dump(), Who); };
			for (const char* Weak : {"admin", "ADMIN", "short", "seven77", "", "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"})
			{ // the last is seven letters in fourteen bytes; none is worth the slow check against the old one
				Core::Auth::PasswordChecks();
				CHECK_EQ(Choose(A, Weak).Status, 422);
				CHECK_EQ(Core::Auth::PasswordChecks(), 0U);
			}
			CHECK_EQ(Choose({}, AdminPw).Status, 401);      // and never without the session
			CHECK_EQ(AskAs(A, "GET", "/api").Status, 403);  // nothing changed
			const Server::FReply Done = Choose(A, AdminPw); // the one just logged in with is not asked again
			CHECK(JsonOf(Done).at("must_change_password") == false);
			CHECK_EQ(Done.Status, 200);
			const Server::FHeaders Now = With(CookieSet(Done, "session_id"));
			CHECK_EQ(AskAs(Now, "GET", "/api").Status, 200);
			CHECK(AskAs(Now, "GET", "/api/session").Body.at("is_admin") == true);
			CHECK_EQ(AskAs(A, "GET", "/api").Status, 401); // the session got a new token
			CHECK_EQ(AskAs(B, "GET", "/api").Status, 401); // and the other one is over
			CHECK(LogIn("admin", "admin").empty() && LogIn("admin", Code).empty() && Core::Auth::FirstLoginCode().empty());
			CHECK(!LogIn("admin", AdminPw).empty());
			CHECK_EQ(Change(Now, AdminPw, AdminPw).Status, 422); // the old one again is no change
			// From now on the old one is wanted: an unlocked desk is not enough to take the account over.
			for (const Server::FReply& No : {Choose(Now, "another good one"), Change(Now, "", "another good one"), Change(Now, "not the old one", "another good one")})
			{
				CHECK(No.Status == 422 && Has(No.Body, "wrong_password"));
			}
			World.OwnClock();
			st_id AdminId = 0;
			AsSystem([&](FEnv& Env)
			{ AdminId = Env.Ref("base.user_admin").Id(); });
			// Asked past the route as well: only who must choose one is let off saying the old one.
			for (const st_id Uid : {AdminId, st_id{987654}})
			{
				const Core::Auth::FChange No = Core::Auth::ChooseFirstPassword(Uid, TokenOf(LogIn("admin", AdminPw)), "another good one");
				CHECK(No.Result == Core::Auth::EResult::Refused && No.Token.empty() && !No.Why.empty());
			}
			CHECK(!LogIn("admin", AdminPw).empty());
			// A password someone gave them is changed the same way, and for another one.
			const Core::Auth::FChange Given = Core::Auth::GivePassword({.Uid = AdminId, .Token = TokenOf(LogIn("admin", AdminPw))}, AdminPw, World.Sal, "given by the admin");
			CHECK(Given.Result == Core::Auth::EResult::Ok);
			const Server::FHeaders Sal = With(CookieSet(In("sal", "given by the admin"), "session_id"));
			const Server::FReply Same = Choose(Sal, "given by the admin");
			CHECK(Same.Status == 422 && Has(Same.Body, "the new password is the old one"));
			CHECK_EQ(Choose(Sal, "sal chose this one").Status, 200);
			CHECK(!LogIn("sal", "sal chose this one").empty());
			CHECK_EQ(AskAs(Now, "GET", "/api").Status, 200);
		});

		Run("logins: a forged, cut, changed, logged-out or expired token is no one's, and so are an archived user's and the stored hash (L2, L3, L10)", [&]
		{
			FLoginWorld World;
			const Server::FReply First = In("sal", SalPw, With("chosen-before"));
			const std::string Token = CookieSet(First, "session_id");
			CHECK(Token.size() >= 40);
			std::string SessionCookie;
			std::string DeviceCookie;
			for (const auto& [Name, Value] : First.Headers)
			{
				(Value.starts_with("session_id=") ? SessionCookie : DeviceCookie) = Value;
			}
			CHECK(Has(SessionCookie, "; Path=/api;") && Has(SessionCookie, "HttpOnly") && Has(SessionCookie, "SameSite=Strict") && Has(SessionCookie, "Max-Age=604800"));
			CHECK(Has(DeviceCookie, "strata_device=") && Has(DeviceCookie, "; Path=/api/session;") && Has(DeviceCookie, "HttpOnly") && Has(DeviceCookie, "SameSite=Strict"));
			CHECK(!Has(First.Body, Token)); // the token travels in the cookie only

			CHECK_EQ(AskAs(With(Token), "GET", "/api").Status, 200);
			CHECK_EQ(AskAs(With("chosen-before"), "GET", "/api").Status, 401); // a session id chosen before the login is never taken up
			CHECK_EQ(AskAs(With(Token.substr(0, Token.size() - 1)), "GET", "/api").Status, 401);
			std::string Changed = Token;
			Changed.at(5) = Changed.at(5) == 'A' ? 'B' : 'A';
			CHECK_EQ(AskAs(With(Changed), "GET", "/api").Status, 401);
			CHECK_EQ(AskAs(With(Core::Crypto::Sha256Hex(Token)), "GET", "/api").Status, 401); // what the database holds is no token
			CHECK_EQ(AskAs(With(Core::Crypto::NewToken()), "GET", "/api").Status, 401);
			CHECK_EQ(AskAs(With(std::string(5000, 'a')), "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"Cookie", "theme=dark; session_id=" + Token + "; other=1"}}, "GET", "/api").Status, 200);
			CHECK_EQ(AskAs({{"Cookie", "xsession_id=" + Token}}, "GET", "/api").Status, 401);

			const std::string Second = CookieSet(In("sal", SalPw), "session_id");
			CHECK(!Second.empty() && Second != Token); // a new token at every login
			CHECK_EQ(AskAs(With(Second), "POST", "/api/session/logout", FJsonDoc::object()).Status, 200);
			CHECK_EQ(AskAs(With(Second), "GET", "/api").Status, 401);
			CHECK_EQ(AskAs(With(Token), "GET", "/api").Status, 200); // the other session goes on

			// Nothing the database holds is the token.
			const auto LastSeen = [&](const std::string& Of, int64_t SecondsAgo)
			{
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Row = Base::Search(Env["res.users.session"], FDomain{{.Field = "token_hash", .OperatorCode = ST_EQ, .Value = Core::Crypto::Sha256Hex(Of)}});
					CHECK_EQ(Row.Num(), 1U);
					Core::Auth::ChangeKeyRows(Row, Env.Vals({{"last_seen", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (SecondsAgo * 1000000)})}}));
					Env.Commit();
				});
			};
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rows = Base::Search(Env["res.users.session"], FDomain());
				CHECK(Rows.Num() >= 2U);
				for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
				{
					CHECK(!Has(std::string(Rows[Index].Get("token_hash").AsStr()), Token));
				}
			});
			// Six days without use: still alive, and the use is noted. Eight: over, and the row goes.
			LastSeen(Token, int64_t{6} * 24 * 3600);
			const Server::FReply Used = Server::Handle("GET", "/api", "", With(Token));
			CHECK_EQ(Used.Status, 200);
			CHECK_EQ(CookieSet(Used, "session_id"), Token);                                                   // and the browser is told to keep it as long again
			CHECK_EQ(CookieSet(Server::Handle("GET", "/api", "", With(Token)), "session_id"), std::string()); // not with every request
			LastSeen(Token, int64_t{6} * 24 * 3600);
			CHECK_EQ(CookieSet(Server::Handle("GET", "/api/session", "", With(Token)), "session_id"), Token);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = Base::Search(Env["res.users.session"], FDomain{{.Field = "token_hash", .OperatorCode = ST_EQ, .Value = Core::Crypto::Sha256Hex(Token)}});
				CHECK(Row.Num() == 1 && FDatetimeValue::Now().Micros - Row.Get("last_seen").AsDatetime().Micros < 60 * int64_t{1000000});
			});
			LastSeen(Token, int64_t{8} * 24 * 3600);
			CHECK_EQ(AskAs(With(Token), "GET", "/api").Status, 401);
			AsSystem([&](FEnv& Env)
			{ CHECK(Base::Search(Env["res.users.session"], FDomain{{"token_hash", ST_EQ, Core::Crypto::Sha256Hex(Token)}}).IsEmpty()); });

			// Archiving a user ends their sessions, and they do not come back with the user.
			const std::string Third = CookieSet(In("sal", SalPw), "session_id");
			CHECK_EQ(AskAs(With(Third), "GET", "/api").Status, 200);
			const auto Active = [&](bool bActive)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"active", bActive}}));
					Env.Commit();
				});
			};
			Active(false);
			CHECK_EQ(AskAs(With(Third), "GET", "/api").Status, 401);
			CHECK_EQ(In("sal", SalPw).Status, 401);
			Active(true);
			CHECK_EQ(AskAs(With(Third), "GET", "/api").Status, 401);
			World.OwnClock();
			CHECK_EQ(In("sal", SalPw).Status, 200);
			// So does a password someone else sets.
			const std::string Fourth = CookieSet(In("sal", SalPw), "session_id");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"password", SalPw}}));
				Env.Commit();
			});
			CHECK_EQ(AskAs(With(Fourth), "GET", "/api").Status, 401);
		});
	}

	void GuessTests()
	{
		Run("logins: the first unknown login after a start costs what every later one and a wrong password do (problem 374)", [&]
		{
			FLoginWorld const World;
			std::string ErrorText;
			Server::FServer Started;
			CHECK(Started.Start("127.0.0.1", 0, ErrorText));
			Core::Crypto::Argon2idRuns();
			CHECK_EQ(In("nobody-here", "x").Status, 401);
			CHECK_EQ(Core::Crypto::Argon2idRuns(), uint64_t{2}); // two, as nobody is refused by one run alone; more told an unknown login from a wrong password, once after every start
			CHECK_EQ(In("nia", "not it").Status, 401);
			CHECK_EQ(Core::Crypto::Argon2idRuns(), uint64_t{2});
		});

		Run("logins: an unknown login and a wrong password read and cost the same, and the system, an empty password and a user without one never get in (L4, L5)", [&]
		{
			FLoginWorld World;
			Core::Auth::PasswordChecks();
			const Server::FReply Unknown = In("nobody-here", "x");
			CHECK_EQ(Core::Auth::PasswordChecks(), uint64_t{1});
			const Server::FReply Wrong = In("nia", "not it");
			CHECK_EQ(Core::Auth::PasswordChecks(), uint64_t{1});
			CHECK(Unknown.Status == 401 && Wrong.Status == 401 && Unknown.Body == Wrong.Body);
			CHECK(Wrong.Headers.empty()); // no cookie for a refusal
			const auto Never = std::to_array<std::pair<const char*, const char*>>({{"__system__", ""}, {"__system__", "admin"}, {"sam", ""}, {"sam", "anything"}, {"nia", ""}, {"", ""}, {"", "x"}, {"NIA", NiaPw}});
			for (const auto& [Login, Password] : Never)
			{
				const Server::FReply Reply = In(Login, Password);
				CHECK(Reply.Status == 401 && Reply.Body == Wrong.Body);
			}
			CHECK_EQ(Server::Handle("POST", "/api/session/login", R"({"login": ["nia"], "password": {"$ne": ""}})").Status, 401);
			CHECK_EQ(Server::Handle("POST", "/api/session/login", "not json").Status, 401);
			CHECK_EQ(Server::Handle("POST", "/api/session/login", "").Status, 401);
			CHECK_EQ(In("nia", std::string(2000, 'x')).Status, 401);
			World.OwnClock();
			CHECK_EQ(In("nia", NiaPw).Status, 200);
		});

		Run("logins: each wrong password doubles the wait up to 30 seconds, the right one is never refused, and a known browser is not slowed by others' guesses (L6)", [&]
		{
			FLoginWorld World;
			const std::string Device = CookieSet(In("sal", SalPw), "strata_device");
			CHECK(!Device.empty());
			for (int Index = 0; Index < 8; ++Index)
			{
				CHECK_EQ(In("sal", "a guess").Status, 401);
			}
			CHECK(World.Waits == (std::vector<double>{1, 2, 4, 8, 16, 30, 30})); // the first guess waits for nothing
			// The user at the browser they logged in from before: no wait, whatever others do to their login.
			World.Waits.clear();
			const Server::FReply Known = In("sal", SalPw, {{"Cookie", "strata_device=" + Device}});
			CHECK_EQ(Known.Status, 200);
			CHECK(World.Waits.empty());
			// That browser's own wrong guesses are counted for it alone.
			const std::string Next = CookieSet(Known, "strata_device");
			CHECK(!Next.empty() && Next != Device);
			CHECK_EQ(In("sal", "mistyped", {{"Cookie", "strata_device=" + Next}}).Status, 401);
			CHECK_EQ(In("sal", SalPw, {{"Cookie", "strata_device=" + Next}}).Status, 200);
			CHECK(World.Waits == (std::vector<double>{1}));
			// A device cookie that is used up, made up, or another user's is no help.
			World.Waits.clear();
			const std::string Nias = CookieSet(In("nia", NiaPw), "strata_device");
			for (const std::string& Cookie : {Device, std::string("made-up"), Nias})
			{
				CHECK_EQ(In("sal", "a guess", {{"Cookie", "strata_device=" + Cookie}}).Status, 401);
			}
			CHECK(World.Waits == (std::vector<double>{29, 30, 30})); // a second has passed since the last guess from elsewhere
			// From elsewhere the right password still gets in, after the wait already earned and no more.
			World.Waits.clear();
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK(World.Waits == (std::vector<double>{30}));
			// Getting in ends the count; and a count is forgotten after a quarter of an hour.
			World.Waits.clear();
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK(World.Waits == (std::vector<double>{1}));
			World.Time += 16.0 * 60;
			World.Waits.clear();
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK(World.Waits.empty());
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK(World.Waits == (std::vector<double>{1})); // counted from one again, not from where it was
			World.Time += 15.0 * 60;                        // not longer than a quarter of an hour: the count goes on
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK(World.Waits == (std::vector<double>{1, 4}));
			World.OwnClock();
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK(World.Waits.empty());
			// Without the tests' clock the wait is a real one.
			Core::Auth::Slowdown().SetClock(nullptr, nullptr);
			const auto Began = std::chrono::steady_clock::now(); // before the first guess: a busy computer only makes the two longer
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - Began).count() > 0.5); // the second waits a second from when the first began
		});

		Run("logins: a password that could not be checked is no refusal: nobody gets in, the log says why, and the next try works", [&]
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			std::ostringstream const Log;
			std::streambuf* const Usual = std::cerr.rdbuf(Log.rdbuf());
			Core::Crypto::InjectFault(Core::Crypto::EFault::NoArgon2id); // as when the computer has no memory left for the hash
			const Server::FReply Failed = In("eva", EvaPw);
			Core::Crypto::InjectFault(Core::Crypto::EFault::None); // before any CHECK, so that a failure here reaches nothing else
			std::cerr.rdbuf(Usual);
			CHECK_EQ(Failed.Status, 500);
			CHECK_EQ(CookieSet(Failed, "session_id"), std::string());
			CHECK(!Has(Failed.Body, "password functions") && !Has(Failed.Body, "Argon2id"));
			CHECK(Has(Log.str(), "the password functions failed: "));
			CHECK_EQ(AskAs(Sal, "GET", "/api").Status, 200);
			CHECK(World.Waits.empty());
			CHECK_EQ(In("eva", EvaPw).Status, 200);
			CHECK(World.Waits == (std::vector<double>{1})); // it counted as a wrong one: not a way to guess for nothing
			CHECK_EQ(In("eva", EvaPw).Status, 200);
			CHECK_EQ(World.Waits.size(), 1U); // and it is over: nobody waits behind it any more
		});
		Run("logins: one password tried at many logins counts for the network it comes from: past ten wrong ones the next waits, but not at a browser somebody logged in from before (486)", [&]
		{
			FLoginWorld World;
			const std::string Office = "198.51.100.7";
			const std::string Device = CookieSet(In("sal", SalPw, {{"Remote-Address", Office}}), "strata_device");
			for (int Nth = 0; Nth < 10; ++Nth)
			{
				CHECK_EQ(TryOne(Office), 401);
			}
			CHECK_EQ(TryOne("198.51.100.8"), 401);                                                                       // another network's
			CHECK_EQ(In("sal", SalPw, {{"Remote-Address", Office}, {"Cookie", "strata_device=" + Device}}).Status, 200); // a known browser of the office
			CHECK_EQ(In("eva", "mistyped", {{"Remote-Address", "198.51.100.8"}}).Status, 401);
			CHECK(World.Waits.empty());
			CHECK_EQ(TryOne("::ffff:198.51.100.7"), 401); // the eleventh, its address written another way
			CHECK(World.Waits == (std::vector<double>{30}));
			CHECK_EQ(In("nia", NiaPw, {{"Remote-Address", Office}}).Status, 200); // the right one is not refused, and forgets nothing:
			CHECK(World.Waits == (std::vector<double>{30, 30}));
			CHECK_EQ(TryOne(Office), 401); // that wait had room for this one,
			CHECK(World.Waits == (std::vector<double>{30, 30}));
			CHECK_EQ(TryOne(Office), 401); // and none is left for the next
			CHECK(World.Waits == (std::vector<double>{30, 30, 30}));
			World.Time += 15; // half of one is worked off
			CHECK_EQ(In("sam", "Winter2026", {{"Remote-Address", Office}}).Status, 401);
			CHECK(World.Waits == (std::vector<double>{30, 30, 30, 15}));
			World.OwnClock();
			CHECK_EQ(TryOne(Office), 401);
			CHECK(World.Waits.empty() && Core::Auth::Slowdown().SlowedNetworks() == 1);
		});
		Run("logins: what waits for its network delays nobody else at the login, and one turned away there leaves nothing behind (486)", [&]
		{
			FLoginWorld const World;
			const std::string Full = "198.51.100.7";
			std::vector<double> Waits;
			std::vector<int> Answers;
			const std::function<void(double)> Sleep = [&](double Wait)
			{
				Waits.push_back(Wait);
				if (Waits.size() < 3) // while one waits another comes from there, and a third
				{
					std::thread Next([&]
					{ Answers.push_back(TryOne(Full)); });
					Next.join();
				}
			};
			Core::Auth::Slowdown().SetClock([]() noexcept
			{ return 5000.0; }, Sleep);
			for (int Nth = 0; Nth < 10; ++Nth)
			{
				CHECK_EQ(TryOne(Full), 401);
			}
			CHECK_EQ(Core::Auth::Slowdown().SlowedKeys(), size_t{10});
			CHECK_EQ(In("nia", "a guess", {{"Remote-Address", Full}}).Status, 401);
			CHECK(Waits == (std::vector<double>{30, 30}) && Answers == (std::vector<int>{503, 401}));
			CHECK_EQ(Core::Auth::Slowdown().SlowedKeys(), size_t{12}); // nia's and the second's, and none of the third's
			CHECK_EQ(In("nia", "a guess", {{"Remote-Address", "198.51.100.8"}}).Status, 401);
			CHECK(Waits == (std::vector<double>{30, 30, 1})); // one wrong before it: a second, as without the network's wait
		});
		Run("logins: half a minute is the longest a network's wrong passwords make anybody wait, and no more than twice ten are remembered (486)", [&]
		{
			FLoginWorld const World;
			double Time = 5000;
			std::vector<double> Waits;
			Core::Auth::Slowdown().SetClock([&]() noexcept
			{ return Time; }, [&](double Wait)
			{ Waits.push_back(Wait); }); // a wait passes in no time: as if all came at once
			for (int Nth = 0; Nth < 25; ++Nth)
			{
				CHECK_EQ(TryOne("198.51.100.7"), 401);
			}
			CHECK(Waits == std::vector<double>(15, 30.0));
			Time += 11.0 * 30;
			CHECK_EQ(TryOne("198.51.100.7"), 401);
			CHECK_EQ(Waits.size(), size_t{15});
		});
		Run("logins: an IPv6 customer's networks count together as well, each for itself and all for the site (486)", [&]
		{
			FLoginWorld const World;
			std::vector<double> Waits;
			Core::Auth::Slowdown().SetClock([]() noexcept
			{ return 5000.0; }, [&](double Wait)
			{ Waits.push_back(Wait); });
			const auto Fill = [&](const std::string& Network)
			{
				for (int Nth = 0; Nth < 10; ++Nth)
				{
					CHECK_EQ(TryOne(Network + "::" + std::to_string(Nth + 1)), 401);
				}
			};
			Fill("2001:db8:1:1");
			CHECK(Waits.empty());
			CHECK_EQ(In("nia", NiaPw, {{"Remote-Address", "2001:db8:1:1::99"}}).Status, 200);
			CHECK(Waits == (std::vector<double>{30}));
			for (const char* Network : {"2001:db8:1:2", "2001:db8:1:3", "2001:db8:1:4", "2001:db8:1:5", "2001:db8:1:6", "2001:db8:1:7", "2001:db8:1:8"})
			{
				Fill(Network);
			}
			CHECK_EQ(Waits.size(), size_t{1});
			CHECK_EQ(TryOne("2001:db8:1:9::1"), 401); // eight times ten from the site, and none yet from this network of it
			CHECK(Waits == (std::vector<double>{30, 3.75}));
			CHECK_EQ(TryOne("2001:db8:2:9::1"), 401); // another site
			CHECK_EQ(Waits.size(), size_t{2});
		});
		Run("logins: a network whose wrong passwords are worked off is forgotten when many are kept, and no other is (486)", [&]
		{
			FLoginWorld World;
			World.OwnClock(2); // from two networks on, what is over is looked for
			auto& Slowdown = Core::Auth::Slowdown();
			CHECK_EQ(TryOne("198.51.100.1"), 401);
			for (int Nth = 0; Nth < 4; ++Nth)
			{
				CHECK_EQ(TryOne("198.51.100.2"), 401);
			}
			World.Time += 61; // the first one's is over, two of the second's are not
			CHECK_EQ(TryOne("198.51.100.3"), 401);
			CHECK_EQ(Slowdown.SlowedNetworks(), size_t{2});
			World.Time += 59; // all are over now, but it was looked at less than a minute ago
			CHECK_EQ(TryOne("198.51.100.4"), 401);
			CHECK_EQ(Slowdown.SlowedNetworks(), size_t{3});
			World.Time += 2;
			CHECK_EQ(TryOne("198.51.100.5"), 401);
			CHECK_EQ(Slowdown.SlowedNetworks(), size_t{2}); // the last two
			CHECK(World.Waits.empty());
		});
		Run("logins: guesses at other logins, however many, make room for none whose quarter of an hour still runs", [&]
		{
			FLoginWorld World;
			World.OwnClock(2);                                       // from two logins on, what is over is looked for
			for (const char* Login : {"one", "two", "three", "One"}) // One is another login than one, and is counted apart (F18)
			{
				CHECK_EQ(In(Login, "a guess").Status, 401);
				World.Time += 0.125;
			}
			CHECK(World.Waits.empty());
			CHECK_EQ(Core::Auth::Slowdown().SlowedKeys(), size_t{4});
			CHECK_EQ(In("one", "a guess").Status, 401); // not forgotten for the others
			CHECK(World.Waits == (std::vector<double>{0.5}));
			World.Time += (15.0 * 60) - 0.25; // the others' time is over, one's is not
			CHECK_EQ(In("five", "a guess").Status, 401);
			CHECK_EQ(Core::Auth::Slowdown().SlowedKeys(), size_t{2});
			World.Time += 0.5; // now one's is over too, but the table was read through less than a minute ago
			CHECK_EQ(In("six", "a guess").Status, 401);
			CHECK_EQ(Core::Auth::Slowdown().SlowedKeys(), size_t{3});
			World.Time += 60;
			CHECK_EQ(In("seven", "a guess").Status, 401);
			CHECK_EQ(Core::Auth::Slowdown().SlowedKeys(), size_t{3}); // five, six, seven
			World.Time += 16.0 * 60;
			World.Waits.clear();
			CHECK_EQ(In("five", "a guess").Status, 401); // a login that is in the table is no reason to read through it
			CHECK(World.Waits.empty() && Core::Auth::Slowdown().SlowedKeys() == 3);
			World.OwnClock(1); // the tests' clock starts over, and so does what is remembered
			CHECK_EQ(Core::Auth::Slowdown().SlowedKeys(), size_t{0});
			World.Time = 1000;
			CHECK_EQ(In("one", "a guess").Status, 401);
			World.Time += 16.0 * 60;
			CHECK_EQ(In("two", "a guess").Status, 401);
			CHECK_EQ(Core::Auth::Slowdown().SlowedKeys(), size_t{1});
			World.OwnClock();
		});

		Run("logins: wrong passwords other servers tell of slow attempts here too, and a right one there forgets only those", [&]
		{
			FLoginWorld World;
			auto& Slowdown = Core::Auth::Slowdown();
			const std::string Sal = Core::Crypto::Sha256Hex("login\n" + Core::Crypto::Sha256Hex("sal"));
			std::vector<std::pair<std::string, bool>> Told;
			Slowdown.TellOthersBy([&](const std::string& KeyHash, bool bRight)
			{ Told.emplace_back(KeyHash, bRight); });
			for (int Index = 0; Index < 3; ++Index)
			{
				Slowdown.HearFromAnother(Sal, false);
			}
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK(World.Waits == (std::vector<double>{4}));                          // three failures elsewhere: as if three were made here
			CHECK(Told == (std::vector<std::pair<std::string, bool>>{{Sal, true}})); // the key's hash, never the login
			CHECK_EQ(Slowdown.SlowedKeys(), size_t{0});                              // the owner is in: all is forgotten
			// One wrong here and two told of; a right one elsewhere forgets the two only.
			World.Waits.clear();
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK(Told.back() == (std::pair<std::string, bool>{Sal, false}));
			Slowdown.HearFromAnother(Sal, false);
			Slowdown.HearFromAnother(Sal, false);
			Slowdown.HearFromAnother(Sal, true);
			Slowdown.HearFromAnother(Core::Crypto::Sha256Hex("nobody"), true); // right for a key not here: nothing is kept for it
			CHECK_EQ(Slowdown.SlowedKeys(), size_t{1});
			World.Time += 5;
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK(World.Waits.empty()); // its one second is long over
			// Told of more than a quarter of an hour ago: forgotten.
			Slowdown.HearFromAnother(Sal, false);
			World.Time += (15.0 * 60) + 1;
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK(World.Waits.empty());
			Slowdown.TellOthersBy(nullptr);
			// An attempt that was no failure, its code still to come, forgets nothing others told of: the next one waits as well.
			Slowdown.HearFromAnother(Sal, false);
			Slowdown.HearFromAnother(Sal, false);
			CHECK(Slowdown.Check("login\n" + Core::Crypto::Sha256Hex("sal"), 0, {}, []() noexcept
			{ return Core::Auth::EOutcome::Half; }) == Core::Auth::EOutcome::Half);
			CHECK_EQ(Slowdown.SlowedKeys(), size_t{1});
			CHECK_EQ(In("sal", SalPw).Status, 200);
			CHECK(World.Waits == (std::vector<double>{2, 2}));
			CHECK_EQ(In("sal", "a guess").Status, 401);
			CHECK_EQ(Told.size(), size_t{4}); // told to none any more
		});

		Run("logins: what other servers tell of logins new here is let go past twice the table's size", [&]
		{
			FLoginWorld World;
			World.OwnClock(2);
			auto& Slowdown = Core::Auth::Slowdown();
			for (const char* Key : {"one", "two", "three", "four", "five"})
			{
				Slowdown.HearFromAnother(Core::Crypto::Sha256Hex(Key), false);
			}
			CHECK_EQ(Slowdown.SlowedKeys(), size_t{4});
			Slowdown.HearFromAnother(Core::Crypto::Sha256Hex("one"), false); // one it has is still counted
			World.Time += 61;
			Slowdown.HearFromAnother(Core::Crypto::Sha256Hex("five"), false);
			CHECK_EQ(Slowdown.SlowedKeys(), size_t{4});
			World.OwnClock();
		});

		Run("logins: guesses that arrive together wait one behind the other, as if each of the others had failed", [&]
		{
			FLoginWorld World;
			std::mutex Mutex;
			std::condition_variable Go;
			bool bOpen = false;
			std::vector<double> Waits;
			std::atomic<int> Busy{0};
			std::atomic<int> Refused{0};
			Core::Auth::Slowdown().SetClock([]() noexcept
			{ return 5000.0; },
			                                [&](double Wait)
			{
				std::unique_lock<std::mutex> Lock(Mutex);
				Waits.push_back(Wait);
				Go.wait(Lock, [&]
				{ return bOpen; });
			});
			const auto Sleeping = [&]
			{
				std::scoped_lock<std::mutex> const Lock(Mutex);
				return Waits.size();
			};
			std::vector<std::thread> Threads;
			Threads.reserve(6);
			for (int Index = 0; Index < 6; ++Index) // nobody has guessed at nia before; from six addresses
			{
				Threads.emplace_back([&, Index]
				{
					const int Status = In("nia", "a guess", {{"Remote-Address", "203.0.113." + std::to_string(Index + 1)}}).Status;
					Busy += Status == 503;
					Refused += Status == 401;
				});
			}
			Becomes([&]
			{ return Sleeping() >= 4 && Busy >= 1 && Refused >= 1; });
			CHECK_EQ(Refused.load(), 1); // one went ahead; the rest of a burst is not that many guesses for free
			CHECK_EQ(Busy.load(), 1);
			{
				std::scoped_lock<std::mutex> const Lock(Mutex);
				std::ranges::stable_sort(Waits);
				CHECK(Waits == (std::vector<double>{1, 3, 7, 15}));
				bOpen = true;
			}
			Go.notify_all();
			for (std::thread& Thread : Threads)
			{
				Thread.join();
			}
			CHECK_EQ(Refused.load(), 5);
			// The right password at that moment is in the same line, and ends the count for who comes after.
			World.OwnClock();
			World.Time = 6000;
			CHECK_EQ(In("nia", NiaPw).Status, 200);
			CHECK_EQ(Core::Auth::Slowdown().SlowedKeys(), size_t{0});
			World.OwnClock();
		});

		Run("logins: what reached the tables some other way lets nobody in who may not", [&]
		{
			FLoginWorld World;
			const auto Session = [&](const std::string& Token, const char* Kind)
			{
				st_id Id = 0;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Row = Base::Search(Env["res.users.session"], FDomain{{.Field = "token_hash", .OperatorCode = ST_EQ, .Value = Core::Crypto::Sha256Hex(Token)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = Kind}});
					Id = Row.IsEmpty() ? 0 : Row.Id();
				});
				return Id;
			};
			const auto Expired = [&](st_id Id)
			{
				AsSystem([&](FEnv& Env)
				{
					Core::Auth::ChangeKeyRows(Env["res.users.session"].Browse({Id}), Env.Vals({{"expires", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - 1000000})}}));
					Env.Commit();
				});
			};
			const Server::FHeaders Before = LogIn("nia", NiaPw); // open while nia's password is changed past the model below
			// A hash of nothing is no password.
			PutRaw("res_users", World.Nia, "password", FValue(std::string_view(Core::Crypto::HashPassword(""))));
			CHECK_EQ(In("nia", "").Status, 401);
			// The system with a password, and not archived any more; with a key of its own.
			PutRaw("res_users", 1, "password", FValue(std::string_view(Core::Crypto::HashPassword("the system's own"))));
			PutRaw("res_users", 1, "active", FValue(true));
			CHECK_EQ(In("__system__", "the system's own").Status, 401);
			std::string ErrorText;
			CHECK(!Core::Auth::SetPassword("__system__", "long enough for anyone", ErrorText) && Has(ErrorText, "who can log in"));
			const std::string Key = Core::Crypto::Hex(Core::Crypto::RandomBytes(20));
			AsSystem([&](FEnv& Env)
			{
				Core::Auth::MakeKeyRow(Env, "res.users.apikeys", Env.Vals({{"name", "root's"}, {"user_id", FValue::Ref(1)}, {"index", Key.substr(0, 8)}, {"key", "$sha256$" + Core::Crypto::Sha256Hex(Key)}}));
				Env.Commit();
			});
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Key}}, "GET", "/api").Status, 401);
			// A user archived past the model, so that their session and their key were left.
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const std::string SalKey = AskAs(Sal, "POST", "/api/session/apikeys", FJsonDoc{{"name", "script"}, {"password", SalPw}}).Text("key");
			const Server::FHeaders ByKey{{"Authorization", "Bearer " + SalKey}};
			CHECK_EQ(AskAs(ByKey, "GET", "/api").Status, 200);
			PutRaw("res_users", World.Sal, "active", FValue(false));
			CHECK_EQ(AskAs(ByKey, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs(Sal, "GET", "/api").Status, 401);
			CHECK(Core::Auth::ChangePassword({World.Sal, TokenOf(Sal)}, SalPw, "another good one").Result == Core::Auth::EResult::Wrong);
			CHECK(Core::Auth::ChangePassword({987654, TokenOf(Sal)}, SalPw, "another good one").Result == Core::Auth::EResult::Wrong); // a user who is not there (deleted meanwhile): as a wrong password
			PutRaw("res_users", World.Sal, "active", FValue(true));
			CHECK_EQ(AskAs(Sal, "GET", "/api").Status, 401); // the session went when it was used
			CHECK_EQ(AskAs(ByKey, "GET", "/api").Status, 200);

			// A password as an Odoo database keeps it: taken, and kept our way from then on. It is the same password: the logins
			// open under it stay.
			PutRaw("res_users", World.Nia, "password",
			       FValue("$pbkdf2-sha512$25000$MDEyMzQ1Njc4OWFiY2RlZg$NAtVcXr7DbXedVbBm.JvbbmENXwAmeETSMIk.8rC9F5GBbGumPcNIpwLppBM7vaXnbPUqZhH3UgUjzNRgCPZMg"));
			const Server::FReply First = In("nia", "correct horse");
			CHECK_EQ(First.Status, 200);
			AsSystem([&](FEnv& Env)
			{ CHECK(Env["res.users"].Browse({World.Nia}).Get("password").AsStr().rfind("$argon2id$", 0) == 0); });
			CHECK_EQ(AskAs(Before, "GET", "/api").Status, 200);
			const Server::FReply Second = In("nia", "correct horse");
			CHECK_EQ(Second.Status, 200);

			// The hour's vacuum clears away the sessions that are over, and no other.
			const std::string Old = CookieSet(First, "session_id");
			const std::string Other = CookieSet(Second, "session_id");
			Expired(Session(Old, "session"));
			// A device token that is over is a stranger's: its attempts are counted with everyone's.
			const std::string Device = CookieSet(Second, "strata_device");
			CHECK_EQ(In("nia", "a guess").Status, 401);
			Expired(Session(Device, "device"));
			World.Waits.clear();
			CHECK_EQ(In("nia", "a guess", {{"Cookie", "strata_device=" + Device}}).Status, 401);
			CHECK(World.Waits == (std::vector<double>{1}));
			CHECK_EQ(In("nia", "correct horse").Status, 200);
			CHECK(Session(Old, "session") != 0); // a login is no reason to look for them
			Core::Auth::ForgetEndedLogins();
			CHECK_EQ(Session(Old, "session"), st_id{0});
			CHECK(Session(Other, "session") != 0);
			// A new password ends the sessions and makes every browser a stranger's again.
			const Server::FReply Last = In("nia", "correct horse");
			const std::string Now = CookieSet(Last, "session_id");
			const std::string Browser = CookieSet(Last, "strata_device");
			CHECK(Session(Now, "session") != 0 && Session(Browser, "device") != 0);
			std::string Why;
			CHECK(Core::Auth::SetPassword("nia", "a different horse", Why));
			CHECK(!Session(Now, "session") && !Session(Browser, "device"));
		});

		Run("logins: a fifth attempt that would have to wait is answered 503 at once, and the rest of the server goes on answering (L7)", [&]
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			std::mutex Mutex;
			std::condition_variable Go;
			bool bOpen = false;
			std::atomic<int> Sleeping{0};
			std::atomic<int> Busy{0};
			std::atomic<int> Refused{0};
			Core::Auth::Slowdown().SetClock([]() noexcept
			{ return 5000.0; },
			                                [&](double)
			{
				++Sleeping;
				std::unique_lock<std::mutex> Lock(Mutex);
				Go.wait(Lock, [&]
				{ return bOpen; });
			});
			const std::string Device = CookieSet(In("nia", NiaPw), "strata_device");
			const auto Known = [&]
			{ return In("nia", "a guess", {{"Cookie", "strata_device=" + Device}}).Status; };
			CHECK_EQ(Known(), 401);
			CHECK_EQ(In("nia", "a guess").Status, 401); // from here on, attempts on this login wait
			std::vector<std::thread> Threads;
			std::string RetryAfter;
			std::mutex Note;
			const auto GuessFrom = [&](const std::string& Address)
			{
				Threads.emplace_back([&, Sender = std::string(Address)]
				{
					const Server::FReply Reply = In("nia", "a guess", {{"Remote-Address", Sender}});
					if (Reply.Status == 503)
					{
						std::scoped_lock<std::mutex> const Lock(Note);
						RetryAfter = Reply.Header("Retry-After");
						++Busy;
					}
					else if (Reply.Status == 401)
					{
						++Refused;
					}
				});
			};
			const auto AwaitWaiting = [&](int Asleep, int Turned)
			{
				Becomes([&]() noexcept
				{ return Sleeping >= Asleep && Busy >= Turned; });
				CHECK_EQ(Sleeping.load(), Asleep);
				CHECK_EQ(Busy.load(), Turned);
			};
			for (const char* Address : {"2001:db8:1:1::a", "2001:db8:1:1::b", "2001:db8:1:1::c"})
			{
				GuessFrom(Address);
			}
			AwaitWaiting(2, 1);       // one network (a /64) takes two of the places at the most: others are still let in
			GuessFrom("203.0.113.2"); // one after the other: which comes first decides who is turned away
			AwaitWaiting(3, 1);
			GuessFrom("::ffff:203.0.113.2");
			AwaitWaiting(4, 1);
			GuessFrom("2001:db8:1:2::a");
			AwaitWaiting(4, 2);
			CHECK_EQ(RetryAfter, std::string("1"));
			CHECK_EQ(Core::Auth::Slowdown().HoldersOfPlaces(), size_t{2}); // the /64 twice, 203.0.113.2 written two ways: the last, turned away, left nothing (S13)
			CHECK_EQ(AskAs(Sal, "GET", "/api").Status, 200);               // others are served meanwhile
			CHECK_EQ(In("sal", SalPw).Status, 200);                        // and so is a login nobody is guessing at
			// Those who sleep are not in the way of changing the apps, which waits for everyone who is at work.
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/look", FJsonDoc::object()).Status, 200);
			// A browser the user logged in from has places of its own to wait in.
			Threads.emplace_back([&]
			{ CHECK_EQ(Known(), 401); });
			Becomes([&]() noexcept
			{ return Sleeping >= 5; });
			CHECK_EQ(Sleeping.load(), 5);
			Core::Crypto::Argon2idMostAtOnce();
			{
				std::scoped_lock<std::mutex> const Lock(Mutex);
				bOpen = true;
			}
			Go.notify_all();
			for (std::thread& Thread : Threads)
			{
				Thread.join();
			}
			CHECK_EQ(Refused.load(), 4);
			CHECK_EQ(Core::Auth::Slowdown().HoldersOfPlaces(), size_t{0});
			CHECK(Core::Crypto::Argon2idMostAtOnce() <= 2); // guesses at one login are checked one after the other; the browser's beside them
			World.OwnClock();
		});

		Run("logins: guesses at one's own password, once logged in, are held back too, wherever it is asked", [&]
		{
			FLoginWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const auto GuessAs = [](const Server::FHeaders& Who)
			{ return AskAs(Who, "POST", "/api/session/apikeys", FJsonDoc{{"name", "more"}, {"password", "a guess"}}).Status; };
			const auto MakeKey = [&]
			{ return GuessAs(Eva); };
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const std::string Browser = CookieSet(In("eva", EvaPw), "strata_device");
			const auto GuessAtLogin = [&]
			{ return In("eva", "a guess", {{"Cookie", "strata_device=" + Browser}}).Status; };
			std::mutex Mutex;
			std::condition_variable Go;
			bool bOpen = false;
			std::atomic<int> Sleeping{0};
			std::atomic<int> Passes{0};
			int Expected = 0;
			Core::Auth::Slowdown().SetClock([]() noexcept
			{ return 5000.0; },
			                                [&](double)
			{
				std::unique_lock<std::mutex> Lock(Mutex);
				const bool bFirst = ++Sleeping == 1;
				Go.wait(Lock, [&]
				{ return bOpen || (bFirst && Passes > 0); });
			});
			CHECK_EQ(MakeKey(), 422); // from here on they wait
			CHECK_EQ(GuessAs(Nia), 422);
			CHECK_EQ(GuessAtLogin(), 401);
			std::atomic<int> Answered = 0; // out here: a guess still waiting when the block below ends counts in when let go
			std::vector<std::thread> Threads;
			const auto Waits = [&](const Server::FHeaders& Who)
			{
				const int Now = ++Expected;
				Threads.emplace_back([&GuessAs, Headers = Server::FHeaders(Who)]
				{ GuessAs(Headers); });
				Becomes([&]() noexcept
				{ return Sleeping >= Now; });
				return Sleeping == Now;
			};
			const bool bFirst = Waits(Eva);
			const bool bSecond = Waits(Eva);
			if (bFirst && bSecond)
			{                      // a third is turned away whichever way it comes; the password being right makes no difference
				CHECK(Waits(Nia)); // and one person takes no place from another
				CHECK_EQ(MakeKey(), 503);
				CHECK_EQ(GuessAtLogin(), 503); // at the login of a browser of theirs as well
				CHECK_EQ(AskAs(Eva, "POST", "/api/session/password", FJsonDoc{{"old", EvaPw}, {"new", "another good one"}}).Status, 503);
				CHECK_EQ(AskAs(Eva, "POST", "/api/session/password/give", FJsonDoc{{"id", World.Sal}, {"new", "something long"}, {"password", EvaPw}}).Status, 503);
				// One of the two is through: there is room for one, and for no more.
				{
					std::scoped_lock<std::mutex> const Lock(Mutex);
					Passes = 1;
				}
				Go.notify_all();
				Threads.at(0).join();
				Threads.erase(Threads.begin());
				for (int Nth = 0; Nth < 2; ++Nth)
				{
					Threads.emplace_back([&]
					{ Answered += GuessAs(Eva) == 503; });
				}
				Becomes([&]() noexcept
				{ return Answered >= 1 || Sleeping > Expected + 1; });
				CHECK_EQ(Answered.load(), 1);
			}
			{
				std::scoped_lock<std::mutex> const Lock(Mutex);
				bOpen = true;
			}
			Go.notify_all();
			for (std::thread& Thread : Threads)
			{
				Thread.join();
			}
			World.OwnClock();
			CHECK_EQ(LogIn("sal", SalPw).empty(), false); // nobody's password was changed
			// No login, however it is written, counts against what a logged-in user tries.
			for (const std::string& Login : {std::string("eva"), std::string("eva\nown"), "own\n" + std::to_string(World.Eva)})
			{
				CHECK_EQ(In(Login, "a guess").Status, 401);
			}
			CHECK_EQ(MakeKey(), 422);
			CHECK(World.Waits.empty());
			CHECK_EQ(MakeKey(), 422);
			CHECK(World.Waits == (std::vector<double>{1}));
		});
	}

	void KeyAndSessionTests()
	{
		Run("logins: a refused new password changes nothing, and the shortest one allowed is taken", [&]
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			CHECK_EQ(AskAs(Sal, "POST", "/api/session/password", FJsonDoc{{"old", SalPw}, {"new", "seven77"}}).Status, 422);
			CHECK_EQ(AskAs(Sal, "GET", "/api").Status, 200);
			CHECK_EQ(In("sal", "seven77").Status, 401);
			CHECK_EQ(AskAs(Sal, "POST", "/api/session/password", FJsonDoc{{"old", SalPw}, {"new", "eight888"}}).Status, 200);
			CHECK_EQ(In("sal", "eight888").Status, 200);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"login", "nia@example.com"}}));
				Env.Commit();
			});
			std::string ErrorText;
			CHECK(!Core::Auth::SetPassword("nia@example.com", "NIA@example.com", ErrorText) && Has(ErrorText, "may not be the login"));
		});

		Run("logins: an API key is shown once and kept as a hash, works as its user, and stops when revoked, expired or its user must change password (L11, L12)", [&]
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const char* Keys = "/api/session/apikeys";
			CHECK_EQ(AskAs(Sal, "POST", Keys, ParseJson(R"({"name": "script", "password": "wrong"})")).Status, 422);
			CHECK_EQ(AskAs(Sal, "POST", Keys, FJsonDoc{{"password", SalPw}}).Status, 422); // a key has a name
			for (const char* Never : {"2001-01-01 00:00:00", "soon", "2031-02-30 00:00:00"})
			{
				CHECK_EQ(AskAs(Sal, "POST", Keys, FJsonDoc{{"name", "old"}, {"password", SalPw}, {"expiration", Never}}).Status, 422);
			}
			CHECK_EQ(AskAs(Sal, "GET", Keys).Body.size(), size_t{0});
			const FRemote Brief = AskAs(Sal, "POST", Keys, FJsonDoc{{"name", "brief"}, {"password", SalPw}, {"expiration", "2101-01-31 00:00:00"}});
			CHECK(Brief.Status == 200 && AskAs(Sal, "GET", Keys).Body.at(0).at("expiration_date") == "2101-01-31 00:00:00");
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Brief.Text("key")}}, "GET", "/api").Status, 200);
			CHECK_EQ(AskAs(Sal, "GET", Keys).Body.at(0).at("create_date").get<std::string>().substr(0, 10), FDatetimeValue::Now().ToString().substr(0, 10));
			CHECK_EQ(AskAs(Eva, "POST", "/api/session/apikeys/revoke", ParseJson(R"({"id": 999999})")).Status, 404); // there is none
			for (const char* Whose : {"{}", R"({"id": "1"})", R"({"id": null})"})
			{ // which one is said with a number, or nothing is done
				CHECK_EQ(AskAs(Eva, "POST", "/api/session/apikeys/revoke", ParseJson(Whose)).Status, 422);
				CHECK_EQ(AskAs(Eva, "POST", "/api/session/apikeys/of", ParseJson(Whose)).Status, 422);
				CHECK_EQ(AskAs(Eva, "POST", "/api/session/password/give", ParseJson(Whose)).Status, 422);
			}
			CHECK_EQ(AskAs(Sal, "POST", "/api/session/apikeys/revoke", FJsonDoc{{"id", Brief.Body["id"]}}).Status, 200);
			const FRemote Made = AskAs(Sal, "POST", Keys, FJsonDoc{{"name", "script"}, {"password", SalPw}});
			CHECK_EQ(Made.Status, 200);
			const std::string Key = Made.Text("key");
			const st_id KeyId = Made.Body.value("id", int64_t{0});
			CHECK_EQ(Key.size(), size_t{40});
			const Server::FHeaders ByKey{{"Authorization", "Bearer " + Key}};

			// It works as sal: sal's order and no other.
			const FRemote Found = On(ByKey, "sale.order", "search");
			CHECK(Found.Status == 200 && Found.Body["ids"] == IdList({World.Own}));
			const FRemote Me = AskAs(ByKey, "GET", "/api/session");
			CHECK(Me.Status == 200 && Me.Body["uid"] == World.Sal);
			CHECK_EQ(AskAs({{"Authorization", "bearer " + Key}}, "GET", "/api").Status, 200);

			// Listed without the key; nothing kept is the key.
			const FRemote Listed = AskAs(Sal, "GET", Keys);
			CHECK(Listed.Status == 200 && Listed.Body.size() == 1 && Listed.Body[0]["name"] == "script" && Listed.Body[0]["id"] == KeyId);
			CHECK(!Has(Listed.Body.dump(), Key) && !Has(Listed.Body.dump(), "sha256"));
			CHECK_EQ(AskAs(Nia, "GET", Keys).Body.size(), size_t{0});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Row = Env["res.users.apikeys"].Browse({KeyId});
				const std::string Kept(Row.Get("key").AsStr());
				CHECK(Kept == "$sha256$" + Core::Crypto::Sha256Hex(Key) && !Has(Kept, Key));
				CHECK_EQ(std::string(Row.Get("index").AsStr()), Key.substr(0, 8));
			});

			// A key that leaked cannot make itself permanent.
			CHECK_EQ(AskAs(ByKey, "POST", "/api/session/password", FJsonDoc{{"old", SalPw}, {"new", "another good one"}}).Status, 403);
			CHECK_EQ(AskAs(ByKey, "POST", Keys, FJsonDoc{{"name", "more"}, {"password", SalPw}}).Status, 403);
			CHECK_EQ(AskAs(ByKey, "POST", "/api/session/apikeys/revoke", ParseJsonWithIds(R"({"id": #})", {KeyId})).Status, 403);
			CHECK_EQ(AskAs(ByKey, "GET", Keys).Status, 200);

			// Changed, cut or empty: no one.
			std::string Altered = Key;
			Altered.at(39) = Altered.at(39) == '0' ? '1' : '0';
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Altered}}, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Key.substr(0, 39)}}, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Key.substr(0, 8)}}, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"Authorization", "Bearer "}}, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs({{"Authorization", "Digest " + Key}}, "GET", "/api").Status, 401); // as many letters, another word
			CHECK_EQ(AskAs({{"Authorization", "Bearer $sha256$" + Core::Crypto::Sha256Hex(Key)}}, "GET", "/api").Status, 401);

			// Past its date; of a user who must first choose a new password.
			const auto Set = [&](const char* Model, st_id Id, const char* Field, const FValue& Value)
			{
				AsSystem([&](FEnv& Env)
				{
					const Core::FMakingKeysToLogIn AsTheLoginCode; // a key is changed by the login code alone
					Base::Write(Env[Model].Browse({Id}), Env.Vals({{Field, Value}}));
					Env.Commit();
				});
			};
			Set("res.users.apikeys", KeyId, "expiration_date", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - 1000000}));
			CHECK_EQ(AskAs(ByKey, "GET", "/api").Status, 401);
			Set("res.users.apikeys", KeyId, "expiration_date", FValue());
			CHECK_EQ(AskAs(ByKey, "GET", "/api").Status, 200);
			Set("res.users", World.Sal, "must_change_password", FValue(true));
			CHECK_EQ(AskAs(ByKey, "GET", "/api").Status, 401);
			Set("res.users", World.Sal, "must_change_password", FValue(false));
			CHECK_EQ(AskAs(ByKey, "GET", "/api").Status, 200);

			// Only its owner, or someone who manages users, takes it away.
			CHECK_EQ(AskAs(Nia, "POST", "/api/session/apikeys/revoke", ParseJsonWithIds(R"({"id": #})", {KeyId})).Status, 404);
			CHECK_EQ(AskAs(ByKey, "GET", "/api").Status, 200);
			CHECK_EQ(AskAs(Eva, "POST", "/api/session/apikeys/revoke", ParseJsonWithIds(R"({"id": #})", {KeyId})).Status, 200);
			CHECK_EQ(AskAs(ByKey, "GET", "/api").Status, 401);
			CHECK_EQ(AskAs(Sal, "GET", Keys).Body.size(), size_t{0});
		});

		Run("logins: a person sees where they are logged in and ends any of them; who manages users does so for others, nobody else", [&]
		{
			FLoginWorld World;
			const auto Enter = [&](const char* Login, const char* Password, const char* Agent, const char* Address)
			{ return With(CookieSet(In(Login, Password, {{"User-Agent", Agent}, {Server::RemoteAddress, Address}}), "session_id")); };
			const auto Shown = [](const Server::FHeaders& Who)
			{ return AskAs(Who, "GET", "/api/session/logins"); };
			const Server::FHeaders Home = Enter("sal", SalPw, "Mozilla/5.0 (Windows NT 10.0) AppleWebKit/537.36 Chrome/143.0 Safari/537.36 Edg/143.0", "10.0.0.5");
			const Server::FHeaders Phone = Enter("sal", SalPw, "Mozilla/5.0 (iPhone) Version/19.0 Safari/604.1", "10.0.0.6");
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const FRemote Both = Shown(Phone);
			CHECK_EQ(Both.Body.size(), size_t{2}); // nobody else's, and no device's
			const FJsonDoc& First = Both.Body[0];
			const FJsonDoc& Second = Both.Body[1];
			CHECK(First["this"] == true && First["browser"] == "Safari" && First["system"] == "iPhone" && First["address"] == "10.0.0.6");
			CHECK(Second["this"] == false && Second["browser"] == "Edge" && Second["system"] == "Windows" && Second["address"] == "10.0.0.5");
			CHECK(First["begun"].is_string() && First["last_seen"].is_string() && !Has(Both.Body.dump(), "token"));
			CHECK(Shown(Nia).Body.size() == 1 && Shown(Nia).Body.at(0).at("browser") == FJsonDoc(""));

			// Ended: one's own, never another's, and the answer does not tell a stranger's from none.
			const st_id Homes = Second["id"].get<st_id>();
			const st_id Phones = First["id"].get<st_id>();
			const auto End = [](const Server::FHeaders& Who, const FJsonDoc& What)
			{ return AskAs(Who, "POST", "/api/session/logins/end", What); };
			const FRemote Strangers = End(Nia, {{"id", Homes}});
			const FRemote None = End(Nia, {{"id", 999999}});
			CHECK(Strangers.Status == 404 && None.Status == 404 && Strangers.Error() == None.Error());
			CHECK_EQ(End(Phone, FJsonDoc::object()).Status, 422);
			CHECK_EQ(End(Phone, {{"others", false}}).Status, 422);
			CHECK_EQ(AskAs(Home, "GET", "/api/session").Status, 200);
			CHECK_EQ(End(Phone, {{"id", Homes}}).Status, 200);
			CHECK_EQ(AskAs(Home, "GET", "/api/session").Status, 401);
			const Server::FHeaders Again = LogIn("sal", SalPw);
			const Server::FHeaders More = LogIn("sal", SalPw);
			const FRemote Others = End(Phone, {{"others", true}});
			CHECK(Others.Status == 200 && Others.Body["ended"] == 2 && End(Phone, {{"others", true}}).Body.at("ended") == 0);
			CHECK(AskAs(Again, "GET", "/api/session").Status == 401 && AskAs(More, "GET", "/api/session").Status == 401 && AskAs(Phone, "GET", "/api/session").Status == 200);
			CHECK_EQ(AskAs(Nia, "GET", "/api/session").Status, 200);

			// Somebody else's: for who manages users.
			const auto Of = [&](const Server::FHeaders& Who, const FJsonDoc& What)
			{ return AskAs(Who, "POST", "/api/session/logins/of", What); };
			CHECK(Of(Nia, {{"id", World.Sal}}).Status == 403 && Of(Eva, FJsonDoc::object()).Status == 422);
			const FRemote Seen = Of(Eva, {{"id", World.Sal}});
			CHECK(Seen.Status == 200 && Seen.Body.size() == 1 && Seen.Body[0]["id"] == Phones && Seen.Body[0]["this"] == false);
			CHECK(End(Eva, {{"id", Phones}}).Status == 200 && AskAs(Phone, "GET", "/api/session").Status == 401);
			// A browser that logged in before is kept too, as a device: that is no login and is neither shown nor ended here.
			st_id Device = 0;
			AsSystem([&](FEnv& Env)
			{
				Device = Base::Search(Env["res.users.session"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "device"}, {.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Eva)}}.Limit(1)).Id();
			});
			CHECK_EQ(End(Eva, {{"id", Device}}).Status, 404);
			// An API key is for work: it does not show where its owner is logged in, and ends nothing.
			const Server::FHeaders Key{{"Authorization", "Bearer " + AskAs(Nia, "POST", "/api/session/apikeys", {{"name", "script"}, {"password", NiaPw}}).Body.at("key").get<std::string>()}};
			CHECK(AskAs(Key, "GET", "/api/session").Status == 200 && Shown(Key).Status == 403 && End(Key, {{"others", true}}).Status == 403);
			// One that has ended by itself is not shown.
			AsSystem([&](FEnv& Env)
			{
				Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Nia)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}}), Env.Vals({{"last_seen", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (int64_t{8} * 24 * 3600 * 1000000)})}}));
				Env.Commit();
			});
			CHECK_EQ(Of(Eva, {{"id", World.Nia}}).Body.size(), size_t{0});
			// Ending every other one ends those as well: they would be good again as soon as logins last longer.
			const Server::FHeaders Fresh = LogIn("nia", NiaPw);
			CHECK_EQ(End(Fresh, {{"others", true}}).Body.at("ended"), 0);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["res.users.session"], FDomain{{"user_id", ST_EQ, FValue::Ref(World.Nia)}, {"kind", ST_EQ, "session"}}), int64_t{1}); });
			// The system itself, and nobody at all, are logged in nowhere.
			for (const st_id Id : {st_id{-1}, st_id{0}, st_id{1}, st_id{999999}})
			{
				const FRemote Nowhere = Of(Eva, {{"id", Id}});
				CHECK(Nowhere.Status == 200 && Nowhere.Body == FJsonDoc::array());
			}
			// A new password makes it another login, which is where the one before was.
			Server::FHeaders Changing = Fresh;
			Changing.insert(Changing.end(), {{"User-Agent", "Firefox/145.0"}, {Server::RemoteAddress, "10.0.0.7"}});
			CHECK_EQ(Server::Handle("POST", "/api/session/password", FJsonDoc{{"old", NiaPw}, {"new", "another of nia's"}}.dump(), Changing).Status, 200);
			CHECK_EQ(Core::Auth::OpenLogins(World.Nia, "").at(0).Address, std::string("10.0.0.7"));
			CHECK(Has(AskAs(Eva, "GET", "/api/session/nothing").Error(), "there are: agents, agents/change, "));
		});

		Run("logins: one under way when the password changes does not outlive it", [&]
		{
			FLoginWorld World;
			std::atomic<bool> bStop = false;
			std::vector<std::thread> Guessers;
			Guessers.reserve(3);
			for (int Count = 0; Count < 3; ++Count)
			{
				Guessers.emplace_back([&]
				{
					while (!bStop)
					{
						In("sal", SalPw);
					}
				});
			}
			std::string Why;
			CHECK(Core::Auth::SetPassword("sal", "another horse", Why)); // checking a password takes long enough for some to be at it now
			bStop = true;
			for (std::thread& One : Guessers)
			{
				One.join();
			}
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["res.users.session"], FDomain{{"user_id", ST_EQ, FValue::Ref(World.Sal)}}), int64_t{0}); });
			CHECK(LogIn("sal", SalPw).empty() && !LogIn("sal", "another horse").empty());
		});

		Run("logins: a password given to somebody is not changed back by a change under way", [&]
		{
			FLoginWorld World;
			std::atomic<bool> bStop = false;
			std::atomic<int> Changed = 0;
			std::string Token = TokenOf(LogIn("sal", SalPw));
			std::thread Thief([&]
			{
				while (!bStop)
				{ // whoever knows the password changes it to and fro
					for (const auto& [Old, New] : {std::pair<const char*, const char*>(SalPw, "stolen horse"), std::pair<const char*, const char*>("stolen horse", SalPw)})
					{
						const Core::Auth::FChange Done = Core::Auth::ChangePassword({.Uid = World.Sal, .Token = Token}, Old, New);
						Changed += Done.Result == Core::Auth::EResult::Ok;
						Token = Done.Token.empty() ? Token : Done.Token;
					}
				}
			});
			while (Changed < 2)
			{
				std::this_thread::yield();
			}
			std::string Why;
			CHECK(Core::Auth::SetPassword("sal", "another horse", Why));
			bStop = true;
			Thief.join();
			CHECK(LogIn("sal", SalPw).empty() && LogIn("sal", "stolen horse").empty() && !LogIn("sal", "another horse").empty());
		});

		Run("logins: that a new password must be chosen is not for a request to say", [&]
		{
			// It lets one choose a password without the old one: a session somebody left open would be enough to take the account.
			FLoginWorld const World;
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			CHECK_EQ(On(Root, "res.users", "write", {{"ids", {2}}, {"values", {{"must_change_password", true}}}}).Status, 422);
			CHECK_EQ(AskAs(Root, "POST", "/api/session/password", {{"new", "chosen by a thief"}}).Status, 422);
			CHECK_EQ(AskAs(Root, "GET", "/api").Status, 200);
		});

		Run("logins: one shows the address it was last used from", [&]
		{
			FLoginWorld World;
			const std::string Token = CookieSet(In("sal", SalPw, {{"Remote-Address", "10.0.0.5"}}), "session_id");
			const auto Address = [&]
			{ return AskAs(With(Token), "GET", "/api/session/logins").Body.at(0).at("address"); };
			const Server::FHeaders Moved{{"Cookie", "session_id=" + Token}, {"Remote-Address", "10.0.0.99"}};
			CHECK_EQ(AskAs(Moved, "GET", "/api").Status, 200);
			CHECK_EQ(Address(), "10.0.0.5"); // written with the last use, every few minutes
			AsSystem([&](FEnv& Env)
			{
				Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}}), Env.Vals({{"last_seen", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (3600 * int64_t{1000000})})}}));
				Env.Commit();
			});
			CHECK_EQ(AskAs(Moved, "GET", "/api").Status, 200);
			CHECK_EQ(Address(), "10.0.0.99");
		});

		Run("logins: an administrator whose new address another one writes down at the same moment is let in once, not run again", [&]
		{
			FLoginWorld const World;
			const auto Opened = []
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["res.users.session"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}}); });
				return Count;
			};
			const auto Address = [](const char* Written)
			{
				std::string Known;
				AsSystem([&](FEnv& Env)
				{
					const auto Parameters = Cast<FIrConfigParameter>(Env["ir.config_parameter"]);
					if (Written)
					{
						Parameters.SetParam("web.base.url", Written);
						Env.Commit();
					}
					Known = Parameters.GetParam("web.base.url", "");
				});
				return Known;
			};
			Address("https://erp.example"); // there is one, so that both write the same row
			int Ran = 0;
			Server::Session::RunBeforeLearningAddress([&]
			{
				if (++Ran == 1)
				{
					Address("https://another.example");
				}
			});
			const int64_t Before = Opened();
			const Server::FReply Made = In("admin", AdminPw, {{"Page-Address", "https://new.example"}});
			Server::Session::RunBeforeLearningAddress(nullptr);
			CHECK_EQ(Made.Status, 200);
			CHECK_EQ(Ran, 1);                                                   // the login was not run again: a one-time code would have been used up twice
			CHECK_EQ(Opened(), Before + 1);                                     // nor is a login left behind that nobody holds
			CHECK_EQ(Address(nullptr), std::string("https://another.example")); // the other one's stays
			CHECK_EQ(In("admin", AdminPw, {{"Page-Address", "https://new.example"}}).Status, 200);
			CHECK_EQ(Address(nullptr), std::string("https://new.example")); // the next login learns it
		});

		Run("logins: a login with a zero byte in it is refused at the door, on every storage", [&]
		{
			FLoginWorld const World;
			// PostgreSQL is handed texts that end at their first zero byte: "eva\0anything" would be looked up as "eva" there,
			// while the wait after wrong passwords would count it as a login of its own, so guessing would never be slowed.
			// The request's reader refuses a zero byte before anything is looked up.
			const std::string Cut = std::string("eva") + '\0' + "anything";
			CHECK_EQ(In(Cut, EvaPw).Status, 422);
			CHECK_EQ(In("eva", EvaPw).Status, 200);
		});

		Run("logins: the password a new database begins with opens nothing to anybody, wherever they seem to be", [&]
		{
			FLoginWorld const World(false);
			const auto Rows = []
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["res.users.session"], FDomain()); });
				return Count;
			};
			const int64_t Before = Rows();
			// Behind a tunnel on this computer that adds no header a stranger looks like the third: they name the request as they like (462).
			for (const Server::FHeaders& From : {Server::FHeaders{}, Server::FHeaders{{"Remote-Address", "192.168.1.20"}}, Server::FHeaders{{"Remote-Address", "127.0.0.1"}, {"Host-Name", "localhost"}, {"Passed-On", ""}},
			                                     Server::FHeaders{{"Remote-Address", "::1"}, {"Host-Name", "localhost"}}, Server::FHeaders{{"Remote-Address", "127.0.0.1"}, {"Host-Name", "demo.example.com"}, {"Passed-On", "1"}}})
			{
				const Server::FReply Refused = In("admin", "admin", From);
				CHECK_EQ(Refused.Status, 403);
				CHECK(Has(Refused.Body, "first_password") && Refused.Header("Set-Cookie").empty());
				CHECK(!Has(Refused.Body, Core::Auth::FirstLoginCode()));
			}
			CHECK_EQ(Rows(), Before); // nothing is made for one refused, not even a row for its browser (375)
			// A password somebody was given works from anywhere, also before they chose their own.
			CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(LogIn("eva", EvaPw))}, EvaPw, World.Nia, "given to nia").Result == Core::Auth::EResult::Ok);
			CHECK_EQ(In("nia", "given to nia", {{"Remote-Address", "10.0.0.1"}}).Status, 200);
			const std::string Shortest(Core::Auth::MinPassword, 'q'); // as short as one may be
			CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(LogIn("eva", EvaPw))}, EvaPw, World.Nia, Shortest).Result == Core::Auth::EResult::Ok);
			CHECK_EQ(In("nia", Shortest, {{"Remote-Address", "10.0.0.1"}}).Status, 200);
		});

		Run("logins: the code of the first login is the administrator's alone, for as long as they have the password they were made with", [&]
		{
			FLoginWorld World(false);
			const std::string Code = Core::Auth::FirstLoginCode();
			CHECK_EQ(Code.size(), size_t{20}); // ten random bytes
			CHECK_EQ(Core::Auth::FirstLoginCode(), Code);
			for (const std::string& Wrong : {Code.substr(1), Code + "0", std::string(20, '0'), std::string()})
			{
				CHECK_EQ(In("admin", Wrong).Status, 401);
				World.OwnClock();
			}
			// Not another's, not even one who has to choose a password as well.
			CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(LogIn("eva", EvaPw))}, EvaPw, World.Nia, "admin admin").Result == Core::Auth::EResult::Ok);
			for (const char* Login : {"nia", "sal", "sam", "nobody", "__system__"})
			{
				CHECK_EQ(In(Login, Code).Status, 401);
			}
			// Nor another's whose password was kept as the administrator's was, nor the administrator's own once they need not choose one.
			std::string AsMade;
			AsSystem([&](FEnv& Env)
			{ AsMade = Core::Auth::KeptPasswordOf(Env.Ref("base.user_admin")); });
			PutRaw("res_users", World.Nia, "password", FValue(std::string_view(AsMade)));
			CHECK_EQ(In("nia", Code).Status, 401);
			PutRaw("res_users", 2, "must_change_password", FValue(false));
			CHECK_EQ(In("admin", Code).Status, 401);
			PutRaw("res_users", 2, "must_change_password", FValue(true));
			World.OwnClock();
			// Whoever has read it may be anywhere.
			CHECK_EQ(In("admin", Code, {{"Remote-Address", "192.168.1.20"}}).Status, 200);
			// An administrator somebody gave a password logs in with that, be it as short as one may be.
			const std::string Given(Core::Auth::MinPassword, 'g');
			CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(LogIn("eva", EvaPw))}, EvaPw, 2, Given).Result == Core::Auth::EResult::Ok);
			CHECK(Core::Auth::FirstLoginCode().empty());
			CHECK_EQ(In("admin", Code).Status, 401);
			World.OwnClock();
			CHECK_EQ(In("admin", Given).Status, 200);
		});

		Run("logins: through the server's front a trusted proxy alone says where a login came from, and the password a new database begins with opens nothing, passed on or not (371, 462)", [&]
		{
			FLoginWorld const World(false);
			std::string ErrorText;
			Server::FServer Trusting;
			Server::FServer Plain;
			Trusting.TrustProxies({"127.0.0.1"});
			CHECK(Trusting.Start("127.0.0.1", 0, ErrorText) && Plain.Start("127.0.0.1", 0, ErrorText));
			const auto LogInAt = [](const Server::FServer& At, const char* Login, const char* Password, const Server::FHeaders& Sent)
			{ return Server::Request("127.0.0.1", At.Port(), "POST", "/api/session/login", FJsonDoc{{"login", Login}, {"password", Password}}.dump(), Sent); };
			// The address a login that was let in is recorded with.
			const auto AddressOf = [](const Server::FReply& Made)
			{
				std::string Address = "no login was made";
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Row = Core::Auth::FSessionRows(Env).Login(CookieSet(Made, "session_id"));
					Address = Row.IsEmpty() ? Address : std::string(Row.Get("address").AsStr());
				});
				return Address;
			};
			// Each proxy adds who reached it: the visitor's own words come first and are passed over.
			const Server::FHeaders Said = {{"X-Forwarded-For", "198.51.100.9, 203.0.113.7"}};
			CHECK_EQ(AddressOf(LogInAt(Trusting, "nia", NiaPw, Said)), "203.0.113.7");
			CHECK_EQ(AddressOf(LogInAt(Plain, "nia", NiaPw, Said)), "127.0.0.1"); // no proxy is trusted there: it is a visitor's word
			CHECK_EQ(AddressOf(LogInAt(Trusting, "nia", NiaPw, {})), "127.0.0.1");
			// Two lines of it are one list, in the order they came: the last address is the one the nearest proxy saw.
			CHECK_EQ(AddressOf(LogInAt(Trusting, "nia", NiaPw, {{"X-Forwarded-For", "203.0.113.7"}, {"X-Forwarded-For", "198.51.100.9"}})), "198.51.100.9");
			CHECK_EQ(AddressOf(LogInAt(Trusting, "nia", NiaPw, {{"X-Forwarded-For", "203.0.113.7"}, {"X-Forwarded-For", "127.0.0.1"}})), "203.0.113.7");
			for (const Server::FServer& At : {std::cref(Trusting), std::cref(Plain)})
			{
				for (const Server::FHeaders& Sent : {Server::FHeaders{{"X-Forwarded-For", "127.0.0.1"}}, Server::FHeaders{{"Via", "1.1 front"}}, Server::FHeaders{}})
				{
					const Server::FReply Refused = LogInAt(At, "admin", "admin", Sent);
					CHECK_EQ(Refused.Status, 403);
					CHECK(Has(Refused.Body, "first_password") && CookieSet(Refused, "session_id").empty());
				}
			}
		});

		Run("logins: what waited for its password is not done when the login was ended meanwhile, nor for who manages users no longer", [&]
		{
			FLoginWorld World;
			const auto Asks = [&](const Server::FHeaders& Who, const char* Password, const char* Path, FJsonDoc What, const std::function<void()>& Meanwhile) { // a wrong password first, so that the next has to wait; what happens meanwhile happens in that wait
				Core::Auth::Slowdown().SetClock([&]() noexcept
				{ return World.Time; }, [&](double Wait)
				{
					World.Time += Wait;
					Meanwhile();
				});
				CHECK_EQ(AskAs(Who, "POST", "/api/session/apikeys", {{"name", "k"}, {"password", "wrong"}}).Status, 422);
				What["password"] = Password;
				What["old"] = Password;
				const FRemote Answer = AskAs(Who, "POST", std::string("/api/session/") + Path, What);
				World.OwnClock(); // what happens meanwhile is this ask's alone: it, and what it reaches, end here
				return Answer;
			};
			const FJsonDoc Sale{{"app", "sale"}, {"look", true}};
			const std::vector<std::pair<const char*, FJsonDoc>> Makes{{"apikeys", {{"name", "late"}}}, {"agents", {{"name", "late"}, {"apps", FJsonDoc::array({Sale})}}}, {"twofactor/begin", FJsonDoc(FJsonDoc::value_t::object)}, {"passkeys/begin", FJsonDoc(FJsonDoc::value_t::object)}, {"password", {{"new", "a password too late"}}}};
			for (const auto& [Path, What] : Makes)
			{
				const Server::FHeaders Sal = LogIn("sal", SalPw);
				const FRemote Late = Asks(Sal, SalPw, Path, What, [&]
				{ Core::Auth::Logout(TokenOf(Sal)); });
				CHECK_EQ(Late.Status, 401);
				CHECK_EQ(CodeOf(Late), std::string("login_required"));
			}
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			CHECK(AskAs(Sal, "GET", "/api/session/apikeys").Body.empty() && AskAs(Sal, "GET", "/api/session/agents").Body.at("agents").empty());
			// Still logged in, and no more a manager of users.
			const auto Manages = [&](bool bStill)
			{ AsSystem([&](FEnv& Env)
			  {
				  Base::Write(Env["res.users"].Browse({World.Eva}), Env.Vals({{"group_ids", FValue::Ids(bStill ? std::vector<st_id>{Env.Ref("base.group_erp_manager").Id()} : std::vector<st_id>{})}}));
				  Env.Commit();
			  }); };
			for (const auto& [Path, What] : std::vector<std::pair<const char*, FJsonDoc>>{{"password/give", {{"id", World.Sal}, {"new", "taken over by eva"}}}, {"twofactor/off", {{"id", World.Sal}}}, {"passkeys/remove", {{"id", 1}}}})
			{
				Manages(true);
				const Server::FHeaders Eva = LogIn("eva", EvaPw);
				CHECK_EQ(Asks(Eva, EvaPw, Path, What, [&]
				{ Manages(false); })
				             .Status,
				         403);
			}
			CHECK(!LogIn("sal", SalPw).empty());
			CHECK_EQ(Asks(LogIn("eva", EvaPw), EvaPw, "twofactor/off", FJsonDoc::object(), []() noexcept {}).Status, 200); // one's own is anybody's
			// One chosen first, in a login that ended since: the password given after it stays.
			Manages(true);
			const Core::Auth::FAsker Eva{.Uid = World.Eva, .Token = TokenOf(LogIn("eva", EvaPw))};
			CHECK(Core::Auth::GivePassword(Eva, EvaPw, World.Nia, "first given").Result == Core::Auth::EResult::Ok);
			const std::string Old = TokenOf(LogIn("nia", "first given"));
			CHECK(Core::Auth::GivePassword(Eva, EvaPw, World.Nia, "given again").Result == Core::Auth::EResult::Ok);
			CHECK(Core::Auth::ChooseFirstPassword(World.Nia, Old, "chosen too late").Result == Core::Auth::EResult::Refused);
			CHECK(!LogIn("nia", "given again").empty());
		});

		Run("logins: a password that was changed while it was being checked is the old one, whatever it was given for", [&]
		{
			FLoginWorld World;
			// `Try` is under way, its password found right, when the user's password becomes another and their logins end.
			const auto Late = [&](const std::function<void()>& Try)
			{
				Core::Auth::PasswordChecks();
				std::thread Trying;
				AsSystem([&](FEnv& Env)
				{
					Core::Auth::LockUser(Env, World.Sal);
					Trying = std::thread(Try);
					std::this_thread::sleep_for(std::chrono::milliseconds(700)); // a check takes a tenth of that
					Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"password", "another horse"}}));
					Base::Unlink(Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}}));
					Env.Commit();
				});
				Trying.join();
				CHECK(Core::Auth::PasswordChecks() > 0);
				CHECK(LogIn("sal", SalPw).empty() && !LogIn("sal", "another horse").empty());
				std::string Why;
				CHECK(Core::Auth::SetPassword("sal", SalPw, Why));
			};
			Late([]
			{
				const Server::FReply Reply = In("sal", SalPw);
				CHECK(Reply.Status == 401 && Reply.Header("Set-Cookie").empty());
			});
			const std::string Token = TokenOf(LogIn("sal", SalPw));
			Late([&]
			{ CHECK(Core::Auth::ChangePassword({World.Sal, Token}, SalPw, "a third horse").Result == Core::Auth::EResult::Wrong); });
			// One who was to choose a password is told so too, and chooses none.
			CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(LogIn("eva", EvaPw))}, EvaPw, World.Sal, "given by eva").Result == Core::Auth::EResult::Ok);
			const std::string First = TokenOf(LogIn("sal", "given by eva"));
			Late([&]
			{ CHECK(Core::Auth::ChooseFirstPassword(World.Sal, First, "chosen too late").Result == Core::Auth::EResult::Refused); });
		});

		Run("logins: ending one waits for what is being done with its user, and two who manage users do not wait for each other", [&]
		{
			FLoginWorld World;
			const auto Waits = [&](const std::function<void(const std::string&)>& Ends) { // whoever is let in or changes a password keeps the user: what is read before that is over could be old
				const std::string Token = TokenOf(LogIn("sal", SalPw));
				std::atomic<bool> bSaved = false;
				std::thread Other;
				AsSystem([&](FEnv& Env)
				{
					Core::Auth::LockUser(Env, World.Sal);
					Other = std::thread([&]
					{
						Ends(Token);
						CHECK(bSaved);
					});
					std::this_thread::sleep_for(std::chrono::milliseconds(150));
					bSaved = true;
					Env.Commit();
				});
				Other.join();
			};
			Waits([](const std::string& Token)
			{ Core::Auth::Logout(Token); });
			Waits([](const std::string& Token)
			{ Core::Auth::NoteWhere(Token, "Firefox/1", "10.0.0.7"); });
			Waits([&](const std::string&)
			{ Core::Auth::EndPasswordLink(World.Eva, World.Sal); });
			Waits([](const std::string&)
			{ CHECK(!Core::Auth::TwoFactor::TurnOffAtConsole("sal")); });
			Waits([](const std::string&)
			{ CHECK(!LogIn("sal", SalPw).empty()); });
			// Somebody's passkey is taken away by whoever manages users: both are kept, the one of the lower number first.
			st_id Passkey = 0;
			AsSystem([&](FEnv& Env)
			{
				Passkey = Core::Auth::MakeKeyRow(Env, "res.users.passkey", Env.Vals({{"user_id", FValue::Ref(World.Sal)}, {"name", "phone"}, {"credential_id", "x"}, {"public_key", "y"}, {"host", "localhost"}})).Id();
				Env.Commit();
			});
			const std::string Manager = TokenOf(LogIn("admin", AdminPw));
			Waits([&](const std::string&)
			{ CHECK(Core::Auth::Passkeys::Remove({2, Manager, true}, AdminPw, Passkey) == Core::Auth::EResult::Ok); });
			Waits([&](const std::string& Token)
			{ Core::Auth::EndOtherLogins(World.Sal, Token); });
			Waits([&](const std::string& Token)
			{ CHECK(Core::Auth::EndLogin(World.Sal, Core::Auth::OpenLogins(World.Sal, Token).at(0).Id, false)); });

			st_id Root = 0;
			AsSystem([&](FEnv& Env)
			{ Root = Env.Ref("base.user_admin").Id(); });
			const auto ToEachOther = [](st_id Uid, const std::string& Token, const char* Password, st_id Other)
			{
				for (int Nth = 0; Nth < 8; ++Nth)
				{
					CHECK(Core::Auth::TwoFactor::TurnOff({Uid, Token}, Password, Other) == Core::Auth::EResult::Ok);
				}
			};
			const std::string Evas = TokenOf(LogIn("eva", EvaPw));
			const std::string Roots = TokenOf(LogIn("admin", AdminPw));
			std::thread One([&]
			{ ToEachOther(World.Eva, Evas, EvaPw, Root); });
			ToEachOther(Root, Roots, AdminPw, World.Eva);
			One.join();
		});

		Run("logins: what was done to somebody's password and keys is written down for them, and by whom", [&]
		{
			FLoginWorld World;
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			CHECK_EQ(AskAs(Eva, "POST", "/api/session/password/give", {{"id", World.Sal}, {"new", "given by eva"}, {"password", EvaPw}}).Status, 200);
			st_id Public = 0;
			AsSystem([&](FEnv& Env)
			{ Public = Env.Ref("base.user_public").Id(); });
			const auto Give = [&](st_id To)
			{ return AskAs(Eva, "POST", "/api/session/password/give", {{"id", To}, {"new", "for every stranger"}, {"password", EvaPw}}); };
			const FRemote ToNobody = Give(999999);
			const FRemote ToStrangers = Give(Public);
			const FRemote ToSystem = Give(1); // these two log in never: as for nobody
			CHECK(ToStrangers.Status >= 400 && ToStrangers.Status == ToNobody.Status && ToStrangers.Body == ToNobody.Body);
			CHECK(ToSystem.Status == ToNobody.Status && ToSystem.Body == ToNobody.Body);
			const Server::FHeaders Given = LogIn("sal", "given by eva");
			const std::string Own = CookieSet(Server::Handle("POST", "/api/session/password", FJsonDoc{{"new", SalPw}}.dump(), Given), "session_id");
			const FRemote Key = AskAs(With(Own), "POST", "/api/session/apikeys", {{"name", "k"}, {"password", SalPw}});
			CHECK_EQ(AskAs(Eva, "POST", "/api/session/apikeys/revoke", {{"id", Key.Body["id"]}}).Status, 200);
			std::string Why;
			CHECK(Core::Auth::SetPassword("sal", "from the console", Why));
			FStrings Lately;
			const FRemote Seen = AskAs(LogIn("sal", "from the console"), "GET", "/api/session/twofactor");
			for (const FJsonDoc& One : Seen.Body["lately"])
			{
				Lately.push_back(One["what"].get<std::string>() + (One["own"] == true ? " own" : " " + (One["by"].is_null() ? std::string("-") : One["by"].get<std::string>())));
			}
			CHECK_EQ(Lately, (FStrings{"password_set -", "key_revoked eva", "key_made own", "password_changed own", "password_given eva"}));
		});

		Run("logins: how long one lasts unused is a role's to say: the fewest days of those a person holds, else the settings'", [&]
		{
			FLoginWorld World;
			const auto Days = [&](const char* Role, int64_t Number)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env.Ref(Role), Env.Vals({{"session_days", Number}}));
					Env.Commit();
				});
			};
			constexpr int64_t Day = int64_t{24} * 3600;
			CHECK_EQ(Core::Auth::SessionLife(World.Sal), 7 * Day);
			Days("sale.group_sale_salesman", 30);
			CHECK_EQ(Core::Auth::SessionLife(World.Sal), 30 * Day); // longer than the settings say, for this role
			CHECK_EQ(Core::Auth::SessionLife(World.Nia), 7 * Day);
			Days("base.group_user", 2); // the role the other is built on
			CHECK_EQ(Core::Auth::SessionLife(World.Sal), 2 * Day);
			CHECK_ERROR("from 1 to 3650", Days("base.group_user", -1));
			CHECK_ERROR("from 1 to 3650", Days("base.group_user", 3651));
			// The Settings role sets it, on any role; for whoever only manages users it is not there.
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			st_id Role = 0;
			AsSystem([&](FEnv& Env)
			{ Role = Env.Ref("base.group_user").Id(); });
			const auto Set = [&](const Server::FHeaders& Who, int64_t Number)
			{ return On(Who, "res.groups", "write", {{"ids", {Role}}, {"values", {{"session_days", Number}}}}).Status; };
			CHECK_EQ(Set(Root, 3), 200);
			CHECK_EQ(Core::Auth::SessionLife(World.Sal), 3 * Day);
			CHECK(Set(Eva, 4) >= 400);
			CHECK(On(Eva, "res.groups", "create", {{"values", {{"name", "Longer"}, {"session_days", 3650}}}}).Status >= 400);
			CHECK(!Has(On(Eva, "res.groups", "read", {{"ids", {Role}}}).Body.dump(), "session_days"));
			CHECK(On(Root, "res.groups", "write", {{"ids", {Role}}, {"values", {{"session_days", 5}, {"name", "Mine"}}}}).Status >= 400); // nothing else of a role an app ships
			Days("base.group_user", 2);
			// It counts for the login itself and for the cookie the browser keeps.
			const Server::FReply Entered = In("sal", SalPw);
			CHECK(Has(Entered.Header("Set-Cookie"), "Max-Age=172800"));
			const auto Unused = [&](int64_t Seconds)
			{
				AsSystem([&](FEnv& Env)
				{
					Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}}), Env.Vals({{"last_seen", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (Seconds * 1000000)})}}));
					Env.Commit();
				});
				return AskAs(With(CookieSet(Entered, "session_id")), "GET", "/api/session").Status;
			};
			CHECK_EQ(Unused((2 * Day) - 60), 200);
			CHECK_EQ(Unused((2 * Day) + 60), 401);
		});

		Run("logins: a password set from the console is held to the same rules, logs the user in and ends their open sessions", [&]
		{
			FLoginWorld World;
			const Server::FHeaders Before = LogIn("nia", NiaPw);
			CHECK(!Before.empty());
			std::string ErrorText;
			CHECK(!Core::Auth::SetPassword("nia", "short", ErrorText) && Has(ErrorText, "8 characters or more"));
			CHECK(!Core::Auth::SetPassword("nia", "nia", ErrorText) && !ErrorText.empty());
			CHECK(!Core::Auth::SetPassword("nobody-here", "long enough for anyone", ErrorText) && Has(ErrorText, "there is no user with the login 'nobody-here'"));
			CHECK(!Core::Auth::SetPassword("__system__", "long enough for anyone", ErrorText)); // the system never logs in
			CHECK_EQ(AskAs(Before, "GET", "/api/session").Status, 200);                         // nothing changed so far
			CHECK(Core::Auth::SetPassword("nia", "set from the console", ErrorText));
			CHECK_EQ(ErrorText, std::string());
			CHECK_EQ(AskAs(Before, "GET", "/api/session").Status, 401);
			CHECK(LogIn("nia", NiaPw).empty());
			World.OwnClock();
			const Server::FReply Now = In("nia", "set from the console");
			CHECK(Now.Status == 200 && JsonOf(Now).at("must_change_password") == false);
			// It also gets an administrator past a password they were told to change and have lost.
			CHECK(Core::Auth::SetPassword("sam", "sam's from the console", ErrorText));
			const Server::FReply Sam = In("sam", "sam's from the console");
			CHECK(Sam.Status == 200 && JsonOf(Sam).at("must_change_password") == false);
		});
	}

	void LoginLoginTestsEach()
	{
		LoginTests();
		GuessTests();
		KeyAndSessionTests();
	}
} // namespace

extern const FArea LoginLoginTests;
constinit const FArea LoginLoginTests("logins", {}, LoginLoginTestsEach);
