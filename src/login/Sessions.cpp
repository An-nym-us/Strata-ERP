// Strata: where people are logged in: finding the session behind a request, the list of logins, and ending them.
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "login/Auth.h"
#include "login/Sessions.h"

#include "access/Access.h"
#include "basics/Crypto.h"
#include "basics/OutsideJson.h"
#include "login/AuthParts.h"
#include "login/SessionRows.h"
#include "login/TwoFactor.h"
#include "records/SavedWork.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include <json.hpp>

#include <Strata/BaseModels.h>
#include <algorithm>

namespace Strata::Core::Auth
{
	// ---- the rows ----------------------------------------------------------------------

	int64_t FSessionRows::LifeOf(st_id Uid) const
	{
		const int64_t Days = PlanOfUser(System, Uid)->LoginDays;
		return std::max<int64_t>(1, (Days != 0) ? Days : System.Setting("session_days").AsInt()) * 24 * 3600;
	}

	FAddedRow FSessionRows::Add(FVals Values, int64_t Seconds) const
	{
		FAddedRow Out{.Token = Crypto::NewToken(), .Id = 0};
		const FDatetimeValue At = FDatetimeValue::Now();
		Values.Set("token_hash", FValue(Crypto::Sha256Hex(Out.Token)));
		Values.Set("last_seen", FValue(At));
		Values.Set("expires", FValue(FDatetimeValue{At.Micros + (Seconds * Second)}));
		Out.Id = MakeKeyRow(System, "res.users.session", Values).Id();
		return Out;
	}

	FAddedRow FSessionRows::AddLogin(st_id Uid, const FNewLogin& What) const
	{
		const auto Row = [](st_id Id)
		{ return Id ? FValue::Ref(Id) : FValue(); };
		return Add(System.Vals({{"user_id", FValue::Ref(Uid)}, {"kind", "session"}, {"device_id", Row(What.Device)}, {"passkey_id", Row(What.Passkey)}, {"browser", What.Where.Browser}, {"system", What.Where.System}, {"address", What.Where.Address}}), What.Seconds);
	}

	FAddedRow FSessionRows::AddBrowser(st_id Uid, int64_t TrustedUntil, const FWhere& Where) const
	{
		const FValue Trusted = (TrustedUntil != 0) ? FValue(FDatetimeValue{TrustedUntil}) : FValue();
		return Add(System.Vals({{"user_id", FValue::Ref(Uid)}, {"kind", "device"}, {"trusted_until", Trusted}, {"browser", Where.Browser}, {"system", Where.System}, {"address", Where.Address}}), DeviceSeconds);
	}

	FRecordset FSessionRows::OfToken(std::string_view Token, const char* Kind) const
	{
		return Token.empty() ? System["res.users.session"]
		                     : Base::Search(System["res.users.session"], FDomain{{.Field = "token_hash", .OperatorCode = ST_EQ, .Value = Crypto::Sha256Hex(Token)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = Kind}});
	}

	FRecordset FSessionRows::Login(std::string_view Token) const
	{
		return OfToken(Token, "session");
	}

	FRecordset FSessionRows::Browser(std::string_view Device) const
	{
		return OfToken(Device, "device");
	}

	FRecordset FSessionRows::KeptWhere(const FDomain& Which) const
	{
		st_id Whose = 0;
		{ // untested: over before anybody is waited for, so that no second connection is held for the length of somebody else's work
			const FSystem Before;
			const FRecordset There = Base::Search(Before.Env["res.users.session"], Which);
			Whose = There.IsEmpty() ? 0 : There.Related("user_id").Id();
		}
		if (Whose != 0)
		{
			LockUser(System, Whose);
		}
		return Base::Search(System["res.users.session"], Which);
	}

	FRecordset FSessionRows::KeptLogin(std::string_view Token) const
	{
		return KeptWhere({{.Field = "token_hash", .OperatorCode = ST_EQ, .Value = Crypto::Sha256Hex(Token)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}});
	}

	FRecordset FSessionRows::Kept(st_id Id) const
	{
		return KeptWhere({{.Field = "id", .OperatorCode = ST_EQ, .Value = Id}});
	}

