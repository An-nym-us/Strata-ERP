// Strata: two-factor login: the codes a phone makes, the codes written down, and what is kept of both.
#include "login/TwoFactor.h"
#include "access/Access.h"

#include "basics/Crypto.h"
#include "login/AuthParts.h"
#include "login/Passwords.h"

#include <json.hpp>

#include <Strata/BaseModels.h>

#include <algorithm>

namespace Strata::Core::Auth::TwoFactor
{
	namespace
	{
		constexpr int64_t StepSeconds = 30; // how long a phone shows one code

		std::function<int64_t()> GSeconds; // the tests' clock; empty: the computer's
		int64_t NowMicros()
		{
			return FDatetimeValue::Now().Micros;
		}

		FRecordset RowOf(const Strata::FEnv& System, st_id Uid)
		{
			return Base::Search(System["res.users.twofactor"], FDomain{{"user_id", ST_EQ, FValue::Ref(Uid)}});
		}

		// A text field's value; empty when it has none.
		std::string TextOf(const FRecordset& Row, const char* Name)
		{
			const FValue Value = Row.IsEmpty() ? FValue() : Row.Get(Name);
			return Value.IsNull() ? std::string() : std::string(Value.AsStr());
		}

		std::vector<std::string> CodesLeft(const FRecordset& Row)
		{
			const std::string Kept = TextOf(Row, "backup_codes");
			// not fuzzed: the codes the server made itself
			return Kept.empty() ? std::vector<std::string>() : nlohmann::json::parse(Kept).get<std::vector<std::string>>();
		}

		std::string AsKept(const std::vector<std::string>& Hashes)
		{
			return nlohmann::json(Hashes).dump();
		}

		// A code as it was meant: people type it in groups, and with either size of letters.
		std::string Plain(std::string_view Typed)
		{
			std::string Out;
			std::copy_if(Typed.begin(), Typed.end(), std::back_inserter(Out), [](char Letter)
			{ return Letter != ' ' && Letter != '-'; });
			return Lower(Out);
		}

		// The half minute, this one or the one before or after it (a phone's clock is never quite
		// right), whose code this is; 0 when it is none of theirs.
		int64_t StepOfCode(const std::string& Secret, const std::string& Code)
		{
			const std::string Bytes = Crypto::FromBase32(Secret);
			const int64_t Now = NowSeconds() / StepSeconds;
			int64_t Found = 0;
			for (int64_t Step = Now - 1; Step <= Now + 1; ++Step)
			{
				Found = Crypto::SameSecret(Crypto::TimeCode(Bytes, Step), Code) ? Step : Found;
			}
			return Found;
		}

		// How long after the last wrong code the next one is looked at, in seconds.
		int64_t WaitAfter(int64_t Wrong)
		{
			return Wrong < FreeTries ? 0 : std::min<int64_t>(int64_t(60) << std::min<int64_t>(Wrong - FreeTries, 10), 3600);
		}

		// Ten new codes for a user: their hashes go into `Vals`, themselves into what is returned.
		std::vector<std::string> MakeCodes(FVals& Values)
		{
			std::vector<std::string> Codes, Hashes;
			for (size_t Count = 0; Count < BackupCodes; ++Count)
			{
				std::string Code = MadeUpPassword();
				Hashes.push_back(Crypto::Sha256Hex(Code));
				for (const size_t At : {size_t(12), size_t(8), size_t(4)}) // written in fours, easier to copy
				{
					Code.insert(At, "-");
				}
				Codes.push_back(Code);
			}
			Values.Set("backup_codes", FValue(AsKept(Hashes)));
			return Codes;
		}

		// A code that was right: noted with the row, and no longer good. False when it is not right.
		bool TakeCode(Strata::FEnv& System, const FRecordset& Row, st_id Uid, const std::string& Code)
		{
			FVals Values = System.Vals({{"wrong_codes", int64_t(0)}});
			const int64_t Step = StepOfCode(TextOf(Row, "secret"), Code);
			if (Step > Row.Get("last_step").AsInt())
			{
				Values.Set("last_step", FValue(Step));
				return Base::Write(Row, Values);
			}
			std::vector<std::string> Left = CodesLeft(Row);
			if (!std::erase(Left, Crypto::Sha256Hex(Code)))
			{
				return false;
			}
			Values.Set("backup_codes", FValue(AsKept(Left)));
			Note(System, Uid, "code_used", Uid);
			return Base::Write(Row, Values);
		}
	} // namespace

	bool IsOn(const Strata::FEnv& System, st_id Uid)
	{
		return !TextOf(RowOf(System, Uid), "secret").empty();
	}

	// Whether the settings ask it of this user.
	static bool IsRequired(const Strata::FEnv& System, st_id Uid)
	{
		const std::string Of(System.Setting("two_factor_for").AsStr());
		// Administrators: whoever can change who may do what, by the role Access Rights (Settings has it too) or by one of the
		// owner's own. They can give themselves, or anybody, anything.
		return Of == "everyone" || (Of == "administrators" && PlanOfUser(System, Uid)->bDecidesAccess);
	}

	bool MustSetUp(const Strata::FEnv& System, st_id Uid)
	{
		return IsRequired(System, Uid) && !IsOn(System, Uid);
	}

