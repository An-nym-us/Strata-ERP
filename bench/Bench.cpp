// Measures what the runtime composition costs against plain C++.
#include "Timing.h"

#include <cstdint>

#include <Strata/Base.h>
#include <Strata/Host.h>
#include <Strata/Model.h>
#include <Strata/Sdk.h>

#include <basics/Crypto.h>
#include <basics/WithoutThrowing.h>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

volatile int64_t GSink;
volatile double GFsink;

using namespace Strata;

namespace BenchKeys
{
	inline constexpr TMethod<int64_t(int64_t)> Bump{"bench_bump"};
	inline constexpr TField<double> Amount{"amount"};
} // namespace BenchKeys

// The same three levels, with the model declared as classes.
struct FBenchThing : TModel<FBenchThing>
{
	STRATA_MODEL_CLASS(FBenchThing)
	static constexpr auto _name = "bench.thing";

	FChar Name = Char("name");
	FFloat Amount = Float("amount").Default(0.0);

	STRATA_METHOD("bench_bump_class", Bump)
	int64_t Bump_Implementation(int64_t Value) noexcept(false) // as every method: one that extends it may throw
	{
		return Value + 1;
	}
};

struct FBenchThingTwo : TModel<FBenchThingTwo>
{
	STRATA_MODEL_CLASS(FBenchThingTwo)
	static constexpr auto _inherit = "bench.thing";

	STRATA_METHOD("bench_bump_class", Bump)
	int64_t Bump_Implementation(FSuper Super, int64_t Value)
	{
		const int64_t Before = Super(Value);
		return Before + 1;
	}
};

struct FBenchThingThree : TModel<FBenchThingThree>
{
	STRATA_MODEL_CLASS(FBenchThingThree)
	static constexpr auto _inherit = "bench.thing";

	STRATA_METHOD("bench_bump_class", Bump)
	int64_t Bump_Implementation(FSuper Super, int64_t Value)
	{
		const int64_t Before = Super(Value);
		return Before + 1;
	}
};

STRATA_STATIC_APP(BenchOne, "bench1", "1.0", "")
{
	App.Register<FBenchThing>();
	App.Model("bench.item").Field("name", Char()).Field("amount", Float().Default(0.0)).Method(BenchKeys::Bump, [](TCall<int64_t(int64_t)>&, int64_t Value)
	{
		return Value + 1;
	});
}
STRATA_STATIC_APP(BenchTwo, "bench2", "1.0", "bench1")
{
	App.Register<FBenchThingTwo>();
	App.Extend("bench.item").Method(BenchKeys::Bump, [](TCall<int64_t(int64_t)>& Self, int64_t Value)
	{ return Self.Super(Value) + 1; });
}
STRATA_STATIC_APP(BenchThree, "bench3", "1.0", "bench2")
{
	App.Register<FBenchThingThree>();
	App.Extend("bench.item").Method(BenchKeys::Bump, [](TCall<int64_t(int64_t)>& Self, int64_t Value)
	{ return Self.Super(Value) + 1; });
}

namespace
{
	// The plain C++ equivalent: a virtual method, and three levels that call their base.
	struct FV0
	{
		FV0() = default;
		virtual ~FV0() = default;
		FV0(const FV0&) = delete;
		FV0& operator=(const FV0&) = delete;
		FV0(FV0&&) = delete;
		FV0& operator=(FV0&&) = delete;
		virtual int64_t Bump(int64_t Value) noexcept;
	};
} // namespace
int64_t FV0::Bump(int64_t Value) noexcept
{
	return Value + 1;
}
namespace
{
	struct FV1 : FV0
	{
		FV1() = default;
		FV1(const FV1&) = delete;
		FV1& operator=(const FV1&) = delete;
		FV1(FV1&&) = delete;
		FV1& operator=(FV1&&) = delete;
		~FV1() override = default;
		int64_t Bump(int64_t Value) noexcept override;
	};
} // namespace
int64_t FV1::Bump(int64_t Value) noexcept
{
	return FV0::Bump(Value) + 1;
}
namespace
{
	struct FV2 : FV1
	{
		FV2() = default;
		FV2(const FV2&) = delete;
		FV2& operator=(const FV2&) = delete;
		FV2(FV2&&) = delete;
		FV2& operator=(FV2&&) = delete;
		~FV2() override = default;
		int64_t Bump(int64_t Value) noexcept override;
	};
} // namespace
int64_t FV2::Bump(int64_t Value) noexcept
{
	return FV1::Bump(Value) + 1;
}

