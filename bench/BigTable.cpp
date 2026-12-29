// Strata on a big table: how long the common things take when a model has
// millions of rows in PostgreSQL.
//
//   strata_bigtable [rows]          (default 1000000)
//
// The connection comes from the environment variable STRATA_TEST_POSTGRES
// (libpq settings, like "host=127.0.0.1 dbname=strata_test user=postgres").
// The rows go in a schema of their own, which is left behind for a look.
#include "Load.h"
#include "Strata/Base.h"
#include "Timing.h"

#include <Strata/Host.h>
#include <Strata/Model.h>
#include <basics/ChildProcess.h>
#include <basics/Text.h>
#include <basics/WithoutThrowing.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <format>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#	include "basics/WindowsNames.h"

#	include <Psapi.h>
#endif

using namespace Strata;

// A journal entry line, more or less: the kind of table that gets big.
struct FBigEntry : TModel<FBigEntry>
{
	STRATA_MODEL_CLASS(FBigEntry)
	static constexpr auto _name = "big.entry";
	static constexpr auto _description = "Entry";

	FChar Name = Char("name").Required();
	FChar Journal = Char("journal").Index();
	FInteger Account = Integer("account").Index();
	FFloat Debit = Float("debit");
	FFloat Credit = Float("credit");
	FDate Day = Date("day").Index();
	FBoolean Reconciled = Boolean("reconciled");
};

STRATA_STATIC_APP(AppBig, "big", "1.0", "")
{
	App.Register<FBigEntry>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "big_entry_user,entries,model_big_entry,base.group_user,1,1,1,1\n");
}

namespace
{
	// The most memory the process has held so far, in megabytes.
	double PeakMemory() noexcept
	{
#ifdef _WIN32
		PROCESS_MEMORY_COUNTERS Counters{};
		GetProcessMemoryInfo(GetCurrentProcess(), &Counters, sizeof(Counters));
		return static_cast<double>(Counters.PeakWorkingSetSize) / (1024.0 * 1024.0);
#else
		return 0;
#endif
	}

	void Report(const char* What, double Took, double Rows)
	{
		if (Rows > 0)
		{
			std::cout << std::format("  {:<58} {:9.2f} s  {:12.0f} rows/s\n", What, Took, Rows / Took);
		}
		else
		{
			std::cout << std::format("  {:<58} {:9.2f} ms\n", What, Took * 1000.0);
		}
		std::cout.flush();
	}

	// What the steps found, for the lines at the end: two runs on as many rows find the same.
	struct FFindings
	{
		int64_t All = 0, InJournal = 0;
		uint32_t PageRows = 0, ByName = 0;
		double PageSum = 0, Balance = 0;
		size_t Journals = 0, Months = 0;
		double AfterLoad = 0, AfterWalk = 0; // the most memory held by then
	};

	FVals ValuesOf(const FEnv& Env, int64_t Number)
	{
		static constexpr std::array<const char*, 8> Journals{{"SALE", "PURCH", "BANK", "CASH", "MISC", "PAY", "TAX", "STOCK"}};
		static const FDateValue Start = FDateValue::Of(2020, 1, 1);
		return Env.Vals({{"name", "ENT/" + std::to_string(Number)},
		                 {"journal", Journals.at(NumberAs<size_t>(Number % 8))},
		                 {"account", Number % 500},
		                 {"debit", Number % 2 != 0 ? static_cast<double>(Number % 1000) + 0.25 : 0.0},
		                 {"credit", Number % 2 != 0 ? 0.0 : static_cast<double>(Number % 1000) + 0.75},
		                 {"day", FValue(Start + (Number % 2000))}});
	}

	void LoadRows(const FEnv& Env, const FBigEntry& Entries, int64_t Rows)
	{
		// One create after another, for comparison.
		const int64_t Singles = std::min<int64_t>(20000, Rows / 10);
		double Began = Seconds();
		for (int64_t Index = 0; Index < Singles; ++Index)
		{
			Base::Create(Entries, ValuesOf(Env, Index));
		}
		Env.Commit();
		Report("create, one at a time", Seconds() - Began, static_cast<double>(Singles));

		// Many at once, 10,000 to a call. Each call has an environment and a transaction of
		// its own: an environment keeps what it has made until it goes away.
		Began = Seconds();
		LoadInChunks("big.entry", Singles, Rows, ValuesOf);
		Report("create, 10,000 to a call (CreateMany)", Seconds() - Began, static_cast<double>(Rows - Singles));
	}

