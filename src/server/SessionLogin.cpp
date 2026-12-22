// Logging in and out, who one is, and in which companies one works: /api/session itself, login, logout and companies.
#include "Strata/Host.h"
#include "access/Access.h"
#include "login/Passwords.h"
#include "login/Sessions.h"
#include "server/HttpEdge.h"
#include "server/SessionParts.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <functional>
#include <mutex>
#include <vector>

namespace Strata::Server::Session
{

	namespace
	{

		// The user's companies by name, for the picker, whatever their roles let them read.
		void DescribeCompanies(FJson& Out, Core::FEnv* Env, const FRecordset& User)
		{
			FJson Names = FJson::array();
			const std::vector<st_id> Theirs = User.Related("company_ids").Ids();
			FJson Above = FJson::array(); // the companies theirs are branches of and that are not theirs: a name to show them under
			for (const st_id Id : Core::WithParents(Env, Theirs))
			{
				const FRecordset One = Strata::FEnv(Env->Raw()).Sudo()["res.company"].Browse({Id});
				const FRecordset Parent = One.Related("parent_id");
				const bool bTheirs = std::find(Theirs.begin(), Theirs.end(), Id) != Theirs.end();
				(bTheirs ? Names : Above).push_back({{"id", Id}, {"name", std::string(Base::DisplayName(One))}, {"parent_id", Parent.IsEmpty() ? FJson() : FJson(Parent.Id())}});
			}
			Out["companies"] = std::move(Names);
			Out["parent_companies"] = std::move(Above);
		}

		// The home screen's background: the person's own choice, unless their company has everyone see its own. A picture that
		// is gone, or of a company they do not work in now, gives the moving fluid.
		FJson HomeBackground(const Strata::FEnv& Env)
		{
			const bool bForced = Env.Setting("home_background_forced").AsBool();
			const FValue Own = Env.Setting("own_home_background");
			const bool bOwn = !bForced && !Own.IsNull();
			std::string Kind(bOwn ? Own.AsStr() : Env.Setting("home_background").AsStr());
			FJson Picture;
			if (Kind == "picture")
			{
				const FValue Chosen = Env.Setting(bOwn ? "own_home_picture_id" : "home_background_picture_id");
				const FRecordset Found = Chosen.IsNull() ? FRecordset() : Base::Search(Env["res.company.background"], FDomain{{"id", ST_EQ, FValue::Ref(Chosen.AsInt())}});
				Picture = Found.IsEmpty() || Found.Get("image").IsNull() ? FJson() : FJson(Found.Get("image").AsInt());
				Kind = Picture.is_null() ? "fluid" : Kind;
			}
			const auto IdOf = [](const FValue& Value)
			{ return Value.IsNull() ? FJson() : FJson(Value.AsInt()); };
			return {{"kind", Kind},
			        {"picture", Picture},
			        {"forced", bForced},
			        {"own_kind", Own.IsNull() ? FJson() : FJson(std::string(Own.AsStr()))},
			        {"own_picture_id", IdOf(Env.Setting("own_home_picture_id"))},
			        {"company_kind", std::string(Env.Setting("home_background").AsStr())},
			        {"company_picture_id", IdOf(Env.Setting("home_background_picture_id"))},
			        {"colours", std::string(Env.Setting("home_fluid_colours").AsStr())},
			        {"speed", std::string(Env.Setting("home_fluid_speed").AsStr())},
			        {"follows_mouse", Env.Setting("home_fluid_follows_mouse").AsBool()}};
		}

		// How this person sees things: their own choice where they made one, else their company's.
		FJson ShownAs(const Strata::FEnv& Env)
		{
			const auto Text = [](const FValue& Value)
			{ return Value.IsNull() ? FJson() : FJson(std::string(Value.AsStr())); };
			FJson Shows = FJson::object();
			Shows["theme"] = Text(Env.Setting("theme"));
			Shows["tz"] = Text(Env.Setting("tz"));
			for (const char* Format : {"date_format", "time_format", "number_format"})
			{
				const FValue Own = Env.Setting(std::string("own_") + Format);
				Shows[Format] = Text(Own.IsNull() ? Env.Setting(Format) : Own);
			}
			Shows["home"] = HomeBackground(Env);
			Shows["password_minlength"] = std::max<int64_t>(Auth::MinPassword, Env.Setting("password_minlength").AsInt());
			return Shows;
		}

		std::mutex GBeforeLearningMutex;
		std::function<void()> GBeforeLearning; // RunBeforeLearningAddress

