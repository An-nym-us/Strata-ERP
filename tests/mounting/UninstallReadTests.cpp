// What an app's hook reads as the app goes: its transaction is lent to classes without the app, where the numbers of models
// and fields mean others (ROADMAP 1120).
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"

#include "basics/Values.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"
#include "worlds/LoginWorld.h"

#include <string>
#include <vector>

using namespace Strata;

namespace
{
	// Whose height somebody else changes just after the hook has read it, and gives back before the app goes; 0 for nobody's.
	st_id GRaised = 0;

	// Somebody else, meanwhile. A hook holds the lock that Host::NewEnv() asks for.
	void SetHeight(st_id Wall, int64_t Height)
	{
		Core::FEnv Other(&Core::TheRuntime().OwningDatabase());
		const FEnv Env(Other.Raw());
		Env.Sudo()["t.leftwall"].Browse({Wall}).Set("height", Height);
		Other.Commit();
	}
} // namespace

// Models that stay: the height of a stone is worked out from its wall's.
STRATA_STATIC_APP(AppTstays, "tstays", "1.0", "")
{
	App.Model("t.leftwall").Field("height", Integer());
	App.Model("t.leftstone")
	    .Field("wall_id", Many2one("t.leftwall"))
	    .Field("reach", Related("wall_id.height").Stored());
}

// One that goes. Its hook gives records links, so that what is read through them is asked for once more before the commit:
// from a model of its own, whose table is gone by then, and from one that stays. Its models stand before others.
STRATA_STATIC_APP(AppTgoes, "tgoes", "1.0", "tstays")
{
	App.Model("t.goeswall").Field("height", Integer());
	App.Model("t.goesstone")
	    .Field("wall_id", Many2one("t.goeswall"))
	    .Field("reach", Related("wall_id.height").Stored());
	App.OnUninstall([](FEnv Env)
	{
		const FRecordset Own = Base::Search(Env["t.goeswall"], {});
		CHECK_EQ(Base::Create(Env["t.goesstone"], Env.Vals({{"wall_id", Own.Id()}})).Get("reach").AsInt(), 5);
		const FRecordset Wall = Base::Search(Env["t.leftwall"], {});
		CHECK_EQ(Base::Create(Env["t.leftstone"], Env.Vals({{"wall_id", Wall.Id()}})).Get("reach").AsInt(), 7);
		if (GRaised != 0)
		{
			SetHeight(GRaised, 8);
		}
	});
}

namespace
{
	void MountingUninstallReadTestsEach()
	{
		Run("uninstall: what its hook read of records that go and of those that stay is settled before the classes change (1120)", []
		{
			Begin({"tgoes"});
			st_id Wall = 0;
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["t.goeswall"], Env.Vals({{"height", 5}}));
				Wall = Base::Create(Env["t.leftwall"], Env.Vals({{"height", 7}})).Id();
				Env.Commit();
			});
			const auto Stones = [](const char* Model)
			{
				std::vector<int64_t> Out;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& Stone : Base::Search(Env[Model], {}))
					{
						Out.push_back(Stone.Get("reach").AsInt());
					}
				});
				return Out;
			};
			std::string Why;
			if (OnPostgres())
			{ // in memory one works at a time, and nobody comes between
				GRaised = Wall;
				CHECK(!Host::Uninstall("tgoes", Why));
				GRaised = 0;
				CHECK_EQ(Why, "Somebody else changed the same records at the same time: try again");
				Why.clear(); // what goes well says nothing
				CHECK(Stones("t.leftstone").empty() && Stones("t.goesstone").empty());
				AsSystem([&](FEnv& Env)
				{
					CHECK_EQ(Env["t.leftwall"].Browse({Wall}).Get("height").AsInt(), 8);
					CHECK_EQ(Base::SearchCount(Env["t.goeswall"], {}), 1);
					Env["t.leftwall"].Browse({Wall}).Set("height", int64_t{7});
					Env.Commit();
				});
			}
			CHECK(Host::Uninstall("tgoes", Why));
			CHECK_EQ(Why, "");
			CHECK_EQ(Stones("t.leftstone"), std::vector<int64_t>{7});
		});
	}
} // namespace

extern const FArea MountingUninstallReadTests;
constinit const FArea MountingUninstallReadTests("uninstall reads", {&AppTstays, &AppTgoes}, MountingUninstallReadTestsEach);
