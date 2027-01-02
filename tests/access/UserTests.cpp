// Users and roles: base's own, who may change which, and what keeps the system's rows its own.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "basics/Crypto.h"
#include "basics/Values.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

// An app whose name is kept for external ids made outside apps (__export__, __import__): never mounted.
STRATA_EMPTY_APP(AppTunder, "__tunder", "1.0", "")

// Roles of four kinds: one that only adds, one that forbids, one built on that, and one for sharing.
STRATA_DATA_APP(AppTnewrole, "tnewrole", "1.0", "")
{
	App.Data("security/roles.xml", R"(<odoo>
    <record id="role_plain" model="res.groups"><field name="name">Plain</field><field name="implied_ids" eval="[Command.link(ref('base.group_user'))]"/></record>
    <record id="role_no" model="res.groups"><field name="name">No new contacts</field></record>
    <record id="role_on_no" model="res.groups"><field name="name">Built on no</field><field name="implied_ids" eval="[Command.link(ref('role_no'))]"/></record>
    <record id="role_share" model="res.groups"><field name="name">Sharing</field><field name="share" eval="True"/></record>
    <record id="role_blind" model="res.groups"><field name="name">Blind</field><field name="forbid_rule_ids" eval="[Command.link(ref('base.res_partner_rule'))]"/></record>
    <record id="role_less" model="res.groups"><field name="name">Less</field><field name="implied_ids" eval="[Command.link(ref('base.group_user'))]"/><field name="remove_rule_ids" eval="[Command.link(ref('base.res_company_rule_employee'))]"/></record>
    <record id="role_given" model="res.groups"><field name="name">Given</field><field name="user_ids" eval="[Command.link(ref('base.user_admin'))]"/></record>
    <record id="no_new_contacts" model="ir.model.access"><field name="name">no new contacts</field><field name="model_id" ref="base.model_res_partner"/><field name="group_id" ref="role_no"/><field name="perm_create" eval="True"/><field name="mode">forbid</field></record>
</odoo>)");
}

// An app that gives the public user roles every way an app's own code can (ROADMAP 458 waits for the owner): its data
// file gives one and builds the Public role on another, its READY hook gives a third, its uninstall hook a role of base.
STRATA_STATIC_APP(AppTpublicGift, "tpublicgift", "1.0", "")
{
	App.Data("security/gifts.xml", R"(<odoo>
    <record id="role_by_file" model="res.groups"><field name="name">Given by a file</field><field name="user_ids" eval="[Command.link(ref('base.user_public'))]"/></record>
    <record id="role_beneath" model="res.groups"><field name="name">Beneath the public</field><field name="user_ids" eval="[Command.link(ref('base.user_public'))]"/></record>
    <record id="base.group_public" model="res.groups"><field name="implied_ids" eval="[Command.link(ref('role_beneath'))]"/></record>
    <record id="role_by_hook" model="res.groups"><field name="name">Given by a hook</field></record>
</odoo>)");
	App.OnReady([](FEnv Env)
	{ Base::Write(Env.Ref("tpublicgift.role_by_hook"), Env.Vals({{"user_ids", FValue::Link(Env.Ref("base.user_public"))}})); });
	App.OnUninstall([](FEnv Env)
	{ Base::Write(Env.Ref("base.group_user"), Env.Vals({{"user_ids", FValue::Link(Env.Ref("base.user_public"))}})); });
}

namespace
{
	// Takes base's external ids of `Names` out of a closed database, as SQL does.
	void RemoveExternalIds(Core::IStore& Store, std::initializer_list<const char*> Names)
	{
		for (const char* Name : Names)
		{
			const std::vector<Core::FStoreTerm> Terms{{.Column = "module", .OperatorCode = ST_EQ, .Value = Core::FVal::OfStr("base")}, {.Column = "name", .OperatorCode = ST_EQ, .Value = Core::FVal::OfStr(Name)}};
			Store.Remove("ir_model_data", Store.Search("ir_model_data", Terms, {}));
		}
	}