	// Counts rows, reads a page of them, and finds one.
	void FindRows(const FBigEntry& Entries, int64_t Rows, FFindings& Found)
	{
		double Began = Seconds();
		Found.All = Entries.SearchCount(FDomain());
		Report("count every row", Seconds() - Began, 0);
		Began = Seconds();
		Found.InJournal = Entries.SearchCount(FDomain{{.Field = "journal", .OperatorCode = ST_EQ, .Value = "BANK"}, {.Field = "day", .OperatorCode = ST_GE, .Value = "2023-01-01"}});
		Report("count rows of one journal since a day (indexed)", Seconds() - Began, 0);
		Began = Seconds();
		FBigEntry const Page = Entries.Search(FDomain{{.Field = "account", .OperatorCode = ST_EQ, .Value = 42}}.OrderBy("id", true).Limit(80));
		for (const FBigEntry& Entry : Page)
		{
			Found.PageSum += Entry.Debit + Entry.Credit;
		}
		Report("a page of 80 rows of one account, newest first, read", Seconds() - Began, 0);
		Began = Seconds();
		const FBigEntry One = Entries.Search(FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "ENT/" + std::to_string(Rows / 2)}});
		Report("find one row by its name (not indexed)", Seconds() - Began, 0);
		Found.PageRows = Page.Num();
		Found.ByName = One.Num();
	}

	void AddUpRows(const FBigEntry& Entries, FFindings& Found)
	{
		double Began = Seconds();
		auto PerJournal = Entries.ReadGroup(FDomain(), {"journal"}, {"debit:sum", "credit:sum", "__count"});
		Report("totals per journal over every row (ReadGroup)", Seconds() - Began, 0);
		Began = Seconds();
		auto PerMonth = Entries.ReadGroup(FDomain{{.Field = "journal", .OperatorCode = ST_EQ, .Value = "SALE"}}, {"day:month"}, {"credit:sum"});
		Report("one journal's total per month (ReadGroup)", Seconds() - Began, 0);
		Found.Journals = PerJournal.size();
		Found.Months = PerMonth.size();
	}

	// Reads every row in a loop, a batch at a time.
	void WalkRows(const FBigEntry& Entries, FFindings& Found)
	{
		const double Began = Seconds();
		int64_t Walked = 0;
		Entries.ForEachBatch(FDomain(), 50000, [&](FBigEntry& Batch)
		{
			for (const FBigEntry& Entry : Batch)
			{
				Found.Balance += Entry.Debit - Entry.Credit;
			}
			Walked += Batch.Num();
		});
		Report("read two fields of every row in a loop (ForEachBatch)", Seconds() - Began, static_cast<double>(Walked));
	}

	void ChangeRows(const FEnv& Env, const FBigEntry& Entries)
	{
		// A change to a tenth of the table, as one statement.
		double Began = Seconds();
		const FBigEntry Bank = Entries.Search(FDomain{{.Field = "journal", .OperatorCode = ST_EQ, .Value = "BANK"}});
		const int64_t Changed = Bank.Num();
		Bank.Write({{"reconciled", true}});
		Env.Commit();
		Report("search and set one field on an eighth of the rows", Seconds() - Began, static_cast<double>(Changed));

		// The same kind of change, row by row with a different value each, in batches.
		Began = Seconds();
		int64_t Touched = 0;
		Entries.ForEachBatch(FDomain{{.Field = "journal", .OperatorCode = ST_EQ, .Value = "CASH"}}, 20000, [&](FBigEntry& Batch)
		{
			for (const FBigEntry& Entry : Batch)
			{
				Entry.Credit = Entry.Credit + 1.0;
			}
			Touched += Batch.Num();
		});
		Env.Commit();
		Report("change one field row by row on an eighth of the rows", Seconds() - Began, static_cast<double>(Touched));
	}

	void DeleteRows(const FEnv& Env, const FBigEntry& Entries)
	{
		const double Began = Seconds();
		int64_t Removed = 0;
		Entries.ForEachBatch(FDomain{{.Field = "journal", .OperatorCode = ST_EQ, .Value = "MISC"}}, 50000, [&](FBigEntry& Batch)
		{
			Removed += Batch.Num();
			Batch.Unlink();
		});
		Env.Commit();
		Report("delete an eighth of the rows, 50,000 at a time", Seconds() - Began, static_cast<double>(Removed));
	}

	// What another user does while the rows go: makes an entry, changes it, counts them all and reads the newest, over and over.
	struct FOtherWork
	{
		int Rounds = 0;
		double Longest = 0, Altogether = 0; // seconds a round took
		int64_t Wrong = 0;                  // rounds that met a row on its way out
	};

	void WorkOn(st_id User, const std::atomic<bool>& bOver, FOtherWork& Work)
	{
		while (!bOver)
		{
			const double Began = Seconds();
			const Host::FEnvPtr Handle = Host::NewEnvAs(User);
			const FEnv Env(Handle.get());
			const auto Entries = Cast<FBigEntry>(Env["big.entry"]);
			const FRecordset Made = Base::Create(Entries, Env.Vals({{"name", "NEW"}, {"journal", "NEW"}}));
			Base::Write(Made, Env.Vals({{"debit", 1.0}}));
			Env.Commit();
			++Work.Rounds;
			Work.Wrong += Base::SearchCount(Entries, FDomain()) != Work.Rounds ? 1 : 0;
			Work.Wrong += Base::Search(Entries, FDomain().OrderBy("id", true).Limit(1)).Id() != Made.Id() ? 1 : 0;
			const double Took = Seconds() - Began;
			Work.Longest = std::max(Work.Longest, Took);
			Work.Altogether += Took;
		}
	}

	// Every row that is left, deleted by a person: gone at once, and removed in the background while another one works.
	void DeleteInBackground(st_id User)
	{
		double Began = Seconds();
		int64_t Removed = 0;
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(User);
			const FEnv Env(Handle.get());
			const FRecordset All = Base::Search(Env["big.entry"], FDomain());
			Removed = All.Num();
			Base::Unlink(All);
			Env.Commit();
		}
		Report("delete all that is left as a user: marked, gone for all", Seconds() - Began, static_cast<double>(Removed));
		std::atomic<bool> bOver{false};
		FOtherWork Other;
		std::thread Worker([&]
		{
			try
			{
				WorkOn(User, bOver, Other);
			}
			catch (const std::exception& Problem)
			{
				std::cout << "the other user was stopped: " << Problem.what() << "\n";
			}
		});
		Began = Seconds();
		std::string Problems;
		Host::RunDueJobs(Problems);
		const double Took = Seconds() - Began;
		bOver = true;
		Worker.join();
		Report("their removal by the job, while another user works", Took, static_cast<double>(Removed));
		std::cout << std::format("  the other user: {} rounds of work, {:.0f} ms each, {:.0f} ms the longest, {} that met a row on its way out{}{}\n", Other.Rounds,
		                         Other.Altogether * 1000.0 / std::max(1, Other.Rounds), Other.Longest * 1000.0, Other.Wrong, Problems.empty() ? "" : "; the job: ", Problems);
	}

	void Measure(int64_t Rows)
	{
		auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		const auto Entries = Cast<FBigEntry>(Env["big.entry"]);
		FFindings Found;
		LoadRows(Env, Entries, Rows);
		Found.AfterLoad = PeakMemory();
		FindRows(Entries, Rows, Found);
		AddUpRows(Entries, Found);
		Env.Commit();
		WalkRows(Entries, Found);
		Found.AfterWalk = PeakMemory();
		ChangeRows(Env, Entries);
		DeleteRows(Env, Entries);
		DeleteInBackground(Env.Ref("base.user_admin").Id());
		std::cout << std::format("  rows {}, in BANK since 2023: {}, page {} rows ({:.2f}), by name {}, journals {}, months {}, balance {:.2f}\n", Found.All,
		                         Found.InJournal, Found.PageRows, Found.PageSum, Found.ByName, Found.Journals, Found.Months, Found.Balance);
		std::cout << std::format("  most memory held: {:.0f} MB after loading, {:.0f} MB after reading every row\n", Found.AfterLoad, Found.AfterWalk);
	}

	// Opens a schema of its own and measures there, as the program's words say; what the program ends with.
	int MeasureAsAsked(const std::vector<std::string>& Words)
	{
		const Host::FProgramRun Run;
		const int64_t Rows = Words.size() > 1 ? Core::WholeNumber(Words.at(1)).value_or(0) : 1000000;
		const std::string Settings = Core::EnvironmentValue("STRATA_TEST_POSTGRES");
		if (Settings.empty() || Rows < 1000)
		{
			std::cout << "set STRATA_TEST_POSTGRES to libpq connection settings; rows must be 1000 or more\n";
			return 2;
		}
		const std::string Schema = SchemaOfThisRun("strata_big_");
		if (!OpenWithApps(Settings, Schema, {&AppBig}, "big"))
		{
			return 1;
		}
		std::cout << std::format("big.entry with {} rows, in PostgreSQL (schema {})\n", Rows, Schema);
		return MeasureAndClose([Rows]
		{ Measure(Rows); });
	}
} // namespace

int main(int ArgCount, const char* const* Args)
{
	int Ended = 1;
	Core::WithoutThrowing("measuring", [&]
	{ Ended = MeasureAsAsked(Core::WordsOfThisProgram(ArgCount, Args)); });
	return Ended;
}
