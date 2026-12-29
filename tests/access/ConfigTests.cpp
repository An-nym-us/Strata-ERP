// The settings apps declare: whose value holds (a company's own, its parent company's, the one
// everyone starts with, a user's own), who may read and change them, secrets, the Odoo key a
// setting takes over, what an upgrade and an uninstall leave, and the switch that stands for a role.
#include "Strata/Sdk.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "login/AuthParts.h"
#include "login/Passwords.h"
#include "mounting/Runtime.h"
#include "storage/Store.h"
#include "worlds/LoginWorld.h"
#include "worlds/SentFiles.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <Strata/TextPatterns.h>

using namespace Strata;

static constexpr TMethod<bool(FVals)> SaveSettings{"set_values"};

// A setting declared as a member of a class, with the options of one.
struct FTConf : TModel<FTConf>
{
	STRATA_MODEL_CLASS(FTConf)
	static constexpr auto _inherit = "res.config.settings";

	FInteger Later = Integer("t_later").Default(1).Replaces("tconf.later");
	FChar Each = Char("t_each").ForDatabase(false);
};

// Settings of every kind, a role-kept one, a contact field kept for multi-company, and a contact
// field that has the name of a setting.
STRATA_STATIC_APP(AppTconf, "tconf", "1.0", "sale")
{
	App.Register<FTConf>();
	App.Extend("res.config.settings")
		.Field("t_flag", Boolean().Label("Flag"))
		.Field("t_note", Text().Label("Note").Secret())
		.Field("t_limit", Integer().Label("Limit").Default(5))
		.Field("t_title", Char().Label("Title"))
		.Field("t_token", Char().Label("Token").Secret())
		.Field("t_site", Char().Label("Site").ForDatabase().Replaces("web.base.url"))
		.Field("t_rate", Float().Label("Rate").Default(0.5).Replaces("tconf.rate"))
		.Field("t_partner", Many2one("res.partner").Label("Partner"))
		.Field("t_mode", Selection({{"a", "A"}, {"b", "B"}}).Label("Mode").Default("a").Required())
		.Field("t_kept", Char().Label("Kept").Groups("sale.group_sale_manager"));
	App.Extend("res.users.settings").Field("t_rows", Integer().Label("Rows").Default(80));
	App.Extend("res.partner").Field("t_where", Char().Groups("base.group_multi_company")).Field("t_title", Char());
}

// Declarations that cannot be kept; each fails its install.
STRATA_STATIC_APP(AppTconfbad1, "tconfbad1", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_many", Many2many("res.partner"));
}
STRATA_STATIC_APP(AppTconfbad2, "tconfbad2", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_pass", Char().Secret().Default("letmein"));
}
STRATA_STATIC_APP(AppTconfbad3, "tconfbad3", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_must", Integer().Required());
}
STRATA_STATIC_APP(AppTconfbad4, "tconfbad4", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_flag", Boolean().ImpliedGroup("base.group_no_such"));
}
STRATA_STATIC_APP(AppTconfbad5, "tconfbad5", "1.0", "")
{
	App.Extend("res.users.settings").Field("t_all", Char().ForDatabase());
}
STRATA_STATIC_APP(AppTconfbad6, "tconfbad6", "1.0", "")
{
	App.Extend("res.partner").Field("t_stray", Char().ForDatabase());
}
STRATA_STATIC_APP(AppTconfbad7, "tconfbad7", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_one", Char().Replaces("t.same")).Field("t_two", Char().Replaces("t.same"));
}
STRATA_STATIC_APP(AppTconfbad8, "tconfbad8", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_twice", Char());
	App.Extend("res.users.settings").Field("t_twice", Char());
}
STRATA_STATIC_APP(AppTconfbad9, "tconfbad9", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_again", Boolean().ForDatabase().ImpliedGroup("base.group_multi_company"));
}
STRATA_STATIC_APP(AppTconfbad10, "tconfbad10", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_secret_number", Integer().Secret());
}
STRATA_STATIC_APP(AppTconfbad11, "tconfbad11", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_who", Many2one("res.partner").Default(1));
}

STRATA_STATIC_APP(AppTconfbad12, "tconfbad12", "1.0", "")
{
	App.Extend("res.partner").Field("t_stray", Char().Replaces("t.stray"));
}
STRATA_STATIC_APP(AppTconfbad13, "tconfbad13", "1.0", "")
{
	App.Extend("res.partner").Field("t_stray", Boolean().ImpliedGroup("base.group_no_such"));
}
STRATA_STATIC_APP(AppTconfbad14, "tconfbad14", "1.0", "")
{
	static constexpr TMethod<void()> Sum{"t_sum_up"};
	App.Extend("res.config.settings").Field("t_sum", Integer().Compute(Sum).Depends({"t_part"})).Field("t_part", Integer()).Method(Sum, [](TCall<void()>&) {});
}
STRATA_STATIC_APP(AppTconfbad15, "tconfbad15", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_when", Integer().DefaultFrom("_default_when"));
}
STRATA_STATIC_APP(AppTconfbad16, "tconfbad16", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_screen", Many2one("res.users.settings"));
}
STRATA_STATIC_APP(AppTconfbad17, "tconfbad17", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_word", Char().ForDatabase().ImpliedGroup("base.group_no_such"));
}
STRATA_STATIC_APP(AppTconfbad18, "tconfbad18", "1.0", "")
{
	App.Extend("res.config.settings").Field("t_flag", Boolean().ForDatabase().ImpliedGroup("no_app_named"));
}

namespace
{
	// The login world with the settings app, two more companies (one a branch of the other) the
	// administrator works in, and an administrator of settings who works in the first company only.
	// Multi-company is on, unless the test is about the switch itself.
	struct FConfWorld : FLoginWorld
	{
		st_id Beta = 0, North = 0, SystemLogin = 0, AdminId = 0;
		Server::FHeaders Admin{}, SalIn{}, EvaIn{}, NiaIn{}, SysIn{};

