// Routes an app answers itself (FApp::Route, src/server/ServerAppRoutes.cpp): a signed-in person's under /api, the public's
// elsewhere as the public user, the paths no app takes over, what of an answer is passed on, when its changes stay, and the
// path and query string it is given, over the network too. And the public user (base.user_public) they answer as: nobody
// logs in as it or changes it or its roles, and it reads what is published in every company, one made later too.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "basics/AppHandles.h"
#include "basics/Crypto.h"
#include "basics/HeldMemory.h"
#include "mounting/OpenDefinition.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"
#include "worlds/SmallMemory.h"

#include "mounting/Runtime.h"
#include "server/HttpEdge.h"
#include "server/ServerRequest.h"
#include <models/Definitions.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace Strata;

// A notice of a company, which the public reads once it is published.
struct FTRouteNotice : TModel<FTRouteNotice>
{
	STRATA_MODEL_CLASS(FTRouteNotice)
	static constexpr auto _name = "troute.notice";
	static constexpr auto _description = "Notice";

	FChar Name = Char("name");
	FBoolean Published = Boolean("published");
	FMany2one CompanyId = Many2one("company_id", "res.company");

	FRecordRule Ours = Rule("troute_notice_company", NSLOCTEXT("TRoute", "Ours", "Notices of the companies worked in"), FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}).Global();
	FRecordRule Seen = Rule("troute_notice_public", NSLOCTEXT("TRoute", "Seen", "The public reads published notices"), FDomain{{.Field = "published", .OperatorCode = ST_EQ, .Value = true}}).OnFor({"base.group_public"});
};

// A visit the public's route writes down, which the public may make. Its length is worked out when the work is kept, and
// one named "late" is refused then, at one named "away" the database cannot be reached, and at one named "lost" the
// connection to it is lost.
struct FTRouteVisit : TModel<FTRouteVisit>
{
	STRATA_MODEL_CLASS(FTRouteVisit)
	static constexpr auto _name = "troute.visit";
	static constexpr auto _description = "Visit";

	FChar Name = Char("name");
	FChar Note = Char("note");
	FInteger Length = Integer("length").Compute("_compute_length").Depends({"name"}).Store();

	STRATA_METHOD("_compute_length", ComputeLength)
	void ComputeLength_Implementation()
	{
		for (const FTRouteVisit& Visit : *this)
		{
			const std::string Given = Visit.Name;
			if (Given == "late")
			{
				throw FError("the visit's secret, found at the end");
			}
			if (Given == "away")
			{
				throw Core::FNoConnection(Core::NoConnection);
			}
			if (Given == "lost")
			{
				throw Core::FConnectionLost(Core::ConnectionLost);
			}
			if (Given == "fault")
			{ // reads a field it does not say it depends on: a fault of the app
				Visit.Length = NumberAs<int64_t>(std::string(Visit.Note).size());
				continue;
			}
			Visit.Length = NumberAs<int64_t>(Given.size());
		}
	}
};

// What only staff read: the public reads it once it holds a role it must never get.
struct FTRouteStaff : TModel<FTRouteStaff>
{
	STRATA_MODEL_CLASS(FTRouteStaff)
	static constexpr auto _name = "troute.staff";
	static constexpr auto _description = "Staff note";

	FChar Name = Char("name");
};

namespace
{
	// The names of the records of a model whoever asks may read, one a line, in the order they were made.
	std::string NamesSeen(const FEnv& Env, const char* Model = "troute.notice")
	{
		std::string Out;
		for (const std::string& Name : NamesOf(Base::Search(Env[Model], FDomain().OrderBy("id"))))
		{
			Out += Name + "\n";
		}
		return Out;
	}

	// What a route says of itself where nothing else is asked: whose environment it works in, and the path it was given.
	void SayWho(const FEnv& Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.Body = FJsonDoc{{"uid", Env.Uid()}, {"path", Request.Path}}.dump();
	}

