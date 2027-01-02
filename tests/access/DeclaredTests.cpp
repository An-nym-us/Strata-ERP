// How an app is told of models and fields as they are declared (792, 842): everything to the system, and to a person what
// fields_get tells them, with one answer for what is hidden and for what was never there.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/Values.h"
#include "worlds/EveryWorld.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constexpr const char* Kept = "sale.group_sale_salesman";
}

STRATA_STATIC_APP(AppTdeclared, "tdeclared", "1.0", "sale")
{
	App.Model("t.told")
	    .Field("name", Char().Size(40).Required().Label("What it is called"))
	    .Field("weight", Float().Digits(3))
	    .Field("width", Float())
	    .Field("kind", Selection({{"b", "Big"}, {"a", "Any"}}))
	    .Field("about", Reference({{"res.partner", "Contact"}, {"ir.cron", "Job"}}))
	    .Field("price", Monetary().CurrencyField("coin_id"))
	    .Field("coin_id", Many2one("res.currency").Groups(Kept))
	    .Field("remark", Text().Groups(Kept))
	    .Field("house", Char().Groups("base.group_user,sale.group_sale_manager"))
	    .Field("key", Char().Secret())
	    .Field("found", Char().Index())
	    .Field("searched", Char().TextIndex())
	    .Field("code", Char())
	    .Field("part", Char())
	    .Field("few", Char())
	    .Field("partner_id", Many2one("res.partner"))
	    .Field("job_ids", Many2many("ir.cron"))
	    .Field("partner_name", Related("partner_id.name"))
	    .Field("kept_name", Related("partner_id.name").Stored())
	    .Unique("code_part", {"code", "part"}, "taken")
	    .Index("some_few", {"few"}, FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "x"}})
	    .Check("no_part", FDomain{{.Field = "part", .OperatorCode = ST_NE, .Value = "x"}}, "no");
	App.Model("t.told_shape").Abstract().Field("name", Char().Index());
	App.Model("t.told_wizard").Transient().Field("name", Char());
	App.Model("t.told_code").ByCode().Field("name", Char());
	App.Model("t.told_heir").Delegate("t.told", "told_id").Field("told_id", Many2one("t.told").Required().OnDelete(Cascade));
	App.Model("t.told_note").Attr("access_through", "told_id").Field("told_id", Many2one("t.told").Required().OnDelete(Cascade));
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\ntold,Told,model_t_told,base.group_user,1,1,0,0\n");
}

namespace
{
	struct FToldWorld : FLoginWorld
	{
		st_id Ina = 0; // works in the company, and has no other role

