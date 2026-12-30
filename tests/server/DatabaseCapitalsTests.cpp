// Databases that know capitals of A to Z only (problems 384 and 748): how a new one is made to know them all on each version of
// PostgreSQL, and who is told of an older one that does not.
#include "databases/ManagerWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "mounting/DatabaseCapitals.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresDatabases.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresSql.h"
#include "storage/Store.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <libpq-fe.h>
#include <memory>
#include <string>

using namespace Strata;

namespace
{
	// "<kind> <times> <seen to>" of each notice about the capitals.
	FStrings CapitalsNotices()
	{
		FStrings Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& Notice : Base::Search(Env["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Core::CapitalsNotice}}.OrderBy("id")))
			{
				Out.push_back(std::string(Notice.Get("kind").AsStr()) + " " + std::to_string(Notice.Get("times").AsInt()) + " " + (Notice.Get("done").AsBool() ? "seen to" : "open"));
			}
		});
		return Out;
	}

	void MakeWith(const std::string& Settings, const std::string& Name, Core::FSqlView Capitals)
	{
		Core::FPostgresConnection Connection(Settings);
		Connection.RunStatement("CREATE DATABASE " + Connection.QuotedName(Name) + " ENCODING 'UTF8' TEMPLATE template0" + Capitals, "making a database");
	}
	std::unique_ptr<Core::IStore> Opened(const FManagedWorld& Managed, const std::string& Name)
	{
		return Core::MakePostgresStore(Managed.AsUser() + " dbname=" + Name, "");
	}

	void ServerDatabaseCapitalsTestsEach()
	{
		Run("capitals: a new database is given PostgreSQL's own from version 17 on, ICU's on 15 and 16 where it has them, and is made as before otherwise", []
		{
			const auto Told = [](int64_t Version, bool bHasIcu)
			{ return std::string(Core::CapitalsOfNewDatabase(Version, bHasIcu).Text()); };
			const std::string Own = " LOCALE_PROVIDER builtin BUILTIN_LOCALE 'C.UTF-8'";
			const std::string Icu = " LOCALE_PROVIDER icu ICU_LOCALE 'und'";
			CHECK(Told(170000, true) == Own && Told(170000, false) == Own && Told(190001, false) == Own);
			CHECK(Told(169999, true) == Icu && Told(150000, true) == Icu);
			CHECK(Told(169999, false).empty() && Told(149999, true).empty() && Told(0, true).empty());
		});

		Run("capitals: a database made with either knows them, and one made without a language does not", []
		{
			if (!OnPostgres())
			{
				CHECK(Core::MakeMemoryStore()->KnowsUnicodeCapitals());
				Skip("databases are PostgreSQL's");
				return;
			}
			const FManagedWorld Managed;
			Core::FPostgresConnection Connection(Managed.AsUser());
			const Core::FQueryResult Known = Connection.RunPrepared("SELECT EXISTS (SELECT 1 FROM pg_catalog.pg_collation WHERE collprovider = 'i')", Core::FParams(), "asking for ICU");
			const std::string Icu = Managed.Before + "icu";
			const std::string Own = Managed.Before + "own";
			const std::string Plain = Managed.Before + "plain";
			if (std::string_view(PQgetvalue(Known.get(), 0, 0)) == "t")
			{
				MakeWith(Managed.AsUser(), Icu, Core::CapitalsOfNewDatabase(150000, true));
				CHECK(Opened(Managed, Icu)->KnowsUnicodeCapitals());
			}
			MakeWith(Managed.AsUser(), Own, Core::CapitalsOfNewDatabase(170000, false));
			CHECK(Opened(Managed, Own)->KnowsUnicodeCapitals());
			MakeWith(Managed.AsUser(), Plain, " LOCALE_PROVIDER libc LOCALE 'C'");
			CHECK(!Opened(Managed, Plain)->KnowsUnicodeCapitals());
		});

		Run("capitals: a database that knows A to Z only is said once on the operator's page, however often the server starts, and one that knows them all never", []
		{
			const FLoginWorld World;
			Core::SayIfCapitalsAreAtoZOnly(*Core::MakeMemoryStore());
			CHECK(CapitalsNotices().empty());
			if (!OnPostgres())
			{
				Skip("databases are PostgreSQL's");
				return;
			}
			const FManagedWorld Managed;
			const std::string Plain = Managed.Before + "plain";
			MakeWith(Managed.AsUser(), Plain, " LOCALE_PROVIDER libc LOCALE 'C'");
			const std::unique_ptr<Core::IStore> Store = Opened(Managed, Plain);
			Core::SayIfCapitalsAreAtoZOnly(*Store);
			Core::SayIfCapitalsAreAtoZOnly(*Store);
			CHECK_EQ(CapitalsNotices(), (FStrings{"server 1 open"}));
			AsSystem([](FEnv& Env)
			{
				const FRecordset Notice = Base::Search(Env["ir.notice"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Core::CapitalsNotice}});
				CHECK(Has(std::string(Notice.Get("name").AsStr()), "accented letters"));
				Base::Write(Notice, Env.Vals({{"done", true}}));
				Env.Commit();
			});
			Core::SayIfCapitalsAreAtoZOnly(*Store);
			CHECK_EQ(CapitalsNotices(), (FStrings{"server 1 seen to"}));
		});
	}
} // namespace

extern const FArea ServerDatabaseCapitalsTests;
constinit const FArea ServerDatabaseCapitalsTests("capitals", {}, ServerDatabaseCapitalsTestsEach);
