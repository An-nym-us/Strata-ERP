// Roles asked for by name (has_group, a list of names): the names are the database's as they are now, kept with the plan.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"

#include "access/Access.h"
#include "records/Environment.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

using namespace Strata;

namespace
{
	void RoleNameTests()
	{
		Run("has_group: a role is held under every external id the database gives it now, as it is changed, and an archived user holds none", [&]
		{
			CHECK(Start(Storage("rolenames")));
			st_id Manager = 0;
			st_id Settings = 0;
			st_id Cy = 0;
			st_id Partner = 0;
			const auto AsSystem = [](const std::function<void(FEnv&)>& Work)
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				Work(Env);
				Env.Commit();
			};
			AsSystem([&](FEnv& Env)
			{
				Manager = Env.Ref("base.group_erp_manager").Id();
				Settings = Env.Ref("base.group_system").Id();
				Cy = Base::Create(Env["res.users"], Env.Vals({{"name", "cy"}, {"login", "cy"}, {"group_ids", FValue::Ids({Manager})}})).Id();
				Partner = Env["res.users"].Browse({Cy}).Related("partner_id").Id();
			});
			const auto Holds = [&](const char* Role)
			{
				auto Handle = Host::NewEnvAs(Cy);
				return FEnv(Handle.get()).HasGroup(Role);
			};
			const auto Passes = [&](const std::vector<std::string>& Named)
			{
				auto Handle = Host::NewEnvAs(Cy);
				return Core::HoldsNamed(Core::Owner(Handle.get()), Named);
			};
			const auto Name = [&](const char* Module, const char* Of, const char* Model, st_id Id)
			{
				st_id Made = 0;
				AsSystem([&](FEnv& Env)
				{ Made = Base::Create(Env["ir.model.data"], Env.Vals({{"module", Module}, {"name", Of}, {"model", Model}, {"res_id", Id}})).Id(); });
				return Made;
			};
			const auto Give = [&](st_id Role, uint32_t How)
			{
				AsSystem([&](FEnv& Env)
				{ Base::Write(Env["res.users"].Browse({Cy}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, How)}})); });
			};
			CHECK(Holds("base.group_erp_manager") && Holds("base.group_user") && !Holds("base.group_system") && !Holds("test.manages"));
			const st_id Manages = Name("test", "manages", "res.groups", Manager);
			CHECK(Holds("test.manages") && Passes({"test.manages"}) && !Passes({"!test.manages"}) && Passes({"base.group_system", "test.manages"}));
			Name("test", "settings", "res.groups", Settings); // a role they do not hold, and a record that is no role
			Name("test", "partner", "res.partner", Partner);
			CHECK(!Holds("test.settings") && !Holds("test.partner") && !Passes({"test.settings", "test.partner"}));
			// "te.st.manages" is the name "st.manages" in the app "te", and nothing names the role so: a dot in an app's name
			// does not make another way to it.
			Name("te.st", "manages", "res.groups", Manager);
			CHECK(!Holds("te.st.manages") && !Passes({"te.st.manages"}));
			Name("te", "st.manages", "res.groups", Manager);
			CHECK(Holds("te.st.manages"));
			Give(Manager, ST_IDS_REMOVE);
			CHECK(!Holds("test.manages") && !Holds("base.group_erp_manager") && !Passes({"test.manages"}));
			Give(Manager, ST_IDS_ADD);
			CHECK(Holds("test.manages"));
			AsSystem([&](FEnv& Env)
			{ Base::Unlink(Env["ir.model.data"].Browse({Manages})); });
			CHECK(!Holds("test.manages") && Holds("base.group_erp_manager"));
			// In the transaction that changes them, as that transaction has them.
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Write(Env["res.users"].Browse({Cy}), Env.Vals({{"group_ids", FValue::Ids(&Settings, 1, ST_IDS_ADD)}}));
				bool bHolds = false;
				Core::WorkAsUser(*Core::Owner(Handle.get()), Cy, [&](Core::FEnv& AsCy)
				{ bHolds = Core::HasGroup(&AsCy, "base.group_system"); });
				CHECK(bHolds);
			}
			CHECK(!Holds("base.group_system")); // and that one was not kept
			AsSystem([&](FEnv& Env)
			{ Base::Write(Env["res.users"].Browse({Cy}), Env.Vals({{"active", false}})); });
			CHECK(!Holds("base.group_erp_manager") && !Holds("base.group_user"));
		});

		Run("has_group: the system user, whose environment the system's own is, keeps its roles though archived, by the names of roles alone", [&]
		{
			CHECK(Start(Storage("rootroles")));
			auto Handle = Host::NewEnv();
			FEnv System(Handle.get());
			const FRecordset Root = System.Ref("base.user_root");
			const st_id Role = System.Ref("base.group_erp_manager").Id();
			Base::Write(Root, System.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
			CHECK(!Root.Get("active").AsBool());
			CHECK(!System["res.country"].Browse({Role}).Exists().IsEmpty()); // a record of another kind with the role's number
			const auto Name = [&](const char* Of, const char* Model)
			{ Base::Create(System["ir.model.data"], System.Vals({{"module", "test"}, {"name", Of}, {"model", Model}, {"res_id", Role}})); };
			Name("roots_role", "res.groups");
			Name("a_country", "res.country");
			System.Commit();
			CHECK(System.HasGroup("test.roots_role") && !System.HasGroup("test.a_country") && !System.HasGroup("base.group_system"));
		});
	}

	void AccessRoleNameTestsEach()
	{
		RoleNameTests();
	}
} // namespace

extern const FArea AccessRoleNameTests;
constinit const FArea AccessRoleNameTests("role names", {}, AccessRoleNameTestsEach);
