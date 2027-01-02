// Strata: making, sending and using the links that let somebody choose a password (PasswordLinks.h).
#include "login/PasswordLinks.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "basics/KeptToTheEnd.h"
#include "basics/WithoutThrowing.h"
#include "login/Auth.h"
#include "login/Passwords.h"

#include "basics/Crypto.h"
#include "login/AuthParts.h"
#include "login/PasswordLine.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core::Auth
{
	namespace
	{
		// access: no role reads the links; only the host does, as the system, for the checks of PasswordLinks.h.
		FRecordset LinksOf(const Strata::FEnv& System, st_id Uid)
		{
			return Base::Search(System["res.users.password_link"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}});
		}

		// Whom a link may be for: an active user who logs in (not the system's own).
		bool MayHaveLink(const FRecordset& User)
		{
			return !User.IsEmpty() && User.Id() != 1 && User.Get("active").AsBool();
		}

		// Keeps the user to this work and reads them again: whether they may have a link, and which address counts, may be
		// another matter by now, and stays as it is from here (whoever writes the address keeps the user, too).
		bool MayStillHaveLink(const FRecordset& User)
		{
			User.LockForChange();
			return MayHaveLink(User);
		}

		// Whether a link's letter went to another address than the one that counts for the user now, whoever changed that and
		// wherever: the address is the contact's, so more than one form writes it. One that waits to be confirmed ends no link.
		bool WentElsewhere(const FRecordset& Link, const FRecordset& User)
		{
			const std::string_view Email = Link.Get("email").AsStr();
			return !Email.empty() && Email != FResUsers::EmailInUse(User);
		}

		// Whether a link was asked for at the login page within ForgotLinkSeconds, or made for the user: whatever became of it,
		// a stranger who asks again and again has no letter go out more often, and fills nobody's inbox with failed ones.
		bool HadLinkLately(const Strata::FEnv& System, st_id Uid)
		{
			const FDatetimeValue Now = FDatetimeValue::Now();
			const FDomain Made{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}, {.Field = "expires", .OperatorCode = ST_GT, .Value = FValue(Now.AddSeconds(static_cast<double>(PasswordLinkSeconds - ForgotLinkSeconds)))}};
			const FDomain Asked{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Uid)}, {.Field = "what", .OperatorCode = ST_EQ, .Value = "password_link_asked"}, {.Field = "create_date", .OperatorCode = ST_GT, .Value = FValue(Now.AddSeconds(-static_cast<double>(ForgotLinkSeconds)))}};
			return Base::SearchCount(System["res.users.password_link"], Made) > 0 || Base::SearchCount(System["res.users.history"], Asked) > 0;
		}

		// Whether somebody who asks at the login page is to log in with a password: they have one, or were last invited to choose
		// one, though the link may be too old by now. Whoever manages users leaves it empty to keep a user out (588).
		bool IsToHavePassword(const Strata::FEnv& System, const FRecordset& User)
		{
			if (!User.Get("password").AsStr().empty())
			{
				return true;
			}
			const FRecordset Last = Base::Search(System["res.users.history"], (FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(User.Id())}} && (FDomain{{.Field = "what", .OperatorCode = ST_LIKE, .Value = "password_"}} && FDomain{{.Field = "what", .OperatorCode = ST_NE, .Value = "password_link_asked"}})).OrderBy("id desc").Limit(1));
			return !Last.IsEmpty() && Last.Get("what").AsStr() == "password_link_made";
		}

		// Makes the user's link and has it sent if mail can go out. The key when it was not sent. The new link takes the place
		// of the earlier ones once it reached somebody: at once when `bKeyShown` (it is handed to who asked), and when the
		// mail server took the letter (the mail app then ends them, or this one when the letter surely did not go out, 721).
		// A link that reached nobody is taken away again, so that the earlier ones still work (F21). `By`: who asked for it,
		// and hears of it when the letter does not go out.
		std::string MakeAndSend(const Strata::FEnv& System, const FRecordset& User, st_id By, FPasswordLink& Out, bool bKeyShown)
		{
			const FRecordset Earlier = LinksOf(System, User.Id());
			const std::string Kind = User.Get("password").AsStr().empty() ? "invite" : "reset";
			std::string Key = Crypto::NewToken();
			const int64_t Until = FDatetimeValue::Now().Micros + (PasswordLinkSeconds * Second);
			const FRecordset Made = MakeKeyRow(System, "res.users.password_link", System.Vals({{"user_id", FValue::Ref(User.Id())}, {"key_hash", Crypto::Sha256Hex(Key)}, {"kind", Kind}, {"expires", FValue(FDatetimeValue{Until})}}));
			const std::string Site = Strata::Cast<FIrConfigParameter>(System["ir.config_parameter"]).GetParam("web.base.url", "");
			// The address the server learned from an administrator's login, never one a request names: a link in a letter
			// leads where the people of this database work.
			const FContextScope Asker = System.WithContext({{"password_link_by", By}});
			const bool bSent = !Site.empty() && Strata::Cast<FResUsers>(User).SendPasswordLink(Site + ClientPage + "#/password/" + Key, Kind);
			if (!bSent)
			{
				Base::Unlink(bKeyShown ? Earlier : Made);
			}
			else
			{
				Out.Email = FResUsers::EmailInUse(User);
				ChangeKeyRows(Made, System.Vals({{"email", std::string_view(Out.Email)}}));
				Key.clear();
			}
			return Key;
		}
	} // namespace

	FPasswordLink MakePasswordLink(const FAsker& By, std::string_view OwnPassword, st_id ToUid)
	{
		FPasswordLink Out;
		Out.Result = WithOwnPassword({.Uid = By.Uid, .Token = By.Token, .bAsManager = true, .About = ToUid}, OwnPassword, [&](Strata::FEnv& System, const FRecordset&)
		{
			const FRecordset User = UserToChange(System, By.Uid, ToUid);
			if (!MayStillHaveLink(User))
			{
				Out.Why = NoSuchUser;
				return;
			}
			Out.Key = MakeAndSend(System, User, By.Uid, Out, true);
			Note(System, ToUid, "password_link_made", By.Uid);
			System.Commit();
		});
		if (!Out.Why.empty())
		{
			Out.Result = EResult::Refused;
		}
		return Out;
	}

	FChange ConfirmAddress(const FAsker& By, std::string_view OwnPassword, st_id Uid, std::string_view Shown)
	{
		FChange Out;
		Out.Result = WithOwnPassword({.Uid = By.Uid, .Token = By.Token, .bAsManager = true, .About = Uid}, OwnPassword, [&](Strata::FEnv& System, const FRecordset&)
		{
			const FRecordset User = UserToChange(System, By.Uid, Uid);
			if (!MayStillHaveLink(User))
			{
				Out.Why = NoSuchUser;
			}
			else if (!Base::ConfirmEmail(User, Shown, By.Uid))
			{
				Out.Why = "the user's e-mail address is another one by now: look at it again before you confirm it";
			}
			else
			{
				System.Commit();
			}
		});
		return Settled(Out);
	}

	std::optional<std::string> AddressUntilConfirmed(st_id Uid)
	{
		FSystem const SystemLogin;
		const FRecordset User = SystemLogin.Env["res.users"].Browse({Uid});
		return User.Get("email_awaits_confirmation").AsBool() ? std::optional(FResUsers::EmailInUse(User)) : std::nullopt;
	}

	void EndPasswordLink(st_id ByUid, st_id ToUid)
	{
		FSystem const SystemLogin;
		if (UserToChange(SystemLogin.Env, ByUid, ToUid).IsEmpty()) // as whoever makes one is asked: to see a user is not to manage them (743)
		{
			return;
		}
		LockUser(SystemLogin.Env, ToUid);
		const FRecordset Links = LinksOf(SystemLogin.Env, ToUid);
		if (Links.IsEmpty())
		{
			return;
		}
		Base::Unlink(Links);
		Note(SystemLogin.Env, ToUid, "password_link_ended", ByUid);
		SystemLogin.Env.Commit();
	}

	bool OffersForgotLinks()
	{
		FSystem const SystemLogin;
		const bool bAddress = !Strata::Cast<FIrConfigParameter>(SystemLogin.Env["ir.config_parameter"]).GetParam("web.base.url", "").empty();
		return bAddress && Strata::Cast<FResUsers>(SystemLogin.Env["res.users"]).SendsPasswordLinks();
	}

	namespace
	{
		// The logins written at the login page that nobody has looked at yet, each once.
		struct FForgotten
		{
			FForgotten() noexcept = default;
			FForgotten(const FForgotten&) = delete;
			FForgotten& operator=(const FForgotten&) = delete;
			FForgotten(FForgotten&&) = delete;
			FForgotten& operator=(FForgotten&&) = delete;
			~FForgotten() = delete; // kept to the program's end

			std::mutex Mutex{};
			std::vector<std::string> Logins{};
		};
		FForgotten& Forgotten() noexcept
		{
			static TKeptToTheEnd<FForgotten> const All;
			return *All; // logins somebody typed, for an administrator to see
		}
	} // namespace

	void NoteForgotten(std::string_view Login)
	{
		FForgotten& All = Forgotten();
		const std::scoped_lock<std::mutex> Lock(All.Mutex);
		if (All.Logins.size() < MostForgotten && std::ranges::find(All.Logins, Login) == All.Logins.end())
		{
			All.Logins.emplace_back(Login);
		}
	}

	void SendForgotLinks()
	{
		std::vector<std::string> Asked; // until now: who asks from here on is for the next time, or this might never end (543)
		{
			FForgotten& All = Forgotten();
			const std::scoped_lock<std::mutex> Lock(All.Mutex);
			Asked.swap(All.Logins);
		}
		for (const std::string& Login : Asked) // whoever asked first, first; not under the lock: who asks meanwhile does not wait for it
		{
			WithoutThrowing("sending a link asked for at the login page", [&] // one that fails costs the others nothing
			{ SendForgotLink(Login); });
		}
	}

	void SendForgotLink(std::string_view Login)
	{
		FSystem const SystemLogin;
		const FRecordset User = UserByLogin(SystemLogin.Env, Login);
		if (!MayHaveLink(User) || !OffersForgotLinks())
		{
			return;
		}
		if (SystemLogin.Env["res.users"].TakeFree(FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = User.Id()}}).IsEmpty())
		{                         // somebody is changing the user: whoever sends these has other work as well, and waits for nobody
			NoteForgotten(Login); // for the next time
			return;
		}
		if (!MayStillHaveLink(User) || !IsToHavePassword(SystemLogin.Env, User) || HadLinkLately(SystemLogin.Env, User.Id()))
		{
			return;
		}
		FPasswordLink Out;
		// Note: a link that could not go out is taken away again, and the earlier ones stay. Whoever asks at the login page is
		// nobody yet, and is told nothing there, not even that a letter failed: the user finds that in their own inbox.
		MakeAndSend(SystemLogin.Env, User, User.Id(), Out, false);
		Note(SystemLogin.Env, User.Id(), "password_link_asked", 0);
		SystemLogin.Env.Commit();
	}

	namespace
	{
		// Whom a link lets choose this password, kept to this transaction; none when it opens nothing or the password will not
		// do, and `Out` says which. Asked before the password is hashed, and again when it is kept.
		FRecordset WhoChooses(const Strata::FEnv& System, std::string_view Key, std::string_view New, FPasswordLink& Out)
		{
			Out.Why = "this link was used already, or it is more than a day old: ask for a new one";
			const std::string KeyHash = Crypto::Sha256Hex(Key); // a value in a domain is a view: what it views outlives the domain
			const FDomain Working{{.Field = "key_hash", .OperatorCode = ST_EQ, .Value = KeyHash}, {.Field = "expires", .OperatorCode = ST_GT, .Value = FValue(FDatetimeValue::Now())}};
			const FRecordset Link = Base::Search(System["res.users.password_link"], Working);
			const FRecordset Nobody = System["res.users"];
			const FRecordset User = Link.IsEmpty() ? Nobody : Link.Related("user_id");
			// Archived, used or sent to somebody else meanwhile. The user is read again: which address counts is decided under this lock.
			if (!MayHaveLink(User) || !MayStillHaveLink(User) || Base::Search(System["res.users.password_link"], Working).IsEmpty() || WentElsewhere(Link, User))
			{
				return System["res.users"];
			}
			Out.Login = User.Get("login").AsStr();
			Out.Why = PasswordProblem(System, Out.Login, New);
			Out.Result = EResult::Refused;
			return Out.Why.empty() ? User : Nobody;
		}
	} // namespace

	FPasswordLink ChooseWithLink(std::string_view Key, std::string_view New)
	{
		FPasswordLink Out;
		st_id Uid = 0;
		{
			const FSystem Before; // ended before the hash: the user's row is not held while it runs (647)
			const FRecordset User = WhoChooses(Before.Env, Key, New, Out);
			if (User.IsEmpty())
			{
				return Out;
			}
			Uid = User.Id();
		}
		std::optional<Crypto::FHashedAhead> Ahead;
		{
			const FPasswordTurn Turn({.Known = Uid, .From = {}}, nullptr); // the link says who it is, as well as a browser they know
			if (Turn.Got != ETurn::Mine)
			{
				Out.Result = EResult::Busy;
				return Out;
			}
			Ahead.emplace(New);
		}
		Out = FPasswordLink(); // the link may be used, or the user another's to decide on, by now: all of it is asked again
		const FSystem SystemLogin;
		const Strata::FEnv& System = SystemLogin.Env;
		const FRecordset User = WhoChooses(System, Key, New, Out);
		if (!User.IsEmpty())
		{
			// The password is written as giving it does, which ends every login of theirs and every link (res.users' write).
			Base::Write(User, System.Vals({{"password", New}, {"must_change_password", false}}));
			Note(System, User.Id(), "password_by_link", User.Id());
			System.Commit();
			Out.Result = EResult::Ok;
		}
		return Out;
	}
} // namespace Strata::Core::Auth