	// The signed-in person's route: the notices they may read; a notice named by the body, answered with that number
	// as its status, or thrown; or who asks.
	void AnswerSignedIn(FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		if (Request.Path == "/api/troute/notices")
		{
			Reply.Status = 200;
			Reply.Body = NamesSeen(Env);
			return;
		}
		if (Request.Path == "/api/troute/half")
		{ // saves half of its work, and the database is away for the rest
			Base::Create(Env.Sudo()["troute.visit"], Env.Vals({{"name", "half"}}));
			Env.Commit();
			Base::Create(Env.Sudo()["troute.visit"], Env.Vals({{"name", "away"}}));
			Reply.Status = 200;
			return;
		}
		if (Request.Path == "/api/troute/clash")
		{ // the notices read, one changed meanwhile by somebody else (the first time alone), then both changed from what was
			// read; what the database says of it is caught, and so is another error after it
			static int Tries = 0;
			const FRecordset Notices = Base::Search(Env["troute.notice"], FDomain().OrderBy("id"));
			for (uint32_t Index = 0; Index < Notices.Num(); ++Index)
			{
				std::ignore = Notices[Index].Get("published");
			}
			if (++Tries == 1)
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Theirs(Handle.get());
				Base::Write(Theirs["troute.notice"].Browse({Notices.Id(0)}), Theirs.Vals({{"published", false}}));
				Theirs.Commit();
			}
			int Caught = 0;
			for (const std::function<void()>& Work : {std::function<void()>([&]
			{ Base::Write(Notices, Env.Vals({{"published", true}})); }),
			                                          std::function<void()>([&]
			{ Base::Create(Env["troute.notice"], Env.Vals({{"no_such_field", 1}})); })})
			{
				try
				{
					Work();
				}
				catch (const FError&)
				{
					++Caught;
				}
			}
			Reply.Status = Caught == (Tries == 1 ? 2 : 1) ? 200 : 500; // the first time both, then the field nobody has alone
			Reply.Body = std::to_string(Tries);
			return;
		}
		if (Request.Path == "/api/troute/visit")
		{
			Base::Create(Env.Sudo()["troute.visit"], Env.Vals({{"name", Request.Body}}));
			Reply.Status = 200;
			return;
		}
		if (Request.Path == "/api/troute/make")
		{
			Base::Create(Env["troute.notice"], Env.Vals({{"name", Request.Body}, {"company_id", FValue::Ref(Env.User().Get("company_id").AsInt())}}));
			if (Request.Body == "thrown")
			{
				throw FError("the password is 1234");
			}
			Reply.Status = std::stoi(Request.Body);
			return;
		}
		SayWho(Env, Request, Reply);
	}

	// The headers an answer of the public's route gives: some an app may set, the rest not, and redirects near and far.
	void GiveHeaders(FRouteReply& Reply)
	{
		Reply.Status = 302;
		Reply.ContentType = "text/plain";
		Reply.Body = "moved";
		Reply.Headers = {{"ETag", Sha256Hex(Reply.Body)},
		                 {"Set-Cookie", "session_id=stolen"},
		                 {"Strict-Transport-Security", "max-age=0"},
		                 {"Cache-Control", "no-store\r\nSet-Cookie: session_id=stolen"},
		                 {"Vary", std::string("Cookie\x7f")},
		                 {"content-security-policy", "default-src 'none'"},
		                 {"Location", "//evil.example"},
		                 {"LOCATION", "/\\evil.example"},
		                 {"Location", "https://evil.example/"},
		                 {"Location", ""},
		                 {"Location", "/"},
		                 {"Location", "/troute/here"}};
	}

	// What follows `Prefix` in the path a route was given; none when it does not start so.
	std::optional<std::string> Under(const FRouteRequest& Request, std::string_view Prefix)
	{
		return Request.Path.starts_with(Prefix) ? std::optional(Request.Path.substr(Prefix.size())) : std::nullopt;
	}

	// Two megabytes in one part of the answer: its body, its type, or the name or the value of a header.
	void GiveMuch(std::string_view Part, FRouteReply& Reply)
	{
		const std::string Much(size_t{2} << 20U, 'x');
		if (Part == "body")
		{
			Reply.Body = Much;
		}
		else if (Part == "type")
		{
			Reply.ContentType = Much;
		}
		else
		{
			Reply.Headers = {Part == "name" ? std::pair{Much, std::string("x")} : std::pair{std::string("Vary"), Much}};
		}
	}

	// What the public's route changes: a notice it may not make, a visit it may, answered with the status the path names
	// or thrown, or what it says before it throws. False: the path is none of these.
	bool ChangeAsPublic(FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		if (Request.Path == "/troute/make")
		{
			Base::Create(Env["troute.notice"], Env.Vals({{"name", "by the public"}, {"published", true}}));
			Reply.Status = 200;
			return true;
		}
		if (const std::optional<std::string> Visit = Under(Request, "/troute/visit/"))
		{
			Base::Create(Env["troute.visit"], Env.Vals({{"name", *Visit}}));
			if (*Visit == "thrown")
			{
				throw FError("the visit's secret");
			}
			const std::optional<std::string> Much = Under(Request, "/troute/visit/much-");
			Reply.Status = Much || *Visit == "late" || *Visit == "away" || *Visit == "lost" || *Visit == "fault" ? 200 : std::stoi(*Visit);
			if (Much)
			{
				GiveMuch(*Much, Reply);
			}
			return true;
		}
		if (Request.Path == "/troute/hoard")
		{
			Reply.Status = 200;
			Reply.Body = std::string(40 * Megabyte, 'x');
			return true;
		}
		if (Request.Path == "/troute/again")
		{ // the first visit read, renamed meanwhile by somebody else (the first time alone), then renamed from what was read:
			// one record's change waits, and the clash is found when the work is kept
			static int Tries = 0;
			const FRecordset First = Base::Search(Env["troute.visit"], FDomain().OrderBy("id").Limit(1));
			std::ignore = First.Get("name");
			if (++Tries == 1)
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				const FEnv Theirs(Handle.get());
				Base::Write(Theirs["troute.visit"].Browse({First.Id()}), Theirs.Vals({{"name", "theirs"}}));
				Theirs.Commit();
			}
			Base::Write(First, Env.Vals({{"name", "again " + std::to_string(Tries)}}));
			Reply.Status = 200;
			return true;
		}
		if (Request.Path == "/troute/throws")
		{
			Reply.Status = 200;
			Reply.ContentType = "text/html";
			Reply.Headers = {{"ETag", "\"thrown\""}};
			throw FError("the app's secret");
		}
		return false;
	}

	// The public's route, as the public user: who it is, the notices it reads, what staff read, headers, a status of the
	// path's number, that many headers, the method it was asked with, or what it changes (ChangeAsPublic).
	void AnswerPublic(FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{
		if (Request.Path == "/troute/notices" || Request.Path == "/troute?notices")
		{
			Reply.Status = 200;
			Reply.ContentType = "text/plain; charset=utf-8";
			Reply.Body = NamesSeen(Env);
		}
		else if (Request.Path == "/troute/staff")
		{
			Reply.Status = 200;
			Reply.Body = NamesSeen(Env, "troute.staff");
		}
		else if (Request.Path == "/troute/headers")
		{
			GiveHeaders(Reply);
		}
		else if (const std::optional<std::string> Status = Under(Request, "/troute/status/"))
		{
			Reply.Status = std::stoi(*Status);
			Reply.ContentType = "";
		}
		else if (const std::optional<std::string> Count = Under(Request, "/troute/many/"))
		{
			Reply.Status = 200;
			Reply.Headers.assign(NumberAs<size_t>(std::stoi(*Count)), {"Vary", "Origin"});
		}
		else if (Request.Path == "/troute/method")
		{
			Reply.Status = 200;
			Reply.Body = Request.Method;
		}
		else if (!ChangeAsPublic(Env, Request, Reply))
		{
			SayWho(Env, Request, Reply);
		}
	}

	// What answers a route no app may have: if it is ever asked, the server's own paths were taken over.
	void TakeOver(FEnv /*unused*/, const FRouteRequest& /*unused*/, FRouteReply& Reply)
	{
		Reply.Status = 200;
		Reply.Body = "{\"taken\":true}";
	}
} // namespace

STRATA_STATIC_APP(AppTroute, "troute", "1.0", "base")
{
	App.Register<FTRouteNotice>();
	App.Register<FTRouteVisit>();
	App.Register<FTRouteStaff>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nnotice,Notices,model_troute_notice,base.group_user,1,1,1,1\n"
	                                         "notice_public,Notices,model_troute_notice,base.group_public,1,0,0,0\n"
	                                         "visit_public,Visits,model_troute_visit,base.group_public,1,1,1,0\n"
	                                         "staff,Staff notes,model_troute_staff,base.group_user,1,0,0,0\n");
	App.Route("/api/troute", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ AnswerSignedIn(Env, Request, Reply); });
	App.Route("/api/troute/later", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ TakeOver(Env, Request, Reply); }); // never: the route declared before it covers it
	App.Route("/troute", ST_ROUTE_PUBLIC, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ AnswerPublic(Env, Request, Reply); });
	App.Route("/troutedir/", ST_ROUTE_PUBLIC, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ SayWho(Env, Request, Reply); }); // ends with a slash: covers what lies under it
	App.PublicRoute("/troutefront", FPublicRoute().AnswersFrontPage(), [](FEnv Env, const FRouteRequest&, FRouteReply& Reply)
	{
		Base::Create(Env["troute.visit"], Env.Vals({{"name", "away"}}));
		Reply.Status = 200;
	});
	for (const std::string_view Path : {"/api/models", "/api", "/api/", "/elsewhere", "/tother/x"})
	{
		App.Route(Path, ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
		{ TakeOver(Env, Request, Reply); });
	}
	for (const std::string_view Path : {"/api/tpublic", "/open/troute", "//troute"})
	{
		App.Route(Path, ST_ROUTE_PUBLIC, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
		{ TakeOver(Env, Request, Reply); });
	}
}

