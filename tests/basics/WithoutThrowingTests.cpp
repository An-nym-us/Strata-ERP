// What goes wrong where nothing may be thrown is said in the log and goes no further (basics/WithoutThrowing.h): in the work
// itself, and where an environment ends.
#include "basics/WithoutThrowing.h"
#include "Harness.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "records/Environment.h"
#include "worlds/HeardLog.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

using namespace Strata;

namespace
{
	[[noreturn]] void StayHere(void* /*Service*/)
	{
		throw FError("it stays");
	}
	[[noreturn]] void ThrowNumber()
	{
		throw 3;
	}

	void BasicsWithoutThrowingTestsEach()
	{
		Run("without throwing: what goes wrong is said in the log and goes no further", []
		{
			const FHeardLog Log;
			int Done = 0;
			Core::WithoutThrowing("the first", [&]
			{ ++Done; });
			CHECK(Done == 1 && Log.Text().empty());
			Core::WithoutThrowing("the second", Throwing(FError("password=hunter2 is wrong")));
			CHECK(Has(Log.Text(), "strata: the second: ") && !Has(Log.Text(), "hunter2"));
			Core::WithoutThrowing("the third", &ThrowNumber);
			CHECK(Has(Log.Text(), "strata: the third: something that says nothing of itself"));
		});

		Run("without throwing: the work of a thread that has to last begins anew after a rest, twice as long each time, until it ends well or is to stop", []
		{
			const FHeardLog Log;
			std::vector<int64_t> Rests;
			const auto RestFor = [&](std::chrono::milliseconds Rest)
			{
				Rests.push_back(Rest.count());
				return false;
			};
			int Begun = 0;
			Core::ForLastingThread("counting", [&]
			{
				if (Begun++ < 7) // the eighth goes well
				{
					throw FError("no luck");
				}
			}, RestFor)();
			CHECK_EQ(Begun, 8);
			CHECK(Rests == (std::vector<int64_t>{1000, 2000, 4000, 8000, 16000, 30000, 30000}));
			CHECK(Has(Log.Text(), "strata: counting: no luck"));
			Begun = 0;
			Core::ForLastingThread("counting", [&]
			{
				++Begun;
				throw 3;
			}, [](std::chrono::milliseconds)
			{ return true; })();
			CHECK(Begun == 1 && Has(Log.Text(), "strata: counting: something that says nothing of itself"));
		});

		Run("without throwing: an app's line for the log is as long as the app says, and ends there", []
		{
			const FHeardLog Log;
			GApi->log(1, "one and the rest", 3);
			GApi->log(2, "two", 3);
			GApi->log(1, "", 0);
			CHECK_EQ(Log.Text(), "[strata info] one\n[strata error] two\n[strata info] \n");
		});

		Run("without throwing: an environment ends whole though what an app kept with it does not let go", []
		{
			CHECK(Start(Storage("without_throwing")));
			const FHeardLog Log;
			size_t LetGo = 0;
			{
				auto Handle = Host::NewEnv();
				auto& Services = Core::Owner(Handle.get())->Services;
				using FService = std::remove_reference_t<decltype(Services)>::mapped_type;
				const FService Fails{nullptr, &StayHere};
				const FService Goes{&LetGo, [](void* Count)
				{ ++RequirePointed(static_cast<size_t*>(Count)); }};
				Services.insert_or_assign(Detail::MakePermanentName("t.fails"), Fails);
				Services.insert_or_assign(Detail::MakePermanentName("t.goes"), Goes);
			}
			CHECK(LetGo == 1 && Has(Log.Text(), "could not be let go of: it stays"));
			std::string Why;
			CHECK(Host::Close(Why)); // no environment counts as open any more
		});
	}
} // namespace

extern const FArea BasicsWithoutThrowingTests;
constinit const FArea BasicsWithoutThrowingTests("without throwing", {}, BasicsWithoutThrowingTestsEach);