		// Links in emails lead to the address under which somebody who may change the settings last logged in, as in Odoo,
		// unless one was written down to stay (web.base.url.freeze). The login is done and kept by then: when another
		// administrator's login writes it at the same moment (a clash, or both making the parameter), this one leaves it to
		// them, and is neither undone nor run again (that would use its one-time code up a second time).
		void LearnAddress(st_id Uid, const std::string& Address)
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
			const FEnv Env(Handle.get());
			const FIrConfigParameter Parameters = Cast<FIrConfigParameter>(Env.Sudo()["ir.config_parameter"]);
			try
			{
				const bool bNew = !Address.empty() && Env.HasGroup("base.group_system") && Parameters.GetParam("web.base.url", "") != Address;
				if (bNew && Parameters.GetParam("web.base.url.freeze", "").empty())
				{
					std::function<void()> Before;
					{
						const std::lock_guard Lock(GBeforeLearningMutex);
						Before = GBeforeLearning;
					}
					if (Before)
					{
						Before();
					}
					Parameters.SetParam("web.base.url", Address);
					Env.Commit();
				}
			}
			catch (const FError&)
			{
				// what was not written goes with the environment; the next administrator's login learns the address
			}
		}

	} // namespace

	FJson Describe(const Auth::FWho& Who)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(Who.Uid);
		const Strata::FEnv Env(Handle.get());
		if (!Who.bKey)
		{ // a session works in the companies it kept, or in the user's own until it chooses
			Core::WorkIn(Core::Owner(Handle.get()), Who.Companies, true);
		}
		const FRecordset User = Env.User();
		FJson Out = FJson::object();
		Out["uid"] = Who.Uid;
		Out["login"] = std::string(User.Get("login").AsStr());
		Out["name"] = std::string(Base::DisplayName(User));
		const FRecordset Partner = User.Related("partner_id");
		Out["partner_id"] = Partner.IsEmpty() ? FJson() : FJson(Partner.Id());
		const FRecordset Company = User.Related("company_id");
		Out["company_id"] = Company.IsEmpty() ? FJson() : FJson(Company.Id());
		Out["company_ids"] = User.Related("company_ids").Ids();
		Out["allowed_company_ids"] = Core::WorkingIn(Core::Owner(Handle.get())); // the ones being worked in, the current one first
		DescribeCompanies(Out, Core::Owner(Handle.get()), User);
		Out["groups"] = User.Related("group_ids").Ids();
		Out["is_admin"] = Env.HasGroup("base.group_system");
		Out["may_export"] = Env.HasGroup("base.group_allow_export");
		Out["may_import"] = Env.HasGroup("base.group_allow_import");
		Out["must_change_password"] = Who.bMustChange;
		Out["must_set_up_two_factor"] = Who.bMustSetUp;
		Out["silent"] = Env.Setting("database_silent").AsBool();         // a copy, which the screens say all the time
		Out["multi_company"] = Env.HasGroup("base.group_multi_company"); // the switch: off, the screens show no company
		Out["settings"] = ShownAs(Env);
		return Out;
	}

	void NoteWhere(const std::string& Token, const FSentHeaders& Headers)
	{
		Auth::NoteWhere(Token, Headers.Of("user-agent"), Headers.Of("remote-address"));
	}

	void RenewCookie(FReply& Out, const Auth::FWho& Who, const FSentHeaders& Headers)
	{
		if (Who.bNoted)
		{
			NoteWhere(Headers.SessionToken(), Headers); // a login that moved elsewhere shows where it is used now
			Out.Headers.emplace_back("Set-Cookie", Headers.SessionCookie(Headers.SessionToken(), Auth::SessionLife(Who.Uid)));
		}
	}

	void RunBeforeLearningAddress(std::function<void()> Run)
	{
		const std::lock_guard Lock(GBeforeLearningMutex);
		GBeforeLearning = std::move(Run);
	}

	FReply LetIn(const Auth::FLogin& Made, const FAsked& Asked)
	{
		const FJson Described = Describe(Made.Who);
		if (Described["is_admin"] == true) // untested (always so): LearnAddress asks it again; this spares everybody else's login the asking
		{
			LearnAddress(Made.Who.Uid, Asked.Headers.Of("page-address"));
		}
		FReply Out = Answer(Described);
		Out.Headers.emplace_back("Set-Cookie", Asked.Headers.SessionCookie(Made.Token, Made.Life));
		Out.Headers.emplace_back("Set-Cookie", Asked.Headers.DeviceCookie(Made.Device, Auth::DeviceSeconds));
		return Out;
	}

	namespace
	{

		// POST /api/session/login, open to anyone: checks a login and password (and the second step's code when it is on)
		// and answers who the person is now, with the session's cookie; a refusal never says which of them was wrong.
		FReply LogIn(const FAsked& Asked)
		{
			const Auth::FLogin Made = Auth::Login({TextOf(Asked.Given, "login"), TextOf(Asked.Given, "password"), Asked.Headers.DeviceToken(), TextOf(Asked.Given, "code"), Asked.Given.value("trust", FJson()) == true, Asked.Headers.Of("remote-address"), Asked.Headers.Of("user-agent"), &HasAskerGone, Asked.Headers.IsFromHere()});
			switch (Made.Result)
			{
				case Auth::EResult::Busy:
				case Auth::EResult::Gone: // nobody reads it
					return Busy();
				case Auth::EResult::CodeNeeded:
					return Refuse(401, "say the code your phone shows as well: {\"code\": ...}", "code_required");
				case Auth::EResult::CodeWrong:
					return Refuse(401, "Wrong code", "wrong_code");
				case Auth::EResult::CodeLocked:
					return Refuse(429, "too many wrong codes: try again later, at most in an hour", "code_locked");
				case Auth::EResult::Wrong:
				case Auth::EResult::Refused:
				case Auth::EResult::BeginAgain:
				case Auth::EResult::LoggedOut:
				case Auth::EResult::NotAllowed:
					return Refuse(401, "Wrong login or password", "wrong_login");
				case Auth::EResult::FirstPassword:
					return Refuse(403, "this password is the one every new database begins with: change it on the server's own computer first", "first_password");
				case Auth::EResult::Ok:
					break;
			}
			return LetIn(Made, Asked);
		}

		// POST /api/session/logout, open to anyone: ends the login the request's cookie carries, if any, and clears the cookie.
		FReply LogOut(const FAsked& Asked)
		{
			Auth::Logout(Asked.Token());
			FReply Out = Answer(FJson::object());
			Out.Headers.emplace_back("Set-Cookie", Asked.Headers.SessionCookie("", 0));
			return Out;
		}

		// GET or POST /api/session, for whoever is logged in or comes with an API key: who they are, what they may do and how
		// they see things; renews the session's cookie when the session was noted as used.
		FReply WhoAmI(const FAsked& Asked)
		{
			FReply Out = Answer(Describe(Asked.Who));
			RenewCookie(Out, Asked.Who, Asked.Headers);
			return Out;
		}

		// Which of their companies the person works in from now on, the current one first: kept with the session.
		FReply ChooseCompanies(const FAsked& Asked)
		{
			if (Asked.Who.bKey)
			{
				return Refuse(403, "a request with an API key says its companies itself: {\"context\": {\"allowed_company_ids\": [...]}}", "session_required");
			}
			const FJson& Given = Asked.Given;
			const bool bList = Given.contains("ids") && Given["ids"].is_array() && !Given["ids"].empty() &&
			                   std::all_of(Given["ids"].begin(), Given["ids"].end(), [](const FJson& One)
			{ return One.is_number_integer(); });
			if (!bList)
			{
				return Refuse(422, "say which: {\"ids\": [<a company's id>, ...]}, the one to work in first");
			}
			const Host::FEnvPtr Handle = Host::NewEnvAs(Asked.Who.Uid);
			try
			{
				Core::WorkIn(Core::Owner(Handle.get()), Given["ids"].get<std::vector<st_id>>());
			}
			catch (const FAccessError& Error)
			{ // a company that is not theirs, or that does not exist: the same words
				return Refuse(403, Error.what());
			}
			Auth::FWho Now = Asked.Who;
			Now.Companies = Core::Owner(Handle.get())->Access.Companies();
			Auth::KeepCompanies(Asked.Token(), Now.Companies);
			return Answer(Describe(Now));
		}

	} // namespace

	void AddLoginRoutes(FRoutes& Routes)
	{
		Routes[""] = {WhoAmI, WhoAmI, FRoute::AnyWay, FRoute::AnyWay, true};
		Routes["login"] = {nullptr, LogIn, FRoute::Anyone};
		Routes["logout"] = {nullptr, LogOut, FRoute::Anyone};
		Routes["companies"] = {nullptr, ChooseCompanies, FRoute::AnyWay}; // it tells a key what to do instead
	}

} // namespace Strata::Server::Session
