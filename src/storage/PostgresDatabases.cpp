// The databases of a PostgreSQL server (PostgresDatabases.h).
#include "storage/PostgresDatabases.h"
#include "Strata/Sdk.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresSql.h"

#include "basics/Text.h"
#include "storage/PostgresConnection.h"

#include <cstddef>

#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <libpq-fe.h>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Strata::Core
{

	const char* FDatabaseBusy::what() const noexcept
	{
		return FError::what();
	}

	bool IsStrataDatabase(const std::string& Settings)
	{
		FPostgresConnection Connection(Settings);
		const FQueryResult Found = Connection.RunPrepared("SELECT 1 FROM pg_catalog.pg_class c JOIN pg_catalog.pg_namespace n ON n.oid = c.relnamespace WHERE c.relname = 'strata_app' AND n.nspname = 'public'", FParams(), "looking into a database");
		return PQntuples(Found.get()) > 0;
	}

	namespace
	{
		// Whether a table of Strata's is there, written as QuotedName writes it, with its schema.
		bool HasTable(FPostgresConnection& Connection, FSqlView Table)
		{
			FParams Named;
			Named.Push(std::string(Table.Text()));
			return PQgetisnull(Connection.RunPrepared("SELECT to_regclass($1)", Named, "looking for a table").get(), 0, 0) == 0;
		}

		// Ends the other connections to a database that the user may end: its own, and with a superuser everybody's; never the
		// one it asks on, which may be in that database (it is then not dropped, and goes on working). Not an autovacuum
		// worker's, which only a superuser may end: DROP and CREATE DATABASE end those by themselves. DROP DATABASE ... WITH
		// (FORCE) does not, and refused the whole removal of a database while autovacuum was at work in it (404).
		// How many it ended.
		int64_t EndConnections(FPostgresConnection& Connection, const std::string& Database)
		{
			FParams Params;
			Params.Push(Database);
			const FQueryResult Ended = Connection.RunPrepared("SELECT count(*) FILTER (WHERE pg_terminate_backend(pid)) FROM pg_catalog.pg_stat_activity WHERE datname = $1 "
			                                                  "AND pg_catalog.pg_has_role(current_user, usesysid, 'USAGE') AND pid <> pg_catalog.pg_backend_pid()",
			                                                  Params, "ending the connections to a database");
			return WholeNumber(PQgetvalue(Ended.get(), 0, 0)).value_or(0);
		}

		// The size of database `Number` in bytes; nothing when it is being removed. DROP DATABASE marks it as no longer valid
		// (datconnlimit -2, seen at once by everybody) before it deletes the files, and PostgreSQL's size of it failed when
		// the files went while they were counted: one removal anywhere on the server failed the listing of others (390).
		// A failure is taken for a removal only when the row is gone or so marked; any other is thrown again, as it came.
		std::optional<int64_t> SizeOfDatabase(FPostgresConnection& Connection, int64_t Number)
		{
			FParams Params;
			Params.Push(std::to_string(Number));
			try
			{
				const FQueryResult Size = Connection.RunPrepared("SELECT pg_catalog.pg_database_size($1::oid)", Params, "reading the size of a database");
				if (PQgetisnull(Size.get(), 0, 0) != 0) // untested (never so): its files went between the listing and now, which no test makes
				{
					return std::nullopt;
				}
				return WholeNumber(PQgetvalue(Size.get(), 0, 0)).value_or(0);
			}
			catch (const FError&)
			{
				const std::exception_ptr First = std::current_exception();
				bool bKept = false;
				try
				{
					// untested (always so; > as >=): only a database that is being removed at the moment its files are counted is not kept
					bKept = PQntuples(Connection.RunPrepared("SELECT 1 FROM pg_catalog.pg_database WHERE oid = $1::oid AND datconnlimit <> -2", Params, "listing the databases").get()) > 0;
				}
				catch (const FError&) // untested: only when the connection fails between the two; the first error is the one to tell
				{
					bKept = true; // untested: as above
				}
				if (bKept) // untested (always so): as above
				{
					std::rethrow_exception(First);
				}
				return std::nullopt; // untested: only when the database is removed at the moment its files are counted
			}
		}
	} // namespace

	std::vector<FKeptDatabase> ListDatabases(const std::string& Settings)
	{
		FPostgresConnection Connection(Settings);
		// DROP DATABASE marks one as no longer valid (datconnlimit -2) before it deletes its files: one whose removal was cut off
		// (PostgreSQL stopped in the middle) stays so, and can only be removed.
		const FQueryResult Found = Connection.RunPrepared("SELECT d.datname, d.oid::bigint, d.datconnlimit = -2 FROM pg_catalog.pg_database d JOIN pg_catalog.pg_roles r ON r.oid = d.datdba "
		                                                  "WHERE r.rolname = current_user AND d.datallowconn AND NOT d.datistemplate ORDER BY lower(d.datname)",
		                                                  FParams(), "listing the databases");
		std::vector<FKeptDatabase> Out;
		Out.reserve(NumberAs<size_t>(PQntuples(Found.get())));
		for (int Row = 0; Row < PQntuples(Found.get()); ++Row)
		{
			Out.push_back({.Name = PQgetvalue(Found.get(), Row, 0), .Number = WholeNumber(PQgetvalue(Found.get(), Row, 1)).value_or(0), .Size = 0, .bHalfRemoved = std::string_view(PQgetvalue(Found.get(), Row, 2)) == "t"});
		}
		return Out;
	}

	void AddSizes(const std::string& Settings, std::vector<FKeptDatabase>& Some)
	{
		FPostgresConnection Connection(Settings);
		AddSizes(Connection, Some);
	}

	void AddSizes(FPostgresConnection& Connection, std::vector<FKeptDatabase>& Some)
	{
		for (FKeptDatabase& One : Some)
		{
			One.Size = One.bHalfRemoved ? One.Size : SizeOfDatabase(Connection, One.Number).value_or(One.Size);
		}
	}

	std::optional<std::pair<std::string, std::string>> GivenCertificateIn(const std::string& Settings, const std::string& Schema)
	{
		// access: the front door's own, for the encrypted connections it accepts; no request's (ir.certificate is Strata's,
		// written only after the Settings screen's checks, src/server/ServerCertificate.cpp)
		FPostgresConnection Connection(Settings);
		const FSql Table = Connection.QuotedName(Schema) + FSql(".ir_certificate");
		if (!HasTable(Connection, Table))
		{
			return std::nullopt;
		}
		const FQueryResult Found = Connection.RunPrepared(FSql("SELECT certificate, sealed_key FROM ") + Table + FSql(" ORDER BY id DESC LIMIT 1"), FParams(), "reading the certificate given");
		if (PQntuples(Found.get()) == 0)
		{
			return std::nullopt;
		}
		return std::pair(std::string(PQgetvalue(Found.get(), 0, 0)), std::string(PQgetvalue(Found.get(), 0, 1)));
	}

	// review: which names in the bucket go with the database rests on this: whether a restored copy's settings can name another's place
	std::optional<FFilesPlace> ReadFilesPlace(const std::string& Settings, const std::string& Schema)
	{
		// access: the database manager's own, under its lock, when it removes a database: which names in the bucket it may
		// delete; never a request's, and only these settings of the system's are read
		FPostgresConnection Connection(Settings);
		const FSql Table = Connection.QuotedName(Schema) + FSql(".ir_config_parameter");
		if (!HasTable(Connection, Table))
		{
			return std::nullopt;
		}
		FParams Named;
		Named.Push(Schema);
		const FSql Setting = FSql("(SELECT value FROM ") + Table;
		const FQueryResult Found = Connection.RunPrepared(FSql("SELECT ") + FSql(DatabaseFingerprintSql) + FSql("$1, ") + Setting + FSql(" WHERE key = 'database.uuid'), ") + Setting +
		                                                      FSql(" WHERE key = 'database.files_before'), ") + Setting + FSql(" WHERE key = 'database.files_home'), ") + Setting + FSql(" WHERE key = 'database.files_claim'), ") + FSql(DatabaseRunningSql) + FSql(", ") + Setting + FSql(" WHERE key = 'database.files_apart')"),
		                                                  Named, "reading where the files are");
		const auto Text = [&](int Column)
		{ return std::string(PQgetvalue(Found.get(), 0, Column)); };
		return FFilesPlace{.Own = Text(1), .Before = Text(2), .Home = Text(3), .Claim = Text(4), .Fingerprint = Text(0), .Running = Text(5), .Apart = Text(6)};
	}

	bool IsDatabaseName(const std::string& Settings, const std::string& Name)
	{
		FPostgresConnection Connection(Settings);
		FParams Params;
		Params.Push(Name);
		return PQntuples(Connection.RunPrepared("SELECT 1 FROM pg_catalog.pg_database WHERE lower(datname) = lower($1)", Params, "looking for a database").get()) > 0;
	}

	// review: a role is reached through every role it is a member of, however far down (pg_has_role 'MEMBER'); making roles
	// is counted since a role that makes roles may give itself the rights below on PostgreSQL before 16. Every role of
	// PostgreSQL's own counts, those of later versions too, but pg_database_owner, which the owner of the database connected
	// to is in by itself and which gives nothing beyond that database.
	bool ReachesServerComputer(const std::string& Settings)
	{
		FPostgresConnection Connection(Settings);
		return PQntuples(Connection
		                     .RunPrepared("SELECT 1 FROM pg_catalog.pg_roles WHERE pg_catalog.pg_has_role(session_user, oid, 'MEMBER') AND (rolsuper OR rolcreaterole OR rolreplication OR "
		                                  "(pg_catalog.left(rolname, 3) = 'pg_' AND rolname <> 'pg_database_owner')) LIMIT 1",
		                                  FParams(), "asking who the user is")
		                     .get()) > 0;
	}

	// review: the extensions named here are those PostgreSQL itself brings that open no connection and no file of anybody's choice;
	// every other one is told of, also one PostgreSQL brings later. Left out on purpose: dblink, postgres_fdw, file_fdw, adminpack,
	// xml2 (what it reads may name other places), pg_walinspect and pg_logicalinspect (the journal of every database), and the
	// languages that are not trusted with what goes with them. A function of an extension is judged with it. Any other in C or
	// another language that is not trusted is told of by itself, "internal" too, which gives PostgreSQL's own functions other names;
	// PostgreSQL's own have the numbers below 16384. An aggregate is no code of its own, and what makes the values of a type of
	// ranges came with the type: PostgreSQL says "internal" of both, and anybody may make them. Not asked: what a function in a
	// safe language does with its owner's rights.
	std::string WaysToOtherServers(const std::string& Settings)
	{
		FPostgresConnection Connection(Settings);
		const FQueryResult Found = Connection.RunPrepared(
			"SELECT pg_catalog.string_agg(way, ', ' ORDER BY place, way) FROM ("
			"SELECT 1 AS place, 'its user is in pg_create_subscription' AS way FROM pg_catalog.pg_roles WHERE pg_catalog.pg_has_role(session_user, oid, 'MEMBER') AND rolname = 'pg_create_subscription' "
			"UNION ALL SELECT 2, 'it has the extension ' || extname FROM pg_catalog.pg_extension WHERE extname NOT IN ("
			"'amcheck', 'autoinc', 'bloom', 'bool_plperl', 'btree_gin', 'btree_gist', 'citext', 'cube', 'dict_int', 'dict_xsyn', 'earthdistance', 'fuzzystrmatch', 'hstore', 'hstore_plperl', "
			"'insert_username', 'intagg', 'intarray', 'isn', 'jsonb_plperl', 'lo', 'ltree', 'moddatetime', 'pageinspect', 'pg_buffercache', 'pg_freespacemap', 'pg_prewarm', 'pg_stat_statements', "
			"'pg_surgery', 'pg_trgm', 'pg_visibility', 'pgcrypto', 'pgrowlocks', 'pgstattuple', 'plperl', 'plpgsql', 'pltcl', 'refint', 'seg', 'sslinfo', 'tablefunc', 'tcn', 'tsm_system_rows', "
			"'tsm_system_time', 'unaccent', 'uuid-ossp') "
			"UNION ALL SELECT 3, 'it has the language ' || lanname FROM pg_catalog.pg_language WHERE NOT lanpltrusted AND lanname NOT IN ('internal', 'c') "
			"UNION ALL (SELECT 4, 'it has the function ' || p.oid::pg_catalog.regprocedure::text FROM pg_catalog.pg_proc p JOIN pg_catalog.pg_language l ON l.oid = p.prolang "
			"WHERE p.oid >= 16384 AND p.prokind <> 'a' AND NOT l.lanpltrusted AND NOT EXISTS (SELECT 1 FROM pg_catalog.pg_depend d WHERE d.classid = 'pg_catalog.pg_proc'::pg_catalog.regclass AND d.objid = p.oid "
			"AND d.deptype IN ('e', 'i')) ORDER BY 2 LIMIT 5)) AS ways", // of an extension, or of a type
			FParams(), "asking what the database reaches");
		return PQgetvalue(Found.get(), 0, 0); // empty for nothing
	}

	bool ReachesOtherDatabases(const std::string& Settings)
	{
		FPostgresConnection Connection(Settings);
		return PQntuples(Connection
		                     .RunPrepared("SELECT 1 FROM pg_catalog.pg_database WHERE datname <> current_database() AND pg_catalog.pg_has_role(session_user, datdba, 'MEMBER') "
		                                  "UNION ALL SELECT 1 FROM pg_catalog.pg_roles WHERE pg_catalog.pg_has_role(session_user, oid, 'MEMBER') AND (rolcreatedb OR rolreplication OR "
		                                  "rolname IN ('pg_read_all_data', 'pg_write_all_data')) LIMIT 1",
		                                  FParams(), "asking which databases the user has")
		                     .get()) > 0;
	}

	namespace
	{
		std::optional<int64_t> NumberOn(FPostgresConnection& Connection, const std::string& Name)
		{
			FParams Params;
			Params.Push(Name);
			const FQueryResult Found = Connection.RunPrepared("SELECT oid::bigint FROM pg_catalog.pg_database WHERE datname = $1", Params, "looking for a database");
			return (PQntuples(Found.get()) != 0) ? WholeNumber(PQgetvalue(Found.get(), 0, 0)) : std::nullopt;
		}
		std::optional<std::string> NameOn(FPostgresConnection& Connection, int64_t Number)
		{
			FParams Params;
			Params.Push(std::to_string(Number));
			const FQueryResult Found = Connection.RunPrepared("SELECT datname FROM pg_catalog.pg_database WHERE oid = $1::bigint::oid", Params, "looking for a database");
			return (PQntuples(Found.get()) != 0) ? std::optional<std::string>(PQgetvalue(Found.get(), 0, 0)) : std::nullopt;
		}
		// Who is in a database, as PostgreSQL names them: users, and the kinds of its processes where it shows them to this user.
		std::string WhoIsIn(FPostgresConnection& Connection, const std::string& Name)
		{
			FParams Params;
			Params.Push(Name);
			const FQueryResult Found = Connection.RunPrepared("SELECT pg_catalog.string_agg(DISTINCT coalesce(usename, 'PostgreSQL') || coalesce(' (' || backend_type || ')', ''), ', ') FROM pg_catalog.pg_stat_activity "
			                                                  "WHERE datname = $1 AND pid <> pg_catalog.pg_backend_pid()",
			                                                  Params, "asking who is in a database");
			return PQgetvalue(Found.get(), 0, 0);
		}
		// review: a statement on a whole database that PostgreSQL refuses while somebody is in it (55006). Who that is, by the
		// names of PostgreSQL's users, is for the log: whoever holds a pass for the manager is not told them.
		[[noreturn]] void SayInUse(FPostgresConnection& Connection, const std::string& Name, const char* Doing)
		{
			const std::string Who = WhoIsIn(Connection, Name);                                                                                             // who was in may have left since: an autovacuum worker does in a moment
			std::cerr << "strata database: while " << Doing << ": " << Name << " is in use by " << (Who.empty() ? "somebody who just left" : Who) << "\n"; // untested: the log is for people to read
			throw FDatabaseBusy("the database " + Name + " is in use by " + (Who.empty() ? "somebody who just left it" : "somebody PostgreSQL does not let Strata send away (the server's log says who)") + ": it was left as it is. Try again in a moment");
		}
		void ChangeWhole(FPostgresConnection& Connection, FSqlView Statement, const std::string& Name, const char* Doing)
		{
			if (!Connection.RunStatementUnless(Statement, "55006", Doing))
			{
				SayInUse(Connection, Name, Doing);
			}
		}
		// review: a connection that acts on a database by its name after its number was asked. When this computer goes away,
		// PostgreSQL has to notice it here (within seconds, as on every FPostgresConnection) before it notices it on the connection
		// that holds the turn (WhileHeld, 30 seconds and more), so that no DROP is still waiting for its lock when another server
		// has the turn. A database that another holds for long (a copy made from it) is not waited for without end. Whether the
		// program is still there is not asked while a statement runs (client_connection_check_interval): a DROP ended in the
		// middle leaves the database half removed.
		// When PostgreSQL's computer is silent for a moment, this one waits longer than such a lock is waited for
		// (ESilence::Long): given up sooner, the work would end and the turn go back while PostgreSQL still waits to carry it out.
		void PrepareToChange(FPostgresConnection& Connection)
		{
			Connection.RunStatement("SET lock_timeout = '20s'", "preparing to change a database"); // untested: a lock held for long
		}
	} // namespace

	int64_t MakeDatabase(const std::string& Settings, const std::string& Name, const std::string& Source)
	{
		FPostgresConnection Connection(Settings);
		if (!Source.empty())
		{
			PrepareToChange(Connection);
			EndConnections(Connection, Source);
		}
		FSql Statement = "CREATE DATABASE " + Connection.QuotedName(Name) + " ENCODING 'UTF8' TEMPLATE " + Connection.QuotedName(Source.empty() ? "template0" : Source);
		if (Source.empty()) // a copy keeps what its source has
		{
			// PostgreSQL lists ICU's languages in every database when it was built with it.
			const FQueryResult Known = Connection.RunPrepared("SELECT current_setting('server_version_num'), EXISTS (SELECT 1 FROM pg_catalog.pg_collation WHERE collprovider = 'i')", FParams(), "asking the server's version");
			Statement += CapitalsOfNewDatabase(WholeNumber(PQgetvalue(Known.get(), 0, 0)).value_or(0), std::string_view(PQgetvalue(Known.get(), 0, 1)) == "t"); // untested (always so; never so): ICU is asked for on PostgreSQL 15 and 16 alone, and the tests run on later ones
		}
		ChangeWhole(Connection, Statement, Source, "making a database");
		const std::optional<int64_t> Number = NumberOn(Connection, Name);
		if (!Number) // untested (never so): it was made a moment ago, and only its maker knows its name
		{
			throw FFault("the database just made is not there");
		}
		return *Number;
	}

	// Without a language (C) only A to Z have capitals, and a search that ignores them misses Café for CAFÉ (problem 384).
	// PostgreSQL's own letters go on being sorted by code, as Odoo's; ICU's are sorted as a dictionary does, like those of a
	// database made with a language.
	FWrittenSql CapitalsOfNewDatabase(int64_t Version, bool bHasIcu) noexcept
	{
		if (Version >= 170000)
		{
			return {" LOCALE_PROVIDER builtin BUILTIN_LOCALE 'C.UTF-8'"};
		}
		if (Version >= 150000 && bHasIcu)
		{
			return {" LOCALE_PROVIDER icu ICU_LOCALE 'und'"};
		}
		return {""};
	}

	std::optional<int64_t> NumberOfDatabase(const std::string& Settings, const std::string& Name)
	{
		FPostgresConnection Connection(Settings);
		return NumberOn(Connection, Name);
	}

	std::optional<std::string> NameOfDatabase(const std::string& Settings, int64_t Number)
	{
		FPostgresConnection Connection(Settings);
		return NameOn(Connection, Number);
	}

	// review: what decides and what acts go over one connection, the one after the other; whoever might make another database
	// of that name in between is held off by the caller (the turn, DatabasesTurn.h)
	// review: PostgreSQL removes nothing while somebody is in the database: what is refused is there whole, and is asked again
	// (480). A connection that comes back between the end of the connections and the DROP (a pool's, another server's) makes
	// the DROP fail after PostgreSQL waited five seconds for it to go; it is ended in a round of its own, whatever the
	// patience, as long as the round before ended somebody, three more at the most.
	bool RemoveDatabase(const std::string& Settings, const std::string& Name, std::optional<int64_t> Number, std::chrono::seconds Patience)
	{
		FPostgresConnection Connection(Settings);
		PrepareToChange(Connection);
		const auto Until = std::chrono::steady_clock::now() + Patience;
		for (int CameBack = 0;; std::this_thread::sleep_for(std::chrono::milliseconds(500)))
		{
			if (Number)
			{
				const std::optional<int64_t> There = NumberOn(Connection, Name);
				if (There != Number)
				{
					return !There && !NameOn(Connection, *Number);
				}
			}
			const bool bEndedSomebody = EndConnections(Connection, Name) > 0;
			try
			{
				ChangeWhole(Connection, "DROP DATABASE IF EXISTS " + Connection.QuotedName(Name), Name, "removing a database");
				return true;
			}
			catch (const FDatabaseBusy&)
			{
				const bool bOnceMore = bEndedSomebody && ++CameBack <= 3;    // untested: a connection that comes back in every round, before the DROP, cannot be made on purpose
				if (!bOnceMore && std::chrono::steady_clock::now() >= Until) // untested (>= as >): the very moment the wait is up
				{
					throw;
				}
			}
		}
	}

	// review: naming a database takes a lock that whoever connects needs as well, and PostgreSQL itself refuses it while anybody
	// is in: one whose login was under way, and whom no list of connections shows yet, is waited for and found. The naming is
	// taken back: it was only asked for that.
	void RefuseWhileUsed(const std::string& Settings, const std::string& Name)
	{
		FPostgresConnection Connection(Settings);
		PrepareToChange(Connection);
		Connection.RunStatement("BEGIN", "asking whether anybody is in a database");
		const bool bNobody = Connection.RunStatementUnless("ALTER DATABASE " + Connection.QuotedName(Name) + " RENAME TO " + Connection.QuotedName(Name + "?"), "55006", "asking whether anybody is in a database");
		Connection.RunStatement("ROLLBACK", "asking whether anybody is in a database");
		if (!bNobody)
		{
			SayInUse(Connection, Name, "asking whether anybody is in a database");
		}
	}

	void RenameDatabase(const std::string& Settings, const std::string& Name, const std::string& To, int64_t Number)
	{
		FPostgresConnection Connection(Settings);
		PrepareToChange(Connection);
		if (NumberOn(Connection, Name) != Number)
		{
			throw FError("the database " + Name + " is not the one this work made any more: it is left as it is");
		}
		ChangeWhole(Connection, "ALTER DATABASE " + Connection.QuotedName(Name) + " RENAME TO " + Connection.QuotedName(To), Name, "naming a database");
	}

} // namespace Strata::Core
