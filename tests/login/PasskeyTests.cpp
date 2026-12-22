// Passkeys: what a device answers, what is taken of it and what is not, and who may take a passkey away.
#include "login/AuthParts.h"
#include "worlds/LoginWorld.h"

#include <login/Passkeys.h>
#include <login/TwoFactor.h>

#include <openssl/evp.h>
#include <openssl/x509.h>

using namespace Strata;

static TMethod<bool(FVals)> SaveSettings{"set_values"};

namespace
{
	constexpr const char* Site = "erp.example.com";

	std::string InUrl(std::string_view Bytes)
	{
		return Core::Crypto::ToBase64(Bytes, Core::Crypto::EBase64::Url);
	}
	Server::FHeaders At(Server::FHeaders Who, const char* Host = Site)
	{
		Who.emplace_back("Host-Name", Host);
		Who.emplace_back("Page-Address", std::string(Host) == "localhost" ? "" : "https://" + std::string(Host));
		return Who;
	}
	FRemote Ask(const Server::FHeaders& Who, const std::string& Path, const FJsonDoc& Body)
	{
		return AskAs(Who, "POST", "/api/session/passkeys" + Path, Body);
	}

	// A device that keeps one passkey, as a phone does. Each part of what it says can be put wrong.
	struct FDevice
	{
		EVP_PKEY* Key;
		std::string Id = Core::Crypto::RandomBytes(32);
		std::string Host = Site, Origin = std::string("https://") + Site;
		unsigned char Marks = 5; // touched, and the person known
		uint32_t Uses = 0;
		FJsonDoc More = FJsonDoc::object(); // added to what the browser says
		bool bSaysFrame = true;             // whether the page was in another one's: older browsers do not say

		explicit FDevice(EVP_PKEY* Kind = EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256"))
			: Key(Kind)
		{
		}
		FDevice(const FDevice&) = delete;
		FDevice& operator=(const FDevice&) = delete;
		~FDevice()
		{
			EVP_PKEY_free(Key);
		}

		std::string PublicKey() const
		{
			unsigned char* Bytes = nullptr;
			const int Length = i2d_PUBKEY(Key, &Bytes);
			const std::string Out(reinterpret_cast<const char*>(Bytes), static_cast<size_t>(Length));
			OPENSSL_free(Bytes);
			return Out;
		}
		std::string Sign(const std::string& Text) const
		{
			EVP_MD_CTX* const Context = EVP_MD_CTX_new();
			size_t Length = 512;
			std::string Out(Length, '\0');
			EVP_DigestSignInit(Context, nullptr, EVP_PKEY_is_a(Key, "ED25519") ? nullptr : EVP_sha256(), nullptr, Key);
			CHECK(EVP_DigestSign(Context, reinterpret_cast<unsigned char*>(Out.data()), &Length, reinterpret_cast<const unsigned char*>(Text.data()), Text.size()) == 1);
			EVP_MD_CTX_free(Context);
			return Out.substr(0, Length);
		}
		// What the device says: the server's name, the marks and the count, and for a new passkey its id.
		std::string Says(bool bNew) const
		{
			std::string Out = Core::Crypto::Sha256(Host) + static_cast<char>(Marks | (bNew ? 64 : 0));
			for (const int Shift : {24, 16, 8, 0})
			{
				Out += static_cast<char>(Uses >> Shift);
			}
			return bNew ? Out + std::string(16, '\0') + static_cast<char>(Id.size() >> 8) + static_cast<char>(Id.size()) + Id + "the key, as the device writes it" : Out;
		}
		// The whole answer to a question, as a browser sends it.
		FJsonDoc Answer(const std::string& Challenge, bool bNew, const char* From = nullptr) const
		{
			FJsonDoc Said{{"type", bNew ? "webauthn.create" : "webauthn.get"}, {"challenge", Challenge}, {"origin", From ? std::string(From) : Origin}, {"crossOrigin", false}};
			Said.update(More);
			if (!bSaysFrame)
			{
				Said.erase("crossOrigin");
			}
			const std::string Client = Said.dump(), Bytes = Says(bNew);
			FJsonDoc Out{{"id", InUrl(Id)}, {"client_data", InUrl(Client)}, {"authenticator_data", InUrl(Bytes)}};
			Out[bNew ? "public_key" : "signature"] = InUrl(bNew ? PublicKey() : Sign(Bytes + Core::Crypto::Sha256(Client)));
			return Out;
		}

		FRemote Make(const Server::FHeaders& Who, const char* Password, const char* Name = "My phone") const
		{
			FJsonDoc Body = Answer(Ask(Who, "/begin", {{"password", Password}}).Body.value("challenge", std::string()), true);
			Body["name"] = Name;
			return Ask(Who, "", Body);
		}
		FRemote LogIn(const Server::FHeaders& From = At({})) const
		{
			return Ask(From, "/login", Answer(Ask(From, "/question", FJsonDoc::object()).Body["challenge"], false));
		}
	};
} // namespace

static void PasskeyTests()
{
	Run("passkeys: a person makes one with their password and logs in with it alone", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw));
		CHECK(AskAs(Sal, "GET", "/api/session/passkeys").Body == FJsonDoc::array());
		FDevice Phone;
		CHECK_EQ(CodeOf(Ask(Sal, "/begin", {{"password", "a guess"}})), std::string("wrong_password"));
		CHECK_EQ(CodeOf(Phone.LogIn()), std::string("wrong_passkey"));
		const FRemote Offer = Ask(Sal, "/begin", {{"password", SalPw}});
		CHECK(Offer.Body["host"] == Site && Offer.Body["known"].empty() && Offer.Body["user"].get<std::string>().size() == 22);
		const FRemote Made = Phone.Make(Sal, SalPw);
		CHECK(Made.Status == 200 && Made.Body.size() == 1 && Made.Body[0]["name"] == "My phone" && Made.Body[0]["host"] == Site && Made.Body[0]["last_used"].is_null() && Made.Body[0]["made"].is_string());
		CHECK(Ask(Sal, "/begin", {{"password", SalPw}}).Body["known"] == FJsonDoc{InUrl(Phone.Id)});