#ifdef _MSC_VER
#	define NOINLINE __declspec(noinline)
#else
#	define NOINLINE __attribute__((noinline))
#endif
namespace
{
	NOINLINE std::unique_ptr<FV0> MakeVirtual(int Levels)
	{
		if (Levels == 3)
		{
			return std::make_unique<FV2>();
		}
		return std::make_unique<FV0>();
	}
} // namespace

constexpr uint64_t CallCount = 20'000'000;

namespace
{
	// Times Body(Count), which makes that many calls, and prints what one took. Each body has the loop itself: a call handed
	// in from outside costs as much again as a method call.
	template <class F>
	void ReportCalls(const char* What, uint64_t Calls, const F& Body)
	{
		std::cout << std::format("  {:<40} {:7.2f} ns\n", What, NsPer(Calls, Body));
	}

	// Methods against virtual ones. `BenchEnv` has one implementation of each method, `Env3` three that call one another.
	void MeasureCalls(const FEnv& BenchEnv, const FEnv& Env3)
	{
		FRecordset RecordOfOneClass = Base::Create(BenchEnv["bench.item"], BenchEnv.Vals({{"name", "x"}}));
		FRecordset RecordOfThreeClasses = Base::Create(Env3["bench.item"], Env3.Vals({{"name", "x"}}));
		auto VirtualOfOneClass = MakeVirtual(1);
		auto VirtualOfThreeClasses = MakeVirtual(3);
		std::cout << std::format("method calls (best of 5, {} calls each)\n", CallCount);
		ReportCalls("C++ virtual call", CallCount, [&](uint64_t Count)
		{
			int64_t Value = 0;
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				Value = VirtualOfOneClass->Bump(Value);
			}
			GSink = Value;
		});
		ReportCalls("Strata method, one implementation", CallCount, [&](uint64_t Count)
		{
			int64_t Value = 0;
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				Value = BenchKeys::Bump(RecordOfOneClass, Value);
			}
			GSink = Value;
		});
		ReportCalls("C++ virtual, 3 levels calling the base", CallCount, [&](uint64_t Count)
		{
			int64_t Value = 0;
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				Value = VirtualOfThreeClasses->Bump(Value);
			}
			GSink = Value;
		});
		ReportCalls("Strata method, 3 apps chained by super", CallCount, [&](uint64_t Count)
		{
			int64_t Value = 0;
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				Value = BenchKeys::Bump(RecordOfThreeClasses, Value);
			}
			GSink = Value;
		});
	}

	// The same methods written in model classes, and called by a name known only when it runs.
	void MeasureOtherCalls(const FEnv& BenchEnv, const FEnv& Env3)
	{
		auto Thing = Cast<FBenchThing>(Base::Create(Env3["bench.thing"], Env3.Vals({{"name", "x"}})));
		ReportCalls("the same, written as 3 model classes", CallCount, [&](uint64_t Count)
		{
			int64_t Value = 0;
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				Value = Thing.Bump(Value);
			}
			GSink = Value;
		});
		auto Single = Cast<FBenchThing>(Base::Create(BenchEnv["bench.thing"], BenchEnv.Vals({{"name", "x"}})));
		ReportCalls("model class method, one implementation", CallCount, [&](uint64_t Count)
		{
			int64_t Value = 0;
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				Value = Single.Bump(Value);
			}
			GSink = Value;
		});
		FRecordset Record = Base::Create(BenchEnv["bench.item"], BenchEnv.Vals({{"name", "x"}}));
		ReportCalls("Strata call by name (dynamic arguments)", CallCount / 10, [&](uint64_t Count)
		{
			int64_t Value = 0;
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				Value = Record.CallDynamic("bench_bump", {FValue(Value)}).AsInt();
			}
			GSink = Value;
		});
	}

	void MeasureFields(const FEnv& BenchEnv)
	{
		constexpr uint32_t RecordCount = 200'000;
		const double StartedAt = Seconds();
		std::vector<st_id> Ids;
		std::vector<double> Plain;
		for (uint32_t Index = 0; Index < RecordCount; ++Index)
		{
			FVals Vals = BenchEnv.Vals();
			Vals.Set(BenchKeys::Amount, static_cast<double>(Index % 100));
			Ids.push_back(Base::Create(BenchEnv["bench.item"], Vals).Id());
			Plain.push_back(static_cast<double>(Index % 100));
		}
		const double CreateNs = (Seconds() - StartedAt) * 1e9 / RecordCount;
		FRecordset All = BenchEnv["bench.item"].Browse(Ids.data(), RecordCount);

		std::cout << std::format("\nfield access over {} records\n", RecordCount);
		std::cout << std::format("  create one record (in-memory store)      {:7.1f} ns\n", CreateNs);
		double Elapsed = NsPer(RecordCount, [&](uint64_t Count)
		{
			double Sum = 0;
			for (uint32_t Index = 0; Index < Count; ++Index)
			{
				Sum += All[Index].Get(BenchKeys::Amount);
			}
			GFsink = Sum;
		});
		std::cout << std::format("  read one field of one record             {:7.2f} ns\n", Elapsed);
		const auto Things = Cast<FBenchThing>(BenchEnv["bench.thing"]);
		for (uint32_t Index = 0; Index < RecordCount; ++Index)
		{
			Things.Create({{"amount", static_cast<double>(Index % 100)}});
		}
		FBenchThing Found = Things.Search(FDomain{});
		Elapsed = NsPer(RecordCount, [&](uint64_t)
		{
			double Sum = 0;
			for (const FBenchThing& Thing : Found)
			{
				Sum += Thing.Amount;
			}
			GFsink = Sum;
		});
		std::cout << std::format("  the same, as  Thing.Amount  in a loop    {:7.2f} ns\n", Elapsed);
		Elapsed = NsPer(RecordCount, [&](uint64_t)
		{ GFsink = All.Sum(BenchKeys::Amount); });
		std::cout << std::format("  sum a field over the recordset, per row  {:7.2f} ns\n", Elapsed);
		Elapsed = NsPer(RecordCount, [&](uint64_t)
		{
			double Sum = 0;
			for (const double Value : Plain)
			{
				Sum += Value;
			}
			GFsink = Sum;
		});
		std::cout << std::format("  sum a plain std::vector<double>, per row {:7.2f} ns\n", Elapsed);
	}

	// What a login costs the server: one password checked against its kept text.
	void MeasurePasswordCheck()
	{
		const std::string Kept = Core::Crypto::HashPassword("correct horse");
		bool bReplace = false;
		const double Elapsed = NsPer(20, [&](uint64_t Count)
		{
			for (uint64_t Index = 0; Index < Count; ++Index)
			{
				GSink = Core::Crypto::CheckPassword("correct horse", Kept, bReplace);
			}
		});
		std::cout << std::format("password check (Argon2id, 64 MiB, 2 passes) {:7.1f} ms\n", Elapsed / 1e6);
	}

	// Every measurement; what the program ends with.
	int MeasureAll()
	{
		const Host::FProgramRun Run;
		std::string ErrorText;
		for (st_entry_fn Entry : {&BenchOne, &BenchTwo, &BenchThree})
		{
			if (!Host::RegisterStatic(Entry, ErrorText))
			{
				std::cout << "register: " << ErrorText << "\n";
				return 1;
			}
		}
		if (!Host::Open("memory", ErrorText) || !Host::Install({"bench1"}, ErrorText))
		{
			std::cout << "install: " << ErrorText << "\n";
			return 1;
		}
		auto EnvOfOneClass = Host::NewEnv(); // keeps the classes it was opened with: one implementation
		if (!Host::Install({"bench3"}, ErrorText))
		{
			std::cout << "install: " << ErrorText << "\n";
			return 1;
		}
		auto EnvOfThreeClasses = Host::NewEnv(); // three implementations chained by super
		const FEnv BenchEnv(EnvOfOneClass.get());
		const FEnv Env3(EnvOfThreeClasses.get());
		MeasureCalls(BenchEnv, Env3);
		MeasureOtherCalls(BenchEnv, Env3);
		MeasureFields(BenchEnv);
		MeasurePasswordCheck();
		return 0;
	}
} // namespace

int main()
{
	int Ended = 1;
	Core::WithoutThrowing("measuring", [&]
	{ Ended = MeasureAll(); });
	return Ended;
}