	FRecordset FSessionRows::OpenOf(st_id Uid) const
	{
		const int64_t Since = FDatetimeValue::Now().Micros - (LifeOf(Uid) * Second);
		return Base::Search(System["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}, {.Field = "last_seen", .OperatorCode = ST_GE, .Value = FValue(FDatetimeValue{Since})}}.OrderBy("last_seen desc, id desc"));
	}

	FRecordset FSessionRows::TrustedOf(st_id Uid) const
	{
		return Base::Search(System["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "device"}, {.Field = "trusted_until", .OperatorCode = ST_GT, .Value = FValue(FDatetimeValue::Now())}}.OrderBy("last_seen desc, id desc"));
	}

	void FSessionRows::CountWrongCode(st_id Browser) const
	{
		const FRecordset Row = System["res.users.session"].Browse({Browser});
		const int64_t Wrong = Row.Get("wrong_codes").AsInt() + 1;
		if (Wrong >= TwoFactor::FreeTries)
		{
			Base::Unlink(Row);
			return;
		}
		ChangeKeyRows(Row, System.Vals({{"wrong_codes", Wrong}}));
	}

	FKnownBrowser KnownBrowser(const Strata::FEnv& System, std::string_view Device)
	{
		const int64_t Now = FDatetimeValue::Now().Micros;
		const FRecordset Known = FSessionRows(System).Browser(Device);
		// untested (> as >=): to the microsecond
		const bool bLasts = !Known.IsEmpty() && Known.Get("expires").AsDatetime().Micros > Now;
		if (!bLasts)
		{
			return {};
		}
		const int64_t Until = Known.Get("trusted_until").AsDatetime().Micros; // 0: it is not
		// untested (> as >=): to the microsecond
		return {.Id = Known.Id(), .Uid = Known.Related("user_id").Id(), .TrustedUntil = Until > Now ? Until : 0};
	}

	FKnownBrowser KnownBrowser(std::string_view Device)
	{
		FSystem const SystemLogin;
		return KnownBrowser(SystemLogin.Env, Device);
	}

	FKnownBrowser KnownBrowserOf(const Strata::FEnv& System, std::string_view Device, st_id Uid)
	{
		const FKnownBrowser Browser = KnownBrowser(System, Device);
		return Browser.Uid == Uid ? Browser : FKnownBrowser{};
	}

	FKnownBrowser KnownBrowserOf(std::string_view Device, st_id Uid)
	{
		FSystem const SystemLogin;
		return KnownBrowserOf(SystemLogin.Env, Device, Uid);
	}

	// ---- whose a session is ------------------------------------------------------------

	FWho BySession(std::string_view Token, bool bUse)
	{
		FWho Who; // nobody, until the session is found to count
		// speed: every request asks storage for its session and its user (two or three
		// statements). Remembering a session in the process for a few seconds would save them.
		FSystem const SystemLogin;
		const FSessionRows Rows(SystemLogin.Env);
		const FRecordset Session = Rows.Login(Token);
		if (Session.IsEmpty())
		{
			return Who;
		}
		const int64_t At = FDatetimeValue::Now().Micros;
		const int64_t Seen = Session.Get("last_seen").AsDatetime().Micros;
		const FRecordset User = Session.Related("user_id");
		const int64_t Life = Rows.LifeOf(User.Id());
		// Over when unused for longer than a login now lasts, or past the end it was given: one that ran out stays out when
		// logins are made to last longer later (F17).
		const FValue Expires = Session.Get("expires");
		const bool bRanOut = !Expires.IsNull() && At > Expires.AsDatetime().Micros;
		const bool bOver = At - Seen > Life * Second || bRanOut;
		const bool bLongAgo = bUse && At - Seen > TouchSeconds * Second;
		if (bOver || !User.Get("active").AsBool())
		{
			Base::Unlink(Session);
			const FBesideWork Beside; // no work of whoever asks: done again, the request finds the session gone
			SystemLogin.Env.Commit();
			return Who;
		}
		const bool bSetUp = !Session.Related("passkey_id").IsEmpty() || !TwoFactor::MustSetUp(SystemLogin.Env, User.Id()); // a passkey is a second step itself
		Who = FWho{.Uid = User.Id(), .bMustChange = User.Get("must_change_password").AsBool(), .bMustSetUp = !bSetUp, .bKey = false, .bNoted = false, .bJustSaved = false, .Companies = {}};
		const FValue Kept = Session.Get("companies");
		if (!Kept.IsNull())
		{ // written by KeepCompanies alone: a list of ids. What is none counts as none chosen, as in a login just made
			Who.Companies = KeptList<st_id>(Kept.AsStr()).value_or(std::vector<st_id>());
		}
		if (bLongAgo)
		{
			Who.bNoted = true;
			ChangeKeyRows(Session, SystemLogin.Env.Vals({{"last_seen", FValue(FDatetimeValue{At})}, {"expires", FValue(FDatetimeValue{At + (Life * Second)})}}));
			const FBesideWork Beside; // as above: the request is only noted as used
			SystemLogin.Env.Commit();
		}
		return Who;
	}

	int64_t SessionLife(st_id Uid)
	{
		FSystem const SystemLogin;
		return FSessionRows(SystemLogin.Env).LifeOf(Uid);
	}

	void KeepCompanies(std::string_view Token, const std::vector<st_id>& Companies)
	{
		FSystem const SystemLogin;
		// Its user kept first, as by all who change a login: the request that notes its use waits then, and does not clash.
		ChangeKeyRows(FSessionRows(SystemLogin.Env).KeptLogin(Token), SystemLogin.Env.Vals({{"companies", FValue(nlohmann::json(Companies).dump())}}));
		SystemLogin.Env.Commit();
	}

	bool IsStillLoggedIn(const Strata::FEnv& System, st_id Uid, std::string_view Token)
	{
		LockUser(System, Uid);
		return !FSessionRows(System).Login(Token).IsEmpty();
	}

	// ---- the list of logins, and ending them -------------------------------------------

	namespace
	{
		// The first of the words a browser's description holds, under the name people know it by.
		const char* NamedIn(std::string_view Agent, std::initializer_list<std::pair<const char*, const char*>> Words) noexcept
		{
			for (const auto& [Word, Name] : Words)
			{
				if (Strata::HasPart(Agent, Word))
				{
					return Name;
				}
			}
			return "";
		}
	} // namespace

	FWhere WhereFrom(std::string_view Agent, std::string_view Address)
	{
		// Most browsers name others they are like as well: the order says which name is their own.
		const char* const Browser = NamedIn(Agent, {{"Edg", "Edge"}, {"OPR/", "Opera"}, {"Firefox/", "Firefox"}, {"FxiOS/", "Firefox"}, {"Chrome/", "Chrome"}, {"CriOS/", "Chrome"}, {"Safari/", "Safari"}});
		const char* const System = NamedIn(Agent, {{"Windows", "Windows"}, {"Android", "Android"}, {"iPhone", "iPhone"}, {"iPad", "iPad"}, {"Macintosh", "Mac"}, {"Linux", "Linux"}});
		return {.Browser = Browser, .System = System, .Address = std::string(Address)};
	}

	void NoteWhere(std::string_view Token, std::string_view Agent, std::string_view Address)
	{
		FSystem const SystemLogin;
		const FWhere Where = WhereFrom(Agent, Address);
		const FRecordset Made = FSessionRows(SystemLogin.Env).KeptLogin(Token);
		ChangeKeyRows(Made | Made.Related("device_id"), SystemLogin.Env.Vals({{"browser", Where.Browser}, {"system", Where.System}, {"address", Where.Address}}));
		SystemLogin.Env.Commit();
	}

	std::vector<FOpenLogin> OpenLogins(st_id Uid, std::string_view Token)
	{
		std::vector<FOpenLogin> Out;
		FSystem const SystemLogin;
		if (Uid <= 1)
		{ // the system itself, and nobody at all
			return Out;
		}
		const FSessionRows Sessions(SystemLogin.Env);
		const FRecordset Open = Sessions.OpenOf(Uid);
		const FRecordset This = Sessions.Login(Token);
		const FRecordset Trusted = Sessions.TrustedOf(Uid);
		const FRecordset Rows = Open | (Trusted - Open.Mapped("device_id"));
		const auto Text = [](const FRecordset& One, const char* Name)
		{
			const FValue Value = One.Get(Name);
			return Value.IsNull() ? std::string() : std::string(Value.AsStr());
		};
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset One = Rows[Index];
			const FRecordset Browser = Index < Open.Num() ? One.Related("device_id") : One;
			const int64_t Until = Trusted.Contains(Browser.Id()) ? Browser.Get("trusted_until").AsDatetime().Micros : 0;
			Out.push_back({.Id = One.Id(), .Browser = Text(One, "browser"), .System = Text(One, "system"), .Address = Text(One, "address"), .Begun = One.Get("create_date").AsDatetime().Micros, .Seen = One.Get("last_seen").AsDatetime().Micros, .Trusted = Until, .bThis = !This.IsEmpty() && One.Id() == This.Id(), .bEnded = Index >= Open.Num()});
		}
		return Out;
	}

	void Logout(std::string_view Token)
	{
		FSystem const SystemLogin;
		Base::Unlink(FSessionRows(SystemLogin.Env).KeptLogin(Token));
		SystemLogin.Env.Commit();
	}

	bool EndLogin(st_id Uid, st_id LoginId, bool bAny)
	{
		FSystem const SystemLogin;
		const FSessionRows Rows(SystemLogin.Env);
		const FRecordset One = Rows.Kept(LoginId);
		const bool bShown = !One.IsEmpty() && (One.Get("kind").AsStr() == "session" || Rows.TrustedOf(One.Related("user_id").Id()).Contains(One.Id()));
		if (!bShown || !MayTakeFrom(SystemLogin.Env, Uid, One.Related("user_id").Id(), bAny))
		{
			return false;
		}
		Note(SystemLogin.Env, One.Related("user_id").Id(), "login_ended", Uid);
		Base::Unlink(One.Related("device_id") | One); // the browser is a stranger again: trusted no longer
		SystemLogin.Env.Commit();
		return true;
	}

	size_t EndOtherLogins(st_id Uid, std::string_view Token)
	{
		FSystem const SystemLogin;
		LockUser(SystemLogin.Env, Uid);
		const FSessionRows Rows(SystemLogin.Env);
		const FRecordset This = Rows.Login(Token);
		const size_t Open = (Rows.OpenOf(Uid) - This).Num();
		// Those that have ended by themselves go too: with a longer life for logins they would be good again. And every
		// other browser is a stranger again: none is trusted to come back without a code.
		const FRecordset Others = Base::Search(SystemLogin.Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}}) - This - This.Related("device_id");
		if (!Others.IsEmpty())
		{
			Note(SystemLogin.Env, Uid, "login_ended", Uid); // once for them all: who did it from a stolen login is seen too
		}
		Base::Unlink(Others);
		SystemLogin.Env.Commit();
		return Open;
	}

	void ForgetEndedLogins()
	{
		for (int64_t Found = EndedAtOnce; Found == EndedAtOnce;)
		{
			FSystem const SystemLogin;
			const FRecordset Ended = Base::Search(SystemLogin.Env["res.users.session"], FDomain{{.Field = "expires", .OperatorCode = ST_LT, .Value = FValue(FDatetimeValue::Now())}}.Limit(EndedAtOnce));
			Found = Ended.Num();
			Base::Unlink(Ended);
			SystemLogin.Env.Commit();
		}
	}

	void EndLoginsBy(const Strata::FEnv& System, st_id PasskeyId, std::string_view Token)
	{
		const FRecordset Opened = Base::Search(System["res.users.session"], FDomain{{.Field = "passkey_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(PasskeyId)}}) - FSessionRows(System).Login(Token);
		Base::Unlink(Opened.Mapped("device_id") | Opened);
	}
} // namespace Strata::Core::Auth