	EResult Check(Strata::FEnv& System, st_id Uid, std::string_view Code, bool bKnownBrowser)
	{
		// review: a code is taken once because the caller kept the user (LockUser) first, on every store and server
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
		const int64_t Wrong = Row.Get("wrong_codes").AsInt(), Now = NowMicros();
		if (!bKnownBrowser && Now - Row.Get("wrong_at").AsDatetime().Micros < WaitAfter(Wrong) * Second) // untested (< as <=): to the microsecond
		{
			return EResult::CodeLocked;
		}
		const bool bRight = TakeCode(System, Row, Uid, Typed);
		if (!bRight)
		{
			Base::Write(Row, System.Vals({{"wrong_codes", Wrong + 1}, {"wrong_at", FValue(FDatetimeValue{Now})}}));
			if (Wrong + 1 == FreeTries)
			{ // somebody knows the password: the person is to see it
				Note(System, Uid, "codes_wrong", 0);
			}
		}
		return bRight ? EResult::Ok : EResult::CodeWrong;
	}

	FState StateOf(st_id Uid)
	{
		FSystem SystemLogin;
		const FRecordset Row = RowOf(SystemLogin.Env, Uid);
		FState Out;
		Out.bOn = !TextOf(Row, "secret").empty();
		Out.bRequired = IsRequired(SystemLogin.Env, Uid);
		Out.CodesLeft = CodesLeft(Row).size();
		const FRecordset Lately = Base::Search(SystemLogin.Env["res.users.history"], FDomain{{"user_id", ST_EQ, FValue::Ref(Uid)}}.Limit(20));
		for (uint32_t Index = 0; Index < Lately.Num(); ++Index)
		{
			const FRecordset By = Lately[Index].Related("by_id");
			Out.Lately.push_back({TextOf(Lately[Index], "what"), By.IsEmpty() ? 0 : By.Id(), Lately[Index].Get("create_date").AsDatetime().Micros});
		}
		return Out;
	}

	int64_t NowSeconds()
	{
		return GSeconds ? GSeconds() : NowMicros() / Second;
	}

	void SetClock(std::function<int64_t()> Seconds)
	{
		GSeconds = std::move(Seconds);
	}

	FSetUp Begin(const FAsker& By, std::string_view Password)
	{
		FSetUp Out;
		Out.Result = WithOwnPassword(By, Password, [&](Strata::FEnv& System, const FRecordset&)
		{
			Out.Secret = Crypto::ToBase32(Crypto::RandomBytes(20)); // as long as RFC 4226 asks for
			const FRecordset Row = RowOf(System, By.Uid);
			const FVals Values = System.Vals({{"user_id", FValue::Ref(By.Uid)}, {"waiting_secret", Out.Secret}, {"waiting_since", FValue(FDatetimeValue::Now())}, {"waiting_wrong", int64_t(0)}});
			Row.IsEmpty() ? void(Base::Create(Row, Values)) : void(Base::Write(Row, Values));
			System.Commit();
		});
		return Out;
	}

	FSetUp Confirm(st_id Uid, std::string_view Token, std::string_view Code)
	{
		FSetUp Out;
		FSystem SystemLogin;
		const bool bLoggedIn = IsStillLoggedIn(SystemLogin.Env, Uid, Token); // the user kept from here on (LockUser)
		const FRecordset Row = RowOf(SystemLogin.Env, Uid);
		const std::string Secret = TextOf(Row, "waiting_secret");
		// untested (> as >=): to the microsecond
		if (!bLoggedIn || Secret.empty() || NowMicros() - Row.Get("waiting_since").AsDatetime().Micros > SetUpSeconds * Second)
		{
			Out.Result = EResult::BeginAgain;
			return Out;
		}
		const int64_t Step = StepOfCode(Secret, Plain(Code));
		if (!Step)
		{
			const int64_t Wrong = Row.Get("waiting_wrong").AsInt() + 1;
			Base::Write(Row, SystemLogin.Env.Vals({{"waiting_wrong", Wrong}, {"waiting_secret", Wrong < FreeTries ? FValue(Secret) : FValue()}}));
			SystemLogin.Env.Commit();
			Out.Result = EResult::CodeWrong;
			return Out;
		}
		FVals Values = SystemLogin.Env.Vals({{"secret", Secret}, {"waiting_secret", FValue()}, {"last_step", Step}, {"wrong_codes", int64_t(0)}});
		Out.Codes = MakeCodes(Values);
		Base::Write(Row, Values);
		Note(SystemLogin.Env, Uid, "two_factor_on", Uid);
		// Whoever logged in with the password alone is out, and no browser is let off the code from before.
		const FRecordset Rows = SystemLogin.Env["res.users.session"];
		Base::Unlink(Base::Search(Rows, FDomain{{"user_id", ST_EQ, FValue::Ref(Uid)}, {"token_hash", ST_NE, Crypto::Sha256Hex(Token)}}));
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

	// Forgets a user's secret and codes, and writes down who did it. False when there was nothing to switch off.
	static bool Forget(Strata::FEnv& System, st_id Uid, st_id ByUid)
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

	EResult TurnOff(const FAsker& By, std::string_view Password, st_id Uid)
	{
		return WithOwnPassword({By.Uid, By.Token, Uid != By.Uid, Uid}, Password, [&](Strata::FEnv& System, const FRecordset&)
		{ Forget(System, Uid, By.Uid); });
	}

	bool TurnOffAtConsole(std::string_view Login)
	{
		FSystem SystemLogin;
		const FRecordset User = UserByLogin(SystemLogin.Env, Login);
		return Forget(SystemLogin.Env, User.Id(), 0);
	}
} // namespace Strata::Core::Auth::TwoFactor