// An app that claims a path troute's route covers too: then neither answers it.
STRATA_STATIC_APP(AppTrouteTwin, "troutetwin", "1.0", "base")
{
	App.Route("/api/troute/shared", ST_ROUTE_USER, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ TakeOver(Env, Request, Reply); });
	App.Route("/troute/shared", ST_ROUTE_PUBLIC, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ TakeOver(Env, Request, Reply); });
}

// An app that is there and not installed: its routes are nobody's.
STRATA_STATIC_APP(AppTrouteGone, "troutegone", "1.0", "base")
{
	App.Route("/troutegone", ST_ROUTE_PUBLIC, [](FEnv Env, const FRouteRequest& Request, FRouteReply& Reply)
	{ TakeOver(Env, Request, Reply); });
}

namespace
{
	// An app written without the headers, whose answer has more headers than any app is given, one of them without a name.
	void STRATA_CALL AnswerWithManyHeaders(st_env* /*unused*/, const st_route_request* /*unused*/, st_route_reply* Reply) noexcept
	{
		static std::array<st_route_header, 70> Headers{};
		Headers.fill(st_route_header{.name = "Vary", .name_len = 4, .value = "Origin", .value_len = 6});
		Headers.front().name = nullptr;
		Reply->status = 200;
		Reply->headers = Headers.data();
		Reply->header_count = 70;
	}
	// Its answers that say they hold what they do not: a body or headers that are not there though their length is given, a
	// header value that is not there, a redirect of no length that points at a path.
	void STRATA_CALL AnswerWithWhatIsNotThere(st_env* /*unused*/, const st_route_request* Request, st_route_reply* Reply) noexcept
	{
		static constexpr std::array<st_route_header, 3> Headers{{{.name = "ETag", .name_len = 4, .value = nullptr, .value_len = 5}, {.name = "Location", .name_len = 8, .value = "/x", .value_len = 0}, {.name = "Cache-Control", .name_len = 13, .value = "no-cache", .value_len = 8}}};
		const std::string_view Path(Request->path, NumberCutTo<size_t>(Request->path_len));
		Reply->status = 200;
		Reply->body_len = 5;
		Reply->header_count = 3;
		Reply->headers = Path == "/trouteodd/headers" ? Headers.data() : nullptr;
	}
	int STRATA_CALL DefineTrouteRaw(const st_host_api* Api, st_appdef* App) noexcept
	{
		if (Api == nullptr)
		{
			return 0;
		}
		Api->def_route(App, "/trouteraw", 10, ST_ROUTE_PUBLIC, &AnswerWithManyHeaders);
		Api->def_route(App, "/trouteodd", 10, ST_ROUTE_PUBLIC, &AnswerWithWhatIsNotThere);
		return 1;
	}
	const st_app_info* STRATA_CALL AppTrouteRaw() noexcept
	{
		static const st_app_info Info = Detail::MakeInfo("trouteraw", "1.0", "base", "", &DefineTrouteRaw);
		return &Info;
	}

	// The headers of an answer with this name, in their order, whatever the case they are written in.
	FStrings HeadersNamed(const Server::FReply& Reply, std::string_view Name)
	{
		FStrings Out;
		for (const auto& [Key, Value] : Reply.Headers)
		{
			if (std::ranges::equal(Key, Name, [](char Left, char Right) noexcept
			{ return std::tolower(NumberCutTo<unsigned char>(Left)) == std::tolower(NumberCutTo<unsigned char>(Right)); }))
			{
				Out.push_back(Value);
			}
		}
		return Out;
	}

