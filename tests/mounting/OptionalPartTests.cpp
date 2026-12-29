// What an app adds to a model of another app that may not be installed (FModelBuilder::Optional, `_optional`): left out with a
// note, there as soon as that app comes, whichever comes first, and gone with it; and asking whether a model or a field is there.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <Strata/Model.h>

using namespace Strata;

static constexpr TMethod<std::string_view()> Greet{"_t_greet"};

namespace
{
	// Says who greets before whoever is next.
	std::string_view Say(const TCall<std::string_view()>& Self, const char* Who)
	{
		return Self.Env().Hold(std::string(Who) + ">" + std::string(Self.Super()));
	}
} // namespace

STRATA_STATIC_APP(AppTopthost, "topthost", "1.0", "")
{
	App.Model("t.opthost").Field("name", Char()).Method(Greet, [](TCall<std::string_view()>&)
	{ return std::string_view("host"); });
}

// The part of topt that is for topthost.
struct FTOptional : TModel<FTOptional>
{
	STRATA_MODEL_CLASS(FTOptional)
	static constexpr auto _inherit = "t.opthost";
	static constexpr bool _optional = true;

	FChar Extra = Char("extra").Default("kept");

	FRecordRule Named = Rule("t_opt_named", NSLOCTEXT("TOpt", "Named", "Those with a name"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "hidden"}}).OnFor({"base.group_user"});
};

STRATA_STATIC_APP(AppTopt, "topt", "1.0", "")
{
	App.Model("t.optown").Field("name", Char());
	App.Register<FTOptional>();
	App.Extend("t.opthost").Optional().Method(Greet, [](TCall<std::string_view()>& Self)
	{ return Say(Self, "opt"); });
}
// Builds on what both have: its version runs before topt's.
STRATA_STATIC_APP(AppTopton, "topton", "1.0", "topt, topthost")
{
	App.Extend("t.opthost").Field("extra", Char().Default("changed")).Method(Greet, [](TCall<std::string_view()>& Self)
	{ return Say(Self, "on"); });
}
// Says it is not optional, and is refused as one that says nothing.
STRATA_STATIC_APP(AppToptnot, "toptnot", "1.0", "")
{
	App.Extend("t.opthost").Optional(false).Field("extra", Char());
}

namespace
{
	// An app whose newer version brings a model that the app after it waits for; the version after that has it no more, and the
	// next one has it again.
	void AddLate(FApp& App)
	{
		App.Model("t.late").Field("name", Char());
		App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nlate,Late,model_t_late,base.group_user,1,0,0,0\n");
	}
} // namespace
STRATA_EMPTY_APP(AppTlate, "tlate", "1.0", "base")
STRATA_STATIC_APP(AppTlatewith, "tlate", "1.1", "base")
{
	AddLate(App);
}
STRATA_EMPTY_APP(AppTlatewithout, "tlate", "1.2", "base")
STRATA_STATIC_APP(AppTlateagain, "tlate", "1.3", "base")
{
	AddLate(App);
}

struct FTWaiting : TModel<FTWaiting>
{
	STRATA_MODEL_CLASS(FTWaiting)
	static constexpr auto _inherit = "t.late";
	static constexpr bool _optional = true;

	FRecordRule Named = Rule("t_wait_named", NSLOCTEXT("TOpt", "Shown", "Those not hidden"), FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = "hidden"}}).OnFor({"base.group_user"});
};

STRATA_STATIC_APP(AppTwaiting, "twaiting", "1.0", "base")
{
	App.Register<FTWaiting>();
}

namespace
{
	const char* const LeftOut = "adds to model 't.opthost', which no installed app defines: that part of it is left out";

	std::string Noted()
	{
		std::vector<Host::FAppProblem> Problems;
		std::string Why;
		std::string Out;
		CHECK(Host::CheckApps("", Problems, Why));
		for (const Host::FAppProblem& Found : Problems)
		{
			if (Has(Found.Text, LeftOut))
			{
				CHECK(Found.Kind == Host::FAppProblem::Note);
				Out += Found.App + " ";
			}
		}
		return Out;
	}