		const FRemote In = Phone.LogIn();
		CHECK(In.Status == 200 && In.Body["login"] == "sal");
		CHECK(AskAs(Sal, "GET", "/api/session/passkeys").Body[0]["last_used"].is_string());
		const FRemote Lately = AskAs(Sal, "GET", "/api/session/twofactor");
		CHECK(Lately.Body["lately"][0]["what"] == "passkey_made" && Lately.Body["lately"][0]["own"] == true);
		// The same from the browser's side: the cookies are those of any login.
		const std::string Question = Ask(At({}), "/question", FJsonDoc::object()).Body["challenge"];
		const Server::FReply Reply = Server::Handle("POST", "/api/session/passkeys/login", Phone.Answer(Question, false).dump(), At({}));
		CHECK_EQ(AskAs(With(CookieSet(Reply, "session_id")), "GET", "/api").Status, 200);
		CHECK(!CookieSet(Reply, "strata_device").empty());
		// An answer is good once, and no key is let near any of it.
		CHECK_EQ(CodeOf(Ask(At({}), "/login", Phone.Answer(Question, false))), std::string("wrong_passkey"));
		const std::string Key = AskAs(Sal, "POST", "/api/session/apikeys", {{"name", "script"}, {"password", SalPw}}).Body["key"];
		CHECK_EQ(CodeOf(AskAs({{"Authorization", "Bearer " + Key}}, "GET", "/api/session/passkeys")), std::string("session_required"));
	});

	Run("passkeys: what was answered is kept by the database, for every server of it, until it is over", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw));
		FDevice Phone;
		CHECK_EQ(Phone.Make(Sal, SalPw).Status, 200);
		const auto Answered = []
		{
			int64_t Count = 0;
			AsSystem([&](FEnv& Env)
			{ Count = Base::SearchCount(Env["res.users.passkey.answered"], FDomain()); });
			return Count;
		};
		CHECK_EQ(Answered(), int64_t(1)); // the question the passkey was made with
		const std::string Question = Ask(At({}), "/question", FJsonDoc::object()).Body["challenge"];
		CHECK_EQ(Answered(), int64_t(1)); // nothing is kept of a question before it is answered
		CHECK_EQ(Ask(At({}), "/login", Phone.Answer(Question, false)).Status, 200);
		CHECK_EQ(CodeOf(Ask(At({}), "/login", Phone.Answer(Question, false))), std::string("wrong_passkey"));
		CHECK_EQ(Answered(), int64_t(2));
		// What refuses it again is the database, not this server's memory: without the row it would be taken.
		AsSystem([&](FEnv& Env)
		{
			Base::Unlink(Base::Search(Env["res.users.passkey.answered"], FDomain()));
			Env.Commit();
		});
		CHECK_EQ(Ask(At({}), "/login", Phone.Answer(Question, false)).Status, 200);
		// Those that are over are let go when the next is answered.
		Core::Auth::TwoFactor::SetClock([Then = FDatetimeValue::Now().Micros / 1000000 + Core::Auth::Passkeys::AskedSeconds + 5]
		{ return Then; });
		const FRemote Later = Phone.LogIn();
		const int64_t Left = Answered();
		Core::Auth::TwoFactor::SetClock(nullptr);
		CHECK_EQ(Later.Status, 200);
		CHECK_EQ(Left, int64_t(1));
	});

	Run("passkeys: an answer counts only when every part of it is right", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw)), Nia = At(LogIn("nia", NiaPw));
		FDevice Phone, Other;
		CHECK_EQ(Phone.Make(Sal, SalPw).Status, 200);
		const auto Refused = [&]
		{ return CodeOf(Phone.LogIn()) == "wrong_passkey"; };
		// What the browser says of the page and the question.
		for (const char* Origin : {"https://erp.example.com.evil.example", "http://erp.example.com", "https://evil.example", "https://erp.example.com:8443", "https://erp.example.com:", "", "https://sub.erp.example.com"})
		{
			Phone.Origin = Origin;
			CHECK(Refused());
		}
		Phone.Origin = "https://erp.example.com";
		CHECK_EQ(Phone.LogIn().Status, 200);
		for (const FJsonDoc& Wrong : {FJsonDoc{{"type", "webauthn.create"}}, FJsonDoc{{"crossOrigin", true}}, FJsonDoc{{"crossOrigin", "no"}}, FJsonDoc{{"challenge", "AAAA"}}, FJsonDoc{{"challenge", 7}}, FJsonDoc{{"challenge", InUrl("a.99999999999.b")}}, FJsonDoc{{"origin", nullptr}}})
		{
			Phone.More = Wrong;
			CHECK(Refused());
		}
		Phone.More = FJsonDoc::object();
		Phone.bSaysFrame = false;
		CHECK_EQ(Phone.LogIn().Status, 200);
		// What the device says: the server's name, and that it knew the person.
		Phone.Host = "evil.example";
		CHECK(Refused());
		Phone.Host = Site;
		for (const int Marks : {0, 1, 4, 64})
		{
			Phone.Marks = static_cast<unsigned char>(Marks);
			CHECK(Refused());
		}
		Phone.Marks = 5;
		// The signature: by this key, over both.
		const auto Question = []
		{ return Ask(At({}), "/question", FJsonDoc::object()).Body["challenge"].get<std::string>(); };
		const auto With = [&](const char* Part, const std::string& Value)
		{
			FJsonDoc Body = Phone.Answer(Question(), false);
			Body[Part] = Value;
			return CodeOf(Ask(At({}), "/login", Body));
		};
		CHECK_EQ(With("signature", InUrl(Other.Sign("anything"))), std::string("wrong_passkey"));
		CHECK_EQ(With("signature", ""), std::string("wrong_passkey"));
		CHECK_EQ(With("id", InUrl(Other.Id)), std::string("wrong_passkey"));
		CHECK_EQ(With("authenticator_data", InUrl(Phone.Says(false) + "more")), std::string("wrong_passkey"));
		CHECK_EQ(With("authenticator_data", InUrl(Phone.Says(false).substr(0, 36))), std::string("wrong_passkey"));
		CHECK_EQ(With("client_data", InUrl("not JSON")), std::string("wrong_passkey"));
		CHECK_EQ(With("client_data", InUrl("[[[[[[[[1]]]]]]]]")), std::string("wrong_passkey"));
		CHECK_EQ(CodeOf(Ask(At({}), "/login", FJsonDoc::object())), std::string("wrong_passkey"));
		// A question asked for making one is none for logging in, and the other way round; nor is another person's.
		const std::string ToMake = Ask(Sal, "/begin", {{"password", SalPw}}).Body["challenge"];
		CHECK_EQ(CodeOf(Ask(At({}), "/login", Phone.Answer(ToMake, false))), std::string("wrong_passkey"));
		FJsonDoc New = Other.Answer(Question(), true);
		New["name"] = "Planted";
		CHECK_EQ(Ask(Sal, "", New).Status, 422);
		New = Other.Answer(ToMake, true);
		New["name"] = "Planted";
		CHECK_EQ(Ask(Nia, "", New).Status, 422);
		CHECK_EQ(Ask(Sal, "", New).Status, 200);
		CHECK_EQ(Ask(Sal, "", New).Status, 422); // and once
		const FJsonDoc Kept = AskAs(Sal, "GET", "/api/session/passkeys").Body;
		CHECK_EQ(Ask(Sal, "/remove", {{"password", SalPw}, {"id", Kept.back()["id"]}}).Status, 200);
		CHECK(Has(Ask(Sal, "", New).Error(), "begin again")); // also when the passkey it made is gone
		// Nor is one good that was asked long ago.
		const auto Later = [](int64_t Seconds)
		{ Core::Auth::TwoFactor::SetClock([Then = FDatetimeValue::Now().Micros / 1000000 + Seconds]
		  { return Then; }); };
		const std::string AskedSoon = Question(), AskedLate = Question();
		FJsonDoc Late = FDevice().Answer(Ask(Sal, "/begin", {{"password", SalPw}}).Body["challenge"], true);
		Late["name"] = "Late";
		Later(Core::Auth::Passkeys::AskedSeconds - 30);
		const int Soon = Ask(At({}), "/login", Phone.Answer(AskedSoon, false)).Status;
		Later(Core::Auth::Passkeys::AskedSeconds + 5);
		const FRemote TooLate = Ask(At({}), "/login", Phone.Answer(AskedLate, false)), TooLateToo = Ask(Sal, "", Late);
		Core::Auth::TwoFactor::SetClock(nullptr);
		CHECK_EQ(Soon, 200);
		CHECK_EQ(CodeOf(TooLate), std::string("wrong_passkey"));
		CHECK(Has(TooLateToo.Error(), "begin again"));
		// The name it was made for is the only one it works under.
		const Server::FHeaders Elsewhere = At({}, "other.example.com");
		Phone.Host = "other.example.com";
		Phone.Origin = "https://other.example.com";
		CHECK_EQ(CodeOf(Phone.LogIn(Elsewhere)), std::string("wrong_passkey"));
	});

	Run("passkeys: on this computer a page need not be encrypted, as browsers have it", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw), "localhost");
		FDevice Phone;
		Phone.Host = "localhost";
		Phone.Origin = "http://localhost:8700";
		CHECK_EQ(Phone.Make(Sal, SalPw).Status, 200);
		CHECK_EQ(Phone.LogIn(At({}, "localhost")).Status, 200);
		Phone.Origin = "https://localhost";
		CHECK_EQ(Phone.LogIn(At({}, "localhost")).Status, 200);
		for (const char* Origin : {"http://localhost.evil.example", "http://localhost:87x", "http://evil.example", ""})
		{
			Phone.Origin = Origin;
			CHECK_EQ(Phone.LogIn(At({}, "localhost")).Status, 401);
		}
		// With encryption it has an address of its own, and then another port is another server here as well.
		const Server::FHeaders Encrypted{{"Host-Name", "localhost"}, {"Page-Address", "https://localhost:8443"}};
		Phone.Origin = "https://localhost:9999";
		CHECK_EQ(Phone.LogIn(Encrypted).Status, 401);
		Phone.Origin = "https://localhost:8443";
		CHECK_EQ(Phone.LogIn(Encrypted).Status, 200);
		// Under any other name a page has to be encrypted: there is none that is right.
		Server::FHeaders Open = LogIn("sal", SalPw);
		Open.emplace_back("Host-Name", Site);
		Open.emplace_back("Page-Address", "");
		const FDevice Tablet;
		for (const char* Origin : {"", "http://localhost", "https://localhost", "http://erp.example.com"})
		{
			FJsonDoc Body = Tablet.Answer(Ask(Open, "/begin", {{"password", SalPw}}).Body.value("challenge", std::string()), true, Origin);
			Body["name"] = "Tablet";
			CHECK_EQ(Ask(Open, "", Body).Status, 422);
		}
	});

	Run("passkeys: what is kept, how many, and which kinds", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw)), Nia = At(LogIn("nia", NiaPw));
		FDevice Edwards(EVP_PKEY_Q_keygen(nullptr, nullptr, "ED25519")), Rsa(EVP_RSA_gen(2048)), Short(EVP_RSA_gen(1024)), Curve(EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-384")), Phone;
		for (const FDevice* Good : {&Edwards, &Rsa, &Phone})
		{
			CHECK(Good->Make(Sal, SalPw).Status == 200 && Good->LogIn().Status == 200);
		}
		CHECK(Short.Make(Sal, SalPw).Status == 422 && Curve.Make(Sal, SalPw).Status == 422);
		const auto Keeping = [&](const FDevice& Device, const char* Part, const FJsonDoc& Value)
		{
			FJsonDoc Body = Device.Answer(Ask(Sal, "/begin", {{"password", SalPw}}).Body["challenge"], true);
			Body["name"] = "One";
			Body[Part] = Value;
			return Ask(Sal, "", Body).Status;
		};
		FDevice Next;
		CHECK_EQ(Keeping(Next, "public_key", InUrl("no key")), 422);
		CHECK_EQ(Keeping(Next, "public_key", ""), 422);
		CHECK_EQ(Keeping(Next, "name", ""), 422);
		CHECK_EQ(Keeping(Next, "authenticator_data", InUrl(Next.Says(false))), 422); // no new passkey in it
		CHECK_EQ(Keeping(Next, "authenticator_data", InUrl(Next.Says(true).substr(0, 37 + 18 + 31))), 422);
		std::string Unmarked = Next.Says(true);
		Unmarked[32] = 5; // all of one is there, but the device does not say that it made one
		CHECK_EQ(Keeping(Next, "authenticator_data", InUrl(Unmarked)), 422);
		CHECK_EQ(Keeping(Next, "authenticator_data", InUrl(Next.Says(true).substr(0, 37 + 17))), 422);
		Next.Marks = 1;
		CHECK_EQ(Next.Make(Sal, SalPw).Status, 422);
		CHECK(Has(Phone.Make(Nia, NiaPw).Error(), "take one away first")); // somebody's already
		CHECK_EQ(AskAs(Sal, "GET", "/api/session/passkeys").Body.size(), size_t(3));
		for (size_t Count = 3; Count < Core::Auth::Passkeys::MostPasskeys; ++Count)
		{
			CHECK_EQ(FDevice().Make(Sal, SalPw).Status, 200);
		}
		CHECK_EQ(FDevice().Make(Sal, SalPw).Status, 422);
		// Only administrators see the table, neither half of a key among it, and nobody writes to it.
		const FRemote Rows = On(LogIn("admin", AdminPw), "res.users.passkey", "search_read");
		CHECK(Rows.Status == 200 && !Has(Rows.Body.dump(), "public_key") && !Has(Rows.Body.dump(), "credential_id"));
		CHECK_EQ(On(Sal, "res.users.passkey", "search_read").Status, 404);
		CHECK_EQ(On(LogIn("admin", AdminPw), "res.users.passkey", "unlink", {{"ids", {Rows.Body["records"][0]["id"]}}}).Status, 403);
	});

	Run("passkeys: a copy of a key that counts is found out", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw));
		FDevice Phone;
		Phone.Uses = 7;
		CHECK_EQ(Phone.Make(Sal, SalPw).Status, 200);
		const auto Uses = [&](uint32_t Count)
		{
			Phone.Uses = Count;
			return Phone.LogIn().Status;
		};
		CHECK_EQ(Uses(7), 401);
		CHECK_EQ(Uses(0x01020304), 200);
		CHECK_EQ(Uses(0x01020303), 401);
		CHECK_EQ(Uses(0), 401);
		CHECK_EQ(Uses(0xFFFFFFFE), 200); // it may count past half of what four bytes hold
	});

	Run("passkeys: they open to nobody who may not log in, and not past a password that was given", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw));
		FDevice Phone;
		CHECK_EQ(Phone.Make(Sal, SalPw).Status, 200);
		CHECK(Core::Auth::GivePassword({World.Eva, TokenOf(LogIn("eva", EvaPw))}, EvaPw, World.Sal, "given to sal").Result == Core::Auth::EResult::Ok);
		const FRemote Given = Phone.LogIn();
		CHECK(Given.Status == 403 && CodeOf(Given) == "password_first");
		std::string Why;
		CHECK(Core::Auth::SetPassword("sal", "another horse", Why));
		CHECK_EQ(Phone.LogIn().Status, 200);
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"active", false}}));
			Env.Commit();
		});
		CHECK_EQ(CodeOf(Phone.LogIn()), std::string("wrong_passkey"));
	});

	Run("passkeys: one is the second step itself, where the settings ask for one", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw));
		FDevice Phone;
		CHECK_EQ(Phone.Make(Sal, SalPw).Status, 200);
		AsSystem([&](FEnv& Env)
		{
			SaveSettings(Env["res.config.settings"], Env.Vals({{"two_factor_for", "everyone"}}));
			Env.Commit();
		});
		CHECK_EQ(CodeOf(AskAs(Sal, "GET", "/api")), std::string("two_factor_required")); // in with the password
		const std::string Question = Ask(At({}), "/question", FJsonDoc::object()).Body["challenge"];
		const Server::FReply Reply = Server::Handle("POST", "/api/session/passkeys/login", Phone.Answer(Question, false).dump(), At({}));
		CHECK_EQ(FJsonDoc::parse(Reply.Body)["must_set_up_two_factor"], false);
		const Server::FHeaders In = With(CookieSet(Reply, "session_id"));
		CHECK(AskAs(In, "GET", "/api").Status == 200 && AskAs(In, "GET", "/api/session").Body["must_set_up_two_factor"] == false);
		// Changing the password in it starts it anew, and it was still opened by the passkey.
		const Server::FHeaders Anew = With(CookieSet(Server::Handle("POST", "/api/session/password", FJsonDoc{{"old", SalPw}, {"new", "another good one"}}.dump(), In), "session_id"));
		CHECK_EQ(AskAs(Anew, "GET", "/api").Status, 200);
	});

	Run("passkeys: one is taken away by its owner or whoever manages users, with their password", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw)), Nia = At(LogIn("nia", NiaPw)), Eva = At(LogIn("eva", EvaPw));
		FDevice Phone, Laptop;
		CHECK_EQ(Phone.Make(Sal, SalPw).Status, 200);
		const FJsonDoc Both = Laptop.Make(Sal, SalPw, "Laptop").Body;
		const st_id First = Both[0]["id"].get<st_id>(), Second = Both[1]["id"].get<st_id>();
		const auto Remove = [](const Server::FHeaders& Who, const char* Password, st_id Id)
		{ return Ask(Who, "/remove", {{"password", Password}, {"id", Id}}); };
		CHECK_EQ(CodeOf(Remove(Sal, "a guess", First)), std::string("wrong_password"));
		CHECK_EQ(Ask(Sal, "/remove", {{"password", SalPw}}).Status, 422);
		CHECK_EQ(Remove(Eva, EvaPw, 999999).Status, 404);
		const FRemote Strangers = Remove(Nia, NiaPw, First), None = Remove(Nia, NiaPw, 999999);
		CHECK(Strangers.Status == 404 && None.Status == 404 && Strangers.Error() == None.Error());
		CHECK_EQ(Phone.LogIn().Status, 200);
		CHECK_EQ(Remove(Sal, SalPw, First).Status, 200);
		CHECK(Phone.LogIn().Status == 401 && Laptop.LogIn().Status == 200);
		CHECK(Ask(Nia, "/of", {{"id", World.Sal}}).Status == 403 && Ask(Eva, "/of", {{"id", World.Sal}}).Body[0]["name"] == "Laptop");
		CHECK(Remove(Eva, EvaPw, Second).Status == 200 && Laptop.LogIn().Status == 401);
		const FRemote Seen = AskAs(Sal, "GET", "/api/session/twofactor");
		CHECK(Seen.Body["lately"][0]["what"] == "passkey_removed" && Seen.Body["lately"][0]["by"] == "eva" && Seen.Body["lately"][1]["own"] == true);
	});

	Run("passkeys: taking one away ends the logins it opened, and no others", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw));
		FDevice Phone, Laptop;
		CHECK_EQ(Phone.Make(Sal, SalPw).Status, 200);
		const FJsonDoc Both = Laptop.Make(Sal, SalPw, "Laptop").Body;
		const auto Enter = [](const FDevice& Device)
		{
			const std::string Question = Ask(At({}), "/question", FJsonDoc::object()).Body["challenge"];
			const Server::FReply Reply = Server::Handle("POST", "/api/session/passkeys/login", Device.Answer(Question, false).dump(), At({}));
			return At(With(CookieSet(Reply, "session_id")));
		};
		const Server::FHeaders Stolen = Enter(Phone), StolenToo = Enter(Phone), Here = Enter(Phone), ByLaptop = Enter(Laptop);
		const auto Devices = []
		{
			const Host::FEnvPtr Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			return Base::SearchCount(Env["res.users.session"], FDomain{{"kind", ST_EQ, "device"}});
		};
		const int64_t Before = Devices();
		CHECK_EQ(Ask(Here, "/remove", {{"password", SalPw}, {"id", Both[0]["id"]}}).Status, 200); // the one at work goes on
		CHECK(AskAs(Stolen, "GET", "/api").Status == 401 && AskAs(StolenToo, "GET", "/api").Status == 401);
		CHECK(AskAs(Here, "GET", "/api").Status == 200 && AskAs(ByLaptop, "GET", "/api").Status == 200 && AskAs(Sal, "GET", "/api").Status == 200);
		CHECK_EQ(Devices(), Before - 2);
		AsSystem([&](FEnv& Env)
		{
			SaveSettings(Env["res.config.settings"], Env.Vals({{"two_factor_for", "everyone"}}));
			Env.Commit();
		});
		CHECK(CodeOf(AskAs(Here, "GET", "/api")) == "two_factor_required" && AskAs(ByLaptop, "GET", "/api").Status == 200); // its second step went with the passkey
		CHECK_EQ(Ask(ByLaptop, "/remove", {{"password", SalPw}, {"id", Both[1]["id"]}}).Status, 200);                       // it opened no other login
	});

	Run("passkeys: one lets nobody in who was shut out, or whose passkey was taken away, at that very moment", []
	{
		FLoginWorld World;
		const Server::FHeaders Sal = At(LogIn("sal", SalPw));
		const auto Meanwhile = [&](const std::function<void(FEnv&)>& Change)
		{
			FDevice Phone;
			CHECK_EQ(Phone.Make(Sal, SalPw).Status, 200);
			FRemote Reply;
			std::thread Entering;
			AsSystem([&](FEnv& Env)
			{
				Core::Auth::LockUser(Env, World.Sal);
				Entering = std::thread([&]
				{ Reply = Phone.LogIn(); });
				std::this_thread::sleep_for(std::chrono::milliseconds(300));
				Change(Env);
				Env.Commit();
			});
			Entering.join();
			CHECK_EQ(CodeOf(Reply), std::string("wrong_passkey"));
		};
		Meanwhile([&](FEnv& Env)
		{ Base::Unlink(Base::Search(Env["res.users.passkey"], FDomain{{"user_id", ST_EQ, FValue::Ref(World.Sal)}})); });
		Meanwhile([&](FEnv& Env)
		{ Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"active", false}})); });
	});

	Run("passkeys: none is made in a session that was ended meanwhile", []
	{
		FLoginWorld World;
		const std::string Token = CookieSet(In("sal", SalPw), "session_id");
		FDevice Phone;
		const std::string Question = Ask(At(With(Token)), "/begin", {{"password", SalPw}}).Body["challenge"];
		const auto Bytes = [](const FJsonDoc& Text)
		{
			std::string Out;
			CHECK(Core::Crypto::FromBase64(Text.get<std::string>(), Core::Crypto::EBase64::Url, Out));
			return Out;
		};
		const FJsonDoc Said = Phone.Answer(Question, true);
		const auto Keep = [&]
		{ return Core::Auth::Passkeys::Keep(World.Sal, Token, {Bytes(Said["id"]), Bytes(Said["client_data"]), Bytes(Said["authenticator_data"]), {}}, Bytes(Said["public_key"]), "Planted", {Site, "https://erp.example.com"}); };
		std::string Kept;
		std::thread Keeping;
		AsSystem([&](FEnv& Env) { // the session ends while the passkey is being kept: it waits, and is not made
			Core::Auth::LockUser(Env, World.Sal);
			Keeping = std::thread([&]
			{ Kept = Keep(); });
			std::this_thread::sleep_for(std::chrono::milliseconds(300));
			Base::Unlink(Base::Search(Env["res.users.session"], FDomain{{"user_id", ST_EQ, FValue::Ref(World.Sal)}}));
			Env.Commit();
		});
		Keeping.join();
		CHECK(Has(Kept, "begin again"));
		std::string Why;
		CHECK(Core::Auth::SetPassword("sal", "another horse", Why)); // the request had been let in just before
		CHECK(Has(Keep(), "begin again"));
		CHECK_EQ(Core::Auth::Passkeys::Of(World.Sal).size(), size_t(0));
	});
}

static const FArea GArea("passkeys", {}, []
{ PasskeyTests(); });
