// Strata at work on records it already holds: what the code of an app costs, as opposed to
// what the database costs (bench/BigTable.cpp measures that). Method calls, a rule run for
// each record, filtered, sorted, totals, and a stored computed field following a change.
// bench/odoo/bench_ops.py does the same steps with Odoo.
//
//   strata_ops [records]          (default 100000)
//
// The connection comes from the environment variable STRATA_TEST_POSTGRES, as for
// strata_bigtable. The records go in a schema of their own, which is left behind for a look.
#include "Load.h"
#include "Timing.h"

#include <Strata/Host.h>
#include <Strata/Model.h>
#include <basics/ChildProcess.h>
#include <basics/Text.h>
#include <basics/WithoutThrowing.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <iostream>
#include <string>
#include <vector>

volatile int64_t GSink;
volatile double GFsink;

using namespace Strata;

namespace OpsKeys
{
	inline constexpr TField<double> Debit{"debit"}; // the field the total is taken of
} // namespace OpsKeys

// An entry with a balance the framework keeps: the same model as bench/odoo/ops_entry.
struct FOpsEntry : TModel<FOpsEntry>
{
	STRATA_MODEL_CLASS(FOpsEntry)
	static constexpr auto _name = "ops.entry";
	static constexpr auto _description = "Entry";

	FChar Name = Char("name").Required();
	FInteger Account = Integer("account");
	FFloat Debit = Float("debit");
	FFloat Credit = Float("credit");
	FFloat Balance = Float("balance").Compute("ops_compute_balance").Depends({"debit", "credit"}).Store();

	STRATA_METHOD("ops_compute_balance", ComputeBalance)
	void ComputeBalance_Implementation()
	{
		for (const FOpsEntry& Entry : *this)
		{
			Entry.Balance = Entry.Debit - Entry.Credit;
		}
	}

	// A method only this app defines.
	STRATA_METHOD("ops_once", Once)
	int64_t Once_Implementation(int64_t Value) noexcept(false) // as every method: one that extends it may throw
	{
		return Value + 1;
	}

	// A method the two apps below extend.
	STRATA_METHOD("ops_bump", Bump)
	int64_t Bump_Implementation(int64_t Value) noexcept(false)
	{
		return Value + 1;
	}

	// A rule about one record, from three of its fields.
	STRATA_METHOD("ops_weight", Weight)
	double Weight_Implementation()
	{
		return Debit - Credit + static_cast<double>(Account);
	}
};

struct FOpsEntryTwo : TModel<FOpsEntryTwo>
{
	STRATA_MODEL_CLASS(FOpsEntryTwo)
	static constexpr auto _inherit = "ops.entry";

	STRATA_METHOD("ops_bump", Bump)
	int64_t Bump_Implementation(FSuper Super, int64_t Value)
	{
		const int64_t Before = Super(Value);
		return Before + 1;
	}
};

struct FOpsEntryThree : TModel<FOpsEntryThree>
{
	STRATA_MODEL_CLASS(FOpsEntryThree)
	static constexpr auto _inherit = "ops.entry";

	STRATA_METHOD("ops_bump", Bump)
	int64_t Bump_Implementation(FSuper Super, int64_t Value)
	{
		const int64_t Before = Super(Value);
		return Before + 1;
	}
};

STRATA_STATIC_APP(OpsOne, "ops1", "1.0", "")
{
	App.Register<FOpsEntry>();
}
STRATA_STATIC_APP(OpsTwo, "ops2", "1.0", "ops1")
{
	App.Register<FOpsEntryTwo>();
}
STRATA_STATIC_APP(OpsThree, "ops3", "1.0", "ops2")
{
	App.Register<FOpsEntryThree>();
}

namespace
{
	void Report(const char* What, double Nanoseconds)
	{
		std::cout << std::format("  {:<66} {:12.1f} ns\n", What, Nanoseconds) << std::flush;
	}

	// What the steps found, for the line at the end: two runs on as many records find the same.
	struct FFindings
	{
		double Loaded = 0, Total = 0;
		uint32_t Kept = 0;
		st_id First = 0;
	};

	void LoadEntries(int64_t Rows)
	{
		LoadInChunks("ops.entry", 0, Rows, [](const FEnv& Chunk, int64_t Number)
		{
			return Chunk.Vals({{"name", "ENT/" + std::to_string(Number)},
			                   {"account", Number % 500},
			                   {"debit", static_cast<double>((Number * 7919) % 1000) + 0.25},
			                   {"credit", static_cast<double>(Number % 300) + 0.75}});
		});
	}

