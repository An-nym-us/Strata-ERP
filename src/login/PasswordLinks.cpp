// Strata: making, sending and using the links that let somebody choose a password (PasswordLinks.h).
#include "login/PasswordLinks.h"

#include "basics/Crypto.h"
#include "login/AuthParts.h"

#include <Strata/BaseModels.h>

#include <functional>
#include <mutex>
#include <set>
#include <string>

namespace Strata::Core::Auth
{
	namespace
	{
		// access: no role reads the links; only the host does, as the system, for the checks of PasswordLinks.h.
		FRecordset LinksOf(const Strata::FEnv& System, st_id Uid)
		{
			return Base::Search(System["res.users.password_link"], FDomain{{"user_id", ST_EQ, FValue::Ref(Uid)}});
		}

		// Whom a link may be for: an active user who logs in (not the system's own).
		bool MayHaveLink(const FRecordset& User)
		{
			return !User.IsEmpty() && User.Id() != 1 && User.Get("active").AsBool();
		}

		// Makes the user's link and sends it if mail can go out. The key when it was not sent. The new link takes the place
		// of the earlier ones once it reached somebody: it was sent, or `bKeyShown` (it is handed to who asked); a link
		// that reached nobody is taken away again, so that the earlier ones still work (F21).
		std::string MakeAndSend(const Strata::FEnv& System, const FRecordset& User, FPasswordLink& Out, bool bKeyShown)
		{
			const FRecordset Earlier = LinksOf(System, User.Id());
			const std::string Kind = User.Get("password").AsStr().empty() ? "invite" : "reset";
			std::string Key = Crypto::NewToken();
			const int64_t Until = FDatetimeValue::Now().Micros + PasswordLinkSeconds * Second;
			const FRecordset Made = MakeKeyRow(System, "res.users.password_link", System.Vals({{"user_id", FValue::Ref(User.Id())}, {"key_hash", Crypto::Sha256Hex(Key)}, {"kind", Kind}, {"expires", FValue(FDatetimeValue{Until})}}));
			const std::string Site = Strata::Cast<FIrConfigParameter>(System["ir.config_parameter"]).GetParam("web.base.url", "");
			// The address the server learned from an administrator's login, never one a request names: a link in a letter
			// leads where the people of this database work.
			const bool bSent = !Site.empty() && Strata::Cast<FResUsers>(User).SendPasswordLink(Site + "/#/password/" + Key, Kind);
			Base::Unlink(bSent || bKeyShown ? Earlier : Made);
			if (bSent)
			{
				Out.Email = User.Get("email").AsStr();
				return {};
			}
			return Key;
		}
	} // namespace

	FPasswordLink MakePasswordLink(const FAsker& By, std::string_view OwnPassword, st_id ToUid)
	{
		FPasswordLink Out;
		Out.Result = WithOwnPassword({By.Uid, By.Token, true, ToUid}, OwnPassword, [&](Strata::FEnv& System, const FRecordset&)
		{
			const FRecordset User = System["res.users"].Browse({ToUid}).Exists();
			if (!MayHaveLink(User))
			{
				Out.Why = "there is no such user who can log in";
				return;
			}
			Out.Key = MakeAndSend(System, User, Out, true);
			Note(System, ToUid, "password_link_made", By.Uid);
			System.Commit();
		});
		if (!Out.Why.empty())
		{
			Out.Result = EResult::Refused;
		}
		return Out;
	}

	void EndPasswordLink(st_id ByUid, st_id ToUid)
	{
		{ // access: the manager's own reading of users decides whom they may act on, as their screens show them
			const auto ManagerOwned = Host::NewEnvAs(ByUid);
			const Strata::FEnv Manager(ManagerOwned.get());
			if (Base::Search(Manager["res.users"], FDomain{{"id", ST_EQ, FValue::Ref(ToUid)}}).IsEmpty())
			{
				return;
			}
		}
		FSystem SystemLogin;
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
		FSystem SystemLogin;
		const bool bAddress = !Strata::Cast<FIrConfigParameter>(SystemLogin.Env["ir.config_parameter"]).GetParam("web.base.url", "").empty();
		return bAddress && Strata::Cast<FResUsers>(SystemLogin.Env["res.users"]).SendsPasswordLinks();
	}

	namespace
	{
		// The logins written at the login page that nobody has looked at yet, each once.
		struct FForgotten
		{
			std::mutex Mutex;
			std::set<std::string, std::less<>> Logins;
		};
		FForgotten& Forgotten()
		{
			static FForgotten All;
			return All;
		}
	} // namespace

	void NoteForgotten(std::string_view Login)
	{
		const std::lock_guard Lock(Forgotten().Mutex);
		if (Forgotten().Logins.size() < MostForgotten)
		{
			Forgotten().Logins.emplace(Login);
		}
	}

	void SendForgotLinks()
	{
		for (;;)
		{
			std::string Login;
			{
				const std::lock_guard Lock(Forgotten().Mutex);
				if (Forgotten().Logins.empty())
				{
					return;
				}
				Login = std::move(Forgotten().Logins.extract(Forgotten().Logins.begin()).value());
			}
			SendForgotLink(Login); // not under the lock: who asks meanwhile does not wait for it
		}
	}

	void SendForgotLink(std::string_view Login)
	{
		FSystem SystemLogin;
		const FRecordset User = UserByLogin(SystemLogin.Env, Login);
		if (!MayHaveLink(User) || !OffersForgotLinks())
		{
			return;
		}
		LockUser(SystemLogin.Env, User.Id());
		const int64_t Lately = FDatetimeValue::Now().Micros + (PasswordLinkSeconds - ForgotLinkSeconds) * Second;
		if (!Base::Search(SystemLogin.Env["res.users.password_link"], FDomain{{"user_id", ST_EQ, FValue::Ref(User.Id())}, {"expires", ST_GT, FValue(FDatetimeValue{Lately})}}).IsEmpty())
		{
			return;
		}
		FPasswordLink Out;
		// review: a link that could not go out is taken away again, and the earlier ones stay; the request is still written
		// down, so a stranger who asks again and again makes no letter go out more often than every ten minutes
		MakeAndSend(SystemLogin.Env, User, Out, false);
		Note(SystemLogin.Env, User.Id(), "password_link_asked", 0);
		SystemLogin.Env.Commit();
	}

	FPasswordLink ChooseWithLink(std::string_view Key, std::string_view New)
	{
		FPasswordLink Out;
		Out.Why = "this link was used already, or it is more than a day old: ask for a new one";
		FSystem SystemLogin;
		const Strata::FEnv& System = SystemLogin.Env;
		const std::string KeyHash = Crypto::Sha256Hex(Key); // a value in a domain is a view: what it views outlives the domain
		const FDomain Working{{"key_hash", ST_EQ, KeyHash}, {"expires", ST_GT, FValue(FDatetimeValue::Now())}};
		const FRecordset Link = Base::Search(System["res.users.password_link"], Working);
		const FRecordset User = Link.IsEmpty() ? System["res.users"] : Link.Related("user_id");
		if (!MayHaveLink(User))
		{
			return Out;
		}
		LockUser(System, User.Id());
		if (Base::Search(System["res.users.password_link"], Working).IsEmpty()) // used meanwhile
		{
			return Out;
		}
		Out.Login = User.Get("login").AsStr();
		Out.Why = PasswordProblem(System, Out.Login, New);
		Out.Result = EResult::Refused;
		if (Out.Why.empty())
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