	// The first company put away, as an administrator may: everybody active works in a company of their own first. Gives
	// the first company's id.
	st_id ArchiveFirstCompany()
	{
		auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		const FRecordset First = Env.Ref("base.main_company");
		const FRecordset Own = Base::Create(Env["res.company"], Env.Vals({{"name", "Own"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}}));
		const FRecordset People = Base::Search(Env["res.users"], FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(First.Id())}});
		Base::Write(People, Env.Vals({{"company_ids", FValue::Link(Own)}}));
		Base::Write(People, Env.Vals({{"company_id", FValue::Ref(Own.Id())}}));
		Base::Write(First, Env.Vals({{"active", false}}));
		Env.Commit();
		return First.Id();
	}

	void UserTests()
	{

		Run("base has the system user (id 1, cannot log in) and admin/admin, who must change the password", [&]
		{
			const std::string Where = Storage("users");
			CHECK(Start(Where));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Root = Env.Ref("base.user_root");
			const FRecordset Admin = Env.Ref("base.user_admin");
			CHECK_EQ(Root.Id(), st_id{1});
			CHECK_EQ(Admin.Id(), st_id{2});
			CHECK_EQ(std::string(Root.Get("login").AsStr()), std::string("__system__"));
			CHECK(!Root.Get("active").AsBool() && Root.Get("password").AsStr().empty());              // archived and without a password
			CHECK(Base::Search(Env["res.users"], FDomain{{"login", ST_EQ, "__system__"}}).IsEmpty()); // archived: not found by a plain search
			CHECK_EQ(std::string(Admin.Get("login").AsStr()), std::string("admin"));
			CHECK_EQ(std::string(Admin.Get("name").AsStr()), std::string("Administrator")); // kept on the user's contact
			CHECK(Admin.Get("must_change_password").AsBool());
			const std::string Kept(Admin.Get("password").AsStr());
			bool bReplace = false;
			CHECK(Kept.rfind("$argon2id$", 0) == 0); // never the password itself
			CHECK(Core::Crypto::CheckPassword("admin", Kept, bReplace) && !bReplace);
			CHECK(!Core::Crypto::CheckPassword("Admin", Kept, bReplace));
			CHECK_EQ(Admin.Related("group_ids").Ids(), (std::vector<st_id>{Env.Ref("base.group_partner_manager").Id(), Env.Ref("base.group_allow_export").Id(), Env.Ref("base.group_system").Id()}));
			CHECK_EQ(Admin.Get("partner_id").AsInt(), Env.Ref("base.partner_admin").Id());
			CHECK_EQ(Env.Ref("base.partner_admin").Related("user_ids").Ids(), (std::vector<st_id>{2}));
			CHECK_EQ(Admin.Get("company_id").AsInt(), Env.Ref("base.main_company").Id());
			CHECK_EQ(Admin.Related("company_ids").Ids(), (std::vector<st_id>{Env.Ref("base.main_company").Id()}));
			CHECK(!Env.Ref("base.partner_root").Get("active").AsBool());

			// Roles built on roles: Settings on Access Rights and on importing, Access Rights on Contact Creation and Internal User.
			CHECK_EQ(Env.Ref("base.group_system").Related("implied_ids").Ids(), (std::vector<st_id>{Env.Ref("base.group_erp_manager").Id(), Env.Ref("base.group_allow_import").Id()}));
			CHECK_EQ(Env.Ref("base.group_erp_manager").Related("implied_ids").Ids(), (std::vector<st_id>{Env.Ref("base.group_user").Id(), Env.Ref("base.group_partner_manager").Id()}));
			CHECK_EQ(Env.Ref("base.group_user").Related("implied_by_ids").Ids(), (std::vector<st_id>{Env.Ref("base.group_partner_manager").Id(), Env.Ref("base.group_erp_manager").Id()}));
			const FRecordset Rows = Base::Search(Env["ir.model.access"], FDomain{});
			CHECK_EQ(Rows.Num(), 53U);
			CHECK_EQ(Base::Search(Env["ir.model.access"], FDomain{{"mode", ST_NE, "allow"}}).Num(), 0U);
			const FRecordset Managers = Env.Ref("base.access_res_users_group_erp_manager");
			CHECK(Managers.Get("perm_unlink").AsBool() && Managers.Get("group_id").AsInt() == Env.Ref("base.group_erp_manager").Id());
			CHECK_EQ(Managers.Get("model_id").AsInt(), Env.Ref("base.model_res_users").Id());
			CHECK(!Env.Ref("base.access_res_users_group_user").Get("perm_write").AsBool());
			CHECK(Base::Search(Env["ir.model.access"], FDomain{{"model_id.model", ST_EQ, "res.users.apikeys"}}).IsEmpty());
			CHECK(Base::Search(Env["ir.model.access"], FDomain{{"model_id.model", ST_EQ, "res.users.session"}}).IsEmpty());

			// A password is kept as its hash whoever writes it; the system user is never given one.
			const FRecordset Bea = Base::Create(Env["res.users"], Env.Vals({{"name", "Bea"}, {"login", "bea"}, {"password", "bea's secret"}}));
			const std::string BeaKept(Bea.Get("password").AsStr());
			CHECK(BeaKept.rfind("$argon2id$", 0) == 0 && Core::Crypto::CheckPassword("bea's secret", BeaKept, bReplace));
			Base::Write(Bea, Env.Vals({{"password", "another one"}}));
			CHECK(Core::Crypto::CheckPassword("another one", std::string(Bea.Get("password").AsStr()), bReplace));
			CHECK(!Core::Crypto::CheckPassword("bea's secret", std::string(Bea.Get("password").AsStr()), bReplace));
			Base::Write(Bea, Env.Vals({{"password", ""}}));
			CHECK(Bea.Get("password").IsNull()); // no password: no login
			CHECK_ERROR("the system user (base.user_root) never logs in", Base::Write(Root, Env.Vals({{"password", "x"}})));
			CHECK_ERROR("never logs in", Base::Write(Root | Admin, Env.Vals({{"password", "x"}})));
			CHECK(Root.Get("password").AsStr().empty());

			// Logins are unique.
			CHECK_ERROR("two users with the same login", Env.Atomic([&]
			{ Base::Create(Env["res.users"], Env.Vals({{"name", "Other"}, {"login", "admin"}})); }));

			if (!Program().Postgres.empty())
			{ // Odoo 19's tables and columns, for the importer
				const FStrings Users = StoredColumns(Where, "res_users");
				for (const char* Column : {"partner_id", "login", "password", "active", "company_id", "share", "must_change_password", "create_uid", "write_uid"})
				{
					CHECK(std::ranges::find(Users, Column) != Users.end());
				}
				CHECK_EQ(StoredColumns(Where, "res_groups_users_rel"), (FStrings{"gid", "uid"}));
				CHECK_EQ(StoredColumns(Where, "res_groups_implied_rel"), (FStrings{"gid", "hid"}));
				CHECK_EQ(StoredColumns(Where, "res_company_users_rel"), (FStrings{"cid", "user_id"}));
				CHECK_EQ(StoredColumns(Where, "rule_group_rel"), (FStrings{"group_id", "rule_group_id"}));
				CHECK_EQ(StoredColumns(Where, "rule_group_forbid_rel"), (FStrings{"group_id", "rule_group_id"}));
				CHECK_EQ(StoredColumns(Where, "rule_group_remove_rel"), (FStrings{"group_id", "rule_group_id"}));
				const FStrings Access = StoredColumns(Where, "ir_model_access");
				CHECK(std::ranges::find(Access, "mode") != Access.end() && std::ranges::find(Access, "perm_unlink") != Access.end());
				const FStrings Keys = StoredColumns(Where, "res_users_apikeys");
				CHECK(std::ranges::find(Keys, "index") != Keys.end() && std::ranges::find(Keys, "key") != Keys.end());
			}
		});

		Run("an upgrade keeps the administrator's password and puts base's roles back as its files say", [&]
		{
			CHECK(Start(Storage("usersup")));
			std::string Changed;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"password", "a longer secret"}, {"must_change_password", false}}));
				Changed = Env.Ref("base.user_admin").Get("password").AsStr();
				Base::Write(Env.Ref("base.group_user"), Env.Vals({{"name", "Renamed"}}));
				Env.Commit();
			}
			std::string ErrorText;
			CHECK(Host::Upgrade({"base"}, ErrorText));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(std::string(Env.Ref("base.user_admin").Get("password").AsStr()), Changed); // made in code: an upgrade leaves it alone
			CHECK(!Env.Ref("base.user_admin").Get("must_change_password").AsBool());
			CHECK_EQ(std::string(Env.Ref("base.group_user").Get("name").AsStr()), std::string("Internal User")); // from base's file: follows it
			CHECK_EQ(Base::Search(Env["res.users"], FDomain{}.WithArchived()).Num(), 3U);                        // the system, the administrator, the public user: no second of any
		});

		Run("an upgrade gives the administrator the roles it brings, except any that could take something away", [&]
		{
			Begin({"tnewrole"});
			const FStrings Roles{"role_plain", "role_no", "role_on_no", "role_share", "role_blind", "role_less"};
			const auto Held = [&]
			{
				FStrings Out;
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const std::vector<st_id> Has = Env.Ref("base.user_admin").Related("group_ids").Ids();
				for (const std::string& Role : Roles)
				{
					if (std::ranges::find(Has, Env.Ref("tnewrole." + Role).Id()) != Has.end())
					{
						Out.push_back(Role);
					}
				}
				return Out;
			};
			CHECK_EQ(Held(), FStrings{}); // an install gives what its files say, and these say nothing
			std::string ErrorText;
			CHECK(Host::Upgrade({"tnewrole"}, ErrorText));
			CHECK_EQ(Held(), FStrings{}); // roles that were there before the upgrade are not news
			const auto Forget = [&]       // as if the version before had none of them
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				std::vector<st_id> Theirs{Env.Ref("tnewrole.role_given").Id()};
				for (const std::string& Role : Roles)
				{
					Theirs.push_back(Env.Ref("tnewrole." + Role).Id());
				}
				Base::Unlink(Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "tnewrole"}} && (FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "res.groups"}} || FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "ir.model.access"}})));
				Base::Unlink(Base::Search(Env["ir.model.access"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "no new contacts"}}));
				Base::Unlink(Env["res.groups"].Browse(Theirs));
				Env.Commit();
			};
			Forget();
			CHECK(Host::Upgrade({"tnewrole"}, ErrorText));
			CHECK_EQ(Held(), FStrings{"role_plain"});
			CHECK(Host::Upgrade({"tnewrole"}, ErrorText));
			CHECK_EQ(Held(), FStrings{"role_plain"}); // and the others are not news the next time
			// Who holds a role is for people to say (549): one a file gives the first login is not given again once it was taken away,
			// and a first login that is no administrator any more gets none, new or not.
			const auto IsGiven = []
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				return Env.Ref("base.user_admin").Related("group_ids").Contains(Env.Ref("tnewrole.role_given").Id());
			};
			// The first login's roles from now on, once `Before` is done.
			const auto HoldOnly = [](std::initializer_list<const char*> Names, const std::function<void(const FEnv&)>& Before)
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Before(Env);
				std::vector<st_id> Ids;
				std::ranges::transform(Names, std::back_inserter(Ids), [&](const char* Name)
				{ return Env.Ref(Name).Id(); });
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"group_ids", FValue::Ids(Ids)}}));
				Env.Commit();
			};
			CHECK(IsGiven());
			HoldOnly({"base.group_user", "base.group_system"}, [](const FEnv& /*unused*/) {});
			CHECK(Host::Upgrade({"tnewrole"}, ErrorText));
			CHECK(!IsGiven());
			HoldOnly({"base.group_user"}, [](const FEnv& Env)
			{ Base::Create(Env["res.users"], Env.Vals({{"name", "Bea"}, {"login", "bea"}, {"group_ids", FValue::Ids({Env.Ref("base.group_system").Id()})}})); });
			Forget();
			CHECK(Host::Upgrade({"tnewrole"}, ErrorText));
			CHECK_EQ(Held(), FStrings{});
			CHECK(!IsGiven());
		});

		Run("nobody locks everyone out: the last active user with the Settings role keeps it, stays active and stays", [&]
		{
			CHECK(Start(Storage("lastadmin")));
			st_id Admin = 2; // not a constant: the ways below take its address, and a constant has none of its own in a lambda
			constexpr const char* Nobody = "This would leave nobody to administer the database";
			st_id Settings = 0;
			st_id Bea = 0;
			st_id Chief = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Settings = Env.Ref("base.group_system").Id();
				Bea = Base::Create(Env["res.users"], Env.Vals({{"name", "Bea"}, {"login", "bea"}, {"group_ids", FValue::Ids({Env.Ref("base.group_erp_manager").Id()})}})).Id();
				Chief = Base::Create(Env["res.groups"], Env.Vals({{"name", "Chief"}, {"implied_ids", FValue::Ids({Settings})}})).Id();
				Env.Commit();
			}
			// Each way of losing the administrator, by the administrator: allowed or not, and undone either way.
			const std::vector<std::pair<const char*, std::function<void(FEnv&)>>> Ways{
				{"gives up the role", [&](FEnv& Env)
			{ Base::Write(Env["res.users"].Browse({Admin}), Env.Vals({{"group_ids", FValue::Ids(&Settings, 1, ST_IDS_REMOVE)}})); }},
				{"is taken off the role", [&](FEnv& Env)
			{ Base::Write(Env["res.groups"].Browse({Settings}), Env.Vals({{"user_ids", FValue::Ids(&Admin, 1, ST_IDS_REMOVE)}})); }},
				{"is archived", [&](FEnv& Env)
			{ Base::Write(Env["res.users"].Browse({Admin}), Env.Vals({{"active", false}})); }},
				{"is deleted", [&](FEnv& Env)
			{ Base::Unlink(Env["res.users"].Browse({Admin})); }},
			};
			const auto Refused = [&](st_id Who, bool bArchivedToo = false)
			{
				FStrings Out;
				for (const auto& [What, Do] : Ways)
				{
					auto Handle = Who ? Host::NewEnvAs(Who) : Host::NewEnv();
					FEnv Env(Handle.get());
					const FContextScope Asked = Env.WithContext({{"active_test", !bArchivedToo}});
					try
					{
						Env.Atomic([&]
						{ Do(Env); });
					}
					catch (const FError& Error)
					{
						CHECK(Has(Error.what(), Nobody));
						Out.emplace_back(What);
					}
					Env.Rollback();
				}
				return Out;
			};
			const FStrings All{"gives up the role", "is taken off the role", "is archived", "is deleted"};
			CHECK_EQ(Refused(Admin), All);    // the only one there is
			CHECK_EQ(Refused(Bea), All);      // and not by someone else who manages users either
			CHECK_EQ(Refused(0), FStrings{}); // the system's own work is not held to it
			const auto AsSystem = [&](const std::function<void(FEnv&)>& Do)
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				Do(Env);
				Env.Commit();
			};
			// An archived second administrator is none; an active one is, and then the first may go.
			AsSystem([&](FEnv& Env)
			{ Base::Write(Env["res.users"].Browse({Bea}), Env.Vals({{"group_ids", FValue::Ids(&Settings, 1, ST_IDS_ADD)}, {"active", false}})); });
			CHECK_EQ(Refused(Admin), All);
			CHECK_EQ(Refused(Admin, true), All); // also when the request asks to see archived records (S42)
			const auto BeaHolds = [&]
			{
				auto Handle = Host::NewEnvAs(Bea);
				return FEnv(Handle.get()).HasGroup("base.group_system");
			};
			CHECK(!BeaHolds()); // archived, she holds no role, as she has no rights (S14)
			AsSystem([&](FEnv& Env)
			{ Base::Write(Env["res.users"].Browse({Bea}), Env.Vals({{"active", true}})); });
			CHECK(BeaHolds());
			CHECK_EQ(Refused(Admin), FStrings{});
			// Holding a role built on Settings counts as holding it; such a role is then not deleted or built on less.
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({Bea}), Env.Vals({{"group_ids", FValue::Ids(&Settings, 1, ST_IDS_REMOVE)}}));
				Base::Write(Env["res.users"].Browse({Admin}), Env.Vals({{"group_ids", FValue::Ids({Chief})}}));
			});
			auto Handle = Host::NewEnvAs(Admin);
			FEnv Env(Handle.get());
			CHECK_ERROR(Nobody, Env.Atomic([&]
			{ Base::Unlink(Env["res.groups"].Browse({Chief})); }));
			CHECK_ERROR(Nobody, Env.Atomic([&]
			{ Base::Write(Env["res.groups"].Browse({Chief}), Env.Vals({{"implied_ids", FValue::Ids(std::vector<st_id>{})}})); }));
			CHECK_ERROR(Nobody, Env.Atomic([&]
			{ Base::Write(Env["res.users"].Browse({Admin}), Env.Vals({{"group_ids", FValue::Ids(std::vector<st_id>{})}})); }));
			Base::Write(Env["res.users"].Browse({Bea}), Env.Vals({{"group_ids", FValue::Ids(&Chief, 1, ST_IDS_ADD)}}));
			Base::Write(Env["res.users"].Browse({Admin}), Env.Vals({{"group_ids", FValue::Ids(std::vector<st_id>{})}})); // bea holds it now
		});

		Run("nobody locks everyone out: two who each take one of the last two administrators away at once leave one", [&]
		{
			if (!OnPostgres())
			{
				Skip("the memory storage has one transaction at a time");
				return;
			}
			const std::string Where = Storage("twoadmins");
			CHECK(Start(Where));
			constexpr st_id Admin = 2;
			st_id Bea = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Bea = Base::Create(Env["res.users"], Env.Vals({{"name", "Bea"}, {"login", "bea"}, {"group_ids", FValue::Ids({Env.Ref("base.group_system").Id()})}})).Id();
				Env.Commit();
			}
			// The admin archives Bea and has not yet said done when Bea archives the admin: Bea's count waits for the admin's
			// work to end, and then sees nobody else. However slow the computer, Bea never counts before (S45).
			auto First = Host::NewEnvAs(Admin);
			const FEnv AdminEnv(First.get());
			Base::Write(AdminEnv["res.users"].Browse({Bea}), AdminEnv.Vals({{"active", false}}));
			std::string Second;
			std::thread BeaWorks([&]
			{
				auto Handle = Host::NewEnvAs(Bea);
				const FEnv Env(Handle.get());
				try
				{
					Base::Write(Env["res.users"].Browse({Admin}), Env.Vals({{"active", false}}));
					Env.Commit();
				}
				catch (const FError& Error)
				{
					Second = Error.what();
					Env.Rollback();
				}
			});
			CHECK(Becomes([&]
			{ return SomeoneWaitsForALock(Where); })); // Bea is surely waiting, however slow the computer
			AdminEnv.Commit();
			BeaWorks.join();
			CHECK_EQ(Has(Second, "This would leave nobody to administer the database") ? std::string("refused") : Second, std::string("refused"));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK(Env["res.users"].Browse({Admin}).Get("active").AsBool());
		});

		Run("roles: two who each build one of two roles on the other at once make no circle, whatever they had read before (503)", [&]
		{
			if (!OnPostgres())
			{
				Skip("the memory storage has one transaction at a time");
				return;
			}
			const std::string Where = Storage("tworoles");
			CHECK(Start(Where));
			constexpr st_id Admin = 2;
			st_id Left = 0;
			st_id Right = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Left = Base::Create(Env["res.groups"], Env.Vals({{"name", "Left"}})).Id();
				Right = Base::Create(Env["res.groups"], Env.Vals({{"name", "Right"}})).Id();
				Env.Commit();
			}
			const auto BuildOn = [](const FEnv& Env, st_id Role, st_id Base)
			{ Base::Write(Env["res.groups"].Browse({Role}), Env.Vals({{"implied_ids", FValue::Ids(&Base, 1, ST_IDS_ADD)}})); };
			auto First = Host::NewEnvAs(Admin);
			const FEnv FirstEnv(First.get());
			BuildOn(FirstEnv, Left, Right); // and has not said done yet
			std::string Second;
			std::thread Other([&]
			{
				auto Handle = Host::NewEnvAs(Admin);
				const FEnv Env(Handle.get());
				try
				{
					// what it read of both before it waits is not what it decides from
					const FRecordset Both = Env.Sudo()["res.groups"].Browse({Left, Right});
					Second = Both[0].Related("implied_ids").IsEmpty() && Both[1].Related("implied_by_ids").IsEmpty() ? "" : "seen too early";
					BuildOn(Env, Right, Left);
					Env.Commit();
				}
				catch (const FError& Error)
				{
					Second += Error.what();
					Env.Rollback();
				}
			});
			CHECK(Becomes([&]
			{ return SomeoneWaitsForALock(Where); }));
			FirstEnv.Commit();
			Other.join();
			CHECK_EQ(Second, std::string("role 'Right' cannot be built on itself: 'Right' <- 'Left' <- 'Right'"));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Both = Env["res.groups"].Browse({Left, Right});
			CHECK(Both[0].Related("implied_ids").Ids() == std::vector<st_id>{Right} && Both[1].Related("implied_ids").IsEmpty());
		});

		Run("create_uid and write_uid name the user who did the work; what a caller gives for them is ignored", [&]
		{
			CHECK(Start(Storage("whodid")));
			st_id PartnerId = 0;
			st_id BeaId = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK(Env.Ref("base.USD").Get("create_uid").IsNull()); // made before there was any user
				CHECK(Env.Ref("base.user_root").Get("create_uid").IsNull());
				CHECK_EQ(Env.Ref("base.user_admin").Get("create_uid").AsInt(), int64_t{1});
				const FRecordset Ada = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}, {"create_uid", FValue::Ref(2)}, {"write_uid", FValue::Ref(2)}}));
				CHECK_EQ(Ada.Get("create_uid").AsInt(), int64_t{1}); // the system environment's user
				CHECK_EQ(Ada.Get("write_uid").AsInt(), int64_t{1});
				BeaId = Base::Create(Env["res.users"], Env.Vals({{"name", "Bea"}, {"login", "bea"}, {"group_ids", FValue::Ids({Env.Ref("base.group_partner_manager").Id()})}})).Id();
				PartnerId = Ada.Id();
				Env.Commit();
			}
			{
				auto Handle = Host::NewEnvAs(BeaId);
				const FEnv Env(Handle.get());
				const FRecordset Ada = Env["res.partner"].Browse({PartnerId});
				Base::Write(Ada, Env.Vals({{"email", "ada@example.com"}, {"write_uid", FValue::Ref(1)}, {"create_uid", FValue::Ref(BeaId)}}));
				const FRecordset Cy = Base::Create(Env["res.partner"], Env.Vals({{"name", "Cy"}, {"create_uid", FValue::Ref(1)}}));
				CHECK_EQ(Cy.Get("create_uid").AsInt(), static_cast<int64_t>(BeaId));
				Env.Commit();
			}
			{
				auto Handle = Host::NewEnv(); // read back from storage
				const FEnv Env(Handle.get());
				const FRecordset Ada = Env["res.partner"].Browse({PartnerId});
				CHECK_EQ(Ada.Get("create_uid").AsInt(), int64_t{1});
				CHECK_EQ(Ada.Get("write_uid").AsInt(), static_cast<int64_t>(BeaId));
				const FRecordset Cy = Base::Search(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Cy"}});
				CHECK_EQ(Cy.Get("create_uid").AsInt(), static_cast<int64_t>(BeaId));
				CHECK_EQ(Base::Search(Env["res.partner"], FDomain{{"create_uid.login", ST_EQ, "bea"}}).Num(), 1U);
				CHECK(Base::Unlink(Env["res.users"].Browse({BeaId}))); // the records Bea made stay, naming no one
				CHECK(Env["res.partner"].Browse({Cy.Id()}).Get("create_uid").IsNull());
				CHECK(Ada.Get("write_uid").IsNull());
				CHECK_EQ(Ada.Get("create_uid").AsInt(), int64_t{1});
			}
		});

		// Roles made for the checks below, by the system: Base (forbids create on res.partner and the
		// rule), Middle built on it, and an ir.rule to switch.
		struct FRoles
		{
			st_id Base = 0, Middle = 0, Rule = 0, PartnerModel = 0;
		};
		const auto MakeRoles = [](FEnv& Env)
		{
			FRoles Made;
			const FRecordset Groups = Env["res.groups"];
			Made.PartnerModel = Env.Ref("base.model_res_partner").Id();
			Made.Rule = Base::Create(Env["ir.rule"], Env.Vals({{"name", "Contacts of my company"}, {"model_id", FValue::Ref(Made.PartnerModel)}, {"domain_force", "[]"}})).Id();
			Made.Base = Base::Create(Groups, Env.Vals({{"name", "Base"}, {"forbid_rule_ids", FValue::Ids({Made.Rule})}})).Id();
			Base::Create(Env["ir.model.access"], Env.Vals({{"name", "no new contacts"}, {"model_id", FValue::Ref(Made.PartnerModel)}, {"group_id", FValue::Ref(Made.Base)}, {"perm_create", true}, {"mode", "forbid"}}));
			Made.Middle = Base::Create(Groups, Env.Vals({{"name", "Middle"}, {"implied_ids", FValue::Ids({Made.Base})}})).Id();
			return Made;
		};

		Run("a role is never built on itself, directly or through others", [&]
		{
			CHECK(Start(Storage("rolecycle")));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRoles Roles = MakeRoles(Env);
			const FRecordset Base = Env["res.groups"].Browse({Roles.Base});
			const FRecordset Middle = Env["res.groups"].Browse({Roles.Middle});
			CHECK_ERROR("role 'Base' cannot be built on itself: 'Base' <- 'Base'", Env.Atomic([&]
			{ Base::Write(Base, Env.Vals({{"implied_ids", FValue::Link(Base)}})); }));
			CHECK_ERROR("cannot be built on itself: 'Base' <- 'Middle' <- 'Base'", Env.Atomic([&]
			{ Base::Write(Base, Env.Vals({{"implied_ids", FValue::Link(Middle)}})); }));
			const FRecordset Top = Base::Create(Env["res.groups"], Env.Vals({{"name", "Top"}, {"implied_ids", FValue::Link(Middle)}}));
			CHECK_ERROR("cannot be built on itself: 'Base' <- 'Middle' <- 'Top' <- 'Base'", Env.Atomic([&]
			{ Base::Write(Base, Env.Vals({{"implied_ids", FValue::Link(Top)}})); }));
			// The same, written from the other side: Top would be built on Base built on Top.
			CHECK_ERROR("cannot be built on itself", Env.Atomic([&]
			{ Base::Write(Top, Env.Vals({{"implied_by_ids", FValue::Link(Base)}})); }));
			CHECK(Base.Related("implied_ids").IsEmpty()); // nothing refused was kept
			CHECK(Top.Related("implied_by_ids").IsEmpty());
			// A role may be built on several, and two roles on one: no circle there.
			Base::Write(Top, Env.Vals({{"implied_ids", FValue::Link(Base)}}));
			CHECK_EQ(Top.Related("implied_ids").Num(), 2U);
		});

		Run("a role does not both allow and remove one thing", [&]
		{
			CHECK(Start(Storage("roleboth")));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRoles Roles = MakeRoles(Env);
			const FRecordset Access = Env["ir.model.access"];
			const FRecordset Mine = Base::Create(Env["res.groups"], Env.Vals({{"name", "Mine"}}));
			const FValue Partners = FValue::Ref(Roles.PartnerModel);
			const FValue MineRef = FValue::Ref(Mine.Id());
			Base::Create(Access, Env.Vals({{"name", "read contacts"}, {"model_id", Partners}, {"group_id", MineRef}, {"perm_read", true}, {"perm_write", true}}));
			CHECK_ERROR("role 'Mine' both allows and removes write on res.partner", Env.Atomic([&]
			{ Base::Create(Access, Env.Vals({{"name", "x"}, {"model_id", Partners}, {"group_id", MineRef}, {"perm_write", true}, {"mode", "remove"}})); }));
			const FRecordset Unlinks = Base::Create(Access, Env.Vals({{"name", "no delete"}, {"model_id", Partners}, {"group_id", MineRef}, {"perm_unlink", true}, {"mode", "remove"}}));
			CHECK_ERROR("both allows and removes read on res.partner", Env.Atomic([&]
			{ Base::Write(Unlinks, Env.Vals({{"perm_read", true}})); }));
			CHECK_ERROR("both allows and removes unlink on res.partner", Env.Atomic([&]
			{ Base::Create(Access, Env.Vals({{"name", "y"}, {"model_id", Partners}, {"group_id", MineRef}, {"perm_unlink", true}})); }));
			CHECK_EQ(Base::Search(Access, FDomain{{"group_id", ST_EQ, MineRef}}).Num(), 2U);
			CHECK(!Unlinks.Get("perm_read").AsBool());
			// An archived row says nothing: the same pair is let be while one of them is off.
			Base::Write(Unlinks, Env.Vals({{"active", false}}));
			Base::Create(Access, Env.Vals({{"name", "delete after all"}, {"model_id", Partners}, {"group_id", MineRef}, {"perm_unlink", true}}));
			CHECK_ERROR("both allows and removes unlink", Env.Atomic([&]
			{ Base::Write(Unlinks, Env.Vals({{"active", true}})); }));
			// The rule switches the same way.
			Base::Write(Mine, Env.Vals({{"rule_groups", FValue::Ids({Roles.Rule})}}));
			CHECK_ERROR("both allows and removes the rule 'Contacts of my company'", Env.Atomic([&]
			{ Base::Write(Mine, Env.Vals({{"remove_rule_ids", FValue::Ids({Roles.Rule})}})); }));
			CHECK(Mine.Related("remove_rule_ids").IsEmpty());
			// A row for every user can only allow.
			CHECK_ERROR("for every user (no group) can only allow", Env.Atomic([&]
			{ Base::Create(Access, Env.Vals({{"name", "z"}, {"model_id", Partners}, {"perm_read", true}, {"mode", "forbid"}})); }));
			Base::Create(Access, Env.Vals({{"name", "everyone reads"}, {"model_id", Partners}, {"perm_read", true}}));
		});

		Run("a role cannot allow or remove what a role it is built on forbids", [&]
		{
			CHECK(Start(Storage("roleforbid")));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRoles Roles = MakeRoles(Env);
			const FRecordset Access = Env["ir.model.access"];
			const FRecordset Groups = Env["res.groups"];
			const FValue Partners = FValue::Ref(Roles.PartnerModel);
			// Two steps away from the forbid: MakePermanentName on Middle on Base.
			const FRecordset MakePermanentName = Base::Create(Groups, Env.Vals({{"name", "MakePermanentName"}, {"implied_ids", FValue::Ids({Roles.Middle})}}));
			const FValue InternRef = FValue::Ref(MakePermanentName.Id());
			for (const char* Mode : {"allow", "remove"})
			{
				CHECK_ERROR(std::string("role 'MakePermanentName' cannot ") + Mode + " create on res.partner: it is forbidden by 'Base'; a forbid cannot be undone by a role built on it",
				            Env.Atomic([&]
				{ Base::Create(Access, Env.Vals({{"name", "x"}, {"model_id", Partners}, {"group_id", InternRef}, {"perm_create", true}, {"mode", Mode}})); }));
			}
			CHECK_ERROR("cannot allow the rule 'Contacts of my company': it is forbidden by 'Base'", Env.Atomic([&]
			{ Base::Write(MakePermanentName, Env.Vals({{"rule_groups", FValue::Ids({Roles.Rule})}})); }));
			CHECK_ERROR("cannot remove the rule 'Contacts of my company'", Env.Atomic([&]
			{ Base::Write(MakePermanentName, Env.Vals({{"remove_rule_ids", FValue::Ids({Roles.Rule})}})); }));
			// Switched on from the rule's side (only the system writes rules): the same check.
			CHECK_ERROR("it is forbidden by 'Base'", Env.Atomic([&]
			{ Base::Write(Env["ir.rule"].Browse({Roles.Rule}), Env.Vals({{"groups", FValue::Link(MakePermanentName)}})); }));
			// What the base does not forbid is free: read on contacts, or create on another model.
			Base::Create(Access, Env.Vals({{"name", "read"}, {"model_id", Partners}, {"group_id", InternRef}, {"perm_read", true}}));
			const FRecordset Companies = Base::Create(Access, Env.Vals({{"name", "companies"}, {"model_id", FValue::Ref(Env.Ref("base.model_res_company").Id())}, {"group_id", InternRef}, {"perm_create", true}}));
			CHECK_ERROR("cannot allow create on res.partner", Env.Atomic([&]
			{ Base::Write(Companies, Env.Vals({{"model_id", Partners}})); }));
			CHECK_EQ(Base::Search(Access, FDomain{{"group_id", ST_EQ, InternRef}}).Num(), 2U);
			// A role that allows it already cannot then be put on the forbidding role.
			const FRecordset Free = Base::Create(Groups, Env.Vals({{"name", "Free"}}));
			Base::Create(Access, Env.Vals({{"name", "creates"}, {"model_id", Partners}, {"group_id", FValue::Ref(Free.Id())}, {"perm_create", true}}));
			CHECK_ERROR("role 'Free' cannot allow create on res.partner: it is forbidden by 'Base'", Env.Atomic([&]
			{ Base::Write(Free, Env.Vals({{"implied_ids", FValue::Ids({Roles.Middle})}})); }));
			CHECK_ERROR("role 'Free' cannot allow create", Env.Atomic([&]
			{ Base::Write(Env["res.groups"].Browse({Roles.Middle}), Env.Vals({{"implied_by_ids", FValue::Link(Free)}})); }));
			CHECK(Free.Related("implied_ids").IsEmpty());
			// Nor can a role that Free is built on: Free would then be built on the forbid too.
			const FRecordset Plain = Base::Create(Groups, Env.Vals({{"name", "Plain"}}));
			Base::Write(Free, Env.Vals({{"implied_ids", FValue::Link(Plain)}}));
			CHECK_ERROR("role 'Free' cannot allow create on res.partner: it is forbidden by 'Base'", Env.Atomic([&]
			{ Base::Write(Plain, Env.Vals({{"implied_ids", FValue::Ids({Roles.Middle})}})); }));
			CHECK_ERROR("role 'Free' cannot allow create on res.partner: it is forbidden by 'Base'", Env.Atomic([&]
			{ Base::Write(Env["res.groups"].Browse({Roles.Base}), Env.Vals({{"implied_by_ids", FValue::Link(Plain)}})); }));
			CHECK(Plain.Related("implied_ids").IsEmpty());
			// A forbid the role adds itself is let be (recorded departure): it wins over what roles built on it allow.
			Base::Create(Access, Env.Vals({{"name", "forbid on plain"}, {"model_id", Partners}, {"group_id", FValue::Ref(Plain.Id())}, {"perm_create", true}, {"mode", "forbid"}}));
		});

		Run("roles, access rows and rules an app ships are changed only by the system; its users by anyone", [&]
		{
			CHECK(Start(Storage("roleowned")));
			st_id Mine = 0;
			st_id MineRow = 0;
			st_id Rule = 0;
			st_id Bea = 0;
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				const FRoles Roles = MakeRoles(Env);
				Rule = Roles.Rule;
				Bea = Base::Create(Env["res.users"], Env.Vals({{"name", "Bea"}, {"login", "bea"}})).Id();
				Mine = Base::Create(Env["res.groups"], Env.Vals({{"name", "Mine"}, {"implied_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}})).Id();
				MineRow = Base::Create(Env["ir.model.access"], Env.Vals({{"name", "mine"}, {"model_id", FValue::Ref(Roles.PartnerModel)}, {"group_id", FValue::Ref(Mine)}, {"perm_read", true}})).Id();
				// The system may change what an app ships: that is how data files load.
				Base::Write(Env.Ref("base.group_user"), Env.Vals({{"comment", "changed by the system"}}));
				Env.Commit();
			}
			auto Handle = Host::NewEnvAs(2);
			FEnv Env(Handle.get());
			const FRecordset Users = Env.Ref("base.group_user");
			const FRecordset Row = Env.Ref("base.access_res_users_group_user");
			const FValue Partners = FValue::Ref(Env.Ref("base.model_res_partner").Id());
			CHECK_ERROR("role 'Internal User' comes with the app 'base': only who holds it can be changed", Base::Write(Users, Env.Vals({{"name", "Staff"}})));
			CHECK_ERROR("comes with the app 'base'", Base::Write(Users, Env.Vals({{"user_ids", FValue::Ids({Bea})}, {"comment", "both"}})));
			CHECK_ERROR("comes with the app 'base'", Base::Write(Users, Env.Vals({{"rule_groups", FValue::Ids({Rule})}})));
			CHECK_ERROR("comes with the app 'base'", Base::Unlink(Users));
			Base::Write(Users, Env.Vals({{"user_ids", FValue::Ids({Bea})}})); // who holds it: anyone who may write roles
			CHECK_EQ(Env["res.users"].Browse({Bea}).Related("group_ids").Ids(), (std::vector<st_id>{Users.Id()}));
			CHECK_ERROR("access row 'res_users group_user' comes with the app 'base' and cannot be changed or deleted", Base::Write(Row, Env.Vals({{"perm_write", true}})));
			CHECK_ERROR("cannot be changed or deleted", Base::Unlink(Row));
			CHECK_ERROR("role 'Internal User' comes with the app 'base'", Base::Create(Env["ir.model.access"], Env.Vals({{"name", "x"}, {"model_id", Partners}, {"group_id", FValue::Ref(Users.Id())}, {"perm_read", true}})));
			// A role an administrator made is theirs to change, but not into a way round the rule above.
			const FRecordset MyRole = Env["res.groups"].Browse({Mine});
			const FRecordset MyRow = Env["ir.model.access"].Browse({MineRow});
			Base::Write(MyRole, Env.Vals({{"name", "Mine, renamed"}, {"rule_groups", FValue::Ids({Rule})}}));
			Base::Write(MyRow, Env.Vals({{"perm_write", true}}));
			CHECK_ERROR("role 'Internal User' comes with the app 'base'", Base::Write(MyRow, Env.Vals({{"group_id", FValue::Ref(Users.Id())}})));
			CHECK_EQ(MyRow.Get("group_id").AsInt(), static_cast<int64_t>(Mine));
			CHECK(Base::Unlink(MyRow));
			// Record rules come from the apps' code: no one but the system writes them, the condition least of all.
			const FRecordset TheRule = Env["ir.rule"].Browse({Rule});
			CHECK_ERROR("record rules are declared by apps", Base::Write(TheRule, Env.Vals({{"domain_force", "[(1, '=', 1)]"}})));
			CHECK_ERROR("record rules are declared by apps", Base::Write(TheRule, Env.Vals({{"groups", FValue::Link(MyRole)}})));
			CHECK_ERROR("record rules are declared by apps", Base::Unlink(TheRule));
			CHECK_ERROR("record rules are declared by apps", Base::Create(Env["ir.rule"], Env.Vals({{"name", "mine"}, {"model_id", Partners}})));
			CHECK_EQ(std::string(TheRule.Get("domain_force").AsStr()), std::string("[]"));
			CHECK(Base::Unlink(MyRole));
		});

		Run("what an app's role is built on cannot be changed from the other side of the link", [&]
		{
			CHECK(Start(Storage("roleother")));
			st_id Under = 0;
			{
				auto Handle = Host::NewEnv(); // the system may: an app's data file can put its role on another
				const FEnv Env(Handle.get());
				Under = Base::Create(Env["res.groups"], Env.Vals({{"name", "Under"}, {"implied_by_ids", FValue::Link(Env.Ref("base.group_system"))}})).Id();
				Env.Commit();
			}
			auto Handle = Host::NewEnvAs(2);
			FEnv Env(Handle.get());
			const FRecordset Users = Env.Ref("base.group_user");
			const FRecordset Managers = Env.Ref("base.group_erp_manager");
			const FRecordset System = Env.Ref("base.group_system");
			const FRecordset Mine = Base::Create(Env["res.groups"], Env.Vals({{"name", "Mine"}}));
			Base::Create(Env["ir.model.access"], Env.Vals({{"name", "mine"}, {"model_id", FValue::Ref(Env.Ref("base.model_ir_rule").Id())}, {"group_id", FValue::Ref(Mine.Id())}, {"perm_write", true}}));
			const std::string Refused = "comes with the app 'base': only the app says which roles it is built on";
			// Internal User put on a role of one's own, by writing, creating or copying.
			CHECK_ERROR("role 'Internal User' " + Refused, Base::Write(Mine, Env.Vals({{"implied_by_ids", FValue::Link(Users)}})));
			CHECK_ERROR("role 'Access Rights' " + Refused, Base::Create(Env["res.groups"], Env.Vals({{"name", "Planted"}, {"implied_by_ids", FValue::Link(Managers)}})));
			CHECK_ERROR("role 'Contact Creation' " + Refused, Base::Copy(Users, Env.Vals())); // the copy would be under Contact Creation, as Internal User is
			CHECK_ERROR("role 'Settings' " + Refused, Base::Write(Mine, Env.Vals({{"implied_by_ids", FCommand::List({FCommand::Link(System.Id())})}})));
			CHECK_ERROR("role 'Settings' " + Refused, Base::Write(Env["res.groups"].Browse({Under}), Env.Vals({{"implied_by_ids", FValue::Ids({})}}))); // taken from under it
			CHECK_ERROR("role 'Settings' " + Refused, Base::Unlink(Env["res.groups"].Browse({Under})));
			CHECK_ERROR("role 'Internal User' comes with the app 'base': only who holds it can be changed", Base::Write(Mine, Env.Vals({{"implied_by_ids", FCommand::List({FCommand::Update(Users.Id(), Env.Vals({{"name", "Staff"}}))})}})));
			// Nothing refused was kept.
			CHECK(Users.Related("implied_ids").IsEmpty());
			CHECK_EQ(Managers.Related("implied_ids").Ids(), (std::vector<st_id>{Users.Id(), Env.Ref("base.group_partner_manager").Id()}));
			CHECK_EQ(System.Related("implied_ids").Ids(), (std::vector<st_id>{Managers.Id(), Env.Ref("base.group_allow_import").Id(), Under}));
			CHECK(Base::Search(Env["res.groups"], FDomain{{"name", ST_EQ, "Planted"}}).IsEmpty());
			CHECK_EQ(Base::Search(Env["res.groups"], FDomain{{"name", ST_EQ, "Internal User"}}).Num(), 1U);
			CHECK(Mine.Related("implied_by_ids").IsEmpty());
			// Between one's own roles, both sides are free; a role built on an app's role is how to change it.
			const FRecordset Other = Base::Create(Env["res.groups"], Env.Vals({{"name", "Other"}, {"implied_ids", FValue::Link(Users)}}));
			Base::Write(Mine, Env.Vals({{"implied_by_ids", FValue::Link(Other)}}));
			CHECK_EQ(Other.Related("implied_ids").Num(), 2U);
			CHECK(Base::Unlink(Other)); // a role built on an app's role goes freely
		});

		Run("the system user is never deleted or made active, and only the system changes it", [&]
		{
			CHECK(Start(Storage("rootuser")));
			st_id Bea = 0;
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				const FRecordset Root = Env.Ref("base.user_root");
				CHECK_ERROR("the system user (base.user_root) cannot be deleted", Base::Unlink(Root)); // not even by the system (Odoo)
				CHECK_ERROR("it stays archived", Base::Write(Root, Env.Vals({{"active", true}})));
				Bea = Base::Create(Env["res.users"], Env.Vals({{"name", "Bea"}, {"login", "bea"}})).Id();
				Env.Commit();
			}
			{
				auto Handle = Host::NewEnvAs(2);
				FEnv Env(Handle.get());
				const FRecordset Root = Env["res.users"].Browse({1});
				CHECK_ERROR("the system user (base.user_root) is changed by the system only", Base::Write(Root, Env.Vals({{"login", "root2"}})));
				CHECK_ERROR("is changed by the system only", Base::Write(Root, Env.Vals({{"active", true}})));
				CHECK_ERROR("is changed by the system only", Base::Write(Env.Ref("base.partner_root"), Env.Vals({{"user_ids", FCommand::List({FCommand::Update(1, Env.Vals({{"login", "root2"}}))})}})));
				CHECK_ERROR("cannot be deleted", Base::Unlink(Root | Env["res.users"].Browse({Bea})));
				CHECK_EQ(std::string(Root.Get("login").AsStr()), std::string("__system__"));
				CHECK(!Root.Get("active").AsBool());
				CHECK(Base::Unlink(Env["res.users"].Browse({Bea}))); // other users go as before
				Env.Commit();
			}
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(Base::Create(Env["res.partner"], Env.Vals({{"name", "Ada"}})).Get("create_uid").AsInt(), int64_t{1});         // a user who is there
			CHECK_EQ(Base::Search(Env["res.users"], FDomain{}.WithArchived().OrderBy("id")).Ids(), (std::vector<st_id>{1, 2, 3})); // the public user stays too
		});

		Run("an app's external ids are written by the app only, so its roles and rows stay its own", [&]
		{
			CHECK(Start(Storage("appids")));
			auto Handle = Host::NewEnvAs(2);
			FEnv Env(Handle.get());
			const FRecordset Ids = Env["ir.model.data"];
			const FRecordset Users = Env.Ref("base.group_user");
			const auto IdOf = [&](const char* Name)
			{ return Base::Search(Ids, FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "base"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}); };
			const std::string Refused = "outside the system, external ids go in a module starting with '__'";
			CHECK_ERROR(Refused, Base::Unlink(IdOf("user_root")));
			CHECK_ERROR(Refused, Base::Write(IdOf("group_user"), Env.Vals({{"module", "__custom__"}})));
			CHECK_ERROR(Refused, Base::Write(IdOf("access_res_users_group_user"), Env.Vals({{"res_id", int64_t{999}}})));
			CHECK_ERROR(Refused, Base::Create(Ids, Env.Vals({{"module", "base"}, {"name", "planted"}, {"model", "res.users"}, {"res_id", int64_t{2}}})));
			// So base's role and access row are still base's.
			CHECK_ERROR("role 'Internal User' comes with the app 'base'", Base::Write(Users, Env.Vals({{"name", "Staff"}})));
			CHECK_ERROR("comes with the app 'base' and cannot be changed or deleted", Base::Write(Env.Ref("base.access_res_users_group_user"), Env.Vals({{"perm_write", true}})));
			// An id in a module starting with "__" is anyone's, but it cannot be turned into an app's.
			const FRecordset Mine = Base::Create(Env["res.groups"], Env.Vals({{"name", "Mine"}}));
			const FRecordset Exported = Base::Create(Ids, Env.Vals({{"module", "__export__"}, {"name", "mine"}, {"model", "res.groups"}, {"res_id", Mine.Id()}}));
			Base::Write(Exported, Env.Vals({{"name", "my_role"}}));
			CHECK_ERROR(Refused, Base::Write(Exported, Env.Vals({{"module", "base"}})));
			Base::Write(Mine, Env.Vals({{"name", "Mine, renamed"}}));
			CHECK(Base::Unlink(Exported));
		});

		Run("outside the system no external id is made under a name an app has or may have later", [&]
		{
			CHECK(Start(Storage("appidslater")));
			std::string ErrorText;
			CHECK(!Host::RegisterStatic(&AppTunder, ErrorText)); // so no app can own the ids made outside apps
			CHECK(Has(ErrorText, "app names starting with '__' are kept for external ids made outside apps"));
			st_id Victim = 0;
			{
				auto Handle = Host::NewEnvAs(2);
				FEnv Env(Handle.get());
				const FRecordset Ids = Env["ir.model.data"];
				Victim = Base::Create(Env["res.groups"], Env.Vals({{"name", "Victim"}})).Id();
				const std::string Refused = "outside the system, external ids go in a module starting with '__'";
				const auto Plant = [&](const char* Module)
				{ Base::Create(Ids, Env.Vals({{"module", Module}, {"name", "planted"}, {"model", "res.groups"}, {"res_id", static_cast<int64_t>(Victim)}})); };
				CHECK_ERROR(Refused, Plant("ta1"));   // mounted, not installed: installing it would load its files onto the record, and an upgrade delete it
				CHECK_ERROR(Refused, Plant("later")); // no such app yet: one mounted later under that name would do the same
				const FRecordset Mine = Base::Create(Ids, Env.Vals({{"module", "__import__"}, {"name", "victim"}, {"model", "res.groups"}, {"res_id", static_cast<int64_t>(Victim)}}));
				CHECK_ERROR(Refused, Base::Write(Mine, Env.Vals({{"module", "ta1"}})));
				CHECK_EQ(Base::Search(Ids, FDomain{{"model", ST_EQ, "res.groups"}, {"res_id", ST_EQ, static_cast<int64_t>(Victim)}}).Ids(), (std::vector<st_id>{Mine.Id()}));
				Env.Commit();
			}
			// What the guard keeps from happening: ta1 installed and upgraded leaves the role alone.
			CHECK(Install({"ta1"}));
			CHECK(Host::Upgrade({"ta1"}, ErrorText));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(std::string(Env["res.groups"].Browse({Victim}).Get("name").AsStr()), std::string("Victim"));
		});

		Run("what the context gives as a default passes the same checks as a value given", [&]
		{
			CHECK(Start(Storage("ctxdefaults")));
			auto Handle = Host::NewEnvAs(2);
			FEnv Env(Handle.get());
			// A password: kept as its hash.
			FRecordset Dee;
			{
				const FContextScope Scope = Env.WithContext({{"default_password", "plain-secret"}});
				Dee = Base::Create(Env["res.users"], Env.Vals({{"name", "Dee"}, {"login", "dee"}}));
				CHECK_EQ(std::string(Base::DefaultGet(Env["res.users"]).Get("password").AsStr()), std::string("plain-secret")); // a form's default is what was given (Odoo)
			}
			const FVals Given = Env.Vals({{"name", "Kim"}, {"login", "kim"}});
			Base::Create(Env["res.users"], Given);
			CHECK(!Given.Has("password")); // without a default, the values given are left as they were: written again they take no password away
			const std::string Kept(Dee.Get("password").AsStr());
			bool bReplace = false;
			CHECK(Kept.rfind("$argon2id$", 0) == 0 && Core::Crypto::CheckPassword("plain-secret", Kept, bReplace));
			// An access row: not on a role an app ships.
			const FRecordset Users = Env.Ref("base.group_user");
			const FRecordset Access = Env["ir.model.access"];
			const FDomain OnUsers{{.Field = "group_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Users.Id())}};
			const uint32_t Had = Base::Search(Access, OnUsers).Num();
			{
				const FContextScope Scope = Env.WithContext({{"default_group_id", Users.Id()}});
				CHECK_ERROR("role 'Internal User' comes with the app 'base'",
				            Base::Create(Access, Env.Vals({{"name", "planted"}, {"model_id", FValue::Ref(Env.Ref("base.model_res_users").Id())}, {"perm_write", true}, {"perm_create", true}})));
			}
			CHECK_EQ(Base::Search(Access, OnUsers).Num(), Had);
			// An external id: not in an app's module.
			const FRecordset Victim = Base::Create(Env["res.groups"], Env.Vals({{"name", "Victim"}}));
			{
				const FContextScope Scope = Env.WithContext({{"default_module", "base"}});
				CHECK_ERROR("outside the system, external ids go in a module starting with '__'",
				            Base::Create(Env["ir.model.data"], Env.Vals({{"name", "planted_victim"}, {"model", "res.groups"}, {"res_id", Victim.Id()}})));
			}
			CHECK(Base::Search(Env["ir.model.data"], FDomain{{"name", ST_EQ, "planted_victim"}}).IsEmpty());
		});

		Run("the rows Strata keeps of models and apps are changed by the system only", [&]
		{
			CHECK(Start(Storage("keptrows")));
			auto Handle = Host::NewEnvAs(2);
			FEnv Env(Handle.get());
			const FRecordset Models = Env.Ref("base.model_ir_model");
			const FRecordset Keys = Env.Ref("base.model_res_users_apikeys");
			const std::string Refused = "is kept by Strata";
			// Renaming models would move base's access rows (which point at a model by id) onto API keys.
			CHECK_ERROR(Refused, Base::Write(Models, Env.Vals({{"model", "tmp.swap"}})));
			CHECK_ERROR(Refused, Base::Write(Keys, Env.Vals({{"model", "ir.model"}})));
			CHECK_ERROR(Refused, Base::Unlink(Keys));
			CHECK_ERROR(Refused, Base::Create(Env["ir.model"], Env.Vals({{"model", "x.made"}, {"name", "Made"}})));
			const FRecordset Row = Env.Ref("base.access_ir_model_group_erp_manager");
			CHECK_EQ(std::string(Env["ir.model"].Browse({Row.Get("model_id").AsInt()}).Get("model").AsStr()), std::string("ir.model"));
			CHECK_EQ(std::string(Keys.Get("model").AsStr()), std::string("res.users.apikeys"));
			// The apps' rows say which are installed, and at which version.
			const FRecordset Apps = Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "base"}});
			CHECK_EQ(Apps.Num(), 1U);
			CHECK_ERROR(Refused, Base::Write(Apps, Env.Vals({{"latest_version", "0.1"}})));
			CHECK_ERROR(Refused, Base::Unlink(Apps));
			CHECK_ERROR(Refused, Base::Create(Env["ir.module.module"], Env.Vals({{"name", "later"}, {"state", "installed"}})));
		});

		Run("the system user's contact and roles are changed by the system only", [&]
		{
			CHECK(Start(Storage("rootsides")));
			st_id Held = 0;
			{ // the system may give the system user a role
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Held = Base::Create(Env["res.groups"], Env.Vals({{"name", "Held"}, {"user_ids", FValue::Ids({1})}})).Id();
				Env.Commit();
			}
			auto Handle = Host::NewEnvAs(2);
			FEnv Env(Handle.get());
			const FRecordset Root = Env["res.users"].Browse({1});
			const FRecordset Contact = Env.Ref("base.partner_root");
			const FRecordset HeldRole = Env["res.groups"].Browse({Held});
			const std::string Refused = "the system user (base.user_root) is changed by the system only";
			// Its name, email and the rest are on its contact.
			CHECK_ERROR(Refused, Base::Write(Contact, Env.Vals({{"name", "Mallory"}, {"email", "mallory@example.com"}, {"active", true}})));
			CHECK_ERROR(Refused, Base::Create(Env["res.users"], Env.Vals({{"login", "mal"}, {"partner_id", FValue::Ref(Contact.Id())}, {"name", "Mallory"}})));
			// Its roles, from the roles' side of the link.
			const FRecordset Mine = Base::Create(Env["res.groups"], Env.Vals({{"name", "MineForRoot"}}));
			CHECK_ERROR(Refused, Base::Write(Mine, Env.Vals({{"user_ids", FValue::Link(Root)}})));
			CHECK_ERROR(Refused, Base::Write(Env.Ref("base.group_user"), Env.Vals({{"user_ids", FValue::Link(Root)}})));
			CHECK_ERROR(Refused, Base::Create(Env["res.groups"], Env.Vals({{"name", "Planted"}, {"user_ids", FValue::Ids({1})}})));
			CHECK_ERROR(Refused, Base::Write(HeldRole, Env.Vals({{"user_ids", FValue::Unlink(Root)}})));
			// They are archived, so a list shows nobody: a new list, a copy and a screen leave them where they are.
			CHECK(HeldRole.Related("user_ids").IsEmpty() && Base::Write(HeldRole, Env.Vals({{"user_ids", FValue::Ids({})}})));
			CHECK(Base::Unlink(Base::Copy(HeldRole, Env.Vals({{"name", "Not held"}}))));
			CHECK_ERROR(Refused, Base::Unlink(HeldRole));
			// Nothing refused was kept.
			CHECK_EQ(Root.Related("group_ids").Ids(), (std::vector<st_id>{Held}));
			CHECK_EQ(std::string(Contact.Get("name").AsStr()), std::string("System"));
			CHECK(!Contact.Get("active").AsBool() && Contact.Get("email").IsNull());
			CHECK(Base::Search(Env["res.users"], FDomain{{"login", ST_EQ, "mal"}}).IsEmpty());
			CHECK(Base::Search(Env["res.groups"], FDomain{{"name", ST_EQ, "Planted"}}).IsEmpty());
			// Who else holds a role stays anyone's business who may write roles.
			const FRecordset Bea = Base::Create(Env["res.users"], Env.Vals({{"name", "Bea"}, {"login", "bea"}}));
			Base::Write(HeldRole, Env.Vals({{"user_ids", FValue::Link(Bea)}}));
			CHECK_EQ(HeldRole.Related("user_ids").Ids(), Bea.Ids());
			{
				const FContextScope Everyone = Env.WithContext({{"active_test", false}});
				CHECK_EQ(Sorted(HeldRole.Related("user_ids").Ids()), (std::vector<st_id>{1, Bea.Id()}));
			}
			Base::Write(Mine, Env.Vals({{"user_ids", FValue::Link(Bea)}}));
			Base::Write(Env.Ref("base.partner_admin"), Env.Vals({{"email", "admin@example.com"}}));
			CHECK(Base::Unlink(Mine));
		});
	}

	void PublicUserTests()
	{
		Run("base does not make its users again when the system user's external id is gone", [&]
		{
			CHECK(Start(Storage("rootid")));
			{ // only the system can remove it; base then still sees its users in res_users
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK(Base::Unlink(Base::Search(Env["ir.model.data"], FDomain{{"module", ST_EQ, "base"}, {"name", ST_EQ, "user_root"}})));
				Env.Commit();
			}
			std::string ErrorText;
			CHECK(Host::Upgrade({"base"}, ErrorText));
			CHECK_EQ(ErrorText, std::string());
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(Base::Search(Env["res.users"], FDomain{}.WithArchived().OrderBy("id")).Ids(), (std::vector<st_id>{1, 2, 3})); // the system, admin and the public user
			CHECK_EQ(std::string(Env.Ref("base.group_user").Get("name").AsStr()), std::string("Internal User"));
		});

		Run("a database that has users but not the system user stays shut", [&]
		{
			const std::string Where = Program().Postgres.empty() ? std::string("memory:rootgone") : FreshSchema("rootgone");
			CHECK(Start(Where));
			std::string ErrorText;
			CHECK(Host::Close(ErrorText));
			Core::MakeStore(Where)->Remove("res_users", {1});
			CHECK(!Host::Open(Where, ErrorText));
			CHECK(Has(ErrorText, "the database has users but not the system user"));
		});

		Run("the public user: a database whose first company is put away starts when the public user is to be made or found again", [&]
		{
			for (const bool bRowGone : {true, false})
			{
				const std::string Where = Program().Postgres.empty() ? std::string(bRowGone ? "memory:firstawaymade" : "memory:firstawayfound") : FreshSchema(bRowGone ? "firstawaymade" : "firstawayfound");
				CHECK(Start(Where));
				st_id Public = 0;
				{
					auto Handle = Host::NewEnv();
					const FEnv Env(Handle.get());
					Public = Env.Ref("base.user_public").Id();
				}
				const st_id First = ArchiveFirstCompany();
				std::string Why;
				CHECK(Host::Close(Why));
				{
					const auto Store = Core::MakeStore(Where);
					RemoveExternalIds(*Store, {"user_public"});
					if (bRowGone)
					{
						Store->Remove("res_users", {Public});
					}
				}
				CHECK(Host::Open(Where, Why));
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FContextScope Archived = Env.WithContext({{"active_test", false}});
				const FRecordset Made = Env.Ref("base.user_public").Exists();
				CHECK(Made.Num() == 1 && (Made.Id() == Public) != bRowGone && Made.Related("company_id").Id() == First && Made.Related("company_ids").Contains(First));
			}
		});
		Run("a company is made, and an archived user stays in a company put away, once the first company is put away", [&]
		{
			CHECK(Start(Storage("firstaway")));
			st_id Quinn = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Quinn = Base::Create(Env["res.users"], Env.Vals({{"name", "Quinn"}, {"login", "quinn"}})).Id();
				Base::Write(Env["res.users"].Browse({Quinn}), Env.Vals({{"active", false}}));
				Env.Commit();
			}
			const st_id First = ArchiveFirstCompany();
			const Host::FEnvPtr AdminHandle = Host::NewEnvAs(2);
			FEnv Admin(AdminHandle.get());
			const std::string NotYourCompanyMessage = "the user's own company must be one of the companies they work in";
			CHECK_ERROR(NotYourCompanyMessage, Base::Write(Admin["res.users"].Browse({Quinn}), Admin.Vals({{"active", true}}))); // brought back: checked again
			CHECK_EQ(Base::Create(Admin["res.company"], Admin.Vals({{"name", "Later"}, {"currency_id", FValue::Ref(Admin.Ref("base.USD").Id())}})).Num(), 1U);
			CHECK_ERROR(NotYourCompanyMessage, Base::Write(Admin["res.users"].Browse({2}), Admin.Vals({{"company_ids", FValue::Link(Admin["res.company"].Browse({First}))}, {"company_id", FValue::Ref(First)}}))); // an active user: never one put away
		});
		Run("the public user: a person who has the login '__public__' is not taken for it; the start stops and names them", [&]
		{
			const std::string Where = Program().Postgres.empty() ? std::string("memory:publicperson") : FreshSchema("publicperson");
			CHECK(Start(Where));
			st_id Pat = 0;
			{
				const Host::FEnvPtr AdminHandle = Host::NewEnvAs(2); // a person made by an administrator
				const FEnv Admin(AdminHandle.get());
				Pat = Base::Create(Admin["res.users"], Admin.Vals({{"name", "Pat"}, {"login", "pat"}})).Id();
				Admin.Commit();
			}
			{ // given the login on a build before logins that begin with '__' were the system's: here only the system can
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Base::Write(Env.Ref("base.user_public"), Env.Vals({{"login", "__public_was__"}}));
				Base::Write(Env["res.users"].Browse({Pat}), Env.Vals({{"login", "__public__"}}));
				Env.Commit();
			}
			std::string Why;
			CHECK(Host::Close(Why));
			RemoveExternalIds(*Core::MakeStore(Where), {"user_public"});
			CHECK(!Host::Open(Where, Why));
			CHECK(Has(Why, "the user 'Pat' (id " + std::to_string(Pat) + ") has the login '__public__'") && Has(Why, "give that user another login"));
		});
		Run("an upgrade from base 1.1, which had no public user, makes it and its role, and gives that role to nobody else", [&]
		{
			const std::string Where = Program().Postgres.empty() ? std::string("memory:frombase11") : FreshSchema("frombase11");
			CHECK(Start(Where));
			st_id Public = 0;
			st_id Contact = 0;
			st_id Role = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Public = Env.Ref("base.user_public").Id();
				Contact = Env.Ref("base.partner_public").Id();
				Role = Env.Ref("base.group_public").Id();
			}
			std::string Why;
			CHECK(Host::Close(Why));
			{ // as base 1.1 left a database
				const auto Store = Core::MakeStore(Where);
				const std::vector<st_id> Its{Public};
				Store->RelRemove({.Table = "res_groups_users_rel", .HolderColumn = "gid", .LinkedColumn = "uid"}, {Role}, &Its);
				Store->Remove("res_users", {Public});
				Store->Remove("res_partner", {Contact});
				Store->Remove("res_groups", {Role});
				RemoveExternalIds(*Store, {"user_public", "partner_public", "group_public"});
				const std::vector<Core::FStoreTerm> IsBase{{.Column = "name", .OperatorCode = ST_EQ, .Value = Core::FVal::OfStr("base")}};
				Store->Update("ir_module_module", Store->Search("ir_module_module", IsBase, {}), Core::FRow{{"latest_version", Core::FVal::OfStr("1.1")}});
			}
			CHECK(Host::Open(Where, Why));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Strangers = Env.Ref("base.group_public").Exists();
			CHECK(Strangers.Num() == 1 && Strangers.Id() != Role);
			CHECK(Env.Ref("base.user_public").Related("group_ids").Ids() == std::vector<st_id>{Strangers.Id()});
			CHECK(!Env.Ref("base.user_admin").Related("group_ids").Contains(Strangers.Id())); // nor the administrator
		});
		Run("the public user: a role, a limit or a password it was given past the checks is taken away at the next start, and said once", [&]
		{
			const std::string Where = Program().Postgres.empty() ? std::string("memory:publicheld") : FreshSchema("publicheld");
			CHECK(Start(Where));
			st_id Public = 0;
			st_id Settings = 0;
			st_id Shipped = 0;
			{ // the system passes every check: a limit line and a password of an earlier run
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Public = Env.Ref("base.user_public").Id();
				Settings = Env.Ref("base.group_system").Id();
				Shipped = Env.Ref("base.group_public").Id();
				Base::Create(Env["res.groups.limit"], Env.Vals({{"user_id", FValue::Ref(Public)}, {"group_id", FValue::Ref(Shipped)}, {"company_ids", FValue::Ids({Env.Ref("base.main_company").Id()})}}));
				Base::Write(Env.Ref("base.user_public"), Env.Vals({{"password", "known to somebody"}, {"must_change_password", true}}));
				Env.Commit();
			}
			std::string ErrorText;
			CHECK(Host::Close(ErrorText));
			{ // and a role in place of its own, as SQL writes it
				const auto Store = Core::MakeStore(Where);
				const std::vector<st_id> Its{Public};
				Store->RelRemove({.Table = "res_groups_users_rel", .HolderColumn = "gid", .LinkedColumn = "uid"}, {Shipped}, &Its);
				Store->RelAdd({.Table = "res_groups_users_rel", .HolderColumn = "gid", .LinkedColumn = "uid"}, Settings, {Public});
			}
			const auto Told = [&]
			{
				std::string Out;
				{
					auto Handle = Host::NewEnv();
					const FEnv Env(Handle.get());
					const FRecordset User = Env["res.users"].Browse({Public});
					CHECK(User.Related("group_ids").Ids() == std::vector<st_id>{Shipped} && User.Related("role_limit_ids").IsEmpty() && User.Get("password").AsStr().empty() && !User.Get("must_change_password").AsBool());
					for (const FRecordset&& Notice : Base::Search(Env["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "base.user_public"}}))
					{
						Out += std::string(Notice.Get("name").AsStr()) + " (" + std::to_string(Notice.Get("times").AsInt()) + ")\n";
					}
				}
				return Out;
			};
			CHECK(Host::Open(Where, ErrorText));
			const std::string Once = Told();
			CHECK(Has(Once, "Settings'") && Has(Once, "Public' to some companies") && Has(Once, "the role 'Public' given back") && Has(Once, "a password") && Has(Once, "the demand for a new password") && Has(Once, "(1)\n"));
			CHECK(Host::Close(ErrorText) && Host::Open(Where, ErrorText));
			CHECK_EQ(Told(), Once); // all is as shipped: nothing more is said
		});

		Run("the public user: what an app gives it is taken away after its data files and every hook, at install, upgrade and uninstall", [&]
		{
			const std::string Where = Program().Postgres.empty() ? std::string("memory:publicgift") : FreshSchema("publicgift");
			CHECK(Start(Where));
			std::string Why;
			const auto Seen = [&] { // the roles it holds itself, and what the notice says
				std::string Out;
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Env.Ref("base.user_public").Related("group_ids").Ids(), (std::vector<st_id>{Env.Ref("base.group_public").Id()}));
				for (const FRecordset&& Notice : Base::Search(Env["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "base.user_public"}}))
				{
					Out += std::string(Notice.Get("name").AsStr()) + "\n";
				}
				return Out;
			};
			CHECK(Install({"tpublicgift"}, &Why));
			const std::string Installed = Seen();
			CHECK(Has(Installed, "'Given by a file' taken away") && Has(Installed, "'Given by a hook' taken away") && Has(Installed, "'Beneath the public' taken away"));
			CHECK(Has(Installed, "The role 'Public' is built on 'Beneath the public': left as it is"));
			CHECK(Host::Upgrade({"tpublicgift"}, Why));
			CHECK(Has(Seen(), "'Given by a file' taken away"));
			CHECK(Host::Close(Why) && Host::Open(Where, Why));
			CHECK(Has(Seen(), "built on 'Beneath the public'"));
			CHECK(Host::Uninstall("tpublicgift", Why));
			CHECK(Has(Seen(), "Internal User' taken away"));
		});

		Run("a company needs a contact with a name, and the contact keeps it", [&]
		{
			CHECK(Start(Storage("nameless")));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FValue Currency = FValue::Ref(Env.Ref("base.USD").Id());
			const FRecordset Nameless = Base::Create(Env["res.partner"], Env.Vals({{"type", "invoice"}}));
			const FRecordset Named = Base::Create(Env["res.partner"], Env.Vals({{"name", "Northwind"}}));
			CHECK_ERROR("is required on", Env.Atomic([&]
			{
				std::ignore = Base::Create(Env["res.company"], Env.Vals({{"partner_id", FValue::Ref(Nameless.Id())}, {"currency_id", Currency}})).Get("name");
			}));
			const FRecordset Company = Base::Create(Env["res.company"], Env.Vals({{"partner_id", FValue::Ref(Named.Id())}, {"currency_id", Currency}}));
			CHECK_EQ(std::string(Company.Get("name").AsStr()), std::string("Northwind"));
			CHECK_ERROR("is required on", Env.Atomic([&]
			{
				Base::Write(Named, Env.Vals({{"type", "invoice"}, {"name", FValue()}}));
				std::ignore = Company.Get("name");
			}));
		});

		Run("what a role says is checked whole, also what whoever saves it may not see", [&]
		{
			CHECK(Start(Storage("rolehidden")));
			st_id Manager = 0;
			st_id Narrow = 0;
			{
				auto Handle = Host::NewEnv();
				FEnv Env(Handle.get());
				const FRecordset Access = Env["ir.model.access"];
				const auto ModelRef = [&](const char* Name)
				{ return FValue::Ref(Env.Ref(Name).Id()); };
				const FRecordset Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "Sees no models"}, {"implied_ids", FValue::Ids({Env.Ref("base.group_system").Id()})}}));
				Base::Create(Access, Env.Vals({{"name", "no models"}, {"model_id", ModelRef("base.model_ir_model")}, {"group_id", FValue::Ref(Role.Id())}, {"perm_read", true}, {"mode", "forbid"}}));
				Narrow = Base::Create(Env["res.groups"], Env.Vals({{"name", "Narrow"}})).Id();
				Base::Create(Access, Env.Vals({{"name", "no contacts"}, {"model_id", ModelRef("base.model_res_partner")}, {"group_id", FValue::Ref(Narrow)}, {"perm_create", true}, {"mode", "remove"}}));
				Manager = Base::Create(Env["res.users"], Env.Vals({{"name", "Mia"}, {"login", "mia"}, {"group_ids", FValue::Ids({Role.Id()})}})).Id();
				Env.Commit();
			}
			auto Handle = Host::NewEnvAs(Manager);
			FEnv Env(Handle.get());
			const st_id Partners = Env.Sudo().Ref("base.model_res_partner").Id();
			CHECK_ERROR("role 'Narrow' both allows and removes create on res.partner", Env.Atomic([&]
			{ Base::Create(Env["ir.model.access"], Env.Vals({{"name", "contacts"}, {"model_id", FValue::Ref(Partners)}, {"group_id", FValue::Ref(Narrow)}, {"perm_create", true}})); }));
		});

		Run("a password written to several users is hashed for each of them", [&]
		{
			CHECK(Start(Storage("pwsalt")));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Ann = Base::Create(Env["res.users"], Env.Vals({{"name", "Ann"}, {"login", "ann"}}));
			const FRecordset Bob = Base::Create(Env["res.users"], Env.Vals({{"name", "Bob"}, {"login", "bob"}, {"password", "one secret"}}));
			const FRecordset Cy = Base::Create(Env["res.users"], Env.Vals({{"name", "Cy"}, {"login", "cy"}, {"password", "one secret"}}));
			CHECK(Bob.Get("password").AsStr() != Cy.Get("password").AsStr()); // two creates, two salts
			CHECK(Base::Write(Ann | Bob | Cy, Env.Vals({{"password", "same secret"}, {"must_change_password", true}})));
			bool bReplace = false;
			std::set<std::string> Kept;
			for (const FRecordset& User : {Ann, Bob, Cy})
			{
				const std::string Text(User.Get("password").AsStr());
				CHECK(Text.rfind("$argon2id$", 0) == 0 && Core::Crypto::CheckPassword("same secret", Text, bReplace));
				CHECK(User.Get("must_change_password").AsBool()); // the other values are written to each too
				Kept.insert(Text);
			}
			CHECK_EQ(Kept.size(), size_t{3}); // three salts: a shared password does not show
			Base::Write(Ann | Bob, Env.Vals({{"password", ""}}));
			CHECK(Ann.Get("password").IsNull() && Bob.Get("password").IsNull());
		});
	}

	void AccessUserTestsEach()
	{
		UserTests();
		PublicUserTests();
	}
} // namespace

extern const FArea AccessUserTests;
constinit const FArea AccessUserTests("users", {&AppTnewrole, &AppTpublicGift}, AccessUserTestsEach);
