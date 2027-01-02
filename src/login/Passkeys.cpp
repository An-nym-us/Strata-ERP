// Strata: passkeys: the questions browsers sign, and the check of what they answer (WebAuthn, level 2).
#include "login/Passkeys.h"
#include "Strata/Base.h"
#include "login/Auth.h"
#include "records/Environment.h"

#include "basics/Crypto.h"
#include "login/AuthParts.h"
#include "login/TwoFactor.h"

#include <json.hpp>

#include <Strata/BaseModels.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core::Auth::Passkeys
{
	namespace
	{
		constexpr const char* ToLogIn = "log in";

		std::string ToMake(st_id Uid)
		{
			return "make for " + std::to_string(Uid);
		}

		std::string InUrl(std::string_view Bytes)
		{
			return Crypto::ToBase64(Bytes, Crypto::EBase64::Url);
		}

		// The questions of this database, whichever of its servers asked them. They are sealed with the database's own
		// secret and with what tells the database apart, so that a copy of it does not take them.
		class FQuestions
		{
		public:
			explicit FQuestions(const Strata::FEnv& Within)
				: System(Within)
				  // access: the seal of the questions is host code's alone; no model reaches it
				  ,
				  Key(Core::Owner(Within.Raw())->Store().KeptSecret("passkey questions")), Database(Core::Owner(Within.Raw())->Store().Fingerprint())
			{
			}
			FQuestions(const FQuestions&) = delete;
			FQuestions& operator=(const FQuestions&) = delete;
			FQuestions(FQuestions&&) = delete;
			FQuestions& operator=(FQuestions&&) = delete;
			~FQuestions() = default;

			// A question is a random token, the second it is over, and the seal of both with what it is for.
			[[nodiscard]] std::string Ask(std::string_view For) const
			{
				const std::string Question = Crypto::NewToken() + "." + std::to_string(TwoFactor::NowSeconds() + AskedSeconds);
				return Question + "." + SealOf(Question, For);
			}

			// The second a question of ours is over; 0 when it is not ours, or was made for something else.
			[[nodiscard]] int64_t EndOf(std::string_view Question, std::string_view For) const
			{
				const size_t Seal = Question.rfind('.');
				if (!Crypto::SameSecret(Question.substr(Seal + 1), SealOf(Question.substr(0, Seal), For)))
				{
					return 0;
				}
				return std::stoll(std::string(Question.substr(Question.find('.') + 1))); // sealed, so written by Ask()
			}

			// Takes an answered question out of use, in this transaction. False when it was answered before or is over.
			// Asked with the user locked: the same answer given to two servers at once is taken by one of them.
			[[nodiscard]] bool UseUp(const std::string& Question, int64_t End) const
			{
				const int64_t Now = TwoFactor::NowSeconds();
				// untested (>= as >): to the second
				if (End < Now)
				{
					return false;
				}
				const FRecordset Answered = System["res.users.passkey.answered"];
				// untested (always so): one that is over is refused whether or not it is remembered
				Base::Unlink(Base::Search(Answered, FDomain{{.Field = "ends", .OperatorCode = ST_LT, .Value = Now}}));
				if (Base::SearchCount(Answered, FDomain{{.Field = "question", .OperatorCode = ST_EQ, .Value = Question}}) > 0)
				{
					return false;
				}
				Base::Create(Answered, System.Vals({{"question", Question}, {"ends", End}}));
				return true;
			}

		private:
			// What shows that a question is this database's.
			[[nodiscard]] std::string SealOf(std::string_view Question, std::string_view For) const
			{
				return Crypto::Sealed(Key, std::string(Question) + " " + std::string(For) + " " + Database);
			}

			const Strata::FEnv& System;
			const std::string Key, Database;
		};

		// Whether a page is one of this server's: another port is another server, which could pass on what it was
		// answered. Without encryption only this very computer is answered, and any page of its own counts (the client
		// while it is developed has a port to itself).
		bool IsPageOf(const std::string& Origin, const FSite& Site)
		{
			if (!Site.Page.empty() || Site.Name != "localhost")
			{
				return !Site.Page.empty() && Origin == Site.Page;
			}
			const std::string Page = Origin.starts_with("http://") ? "http://localhost" : "https://localhost";
			return Origin == Page || (Origin.starts_with(Page + ":") && Origin.find_first_not_of("0123456789", Page.size() + 1) == std::string::npos);
		}

		// The question a browser says it answered, when it was asked by a page of `Site` and for `Kind`; else empty.
		std::string QuestionOf(const std::string& ClientData, const char* Kind, const FSite& Site)
		{
			// fuzzed: Session
			const nlohmann::json Said = ReadJson(ClientData, 4);
			const auto Text = [&](const char* Name)
			{ return Said.is_object() && Said.contains(Name) && Said[Name].is_string() ? Said[Name].get<std::string>() : std::string(); };
			std::string Question;
			const bool bOurs = Text("type") == Kind && IsPageOf(Text("origin"), Site) && !(Said.contains("crossOrigin") && Said["crossOrigin"] != false);
			return bOurs && Crypto::FromBase64(Text("challenge"), Crypto::EBase64::Url, Question) ? Question : std::string();
		}

		// What the device says of itself: 32 bytes for the server name, one of marks, four of how often it was used, and
		// for a new passkey 16 of the device's make, two with the length of its id, the id and the key.
		struct FDeviceSays
		{
			bool bSawThePerson = false; // it is for this server, and the device knew the person (not only that somebody touched it)
			int64_t Count = 0;
			std::string NewId{};
		};
		FDeviceSays Read(const std::string& Bytes, std::string_view Host)
		{
			constexpr size_t Fixed = 37;
			constexpr size_t Make = 16;
			constexpr size_t Touched = 1;
			constexpr size_t Known = 4;
			constexpr size_t HasNew = 64;
			FDeviceSays Out;
			if (Bytes.size() < Fixed)
			{
				return Out;
			}
			// The number `Size` bytes say from a place on, the largest first.
			const auto NumberAt = [&Bytes](size_t From, size_t Size)
			{
				size_t Number = 0;
				for (const char Byte : std::string_view(Bytes).substr(From, Size))
				{
					Number = Number << 8U | NumberCutTo<unsigned char>(Byte);
				}
				return Number;
			};
			const size_t Marks = NumberAt(32, 1);
			Out.bSawThePerson = Crypto::Hex(std::string_view(Bytes).substr(0, 32)) == Crypto::Sha256Hex(Host) && (Marks & (Touched | Known)) == (Touched | Known);
			Out.Count = NumberAs<int64_t>(NumberAt(33, 4));
			constexpr size_t IdAt = Fixed + Make + 2;
			// untested (>= as >): of that very length it has no id yet
			if ((Marks & HasNew) != 0 && Bytes.size() >= IdAt)
			{
				const size_t Length = NumberAt(IdAt - 2, 2);
				Out.NewId = Bytes.size() > IdAt + Length ? Bytes.substr(IdAt, Length) : std::string();
			}
			return Out;
		}

		FRecordset RowsOf(const Strata::FEnv& System, st_id Uid)
		{
			return Base::Search(System["res.users.passkey"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}});
		}

		// Whether a passkey's count of its uses goes on from the last one: a copy of the key would be behind.
		// Keys that are kept in step between devices do not count, and say 0.
		constexpr bool GoesOn(int64_t Before, int64_t Now) noexcept
		{
			return Now > Before || Before == 0;
		}
	} // namespace

	std::string AskToLogIn()
	{
		FSystem const SystemLogin;
		return FQuestions(SystemLogin.Env).Ask(ToLogIn);
	}

	FLogin Login(const FAnswer& Answer, const FSite& Site, std::string_view Device)
	{
		FLogin Out;
		FSystem const SystemLogin;
		const FQuestions Questions(SystemLogin.Env);
		const std::string Question = QuestionOf(Answer.ClientData, "webauthn.get", Site);
		const int64_t End = Questions.EndOf(Question, ToLogIn);
		const FDeviceSays Says = Read(Answer.AuthenticatorData, Site.Name);
		// untested (without "!End"): UseUp refuses it as well, after more work
		if ((End == 0) || !Says.bSawThePerson)
		{
			return Out;
		}
		const FRecordset Row = Base::Search(SystemLogin.Env["res.users.passkey"], FDomain{{.Field = "credential_id", .OperatorCode = ST_EQ, .Value = InUrl(Answer.Id)}, {.Field = "host", .OperatorCode = ST_EQ, .Value = Site.Name}});
		std::string PublicKey;
		if (Row.IsEmpty() || !Crypto::FromBase64(Row.Get("public_key").AsStr(), Crypto::EBase64::Url, PublicKey) ||
		    !Crypto::IsSignedBy(PublicKey, Answer.AuthenticatorData + Crypto::Sha256(Answer.ClientData), Answer.Signature))
		{
			return Out;
		}
		// From here on nobody else changes how this user logs in, and what that is now is read anew.
		const FRecordset User = Row.Related("user_id");
		LockUser(SystemLogin.Env, User.Id());
		if (!Questions.UseUp(Question, End))
		{
			return Out;
		}
		FSystem const Now;
		const FRecordset Kept = Now.Env["res.users.passkey"].Browse({Row.Id()}).Exists();
		const FRecordset Person = Now.Env["res.users"].Browse({User.Id()});
		if (Kept.IsEmpty() || !Person.Get("active").AsBool() || !GoesOn(Kept.Get("sign_count").AsInt(), Says.Count))
		{
			return Out;
		}
		if (Person.Get("must_change_password").AsBool())
		{
			Out.Result = EResult::Refused;
			return Out;
		}
		ChangeKeyRows(Row, SystemLogin.Env.Vals({{"sign_count", Says.Count}, {"last_used", FValue(FDatetimeValue::Now())}}));
		LetInByPasskey(SystemLogin.Env, User, Device, Row.Id(), Out);
		Out.Result = EResult::Ok;
		return Out;
	}

	FOffer Offer(const FAsker& By, std::string_view Password)
	{
		FOffer Out;
		Out.Result = WithOwnPassword(By, Password, [&](Strata::FEnv& System, const FRecordset&)
		{
			Out.Question = FQuestions(System).Ask(ToMake(By.Uid));
			const FRecordset Rows = RowsOf(System, By.Uid);
			for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
			{
				Out.Known.emplace_back(Rows[Index].Get("credential_id").AsStr());
			}
		});
		return Out;
	}

	std::string Keep(st_id Uid, std::string_view Token, const FAnswer& Answer, const std::string& PublicKey, std::string_view Name, const FSite& Site)
	{
		FSystem const SystemLogin;
		const FQuestions Questions(SystemLogin.Env);
		const std::string Question = QuestionOf(Answer.ClientData, "webauthn.create", Site);
		const int64_t End = Questions.EndOf(Question, ToMake(Uid));
		const FDeviceSays Says = Read(Answer.AuthenticatorData, Site.Name);
		// untested (without "!End"): UseUp refuses it as well, after more work
		if ((End == 0) || !Says.bSawThePerson || Says.NewId.empty())
		{
			return "this passkey was not made for this server, or too long ago: begin again";
		}
		if (!Crypto::IsSigningKey(PublicKey))
		{
			return "this device makes a kind of passkey that is not known here";
		}
		const std::string Id = InUrl(Says.NewId);
		// Counted with the user locked, so that two made at once are counted one after the other (F19).
		// untested (never so): only two registrations at the same instant tell the order apart
		if (!IsStillLoggedIn(SystemLogin.Env, Uid, Token))
		{
			return "this passkey was not made for this server, or too long ago: begin again";
		}
		if (RowsOf(SystemLogin.Env, Uid).Num() >= MostPasskeys || Base::SearchCount(SystemLogin.Env["res.users.passkey"], FDomain{{.Field = "credential_id", .OperatorCode = ST_EQ, .Value = Id}}) > 0)
		{
			return "you have this passkey already, or " + std::to_string(MostPasskeys) + " others: take one away first";
		}
		if (!Questions.UseUp(Question, End))
		{
			return "this passkey was not made for this server, or too long ago: begin again";
		}
		MakeKeyRow(SystemLogin.Env, "res.users.passkey", SystemLogin.Env.Vals({{"user_id", FValue::Ref(Uid)}, {"name", Name}, {"credential_id", Id}, {"public_key", InUrl(PublicKey)}, {"host", Site.Name}, {"sign_count", Says.Count}}));
		Note(SystemLogin.Env, Uid, "passkey_made", Uid);
		SystemLogin.Env.Commit();
		return {};
	}

	std::vector<FPasskey> Of(st_id Uid)
	{
		FSystem const SystemLogin;
		const FRecordset Rows = RowsOf(SystemLogin.Env, Uid);
		std::vector<FPasskey> Out;
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset One = Rows[Index];
			const FValue Used = One.Get("last_used");
			Out.push_back({.Id = One.Id(), .Name = std::string(One.Get("name").AsStr()), .Host = std::string(One.Get("host").AsStr()), .Made = One.Get("create_date").AsDatetime().Micros, .Used = Used.IsNull() ? 0 : Used.AsDatetime().Micros});
		}
		return Out;
	}

	EResult Remove(const FAsker& By, std::string_view Password, st_id PasskeyId)
	{
		bool bFound = false;
		const auto OwnerOf = [](const FRecordset& One) // always the same: nobody writes it
		{ return One.IsEmpty() ? st_id{0} : One.Related("user_id").Id(); };
		const auto Find = [PasskeyId](const Strata::FEnv& System)
		{ return System["res.users.passkey"].Browse({PasskeyId}).Exists(); };
		const st_id About = OwnerOf(Find(FSystem().Env));
		const EResult Result = WithOwnPassword({.Uid = By.Uid, .Token = By.Token, .bAsManager = By.bAsManager, .About = About}, Password, [&](Strata::FEnv& System, const FRecordset&)
		{
			const FRecordset One = Find(System);
			const st_id Whose = OwnerOf(One);
			bFound = Whose && MayTakeFrom(System, By.Uid, Whose, By.bAsManager);
			if (bFound)
			{
				EndLoginsBy(System, PasskeyId, By.Token);
				Base::Unlink(One);
				Note(System, Whose, "passkey_removed", By.Uid);
				System.Commit();
			}
		});
		return Result == EResult::Ok && !bFound ? EResult::Refused : Result;
	}
} // namespace Strata::Core::Auth::Passkeys
