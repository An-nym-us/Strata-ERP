// Strata: two-factor login: the codes a phone makes, the codes written down, and what is kept of both.
#include "login/TwoFactor.h"
#include "Strata/Base.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Values.h"
#include "login/Auth.h"

#include "access/Access.h"
#include "basics/Crypto.h"
#include "basics/OutsideJson.h"
#include "basics/Secrets.h"
#include "login/AuthParts.h"
#include "login/Passwords.h"

#include <json.hpp>

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core::Auth::TwoFactor
{
	namespace
	{
		constexpr int64_t StepSeconds = 30; // how long a phone shows one code

		// The tests' clock; none: the computer's.
		std::function<int64_t()>& TestsClock() noexcept
		{
			static TKeptToTheEnd<std::function<int64_t()>> const Clock;
			return *Clock; // a test's, which takes it back
		}
		int64_t NowMicros() noexcept
		{
			return FDatetimeValue::Now().Micros;
		}

		FRecordset RowOf(const Strata::FEnv& System, st_id Uid)
		{
			return Base::Search(System["res.users.twofactor"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}});
		}

		// A text field's value; empty when it has none.
		std::string TextOf(const FRecordset& Row, const char* Name)
		{
			const FValue Value = Row.IsEmpty() ? FValue() : Row.Get(Name);
			return Value.IsNull() ? std::string() : std::string(Value.AsStr());
		}

		// What a seed is sealed for: one put with another user makes no codes there.
		std::string SeedPurpose(st_id Uid)
		{
			return "two-factor of user " + std::to_string(Uid);
		}

		constexpr TMethod<std::string_view(std::string_view, std::string_view)> SecretSeal{"_seal"}; // ir.secret
		// By the model's method, as an app does, so that the database notes which key it is sealed with.
		std::string SealSeed(const Strata::FEnv& System, st_id Uid, std::string_view Seed)
		{
			return std::string(SecretSeal(System["ir.secret"], SeedPurpose(Uid), Seed));
		}

		// The seed in one of the row's fields, in base32. Empty when there is none, and when this server cannot open it (another
		// key file, or none: the log says so): then no code of the phone is right, and those written down still are. One kept
		// before seeds were sealed is taken as it is.
		std::string SeedIn(const FRecordset& Row, const char* Name, st_id Uid)
		{
			std::string Seed = TextOf(Row, Name);
			if (IsSealed(Seed))
			{
				try
				{
					Seed = OpenSecret(SeedPurpose(Uid), Seed);
				}
				catch (const FError&)
				{
					std::cerr << "strata: the two-factor login of user " << Uid << " was sealed with another key file: their phone's codes count again with the secrets.key it was set up with. Until then their backup codes do, or `strata passwd <login> --two-factor-off`\n";
					Seed.clear();
				}
			}
			return Seed;
		}

		std::vector<std::string> CodesLeft(const FRecordset& Row)
		{
			const std::string Kept = TextOf(Row, "backup_codes");
			return Kept.empty() ? std::vector<std::string>() : ReadOutsideJson(Kept, true).get<std::vector<std::string>>();
		}

		std::string AsKept(const std::vector<std::string>& Hashes)
		{
			return nlohmann::json(Hashes).dump();
		}

		// A code as it was meant: people type it in groups, and with either size of letters.
		std::string Plain(std::string_view Typed)
		{
			std::string Out;
			std::ranges::copy_if(Typed, std::back_inserter(Out), [](char Letter) noexcept
			{ return Letter != ' ' && Letter != '-'; });
			return Lower(Out);
		}

		// The half minute, this one or the one before or after it (a phone's clock is never quite
		// right), whose code this is; 0 when it is none of theirs.
		int64_t StepOfCode(const std::string& Secret, const std::string& Code)
		{
			const std::string Bytes = Crypto::FromBase32(Secret);
			if (Bytes.empty())
			{ // everybody could work out the codes of no seed at all
				return 0;
			}
			const int64_t Now = NowSeconds() / StepSeconds;
			int64_t Found = 0;
			for (const int64_t Beside : {-1, 0, 1})
			{
				const int64_t Step = Now + Beside;
				Found = Crypto::SameSecret(Crypto::TimeCode(Bytes, Step), Code) ? Step : Found;
			}
			return Found;
		}

		// How long after the last wrong code the next one is looked at, in seconds.
		int64_t WaitAfter(int64_t Wrong) noexcept
		{
			if (Wrong < FreeTries)
			{
				return 0;
			}
			const auto Doublings = NumberCutTo<uint32_t>(std::min<int64_t>(Wrong, FreeTries + 10) - FreeTries);
			return std::min<int64_t>(NumberCutTo<int64_t>(uint64_t{60} << Doublings), 3600);
		}

		// Ten new codes for a user: their hashes go into `Vals`, themselves into what is returned.
		std::vector<std::string> MakeCodes(FVals& Values)
		{
			std::vector<std::string> Codes;
			std::vector<std::string> Hashes;
			for (size_t Count = 0; Count < BackupCodes; ++Count)
			{
				std::string Code = MadeUpPassword();
				Hashes.push_back(Crypto::Sha256Hex(Code));
				for (const size_t At : {size_t{12}, size_t{8}, size_t{4}}) // written in fours, easier to copy
				{
					Code.insert(At, "-");
				}
				Codes.push_back(Code);
			}
			Values.Set("backup_codes", FValue(AsKept(Hashes)));
			return Codes;
		}

		// A code that was right: noted with the row, and no longer good. False when it is not right.
		bool TakeCode(const Strata::FEnv& System, const FRecordset& Row, st_id Uid, const std::string& Code)
		{
			FVals Values = System.Vals({{"wrong_codes", int64_t{0}}});
			const std::string Seed = SeedIn(Row, "secret", Uid);
			const int64_t Step = StepOfCode(Seed, Code);
			if (Step > Row.Get("last_step").AsInt())
			{
				Values.Set("last_step", FValue(Step));
				return Base::Write(Row, Values);
			}
			std::vector<std::string> Left = CodesLeft(Row);
			if (std::erase(Left, Crypto::Sha256Hex(Code)) == 0U)
			{
				return false;
			}
			Values.Set("backup_codes", FValue(AsKept(Left)));
			Note(System, Uid, "code_used", Uid);
			return Base::Write(Row, Values);
		}
	} // namespace

	// Should somebody set it up or off at that very moment, the write is refused as a clash, and the next start does the rest.
	void SealOldSeeds()
	{
		FSystem const SystemLogin;
		const FRecordset Rows = Base::Search(SystemLogin.Env["res.users.twofactor"], FDomain{});
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset Row = Rows[Index];
			const st_id Uid = Row.Related("user_id").Id();
			LockUser(SystemLogin.Env, Uid);
			for (const char* Name : {"secret", "waiting_secret"})
			{
				if (const std::string Kept = TextOf(Row, Name); !Kept.empty() && !IsSealed(Kept))
				{
					Base::Write(Row, SystemLogin.Env.Vals({{Name, SealSeed(SystemLogin.Env, Uid, Kept)}}));
				}
			}
			SystemLogin.Env.Commit(); // one at a time: nobody who logs in waits for all of them
		}
	}

	bool IsOn(const Strata::FEnv& System, st_id Uid)
	{
		return !TextOf(RowOf(System, Uid), "secret").empty();
	}

	namespace
	{
		// Whether the settings ask it of this user.
		bool IsRequired(const Strata::FEnv& System, st_id Uid)
		{
			const std::string Of(System.Setting("two_factor_for").AsStr());
			// Administrators: whoever can change who may do what, by the role Access Rights (Settings has it too) or by one of the
			// owner's own. They can give themselves, or anybody, anything.
			return Of == "everyone" || (Of == "administrators" && PlanOfUser(System, Uid)->bDecidesAccess);
		}
	} // namespace

	bool MustSetUp(const Strata::FEnv& System, st_id Uid)
	{
		return IsRequired(System, Uid) && !IsOn(System, Uid);
	}

	EResult Check(const Strata::FEnv& System, st_id Uid, std::string_view Code, bool bKnownBrowser)
	{
		// A code is taken once because the caller kept the user (LockUser) first, on every store and server
		const FRecordset Row = RowOf(System, Uid);
		if (TextOf(Row, "secret").empty())
		{
			return EResult::Ok;
		}
		const std::string Typed = Plain(Code);
		if (Typed.empty())
		{
			return EResult::CodeNeeded;
		}
		const int64_t Wrong = Row.Get("wrong_codes").AsInt();
		const int64_t Now = NowMicros();
		// review: a known browser never waits: what else bounds its tries at the code, on all servers together, and how one becomes known
		if (!bKnownBrowser && Now - Row.Get("wrong_at").AsDatetime().Micros < WaitAfter(Wrong) * Second) // untested (< as <=): to the microsecond
		{
			return EResult::CodeLocked;
		}
		const bool bRight = TakeCode(System, Row, Uid, Typed);
		if (!bRight)
		{
			Base::Write(Row, System.Vals({{"wrong_codes", Wrong + 1}, {"wrong_at", FValue(FDatetimeValue{Now})}}));
			if (Wrong == FreeTries - 1)
			{ // somebody knows the password: the person is to see it
				Note(System, Uid, "codes_wrong", 0);
			}
		}
		return bRight ? EResult::Ok : EResult::CodeWrong;
	}

	FState StateOf(st_id Uid)
	{
		FSystem const SystemLogin;
		const FRecordset Row = RowOf(SystemLogin.Env, Uid);
		FState Out;
		Out.bOn = !TextOf(Row, "secret").empty();
		Out.bRequired = IsRequired(SystemLogin.Env, Uid);
		Out.CodesLeft = CodesLeft(Row).size();
		const FRecordset Lately = Base::Search(SystemLogin.Env["res.users.history"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}.Limit(20));
		for (uint32_t Index = 0; Index < Lately.Num(); ++Index)
		{
			const FRecordset By = Lately[Index].Related("by_id");
			Out.Lately.push_back({.What = TextOf(Lately[Index], "what"), .By = By.IsEmpty() ? 0 : By.Id(), .When = Lately[Index].Get("create_date").AsDatetime().Micros});
		}
		return Out;
	}

	int64_t NowSeconds()
	{
		return TestsClock() ? TestsClock()() : NowMicros() / Second;
	}

	void SetClock(std::function<int64_t()> Seconds) noexcept
	{
		TestsClock() = std::move(Seconds);
	}

	FSetUp Begin(const FAsker& By, std::string_view Password)
	{
		FSetUp Out;
		Out.Result = WithOwnPassword(By, Password, [&](Strata::FEnv& System, const FRecordset&)
		{
			Out.Secret = Crypto::ToBase32(Crypto::RandomBytes(20)); // as long as RFC 4226 asks for
			const FRecordset Row = RowOf(System, By.Uid);
			const FVals Values = System.Vals({{"user_id", FValue::Ref(By.Uid)}, {"waiting_secret", SealSeed(System, By.Uid, Out.Secret)}, {"waiting_since", FValue(FDatetimeValue::Now())}, {"waiting_wrong", int64_t{0}}});
			if (Row.IsEmpty())
			{
				Base::Create(Row, Values);
			}
			else
			{
				Base::Write(Row, Values);
			}
			System.Commit();
		});
		return Out;
	}

	FSetUp Confirm(st_id Uid, std::string_view Token, std::string_view Code)
	{
		FSetUp Out;
		FSystem const SystemLogin;
		const bool bLoggedIn = IsStillLoggedIn(SystemLogin.Env, Uid, Token); // the user kept from here on (LockUser)
		const FRecordset Row = RowOf(SystemLogin.Env, Uid);
		const std::string Secret = SeedIn(Row, "waiting_secret", Uid);
		// untested (> as >=): to the microsecond
		if (!bLoggedIn || Secret.empty() || NowMicros() - Row.Get("waiting_since").AsDatetime().Micros > SetUpSeconds * Second)
		{
			Out.Result = EResult::BeginAgain;
			return Out;
		}
		const int64_t Step = StepOfCode(Secret, Plain(Code));
		if (Step == 0)
		{
			const int64_t Before = Row.Get("waiting_wrong").AsInt();
			Base::Write(Row, SystemLogin.Env.Vals({{"waiting_wrong", Before + 1}, {"waiting_secret", Before < FreeTries - 1 ? Row.Get("waiting_secret") : FValue()}}));
			SystemLogin.Env.Commit();
			Out.Result = EResult::CodeWrong;
			return Out;
		}
		FVals Values = SystemLogin.Env.Vals({{"secret", SealSeed(SystemLogin.Env, Uid, Secret)}, {"waiting_secret", FValue()}, {"last_step", Step}, {"wrong_codes", int64_t{0}}});
		Out.Codes = MakeCodes(Values);
		Base::Write(Row, Values);
		Note(SystemLogin.Env, Uid, "two_factor_on", Uid);
		// Whoever logged in with the password alone is out, and no browser is let off the code from before.
		const FRecordset Rows = SystemLogin.Env["res.users.session"];
		Base::Unlink(Base::Search(Rows, FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}, {.Field = "token_hash", .OperatorCode = ST_NE, .Value = Crypto::Sha256Hex(Token)}}));
		SystemLogin.Env.Commit();
		Out.Result = EResult::Ok;
		return Out;
	}

	FSetUp NewCodes(const FAsker& By, std::string_view Password)
	{
		FSetUp Out;
		Out.Result = WithOwnPassword(By, Password, [&](Strata::FEnv& System, const FRecordset&) { // the user kept by WithOwnPassword (LockUser)
			if (IsOn(System, By.Uid))
			{
				FVals Values = System.Vals();
				Out.Codes = MakeCodes(Values);
				Base::Write(RowOf(System, By.Uid), Values);
				Note(System, By.Uid, "codes_made", By.Uid);
				System.Commit();
			}
		});
		return Out;
	}

	namespace
	{
		// Forgets a user's secret and codes, and writes down who did it. False when there was nothing to switch off.
		bool Forget(const Strata::FEnv& System, st_id Uid, st_id ByUid)
		{
			LockUser(System, Uid);
			if (!IsOn(System, Uid))
			{
				return false;
			}
			Base::Unlink(RowOf(System, Uid));
			Note(System, Uid, "two_factor_off", ByUid);
			System.Commit();
			return true;
		}
	} // namespace

	EResult TurnOff(const FAsker& By, std::string_view Password, st_id Uid)
	{
		bool bMay = false;
		const EResult Result = WithOwnPassword({.Uid = By.Uid, .Token = By.Token, .bAsManager = Uid != By.Uid, .About = Uid}, Password, [&](Strata::FEnv& System, const FRecordset&)
		{
			bMay = MayTakeFrom(System, By.Uid, Uid, true);
			if (bMay)
			{
				Forget(System, Uid, By.Uid);
			}
		});
		return Result == EResult::Ok && !bMay ? EResult::Refused : Result;
	}

	bool TurnOffAtConsole(std::string_view Login)
	{
		FSystem const SystemLogin;
		const FRecordset User = UserByLogin(SystemLogin.Env, Login);
		return Forget(SystemLogin.Env, User.Id(), 0);
	}
} // namespace Strata::Core::Auth::TwoFactor
