// The public user (base.user_public) as a start of the server finds it (src/mounting/FirstInstall.cpp): whom it is not taken for,
// what is made of it again, what of it is left alone, and what two servers that start at the same moment do.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "basics/Values.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresQuery.h"
#include "storage/Store.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <libpq-fe.h>
#include <memory>
#include <string>

using namespace Strata;

// An app whose data file names the public user, and builds the Public role on another without giving that one to anybody.
STRATA_DATA_APP(AppTstranger, "tstranger", "1.0", "")
{
	App.Data("security/stranger.xml", R"(<odoo>
    <record id="role_beneath" model="res.groups"><field name="name">Beneath strangers</field></record>
    <record id="base.group_public" model="res.groups"><field name="implied_ids" eval="[Command.link(ref('role_beneath'))]"/></record>
    <record id="search" model="ir.filters"><field name="name">Strangers' search</field><field name="model_id">res.partner</field><field name="user_id" ref="base.user_public"/></record>
</odoo>)");
}

namespace
{
	// A database of its own that can be closed and opened again, with these apps.
	std::string StartKept(const char* Name, const FStrings& Apps = {})
	{
		const std::string Where = Program().Postgres.empty() ? "memory:" + std::string(Name) : FreshSchema(Name);
		CHECK(Start(Where) && Install(Apps));
		return Where;
	}
	void Shut()
	{
		std::string Why;
		CHECK(Host::Close(Why));
	}
	void OpenAgain(const std::string& Where)
	{
		std::string Why;
		CHECK(Host::Open(Where, Why));
		CHECK_EQ(Why, "");
	}
	st_id PublicId()
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{ Id = Env.Ref("base.user_public").Id(); });
		return Id;
	}
	// The row that says which user base.user_public is.
	FRecordset ExternalIdOf(const FEnv& Env)
	{
		return Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "base"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "user_public"}});
	}
	void LoseExternalId()
	{
		AsSystem([](FEnv& Env)
		{
			Base::Unlink(ExternalIdOf(Env));
			Env.Commit();
		});
	}
	// What the operator was told of the public user.
	FStrings ToldOfPublic()
	{
		FStrings Out;
		AsSystem([&](FEnv& Env)
		{ Out = NamesOf(Base::Search(Env["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "base.user_public"}})); });
		return Out;
	}

	void PublicUserStartTests()
	{
		Run("at start: a person with the login '__public__' is not taken for the public user when whoever made them was deleted", []
		{
			const std::string Where = StartKept("publicmaker");
			st_id Mara = 0;
			st_id Pat = 0;
			AsSystem([&](FEnv& Env)
			{
				Mara = Base::Create(Env["res.users"], Env.Vals({{"name", "Mara"}, {"login", "mara"}, {"group_ids", FValue::Ids({Env.Ref("base.group_system").Id()})}})).Id();
				Env.Commit();
			});
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Mara);
				const FEnv Env(Handle.get());
				Pat = Base::Create(Env["res.users"], Env.Vals({{"name", "Pat"}, {"login", "pat"}})).Id();
				CHECK_EQ(Env["res.users"].Browse({Pat}).Get("create_uid").AsInt(), static_cast<int64_t>(Mara));
				Env.Commit();
			}
			AsSystem([&](FEnv& Env) { // the login as a build before base 1.2 let whoever managed users give it: here only the system can
				Base::Unlink(Env["res.users"].Browse({Mara}));
				const FRecordset Person = Env["res.users"].Browse({Pat});
				CHECK(Person.Get("create_uid").IsNull());
				Base::Write(Env.Ref("base.user_public"), Env.Vals({{"login", "__public_was__"}}));
				Base::Write(Person, Env.Vals({{"login", "__public__"}}));
				Env.Commit();
			});
			LoseExternalId();
			Shut();
			std::string Why;
			CHECK(!Host::Open(Where, Why));
			CHECK(Has(Why, "the user 'Pat' (id " + std::to_string(Pat) + ") has the login '__public__'"));
		});

		Run("at an upgrade: the external id of the public user that base gives back is told to the operator, as at a start (680)", []
		{
			StartKept("publicupgrade");
			const st_id Public = PublicId();
			LoseExternalId();
			std::string Why;
			CHECK(Host::Upgrade({"base"}, Why));
			CHECK_EQ(Why, "");
			CHECK_EQ(PublicId(), Public);
			const FStrings Told = ToldOfPublic();
			CHECK(Told.size() == 1 && Has(Told.at(0), "was given back to the user '__public__'"));
			CHECK(Host::Upgrade({"base"}, Why)); // and nothing is said where nothing was lost
			CHECK_EQ(ToldOfPublic(), Told);
		});

		Run("at start: the administrator, whom the system made, is not taken for the public user either", []
		{
			const std::string Where = StartKept("publicadmin");
			AsSystem([](FEnv& Env)
			{
				Base::Write(Env.Ref("base.user_public"), Env.Vals({{"login", "__public_was__"}}));
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"login", "__public__"}}));
				Env.Commit();
			});
			LoseExternalId();
			Shut();
			std::string Why;
			CHECK(!Host::Open(Where, Why));
			CHECK(Has(Why, "the user 'Administrator' (id 2) has the login '__public__'"));
		});

		Run("at start: the public user is found by its login though the system user's external id is lost with its own", []
		{
			const std::string Where = StartKept("publicroot");
			const st_id Public = PublicId();
			AsSystem([](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "base"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "user_root"}}));
				Env.Commit();
			});
			LoseExternalId();
			Shut();
			OpenAgain(Where);
			CHECK_EQ(PublicId(), Public);
		});

		Run("at start: a public user made again has its own name, whatever the one before it was called", []
		{
			const std::string Where = StartKept("publicname");
			const st_id Was = PublicId();
			st_id Contact = 0;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Public = Env.Ref("base.user_public");
				Base::Write(Public, Env.Vals({{"name", "Visitor"}})); // which is kept on its contact
				Contact = Public.Related("partner_id").Id();
				Env.Commit();
			});
			Shut();
			Core::MakeStore(Where)->Remove("res_users", {Was});
			OpenAgain(Where);
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Public = Env.Ref("base.user_public").Exists();
				CHECK(Public.Num() == 1 && Public.Id() != Was && Public.Related("partner_id").Id() == Contact);
				CHECK_EQ(std::string(Public.Get("name").AsStr()), std::string("Public user"));
			});
		});

		Run("at start: the public user is there again before the data of the apps set up after base names it", []
		{
			const std::string Where = StartKept("publicnamed", {"tstranger"});
			const st_id Public = PublicId();
			LoseExternalId();
			AsSystem([](FEnv& Env) { // both are upgraded at the next start
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "base"}}), Env.Vals({{"latest_version", "1.1"}}));
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "tstranger"}}), Env.Vals({{"latest_version", "0.9"}}));
				Env.Commit();
			});
			Shut();
			OpenAgain(Where);
			CHECK_EQ(PublicId(), Public);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env.Ref("tstranger.search").Related("user_id").Id(), Public); });
		});

		Run("at start: what the Public role is built on is said though the public user is as shipped, which is then not written", []
		{
			const std::string Where = StartKept("publicbuilt", {"tstranger"});
			const FStrings Built{"The role 'Public' is built on 'Beneath strangers': left as it is, as whether an app may do so waits for the owner (ROADMAP 458)."};
			CHECK_EQ(ToldOfPublic(), Built);
			const st_id Public = PublicId();
			const FDatetimeValue LongAgo = FDatetimeValue::Of(2001, 1, 1);
			PutRaw("res_users", Public, "write_date", FValue(LongAgo));
			Shut();
			OpenAgain(Where);
			CHECK_EQ(ToldOfPublic(), Built);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["res.users"].Browse({Public}).Get("write_date").AsDatetime().Micros, LongAgo.Micros); });
		});

		Run("at start: a server waits for another that is making the public user, and then finds it; with the user there it waits for nobody", []
		{
			if (!OnPostgres())
			{
				Skip("a database in memory has one server");
				return;
			}
			const std::string Where = StartKept("publicrace");
			const st_id Public = PublicId();
			st_id ExternalId = 0;
			AsSystem([&](FEnv& Env)
			{ ExternalId = ExternalIdOf(Env).Id(); });
			Shut();
			const auto Rename = [&](Core::IStore& Store, const char* Name)
			{ Store.Update("ir_model_data", {ExternalId}, Core::FRow{{"name", Core::FVal::OfStr(Name)}}); };
			// Whether the database's own connections wait for a name somebody keeps (LockKey). Not for just any lock: with other tests at
			// work, a start may wait a moment for room in PostgreSQL's own tables.
			Core::FPostgresConnection Looks(Program().Postgres);
			Core::FParams Named;
			Named.Push("strata:" + Where.substr(Where.find('[') + 1, Where.find(']') - Where.find('[') - 1));
			const auto WaitsForAName = [&]
			{ return PQntuples(Looks.RunPrepared("SELECT 1 FROM pg_catalog.pg_stat_activity WHERE application_name = $1 AND wait_event_type = 'Lock' AND wait_event = 'advisory'", Named, "looking for who waits").get()) > 0; };
			// The same for a row somebody keeps.
			const auto WaitsForARow = [&]
			{ return PQntuples(Looks.RunPrepared("SELECT 1 FROM pg_catalog.pg_stat_activity WHERE application_name = $1 AND wait_event_type = 'Lock' AND wait_event = 'transactionid'", Named, "looking for who waits").get()) > 0; };
			// Opens the database while another server has the public user in hand (Keep), which does its part (Finish) and saves once
			// this one waits. Whether it did wait.
			const auto WaitsForOther = [&](const std::function<bool()>& Waits, const std::function<void(Core::IStore&)>& Keep, const std::function<void(Core::IStore&)>& Finish)
			{
				const std::unique_ptr<Core::IStore> Other = Core::MakeStore(Where);
				Other->Begin();
				Keep(*Other);
				std::string Why;
				std::atomic<bool> bOver{false};
				std::atomic<bool> bOpened{false};
				FBeside Starts([&]
				{
					bOpened = Host::Open(Where, Why);
					bOver = true;
				}, [&]
				{ Other->Rollback(); });
				bool bWaited = false;
				CHECK(Becomes([&]
				{
					bWaited = bWaited || Waits();
					return bWaited || bOver.load();
				}));
				if (bWaited)
				{
					Finish(*Other);
				}
				Other->Commit();
				Starts.Join();
				CHECK(bOpened.load());
				CHECK_EQ(Why, "");
				return bWaited;
			};
			const auto KeepName = [](Core::IStore& Other)
			{ Other.LockKey("base.user_public"); };
			const auto GiveId = [&](Core::IStore& Other)
			{ Rename(Other, "user_public"); };
			CHECK(!WaitsForOther(WaitsForAName, KeepName, GiveId));
			Shut();
			Rename(*Core::MakeStore(Where), "user_public_not_there_yet");
			CHECK(WaitsForOther(WaitsForAName, KeepName, GiveId));
			CHECK_EQ(PublicId(), Public);
			CHECK_EQ(ToldOfPublic(), FStrings()); // nothing was lost, so nothing was given back
			// The other one takes back what the public user was given past the checks: this one finds it done, and says nothing of it.
			PutRaw("res_users", Public, "password", FValue(std::string_view("not a hash")));
			Shut();
			CHECK(WaitsForOther(
				WaitsForARow, [&](Core::IStore& Other)
			{ Other.LockRow("res_users", Public); },
				[&](Core::IStore& Other)
			{ Other.Update("res_users", {Public}, Core::FRow{{"password", Core::FVal{}}}); }));
			CHECK_EQ(ToldOfPublic(), FStrings());
		});
	}

	void MountingPublicUserTestsEach()
	{
		PublicUserStartTests();
	}
} // namespace

extern const FArea MountingPublicUserTests;
constinit const FArea MountingPublicUserTests("public user", {&AppTstranger}, MountingPublicUserTestsEach);