	// The world the routes are asked in: sal's company has a notice that is published and one that is not.
	struct FRouteWorld : FLoginWorld
	{
		st_id PublicUser = 0;
		FRouteWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "troute", "troutetwin", "trouteraw"})
		{
			AsSystem([&](FEnv& Env)
			{
				PublicUser = Env.Ref("base.user_public").Id();
				Base::Create(Env["troute.notice"], Env.Vals({{"name", "Open house"}, {"published", true}, {"company_id", FValue::Ref(Company)}}));
				Base::Create(Env["troute.notice"], Env.Vals({{"name", "Draft plan"}, {"company_id", FValue::Ref(Company)}}));
				Env.Commit();
			});
		}
		FRouteWorld(const FRouteWorld&) = delete;
		FRouteWorld& operator=(const FRouteWorld&) = delete;
		FRouteWorld(FRouteWorld&&) = delete;
		FRouteWorld& operator=(FRouteWorld&&) = delete;
		~FRouteWorld() = default;
		// Asked by nobody, with this query string as the edge says it.
		static Server::FReply Public(const std::string& Path, const std::string& Query = "")
		{
			return Server::Handle("GET", Path, "", {{Server::QueryString, Query}});
		}
		// The records of the model that are kept, whoever may read them.
		static std::string Kept(const char* Model = "troute.notice")
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = NamesSeen(Env, Model); });
			return Out;
		}
	};

	// The ids that make the public user: its row, its contact's, and the row of its external id.
	struct FPublicIds
	{
		st_id User = 0, Contact = 0, ExternalId = 0;
	};

	// A database of its own with the public's routes and a published notice. `WhileOpen` runs first; then, closed, the
	// public user loses what `Lose` takes away by SQL; opened again, its published notice is for everyone.
	FPublicIds OpenAfterLosing(const char* Name, const std::function<void(const FPublicIds&)>& WhileOpen, const std::function<void(Core::IStore&, const FPublicIds&)>& Lose)
	{
		const std::string Where = Program().Postgres.empty() ? "memory:" + std::string(Name) : FreshSchema(Name);
		CHECK(Start(Where) && Install({"troute"}));
		FPublicIds Ids;
		AsSystem([&](FEnv& Env)
		{
			Ids = {.User = Env.Ref("base.user_public").Id(), .Contact = Env.Ref("base.partner_public").Id(), .ExternalId = Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "base"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "user_public"}}).Id()};
			Base::Create(Env["troute.notice"], Env.Vals({{"name", "Open house"}, {"published", true}, {"company_id", FValue::Ref(Env.Ref("base.main_company").Id())}}));
			Env.Commit();
		});
		WhileOpen(Ids);
		std::string ErrorText;
		CHECK(Host::Close(ErrorText));
		Lose(*Core::MakeStore(Where), Ids);
		CHECK(Host::Open(Where, ErrorText));
		CHECK_EQ(FRouteWorld::Public("/troute/notices").Body, "Open house\n");
		return Ids;
	}

	void PersonAndPublicTests()
	{
		Run("app routes: a signed-in person's route answers as them, and nobody's is refused before the app is asked", []
		{
			const FRouteWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FRemote Asked = AskAs(Sal, "GET", "/api/troute/who");
			CHECK(Asked.Status == 200 && Asked.Body["uid"] == World.Sal && Asked.Body["path"] == "/api/troute/who");
			CHECK_EQ(AskAs(LogIn("admin", AdminPw), "GET", "/api/troute").Body.at("uid"), Administrator());
			CHECK_EQ(AskAs({}, "GET", "/api/troute/who").Status, 401);
			CHECK_EQ(AskAs({}, "POST", "/api/troute/make", 200).Status, 401);
			CHECK_EQ(FRouteWorld::Kept(), "Open house\nDraft plan\n");                             // the app was not asked
			CHECK_EQ(AskAs(Sal, "GET", "/api/troute/later").Body.at("path"), "/api/troute/later"); // the route declared first answers
		});
		Run("app routes: the public's route answers whoever is not logged in as the public user, who reads what is published in every company", []
		{
			const FRouteWorld World;
			MultiCompany(false); // everybody else works in the company they start in
			const Server::FReply Who = FRouteWorld::Public("/troute/who");
			CHECK(Who.Status == 200 && JsonOf(Who).at("uid") == World.PublicUser && Who.Header("Content-Type") == "application/json");
			CHECK(FRouteWorld::Public("/troute/method").Body == "GET" && Server::Handle("POST", "/troute/method", "", {}).Body == "POST");
			st_id Later = 0;
			AsSystem([&](FEnv& Env)
			{
				Later = Base::Create(Env["res.company"], Env.Vals({{"name", "Later Company"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Base::Create(Env["troute.notice"], Env.Vals({{"name", "Later fair"}, {"published", true}, {"company_id", FValue::Ref(Later)}}));
				Base::Create(Env["troute.notice"], Env.Vals({{"name", "Later draft"}, {"company_id", FValue::Ref(Later)}}));
				Env.Commit();
			});
			const Server::FReply Seen = FRouteWorld::Public("/troute/notices");
			CHECK(Seen.Status == 200 && Seen.Body == "Open house\nLater fair\n" && Seen.Header("Content-Type") == "text/plain; charset=utf-8");
			CHECK_EQ(FRouteWorld::Public("/troute", "notices").Body, "Open house\nLater fair\n");
			CHECK_EQ(Server::Handle("GET", "/api/troute/notices", "", LogIn("sal", SalPw)).Body, "Open house\nDraft plan\n");
			// The public changes nothing, and nothing of what it was refused is told.
			const Server::FReply Made = FRouteWorld::Public("/troute/make");
			CHECK(Made.Status == 500 && Has(Made.Body, "the app could not answer"));
			CHECK_EQ(FRouteWorld::Kept(), "Open house\nDraft plan\nLater fair\nLater draft\n");
		});
		Run("app routes: before base has made the public user, the public's routes are not answered, and never as the system", []
		{
			const FRouteWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "base"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "user_public"}}));
				Env.Commit();
			});
			{ // roles are saved and deleted all the same
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Eva);
				const FEnv Env(Handle.get());
				const FRecordset Made = Base::Create(Env["res.groups"], Env.Vals({{"name", "Later"}, {"user_ids", FValue::Link(Env["res.users"].Browse({World.Nia}))}}));
				CHECK(Base::Unlink(Made));
				Env.Commit();
			}
			const Server::FReply Waits = FRouteWorld::Public("/troute/who");
			CHECK(Waits.Status == 503 && !Has(Waits.Body, "uid") && !Has(Waits.Body, "base"));
			CHECK_EQ(FRouteWorld::Public("/troute/notices").Status, 503);
		});
		Run("app routes: a public user whose row is gone, while the database is open, is nobody; at the next start it is made again", []
		{
			const FPublicIds Was = OpenAfterLosing("publicgone", [](const FPublicIds& Ids)
			{
				Core::MakeStore(Program().Opened)->Remove("res_users", {Ids.User});
				CHECK_EQ(FRouteWorld::Public("/troute/notices").Status, 503); // gone while open: the public's pages wait
				const Host::FEnvPtr Handle = Host::NewEnvAs(2);               // and a role is saved, a company made, as before
				const FEnv Admin(Handle.get());
				Base::Create(Admin["res.groups"], Admin.Vals({{"name", "Later"}, {"user_ids", FValue::Link(Admin["res.users"].Browse({2}))}}));
				Base::Create(Admin["res.company"], Admin.Vals({{"name", "Later company"}, {"currency_id", FValue::Ref(Admin.Ref("base.USD").Id())}}));
				Admin.Commit();
			}, [](Core::IStore&, const FPublicIds&) noexcept {});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Public = Env.Ref("base.user_public").Exists();
				CHECK(Public.Num() == 1 && Public.Id() != Was.User && Public.Related("partner_id").Id() == Was.Contact); // its contact as it was
				CHECK(Base::Search(Env["ir.notice"], FDomain{{"key", ST_EQ, "base.user_public"}}).IsEmpty());            // made as shipped: nothing to say
			});
		});
		Run("app routes: a public user whose external id is lost is found again by its login, archived or not, and put back", []
		{
			for (const bool bActive : {false, true})
			{
				const FPublicIds Was = OpenAfterLosing(bActive ? "publiclostactive" : "publiclost", [&](const FPublicIds&)
				{
					if (bActive)
					{
						AsSystem([&](FEnv& Env) { // made active by the system (nobody else may), and a role given
							Base::Write(Env.Ref("base.user_public"), Env.Vals({{"active", true}, {"all_companies", false}}));
							Base::Write(Env.Ref("base.group_user"), Env.Vals({{"user_ids", FValue::Link(Env.Ref("base.user_public"))}}));
							Env.Commit();
						});
					}
				}, [](Core::IStore& Store, const FPublicIds& Ids)
				{ Store.Remove("ir_model_data", {Ids.ExternalId}); });
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Public = Env.Ref("base.user_public").Exists();
					CHECK(Public.Id() == Was.User && !Public.Get("active").AsBool() && Public.Get("all_companies").AsBool() && Public.Related("group_ids").Ids() == std::vector<st_id>{Env.Ref("base.group_public").Id()});
					const FRecordset Notice = Base::Search(Env["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "base.user_public"}});
					const std::string Said(Notice.Get("name").AsStr());
					CHECK(Notice.Num() == 1 && Has(Said, "given back to the user '__public__'") && Has(Said, "Internal User' taken away") == bActive);
				});
			}
		});
		Run("app routes: a public user whose row and external id are gone, its contact too, is made again with a contact of its own", []
		{
			const FPublicIds Was = OpenAfterLosing("publicbothgone", [](const FPublicIds&) noexcept {}, [](Core::IStore& Store, const FPublicIds& Ids)
			{
				Store.Remove("ir_model_data", {Ids.ExternalId});
				Store.Remove("res_users", {Ids.User});
				Store.Remove("res_partner", {Ids.Contact});
			});
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Public = Env.Ref("base.user_public").Exists();
				CHECK(Public.Num() == 1 && Public.Id() != Was.User && Public.Related("partner_id").Exists().Num() == 1 && Public.Related("partner_id").Id() != Was.Contact);
			});
		});
		Run("app routes: a stranger's statement is stopped past limit_time_real, as a signed-in person's", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no statement to stop");
				return;
			}
			const FRouteWorld World;
			RunByHand(Program().Opened, "CREATE FUNCTION t_slow_visit() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_sleep(1.5); RETURN NULL; END $$; "
			                            "CREATE TRIGGER t_slow_visit BEFORE INSERT ON troute_visit FOR EACH STATEMENT EXECUTE FUNCTION t_slow_visit()");
			const std::shared_ptr<void> Restored(nullptr, [](void*) noexcept
			{ Server::GRequestSeconds = 120; });
			Server::GRequestSeconds = 1;
			CHECK(FRouteWorld::Public("/troute/visit/200").Status >= 400 && FRouteWorld::Kept("troute.visit").empty());
			Server::GRequestSeconds = 120;
			CHECK_EQ(FRouteWorld::Public("/troute/visit/200").Status, 200);
		});
	}

	void PublicUserTests()
	{
		Run("the public user: nobody logs in as it, an administrator changes none of what makes it the public's, and nobody deletes it", []
		{
			const FRouteWorld World;
			CHECK(LogIn("__public__", "").empty() && LogIn("__public__", AdminPw).empty());
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Administrator());
				FEnv Env(Handle.get());
				const FRecordset Public = Env["res.users"].Browse({World.PublicUser});
				const std::string Kept = "the public user (base.user_public) is changed by the system only";
				const st_id Settings = Env.Ref("base.group_system").Id();
				CHECK_ERROR(Kept, Base::Write(Public, Env.Vals({{"password", AdminPw}})));
				CHECK_ERROR(Kept, Base::Write(Public, Env.Vals({{"login", "visitor"}})));
				CHECK_ERROR(Kept, Base::Write(Public, Env.Vals({{"active", true}})));
				CHECK_ERROR(Kept, Base::Write(Public, Env.Vals({{"share", false}})));
				CHECK_ERROR(Kept, Base::Write(Public, Env.Vals({{"group_ids", FValue::Ids(&Settings, 1, ST_IDS_ADD)}})));
				CHECK_ERROR(Kept, Base::Write(Env["res.users"].Browse({World.Nia, World.PublicUser}), Env.Vals({{"active", false}})));
				CHECK_ERROR("the public user (base.user_public) cannot be deleted", Base::Unlink(Public));
				CHECK_ERROR(Kept, Base::Write(Public, Env.Vals({{"all_companies", false}})));
				const std::string Own = "a login that begins with '__' is the system's own"; // so that '__public__' is base's alone
				CHECK_ERROR(Own, Base::Create(Env["res.users"], Env.Vals({{"name", "Visitor"}, {"login", "__public__2"}})));
				{
					const FContextScope Given = Env.WithContext({{"default_login", "__public__2"}}); // the login from the defaults
					CHECK_ERROR(Own, Base::Create(Env["res.users"], Env.Vals({{"name", "Visitor"}})));
				}
				CHECK_ERROR(Own, Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"login", "__nia"}})));
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"login", "nia_"}}));
				const FRecordset Contact = Base::Create(Env["res.partner"], Env.Vals({{"name", "Visitor's own"}}));
				CHECK_ERROR(Kept, Base::Write(Contact, Env.Vals({{"user_ids", FValue::Link(Public)}}))); // its contact, from the contact's side
				Base::Write(Public, Env.Vals({{"name", "Visitor"}}));                                    // what does not make it the public's is changed as anybody's
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"share", false}}));         // and another user as before
				Env.Commit();
			}
			CHECK(On(LogIn("admin", AdminPw), "res.users", "write", FJsonDoc{{"ids", {World.PublicUser}}, {"values", {{"password", AdminPw}}}}).Status >= 400);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Public = Env.Ref("base.user_public");
				Base::Write(Public, Env.Vals({{"share", true}})); // the system changes it, and does not delete it either
				CHECK_ERROR("the public user (base.user_public) cannot be deleted", Base::Unlink(Public));
				CHECK(!Public.Get("active").AsBool() && Public.Get("login").AsStr() == "__public__" && Public.Get("name").AsStr() == "Visitor");
				CHECK_EQ(Public.Related("group_ids").Ids(), (std::vector<st_id>{Env.Ref("base.group_public").Id()}));
			});
			CHECK(LogIn("__public__", AdminPw).empty());
		});
		Run("the public user: no role reaches it or leaves it but by the system, from whichever side the link is written", []
		{
			const FRouteWorld World;
			const auto Staff = [] // what every stranger reads, as the public user's access is worked out from its roles
			{ return FRouteWorld::Public("/troute/staff").Status; };
			st_id Extras = 0;
			st_id Limit = 0; // a role of no app the system gave the public user, which counts in one company
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["troute.staff"], Env.Vals({{"name", "Pay rise"}}));
				Extras = Base::Create(Env["res.groups"], Env.Vals({{"name", "Visitors' extras"}, {"user_ids", FValue::Link(Env.Ref("base.user_public"))}})).Id();
				Limit = Base::Create(Env["res.groups.limit"], Env.Vals({{"user_id", FValue::Ref(World.PublicUser)}, {"group_id", FValue::Ref(Extras)}, {"company_ids", FValue::Ids({World.Company})}})).Id();
				Env.Commit();
			});
			CHECK_EQ(Staff(), 500);
			const std::string Kept = "the public user (base.user_public) is changed by the system only";
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.Eva); // manages users and their roles
				FEnv Env(Handle.get());
				const FRecordset Public = Env["res.users"].Browse({World.PublicUser});
				const FRecordset Added = Env["res.groups"].Browse({Extras});
				const FRecordset Users = Env.Ref("base.group_user");
				const FRecordset PublicRole = Env.Ref("base.group_public");
				const FRecordset Settings = Env.Ref("base.group_system");
				CHECK_ERROR(Kept, Base::Write(Users, Env.Vals({{"user_ids", FValue::Link(Public)}})));
				CHECK_ERROR(Kept, Base::Create(Env["res.groups"], Env.Vals({{"name", "Visitors"}, {"user_ids", FValue::Link(Public)}, {"implied_ids", FValue::Link(Settings)}})));
				CHECK_ERROR(Kept, Base::Write(PublicRole, Env.Vals({{"user_ids", FCommand::List({FCommand::Unlink(World.PublicUser)})}}))); // taken out of its role
				CHECK_ERROR(Kept, Base::Create(Env["res.groups"], Env.Vals({{"name", "Under the public"}, {"implied_ids", FValue::Link(Users)}, {"implied_by_ids", FValue::Link(PublicRole)}})));
				CHECK_ERROR("role 'Public' comes with the app 'base'", Base::Write(PublicRole, Env.Vals({{"implied_ids", FValue::Link(Users)}})));
				CHECK_ERROR(Kept, Base::Write(Added, Env.Vals({{"implied_ids", FValue::Link(Users)}})));      // a role of its own built on more
				CHECK_ERROR(Kept, Base::Write(Added, Env.Vals({{"implied_ids", FValue::Link(PublicRole)}}))); // or on another it holds
				CHECK_ERROR(Kept, Base::Unlink(Added));
				const FVals OnlyHere = Env.Vals({{"group_id", FValue::Ref(PublicRole.Id())}, {"company_ids", FValue::Ids({World.Company})}});
				CHECK_ERROR(Kept, Base::Write(Public, Env.Vals({{"role_limit_ids", FCommand::List({FCommand::Create(OnlyHere)})}})));
				const FRecordset Line = Env["res.groups.limit"].Browse({Limit}); // so that its role counts everywhere
				CHECK_ERROR(Kept, Base::Write(Line, Env.Vals({{"user_id", FValue::Ref(World.Nia)}})));
				CHECK_ERROR(Kept, Base::Unlink(Line));
				Base::Write(Users, Env.Vals({{"user_ids", FValue::Link(Env["res.users"].Browse({World.Nia}))}})); // anybody else's roles as before
				Env.Commit();
			}
			{                                                   // nor what its roles may do: from the role's side, or from that of the access rows
				const Host::FEnvPtr Handle = Host::NewEnvAs(2); // the administrator, who holds Settings
				FEnv Env(Handle.get());
				const FRecordset Added = Env["res.groups"].Browse({Extras});
				const st_id Rule = Base::Search(Env.Sudo()["ir.rule"], FDomain()).Ids().front();
				const st_id Model = Base::Search(Env.Sudo()["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "troute.staff"}}).Id();
				const auto Row = [&](st_id Role)
				{ return Env.Vals({{"name", "Strangers read staff notes"}, {"model_id", FValue::Ref(Model)}, {"group_id", FValue::Ref(Role)}, {"perm_read", true}}); };
				for (const char* Switch : {"rule_groups", "forbid_rule_ids", "remove_rule_ids"})
				{
					CHECK_ERROR(Kept, Base::Write(Added, Env.Vals({{Switch, FValue::Ids({Rule})}})));
				}
				CHECK_ERROR(Kept, Base::Write(Added, Env.Vals({{"model_access", FCommand::List({FCommand::Create(Row(Extras))})}})));
				CHECK_ERROR(Kept, Base::Create(Env["ir.model.access"], Row(Extras)));
				Base::Write(Added, Env.Vals({{"name", "Visitors' extras, renamed"}}));                         // what does not say what it may do is changed as before
				const st_id Own = Base::Create(Env["res.groups"], Env.Vals({{"name", "Staff readers"}})).Id(); // a role no stranger holds
				Base::Create(Env["ir.model.access"], Row(Own));
				Env.Commit();
			}
			CHECK(Staff() == 500 && FRouteWorld::Public("/troute/notices").Body == "Open house\n");
			AsSystem([&](FEnv& Env)
			{
				CHECK(Env["res.groups.limit"].Browse({Limit}).Exists().Num() == 1 && Env["res.groups"].Browse({Extras}).Exists().Num() == 1);
			});
			AsSystem([&](FEnv& Env) { // the system may
				Base::Write(Env.Ref("base.group_user"), Env.Vals({{"user_ids", FValue::Link(Env.Ref("base.user_public"))}}));
				Env.Commit();
			});
			const Server::FReply Seen = FRouteWorld::Public("/troute/staff");
			CHECK(Seen.Status == 200 && Seen.Body == "Pay rise\n");
		});
	}

	void RouteLimitTests()
	{
		Run("app routes: no app answers the server's own paths, and of two apps that claim a path neither answers it", []
		{
			const FRouteWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto NotTaken = [](const Server::FReply& Reply) noexcept
			{ return !Has(Reply.Body, "taken"); };
			const Server::FReply Models = Server::Handle("POST", "/api/models/troute.notice/search", FJsonDoc{{"fields", {"name"}}}.dump(), Sal);
			CHECK(Models.Status == 200 && Has(Models.Body, "Open house") && NotTaken(Models));
			const Server::FReply Info = Server::Handle("GET", "/api", "", Sal);
			CHECK(Info.Status == 200 && Has(Info.Body, "\"strata\"") && NotTaken(Info));
			for (const char* Path : {"/elsewhere", "/elsewhere/x", "/tother/x", "//troute", "/troutegone", "/api/troutewide"})
			{
				const Server::FReply Reply = Server::Handle("GET", Path, "", Sal);
				CHECK(Reply.Status == 404 && NotTaken(Reply));
			}
			const Server::FReply Api = FRouteWorld::Public("/api/tpublic");
			CHECK(Api.Status == 401 && NotTaken(Api));
			CHECK(NotTaken(FRouteWorld::Public("/open/troute/x")) && FRouteWorld::Public("/open/troute/x").Status >= 400);
			// Claimed by troute's routes and troutetwin's both.
			const Server::FReply Shared = Server::Handle("GET", "/api/troute/shared", "", Sal);
			CHECK(Shared.Status == 404 && NotTaken(Shared));
			CHECK(FRouteWorld::Public("/troute/shared").Status == 404 && NotTaken(FRouteWorld::Public("/troute/shared")));
			CHECK_EQ(AskAs(Sal, "GET", "/api/troute/sharedx").Body.at("uid"), World.Sal); // a whole segment, or not covered
			const Server::FReply Under = FRouteWorld::Public("/troutedir/page");
			CHECK(Under.Status == 200 && JsonOf(Under).at("path") == "/troutedir/page");
			CHECK_EQ(FRouteWorld::Public("/troutedir").Status, 404);
		});
		Run("app routes: of an answer only the headers an app may set pass, a redirect stays on this server, and its status is one there is", []
		{
			const FRouteWorld World;
			const Server::FReply Moved = FRouteWorld::Public("/troute/headers");
			CHECK(Moved.Status == 302 && Moved.Body == "moved" && Moved.Header("Content-Type") == "text/plain");
			CHECK_EQ(HeadersNamed(Moved, "ETag"), FStrings{Core::Crypto::Sha256Hex("moved")});
			CHECK_EQ(HeadersNamed(Moved, "Location"), (FStrings{"/", "/troute/here"}));
			CHECK_EQ(HeadersNamed(Moved, "Content-Security-Policy"), FStrings{"default-src 'none'; object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'"}); // and what no page goes without
			for (const char* Dropped : {"Set-Cookie", "Strict-Transport-Security", "Cache-Control", "Vary"})
			{
				CHECK(HeadersNamed(Moved, Dropped).empty());
			}
			CHECK_EQ(Sha256Hex(std::string_view()), Core::Crypto::Sha256Hex(""));
			for (const auto& [Given, Answered] : {std::pair{99, 500}, {100, 100}, {599, 599}, {600, 500}})
			{
				const Server::FReply Reply = FRouteWorld::Public("/troute/status/" + std::to_string(Given));
				CHECK(Reply.Status == Answered && Reply.Header("Content-Type") == "application/json");
			}
			CHECK_EQ(HeadersNamed(FRouteWorld::Public("/troute/many/64"), "Vary").size(), size_t{64});
			const Server::FReply TooMany = FRouteWorld::Public("/troute/many/65"); // more than an app is given: a failure, none of them
			CHECK(TooMany.Status == 500 && HeadersNamed(TooMany, "Vary").empty());
			CHECK_EQ(HeadersNamed(FRouteWorld::Public("/trouteraw"), "Vary").size(), size_t{63}); // the host's own limit, less the one without a name
			// What an answer says it holds and does not is passed on as nothing.
			const Server::FReply Odd = FRouteWorld::Public("/trouteodd/body");
			CHECK(Odd.Status == 200 && Odd.Body.empty() && Odd.Header("Content-Type") == "application/json" && HeadersNamed(Odd, "Cache-Control").empty());
			const Server::FReply OddHeaders = FRouteWorld::Public("/trouteodd/headers");
			CHECK(HeadersNamed(OddHeaders, "ETag").empty() && HeadersNamed(OddHeaders, "Location").empty());
			CHECK_EQ(HeadersNamed(OddHeaders, "Cache-Control"), FStrings{"no-cache"});
		});
		Run("app routes: what a person's route changed stays when it answers below 400, and goes when it refuses or fails", []
		{
			const FRouteWorld World;
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			for (const auto& [Name, Answered] : {std::pair{"200", 200}, {"399", 399}, {"400", 400}, {"99", 500}, {"100", 100}})
			{
				CHECK_EQ(Server::Handle("POST", "/api/troute/make", Name, Sal).Status, Answered);
			}
			// A clash with somebody else's work, whatever the app made of it, has the work done again.
			const Server::FReply Clashed = Server::Handle("POST", "/api/troute/clash", "", Sal);
			CHECK(Clashed.Status == 200 && Clashed.Body == "2");
			// Refused when it is kept; and a database that is away then, which is no refusal.
			const Server::FReply Late = Server::Handle("POST", "/api/troute/visit", "late", Sal);
			CHECK(Late.Status == 409 && Has(Late.Body, "found at the end"));
			const Server::FReply Away = Server::Handle("POST", "/api/troute/visit", "away", Sal);
			CHECK(Away.Status == 503 && Has(Away.Body, "the database cannot be reached at the moment") && Away.Header("Retry-After") == "5");
			const Server::FReply Lost = Server::Handle("POST", "/api/troute/visit", "lost", Sal); // nor is a connection to it that broke
			CHECK(Lost.Status == 500 && Has(Lost.Body, "\"connection_lost\"") && Has(Lost.Body, "whether this was done is not known"));
			CHECK(NoticesOf("server").empty());
			CHECK_EQ(FRouteWorld::Kept("troute.visit"), "");
			const Server::FReply Half = Server::Handle("POST", "/api/troute/half", "", Sal); // nobody is told to ask for it again
			CHECK(Half.Status == 500 && Has(Half.Body, "\"connection_lost\"") && Has(Half.Body, "a part of this was done and kept"));
			CHECK_EQ(FRouteWorld::Kept("troute.visit"), "half\n");
			const Server::FReply Thrown = Server::Handle("POST", "/api/troute/make", "thrown", Sal);
			CHECK(Thrown.Status == 500 && Has(Thrown.Body, "the app could not answer") && !Has(Thrown.Body, "1234"));
			CHECK_EQ(FRouteWorld::Kept(), "Open house\nDraft plan\n200\n399\n100\n");
			// Of what a route said before it threw nothing is passed on.
			const Server::FReply Said = FRouteWorld::Public("/troute/throws");
			CHECK(Said.Status == 500 && Said.Header("Content-Type") == "application/json" && HeadersNamed(Said, "ETag").empty() && !Has(Said.Body, "secret"));
		});
		Run("app routes: what the public's route made, as far as its role lets it, stays when it answers below 400, and goes when it refuses or fails", []
		{
			const FRouteWorld World;
			for (const auto& [Name, Answered] : {std::pair{"200", 200}, {"399", 399}, {"400", 400}, {"99", 500}, {"thrown", 500}})
			{
				CHECK_EQ(FRouteWorld::Public("/troute/visit/" + std::string(Name)).Status, Answered);
			}
			CHECK_EQ(FRouteWorld::Kept("troute.visit"), "200\n399\n");
			const Server::FReply Late = FRouteWorld::Public("/troute/visit/late"); // refused when kept: the stranger is not told why
			CHECK(Late.Status == 409 && !Has(Late.Body, "secret") && FRouteWorld::Kept("troute.visit") == "200\n399\n");
			const Server::FReply Away = FRouteWorld::Public("/troute/visit/away"); // the database was: the stranger may ask again
			CHECK(Away.Status == 503 && Has(Away.Body, "the database cannot be reached at the moment") && FRouteWorld::Kept("troute.visit") == "200\n399\n");
			CHECK(HeadersNamed(Away, Server::Behind::FrontPage).empty());
			AsSystem([](FEnv& Env)
			{
				Env.SetSetting("front_page_id", FValue::Ref(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "troute"}}).Id()));
				Env.Commit();
			});
			const Server::FReply Front = FRouteWorld::Public("/"); // and the client's page does not take the place of the app's
			CHECK(Front.Status == 503 && Front.Body == Away.Body && Front.Header("Retry-After") == "5" && Front.Header(Server::Behind::FrontPage) == "1");
			const Server::FReply Lost = FRouteWorld::Public("/troute/visit/lost");
			CHECK(NoticesOf("server").empty());
			const Server::FReply Fault = FRouteWorld::Public("/troute/visit/fault"); // the app's fault found when kept: a fault, not a refusal
			CHECK(Fault.Status == 500 && !Has(Fault.Body, "depends") && FRouteWorld::Kept("troute.visit") == "200\n399\n");
			CHECK_EQ(JsonOf(Fault), FJsonDoc({{"error", {{"message", "the server could not carry out the request"}}}}));
			CHECK(Lost.Status == 500 && Lost.Body == Fault.Body && Lost.Headers == Fault.Headers); // that the database was lost a stranger is not told
			for (const char* Part : {"body", "type", "name", "value"})
			{ // an answer the host has no memory for a part of: a failure, and undone, not a 200 that says less
				Host::SetMemoryLimit(1);
				const Server::FReply Much = FRouteWorld::Public("/troute/visit/much-" + std::string(Part));
				Host::SetMemoryLimit(0);
				CHECK(Much.Status == 500 && Much.Body.size() < 1000 && FRouteWorld::Kept("troute.visit") == "200\n399\n");
			}
			if (IsMemoryCounted())
			{ // more than the app may take for itself: why, instead of the app's own "could not answer"
				const FSmallMemory Small(Megabyte);
				const Server::FReply Hoard = FRouteWorld::Public("/troute/hoard");
				CHECK(Hoard.Status == 422 && Has(Hoard.Body, Core::TooMuchHeld));
			}
			CHECK_EQ(FRouteWorld::Public("/troute/again").Status, 200); // a clash found when it was kept: done again
			CHECK_EQ(FRouteWorld::Kept("troute.visit"), "again 2\n399\n");
			const Server::FReply Made = FRouteWorld::Public("/troute/make"); // a notice the public may only read
			CHECK(Made.Status == 500 && Has(Made.Body, "the app could not answer"));
			CHECK_EQ(FRouteWorld::Kept(), "Open house\nDraft plan\n");
		});
		Run("app routes: over the network the handler is given the path as it was sent and the query string, and only the path finds the route", []
		{
			const FRouteWorld World;
			Server::FServer Listening;
			std::string ErrorText;
			CHECK(Listening.Start("127.0.0.1", 0, ErrorText));
			const auto Ask = [&](const std::string& Target)
			{ return Server::Request("127.0.0.1", Listening.Port(), "GET", Target); };
			const Server::FReply Notices = Ask("/troute?notices");
			CHECK(Notices.Status == 200 && Notices.Body == "Open house\n");
			const Server::FReply Asked = Ask("/troute/who%3Fx%253F%23y?a=1&b=%26?");
			CHECK(Asked.Status == 200 && JsonOf(Asked).at("path") == "/troute/who%3Fx%253F%23y?a=1&b=%26?");
			CHECK_EQ(JsonOf(Ask("/troute/who")).at("path"), "/troute/who");
			CHECK_EQ(JsonOf(Ask("/troute/who/a%20b%09c%7F")).at("path"), "/troute/who/a%20b%09c%7F"); // a space, a tab and a delete character as sent
			const Server::FReply Inside = Ask("/troute%3Fnotices");                                   // a '?' of the path: not under /troute
			CHECK(Inside.Status == 404 && !Has(Inside.Body, "Open house"));
			const Server::FHeaders Sal = LogIn("sal", SalPw); // nor is it among the server's own paths
			CHECK(Server::Request("127.0.0.1", Listening.Port(), "GET", "/api/session?x", "", Sal).Status == 200 && Server::Request("127.0.0.1", Listening.Port(), "GET", "/api/session%3Fx", "", Sal).Status == 404);
			// What a public route made is kept over the network as inside: below 400, and undone otherwise.
			for (const int Status : {200, 399, 400, 500})
			{
				CHECK_EQ(Ask("/troute/visit/" + std::to_string(Status)).Status, Status);
			}
			CHECK_EQ(FRouteWorld::Kept("troute.visit"), "200\n399\n");
			// What a request says of itself among its headers is not its query string.
			const Server::FReply Said = Server::Request("127.0.0.1", Listening.Port(), "GET", "/troute/who", "", {{Server::QueryString, "notices"}});
			CHECK_EQ(JsonOf(Said).at("path"), "/troute/who");
		});
	}

	void RouteDeclarationTests()
	{
		Run("app routes: one with no clean path prefix, no access there is or nothing to answer it refuses its app", []
		{
			const st_host_api& Api = Core::FRuntime::AppApi();
			auto* const Answer = &AnswerWithManyHeaders;
			const std::string Longest = "/" + std::string(199, 'a');
			for (const auto& [Prefix, Access, Function] : {std::tuple<std::string, uint32_t, st_route_fn>{"x", ST_ROUTE_PUBLIC, Answer},
			                                               {"/", ST_ROUTE_PUBLIC, Answer},
			                                               {Longest + "a", ST_ROUTE_PUBLIC, Answer},
			                                               {"/a b", ST_ROUTE_PUBLIC, Answer},
			                                               {"/a?b", ST_ROUTE_PUBLIC, Answer},
			                                               {"/a#b", ST_ROUTE_PUBLIC, Answer},
			                                               {"/a\x7f", ST_ROUTE_PUBLIC, Answer},
			                                               {"/a\x1f", ST_ROUTE_PUBLIC, Answer},
			                                               {"/ok", 0U, Answer},
			                                               {"/ok", ST_ROUTE_PUBLIC + 1U, Answer},
			                                               {"/ok", ST_ROUTE_PUBLIC, nullptr}})
			{
				Core::FAppDef App;
				App.Name = "troutebad";
				const Core::FOpenDefinition Open(App, Core::FOpenDefinition::EAsked::Code);
				Api.def_route(Core::AppSide<st_appdef>(&App), Prefix.data(), Prefix.size(), Access, Function);
				CHECK(Has(App.Error, "a route needs a clean path prefix and a valid access") && App.Routes.empty());
			}
			Core::FAppDef Kept;
			Kept.Name = "troutekept";
			const Core::FOpenDefinition Open(Kept, Core::FOpenDefinition::EAsked::Code);
			for (const auto& [Prefix, Access] : {std::pair<std::string, uint32_t>{"/a", ST_ROUTE_PUBLIC}, {Longest, ST_ROUTE_USER}, {"/~!", ST_ROUTE_USER}})
			{
				Api.def_route(Core::AppSide<st_appdef>(&Kept), Prefix.data(), Prefix.size(), Access, Answer);
			}
			CHECK(Kept.Error.empty() && Kept.Routes.size() == 3 && Kept.Routes.at(1).Prefix == Longest && Kept.Routes.at(1).Access == ST_ROUTE_USER);
			Core::FAppDef Nothing;
			const Core::FOpenDefinition Inner(Nothing, Core::FOpenDefinition::EAsked::Code);
			Api.def_route(Core::AppSide<st_appdef>(&Nothing), nullptr, 3, ST_ROUTE_USER, Answer);
			CHECK(!Nothing.Error.empty() && Nothing.Routes.empty());
		});
	}

	void ServerAppRouteTestsEach()
	{
		PersonAndPublicTests();
		PublicUserTests();
		RouteLimitTests();
		RouteDeclarationTests();
	}
} // namespace

extern const FArea ServerAppRouteTests;
constinit const FArea ServerAppRouteTests("app routes", {&AppTroute, &AppTrouteTwin, &AppTrouteGone, &AppTrouteRaw}, ServerAppRouteTestsEach);
