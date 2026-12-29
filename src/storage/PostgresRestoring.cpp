// Bringing back what pg_dump wrote (PostgresRestoring.h).
#include "storage/PostgresRestoring.h"
#include "Strata/Sdk.h"
#include "storage/PostgresQuery.h"

#include "basics/Text.h"
#include "storage/OwnFunctions.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresSql.h"

#include <chrono>
#include <cstdint>
#include <libpq-fe.h>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		FParams Named(const std::string& User)
		{
			FParams Out;
			Out.Push(User);
			return Out;
		}

		// review: a connection to a database that holds what a stranger made: nothing of it is found by a name without a
		// schema, an operator neither, which a statement here would else call as Strata's user.
		struct FCautious : FPostgresConnection
		{
			explicit FCautious(const std::string& Settings)
				: FPostgresConnection(Settings)
			{
				RunStatement("SET search_path TO pg_catalog", "looking at a restored database");
			}
			FCautious(const FCautious&) = delete;
			FCautious& operator=(const FCautious&) = delete;
			FCautious(FCautious&&) = delete;
			FCautious& operator=(FCautious&&) = delete;
			~FCautious() = default;
		};

		// What `User` ($1) left in the database that Strata never makes, a line for each. Everything a user makes is its own
		// (pg_shdepend), so whatever is no table, index or counter is found there, functions, operators, types and languages
		// among them; what belongs to a table and has no owner is asked for by itself.
		// review: an expression in a default, a CHECK or an index is carried out later as Strata's user: it may only call what
		// always gives the same and changes nothing (query_to_xml, for one, carries out any SQL), and nextval. Any function
		// is one of PostgreSQL's own or of pg_trgm by then. Its calls are read from the stored tree, where a text cannot
		// pretend to be one unnoticed: it could only add a call, which refuses more.
		// Where PostgreSQL keeps the long values of a table (pg_toast), and its index, only it can make anything.
		// review: a table that is not logged (UNLOGGED) would be empty after PostgreSQL crashed: refused, as data would be lost
		constexpr const char* NeverStratas =
			"WITH them AS (SELECT oid FROM pg_roles WHERE rolname = $1), here AS (SELECT oid FROM pg_database WHERE datname = current_database()), "
			"rel AS (SELECT * FROM pg_class WHERE relowner = (SELECT oid FROM them)), "
			"found AS (SELECT 'something of the kind ' || classid::regclass::text AS what FROM pg_shdepend WHERE dbid = (SELECT oid FROM here) AND refclassid = 'pg_authid'::regclass "
			"AND refobjid = (SELECT oid FROM them) AND deptype = 'o' AND classid <> 'pg_class'::regclass "
			"UNION ALL SELECT 'the table ' || relname FROM rel WHERE relkind NOT IN ('r', 'i', 'S', 't') OR relnamespace NOT IN ('public'::regnamespace, 'pg_toast'::regnamespace) OR relpersistence <> 'p' "
			"OR relrowsecurity OR relforcerowsecurity OR relispartition OR relhassubclass OR reloftype <> 0 OR EXISTS (SELECT 1 FROM pg_inherits WHERE inhrelid = rel.oid) "
			"UNION ALL SELECT 'rights given on ' || relname FROM rel WHERE relacl IS NOT NULL OR EXISTS (SELECT 1 FROM pg_attribute WHERE attrelid = rel.oid AND attacl IS NOT NULL) "
			"UNION ALL SELECT 'the column ' || a.attname FROM pg_attribute a JOIN rel ON rel.oid = a.attrelid JOIN pg_type t ON t.oid = a.atttypid "
			"WHERE a.attnum > 0 AND NOT a.attisdropped AND rel.relkind = 'r' AND (t.typnamespace <> 'pg_catalog'::regnamespace OR a.attgenerated <> '') "
			"UNION ALL SELECT 'the trigger ' || tgname FROM pg_trigger WHERE NOT tgisinternal "
			"UNION ALL SELECT 'the rewriting rule ' || r.rulename FROM pg_rewrite r JOIN rel ON rel.oid = r.ev_class "
			"UNION ALL SELECT 'the policy ' || polname FROM pg_policy "
			"UNION ALL SELECT 'a cast' FROM pg_cast WHERE oid >= 16384 "
			"UNION ALL SELECT 'the extension ' || extname FROM pg_extension WHERE extname NOT IN ('plpgsql', 'pg_trgm') "
			"UNION ALL SELECT 'the rule ' || k.conname FROM pg_constraint k JOIN rel ON rel.oid = k.conrelid WHERE k.contype NOT IN ('c', 'f', 'p', 'u', 'n') "
			"UNION ALL SELECT 'a prepared transaction' FROM pg_prepared_xacts WHERE database = current_database() "
			"UNION ALL SELECT 'an expression that calls ' || p.proname FROM (SELECT adbin::text AS tree FROM pg_attrdef UNION ALL SELECT conbin::text FROM pg_constraint WHERE conrelid <> 0 "
			"UNION ALL SELECT indexprs::text FROM pg_index UNION ALL SELECT indpred::text FROM pg_index) e, "
			"LATERAL regexp_matches(e.tree, ':[a-z]*funcid ([0-9]+)', 'g') m JOIN pg_proc p ON p.oid = m[1]::oid "
			"WHERE p.provolatile <> 'i' AND p.oid <> 'nextval(regclass)'::regprocedure) "
			"SELECT DISTINCT what FROM found ORDER BY what LIMIT 3";

		// The user logs in with `Password` again, whatever a backup changed, and is rid of the settings it was left with that it
		// may change itself: a temp_file_limit it was given by a superuser stays.
		// review: without a password in strata.conf it has none afterwards, and gets in only where PostgreSQL asks for none
		void ResetUser(FPostgresConnection& Connection, const std::string& User, const std::string& Password)
		{
			const FSql Name = Connection.QuotedName(User);
			const FSql Sealed = Password.empty() ? FSql("NULL") : Connection.QuotedText(Connection.SealedPassword(User, Password));
			Connection.RunStatement("SET ROLE " + Name + "; ALTER ROLE " + Name + " RESET ALL; ALTER ROLE " + Name + " PASSWORD " + Sealed + "; RESET ROLE", "giving the user of a restore its password again");
		}

		int64_t EndOnesOf(FPostgresConnection& Connection, const std::string& User)
		{
			return WholeNumber(PQgetvalue(Connection
			                                  .RunPrepared("SELECT count(pg_catalog.pg_terminate_backend(pid)) FROM pg_catalog.pg_stat_activity WHERE usename = $1 AND pid <> pg_catalog.pg_backend_pid()",
			                                               Named(User), "ending the connections of a restore")
			                                  .get(),
			                              0, 0))
			    .value_or(0);
		}

		// Nobody is connected as that user any more, to any database, and it has its password again.
		// review: one still connected could change the password again, so it is set in each round, and the user has to be found
		// alone twice in a row: a login under way with the password of before is seen a moment later. That nobody is in the
		// restored database is not left to this look (RefuseWhileUsed). Somebody who logs in again and again and changes it back
		// between two rounds can outlast this: it is then done again by every later copy, new database and restore
		// (FDatabaseWork::ShutOutRestoreUser).
		void SendAway(FPostgresConnection& Connection, const std::string& User, const std::string& Password)
		{
			const auto Until = std::chrono::steady_clock::now() + std::chrono::minutes(1);
			for (bool bAlone = false;; std::this_thread::sleep_for(std::chrono::milliseconds(100)))
			{
				ResetUser(Connection, User, Password);
				const bool bNobody = EndOnesOf(Connection, User) == 0;
				if (bNobody && bAlone) // untested (|| for &&): the second look is for a login under way at the first
				{
					return;
				}
				bAlone = bNobody;
				if (std::chrono::steady_clock::now() > Until) // untested: a connection PostgreSQL does not end within a minute
				{
					throw FError("the restore did not end: PostgreSQL keeps its connection"); // untested: as above
				}
			}
		}
	} // namespace

	std::string WhyNotRestoreAs(const std::string& Settings, const std::string& User)
	{
		FPostgresConnection Connection(Settings);
		// The installers ask this in the same words (tools/tests/install-postgres.test.mjs). The first case is untested: the tests run on a later PostgreSQL
		const FQueryResult Found = Connection.RunPrepared("SELECT CASE WHEN current_setting('server_version_num')::integer < 150000 "
		                                                  "THEN 'PostgreSQL 14 lets it take itself away from the user Strata works as, and keep a password the backup gave it: from version 15 on one can be brought back' "
		                                                  "WHEN rolname = current_user THEN 'it is the user Strata works as' "
		                                                  "WHEN NOT rolcanlogin THEN 'it may not log in' "
		                                                  "WHEN rolsuper OR rolcreatedb OR rolcreaterole OR rolreplication OR rolbypassrls OR EXISTS (SELECT 1 FROM pg_catalog.pg_auth_members WHERE member = r.oid) "
		                                                  "THEN 'it has more rights than to log in' "
		                                                  "WHEN NOT pg_catalog.pg_has_role(current_user, oid, 'USAGE') THEN 'the user Strata works as is no member of it' "
		                                                  "WHEN EXISTS (SELECT 1 FROM pg_catalog.pg_shdepend WHERE refclassid = 'pg_catalog.pg_authid'::pg_catalog.regclass AND refobjid = r.oid) "
		                                                  "THEN 'it owns something, or was given rights to something' ELSE '' END FROM pg_catalog.pg_roles r WHERE rolname = $1",
		                                                  Named(User), "asking who a backup is brought back as");
		return (PQntuples(Found.get()) != 0) ? PQgetvalue(Found.get(), 0, 0) : "PostgreSQL knows no such user";
	}

	// review: a message for the log (LOG) is written at every level of log_min_messages up to 'error' and at 'log', not at 'fatal' or
	// 'panic', which leave no statement of a user anything to write
	bool MayFillServerLog(const std::string& Settings, const std::string& User)
	{
		FPostgresConnection Connection(Settings);
		const FQueryResult Found = Connection.RunPrepared("SELECT pg_catalog.lower(coalesce((SELECT pg_catalog.split_part(One, '=', 2) FROM pg_catalog.pg_roles, pg_catalog.unnest(rolconfig) One "
		                                                  "WHERE rolname = $1 AND One LIKE 'log_min_messages=%'), pg_catalog.current_setting('log_min_messages'))) NOT IN ('fatal', 'panic')",
		                                                  Named(User), "asking what a restore may write in PostgreSQL's log");
		return std::string_view(PQgetvalue(Found.get(), 0, 0)) == "t";
	}

	// review: from the start nobody but the user of the restore and Strata's own may connect to the new database: neither of
	// PostgreSQL's other users. The extension is made beforehand by its owner to be, so that the backup's own CREATE EXTENSION
	// IF NOT EXISTS finds it, as the user of the restore may make none.
	void LetRestore(const std::string& Settings, const std::string& User, const std::string& Password)
	{
		FCautious Connection(Settings);
		SendAway(Connection, User, Password);
		const FSql Name = Connection.QuotedName(User);
		const FSql Database = Connection.QuotedName(PQgetvalue(Connection.RunPrepared("SELECT current_database()", FParams(), "preparing a restore").get(), 0, 0));
		Connection.TryStatement("CREATE EXTENSION IF NOT EXISTS pg_trgm SCHEMA public"); // a PostgreSQL without it had none to back up either
		Connection.RunStatement("REVOKE ALL ON DATABASE " + Database + " FROM PUBLIC; GRANT CONNECT ON DATABASE " + Database + " TO " + Name + "; GRANT USAGE, CREATE ON SCHEMA public TO " + Name, "preparing a restore");
	}

	void EndConnectionsOfUser(const std::string& Settings, const std::string& User)
	{
		FPostgresConnection Connection(Settings);
		std::ignore = EndOnesOf(Connection, User);
	}

	// review: the right to connect goes first, so that whoever is ended does not come back; it stays away for good, PUBLIC's too
	void EndRestore(const std::string& Settings, const std::vector<std::string>& Databases, const std::string& User, const std::string& Password)
	{
		FPostgresConnection Connection(Settings);
		if (std::string_view(PQgetvalue(Connection.RunPrepared("SELECT current_user = $1", Named(User), "ending a restore").get(), 0, 0)) == "t")
		{ // named in db_restore_user by mistake: its connections are all of Strata's
			throw FError("the user of the restore is the user Strata works as");
		}
		for (const std::string& Database : Databases)
		{
			Connection.RunStatement("REVOKE ALL ON DATABASE " + Connection.QuotedName(Database) + " FROM PUBLIC, " + Connection.QuotedName(User), "ending a restore");
		}
		SendAway(Connection, User, Password);
	}

	void TakeRestored(const std::string& Settings, const std::string& User)
	{
		FCautious Connection(Settings);
		if (std::string_view(PQgetvalue(Connection.RunPrepared("SELECT has_database_privilege($1, current_database(), 'CONNECT')", Named(User), "looking through a restored database").get(), 0, 0)) != "f")
		{
			throw FFault("the user of the restore could still change what is looked through");
		}
		// Strata's own, with the triggers that call them, never run: a backup may hold others under these names. They are made
		// again when the database is opened, and the triggers of watched tables with them.
		// review: those that carry a renamed column over are not. They serve servers of the version before, which have no part in
		// a database that is new; what they carried until the backup was made is in both columns
		for (const FOwnFunction& One : OwnFunctions)
		{
			Connection.RunStatement("DROP FUNCTION IF EXISTS public." + One.Name + "() CASCADE", "looking through a restored database");
		}
		const FQueryResult Found = Connection.RunPrepared(FSql(NeverStratas), Named(User), "looking through a restored database");
		std::string All;
		for (int Row = 0; Row < PQntuples(Found.get()); ++Row)
		{
			All += (All.empty() ? "" : ", ") + std::string(PQgetvalue(Found.get(), Row, 0));
		}
		if (!All.empty())
		{
			throw FError("there is something in this backup that Strata never makes (" + All + "): it was not brought back");
		}
		// One table after the other, so that no transaction needs more locks than PostgreSQL has room for; then what is left.
		const FQueryResult Tables = Connection.RunPrepared("SELECT relname FROM pg_class WHERE relkind = 'r' AND relowner = (SELECT oid FROM pg_roles WHERE rolname = $1)", Named(User), "taking over a restored database");
		for (int Row = 0; Row < PQntuples(Tables.get()); ++Row) // untested (always so): REASSIGN OWNED takes them all too, unless they are thousands
		{
			Connection.RunStatement("ALTER TABLE public." + Connection.QuotedName(PQgetvalue(Tables.get(), Row, 0)) + " OWNER TO CURRENT_USER", "taking over a restored database");
		}
		const FSql Name = Connection.QuotedName(User);
		Connection.RunStatement("REASSIGN OWNED BY " + Name + " TO CURRENT_USER; DROP OWNED BY " + Name, "taking over a restored database");
	}

} // namespace Strata::Core