		explicit FConfWorld(bool bMulti = true) noexcept(false)
		{
			std::string Why;
			if (!Install({"tconf"}, &Why))
			{
				throw FError("tconf could not be installed: " + Why);
			}
			AsSystem([&](FEnv& Env)
			{
				const FValue Money = Env.Ref("base.main_company").Get("currency_id");
				Beta = Base::Create(Env["res.company"], Env.Vals({{"name", "Beta"}, {"currency_id", Money}})).Id();
				North = Base::Create(Env["res.company"], Env.Vals({{"name", "Beta North"}, {"currency_id", Money}, {"parent_id", FValue::Ref(Beta)}})).Id();
				AdminId = Env.Ref("base.user_admin").Id();
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"company_ids", FValue::Ids({Company, Beta, North})}}));
				SystemLogin = Base::Create(Env["res.users"], Env.Vals({{"name", "sys"}, {"login", "sys"}, {"password", "sys's own password"}, {"group_ids", FValue::Ids({Env.Ref("base.group_system").Id()})}, {"company_id", FValue::Ref(Company)}, {"company_ids", FValue::Ids({Company})}})).Id();
				Env.Commit();
			});
			MultiCompany(bMulti);
			Admin = LogIn("admin", AdminPw);
			SalIn = LogIn("sal", SalPw);
			EvaIn = LogIn("eva", EvaPw);
			NiaIn = LogIn("nia", NiaPw);
			SysIn = LogIn("sys", "sys's own password");
		}
		FConfWorld(const FConfWorld&) = delete;
		FConfWorld& operator=(const FConfWorld&) = delete;
		FConfWorld(FConfWorld&&) = delete;
		FConfWorld& operator=(FConfWorld&&) = delete;
		~FConfWorld() = default;
		// What the settings screen is given, as that person working in that company.
		static FRemote Shown(const Server::FHeaders& Who, st_id In = 0, const char* Model = "res.config.settings")
		{
			return On(Who, Model, "default_get", (In != 0) ? FJsonDoc{{"context", {{"allowed_company_ids", IdList({In})}}}} : FJsonDoc::object());
		}
		// The screen's Save.
		static FRemote Save(const Server::FHeaders& Who, const FJsonDoc& Values, st_id In = 0, const char* Model = "res.config.settings")
		{
			FJsonDoc Body{{"args", FJsonDoc::array({Values})}};
			if (In != 0)
			{
				Body["context"] = {{"allowed_company_ids", IdList({In})}};
			}
			return On(Who, Model, "call/set_values", Body);
		}
		// A setting as code reads it for that company (0: none), as the system. Not for texts: the
		// environment that holds them ends here.
		static FValue Read(const char* Key, st_id In)
		{
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const auto Scope = Env.WithCompany((In != 0) ? Env["res.company"].Browse({In}) : Env["res.company"]);
			return Env.Setting(Key);
		}
		// The same, for a setting that is a text ("-" for none).
		static std::string Text(const char* Key, st_id In)
		{
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const auto Scope = Env.WithCompany((In != 0) ? Env["res.company"].Browse({In}) : Env["res.company"]);
			const FValue Value = Env.Setting(Key);
			return Value.IsNull() ? std::string("-") : std::string(Value.AsStr());
		}
		// The rows of ir.setting for a key, as "scope=value" in the order of their scope.
		static FStrings Rows(const char* Key)
		{
			FStrings Out;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Found = Base::Search(Env["ir.setting"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Key}});
				for (uint32_t Index = 0; Index < Found.Num(); ++Index)
				{
					const FValue Value = Found[Index].Get("value");
					Out.push_back(std::string(Found[Index].Get("scope").AsStr()) + "=" + (Value.IsNull() ? std::string("-") : std::string(Value.AsStr())));
				}
			});
			return Sorted(Out);
		}
	};

	void ConfigTests()
	{
		Run("settings: a company's value is its own, a branch without one uses its parent's, the rest start with the default, and a user's is theirs alone", [&]
		{
			FConfWorld const World;
			const std::string Main = std::to_string(World.Company);
			const std::string Beta = std::to_string(World.Beta);
			const std::string North = std::to_string(World.North);
			// Nothing chosen yet: what the code says, for everyone.
			const FRemote First = FConfWorld::Shown(World.Admin);
			CHECK_EQ(First.Status, 200);
			CHECK(First.Body["values"]["t_limit"] == 5 && First.Body["values"]["t_mode"] == "a" && First.Body["values"]["t_rate"] == 0.5 && First.Body["values"]["default_credit"] == 0.0);
			CHECK(First.Body["values"].contains("t_title") && !First.Body["values"].contains("t_rows")); // a user's is not a company's
			CHECK_EQ(World.Rows("t_limit"), (FStrings{"default=5"}));                                    // one row, made at install
			// One company's choice is that company's.
			CHECK_EQ(World.Save(World.Admin, {{"t_limit", 9}}).Status, 200);
			CHECK(World.Shown(World.Admin).Body.at("values").at("t_limit") == 9 && World.Shown(World.Admin, World.Beta).Body.at("values").at("t_limit") == 5 && World.Shown(World.Admin, World.North).Body.at("values").at("t_limit") == 5);
			// A branch uses its parent's until it has its own; the parent never uses the branch's.
			CHECK_EQ(World.Save(World.Admin, {{"t_limit", 7}}, World.Beta).Status, 200);
			CHECK(World.Shown(World.Admin, World.North).Body.at("values").at("t_limit") == 7 && World.Shown(World.Admin).Body.at("values").at("t_limit") == 9);
			CHECK_EQ(World.Save(World.Admin, {{"t_limit", 3}}, World.North).Status, 200);
			CHECK(World.Shown(World.Admin, World.North).Body.at("values").at("t_limit") == 3 && World.Shown(World.Admin, World.Beta).Body.at("values").at("t_limit") == 7);
			CHECK_EQ(World.Rows("t_limit"), Sorted(FStrings{"default=5", "company," + Main + "=9", "company," + Beta + "=7", "company," + North + "=3"}));
			// Saving the same again changes the row it has, and makes no second one.
			CHECK_EQ(World.Save(World.Admin, {{"t_limit", 4}}, World.North).Status, 200);
			CHECK_EQ(World.Rows("t_limit").size(), size_t{4});
			// Code reads the same: the company it works for, and the default where it works for none.
			CHECK(FConfWorld::Read("t_limit", World.North).AsInt() == 4 && FConfWorld::Read("t_limit", World.Beta).AsInt() == 7 && FConfWorld::Read("t_limit", 0).AsInt() == 5);
			// A value emptied is the company's own "nothing", not the parent's again.
			CHECK_EQ(World.Save(World.Admin, {{"t_title", "Beta's"}}, World.Beta).Status, 200);
			CHECK(World.Shown(World.Admin, World.North).Body.at("values").at("t_title") == "Beta's");
			CHECK_EQ(World.Save(World.Admin, {{"t_title", ""}}, World.North).Status, 200);
			CHECK(World.Shown(World.Admin, World.North).Body.at("values").at("t_title").is_null() && World.Shown(World.Admin, World.Beta).Body.at("values").at("t_title") == "Beta's");
			// A setting for the whole database is the same wherever it is saved from.
			CHECK_EQ(World.Save(World.Admin, {{"t_site", "https://strata.example"}}, World.Beta).Status, 200);
			CHECK(World.Shown(World.Admin).Body.at("values").at("t_site") == "https://strata.example" && World.Shown(World.Admin, World.North).Body.at("values").at("t_site") == "https://strata.example");
			CHECK_EQ(World.Rows("t_site"), (FStrings{"default=https://strata.example"}));
			// What an app reads a setting for follows the company worked in: the credit limit of a customer with none of their own.
			CHECK_EQ(World.Save(World.Admin, {{"default_credit", 250.5}}).Status, 200);
			const auto LimitIn = [&](st_id Company)
			{ return On(World.Admin, "res.partner", "read", FJsonDoc{{"ids", IdList({World.Partner})}, {"fields", {"company_credit_limit"}}, {"context", {{"allowed_company_ids", IdList({Company})}}}}).Body.at("records").at(0).at("company_credit_limit").get<double>(); };
			CHECK_EQ(LimitIn(World.Company), 250.5);
			CHECK_EQ(LimitIn(World.North), 0.0);
			// A user's own: whoever is logged in, whatever company; nobody else's moves.
			CHECK(World.Shown(World.SalIn, 0, "res.users.settings").Body.at("values").at("t_rows") == 80 && World.Shown(World.SalIn, 0, "res.users.settings").Body.at("values").at("theme") == "dark");
			CHECK_EQ(World.Save(World.SalIn, {{"t_rows", 40}, {"theme", "light"}}, 0, "res.users.settings").Status, 200);
			CHECK_EQ(World.Save(World.Admin, {{"t_rows", 20}}, World.Beta, "res.users.settings").Status, 200);
			const FJsonDoc Hers = FConfWorld::Shown(World.SalIn, 0, "res.users.settings").Body.at("values");
			const FJsonDoc His = FConfWorld::Shown(World.Admin, 0, "res.users.settings").Body.at("values");
			CHECK(Hers["t_rows"] == 40 && Hers["theme"] == "light" && His["t_rows"] == 20 && His["theme"] == "dark" && !Hers.contains("t_limit"));
			CHECK(World.Shown(World.EvaIn, 0, "res.users.settings").Body.at("values").at("t_rows") == 80); // and who chose nothing has the default
			CHECK_EQ(World.Rows("t_rows"), Sorted(FStrings{"default=80", "user," + std::to_string(World.Sal) + "=40", "user," + std::to_string(World.AdminId) + "=20"}));
		});

		Run("settings: a value changed in the database by anyone else is the value from the next request on", [&]
		{
			FConfWorld const World;
			CHECK_EQ(World.Save(World.Admin, {{"t_limit", 9}}).Status, 200);
			CHECK(FConfWorld::Read("t_limit", World.Company).AsInt() == 9); // read, and kept in memory
			if (Program().Postgres.empty())
			{ // the store in memory is this process's alone: nobody else can change it
				Skip("nobody else can change what this process keeps in memory");
				return;
			}
			Core::FStoreTerm Nine;
			Nine.Column = "value";
			Nine.OperatorCode = ST_EQ;
			Nine.Value = Core::FVal::OfStr("9");
			const std::unique_ptr<Core::IStore> Other = Core::TheRuntime().OwningDatabase().Connections.Schema().Connect();
			const std::string& Table = Core::TheRuntime().OwningDatabase().ModelRegistry->TableOf("ir.setting");
			Other->Begin();
			const std::vector<st_id> Rows = Other->Search(Table, {Nine}, {});
			CHECK_EQ(Rows.size(), size_t{1});
			Other->Update(Table, Rows, {{"value", Core::FVal::OfStr("12")}});
			Other->Commit();
			CHECK(FConfWorld::Read("t_limit", World.Company).AsInt() == 12);
		});

		Run("settings: only the Settings role reads or changes them, only for a company of theirs, and all of a save is kept or none", [&]
		{
			FConfWorld World;
			// Without the role the screen's model is not there at all, to read or to write.
			for (const Server::FHeaders* Who : {&World.SalIn, &World.EvaIn, &World.NiaIn})
			{
				CHECK(World.Shown(*Who).Status >= 400 && !World.Shown(*Who).Body.contains("values"));
				CHECK(World.Save(*Who, {{"t_limit", 1}}).Status >= 400);
			}
			CHECK(World.Save(World.NiaIn, {{"t_rows", 1}}, 0, "res.users.settings").Status >= 400); // no internal user: not even their own
			CHECK_EQ(World.Rows("t_limit"), (FStrings{"default=5"}));
			CHECK_EQ(World.Rows("t_rows"), (FStrings{"default=80"}));
			// Working in no company, nobody changes what every company starts with (S7).
			const FRemote Nowhere = On(World.Admin, "res.config.settings", "call/set_values", FJsonDoc{{"args", FJsonDoc::array({FJsonDoc{{"t_limit", 9}}})}, {"context", {{"company_id", false}}}});
			CHECK(Nowhere.Status == 422 && Has(Nowhere.Error(), "is kept for each company: choose the company it is for"));
			CHECK_EQ(World.Rows("t_limit"), (FStrings{"default=5"}));
			// A setting of the other screen, or of no app, is no setting; what came with it is not kept.
			const FRemote Unknown = FConfWorld::Save(World.Admin, {{"t_limit", 8}, {"t_nope", 1}});
			CHECK(Unknown.Status == 400 && Has(Unknown.Error(), "has no field 't_nope'"));
			const FRemote Crossed = FConfWorld::Save(World.Admin, {{"t_title", "x"}, {"t_rows", 1}});
			CHECK(Crossed.Status == 400 && Has(Crossed.Error(), "model 'res.config.settings' has no field 't_rows'"));
			const FRemote Reached = FConfWorld::Save(World.SalIn, {{"t_rows", 30}, {"t_limit", 1}}, 0, "res.users.settings"); // a company's setting through one's own screen
			CHECK(Reached.Status == 400 && Has(Reached.Error(), "model 'res.users.settings' has no field 't_limit'"));
			CHECK(World.Shown(World.Admin).Body.at("values").at("t_limit") == 5 && World.Shown(World.Admin).Body.at("values").at("t_title").is_null() && World.Shown(World.SalIn, 0, "res.users.settings").Body.at("values").at("t_rows") == 80);
			// A value that does not fit is refused, naming the setting; the one before it in the same save is not kept.
			const FRemote Word = FConfWorld::Save(World.Admin, {{"t_title", "kept?"}, {"t_limit", "many"}});
			CHECK(Word.Status == 400 && Has(Word.Error(), "t_limit' expects a whole number"));
			CHECK_EQ(World.Save(World.Admin, {{"t_mode", "z"}}).Error(), std::string("'Mode' does not have the choice 'z'"));
			CHECK_EQ(World.Save(World.Admin, {{"t_mode", nullptr}}).Error(), std::string("'Mode' is required"));
			CHECK(World.Shown(World.Admin).Body.at("values").at("t_title").is_null() && World.Shown(World.Admin).Body.at("values").at("t_mode") == "a");
			CHECK(World.Save(World.Admin, {{"t_mode", "b"}}).Status == 200 && World.Shown(World.Admin).Body.at("values").at("t_mode") == "b");
			// A setting kept for a role is no setting to an administrator without it, and is one with it.
			CHECK(!World.Shown(World.SysIn).Body.at("values").contains("t_kept") && World.Shown(World.SysIn).Body.at("values").contains("t_limit"));
			const FRemote Kept = FConfWorld::Save(World.SysIn, {{"t_kept", "mine now"}});
			CHECK(Kept.Status == 400 && Has(Kept.Error(), "has no field 't_kept'"));
			CHECK_EQ(World.Rows("t_kept"), (FStrings{"default=-"}));
			// Code that runs as a person is held to the same: who may not change settings cannot, and a
			// setting that is not there for them is none. Reading is for everyone: code works by them.
			{
				auto AsSal = Host::NewEnvAs(World.Sal);
				auto AsSys = Host::NewEnvAs(World.SystemLogin);
				FEnv Sal(AsSal.get());
				FEnv SystemLogin(AsSys.get());
				CHECK_EQ(Sal.Setting("t_limit").AsInt(), int64_t{5});
				CHECK_ACCESS("Settings", Sal.SetSetting("t_limit", 1));
				CHECK_ACCESS("User Settings", FEnv(Host::NewEnvAs(World.Nia).get()).SetSetting("t_rows", 1));
				CHECK_ERROR("no installed app declares the setting 't_kept'", SystemLogin.SetSetting("t_kept", "mine now"));
				CHECK_ERROR("'Partner': there is no Contact record with id 987654", SystemLogin.SetSetting("t_partner", FValue::Ref(987654)));
				CHECK_ERROR("'Limit' ", SystemLogin.SetSetting("t_limit", "many"));
				{ // what is changed and taken back was never anyone else's
					auto ASys = Host::NewEnvAs(World.SystemLogin);
					const FEnv Changing(ASys.get());
					Changing.SetSetting("t_limit", 9);
					CHECK_EQ(Changing.Setting("t_limit").AsInt(), int64_t{9});
					Changing.Rollback();
					CHECK_EQ(FEnv(Host::NewEnvAs(World.Sal).get()).Setting("t_limit").AsInt(), int64_t{5});
				}
				Sal.SetSetting("t_rows", 33); // their own is theirs to set
				CHECK_EQ(Sal.Setting("t_rows").AsInt(), int64_t{33});
				CHECK_EQ(SystemLogin.Setting("t_rows").AsInt(), int64_t{80});
				Sal.Rollback();
			}
			CHECK_EQ(World.Rows("t_limit"), (FStrings{"default=5"}));
			CHECK_EQ(World.Rows("t_rows"), (FStrings{"default=80"}));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.SystemLogin}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_system").Id(), Env.Ref("sale.group_sale_manager").Id()})}}));
				Env.Commit();
			});
			CHECK(World.Save(World.SysIn, {{"t_kept", "mine now"}}).Status == 200 && World.Shown(World.SysIn).Body.at("values").at("t_kept") == "mine now");
			// Another company's settings are not reached by naming it: the administrator of one company stays in it.
			CHECK(World.Save(World.SysIn, {{"t_limit", 2}}, World.Beta).Status >= 400 && World.Shown(World.SysIn, World.Beta).Status >= 400);
			CHECK(World.Save(World.SysIn, {{"t_limit", 6}}).Status == 200 && World.Shown(World.Admin, World.Beta).Body.at("values").at("t_limit") == 5 && World.Shown(World.Admin).Body.at("values").at("t_limit") == 6);
			// The rows themselves: read by the Settings role for the companies it works in, written by nobody.
			CHECK_EQ(World.Save(World.Admin, {{"t_limit", 7}}, World.Beta).Status, 200);
			const FRemote Theirs = On(World.SysIn, "ir.setting", "search_read", ParseJson(R"({"domain": [["key", "=", "t_limit"]], "fields": ["scope", "value"]})"));
			CHECK(Theirs.Status == 200 && Theirs.Body["records"].size() == 2 && !Has(Theirs.Body.dump(), "company," + std::to_string(World.Beta)));
			CHECK_EQ(On(World.Admin, "ir.setting", "search_read", ParseJsonWithIds(R"({"domain": [["key", "=", "t_limit"]], "fields": ["scope"], "context": {"allowed_company_ids": [#, #]}})", {World.Company, World.Beta})).Body.at("records").size(), size_t{3});
			CHECK_EQ(On(World.Admin, "ir.setting", "search_read", ParseJson(R"({"domain": [["key", "=", "t_limit"]], "fields": ["scope"]})")).Body.at("records").size(), size_t{2}); // and only those being worked in
			CHECK(On(World.SalIn, "ir.setting", "search_read", ParseJson(R"({"domain": [], "fields": ["scope"]})")).Status >= 400);
			const st_id Row = Theirs.Body["records"][0]["id"].get<st_id>();
			CHECK(On(World.Admin, "ir.setting", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"value": "99"}})", {Row})).Status >= 400);
			CHECK(On(World.Admin, "ir.setting", "unlink", ParseJsonWithIds(R"({"ids": [#]})", {Row})).Status >= 400);
			CHECK(On(World.Admin, "ir.setting", "create", ParseJson(R"({"values": {"key": "t_limit", "app": "tconf", "level": "company", "scope": "x", "value": "1"}})")).Status >= 400);
			CHECK_EQ(World.Rows("t_limit").size(), size_t{3});
		});

		Run("settings: code that calls the screen's methods itself is held to the same as a client", [&]
		{
			FConfWorld const World;
			const auto AsSal = Host::NewEnvAs(World.Sal);
			const auto AsSys = Host::NewEnvAs(World.SystemLogin);
			const auto AsSystemItself = Host::NewEnv();
			const FEnv Sal(AsSal.get());
			const FEnv SystemLogin(AsSys.get());
			const FEnv System(AsSystemItself.get());
			CHECK_ACCESS("Settings", Base::DefaultGet(Sal["res.config.settings"]));
			const FVals Given = Base::DefaultGet(SystemLogin["res.config.settings"]);
			CHECK(Given.Has("t_limit") && !Given.Has("t_kept") && !Given.Has("t_rows"));
			// Called on records under sudo they run as such: nothing is checked, nothing is kept from them (414).
			CHECK(Base::DefaultGet(Sal["res.config.settings"].Sudo()).Has("t_kept"));
			CHECK_ACCESS("Settings", SaveSettings(Sal["res.config.settings"], Sal.Vals({{"t_kept", "sudo's"}})));
			CHECK(SaveSettings(Sal["res.config.settings"].Sudo(), Sal.Vals({{"t_kept", "sudo's"}})));
			CHECK_EQ(std::string(Sal.Sudo().Setting("t_kept").AsStr()), std::string("sudo's"));
			Sal.Rollback();
			CHECK_ERROR("no installed app declares the setting 't_rows'", SaveSettings(System["res.config.settings"], System.Vals({{"t_rows", 1}})));
			CHECK(SaveSettings(System["res.config.settings"], System.Vals({{"t_limit", 11}})));
			CHECK_EQ(System.Setting("t_limit").AsInt(), int64_t{11});
		});

		Run("settings: what one piece of work changed holds for it at once, for the others when it is kept, and for nobody when it is taken back", [&]
		{
			FConfWorld const World;
			const auto Mine = Host::NewEnvAs(World.AdminId);
			const auto Other = Host::NewEnvAs(World.AdminId);
			const FEnv Env(Mine.get());
			const FEnv Else(Other.get());
			const auto Limit = [](const FEnv& Of)
			{ return Of.Setting("t_limit").AsInt(); };
			const auto Rows = [](const FEnv& Of)
			{ return Of.Setting("t_rows").AsInt(); };
			CHECK(Limit(Env) == 5 && Limit(Else) == 5 && Rows(Env) == 80 && Rows(Else) == 80); // both have read them, and keep what they read
			Else.Rollback();                                                                   // so that it holds nothing the other waits for
			Env.SetSetting("t_limit", 6);
			Env.SetSetting("t_rows", 60);
			CHECK(Limit(Env) == 6 && Rows(Env) == 60);
			CHECK_EQ(Limit(Else), int64_t{5}); // not yet anybody else's
			Else.Rollback();
			// A step inside it that is taken back leaves what there was before the step.
			CHECK_ERROR("changed my mind", Env.Atomic([&]
			{
				Env.SetSetting("t_limit", 7);
				CHECK_EQ(Limit(Env), int64_t{7});
				throw FError("changed my mind");
			}));
			CHECK_EQ(Limit(Env), int64_t{6});
			Env.Commit();
			CHECK(Limit(Env) == 6 && Limit(Else) == 6);
			Else.Rollback();
			// Taken back as a whole, it never was.
			Env.SetSetting("t_limit", 8);
			Env.SetSetting("t_rows", 70);
			CHECK(Limit(Env) == 8 && Rows(Env) == 70);
			Env.Rollback();
			CHECK(Limit(Env) == 6 && Rows(Env) == 60 && Limit(Else) == 6);
			Else.Rollback();
			// A value that is taken away: the next one stands in, at once.
			const FEnv SystemEnv = Env.Sudo();
			Base::Unlink(Base::Search(SystemEnv["ir.setting"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "t_limit"}, {.Field = "scope", .OperatorCode = ST_NE, .Value = "default"}}));
			Base::Unlink(Base::Search(SystemEnv["ir.setting"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "t_rows"}, {.Field = "scope", .OperatorCode = ST_NE, .Value = "default"}}));
			CHECK(Limit(Env) == 5 && Rows(Env) == 80);
			Env.Rollback();
		});

		Run("settings: a yes-or-no one is never nothing, a text that looks like a hidden one is a text, and a row of no setting is passed over", [&]
		{
			FConfWorld World;
			CHECK(World.Shown(World.Admin).Body.at("values").at("t_flag") == false); // it has no Default()
			CHECK_EQ(FConfWorld::Read("t_flag", World.Company).Raw.type, static_cast<uint32_t>(ST_BOOL));
			CHECK(World.Save(World.Admin, {{"t_flag", true}}).Status == 200 && World.Shown(World.Admin).Body.at("values").at("t_flag") == true);
			CHECK(World.Save(World.Admin, {{"t_flag", nullptr}}).Status == 200 && World.Shown(World.Admin).Body.at("values").at("t_flag") == false);
			CHECK_EQ(World.Rows("t_flag"), Sorted(FStrings{"default=false", "company," + std::to_string(World.Company) + "=false"}));
			const FRemote Stars = FConfWorld::Save(World.Admin, {{"t_title", "********"}});
			CHECK(Stars.Status == 200 && Stars.Body["result"] == true && World.Shown(World.Admin).Body.at("values").at("t_title") == "********");
			CHECK(World.Save(World.Admin, {{"t_note", "long\nand secret"}}).Status == 200 && World.Shown(World.Admin).Body.at("values").at("t_note") == "********");
			CHECK_EQ(FConfWorld::Text("t_note", World.Company), std::string("long\nand secret"));
			// Nothing where the setting cannot be nothing, and a name nobody declares.
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rows = Env["ir.setting"];
				const auto Put = [&](const char* Key, FValue Value)
				{
					Base::Create(Rows, Env.Vals({{"key", Key}, {"app", "tconf"}, {"level", "user"}, {"scope", std::string("user,") + std::to_string(World.AdminId)}, {"user_id", FValue::Ref(World.AdminId)}, {"value", Value}}));
				};
				Put("t_unheard_of", "x");
				for (const char* Key : {"t_mode", "t_flag"})
				{
					Base::Write(Base::Search(Rows, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Key}}), Env.Vals({{"value", FValue()}}));
				}
				Env.Commit();
			});
			CHECK(World.Shown(World.Admin, 0, "res.users.settings").Body.at("values").at("t_rows") == 80);
			CHECK(World.Shown(World.Admin).Body.at("values").at("t_mode") == "a" && World.Shown(World.Admin).Body.at("values").at("t_flag") == false);
		});

		Run("settings: an upgrade puts right what the rows say of a setting: where its value is kept, whose it is, and the one everyone starts with", [&]
		{
			FConfWorld World;
			CHECK_EQ(World.Save(World.Admin, {{"t_token", "once in the open"}, {"t_title", "ours"}}).Status, 200);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rows = Env["ir.setting"];
				const auto Of = [&](const char* Key, const std::string& Scope)
				{ return Base::Search(Rows, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Key}, {.Field = "scope", .OperatorCode = ST_EQ, .Value = Scope}}); };
				// Secret only since this version; kept per company until it; the starting value lost; another app's in the last one.
				Base::Write(Of("t_token", "company," + std::to_string(World.Company)), Env.Vals({{"is_secret", false}, {"value", "once in the open"}, {"secret_value", FValue()}}));
				Base::Write(Of("t_site", "default"), Env.Vals({{"level", "company"}, {"value", "https://kept.example"}}));
				Base::Unlink(Of("t_title", "default"));
				Base::Write(Of("default_credit", "default"), Env.Vals({{"app", "tconf"}, {"value", "77"}}));
				Env.Commit();
			});
			std::string ErrorText;
			CHECK(Host::Upgrade({"tconf"}, ErrorText));
			CHECK_EQ(World.Rows("t_token"), Sorted(FStrings{"default=-", "company," + std::to_string(World.Company) + "=-"}));
			CHECK_EQ(FConfWorld::Text("t_token", World.Company), std::string("once in the open"));
			CHECK_EQ(World.Rows("t_site"), (FStrings{"default=https://kept.example"}));
			CHECK_EQ(World.Rows("t_title"), Sorted(FStrings{"default=-", "company," + std::to_string(World.Company) + "=ours"}));
			CHECK_EQ(World.Rows("default_credit"), (FStrings{"default=77"})); // not thrown away by the app that no longer has it
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(std::string(Base::Search(Env["ir.setting"], FDomain{{"key", ST_EQ, "t_site"}}).Get("level").AsStr()), std::string("database"));
			});
		});

		Run("settings: a secret is kept and used, and never sent back by any answer", [&]
		{
			FConfWorld const World;
			const char* Secret = "tok-8f3a-never-shown";
			CHECK(World.Shown(World.Admin).Body.at("values").at("t_token").is_null()); // none yet: the screen can say so
			CHECK_EQ(World.Save(World.Admin, {{"t_token", Secret}}).Status, 200);
			const FRemote Shown = FConfWorld::Shown(World.Admin);
			CHECK(Shown.Body["values"]["t_token"] == "********" && !Has(Shown.Body.dump(), Secret));
			const FRemote AllRows = On(World.Admin, "ir.setting", "search_read", ParseJson(R"({"domain": [["key", "=", "t_token"]]})"));
			CHECK(AllRows.Status == 200 && AllRows.Body["records"].size() == 2 && !Has(AllRows.Body.dump(), Secret) && !Has(AllRows.Body.dump(), "secret_value"));
			CHECK(On(World.Admin, "ir.setting", "search_read", ParseJson(R"({"domain": [["key", "=", "t_token"]], "fields": ["secret_value"]})")).Status >= 400);
			CHECK_EQ(On(World.Admin, "ir.setting", "search_read", ParseJson(R"({"domain": [["secret_value", "like", "tok"]]})")).Status, 400); // nor guessed at by searching
			CHECK_EQ(World.Rows("t_token"), Sorted(FStrings{"default=-", "company," + std::to_string(World.Company) + "=-"}));                 // not in the column anyone reads
			CHECK_EQ(FConfWorld::Text("t_token", World.Company), std::string(Secret));                                                         // code has it
			CHECK(FConfWorld::Read("t_token", World.Beta).IsNull());                                                                           // and only that company's
			// What the screen was shown, sent back, changes nothing; a new text does; empty takes it away.
			CHECK_EQ(World.Save(World.Admin, {{"t_token", "********"}, {"t_title", "with it"}}).Status, 200);
			CHECK_EQ(FConfWorld::Text("t_token", World.Company), std::string(Secret));
			CHECK_EQ(World.Save(World.Admin, {{"t_token", "second"}}).Status, 200);
			CHECK_EQ(FConfWorld::Text("t_token", World.Company), std::string("second"));
			CHECK_EQ(World.Save(World.Admin, {{"t_token", ""}}).Status, 200);
			CHECK(FConfWorld::Read("t_token", World.Company).IsNull() && World.Shown(World.Admin).Body.at("values").at("t_token").is_null());
		});

		Run("settings: a setting takes over the value of the Odoo key it replaces, once, and leaves one that does not fit", [&]
		{
			FLoginWorld const World;
			AsSystem([&](FEnv& Env)
			{
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://old.example");
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("tconf.rate", "a lot");
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("tconf.later", "12");
				Env.Commit();
			});
			std::string Why;
			CHECK(Install({"tconf"}, &Why));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(std::string(Env.Setting("t_site").AsStr()), std::string("https://old.example"));
				CHECK_EQ(Base::SearchCount(Env["ir.config_parameter"], FDomain{{"key", ST_EQ, "web.base.url"}}), int64_t{0});    // it lives in one place now
				CHECK_EQ(Env.Setting("t_later").AsInt(), int64_t{12});                                                           // declared as a class's member
				CHECK_EQ(Env.Setting("t_rate").AsFloat(), 0.5);                                                                  // "a lot" is no number: the default
				CHECK_EQ(Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam("tconf.rate", ""), std::string("a lot")); // and what was there is not thrown away
				// Later the key appears again (an import): the setting has its value and keeps it.
				Cast<FIrConfigParameter>(Env["ir.config_parameter"]).SetParam("web.base.url", "https://later.example");
				Env.SetSetting("t_rate", 0.25);
				Env.Commit();
			});
			std::string ErrorText;
			CHECK(Host::Upgrade({"tconf"}, ErrorText));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(std::string(Env.Setting("t_site").AsStr()), std::string("https://old.example"));
				CHECK_EQ(Cast<FIrConfigParameter>(Env["ir.config_parameter"]).GetParam("web.base.url", ""), std::string("https://later.example"));
				CHECK_EQ(Env.Setting("t_rate").AsFloat(), 0.25);
			});
		});

		Run("settings: an upgrade keeps what was chosen and drops what no longer fits, a deleted record is no value, and an uninstall takes the app's settings along", [&]
		{
			FConfWorld World;
			CHECK(World.Save(World.Admin, {{"t_limit", 9}}).Status == 200 && World.Save(World.Admin, {{"t_limit", 7}, {"t_title", "Beta's"}}, World.Beta).Status == 200);
			st_id Friend = 0;
			AsSystem([&](FEnv& Env)
			{
				Friend = Base::Create(Env["res.partner"], Env.Vals({{"name", "Friend"}})).Id();
				Env.Commit();
			});
			// A record that is not there cannot be chosen; one that is can, and is nothing once it is deleted.
			const FRemote Ghost = FConfWorld::Save(World.Admin, {{"t_partner", 987654}});
			CHECK(Ghost.Status >= 400 && Has(Ghost.Error(), "987654"));
			CHECK(World.Save(World.Admin, {{"t_partner", Friend}}).Status == 200 && FConfWorld::Read("t_partner", World.Company).AsInt() == static_cast<int64_t>(Friend));
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["res.partner"].Browse({Friend}));
				Env.Commit();
			});
			CHECK(FConfWorld::Read("t_partner", World.Company).IsNull() && World.Shown(World.Admin).Body.at("values").at("t_partner").is_null());
			// As an older version left it: Beta's limit is a word, the default row holds that version's
			// default, a setting that is gone still has a row, and one now for the whole database has a company's.
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Rows = Env["ir.setting"];
				Base::Write(Base::Search(Rows, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "t_limit"}, {.Field = "scope", .OperatorCode = ST_EQ, .Value = "company," + std::to_string(World.Beta)}}), Env.Vals({{"value", "seven"}}));
				Base::Write(Base::Search(Rows, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "t_limit"}, {.Field = "scope", .OperatorCode = ST_EQ, .Value = "default"}}), Env.Vals({{"value", "12"}}));
				Base::Create(Rows, Env.Vals({{"key", "t_gone"}, {"app", "tconf"}, {"level", "company"}, {"scope", "default"}, {"value", "x"}}));
				Base::Create(Rows, Env.Vals({{"key", "t_site"}, {"app", "tconf"}, {"level", "company"}, {"scope", "company," + std::to_string(World.Beta)}, {"company_id", FValue::Ref(World.Beta)}, {"value", "https://beta.example"}}));
				Env.Commit();
			});
			// Before any upgrade a value nobody understands is as if it were not there: the next one stands in.
			CHECK(World.Shown(World.Admin, World.Beta).Body.at("values").at("t_limit") == 12 && World.Shown(World.Admin, World.North).Body.at("values").at("t_limit") == 12 && World.Shown(World.Admin).Body.at("values").at("t_limit") == 9);
			CHECK(World.Shown(World.Admin, World.Beta).Body.at("values").at("t_site").is_null()); // a company's row of a database setting says nothing
			std::string ErrorText;
			CHECK(Host::Upgrade({"tconf"}, ErrorText));
			CHECK_EQ(World.Rows("t_limit"), Sorted(FStrings{"default=12", "company," + std::to_string(World.Company) + "=9"})); // the word is gone; the stored default stays, whatever the code says now
			CHECK_EQ(World.Rows("t_gone"), FStrings{});
			CHECK_EQ(World.Rows("t_site"), (FStrings{"default=-"}));
			CHECK_EQ(World.Rows("t_title"), Sorted(FStrings{"default=-", "company," + std::to_string(World.Beta) + "=Beta's"}));
			CHECK_EQ(World.Rows("default_credit"), (FStrings{"default=0"})); // another app's are not this upgrade's
			// A company that goes takes its values along; a user too.
			CHECK_EQ(World.Save(World.SalIn, {{"t_rows", 40}}, 0, "res.users.settings").Status, 200);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["res.users"].Browse({World.Sal}));
				Base::Unlink(Env["res.company"].Browse({World.North}));
				Base::Unlink(Env["res.company"].Browse({World.Beta}));
				Env.Commit();
			});
			CHECK_EQ(World.Rows("t_rows"), (FStrings{"default=80"}));
			CHECK_EQ(World.Rows("t_title"), (FStrings{"default=-"}));
			// Before it goes, the warning names what it added to others' records, with how many of them have a value there.
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Housed"}, {"t_where", "Hall"}}));
				Env.Commit();
			});
			std::vector<Host::FDeletedRecords> Goes;
			CHECK(Host::WhatUninstallDeletes("tconf", Goes, ErrorText));
			const auto Where = std::ranges::find_if(Goes, [](const Host::FDeletedRecords& One)
			{ return One.Model == "res.partner.t_where"; });
			CHECK(Where != Goes.end() && Where->Count == 1 && Where->Description.ends_with("(Contact)"));
			CHECK(std::ranges::none_of(Goes, [](const Host::FDeletedRecords& One)
			{ return One.Model == "res.partner" || One.Model == "res.partner.name"; }));
			// The app leaves: its settings are no settings any more, the others' stay.
			CHECK(Host::Uninstall("tconf", ErrorText));
			CHECK_EQ(World.Rows("t_limit"), FStrings{});
			CHECK_EQ(World.Rows("default_credit"), (FStrings{"default=0"}));
			AsSystem([&](FEnv& Env)
			{
				CHECK_ERROR("no installed app declares the setting 't_limit'", Env.Setting("t_limit"));
				CHECK_ERROR("no installed app declares the setting 't_limit'", Env.SetSetting("t_limit", 1));
				CHECK_EQ(Base::SearchCount(Env["ir.setting"], FDomain{{"app", ST_EQ, "tconf"}}), int64_t{0});
			});
			CHECK(!World.Shown(World.Admin).Body.at("values").contains("t_limit") && World.Shown(World.Admin).Body.at("values").contains("default_credit"));
		});

		Run("settings: a declaration that cannot be kept fails the install, naming the setting and why", [&]
		{
			CHECK(Start(Storage("confbad")));
			constexpr auto Bad = std::to_array<std::pair<const char*, const char*>>({
				{"tconfbad1", "setting 't_many' (res.config.settings, app 'tconfbad1') cannot be kept: a setting is a Boolean"},
				{"tconfbad2", "setting 't_pass' (res.config.settings, app 'tconfbad2') is secret, so it has no Default()"},
				{"tconfbad3", "setting 't_must' (res.config.settings, app 'tconfbad3') is required, so it needs a Default()"},
				{"tconfbad4", "setting 't_flag' (res.config.settings, app 'tconfbad4'): ImpliedGroup(\"app.role\") is for a Boolean setting with ForDatabase()"},
				{"tconfbad5", "setting 't_all' (res.users.settings, app 'tconfbad5') is each user's own"},
				{"tconfbad6", "field 'res.partner.t_stray': ForDatabase(), Replaces() and ImpliedGroup() are for settings"},
				{"tconfbad7", "replaces 't.same', and so does 't_"},
				{"tconfbad8", "a setting of that name is on both res.config.settings and res.users.settings"},
				{"tconfbad9", "setting 't_again' (res.config.settings, app 'tconfbad9') answers for 'base.group_multi_company', and so does 'group_multi_company'"},
				{"tconfbad10", "setting 't_secret_number' (res.config.settings, app 'tconfbad10'): only a Char or Text setting can be Secret()"},
				{"tconfbad11", "setting 't_who' (res.config.settings, app 'tconfbad11'): a record cannot be given as a Default()"},
				{"tconfbad12", "field 'res.partner.t_stray': ForDatabase(), Replaces() and ImpliedGroup() are for settings"},
				{"tconfbad13", "field 'res.partner.t_stray': ForDatabase(), Replaces() and ImpliedGroup() are for settings"},
				{"tconfbad14", "setting 't_sum' (res.config.settings, app 'tconfbad14') cannot be kept: a setting is a Boolean"},
				{"tconfbad15", "setting 't_when' (res.config.settings, app 'tconfbad15'): a setting starts with the value Default() gives"},
				{"tconfbad16", "setting 't_screen' (res.config.settings, app 'tconfbad16') links to 'res.users.settings', which holds no records here"},
				{"tconfbad17", "setting 't_word' (res.config.settings, app 'tconfbad17'): ImpliedGroup(\"app.role\") is for a Boolean setting with ForDatabase()"},
				{"tconfbad18", "setting 't_flag' (res.config.settings, app 'tconfbad18'): ImpliedGroup(\"app.role\") is for a Boolean setting with ForDatabase()"},
			});
			for (const auto& [App, Expected] : Bad)
			{
				std::string Why;
				CHECK(!Install({App}, &Why));
				CHECK_EQ(Strata::HasPart(Why, Expected) ? std::string(Expected) : Why, std::string(Expected));
			}
			CHECK_EQ(Host::Installed(), (FStrings{"base"}));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::SearchCount(Env["ir.setting"], FDomain{{"app", ST_NE, "base"}}), int64_t{0}); // and nothing of theirs was kept
			});
		});

		Run("settings: the shortest password and how long a login lasts are what the settings say, within their bounds", [&]
		{
			FConfWorld World;
			// Out of bounds is refused, naming the setting; in bounds is kept.
			for (const int Bad : {7, 0, -3, 129})
			{
				const FRemote Short = FConfWorld::Save(World.Admin, {{"password_minlength", Bad}});
				CHECK(Short.Status == 422 && Has(Short.Error(), "'Shortest password' is a number from 8 to 128"));
			}
			for (const char* Key : {"password_minlength", "session_days"})
			{ // emptied, and the least and the most there may be
				const bool bPassword = std::string_view(Key).starts_with('p');
				const FRemote Emptied = FConfWorld::Save(World.Admin, FJsonDoc{{Key, nullptr}});
				CHECK(Emptied.Status >= 400 && Has(Emptied.Error(), "is required"));
				CHECK(World.Save(World.Admin, FJsonDoc{{Key, bPassword ? 128 : 3650}}).Status == 200 && World.Save(World.Admin, FJsonDoc{{Key, 1}}).Status == (bPassword ? 422 : 200));
			}
			CHECK_EQ(World.Save(World.Admin, {{"password_minlength", 8}, {"session_days", 7}}).Status, 200);
			CHECK(World.Save(World.Admin, {{"session_days", 0}}).Status == 422 && World.Save(World.Admin, {{"session_days", 3651}}).Status == 422);
			CHECK(World.Save(World.Admin, {{"delete_at_once", 99}}).Status == 422 && World.Save(World.Admin, {{"delete_at_once", 10000001}}).Status == 422);
			CHECK(World.Save(World.Admin, {{"delete_at_once", 100}}).Status == 200 && World.Save(World.Admin, {{"delete_at_once", 10000000}}).Status == 200);
			CHECK(World.Shown(World.Admin).Body.at("values").at("password_minlength") == 8 && World.Shown(World.Admin).Body.at("values").at("session_days") == 7);
			CHECK_EQ(World.Save(World.Admin, {{"password_minlength", 12}, {"session_days", 2}}).Status, 200);
			// One character short of the new least is refused, exactly the least is taken.
			std::string ErrorText;
			CHECK(!Core::Auth::SetPassword("nia", "elevenchars", ErrorText) && Has(ErrorText, "a password has 12 characters or more"));
			CHECK(Core::Auth::SetPassword("nia", "twelve chars", ErrorText));
			CHECK_EQ(AskAs(World.Admin, "GET", "/api/session").Body.at("settings").at("password_minlength").get<int>(), 12);
			// A login not used for two days and a second is over; one second less, it goes on.
			// Makes the sessions of sal look last used that many seconds ago.
			const auto LastUsed = [&](int64_t SecondsAgo)
			{
				AsSystem([&](FEnv& Env)
				{
					Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}}), Env.Vals({{"last_seen", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (SecondsAgo * 1000000)})}}));
					Env.Commit();
				});
			};
			const Server::FHeaders Early = LogIn("sal", SalPw);
			LastUsed((2 * 24 * 3600) - 60);
			CHECK_EQ(AskAs(Early, "GET", "/api/session").Status, 200);
			LastUsed((2 * 24 * 3600) + 60);
			CHECK_EQ(AskAs(Early, "GET", "/api/session").Status, 401);
			// One that ran out stays out when logins are made to last longer afterwards (F17).
			const Server::FHeaders RanOut = LogIn("sal", SalPw);
			AsSystem([&](FEnv& Env)
			{
				constexpr int64_t Day = int64_t{24} * 3600 * 1000000;
				const int64_t Now = FDatetimeValue::Now().Micros;
				Core::Auth::ChangeKeyRows(Base::Search(Env["res.users.session"], FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(World.Sal)}}), Env.Vals({{"last_seen", FValue(FDatetimeValue{Now - (3 * Day)})}, {"expires", FValue(FDatetimeValue{Now - Day})}}));
				Env.Commit();
			});
			CHECK_EQ(World.Save(World.Admin, {{"session_days", 7}}).Status, 200);
			CHECK_EQ(AskAs(RanOut, "GET", "/api/session").Status, 401);
			CHECK_EQ(World.Save(World.Admin, {{"session_days", 2}}).Status, 200);
			// A value under the least that got into the table some other way is not obeyed.
			AsSystem([&](FEnv& Env)
			{
				for (const char* Key : {"password_minlength", "session_days"})
				{
					Base::Write(Base::Search(Env["ir.setting"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Key}}), Env.Vals({{"value", "0"}}));
				}
				Env.Commit();
			});
			CHECK(!Core::Auth::SetPassword("nia", "7 chars", ErrorText) && Has(ErrorText, "a password has 8 characters or more"));
			const Server::FHeaders Late = LogIn("sal", SalPw);
			LastUsed((24 * 3600) - 60);
			CHECK_EQ(AskAs(Late, "GET", "/api/session").Status, 200); // a day at the least
			LastUsed((24 * 3600) + 60);
			CHECK_EQ(AskAs(Late, "GET", "/api/session").Status, 401);
		});

		Run("settings: dates, times and numbers read as the company has them, or as the person chose for themselves", [&]
		{
			FConfWorld const World;
			const auto Reads = [&](const Server::FHeaders& Who)
			{
				const FJsonDoc Shows = AskAs(Who, "GET", "/api/session").Body.at("settings");
				return Shows["date_format"].get<std::string>() + " " + Shows["time_format"].get<std::string>() + " " + Shows["number_format"].get<std::string>() + " " + Shows["theme"].get<std::string>() + " " + (Shows["tz"].is_null() ? std::string("-") : Shows["tz"].get<std::string>());
			};
			CHECK_EQ(Reads(World.SalIn), std::string("mdy 12 comma_dot dark -")); // a new database
			CHECK_EQ(World.Save(World.Admin, {{"date_format", "dmy_dot"}, {"time_format", "24"}}).Status, 200);
			CHECK_EQ(Reads(World.SalIn), std::string("dmy_dot 24 comma_dot dark -")); // the company's, for its people
			CHECK_EQ(World.Save(World.SalIn, {{"own_date_format", "iso"}, {"tz", "America/Chicago"}, {"theme", "light"}}, 0, "res.users.settings").Status, 200);
			CHECK_EQ(Reads(World.SalIn), std::string("iso 24 comma_dot light America/Chicago")); // their own where they chose, the company's where not
			CHECK_EQ(Reads(World.EvaIn), std::string("dmy_dot 24 comma_dot dark -"));            // and nobody else's moved
			CHECK_EQ(World.Save(World.SalIn, {{"own_date_format", nullptr}}, 0, "res.users.settings").Status, 200);
			CHECK_EQ(Reads(World.SalIn), std::string("dmy_dot 24 comma_dot light America/Chicago")); // emptied: the company's again
			CHECK_EQ(World.Save(World.SalIn, {{"own_time_format", "13"}}, 0, "res.users.settings").Status, 422);
			// The screens say whose each setting is, and which are never shown.
			const FJsonDoc Fields = On(World.Admin, "res.config.settings", "fields_get").Body.at("fields");
			const auto Field = [&](const char* Name)
			{
				for (const FJsonDoc& One : Fields)
				{
					if (One["name"] == Name)
					{
						return One;
					}
				}
				return FJsonDoc::object();
			};
			CHECK(Field("date_format")["level"] == "company" && Field("group_multi_company")["level"] == "database" && Field("t_token")["secret"] == true && Field("t_limit")["secret"] == false);
			CHECK(Has(On(World.SalIn, "res.users.settings", "fields_get").Body.dump(), "\"level\":\"user\"") && !Has(On(World.SalIn, "res.partner", "fields_get").Body.dump(), "\"level\""));
		});

		Run("settings: the home screen's background is the person's own, else the company's, which can have everyone see its own; another company's picture is never shown", [&]
		{
			const FKeptFiles Files;
			FConfWorld World;
			st_id Ours = 0;
			st_id Theirs = 0;
			st_id OurFile = 0;
			st_id TheirFile = 0;
			AsSystem([&](FEnv& Env)
			{
				const auto Picture = [&](st_id In, st_id& File)
				{
					File = Base::Create(Env["ir.attachment"], Env.Vals({{"name", "picture.png"}, {"ready", true}})).Id();
					return Base::Create(Env["res.company.background"], Env.Vals({{"name", "Ours"}, {"image", FValue::Ref(File)}, {"company_id", FValue::Ref(In)}})).Id();
				};
				Ours = Picture(World.Company, OurFile);
				Theirs = Picture(World.Beta, TheirFile);
				Env.Commit();
			});
			const auto Home = [&](const Server::FHeaders& Who)
			{
				const FJsonDoc Shows = AskAs(Who, "GET", "/api/session").Body.at("settings").at("home");
				return Shows["kind"].get<std::string>() + " " + (Shows["picture"].is_null() ? std::string("-") : std::to_string(Shows["picture"].get<st_id>())) + (Shows["forced"] == true ? " forced" : "");
			};
			const std::string OurPicture = "picture " + std::to_string(OurFile);
			CHECK_EQ(Home(World.SalIn), std::string("fluid -")); // a new database
			CHECK_EQ(World.Save(World.Admin, {{"home_background", "picture"}, {"home_background_picture_id", Ours}}).Status, 200);
			CHECK_EQ(Home(World.SalIn), OurPicture); // the company's
			CHECK_EQ(World.Save(World.SalIn, {{"own_home_background", "strata"}}, 0, "res.users.settings").Status, 200);
			CHECK(Home(World.SalIn) == "strata -" && Home(World.EvaIn) == OurPicture); // their own, and nobody else's moved
			// A company they do not work in: answered as a picture that is not there at all (S12)
			const FRemote Hidden = FConfWorld::Save(World.SalIn, {{"own_home_background", "picture"}, {"own_home_picture_id", Theirs}}, 0, "res.users.settings");
			const FRemote Missing = FConfWorld::Save(World.SalIn, {{"own_home_background", "picture"}, {"own_home_picture_id", Theirs + 1000}}, 0, "res.users.settings");
			CHECK(Hidden.Status >= 400 && Hidden.Status == Missing.Status);
			std::string Said = Missing.Error();
			const std::string Unknown = std::to_string(Theirs + 1000);
			CHECK(Said.find(Unknown) != std::string::npos);
			CHECK_EQ(Hidden.Error(), Said.replace(std::min(Said.find(Unknown), Said.size()), Unknown.size(), std::to_string(Theirs)));
			CHECK_EQ(Home(World.SalIn), std::string("strata -"));
			CHECK_EQ(World.Save(World.SalIn, {{"own_home_background", "picture"}, {"own_home_picture_id", Ours}}, 0, "res.users.settings").Status, 200);
			CHECK_EQ(Home(World.SalIn), OurPicture);
			// The company has everyone see its own: the person's choice waits, and comes back when it lets go.
			CHECK_EQ(World.Save(World.Admin, {{"home_background", "dusk"}, {"home_background_forced", true}}).Status, 200);
			CHECK(Home(World.SalIn) == "dusk - forced" && Home(World.EvaIn) == "dusk - forced");
			CHECK_EQ(World.Save(World.Admin, {{"home_background_forced", false}}).Status, 200);
			CHECK(Home(World.SalIn) == OurPicture && Home(World.EvaIn) == "dusk -");
			// The picture another company's since, or gone: the moving fluid.
			const auto Change = [&](const std::function<void(FEnv&)>& Work)
			{
				AsSystem([&](FEnv& Env)
				{
					Work(Env);
					Env.Commit();
				});
			};
			const auto MoveTo = [&](st_id Company)
			{ Change([&](FEnv& Env)
			  { Base::Write(Env["res.company.background"].Browse({Ours}), Env.Vals({{"company_id", FValue::Ref(Company)}})); }); };
			MoveTo(World.Beta);
			CHECK_EQ(Home(World.SalIn), std::string("fluid -"));
			MoveTo(World.Company);
			CHECK_EQ(Home(World.SalIn), OurPicture);
			Change([&](FEnv& Env)
			{ Base::Unlink(Env["res.company.background"].Browse({Ours})); });
			CHECK_EQ(Home(World.SalIn), std::string("fluid -"));
			// How the fluid moves is each person's own.
			CHECK_EQ(World.Save(World.SalIn, {{"home_fluid_colours", "aurora"}, {"home_fluid_speed", "lively"}, {"home_fluid_follows_mouse", false}}, 0, "res.users.settings").Status, 200);
			const FJsonDoc Sal = AskAs(World.SalIn, "GET", "/api/session").Body.at("settings").at("home");
			const FJsonDoc Eva = AskAs(World.EvaIn, "GET", "/api/session").Body.at("settings").at("home");
			CHECK(Sal["colours"] == "aurora" && Sal["speed"] == "lively" && Sal["follows_mouse"] == false);
			CHECK(Eva["colours"] == "dreaming" && Eva["speed"] == "calm" && Eva["follows_mouse"] == false);
			CHECK(World.Save(World.SalIn, {{"home_fluid_colours", "pink"}}, 0, "res.users.settings").Status == 422 && World.Save(World.Admin, {{"home_background", "pink"}}).Status == 422);
			// Only Settings administrators keep the company's pictures; everyone sees only their company's.
			CHECK_EQ(On(World.SalIn, "res.company.background", "create", FJsonDoc{{"values", {{"name", "mine"}, {"image", Add(World.SalIn, "sal's own")}}}}).Status, 403);
			CHECK(!Has(On(World.SalIn, "res.company.background", "search_read", FJsonDoc{{"fields", {"name"}}}).Body.dump(), std::to_string(Theirs)));
		});

		Run("settings: multi-company is a switch of the Settings role: off, everyone works in the company they start in and nothing shows another; on, in all of theirs", [&]
		{
			FConfWorld World(false);
			st_id Abroad = 0;
			AsSystem([&](FEnv& Env) { // an order of the administrator's second company
				Abroad = Base::Create(Env["sale.order"], Env.Vals({{"name", "O-beta"}, {"partner_id", FValue::Ref(World.Partner)}, {"company_id", FValue::Ref(World.Beta)}})).Id();
				Env.Commit();
			});
			const auto Sees = [&](const Server::FHeaders& Who)
			{ return Has(On(Who, "res.partner", "fields_get").Body.dump(), "\"t_where\""); };
			const auto Form = [&](const char* Model)
			{ return On(World.Admin, Model, "get_views", ParseJson(R"({"views": [[false, "form"], [false, "list"]]})")).Body.at("views").dump(); }; // the screens, not the model's fields
			const auto Works = [&]
			{ return AskAs(World.Admin, "GET", "/api/session").Body; };
			const auto Orders = [&](const FJsonDoc& Body = FJsonDoc::object())
			{ return On(World.Admin, "sale.order", "search_read", Body); };
			const FJsonDoc InBeta{{"context", {{"allowed_company_ids", IdList({World.Beta})}}}};

			// Off, in a new database, although the administrator has three companies.
			CHECK(!Sees(World.Admin) && !Sees(World.SalIn) && World.Shown(World.SysIn).Body.at("values").at("group_multi_company") == false); // a yes-or-no setting is never nothing
			CHECK(Works()["multi_company"] == false && Works()["allowed_company_ids"].dump() == "[" + std::to_string(World.Company) + "]");
			CHECK(Orders().Status == 200 && !Has(Orders().Body.dump(), "O-beta") && Has(Orders().Body.dump(), "O-own"));
			CHECK_EQ(On(World.Admin, "sale.order", "read", ParseJsonWithIds(R"({"ids": [#], "fields": ["name"]})", {Abroad})).Status, On(World.Admin, "sale.order", "read", ParseJson(R"({"ids": [987654], "fields": ["name"]})")).Status); // as one that is not there
			// Naming another of their companies is refused in the words for a company that is not theirs at all.
			const FRemote Named = Orders(InBeta);
			const FRemote Strange = Orders(ParseJson(R"({"context": {"allowed_company_ids": [987654]}})"));
			CHECK(Named.Status == 403 && Strange.Status == 403);
			CHECK_EQ(std::regex_replace(Named.Error(), std::regex(std::to_string(World.Beta)), "N"), std::regex_replace(Strange.Error(), std::regex("987654"), "N"));
			CHECK_EQ(AskAs(World.Admin, "POST", "/api/session/companies", FJsonDoc{{"ids", IdList({World.Beta})}}).Status, 403);
			CHECK_EQ(World.Shown(World.Admin, World.Beta).Status, 403); // and so are its settings
			// The switch holds however the company is named: as the request's one company it is refused in the same words.
			const auto AsCompany = [&](st_id Company)
			{ return On(World.Admin, "res.config.settings", "default_get", FJsonDoc{{"context", {{"company_id", Company}}}}); };
			CHECK(AsCompany(World.Beta).Status == 403 && AsCompany(World.Beta).Error() == World.Shown(World.Admin, World.Beta).Error() && AsCompany(World.Company).Status == 200);
			// Nor does somebody who is not in a company reach its settings by writing it as something other than its number:
			// 2.0 and true were once taken for the number, unasked.
			const auto ShownIn = [&](const FJsonDoc& Company)
			{ return On(World.SysIn, "res.config.settings", "default_get", FJsonDoc{{"context", {{"company_id", Company}}}}); };
			for (const FJsonDoc& Written : {FJsonDoc(static_cast<double>(World.Beta)), FJsonDoc(true), FJsonDoc(std::to_string(World.Beta))})
			{
				const FRemote Sly = ShownIn(Written);
				CHECK(Sly.Status == 403 && Has(Sly.Error(), "company_id in the context has to be the number of a company"));
			}
			CHECK(ShownIn(World.Beta).Status == 403 && ShownIn(false).Status == 200 && ShownIn(nullptr).Status == 200);
			{ // the system's own work, done in a person's name, reaches every company all the same
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.AdminId);
				const FEnv SystemEnv = FEnv(Handle.get()).Sudo();
				const FContextScope There = SystemEnv.WithCompany(SystemEnv["res.company"].Browse({World.Beta}));
				CHECK_EQ(SystemEnv.Company().Id(), World.Beta);
			}
			for (const char* Model : {"res.users", "res.partner", "sale.order"})
			{
				CHECK(!Has(Form(Model), "company_id")); // no screen shows a company
			}
			// Only the Settings role flips it.
			CHECK(World.Save(World.SalIn, {{"group_multi_company", true}}).Status >= 400 && World.Save(World.EvaIn, {{"group_multi_company", true}}).Status >= 400);
			CHECK(!Sees(World.Admin) && Works()["multi_company"] == false);
			CHECK_EQ(World.Save(World.SysIn, {{"group_multi_company", true}}).Status, 200);

			// On: for the whole database, whoever asks.
			CHECK(Sees(World.Admin) && Sees(World.SalIn) && World.Shown(World.Admin, World.Beta).Body.at("values").at("group_multi_company") == true);
			CHECK(Works()["multi_company"] == true);
			CHECK_EQ(AsCompany(World.Beta).Status, 200);
			CHECK(Orders(InBeta).Status == 200 && Has(Orders(InBeta).Body.dump(), "O-beta") && !Has(Orders(InBeta).Body.dump(), "O-own"));
			CHECK_EQ(AskAs(World.Admin, "POST", "/api/session/companies", FJsonDoc{{"ids", IdList({World.Beta, World.Company})}}).Status, 200);
			CHECK(Has(Orders().Body.dump(), "O-beta") && Has(Orders().Body.dump(), "O-own")); // the session's own choice holds
			CHECK(Has(Form("res.users"), "company_ids") && Has(Form("res.partner"), "company_ids") && Has(Form("sale.order"), "company_id"));
			CHECK_EQ(On(World.SalIn, "res.partner", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"t_where": "upstairs"}})", {World.Partner})).Status, 200);

			// Off again: the choice the session kept is not obeyed, and what is not there cannot be written.
			CHECK_EQ(World.Save(World.SysIn, {{"group_multi_company", false}}).Status, 200);
			CHECK(!Sees(World.Admin) && !Sees(World.SalIn));
			{ // the same for code that works as a person, whom no request gave a company
				const Host::FEnvPtr Handle = Host::NewEnvAs(World.AdminId);
				CHECK_EQ(Base::SearchCount(FEnv(Handle.get())["sale.order"], FDomain{{"name", ST_EQ, "O-beta"}}), int64_t{0});
				CHECK_EQ(Base::SearchCount(FEnv(Handle.get())["sale.order"], FDomain{{"name", ST_EQ, "O-own"}}), int64_t{1});
			}
			CHECK(Works()["allowed_company_ids"].dump() == "[" + std::to_string(World.Company) + "]" && !Has(Orders().Body.dump(), "O-beta") && Has(Orders().Body.dump(), "O-own"));
			CHECK(On(World.SalIn, "res.partner", "write", ParseJsonWithIds(R"({"ids": [#], "values": {"t_where": "downstairs"}})", {World.Partner})).Status >= 400);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(std::string(Env["res.partner"].Browse({World.Partner}).Get("t_where").AsStr()), std::string("upstairs"));
				CHECK_EQ(Base::SearchCount(Env["sale.order"], FDomain()), int64_t{3}); // the system's own code still reaches every company
			});
		});
	}

	void AccessConfigTestsEach()
	{
		ConfigTests();
	}
} // namespace

extern const FArea AccessConfigTests;
constinit const FArea AccessConfigTests("config", {&AppTconf, &AppTconfbad1, &AppTconfbad2, &AppTconfbad3, &AppTconfbad4, &AppTconfbad5, &AppTconfbad6, &AppTconfbad7, &AppTconfbad8, &AppTconfbad9, &AppTconfbad10, &AppTconfbad11, &AppTconfbad12, &AppTconfbad13, &AppTconfbad14, &AppTconfbad15, &AppTconfbad16, &AppTconfbad17, &AppTconfbad18}, AccessConfigTestsEach);
