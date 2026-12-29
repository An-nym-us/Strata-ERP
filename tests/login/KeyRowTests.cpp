// The rows that let somebody in (a login, an API key, a link to choose a password, a passkey, an AI agent and what it may
// touch): made and changed by their own flows alone, whoever asks and under sudo too (ROADMAP 351); ended through the
// routes, which write down who ended them.
#include "login/AuthParts.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "login/PasswordLinks.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include "access/Access.h"
#include "basics/Crypto.h"
#include "models/Registry.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// A row of a kind that lets somebody in, as somebody who wants in as another would write it: with a token of their own.
	struct FKeyRow
	{
		const char* Model;
		FJsonDoc Values;
	};

	std::vector<FKeyRow> RowsLettingIn(st_id Whose, st_id Agent, const std::string& Chosen)
	{
		const std::string Hash = Core::Crypto::Sha256Hex(Chosen);
		return {{.Model = "res.users.session", .Values = {{"user_id", Whose}, {"kind", "session"}, {"token_hash", Hash}}},
		        {.Model = "res.users.apikeys", .Values = {{"name", "mine"}, {"user_id", Whose}, {"index", Chosen.substr(0, 8)}, {"key", "$sha256$" + Hash}}},
		        {.Model = "res.users.password_link", .Values = {{"user_id", Whose}, {"kind", "reset"}, {"key_hash", Hash}, {"expires", "2999-01-01 00:00:00"}}},
		        {.Model = "res.users.passkey", .Values = {{"user_id", Whose}, {"name", "mine"}, {"credential_id", Hash}, {"public_key", Hash}, {"host", "localhost"}, {"sign_count", 0}}},
		        {.Model = "res.users.agent", .Values = {{"name", "mine"}, {"user_id", Whose}, {"index", Chosen.substr(0, 8)}, {"key_hash", Hash}}},
		        {.Model = "res.users.agent.app", .Values = {{"agent_id", Agent}, {"app", "base"}, {"may_look", true}, {"may_change", true}, {"may_delete", true}}}};
	}

	// The values of a row as the host takes them, read from the JSON a request sends: texts, yes-or-no, links ("..._id")
	// and numbers.
	FVals ValsOf(const Strata::FEnv& Env, const FJsonDoc& Values)
	{
		FVals Out = Env.Vals({});
		for (const auto& [Name, Value] : Values.items())
		{
			if (Value.is_string())
			{
				Out.Set(Name, FValue(std::string_view(Value.get_ref<const std::string&>())));
			}
			else if (Value.is_boolean())
			{
				Out.Set(Name, FValue(Value.get<bool>()));
			}
			else
			{
				Out.Set(Name, Name.ends_with("_id") ? FValue::Ref(Value.get<st_id>()) : FValue(Value.get<int64_t>()));
			}
		}
		return Out;
	}

	// The values without the fields that are never sent, which a request is refused as naming fields that are not there
	// (400): what is left reaches the check.
	FJsonDoc Sendable(FJsonDoc Values)
	{
		for (const char* Secret : {"token_hash", "key", "key_hash", "credential_id", "public_key", "question"})
		{
			Values.erase(Secret);
		}
		return Values;
	}

	// A row of every other kind the login code keeps: what else it lets somebody in by, and what it writes down of it.
	std::vector<FKeyRow> RowsOfTheLoginCode(st_id Whose, st_id Agent)
	{
		return {{.Model = "res.users.twofactor", .Values = {{"user_id", Whose}, {"last_step", 7}}},
		        {.Model = "res.users.history", .Values = {{"user_id", Whose}, {"what", "key_made"}}},
		        {.Model = "res.users.passkey.answered", .Values = {{"question", "a question"}, {"ends", int64_t{4000000000}}}},
		        {.Model = "res.users.agent.deed", .Values = {{"agent_id", Agent}, {"tool", "look"}}}};
	}
	// Gives the administrator a role that may do everything with these models, as far as a role can say so.
	void AllowAll(const std::set<std::string>& Models)
	{
		AsSystem([&](Strata::FEnv& Env)
		{
			const FRecordset Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "Everything of logins"}}));
			for (const std::string& Model : Models)
			{
				std::string Name = Model;
				std::ranges::replace(Name, '.', '_');
				Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref("base.model_" + Name).Id())}, {"group_id", FValue::Ref(Role.Id())}, {"perm_read", true}, {"perm_write", true}, {"perm_create", true}, {"perm_unlink", true}}));
			}
			Base::Write(Env["res.users"].Browse({Administrator()}), Env.Vals({{"group_ids", FValue::Link(Role)}}));
			Env.Commit();
		});
	}

	// Each way to make or change such a row by hand: as the system, as an administrator, under sudo, and through the API.
	// Every one is refused, and nothing is kept.
	void CheckRefusedEveryWay(const Server::FHeaders& Admin, const char* Model, const std::function<FRecordset(const Strata::FEnv&)>& ByHand, const char* Action, const FJsonDoc& Body)
	{
		auto System = Host::NewEnv();
		CHECK_ACCESS("made and changed by", ByHand(Strata::FEnv(System.get())));
		auto AsAdmin = Host::NewEnvAs(Administrator());
		CHECK_ACCESS("made and changed by", ByHand(Strata::FEnv(AsAdmin.get())));
		CHECK_ACCESS("made and changed by", ByHand(Strata::FEnv(AsAdmin.get()).Sudo()));
		CHECK_EQ(On(Admin, Model, Action, Body).Status, 403);
	}

	void KeyRowTests()
	{
		Run("keys to log in: neither an administrator, nor sudo, nor the system makes or changes one by hand; their flows do", [&]
		{
			CHECK(Start(Storage("keyrows")));
			FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FRemote Key = AskAs(Sal, "POST", "/api/session/apikeys", FJsonDoc{{"name", "script"}, {"password", SalPw}});
			const FRemote Agent = AskAs(Sal, "POST", "/api/session/agents", FJsonDoc{{"name", "helper"}, {"password", SalPw}, {"apps", FJsonDoc::array({FJsonDoc{{"app", "sale"}, {"look", true}, {"change", false}, {"delete", false}}})}});
			CHECK(Key.Status == 200 && Agent.Status == 200);
			const st_id AgentId = Agent.Body.value("id", st_id{0});
			const std::string Chosen = Core::Crypto::Hex(Core::Crypto::RandomBytes(20));
			for (const FKeyRow& Row : RowsLettingIn(World.Sal, AgentId, Chosen))
			{
				CheckRefusedEveryWay(Admin, Row.Model, [&](const Strata::FEnv& Env)
				{ return Base::Create(Env[Row.Model], ValsOf(Env, Row.Values)); }, "create", FJsonDoc{{"values", Sendable(Row.Values)}});
			}
			CHECK_EQ(AskAs(With(Chosen), "GET", "/api/session").Status, 401);
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Chosen}}, "GET", "/api").Status, 401);
			// sal's own rows, of every kind, made by the login code, are changed by no one by hand either: given to nia, or
			// what the agent may do widened.
			std::map<std::string, st_id> Theirs;
			AsSystem([&](Strata::FEnv& Env)
			{
				for (const char* Model : {"res.users.session", "res.users.apikeys", "res.users.agent"})
				{
					Theirs[Model] = Base::Search(Env[Model], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}}).Ids().front();
				}
				Theirs["res.users.agent.app"] = Base::Search(Env["res.users.agent.app"], FDomain{{.Field = "agent_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(AgentId)}}).Ids().front();
				for (const FKeyRow& Row : RowsLettingIn(World.Sal, AgentId, Core::Crypto::NewToken()))
				{
					if (std::string_view(Row.Model) == "res.users.passkey" || std::string_view(Row.Model) == "res.users.password_link")
					{
						Theirs[Row.Model] = Core::Auth::MakeKeyRow(Env, Row.Model, ValsOf(Env, Row.Values)).Id();
					}
				}
				Env.Commit();
			});
			CHECK_EQ(Theirs.size(), size_t{6});
			for (const auto& [Model, Id] : Theirs)
			{
				const bool bApp = Model == "res.users.agent.app";
				const char* Field = bApp ? "may_delete" : "user_id";
				const FJsonDoc Value = bApp ? FJsonDoc(true) : FJsonDoc(World.Nia);
				CheckRefusedEveryWay(Admin, Model.c_str(), [&](const Strata::FEnv& Env)
				{
					Base::Write(Env[Model].Browse({Id}), ValsOf(Env, FJsonDoc{{Field, Value}}));
					return FRecordset();
				}, "write", FJsonDoc{{"ids", {Id}}, {"values", {{Field, Value}}}});
			}
			// Their flows still make and change them: sal is logged in, and the key and the agent let in.
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 200);
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Key.Text("key")}}, "GET", "/api").Status, 200);
			CHECK_EQ(AskAs({{"Authorization", "Bearer " + Agent.Text("key")}}, "POST", "/api/mcp", FJsonDoc{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}}).Status, 200);
		});

		Run("keys to log in: no role lets a request make, change or delete any row the login code keeps, two-factor logins and the history among them", [&]
		{
			const FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			std::set<std::string> Models; // every one there is, a new one too
			{
				const Host::FEnvPtr Handle = Host::NewEnv();
				for (const auto& Model : Core::Owner(Handle.get())->ModelRegistry->AllModels())
				{
					if (Model->NameText.starts_with("res.users.") && !Model->bAbstract)
					{
						CHECK_EQ(Model->NameText + (Model->bByCode ? "" : " is open to roles"), Model->NameText);
						Models.insert(Model->NameText);
					}
				}
			}
			std::map<std::string, std::pair<st_id, FJsonDoc>> Rows; // the row of each model, and values for it
			AsSystem([&](Strata::FEnv& Env)
			{
				const st_id Agent = Core::Auth::MakeKeyRow(Env, "res.users.agent", Env.Vals({{"name", "helper"}, {"user_id", FValue::Ref(World.Sal)}, {"index", "12345678"}, {"key_hash", "x"}})).Id();
				for (const FKeyRow& Row : RowsLettingIn(World.Sal, Agent, Core::Crypto::NewToken()))
				{
					const st_id Made = Core::Auth::MakeKeyRow(Env, Row.Model, ValsOf(Env, Row.Values)).Id();
					Rows.insert_or_assign(Row.Model, std::pair(Made, Sendable(Row.Values)));
				}
				for (const FKeyRow& Row : RowsOfTheLoginCode(World.Sal, Agent))
				{
					const st_id Made = Base::Create(Env[Row.Model], ValsOf(Env, Row.Values)).Id();
					Rows.insert_or_assign(Row.Model, std::pair(Made, Sendable(Row.Values)));
				}
				Env.Commit();
			});
			AllowAll(Models);
			for (const std::string& Model : Models)
			{
				CHECK_EQ(Model + (Rows.contains(Model) ? "" : " is not tried here"), Model);
				const auto& [Id, Values] = Rows[Model];
				const FJsonDoc Ids = FJsonDoc::array({Id});
				CHECK_EQ(Model + std::to_string(On(Admin, Model, "read", {{"ids", Ids}, {"fields", {"id"}}}).Status), Model + "200");
				CHECK_EQ(Model + std::to_string(On(Admin, Model, "create", {{"values", Values}}).Status), Model + "403");
				CHECK_EQ(Model + std::to_string(On(Admin, Model, "write", {{"ids", Ids}, {"values", Values}}).Status), Model + "403");
				CHECK_EQ(Model + std::to_string(On(Admin, Model, "unlink", {{"ids", Ids}}).Status), Model + "403");
				AsSystem([&, Row = Id](Strata::FEnv& Env)
				{ CHECK_EQ(Base::SearchCount(Env[Model], FDomain{{"id", ST_EQ, Row}}), int64_t{1}); });
			}
		});

		Run("keys to log in: an administrator ends a login or a key, or resets a password, through the routes alone, and it is written down", [&]
		{
			CHECK(Start(Storage("keyends")));
			FLoginWorld World;
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const FRemote Key = AskAs(Sal, "POST", "/api/session/apikeys", FJsonDoc{{"name", "script"}, {"password", SalPw}});
			st_id Login = 0;
			AsSystem([&](Strata::FEnv& Env)
			{ Login = Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}}).Id(); });
			// Not by deleting the rows: that would leave nothing written down.
			CHECK_EQ(On(Admin, "res.users.session", "unlink", FJsonDoc{{"ids", {Login}}}).Status, 403);
			CHECK_EQ(On(Admin, "res.users.apikeys", "unlink", FJsonDoc{{"ids", {Key.Body.value("id", st_id{0})}}}).Status, 403);
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 200);
			const auto Written = [&](const char* What, st_id By = Administrator())
			{
				int64_t Count = 0;
				AsSystem([&](Strata::FEnv& Env)
				{ Count = Base::SearchCount(Env["res.users.history"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "what", .OperatorCode = ST_EQ, .Value = What}, {.Field = "by_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(By)}}); });
				return Count;
			};
			CHECK_EQ(AskAs(Admin, "POST", "/api/session/logins/end", FJsonDoc{{"id", Login}}).Status, 200);
			CHECK_EQ(AskAs(Sal, "GET", "/api/session").Status, 401);
			CHECK_EQ(Written("login_ended"), int64_t{1});
			CHECK_EQ(AskAs(Admin, "POST", "/api/session/apikeys/revoke", FJsonDoc{{"id", Key.Body.value("id", st_id{0})}}).Status, 200);
			CHECK_EQ(Written("key_revoked"), int64_t{1});
			CHECK_EQ(AskAs(Admin, "POST", "/api/session/password/give", FJsonDoc{{"id", World.Sal}, {"password", AdminPw}, {"new", "sal's next password"}}).Status, 200);
			CHECK_EQ(Written("password_given"), int64_t{1});
			const FRemote Link = AskAs(Admin, "POST", "/api/session/password/link", FJsonDoc{{"id", World.Sal}, {"password", AdminPw}});
			CHECK_EQ(Link.Status, 200);
			CHECK_EQ(Written("password_link_made"), int64_t{1});
			// The link is still made by its own flow, and chooses a password.
			CHECK_EQ(AskAs({}, "POST", "/api/session/password/choose", FJsonDoc{{"key", Link.Text("key")}, {"new", "sal's chosen password"}}).Status, 200);
			// sal ending a login of sal's own, one or all the others, is written down as theirs, once each time.
			const Server::FHeaders One = LogIn("sal", "sal's chosen password");
			const Server::FHeaders Two = LogIn("sal", "sal's chosen password");
			CHECK(!One.empty() && !Two.empty());
			st_id Latest = 0;
			AsSystem([&](Strata::FEnv& Env)
			{
				const auto Ids = Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "kind", .OperatorCode = ST_EQ, .Value = "session"}}).Ids();
				Latest = *std::ranges::max_element(Ids); // the login of Two, made last
			});
			CHECK_EQ(AskAs(One, "POST", "/api/session/logins/end", FJsonDoc{{"id", Latest}}).Status, 200);
			CHECK(AskAs(Two, "GET", "/api/session").Status == 401 && AskAs(One, "GET", "/api/session").Status == 200);
			CHECK_EQ(Written("login_ended", World.Sal), int64_t{1});
			CHECK_EQ(Written("login_ended"), int64_t{1});
			const Server::FHeaders Three = LogIn("sal", "sal's chosen password");
			CHECK_EQ(AskAs(One, "POST", "/api/session/logins/end", FJsonDoc{{"others", true}}).Status, 200);
			CHECK(AskAs(Three, "GET", "/api/session").Status == 401 && AskAs(One, "GET", "/api/session").Status == 200);
			CHECK_EQ(Written("login_ended", World.Sal), int64_t{2});
			CHECK_EQ(AskAs(One, "POST", "/api/session/logins/end", FJsonDoc{{"others", true}}).Status, 200);
			CHECK_EQ(Written("login_ended", World.Sal), int64_t{2}); // nothing was left to end
		});

		Run("keys to log in: who manages users takes back a link to choose a password through its route, and it is written down; nobody else can, and the answer never tells whether there was one", [&]
		{
			CHECK(Start(Storage("linkends")));
			FLoginWorld World;
			st_id Otto = 0; // manages users, and works in another company
			AsSystem([&](Strata::FEnv& Env)
			{
				const st_id Elsewhere = Base::Create(Env["res.company"], Env.Vals({{"name", "Elsewhere"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Otto = Base::Create(Env["res.users"], Env.Vals({{"name", "otto"}, {"login", "otto"}, {"password", "otto's own password"}, {"group_ids", FValue::Ids({Env.Ref("base.group_erp_manager").Id()})}, {"company_id", FValue::Ref(Elsewhere)}, {"company_ids", FValue::Ids({Elsewhere})}})).Id();
				Env.Commit();
			});
			const Server::FHeaders Admin = LogIn("admin", AdminPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Ottos = LogIn("otto", "otto's own password");
			const auto Ended = [&](st_id By)
			{
				int64_t Count = 0;
				AsSystem([&](Strata::FEnv& Env)
				{ Count = Base::SearchCount(Env["res.users.history"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}, {.Field = "what", .OperatorCode = ST_EQ, .Value = "password_link_ended"}, {.Field = "by_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(By)}}); });
				return Count;
			};
			const auto MakeLink = [&]
			{ return AskAs(Admin, "POST", "/api/session/password/link", FJsonDoc{{"id", World.Sal}, {"password", AdminPw}}).Text("key"); };
			const auto Chooses = [&](const std::string& Key)
			{ return AskAs({}, "POST", "/api/session/password/choose", FJsonDoc{{"key", Key}, {"new", "a password of sal's choosing"}}).Status == 200; };
			const std::string First = MakeLink();
			CHECK(!First.empty());
			const FJsonDoc EndSals{{"id", World.Sal}};
			CHECK_EQ(AskAs(Nia, "POST", "/api/session/password/link/end", EndSals).Status, 403);
			CHECK_EQ(AskAs(Sal, "POST", "/api/session/password/link/end", EndSals).Status, 403); // who may read the user, and manages nobody
			CHECK_EQ(Ended(World.Sal), int64_t{0});
			CHECK_EQ(AskAs({}, "POST", "/api/session/password/link/end", EndSals).Status, 401);
			CHECK_EQ(AskAs(Admin, "POST", "/api/session/password/link/end", FJsonDoc::object()).Status, 422);
			CHECK_EQ(Ended(Administrator()), int64_t{0});
			const FRemote Done = AskAs(Admin, "POST", "/api/session/password/link/end", EndSals);
			CHECK_EQ(Done.Status, 200);
			CHECK_EQ(Ended(Administrator()), int64_t{1});
			CHECK(!Chooses(First));
			// None left, or no such user: the same answer, and nothing written.
			for (const st_id Whose : {World.Sal, st_id{987654}})
			{
				const FRemote Again = AskAs(Admin, "POST", "/api/session/password/link/end", FJsonDoc{{"id", Whose}});
				CHECK(Again.Status == Done.Status && Again.Body == Done.Body);
			}
			CHECK_EQ(Ended(Administrator()), int64_t{1});
			// Who manages users does so in every company (base.res_users_rule_erp_manager): as they give a password, they end a link.
			const std::string Second = MakeLink();
			CHECK_EQ(AskAs(Ottos, "POST", "/api/session/password/link/end", EndSals).Status, 200);
			CHECK_EQ(Ended(Otto), int64_t{1});
			CHECK(!Chooses(Second));
			// One not taken back still chooses a password.
			CHECK(Chooses(MakeLink()));
			// Nor does who manages users end the link of a user they may see and not change (743).
			const std::string Kept = MakeLink();
			const auto KeepFromChanges = [](bool bKept)
			{
				AsSystem([&](Strata::FEnv& Env)
				{
					if (bKept)
					{
						Base::Create(Env["ir.rule"], Env.Vals({{"name", "nobody changes a user"}, {"model_id", FValue::Ref(Env.Ref("base.model_res_users").Id())}, {"domain_force", "[('id', '=', 0)]"}, {"global", true}, {"perm_read", false}, {"perm_write", true}, {"perm_create", false}, {"perm_unlink", false}}));
					}
					else
					{
						Base::Unlink(Base::Search(Env["ir.rule"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "nobody changes a user"}}));
					}
					Env.Commit();
				});
			};
			KeepFromChanges(true);
			const FRemote Refused = AskAs(Ottos, "POST", "/api/session/password/link/end", EndSals);
			CHECK(Refused.Status == Done.Status && Refused.Body == Done.Body); // the answer tells nothing
			CHECK_EQ(Ended(Otto), int64_t{1});
			KeepFromChanges(false);
			CHECK(Chooses(Kept));
			// Nor does who manages users end the link of a user they may not see: a rule brought in from elsewhere, whose
			// conditions nothing here can read, hides every user from everybody.
			const std::string Third = MakeLink();
			CHECK(!Third.empty());
			AsSystem([](Strata::FEnv& Env)
			{
				Base::Create(Env["ir.rule"], Env.Vals({{"name", "imported"}, {"model_id", FValue::Ref(Env.Ref("base.model_res_users").Id())}, {"global", true}, {"domain_force", "[(1, '=', 1)]"}}));
				Env.Commit();
			});
			Core::Auth::EndPasswordLink(Administrator(), World.Sal);
			CHECK_EQ(Ended(Administrator()), int64_t{1});
			CHECK(Chooses(Third));
		});
	}

	void LoginKeyRowTestsEach()
	{
		KeyRowTests();
	}
} // namespace

extern const FArea LoginKeyRowTests;
constinit const FArea LoginKeyRowTests("keys to log in", {}, LoginKeyRowTestsEach);
