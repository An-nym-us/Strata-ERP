// The databases of a PostgreSQL server (PostgresDatabases.h).
#include "storage/PostgresDatabases.h"
#include "Strata/Sdk.h"

#include "basics/Text.h"
#include "storage/PostgresConnection.h"

namespace Strata::Core
{

	bool IsStrataDatabase(const std::string& Settings)
	{
		FPostgresConnection Connection(Settings);
		const FQueryResult Found = Connection.RunPrepared("SELECT 1 FROM pg_catalog.pg_class c JOIN pg_catalog.pg_namespace n ON n.oid = c.relnamespace WHERE c.relname = 'strata_app' AND n.nspname = 'public'", FParams(), "looking into a database");
		return PQntuples(Found.get()) > 0;
	}

	namespace
	{
		// Whether a table of Strata's is there, written as QuotedName writes it, with its schema.
		bool HasTable(FPostgresConnection& Connection, const FSql& Table)
		{
			FParams Named;
			Named.Push(std::string(Table.Text()));
			return !PQgetisnull(Connection.RunPrepared("SELECT to_regclass($1)", Named, "looking for a table").get(), 0, 0);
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
		// review: a failure is taken for a removal only when the row is gone or so marked; any other is thrown again, as it came.
		std::optional<int64_t> SizeOfDatabase(FPostgresConnection& Connection, int64_t Number)
		{
			FParams Params;
			Params.Push(std::to_string(Number));
			try
			{
				const FQueryResult Size = Connection.RunPrepared("SELECT pg_catalog.pg_database_size($1::oid)", Params, "reading the size of a database");
				if (PQgetisnull(Size.get(), 0, 0)) // untested (never so): its files went between the listing and now, which no test makes
				{
					return std::nullopt;
				}
				return WholeNumber(PQgetvalue(Size.get(), 0, 0)).value_or(0);
			}
			catch (const FError&)
			{
				const std::exception_ptr First = std::current_exception();
				bool bKept = true;
				try
				{
					// untested (always so; > as >=): only a database that is being removed at the moment its files are counted is not kept
					bKept = PQntuples(Connection.RunPrepared("SELECT 1 FROM pg_catalog.pg_database WHERE oid = $1::oid AND datconnlimit <> -2", Params, "listing the databases").get()) > 0;
				}
				catch (const FError&) // untested: only when the connection fails between the two; the first error is the one to tell
				{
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
		for (int Row = 0; Row < PQntuples(Found.get()); ++Row)
		{
			const int64_t Number = WholeNumber(PQgetvalue(Found.get(), Row, 1)).value_or(0);
			if (PQgetvalue(Found.get(), Row, 2)[0] == 't')
			{
				Out.push_back({PQgetvalue(Found.get(), Row, 0), Number, 0, true});
			}
			else if (const std::optional<int64_t> Size = SizeOfDatabase(Connection, Number)) // untested (always so): only a database being removed has none
			{
				Out.push_back({PQgetvalue(Found.get(), Row, 0), Number, *Size});
			}
		}
		return Out;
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
		                                                      FSql(" WHERE key = 'database.files_before'), ") + Setting + FSql(" WHERE key = 'database.files_home')"),
		                                                  Named, "reading where the files are");
		const auto Text = [&](int Column)
		{ return std::string(PQgetvalue(Found.get(), 0, Column)); };
		return FFilesPlace{Text(1), Text(2), Text(3), Text(0)};
	}

	bool IsDatabaseName(const std::string& Settings, const std::string& Name)
	{
		FPostgresConnection Connection(Settings);
		FParams Params;
		Params.Push(Name);
		return PQntuples(Connection.RunPrepared("SELECT 1 FROM pg_catalog.pg_database WHERE lower(datname) = lower($1)", Params, "looking for a database").get()) > 0;
	}

	// review: a role is reached through every role it is a member of, however far down (pg_has_role 'MEMBER'); making roles
	// is counted since a role that makes roles may give itself the rights below on PostgreSQL before 16
	bool ReachesServerComputer(const std::string& Settings)
	{
		FPostgresConnection Connection(Settings);
		return PQntuples(Connection
		                     .RunPrepared("SELECT 1 FROM pg_catalog.pg_roles WHERE pg_catalog.pg_has_role(current_user, oid, 'MEMBER') AND (rolsuper OR rolcreaterole OR "
		                                  "rolname IN ('pg_execute_server_program', 'pg_read_server_files', 'pg_write_server_files')) LIMIT 1",
		                                  FParams(), "asking who the user is")
		                     .get()) > 0;
	}

	void MakeDatabase(const std::string& Settings, const std::string& Name, const std::string& Source)
	{
		FPostgresConnection Connection(Settings);
		if (!Source.empty())
		{
			EndConnections(Connection, Source);
		}
		FSql Statement = "CREATE DATABASE " + Connection.QuotedName(Name) + " ENCODING 'UTF8' TEMPLATE " + Connection.QuotedName(Source.empty() ? "template0" : Source);
		// untested (always so): the version, as the tests run on PostgreSQL 17 or later
		if (Source.empty() && WholeNumber(PQgetvalue(Connection.RunPrepared("SHOW server_version_num", FParams(), "asking the server's version").get(), 0, 0)).value_or(0) >= 170000)
		{
			// Unicode's own capitals and small letters, whatever language the server was set up with: with none (C) only A to Z
			// have them, and a search that ignores capitals misses Café for CAFÉ (problem 384). Sorting stays by code, as Odoo's.
			// A copy keeps what its source has.
			Statement += FSql(" LOCALE_PROVIDER builtin BUILTIN_LOCALE 'C.UTF-8'");
		}
		Connection.RunStatement(Statement, "making a database");
	}

	bool KnowsUnicodeCapitals(const std::string& Settings)
	{
		FPostgresConnection Connection(Settings);
		return std::string_view(PQgetvalue(Connection.RunPrepared("SELECT lower(U&'\\00C9') = U&'\\00E9'", FParams(), "asking how capitals are told").get(), 0, 0)) == "t";
	}

	// review: a connection that comes back between the end of the connections and the DROP (a pool's, another server's) makes
	// the DROP fail after PostgreSQL waited five seconds for it to go. It is ended in a round of its own, again as long as the
	// round before ended somebody, three more at the most. Nothing is changed beforehand that a crash could leave behind.
	void RemoveDatabase(const std::string& Settings, const std::string& Name)
	{
		FPostgresConnection Connection(Settings);
		// A database that another holds for long (a copy made from it) is not waited for without end. Whether the program is
		// still there is not asked (client_connection_check_interval): a DROP ended in the middle leaves the database half removed.
		Connection.RunStatement("SET lock_timeout = '30s'", "removing a database");
		const FSql Drop = "DROP DATABASE IF EXISTS " + Connection.QuotedName(Name);
		for (int Round = 0;; ++Round)
		{
			const bool bEndedSomebody = EndConnections(Connection, Name) > 0;
			const bool bLastRound = Round == 3; // untested: a connection that comes back in every round, before the DROP, cannot be made on purpose
			// 55006, in use: by somebody who came back, or whom this user may not end (another user, a prepared transaction)
			if (Connection.RunStatementUnless(Drop, bEndedSomebody && !bLastRound ? "55006" : "", "removing a database"))
			{
				return;
			}
		}
	}

	void RenameDatabase(const std::string& Settings, const std::string& Name, const std::string& To)
	{
		FPostgresConnection Connection(Settings);
		Connection.RunStatement("ALTER DATABASE " + Connection.QuotedName(Name) + " RENAME TO " + Connection.QuotedName(To), "naming a database");
	}

	FDatabasesLock::FDatabasesLock(const std::string& Settings)
		: Connection(std::make_unique<FPostgresConnection>(Settings))
	{
		const FQueryResult Got = Connection->RunPrepared("SELECT pg_try_advisory_lock(hashtext('strata databases'), hashtext(current_user))::int", FParams(), "taking the turn to change databases");
		if (WholeNumber(PQgetvalue(Got.get(), 0, 0)).value_or(0) != 1)
		{
			throw FError("another server of this PostgreSQL is making, copying or removing a database at this moment: try again when it is done");
		}
	}

	FDatabasesLock::~FDatabasesLock()
	{ // not only with the connection, whose end PostgreSQL notices a moment later: the next piece of work may come at once
		(void)Connection->TryStatement("SELECT pg_advisory_unlock(hashtext('strata databases'), hashtext(current_user))");
	}

} // namespace Strata::Core