	// How many rules there are under topt's name for its rule, and for its model.
	int64_t Rules(const FEnv& Env)
	{
		const FRecordset Named = Env.Ref("topt.t_opt_named", false).Exists();
		const int64_t OfModel = Base::SearchCount(Env["ir.rule"], FDomain{{.Field = "model_id.model", .OperatorCode = ST_EQ, .Value = "t.opthost"}});
		CHECK_EQ(NumberAs<int64_t>(Named.IsEmpty() ? 0 : 1), OfModel);
		return OfModel;
	}
	void CheckThere(const std::string& Greeting, const char* Extra)
	{
		const auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		CHECK(Env.HasModel("t.opthost") && Env["t.opthost"].HasField("extra") && Env["t.opthost"].HasField("name") && !Env["t.opthost"].HasField("never_named_0b1c"));
		const FRecordset One = Base::Create(Env["t.opthost"], Env.Vals({{"name", "One"}}));
		CHECK_EQ(One.Get("extra").AsStr(), std::string_view(Extra));
		CHECK_EQ(std::string(Greet(One)), Greeting);
		CHECK_EQ(Rules(Env), int64_t{1});
		CHECK_EQ(Noted(), "");
	}
	void CheckAbsent()
	{
		const auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		CHECK(!Env.HasModel("t.opthost") && !Env.HasModel("never_named_model_0b1c") && Env.HasModel("t.optown"));
		CHECK_EQ(Base::Create(Env["t.optown"], Env.Vals({{"name", "Own"}})).Get("name").AsStr(), std::string_view("Own")); // asking left no error behind
		CHECK_EQ(Base::SearchCount(Env["ir.model"], FDomain{{"model", ST_EQ, "t.opthost"}}), int64_t{0});
		CHECK_EQ(Rules(Env), int64_t{0});
		CHECK_EQ(Noted(), "topt topt "); // its class and what it adds beside it
	}

	// Upgrades tlate to this version of it.
	void TakeLate(st_entry_fn Version)
	{
		std::string Why;
		CHECK(Host::RegisterStatic(Version, Why) && Host::Upgrade({"tlate"}, Why));
		CHECK_EQ(Why, "");
	}
	// How many ids twaiting has for the row of t.late: one once it is tied to it.
	int64_t TiedToLate()
	{
		const auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		return Base::SearchCount(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "twaiting"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "model_t_late"}});
	}
	void CheckHiddenFrom(st_id Clerk)
	{
		AsSystem([](FEnv& Env)
		{
			for (const char* Name : {"hidden", "shown"})
			{
				Base::Create(Env["t.late"], Env.Vals({{"name", Name}}));
			}
			Env.Commit();
		});
		const auto Handle = Host::NewEnvAs(Clerk);
		const FEnv Env(Handle.get());
		const FRecordset Lates = Env["t.late"];
		CHECK(Base::SearchCount(Lates, FDomain{{"name", ST_EQ, "shown"}}) > 0);
		CHECK_EQ(Base::SearchCount(Lates, FDomain{{"name", ST_EQ, "hidden"}}), int64_t{0});
	}

	void MountingOptionalPartTestsEach()
	{
		Run("an optional part has its rules when its model comes with a newer version of an installed app, and when it comes back", []
		{
			Begin({"tlate", "twaiting"});
			st_id Clerk = 0;
			AsSystem([&](FEnv& Env)
			{
				Clerk = Base::Create(Env["res.users"], Env.Vals({{"name", "clerk"}, {"login", "clerk"}, {"group_ids", FValue::Ids(std::vector<st_id>{Env.Ref("base.group_user").Id()})}})).Id();
				Env.Commit();
			});
			CHECK_EQ(TiedToLate(), int64_t{0});
			TakeLate(&AppTlatewith);
			CHECK_EQ(TiedToLate(), int64_t{1});
			CheckHiddenFrom(Clerk);
			TakeLate(&AppTlatewithout);
			CHECK_EQ(TiedToLate(), int64_t{0});
			TakeLate(&AppTlateagain);
			CHECK_EQ(TiedToLate(), int64_t{1});
			CheckHiddenFrom(Clerk);
		});

		Run("an optional part of an app waits for the model it adds to, comes with it and goes with it", []
		{
			Begin({"topt"});
			CheckAbsent();
			CHECK(Install({"topthost"}));
			CheckThere("opt>host", "kept");
			std::string Why;
			CHECK(Host::Uninstall("topthost", Why)); // topt does not need it
			CHECK_EQ(Why, "");
			CheckAbsent();
			CHECK(Install({"topthost"}));
			CheckThere("opt>host", "kept");
		});

		Run("an optional part is there at once when its model is, and what is built on it still comes after", []
		{
			Begin({"topthost", "topt"});
			CheckThere("opt>host", "kept");
			CHECK(Install({"topton"}));
			CheckThere("on>opt>host", "changed");
			Begin({"topton"});
			CheckThere("on>opt>host", "changed");
		});

		Run("a part that is not optional is refused where its model is not there", []
		{
			Begin({});
			std::string Why;
			CHECK(!Install({"toptnot"}, &Why) && Has(Why, "t.opthost"));
		});
	}
} // namespace

extern const FArea MountingOptionalPartTests;
constinit const FArea MountingOptionalPartTests("optional parts", {&AppTopthost, &AppTopt, &AppTopton, &AppToptnot, &AppTlate, &AppTwaiting}, MountingOptionalPartTestsEach);