		FToldWorld() noexcept(false)
			: FLoginWorld(true, {"sale", "stock", "tdeclared"})
		{
			AsSystem([&](FEnv& Env)
			{
				Ina = Base::Create(Env["res.users"], Env.Vals({{"name", "Ina"}, {"login", "ina"}, {"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}})).Id();
				Env.Commit();
			});
		}
		FToldWorld(const FToldWorld&) = delete;
		FToldWorld& operator=(const FToldWorld&) = delete;
		FToldWorld(FToldWorld&&) = delete;
		FToldWorld& operator=(FToldWorld&&) = delete;
		~FToldWorld() = default;
	};

	void AsPerson(st_id Uid, const std::function<void(FEnv&)>& Body)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
		FEnv Env(Handle.get());
		Body(Env);
	}

	FDeclaredField Told(const FEnv& Env, const char* Field, const char* Model = "t.told")
	{
		const auto Got = Env.DeclaredField(Model, Field);
		CHECK(Got.has_value());
		return Got.value_or(FDeclaredField{});
	}

	void OfFields()
	{
		Run("declared: the system is told how a field is declared", []
		{
			const FToldWorld World;
			AsSystem([](FEnv& Env)
			{
				const FDeclaredField Name = Told(Env, "name");
				CHECK(Name.Type == ST_F_CHAR && Name.Size == 40 && Name.Digits == -1 && Name.Label == "What it is called");
				CHECK(Name.bRequired && Name.bStored && !Name.bReadonly && !Name.bComputed && !Name.bSecret && !Name.bInherited && !Name.bForRoles);
				CHECK(Name.LinkedModel.empty() && Name.CurrencyField.empty() && Name.Choices.empty() && Name.Roles.empty());
				CHECK(Told(Env, "weight").Digits == 3 && Told(Env, "width").Digits == -1 && Told(Env, "width").Size == 0 && !Told(Env, "width").bRequired);
				CHECK(Told(Env, "kind").Choices == (std::vector<std::pair<std::string, std::string>>{{"b", "Big"}, {"a", "Any"}}));
				CHECK_EQ(Told(Env, "about").Choices.size(), size_t{2});
				CHECK_EQ(Told(Env, "price").CurrencyField, "coin_id");
				CHECK_EQ(Told(Env, "partner_id").LinkedModel, "res.partner");
				CHECK(Told(Env, "remark").bForRoles && Told(Env, "remark").Roles == std::vector<std::string>{Kept});
				CHECK(Told(Env, "house").Roles == (std::vector<std::string>{"base.group_user", "sale.group_sale_manager"}));
				CHECK(Told(Env, "key").bSecret);
				const FDeclaredField Read = Told(Env, "partner_name");
				CHECK(Read.bComputed && !Read.bStored && Read.bReadonly);
				CHECK(Told(Env, "kept_name").bComputed && Told(Env, "kept_name").bStored);
				const FDeclaredField OfHeir = Told(Env, "name", "t.told_heir"); // kept on the record it delegates to, and required there
				CHECK(OfHeir.bInherited && OfHeir.bStored && OfHeir.bRequired && !OfHeir.bComputed);
			});
		});
		Run("declared: a field has an index where a search by it alone finds one, however that came to be", []
		{
			const FToldWorld World;
			AsSystem([](FEnv& Env)
			{
				std::set<std::string> Indexed;
				for (const char* Name : {"name", "found", "searched", "code", "part", "few", "partner_id", "partner_name", "kept_name", "job_ids", "create_uid"})
				{
					if (Told(Env, Name).bIndexed)
					{
						Indexed.insert(Name);
					}
				}
				CHECK(Indexed == (std::set<std::string>{"found", "code", "partner_id"}));
				CHECK(!Told(Env, "name", "t.told_shape").bIndexed);
				CHECK(Told(Env, "found", "t.told_heir").bIndexed && !Told(Env, "name", "t.told_heir").bIndexed);
			});
		});
		Run("declared: what is not there for whoever asks is answered as what was never declared", []
		{
			const FToldWorld World;
			const auto IsNothing = [](const FEnv& Env, const std::string& Model, const std::string& Field)
			{
				st_declared_field Out{};
				Out.type = 77;
				int There = 7;
				const int Done = GApi->declared_field(Env.Raw(), Model.data(), Model.size(), Field.data(), Field.size(), &Out, &There);
				return Done == 1 && There == 0 && Out.type == 0 && Out.flags == 0 && Out.linked_model == 0 && Out.label.len == 0 && Out.nchoices == 0 && GApi->get_error(Env.Raw()).len == 0;
			};
			AsPerson(World.Sal, [&](FEnv& Env)
			{
				CHECK(Told(Env, "remark").bForRoles && Told(Env, "remark").Roles.empty()); // which roles there are is not theirs to know
				CHECK_EQ(Told(Env, "price").CurrencyField, "coin_id");
			});
			AsPerson(World.Nia, [&](FEnv& Env)
			{ CHECK(IsNothing(Env, "t.told", "name") && !Env.DeclaredModel("t.told")); });
			AsPerson(World.Ina, [&](FEnv& Env)
			{
				CHECK(Told(Env, "house").bForRoles && Told(Env, "house").Roles.empty());
				CHECK(Told(Env, "price").CurrencyField.empty()); // it is kept from them, and so is its name
				CHECK(Told(Env, "about").Choices == (std::vector<std::pair<std::string, std::string>>{{"res.partner", "Contact"}}));
				for (const char* Hidden : {"remark", "coin_id", "key", "job_ids", "nothing", "", "partner_id.name"})
				{
					CHECK(IsNothing(Env, "t.told", Hidden));
				}
				CHECK(IsNothing(Env, "t.told", std::string("name\0", 5)) && IsNothing(Env, "t.told", std::string(100'000, 'x')));
				CHECK(IsNothing(Env, "ir.cron", "name") && IsNothing(Env, "t.no_such", "name") && IsNothing(Env, "", "name"));
				CHECK(!Env.DeclaredModel("ir.cron") && !Env.DeclaredModel("t.no_such_model") && !Env.DeclaredModel(""));
				CHECK_EQ(Core::FindPermanentName("t.no_such_model"), st_name{0}); // asking keeps no name
				CHECK(Told(Env.Sudo(), "key").bSecret && Env.Sudo().DeclaredModel("ir.cron"));
				CHECK(!Env.DeclaredField("t.told", "key") && !Env.DeclaredModel("ir.cron")); // sudo's answer was for sudo
			});
		});
	}

	void OfModels()
	{
		Run("declared: a model says what it is, and what whoever asks may do with its records", []
		{
			const FToldWorld World;
			AsSystem([](FEnv& Env)
			{
				const auto Is = [&](const char* Model)
				{
					const FDeclaredModel Said = Env.DeclaredModel(Model).value_or(FDeclaredModel{});
					return std::vector<bool>{Said.bAbstract, Said.bPassing, Said.bByCode, Said.bAccess, Said.bThrough, Said.May(EPerm::All)};
				};
				CHECK(Is("t.told") == (std::vector<bool>{false, false, false, false, false, true}));
				CHECK(Is("t.told_shape") == (std::vector<bool>{true, false, false, false, false, true}));
				CHECK(Is("t.told_wizard") == (std::vector<bool>{false, true, false, false, false, true}));
				CHECK(Is("t.told_code") == (std::vector<bool>{false, false, true, false, false, true}));
				CHECK(Is("res.groups").at(3) && Is("t.told_note").at(4));
				CHECK_EQ(Env.DeclaredModel("res.partner").value_or(FDeclaredModel{}).Label, "Contact");
			});
			AsPerson(World.Ina, [](FEnv& Env)
			{
				const FDeclaredModel Mine = Env.DeclaredModel("t.told").value_or(FDeclaredModel{});
				CHECK(Mine.May(EPerm::Read) && Mine.May(EPerm::Write) && Mine.May(EPerm::Read | EPerm::Write));
				CHECK(!Mine.May(EPerm::Create) && !Mine.May(EPerm::Unlink) && !Mine.May(EPerm::Read | EPerm::Create));
			});
		});
	}

	// Holds what one person is told by the two ways against each other, for every model there is.
	void HoldAgainstFieldsGet(const std::vector<Everything::FModelFacts>& Models, st_id Uid, const Server::FHeaders& Who)
	{
		AsPerson(Uid, [&](FEnv& Env)
		{
			for (const Everything::FModelFacts& Facts : Models)
			{
				const std::string& Model = Facts.Name;
				const FRemote Got = On(Who, Model, "fields_get");
				CHECK_EQ(Env.DeclaredModel(Model).has_value(), Got.Status == 200);
				std::map<std::string, FJsonDoc> Shown;
				for (const FJsonDoc& Field : Got.Status == 200 ? Got.Body["fields"] : FJsonDoc::array())
				{
					Shown[Field["name"].get<std::string>()] = Field;
				}
				for (const Everything::FModelFacts::FFieldFacts& Field : Facts.Fields)
				{
					const std::string& Name = Field.Name;
					const auto Said = Env.DeclaredField(Model, Name);
					const auto Json = Shown.find(Name);
					Everything::Hold(Said.has_value() == (Json != Shown.end()), Model, Name + " is told of in one way and not in the other");
					if (!Said || Json == Shown.end())
					{
						continue;
					}
					const FJsonDoc& Other = Json->second;
					Everything::Hold(Said->Label == Other.value("label", "") && Said->bReadonly == Other.value("readonly", false) && Said->Digits == Other.value("digits", -1) && Said->Size == Other.value("size", 0U) && Said->LinkedModel == Other.value("model", "") && Said->CurrencyField == Other.value("currency_field", "") && Said->Choices.size() == Other.value("selection", FJsonDoc::array()).size(), Model, Name + " is told of otherwise: " + Other.dump());
				}
			}
		});
	}

	void AccessDeclaredTestsEach()
	{
		OfFields();
		OfModels();
		Run("declared: a person is told of the fields fields_get tells them of, and of no others, in every model", []
		{
			const FToldWorld World;
			const std::vector<Everything::FModelFacts> Models = Everything::EveryModel();
			st_id Admin = 0;
			AsSystem([&](FEnv& Env)
			{
				Admin = Env.Ref("base.user_admin").Id();
			});
			CHECK(Models.size() > 50);
			HoldAgainstFieldsGet(Models, World.Sal, LogIn("sal", SalPw));
			HoldAgainstFieldsGet(Models, World.Eva, LogIn("eva", EvaPw));
			HoldAgainstFieldsGet(Models, Admin, LogIn("admin", AdminPw));
		});
	}
} // namespace

extern const FArea AccessDeclaredTests;
constinit const FArea AccessDeclaredTests("declared", {&AppTdeclared}, AccessDeclaredTestsEach);
