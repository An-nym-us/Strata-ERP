// Logging in and out, who one is, and in which companies one works: /api/session itself, login, logout and companies.
#include "Strata/Host.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "access/PublicDemo.h"
#include "base/models/ir_config_parameter.h"
#include "basics/KeptToTheEnd.h"
#include "basics/OutsideJson.h"
#include "basics/OutsideText.h"
#include "basics/WithoutThrowing.h"
#include "login/Auth.h"
#include "login/Passwords.h"
#include "login/Sessions.h"
#include "records/Connections.h"
#include "records/Environment.h"
#include "records/SavedWork.h"
#include "server/HttpEdge.h"
#include "server/SessionHeaders.h"
#include "server/SessionParts.h"
#include "storage/Clashes.h"
#include "storage/Store.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <utility>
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
			FJson Above = FJson::array();                                                               // the companies theirs are branches of and that are not theirs: a name to show them under
			const FRecordset Companies = Strata::FEnv(RequirePointed(Env).Raw()).Sudo()["res.company"]; // access: theirs and those above, by name alone
			for (const st_id Id : Core::WithParents(Env, Theirs))
			{
				const FRecordset One = Companies.Browse({Id});
				const FRecordset Parent = One.Related("parent_id");
				const bool bTheirs = std::ranges::find(Theirs, Id) != Theirs.end();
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
				const FRecordset Found = Chosen.IsNull() ? FRecordset() : Base::Search(Env["res.company.background"], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Chosen.AsInt())}});
				Picture = Found.IsEmpty() || Found.Get("image").IsNull() ? FJson() : FJson(Found.Get("image").AsInt());
				Kind = Picture.is_null() ? "fluid" : Kind;
			}
			const auto IdOf = [](const FValue& Value) noexcept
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
			Shows["gantt_moves_waiting"] = Env.Setting("gantt_moves_waiting").AsBool();
			Shows["password_minlength"] = std::max<int64_t>(Auth::MinPassword, Env.Setting("password_minlength").AsInt());
			return Shows;
		}

		std::mutex GBeforeLearningMutex;
		// RunBeforeLearningAddress.
		std::function<void()>& BeforeLearning() noexcept
		{
			static Core::TKeptToTheEnd<std::function<void()>> const Work;
			return *Work; // a test's, which takes it back
		}

		// Links in emails lead to the address under which somebody who may change the settings last logged in, as in Odoo,
		// unless one was written down to stay (web.base.url.freeze). The login is done and kept by then: when another
		// administrator's login writes it at the same moment (a clash, or both making the parameter), this one leaves it to
		// them, and is neither undone nor run again (that would use its one-time code up a second time).
		void LearnAddress(st_id Uid, const std::string& Address)
		{
			if (Core::GPublicDemo)
			{ // its administrator is any visitor, who names the server as they like
				return;
			}
			const Core::FBesideWork Beside; // whatever becomes of this, the login is answered
			const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
			const FEnv Env(Handle.get());
			const auto Parameters = Cast<FIrConfigParameter>(Env.Sudo()["ir.config_parameter"]); // access: written only when an administrator logs in
			try
			{
				const bool bNew = !Address.empty() && Env.HasGroup("base.group_system") && Parameters.GetParam("web.base.url", "") != Address;
				if (bNew && Parameters.GetParam("web.base.url.freeze", "").empty())
				{
					std::function<void()> Before;
					{
						const std::scoped_lock<std::mutex> Lock(GBeforeLearningMutex);
						Before = BeforeLearning();
					}
					if (Before)
					{
						Before();
					}
					// review: which names of this server are believed at a login, also behind a proxy: letters with links for a new password lead there
					Parameters.SetParam("web.base.url", Address);
					Env.Commit();
				}
			}
			catch (const FError&)
			{ // what was not written goes with the environment; the next administrator's login learns the address
				Core::TellInLog("noting the address the server is reached under");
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

	void NoteBeside(const char* What, const std::function<void()>& Note)
	{
		const Core::FBesideWork Beside;
		try
		{
			Core::DoAgainOnClash(Note);
		}
		catch (const std::exception& Problem)
		{
			if (Core::IsOtherClasses(Problem.what()))
			{
				return; // nothing is wrong: it is noted with the next request
			}
			std::cerr << "strata server: " << What << " could not be noted: " << Core::ForLog(Problem) << "\n";
			Host::NoteForOperator("server", What, std::string(What) + " could not be noted: " + Core::PlainText(Problem.what(), Core::EReader::Page));
		}
	}

	void NoteWhere(const std::string& Token, const FSentHeaders& Headers)
	{
		NoteBeside("where a login is used", [&]
		{ Auth::NoteWhere(Token, Headers.Of("user-agent"), Headers.Of("remote-address")); });
	}

	void RenewCookie(FReply& Out, const Auth::FWho& Who, const FSentHeaders& Headers)
	{
		if (Who.bNoted)
		{
			NoteWhere(Headers.SessionToken(), Headers); // a login that moved elsewhere shows where it is used now
			NoteBeside("how long a login lasts", [&]
			{ Out.Headers.emplace_back("Set-Cookie", Headers.SessionCookie(Headers.SessionToken(), Auth::SessionLife(Who.Uid))); });
		}
	}

	void RunBeforeLearningAddress(std::function<void()> Run)
	{
		const std::scoped_lock<std::mutex> Lock(GBeforeLearningMutex);
		BeforeLearning() = std::move(Run);
	}

	FReply LetIn(const Auth::FLogin& Made, const FAsked& Asked)
	{
		const Core::FWithoutHurry Done; // the login is made: "come again" would make another, and use a one-time code up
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
			const Auth::FLogin Made = Auth::Login({.Login = TextOf(Asked.Given, "login"), .Password = TextOf(Asked.Given, "password"), .Device = Asked.Headers.DeviceToken(), .Code = TextOf(Asked.Given, "code"), .bTrust = Asked.Given.value("trust", FJson()) == true, .From = Asked.Headers.Of("remote-address"), .Agent = Asked.Headers.Of("user-agent"), .HasGone = &HasAskerGone});
			if (Made.Result == Auth::EResult::Ok)
			{
				return LetIn(Made, Asked);
			}
			if (Made.Result == Auth::EResult::Busy || Made.Result == Auth::EResult::Gone) // gone: nobody reads it
			{
				return Busy();
			}
			if (Made.Result == Auth::EResult::CodeNeeded)
			{
				return Refuse(401, "say the code your phone shows as well: {\"code\": ...}", "code_required");
			}
			if (Made.Result == Auth::EResult::CodeWrong)
			{
				return Refuse(401, "Wrong code", "wrong_code");
			}
			if (Made.Result == Auth::EResult::CodeLocked)
			{
				return Refuse(429, "too many wrong codes: try again later, at most in an hour", "code_locked");
			}
			if (Made.Result == Auth::EResult::FirstPassword)
			{
				return Refuse(403, "this password is the one every new database begins with: log in with the code this server wrote on its console when it started, or set a password there with `strata passwd admin`", "first_password");
			}
			return Refuse(401, "Wrong login or password", "wrong_login"); // and whatever else is no yes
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
				return Refuse(403, R"(a request with an API key says its companies itself: {"context": {"allowed_company_ids": [...]}})", "session_required");
			}
			const FJson& Given = Asked.Given;
			const bool bList = Given.contains("ids") && Given["ids"].is_array() && !Given["ids"].empty() &&
			                   std::all_of(Given["ids"].begin(), Given["ids"].end(), [](const FJson& One)
			{ return Core::WholeNumberIn(One).has_value(); });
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
			const Core::FWithoutHurry Done; // they are chosen, which "come again" would deny
			return Answer(Describe(Now));
		}

	} // namespace

	void AddLoginRoutes(FRoutes& Routes)
	{
		Routes[""] = {.Get = WhoAmI, .Post = WhoAmI, .Who = FRoute::EWho::AnyWay, .WhoGets = FRoute::EWho::AnyWay, .bSettingUp = true, .bPostOnlyReads = true};
		Routes["login"] = {.Get = nullptr, .Post = LogIn, .Who = FRoute::EWho::Anyone};
		Routes["logout"] = {.Get = nullptr, .Post = LogOut, .Who = FRoute::EWho::Anyone};
		Routes["companies"] = {.Get = nullptr, .Post = ChooseCompanies, .Who = FRoute::EWho::AnyWay}; // it tells a key what to do instead
	}

} // namespace Strata::Server::Session
