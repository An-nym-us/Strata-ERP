// Two-factor login: the codes a phone makes, the codes written down, who must have it and who may switch it off.
#include "login/AuthParts.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "basics/Crypto.h"
#include "login/Auth.h"
#include "login/Passwords.h"
#include "login/Sessions.h"
#include "worlds/LoginWorld.h"

#include <basics/Secrets.h>
#include <login/TwoFactor.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

static constexpr TMethod<bool(FVals)> SaveSettings{"set_values"};

namespace
{
	// The code a phone holding this secret shows, `Steps` half minutes from now.
	std::string Shown(const std::string& Secret, int64_t Steps = 0)
	{
		// The clock stands still from here on: no half minute ends in the middle of a test.
		static const int64_t Moment = []
		{
			const int64_t Now = FDatetimeValue::Now().Micros / 1000000;
			Core::Auth::TwoFactor::SetClock([Now]() noexcept
			{ return Now; });
			return Now;
		}();
		return Core::Crypto::TimeCode(Core::Crypto::FromBase32(Secret), (Moment / 30) + Steps);
	}
	FRemote Ask(const Server::FHeaders& Who, const char* Path, const FJsonDoc& Body)
	{
		return AskAs(Who, "POST", std::string("/api/session/twofactor") + Path, Body);
	}
	Server::FReply InWith(const std::string& Login, const std::string& Password, const FJsonDoc& More, const std::string& Device = {})
	{
		FJsonDoc Body{{"login", Login}, {"password", Password}};
		Body.update(More);
		return Server::Handle("POST", "/api/session/login", Body.dump(), Device.empty() ? Server::FHeaders{} : Server::FHeaders{{"Cookie", "strata_device=" + Device}});
	}
	std::string CodeOfReply(const Server::FReply& Reply)
	{
		const FJsonDoc Body = JsonOf(Reply);
		return PartOfError(Body, "code");
	}
	// The row of a user's two-factor login, changed past every check.
	void PutTwoFactor(st_id Uid, const char* Column, const FValue& Value)
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{ Id = Base::Search(Env["res.users.twofactor"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}).Id(); });
		PutRaw("res_users_twofactor", Id, Column, Value);
	}
	// As if the last code taken were long ago: the next one may be any.
	void ForgetLastCode(st_id Uid)
	{
		PutTwoFactor(Uid, "last_step", FValue(int64_t{0}));
	}
	void Require(const char* Of)
	{
		AsSystem([&](FEnv& Env)
		{
			SaveSettings(Env["res.config.settings"], Env.Vals({{"two_factor_for", Of}}));
			Env.Commit();
		});
	}

	// Somebody who switched it on: their secret, and the codes they wrote down.
	struct FPhone
	{
		std::string Secret{};
		std::vector<std::string> Codes{};

		// Each step says why it was refused, should it be (322: once /confirm answered 422 and nobody knew which of two
		// reasons); without codes the test goes on with empty ones, to its failed checks rather than a crash.
		FPhone(const Server::FHeaders& Who, const char* Password)
		{
			const FRemote Began = Ask(Who, "/begin", {{"password", Password}});
			CHECK_EQ(std::to_string(Began.Status) + " " + Began.Error(), std::string("200 "));
			Secret = Began.Text("secret");
			const FRemote Done = Ask(Who, "/confirm", {{"code", Shown(Secret)}});
			CHECK_EQ(std::to_string(Done.Status) + " " + Done.Error(), std::string("200 "));
			Codes = Done.Body.value("codes", std::vector<std::string>());
			CHECK_EQ(Codes.size(), size_t{10});
			Codes.resize(10);
		}
	};

	void TwoFactorTests()
	{
		Run("two-factor: the codes are RFC 6238's and base32 is RFC 4648's", []
		{
			const std::string Secret = "12345678901234567890";
			constexpr auto Published = std::to_array<std::pair<int64_t, const char*>>({{59, "287082"}, {1111111109, "081804"}, {1111111111, "050471"}, {1234567890, "005924"}, {2000000000, "279037"}, {20000000000, "353130"}});
			for (const auto& [Seconds, Code] : Published)
			{
				CHECK_EQ(Core::Crypto::TimeCode(Secret, Seconds / 30), std::string(Code));
			}
			constexpr std::array<std::pair<const char*, const char*>, 7> Texts{{{"", ""}, {"f", "MY"}, {"fo", "MZXQ"}, {"foo", "MZXW6"}, {"foob", "MZXW6YQ"}, {"fooba", "MZXW6YTB"}, {"foobar", "MZXW6YTBOI"}}};
			for (const auto& [Bytes, Text] : Texts)
			{
				CHECK_EQ(Core::Crypto::ToBase32(Bytes), std::string(Text));
				CHECK_EQ(Core::Crypto::FromBase32(Text), std::string(Bytes));
			}
			const std::string Odd("\xFF\x00\xFE\x80\x7F", 5);
			CHECK_EQ(Core::Crypto::FromBase32(Core::Crypto::ToBase32(Odd)), Odd);
			for (const char* Wrong : {"MZX1", "mzxw", "MZ=="})
			{
				CHECK(Core::Crypto::FromBase32(Wrong).empty());
			}
		});

		Run("two-factor: the seed a phone makes its codes from is kept sealed, for its own user, and one kept before opens until it is sealed too (476)", []
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const auto KeptOf = [](st_id Uid, const char* Field)
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{
					const FValue Value = Base::Search(Env["res.users.twofactor"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}).Get(Field);
					Out = Value.IsNull() ? std::string() : std::string(Value.AsStr());
				});
				return Out;
			};
			const auto CodeGives = [](const std::string& Secret)
			{ return InWith("sal", SalPw, {{"code", Shown(Secret)}}).Status; };
			const std::string Waiting = Ask(Nia, "/begin", {{"password", NiaPw}}).Text("secret");
			CHECK(Core::IsSealed(KeptOf(World.Nia, "waiting_secret")) && !Has(KeptOf(World.Nia, "waiting_secret"), Waiting));
			const FPhone Phone(Sal, SalPw);
			const FPhone Nias(Nia, NiaPw);
			const std::string Sealed = KeptOf(World.Sal, "secret");
			CHECK(Core::IsSealed(Sealed) && !Has(Sealed, Phone.Secret));
			CHECK_EQ(KeptOf(World.Sal, "waiting_secret"), "");
			ForgetLastCode(World.Sal);
			CHECK_EQ(CodeGives(Phone.Secret), 200);
			// One of another user, put here by whoever can write to the database.
			PutTwoFactor(World.Sal, "secret", FValue(KeptOf(World.Nia, "secret")));
			ForgetLastCode(World.Sal);
			CHECK_EQ(CodeGives(Nias.Secret), 401);
			// What does not open makes no codes, neither those of the phone nor those of an empty seed; a written one still counts.
			CHECK_EQ(CodeGives(Phone.Secret), 401);
			CHECK_EQ(CodeGives(""), 401);
			CHECK_EQ(InWith("sal", SalPw, {{"code", Phone.Codes.at(0)}}).Status, 200);
			// As a server before this one kept them.
			PutTwoFactor(World.Sal, "secret", FValue(Phone.Secret));
			PutTwoFactor(World.Nia, "waiting_secret", FValue(Waiting));
			ForgetLastCode(World.Sal);
			CHECK_EQ(CodeGives(Phone.Secret), 200);
			const std::string Untouched = KeptOf(World.Nia, "secret");
			Core::Auth::TwoFactor::SealOldSeeds();
			CHECK(Core::IsSealed(KeptOf(World.Sal, "secret")) && Core::IsSealed(KeptOf(World.Nia, "waiting_secret")));
			CHECK_EQ(KeptOf(World.Nia, "secret"), Untouched);
			CHECK_EQ(KeptOf(World.Sal, "waiting_secret"), "");
			ForgetLastCode(World.Sal);
			CHECK_EQ(CodeGives(Phone.Secret), 200);
		});

		Run("two-factor: it is switched on with the password and a code, and from then on the password alone lets nobody in", []
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Elsewhere = LogIn("sal", SalPw);
			const FRemote Before = AskAs(Sal, "GET", "/api/session/twofactor");
			CHECK(Before.Body == (FJsonDoc{{"on", false}, {"required", false}, {"codes_left", 0}, {"lately", FJsonDoc::array()}}));
			CHECK_EQ(CodeOf(Ask(Sal, "/begin", {{"password", "a guess"}})), std::string("wrong_password"));
			CHECK_EQ(CodeOf(Ask(Sal, "/confirm", {{"code", "123456"}})), std::string("begin_again")); // nothing was begun
			const std::string Secret = Ask(Sal, "/begin", {{"password", SalPw}}).Body.at("secret");
			CHECK_EQ(Core::Crypto::FromBase32(Secret).size(), size_t{20});
			CHECK_EQ(CodeOf(Ask(Sal, "/confirm", {{"code", Shown(Secret, 5)}})), std::string("wrong_code"));
			CHECK_EQ(AskAs(Sal, "GET", "/api/session/twofactor").Body.at("on"), false);
			CHECK_EQ(In("sal", SalPw).Status, 200); // begun is not on

			const FRemote Done = Ask(Sal, "/confirm", {{"code", Shown(Secret)}});
			CHECK(Done.Status == 200 && Done.Body["codes"].size() == 10 && Done.Body["codes"][0].get<std::string>().size() == 19);
			CHECK_EQ(AskAs(Sal, "GET", "/api").Status, 200);       // this login stays
			CHECK_EQ(AskAs(Elsewhere, "GET", "/api").Status, 401); // the others are out
			const FRemote After = AskAs(Sal, "GET", "/api/session/twofactor");
			CHECK(After.Body["on"] == true && After.Body["codes_left"] == 10 && After.Body["lately"].size() == 1);
			CHECK(After.Body["lately"][0]["what"] == "two_factor_on" && After.Body["lately"][0]["own"] == true && After.Body["lately"][0]["by"].is_null());

			const Server::FReply Half = In("sal", SalPw);
			CHECK(Half.Status == 401 && CodeOfReply(Half) == "code_required" && Half.Header("Set-Cookie").empty());
			CHECK_EQ(CodeOfReply(InWith("sal", "a guess", {{"code", Shown(Secret, 1)}})), std::string("wrong_login")); // a wrong password is told as ever, code or not
			// The code the phone was set up with is used up; the next one is good once.
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, {{"code", Shown(Secret)}})), std::string("wrong_code"));
			const std::string Next = Shown(Secret, 1);
			CHECK_EQ(InWith("sal", SalPw, {{"code", Next.substr(0, 3) + " " + Next.substr(3)}}).Status, 200);
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, {{"code", Next}})), std::string("wrong_code"));
			// A key already made goes on working: it was made by somebody who had logged in.
			const FRemote Key = AskAs(Sal, "POST", "/api/session/apikeys", {{"name", "script"}, {"password", SalPw}});
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Key.Text("key")}}, "GET", "/api").Status, 200);
			CHECK_EQ(CodeOf(AskAs({{"Authorization", "Bearer " + Key.Text("key")}}, "GET", "/api/session/twofactor")), std::string("session_required"));
			// Another user's login is as it was.
			CHECK_EQ(In("nia", NiaPw).Status, 200);
		});

		Run("two-factor: a code a little early or late is taken, an older or later one is not", []
		{
			FLoginWorld const World;
			const FPhone Phone(LogIn("sal", SalPw), SalPw);
			for (const int64_t Steps : {int64_t{-3}, int64_t{3}})
			{
				ForgetLastCode(World.Sal);
				CHECK_EQ(CodeOfReply(InWith("sal", SalPw, {{"code", Shown(Phone.Secret, Steps)}})), std::string("wrong_code"));
			}
			for (const int64_t Steps : {int64_t{0}, int64_t{1}})
			{
				ForgetLastCode(World.Sal);
				CHECK_EQ(InWith("sal", SalPw, {{"code", Shown(Phone.Secret, Steps)}}).Status, 200);
			}
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, {{"code", Shown(Phone.Secret, 0)}})), std::string("wrong_code")); // from before the last one taken
		});

		Run("two-factor: a code written down works once, new ones replace the old, and each is noted", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FPhone Phone(Sal, SalPw);
			const std::string Typed = Ascii::Upper(Phone.Codes.at(3));
			CHECK_EQ(InWith("sal", SalPw, {{"code", Typed}}).Status, 200);
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, {{"code", Phone.Codes.at(3)}})), std::string("wrong_code"));
			CHECK_EQ(AskAs(Sal, "GET", "/api/session/twofactor").Body.at("codes_left"), 9);
			CHECK_EQ(CodeOf(Ask(Sal, "/codes", {{"password", "a guess"}})), std::string("wrong_password"));
			const FRemote Fresh = Ask(Sal, "/codes", {{"password", SalPw}});
			CHECK(Fresh.Status == 200 && Fresh.Body["codes"].size() == 10);
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, {{"code", Phone.Codes.at(0)}})), std::string("wrong_code"));
			CHECK_EQ(InWith("sal", SalPw, {{"code", Fresh.Body["codes"][0]}}).Status, 200);
			const FRemote State = AskAs(Sal, "GET", "/api/session/twofactor");
			CHECK_EQ(State.Body["codes_left"], 9);
			std::vector<std::string> What;
			for (const FJsonDoc& One : State.Body["lately"])
			{
				What.push_back(One["what"]);
			}
			CHECK(What == (std::vector<std::string>{"code_used", "codes_made", "code_used", "two_factor_on"}));
			// Setting it up cannot be finished by guessing, nor long after it was left lying.
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			std::string Waiting = Ask(Nia, "/begin", {{"password", NiaPw}}).Body.at("secret");
			for (int64_t Try = 0; Try < Core::Auth::TwoFactor::FreeTries; ++Try)
			{
				CHECK_EQ(CodeOf(Ask(Nia, "/confirm", {{"code", Shown(Waiting, 5)}})), std::string("wrong_code"));
			}
			CHECK_EQ(CodeOf(Ask(Nia, "/confirm", {{"code", Shown(Waiting)}})), std::string("begin_again"));
			Waiting = Ask(Nia, "/begin", {{"password", NiaPw}}).Body.at("secret");
			const auto Began = [&](int64_t Seconds)
			{ PutTwoFactor(World.Nia, "waiting_since", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (Seconds * 1000000)})); };
			const std::string Ended = TokenOf(LogIn("nia", NiaPw));
			Core::Auth::Logout(Ended); // the login it would go on in is over
			CHECK(Core::Auth::TwoFactor::Confirm(World.Nia, Ended, Shown(Waiting)).Result == Core::Auth::EResult::BeginAgain);
			Began(Core::Auth::TwoFactor::SetUpSeconds + 1);
			CHECK_EQ(CodeOf(Ask(Nia, "/confirm", {{"code", Shown(Waiting)}})), std::string("begin_again"));
			Began(Core::Auth::TwoFactor::SetUpSeconds - 30);
			CHECK_EQ(CodeOf(Ask(Nia, "/confirm", {{"code", Shown(Waiting, 5)}})), std::string("wrong_code")); // begun anew, so counted anew
			// Who has not switched it on gets no codes, and is told so (F20).
			const FRemote None = Ask(LogIn("nia", NiaPw), "/codes", {{"password", NiaPw}});
			CHECK(None.Status == 409 && Has(None.Error(), "two-factor login is off") && !None.Body.contains("codes"));
			// No role changes either table, the administrators' included; they read that it is on, and no secret or code.
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			for (const char* Model : {"res.users.twofactor", "res.users.history"})
			{
				const FRemote Rows = On(Root, Model, "search_read");
				CHECK(Rows.Status == 200 && !Rows.Body["records"].empty());
				CHECK(!Has(Rows.Body.dump(), "secret") && !Has(Rows.Body.dump(), "backup_codes"));
				const st_id Id = Rows.Body["records"][0]["id"];
				CHECK_EQ(On(Root, Model, "unlink", {{"ids", {Id}}}).Status, 403);
				CHECK_EQ(On(Root, Model, "write", {{"ids", {Id}}, {"values", {{"user_id", World.Nia}}}}).Status, 403);
				CHECK_EQ(On(Root, Model, "create", {{"values", {{"user_id", World.Nia}}}}).Status, 403);
				CHECK_EQ(On(Sal, Model, "search_read").Status, 404);
			}
		});

		Run("two-factor: backup codes that are kept as no list are none, and the phone's codes still let in (593)", []
		{
			const FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FPhone Phone(Sal, SalPw);
			for (const char* const Text : {R"("no list")", "[1]", R"({"a": "b"})"})
			{
				PutTwoFactor(World.Sal, "backup_codes", Text);
				const FRemote State = AskAs(Sal, "GET", "/api/session/twofactor");
				CHECK(State.Status == 200 && State.Body["codes_left"] == 0);
				CHECK_EQ(CodeOfReply(InWith("sal", SalPw, {{"code", Phone.Codes.at(3)}})), std::string("wrong_code"));
				ForgetLastCode(World.Sal);
				CHECK_EQ(InWith("sal", SalPw, {{"code", Shown(Phone.Secret)}}).Status, 200);
			}
		});

		Run("two-factor: wrong codes are slowed like wrong passwords, then locked for longer and longer, except where the user logged in before", []
		{
			FLoginWorld World;
			const FPhone Phone(LogIn("sal", SalPw), SalPw);
			const std::string Device = CookieSet(InWith("sal", SalPw, {{"code", Phone.Codes.at(0)}}), "strata_device");
			World.OwnClock();
			const auto Guess = [](const std::string& From = {})
			{ return CodeOfReply(InWith("sal", SalPw, {{"code", "nothing"}}, From)); };
			for (int Tries = 0; Tries < 4; ++Tries)
			{
				CHECK_EQ(Guess(), std::string("wrong_code"));
				CHECK_EQ(CodeOfReply(In("sal", SalPw)), std::string("code_required")); // the password alone forgets no failure
			}
			CHECK(World.Waits == (std::vector<double>{1, 1, 2, 2, 4, 4, 8}));
			CHECK_EQ(Ask(LogIn("eva", EvaPw), "/of", {{"id", World.Sal}}).Body.at("lately").size(), size_t{2});
			CHECK_EQ(Guess(), std::string("wrong_code")); // the fifth: from here on they are not even looked at
			CHECK_EQ(Ask(LogIn("eva", EvaPw), "/of", {{"id", World.Sal}}).Body.at("lately").at(0).at("what"), "codes_wrong");
			CHECK_EQ(Guess(), std::string("code_locked"));
			CHECK_EQ(InWith("sal", SalPw, {{"code", Phone.Codes.at(1)}}).Status, 429); // a right one waits too
			CHECK_EQ(CodeOfReply(In("sal", "a guess")), std::string("wrong_login"));

			const auto Ago = [&](int64_t Seconds)
			{ PutTwoFactor(World.Sal, "wrong_at", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (Seconds * 1000000)})); };
			Ago(50);
			CHECK_EQ(Guess(), std::string("code_locked"));
			Ago(61);
			CHECK_EQ(Guess(), std::string("wrong_code"));
			Ago(110);
			CHECK_EQ(Guess(), std::string("code_locked"));
			Ago(121);
			CHECK_EQ(Guess(), std::string("wrong_code"));
			PutTwoFactor(World.Sal, "wrong_codes", FValue(int64_t{500}));
			Ago(3590);
			CHECK_EQ(Guess(), std::string("code_locked"));
			// Where sal logged in before there is no lock: a guesser elsewhere does not keep them out.
			const Server::FReply Home = InWith("sal", SalPw, {{"code", Phone.Codes.at(1)}}, Device);
			CHECK_EQ(Home.Status, 200);
			CHECK_EQ(InWith("sal", SalPw, {{"code", Phone.Codes.at(2)}}).Status, 200); // and a right code ends it everywhere
			PutTwoFactor(World.Sal, "wrong_codes", FValue(int64_t{500}));
			Ago(3601);
			CHECK_EQ(InWith("sal", SalPw, {{"code", Phone.Codes.at(3)}}).Status, 200);
			// Whoever typed them knew the password: a new one ends the lock too.
			PutTwoFactor(World.Sal, "wrong_codes", FValue(int64_t{500}));
			Ago(5);
			CHECK_EQ(InWith("sal", SalPw, {{"code", Phone.Codes.at(4)}}).Status, 429);
			std::string Why;
			CHECK(Core::Auth::SetPassword("sal", "another horse", Why));
			CHECK_EQ(InWith("sal", "another horse", {{"code", Phone.Codes.at(4)}}).Status, 200);
		});

		Run("two-factor: a mistyped code makes nobody wait, also when a server whose clock is ahead noted it", []
		{
			FLoginWorld World;
			const FPhone Phone(LogIn("sal", SalPw), SalPw);
			World.OwnClock();
			PutTwoFactor(World.Sal, "wrong_codes", FValue(int64_t{4}));
			PutTwoFactor(World.Sal, "wrong_at", FValue(FDatetimeValue::Now().AddSeconds(600)));
			CHECK_EQ(InWith("sal", SalPw, {{"code", Phone.Codes.at(0)}}).Status, 200);
		});

		Run("two-factor: five wrong codes make a browser known from before a stranger, whom the lock holds up (505)", []
		{
			FLoginWorld World;
			const FPhone Phone(LogIn("sal", SalPw), SalPw);
			const auto Cookie = [&](size_t Code, const std::string& From)
			{ return CookieSet(InWith("sal", SalPw, {{"code", Phone.Codes.at(Code)}}, From), "strata_device"); };
			const auto Guess = [](const std::string& From)
			{ return CodeOfReply(InWith("sal", SalPw, {{"code", "nothing"}}, From)); };
			World.OwnClock();
			std::string Known = Cookie(0, {});
			for (int Round = 0; Round < 2; ++Round) // a right one begins the count anew
			{
				for (int Tries = 0; Tries < 4; ++Tries)
				{
					CHECK_EQ(Guess(Known), std::string("wrong_code"));
				}
				PutTwoFactor(World.Sal, "wrong_codes", FValue(int64_t{500})); // strangers are locked out all the while
				CHECK_EQ(Guess({}), std::string("code_locked"));
				Known = Cookie(NumberAs<size_t>(Round + 1), Known);
			}
			for (int Tries = 0; Tries < 5; ++Tries)
			{
				CHECK_EQ(Guess(Known), std::string("wrong_code"));
			}
			CHECK_EQ(Guess(Known), std::string("code_locked"));
			CHECK_EQ(InWith("sal", SalPw, {{"code", Phone.Codes.at(3)}}, Known).Status, 429);
			PutTwoFactor(World.Sal, "wrong_at", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (int64_t{3601} * 1000000)}));
			CHECK_EQ(InWith("sal", SalPw, {{"code", Phone.Codes.at(3)}}, Known).Status, 200);
		});

		Run("two-factor: a trusted browser is trusted no more once the login there, or every other one, is ended", []
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FPhone Phone(Sal, SalPw);
			const auto Trusted = [&](size_t Code)
			{ return InWith("sal", SalPw, {{"code", Phone.Codes.at(Code)}, {"trust", true}}); };
			const auto Asks = [&](const Server::FReply& There)
			{ return CodeOfReply(InWith("sal", SalPw, FJsonDoc::object(), CookieSet(There, "strata_device"))) == "code_required"; };
			const auto End = [](const Server::FHeaders& Who, const FJsonDoc& What)
			{ CHECK_EQ(AskAs(Who, "POST", "/api/session/logins/end", What).Status, 200); };
			const Server::FReply Home = Trusted(0);
			const Server::FReply Lost = Trusted(1);
			End(Sal, {{"id", AskAs(With(CookieSet(Lost, "session_id")), "GET", "/api/session/logins").Body.at(0).at("id")}});
			CHECK(Asks(Lost) && !Asks(Home));
			const Server::FReply Here = Trusted(2);
			const Server::FReply There = Trusted(3);
			End(With(CookieSet(Here, "session_id")), {{"others", true}});
			CHECK(Asks(There) && !Asks(Here));
			// Logging out leaves it trusted, as in Odoo; it stays in the list, and is taken off it there.
			const auto Listed = [&](const Server::FHeaders& Who, bool bEnded)
			{
				FJsonDoc Out = FJsonDoc::array();
				const FRemote Shown = AskAs(Who, "GET", "/api/session/logins");
				for (const FJsonDoc& One : Shown.Body)
				{
					if (One["ended"] == bEnded)
					{
						Out.push_back(One);
					}
				}
				return Out;
			};
			const Server::FReply Shared = Server::Handle("POST", "/api/session/login", FJsonDoc{{"login", "sal"}, {"password", SalPw}, {"code", Phone.Codes.at(4)}, {"trust", true}}.dump(), {{"User-Agent", "Firefox/1 Linux"}, {Server::RemoteAddress, "10.0.0.9"}});
			const Server::FHeaders Open = With(CookieSet(InWith("sal", SalPw, {{"code", Phone.Codes.at(5)}}), "session_id"));
			const size_t Before = Listed(Open, true).size();
			CHECK(Listed(Open, false)[0]["trusted"].is_null() && Listed(Open, false)[1]["trusted"].is_string());
			CHECK_EQ(AskAs(With(CookieSet(Shared, "session_id")), "POST", "/api/session/logout").Status, 200);
			const Server::FReply Back = InWith("sal", SalPw, FJsonDoc::object(), CookieSet(Shared, "strata_device"));
			CHECK_EQ(Back.Status, 200);
			CHECK_EQ(AskAs(With(CookieSet(Back, "session_id")), "POST", "/api/session/logout").Status, 200);
			const FJsonDoc Ended = Listed(Open, true);
			CHECK(Ended.size() == Before + 1 && Ended[0]["trusted"].is_string());
			const FJsonDoc Id{{"id", Ended[0]["id"]}};
			CHECK_EQ(AskAs(LogIn("nia", NiaPw), "POST", "/api/session/logins/end", Id).Status, 404);
			End(Open, Id);
			CHECK(Asks(Back) && Listed(Open, true).size() == Before);
			CHECK_EQ(AskAs(Open, "POST", "/api/session/logins/end", Id).Status, 404);
		});

		Run("two-factor: the browser one person trusts is nothing to another whose login is almost the same", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FPhone Phone(Sal, SalPw);
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"login", "SAL"}}));
				Env.Commit();
			});
			const FPhone Theirs(LogIn("SAL", NiaPw), NiaPw);
			const std::string Device = CookieSet(InWith("SAL", NiaPw, {{"code", Theirs.Codes.at(0)}, {"trust", true}}), "strata_device");
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, FJsonDoc::object(), Device)), std::string("code_required"));
			CHECK_EQ(InWith("SAL", NiaPw, FJsonDoc::object(), Device).Status, 200);
		});

		Run("two-factor: a browser the person trusts is not asked again for ninety days, and only that one", []
		{
			FLoginWorld const World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FPhone Phone(Sal, SalPw);
			const Server::FReply Plainly = InWith("sal", SalPw, {{"code", Phone.Codes.at(0)}});
			const std::string Untrusted = CookieSet(Plainly, "strata_device");
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, FJsonDoc::object(), Untrusted)), std::string("code_required"));
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, {{"trust", true}}, Untrusted)), std::string("code_required")); // asking to be trusted is no code
			const std::string First = CookieSet(InWith("sal", SalPw, {{"code", Phone.Codes.at(1)}, {"trust", true}}), "strata_device");
			const Server::FReply Again = InWith("sal", SalPw, FJsonDoc::object(), First);
			CHECK_EQ(Again.Status, 200);
			CHECK_EQ(InWith("sal", "a guess", FJsonDoc::object(), First).Status, 401);
			CHECK_EQ(InWith("nia", NiaPw, FJsonDoc::object(), First).Status, 200); // another's login is not changed by it
			std::string Second = CookieSet(Again, "strata_device");
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, FJsonDoc::object(), First)), std::string("code_required")); // a device cookie is used once
			// The ninety days run from the code, however often one logs in meanwhile.
			const auto Until = [&](const std::string& Device) -> int64_t
			{
				int64_t Micros = 0;
				AsSystem([&](FEnv& Env)
				{
					const FValue Value = Base::Search(Env["res.users.session"], FDomain{{.Field = "token_hash", .OperatorCode = ST_EQ, .Value = Core::Crypto::Sha256Hex(Device)}}).Get("trusted_until");
					Micros = Value.IsNull() ? 0 : Value.AsDatetime().Micros;
				});
				return Micros;
			};
			constexpr int64_t Day = int64_t{24} * 3600 * 1000000;
			const int64_t Now = FDatetimeValue::Now().Micros;
			CHECK(Until(Second) > Now + (89 * Day) && Until(Second) <= Now + (90 * Day));
			// Nor does something typed as a code begin them anew: it is not looked at there.
			const int64_t Before = Until(Second);
			Second = CookieSet(InWith("sal", SalPw, {{"code", "x"}, {"trust", true}}, Second), "strata_device");
			CHECK_EQ(Until(Second), Before);
			CHECK_EQ(Until(Untrusted), int64_t{0});
			AsSystem([&](FEnv& Env)
			{
				Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.session"], FDomain{{.Field = "token_hash", .OperatorCode = ST_EQ, .Value = Core::Crypto::Sha256Hex(Second)}}), Env.Vals({{"trusted_until", FValue(FDatetimeValue{Now - 1000000})}}));
				Env.Commit();
			});
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, FJsonDoc::object(), Second)), std::string("code_required"));
			// Trust ends when it is set up anew, and nobody is trusted who has no second step.
			const std::string Third = CookieSet(InWith("sal", SalPw, {{"code", Phone.Codes.at(2)}, {"trust", true}}), "strata_device");
			ForgetLastCode(World.Sal);
			const FPhone Newer(Sal, SalPw);
			CHECK(Newer.Secret != Phone.Secret);
			CHECK_EQ(CodeOfReply(InWith("sal", SalPw, FJsonDoc::object(), Third)), std::string("code_required"));
			CHECK_EQ(Until(CookieSet(InWith("nia", NiaPw, {{"code", "1"}, {"trust", true}}), "strata_device")), int64_t{0});
		});

		Run("two-factor: one switches it off with the password, whoever manages users for anybody, and it is written down by whom", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const FPhone Phone(Sal, SalPw);
			const FRemote Another = Ask(Nia, "/off", {{"password", NiaPw}, {"id", World.Sal}});
			CHECK(Another.Status == 403 && Has(Another.Error(), "switches another user's two-factor login off"));
			CHECK_EQ(Ask(Nia, "/of", {{"id", World.Sal}}).Status, 403);
			CHECK_EQ(CodeOf(Ask(Eva, "/off", {{"password", SalPw}, {"id", World.Sal}})), std::string("wrong_password")); // eva's own is wanted
			CHECK_EQ(CodeOf(Ask(Sal, "/off", {{"password", "a guess"}})), std::string("wrong_password"));
			CHECK_EQ(Ask(Eva, "/of", {{"id", World.Sal}}).Body.at("on"), true);
			CHECK_EQ(Ask(Eva, "/off", {{"password", EvaPw}, {"id", World.Sal}}).Status, 200);
			CHECK_EQ(In("sal", SalPw).Status, 200);
			const FRemote Seen = Ask(Eva, "/of", {{"id", World.Sal}});
			const FRemote Own = AskAs(Sal, "GET", "/api/session/twofactor");
			CHECK(Seen.Body["on"] == false && Seen.Body["codes_left"] == 0 && Seen.Body["lately"][0]["what"] == "two_factor_off" && Seen.Body["lately"][0]["own"] == false && Seen.Body["lately"][0]["by"] == "eva");
			CHECK(Own.Body["lately"][0]["what"] == "two_factor_off" && Own.Body["lately"][0]["own"] == false && Own.Body["lately"][0]["by"] == "eva");
			// Switching off what is off changes and writes down nothing.
			CHECK_EQ(Ask(Eva, "/off", {{"password", EvaPw}, {"id", World.Sal}}).Status, 200);
			CHECK_EQ(Ask(Eva, "/of", {{"id", World.Sal}}).Body.at("lately").size(), size_t{2});
			// By oneself.
			const FPhone Again(Sal, SalPw);
			CHECK_EQ(Ask(Sal, "/off", {{"password", SalPw}}).Status, 200);
			CHECK_EQ(AskAs(Sal, "GET", "/api/session/twofactor").Body.at("lately").at(0).at("own"), true);
			// From the console, for who has nobody to ask: it is written down as done by nobody in particular.
			const FPhone Last(Sal, SalPw);
			CHECK(!Core::Auth::TwoFactor::TurnOffAtConsole("nia") && !Core::Auth::TwoFactor::TurnOffAtConsole("nobody-here"));
			CHECK_EQ(CodeOfReply(In("sal", SalPw)), std::string("code_required"));
			CHECK(Core::Auth::TwoFactor::TurnOffAtConsole("sal") && In("sal", SalPw).Status == 200);
			const FJsonDoc AtConsole = AskAs(Sal, "GET", "/api/session/twofactor").Body.at("lately").at(0);
			CHECK(AtConsole["what"] == "two_factor_off" && AtConsole["own"] == false && AtConsole["by"].is_null() && AtConsole["at_server"] == true);
			CHECK_EQ(In("sal", SalPw).Status, 200);
			// Somebody the reader may not know of is not named.
			const FPhone Third(Sal, SalPw);
			AsSystem([&](FEnv& Env)
			{
				const st_id Elsewhere = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Base::Write(Env["res.users"].Browse({World.Eva}), Env.Vals({{"company_id", FValue::Ref(Elsewhere)}, {"company_ids", FValue::Ids({Elsewhere})}}));
				Env.Commit();
			});
			CHECK_EQ(Ask(Eva, "/off", {{"password", EvaPw}, {"id", World.Sal}}).Status, 200);
			const FRemote Unnamed = AskAs(Sal, "GET", "/api/session/twofactor");
			CHECK(Unnamed.Body["lately"][0]["own"] == false && Unnamed.Body["lately"][0]["by"].is_null() && Unnamed.Body["lately"][0]["at_server"] == false);
		});

		Run("two-factor: where the settings require it, who has none sets it up before anything else", []
		{
			FLoginWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Eva = LogIn("eva", EvaPw);
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const FRemote Key = AskAs(Eva, "POST", "/api/session/apikeys", {{"name", "script"}, {"password", EvaPw}});
			Require("administrators");
			CHECK_EQ(AskAs(Sal, "GET", "/api").Status, 200);
			for (const Server::FHeaders& Who : {Eva, Root})
			{ // also one who was logged in already
				CHECK_EQ(CodeOf(AskAs(Who, "GET", "/api")), std::string("two_factor_required"));
				CHECK_EQ(CodeOf(AskAs(Who, "GET", "/api/session/logins")), std::string("two_factor_required"));
				CHECK_EQ(CodeOf(Ask(Who, "/off", {{"password", EvaPw}, {"id", World.Sal}})), std::string("two_factor_required"));
				CHECK_EQ(AskAs(Who, "GET", "/api/session").Body.at("must_set_up_two_factor"), true);
				CHECK_EQ(AskAs(Who, "GET", "/api/session/twofactor").Body.at("required"), true);
			}
			// Also somebody whose role, one of the owner's own, may change who may do what.
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			for (const auto& [Model, bRequired] : {std::pair<const char*, bool>("base.model_res_partner", false), std::pair<const char*, bool>("base.model_ir_model_access", true)})
			{
				AsSystem([&](FEnv& Env)
				{
					const st_id Role = Base::Create(Env["res.groups"], Env.Vals({{"name", Model}})).Id();
					Base::Create(Env["ir.model.access"], Env.Vals({{"name", "own"}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"group_id", FValue::Ref(Role)}, {"perm_read", true}, {"perm_write", true}}));
					Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids({Role})}}));
					Env.Commit();
				});
				CHECK_EQ(AskAs(Nia, "GET", "/api/session").Body.at("must_set_up_two_factor"), bRequired);
			}
			// What everybody may change counts for everybody.
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Body.at("must_set_up_two_factor"), false);
			st_id Everybodys = 0;
			AsSystem([&](FEnv& Env)
			{
				Everybodys = Base::Create(Env["ir.model.access"], Env.Vals({{"name", "all"}, {"model_id", FValue::Ref(Env.Ref("base.model_res_groups").Id())}, {"perm_read", true}, {"perm_create", true}})).Id();
				Env.Commit();
			});
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Body.at("must_set_up_two_factor"), true);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["ir.model.access"].Browse({Everybodys}));
				Env.Commit();
			});
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Key.Text("key")}}, "GET", "/api").Status, 200);
			const FPhone Phone(Eva, EvaPw);
			CHECK_EQ(AskAs(Eva, "GET", "/api").Status, 200);
			CHECK_EQ(AskAs(Eva, "GET", "/api/session").Body.at("must_set_up_two_factor"), false);
			// Switched off, it has to be set up again: the requirement has no way round it.
			CHECK_EQ(Ask(Eva, "/off", {{"password", EvaPw}}).Status, 200);
			CHECK_EQ(CodeOf(AskAs(Eva, "GET", "/api")), std::string("two_factor_required"));
			Require("everyone");
			CHECK_EQ(CodeOf(AskAs(Sal, "GET", "/api")), std::string("two_factor_required"));
			CHECK_EQ(JsonOf(In("sal", SalPw)).at("must_set_up_two_factor"), true);
			// A password to be chosen comes first.
			CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(Eva)}, EvaPw, World.Sal, "given by eva").Result == Core::Auth::EResult::Ok);
			const Server::FHeaders Given = With(CookieSet(In("sal", "given by eva"), "session_id"));
			CHECK_EQ(CodeOf(AskAs(Given, "GET", "/api")), std::string("password_change_required"));
			CHECK_EQ(CodeOf(Ask(Given, "/begin", {{"password", "given by eva"}})), std::string("password_change_required"));
			const Server::FHeaders Chosen = With(CookieSet(Server::Handle("POST", "/api/session/password", FJsonDoc{{"new", SalPw}}.dump(), Given), "session_id"));
			CHECK_EQ(CodeOf(AskAs(Chosen, "GET", "/api")), std::string("two_factor_required"));
			Require("nobody");
			CHECK_EQ(AskAs(Chosen, "GET", "/api").Status, 200);
		});

		Run("two-factor: a short first password opens nothing with a right code either, on a second try, or kept in a way to be made again; the code is not used up by it (375)", []
		{
			FLoginWorld World;
			const FPhone Phone(LogIn("nia", NiaPw), NiaPw);
			// A first password as short as the one a new database begins with, kept as Odoo keeps it: right, it would be made again.
			const auto OdooKept = [](const std::string& Salt)
			{
				using namespace Core::Crypto;
				return "$pbkdf2-sha512$1000$" + ToBase64(Salt, EBase64::Passlib) + "$" + ToBase64(Pbkdf2Sha512("nia", Salt, 1000, 64), EBase64::Passlib);
			};
			const std::string First = OdooKept("0123456789abcdef");
			const std::string Again = OdooKept("fedcba9876543210");
			PutRaw("res_users", World.Nia, "password", FValue(std::string_view(First)));
			PutRaw("res_users", World.Nia, "must_change_password", FValue(true));
			const auto Kept = [&]
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{ Out = Core::Auth::KeptPasswordOf(Env["res.users"].Browse({World.Nia})); });
				return Out;
			};
			const auto From = [&](const char* Address)
			{ return Server::Handle("POST", "/api/session/login", FJsonDoc{{"login", "nia"}, {"password", "nia"}, {"code", Shown(Phone.Secret, 1)}}.dump(), {{"Remote-Address", Address}}); };
			// Kept anew, the same password, after the first hash: the login checks it a second time.
			std::atomic<int> LastTry = 0;
			Core::Auth::RunBetweenHashAndLetIn([&](int Try)
			{
				LastTry = Try;
				if (Try == 1)
				{
					PutRaw("res_users", World.Nia, "password", FValue(std::string_view(Again)));
				}
			});
			const Server::FReply Refused = From("10.0.0.1");
			Core::Auth::RunBetweenHashAndLetIn(nullptr);
			CHECK_EQ(Refused.Status, 403);
			CHECK(Has(Refused.Body, "first_password") && CookieSet(Refused, "session_id").empty());
			CHECK_EQ(LastTry.load(), 2);
			CHECK_EQ(Kept(), Again); // not made again for a login refused
			// The code was not used up: the same one lets nia in once the password is no first one, and it is made again then.
			PutRaw("res_users", World.Nia, "must_change_password", FValue(false));
			CHECK_EQ(From("127.0.0.1").Status, 200);
			CHECK(Kept().starts_with("$argon2id$"));
		});
	}

	void LoginTwoFactorTestsEach()
	{
		TwoFactorTests();
	}
} // namespace

extern const FArea LoginTwoFactorTests;
constinit const FArea LoginTwoFactorTests("two-factor login", {}, LoginTwoFactorTestsEach);
