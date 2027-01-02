// What a version of Strata left behind is taken by this one: the settings file and the small database kept of each release
// (tests/versions/<version>, made by node tools/versions.mjs --release).
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "server/ServerSettings.h"

#include <libpq-fe.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	std::string KeptText(const std::filesystem::path& File)
	{
		std::ifstream In(File, std::ios::binary);
		const std::string Text{std::istreambuf_iterator<char>(In), {}};
		CHECK(!Text.empty()); // a release without it watches nothing
		return Text;
	}

	// The database the tests use, as a person at PostgreSQL's own program has it: the statements of a release are run as they are.
	class FPlainDatabase
	{
	public:
		FPlainDatabase(const FPlainDatabase&) = delete;
		FPlainDatabase& operator=(const FPlainDatabase&) = delete;
		FPlainDatabase(FPlainDatabase&&) = delete;
		FPlainDatabase& operator=(FPlainDatabase&&) = delete;
		~FPlainDatabase() = default;
		FPlainDatabase() noexcept(false)
		{
			CHECK_EQ(PQstatus(Connection.get()), CONNECTION_OK);
			Do("SET client_min_messages TO warning; CREATE EXTENSION IF NOT EXISTS pg_trgm SCHEMA public");
		}
		// The first column of the last statement's rows, a line each.
		[[nodiscard]] std::string Ask(const std::string& Statements) const
		{
			const std::unique_ptr<PGresult, decltype(&PQclear)> Result(PQexec(Connection.get(), Statements.c_str()), &PQclear);
			CHECK_EQ(std::string(PQresultErrorMessage(Result.get())), std::string());
			std::string Out;
			for (int Row = 0; Row < PQntuples(Result.get()); ++Row)
			{
				Out += std::string(PQgetvalue(Result.get(), Row, 0)) + "\n";
			}
			return Out;
		}
		void Do(const std::string& Statements) const
		{
			CHECK_EQ(Ask(Statements), std::string());
		}

	private:
		std::unique_ptr<PGconn, decltype(&PQfinish)> Connection{PQconnectdb(Program().Postgres.c_str()), &PQfinish};
	};

	// What people wrote: the names of these models' records, by model.
	constexpr auto Written = std::to_array<std::pair<const char*, const char*>>({{"res.partner", "res_partner"}, {"sale.order", "sale_order"}, {"sale.order.line", "sale_order_line"}, {"project.project", "project_project"}, {"project.task", "project_task"}, {"helpdesk.ticket", "helpdesk_ticket"}, {"ir.filters", "ir_filters"}});

	// Opens the database of a release with this program, which upgrades it, and looks for all that was in it.
	void OpenKept(const std::string& Statements)
	{
		const std::string Storage = FreshSchema("kept");
		const std::string Schema = Storage.substr(Storage.find('[') + 1, Storage.find(']') - Storage.find('[') - 1);
		std::map<std::string, std::string> Names;
		{
			const FPlainDatabase Plain;
			Plain.Do("CREATE SCHEMA \"" + Schema + "\"; SET search_path TO \"" + Schema + "\"");
			Plain.Do(Statements);
			for (const auto& [Model, Table] : Written)
			{
				Names[Model] = Plain.Ask(std::string("SELECT name FROM ") + Table + " ORDER BY id");
				CHECK(Has(Names[Model], "\n")); // there is something to lose
			}
			Names["total"] = Plain.Ask("SELECT sum(price)::float8 FROM sale_order_line");
			// The administrator chose words of their own, and works no Friday afternoon: one of the ten stretches is gone.
			Plain.Do("UPDATE mail_template SET subject = 'Done!', write_uid = 2 WHERE id = 2; DELETE FROM resource_calendar_attendance WHERE id = (SELECT max(id) FROM resource_calendar_attendance)");
			CHECK_EQ(Plain.Ask("SELECT count(*) FROM sale_order WHERE validity_date IS NULL"), "2\n");
		}
		std::string Why;
		CHECK(Start(Storage));
		std::vector<Host::FAppProblem> Problems;
		CHECK(Host::CheckApps("", Problems, Why));
		for (const Host::FAppProblem& Problem : Problems)
		{
			Fail(__FILE__, __LINE__, Problem.App + ": " + Problem.Text);
		}
		auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		const FContextScope All = Env.WithContext({{"active_test", false}}); // the archived ones too
		for (const auto& [Model, Table] : Written)
		{
			std::string Now;
			for (const FRecordset&& Record : Base::Search(Env[Model], FDomain{}.OrderBy("id")))
			{
				Now += std::string(Record.Get("name").AsStr()) + "\n";
			}
			CHECK_EQ(Now, Names[Model]);
		}
		double Total = 0;
		for (const FRecordset&& Order : Base::Search(Env["sale.order"], FDomain{}))
		{
			Total += Order.Get("total_amount").AsFloat();
		}
		CHECK_EQ(Total, std::stod(Names["total"]));
		CHECK_EQ(std::string(Env["mail.template"].Browse({2}).Get("subject").AsStr()), "Done!");                                            // 1125
		CHECK_EQ(Env.Ref("resource.resource_calendar_std").Related("attendance_ids").Num(), 9U);                                            // 1123: not ten more
		CHECK_EQ(Base::SearchCount(Env["sale.order"], FDomain{{.Field = "validity_date", .OperatorCode = ST_NE, .Value = FValue()}}), 0); // 1124: left empty, not new
	}

	void WholeVersionTestsEach()
	{
		for (const auto& Folder : std::filesystem::directory_iterator(STRATA_SOURCE_DIR "/tests/versions"))
		{
			const std::string Version = Folder.path().filename().string();
			Run(("versions: every setting of " + Version + " still means something, and a server takes that day's file").c_str(), [&]
			{
				std::vector<std::string> Left;
				std::vector<std::string> Warnings;
				const std::string File = (Folder.path() / "strata.conf").string();
				const Server::FServerSettings Settings = Server::ReadServerSettings({"-c", File}, "", [](const char*)
				{ return std::string(); }, Left, Warnings);
				CHECK_EQ(Settings.Port, 8700);
				for (const std::string& Warning : Warnings)
				{
					if (!Has(Warning, " is deprecated and goes in Strata "))
					{
						Fail(File.c_str(), 0, Warning);
					}
				}
				CHECK(Left.empty());
			});
			Run(("versions: a database of " + Version + " opens with all that was in it").c_str(), [&]
			{
				const std::string Statements = KeptText(Folder.path() / "database.sql");
				if (OnPostgres())
				{
					OpenKept(Statements);
				}
			});
		}
	}
} // namespace

extern const FArea WholeVersionTests;
constinit const FArea WholeVersionTests("versions", {}, WholeVersionTestsEach);