	// Method calls on one record.
	void MeasureCalls(FOpsEntry& One)
	{
		constexpr uint64_t Calls = 2'000'000;
		Report("call a method on a record", NsPer(Calls, [&](uint64_t Count)
		{
			int64_t Value = 0;
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				Value = One.Once(Value);
			}
			GSink = Value;
		}));
		Report("call a method three apps define, each calling the one before", NsPer(Calls, [&](uint64_t Count)
		{
			int64_t Value = 0;
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				Value = One.Bump(Value);
			}
			GSink = Value;
		}));
	}

	// Loops over the records that read their fields.
	void MeasureReads(FOpsEntry& Found, uint64_t CallCount)
	{
		Report("read one field of each record in a loop, per record", NsPer(CallCount, [&](uint64_t)
		{
			double Sum = 0;
			for (const FOpsEntry& Entry : Found)
			{
				Sum += Entry.Debit;
			}
			GFsink = Sum;
		}));
		Report("run a rule on each record (a method reading 3 fields), per record", NsPer(CallCount, [&](uint64_t)
		{
			double Sum = 0;
			for (const FOpsEntry& Entry : Found)
			{
				Sum += Entry.Weight();
			}
			GFsink = Sum;
		}));
	}

	// What picks, orders and adds up records with one call.
	void MeasureListWork(FOpsEntry& Found, uint64_t CallCount, FFindings& Findings)
	{
		Report("filtered: keep the records a test says yes to, per record", NsPer(CallCount, [&](uint64_t)
		{
			Findings.Kept = Found.Filtered([](FOpsEntry& Entry)
			{ return Entry.Debit > 500.0; })
			                    .Num();
		}));
		Report("sorted: put the records in the order of a field, per record", NsPer(CallCount, [&](uint64_t)
		{
			Findings.First = Found.Sorted([](FOpsEntry& Entry)
			{ return Entry.Debit.Get(); })[0]
			                     .Id();
		}));
		Report("total of one field over the records, per record", NsPer(CallCount, [&](uint64_t)
		{
			Findings.Total = Found.Sum(OpsKeys::Debit);
		}));
	}

	void MeasureChanges(const FEnv& Env, const FOpsEntry& Entries, const FOpsEntry& Found, uint64_t CallCount)
	{
		// A change on every record in one call: the stored balance follows, and all of it is saved.
		double Began = Seconds();
		Found.Write({{"credit", 1.0}});
		Env.Commit();
		Report("one write to every record, computed field follows, saved; per record", (Seconds() - Began) * 1e9 / static_cast<double>(CallCount));

		// A different change for each record, in a loop: the balance follows each, and all of it is saved.
		const auto Some = NumberAs<uint32_t>(std::min<uint64_t>(20000, CallCount));
		FOpsEntry const Part = Entries.Search(FDomain().OrderBy("id").Limit(Some));
		Began = Seconds();
		for (const FOpsEntry& Entry : Part)
		{
			Entry.Debit = Entry.Debit + 1.0;
		}
		Env.Commit();
		Report("change each record in a loop, computed field follows, saved; per record", (Seconds() - Began) * 1e9 / static_cast<double>(Some));
	}

	void Measure(int64_t Rows)
	{
		LoadEntries(Rows);
		auto Handle = Host::NewEnv();
		const FEnv Env(Handle.get());
		const auto Entries = Cast<FOpsEntry>(Env["ops.entry"]);
		FOpsEntry Found = Entries.Search(FDomain().OrderBy("id"));
		const uint64_t CallCount = Found.Num();
		FFindings Findings;
		// Everything the steps below read is brought into memory first: they time the work, not the fetching.
		for (const FOpsEntry& Entry : Found)
		{
			Findings.Loaded += Entry.Debit + Entry.Credit + static_cast<double>(Entry.Account) + Entry.Balance;
		}
		auto One = Cast<FOpsEntry>(Found[0]);
		MeasureCalls(One);
		MeasureReads(Found, CallCount);
		MeasureListWork(Found, CallCount, Findings);
		MeasureChanges(Env, Entries, Found, CallCount);
		double Balance = 0;
		for (const FOpsEntry& Entry : Entries.Search(FDomain().OrderBy("id")))
		{
			Balance += Entry.Balance;
		}
		std::cout << std::format("  loaded {:.2f}, kept {}, first {}, total {:.2f}, balance after the changes {:.2f}\n", Findings.Loaded, Findings.Kept, Findings.First, Findings.Total, Balance);
	}

	// Opens a schema of its own and measures there, as the program's words say; what the program ends with.
	int MeasureAsAsked(const std::vector<std::string>& Words)
	{
		const Host::FProgramRun Run;
		const int64_t Rows = Words.size() > 1 ? Core::WholeNumber(Words.at(1)).value_or(0) : 100000;
		const std::string Settings = Core::EnvironmentValue("STRATA_TEST_POSTGRES");
		if (Settings.empty() || Rows < 1000)
		{
			std::cout << "set STRATA_TEST_POSTGRES to libpq connection settings; records must be 1000 or more\n";
			return 2;
		}
		const std::string Schema = SchemaOfThisRun("strata_ops_");
		if (!OpenWithApps(Settings, Schema, {&OpsOne, &OpsTwo, &OpsThree}, "ops3"))
		{
			return 1;
		}
		std::cout << std::format("ops.entry with {} records, in PostgreSQL (schema {}); each line is the quickest of five\n", Rows, Schema);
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
