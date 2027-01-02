// Values worked out from the context: each value of it has its own, and those of before are there again once another one ends,
// unless something changed meanwhile (FContextSwitches).
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "worlds/LoginWorld.h"

#include <cstdint>
#include <vector>

using namespace Strata;

namespace
{
	constexpr TMethod<void()> MakePriced{"_t_make_priced"}, MakeInside{"_t_make_inside"}, MakeHoused{"_t_make_housed"}, MakeCarried{"_t_make_carried"}, Carry{"_t_carry"};
	constexpr TField<int64_t> Units{"units"}, Priced{"priced"}, Housed{"housed"}, Carried{"carried"};
	constexpr TField<double> Inside{"inside"};

	int64_t GWorkedOut = 0; // how often a method below worked out a record

	int64_t RateOf(const FEnv& Env)
	{
		return Env.Context("t_rate").IsNull() ? 1 : Env.Context("t_rate").AsInt();
	}
} // namespace

STRATA_STATIC_APP(AppTcontext, "tcontext", "1.0", "")
{
	App.Model("t.priced")
		.Field("units", Integer())
		.Field("priced", Integer().Compute(MakePriced).Depends({"units"}).DependsContext({"t_rate"}))
		.Field("inside", Float().Compute(MakeInside).Depends({"units"}).DependsContext({"t_rate"}))
		.Field("around_ids", Many2many("t.priced").Compute(MakeInside).Depends({"units"}).DependsContext({"t_rate"}))
		.Field("housed", Integer().Compute(MakeHoused).Depends({"units"}).DependsContext({"company_id"}))
		.Field("carried", Integer().Compute(MakeCarried).Depends({"units"}).DependsContext({"t_rate"}).Inverse("_t_carry"))
		.Method(MakePriced, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			++GWorkedOut;
			if (One.Get(Units) == 666)
			{
				throw FError("this one has no price");
			}
			One.Set("priced", FValue(One.Get(Units) * RateOf(Self.Env())));
		}
	}).Method(MakeInside, [](TCall<void()>& Self) { // sets each record while another value is in force: it is the one asked for all the same
		const int64_t Rate = RateOf(Self.Env());    // the records are three at once when their sum is asked for
		for (const FRecordset&& One : Self)
		{
			const FContextScope Other = Self.Env().WithContext({{"t_rate", Rate + 100}});
			One.Set("inside", FValue(static_cast<double>((One.Get(Units) * 1000) + Rate)));
			One.Set("around_ids", FValue::Ids(Self));
		}
	})
		.Method(MakeHoused, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			++GWorkedOut;
			One.Set("housed", FValue(Self.Env().Company().Id()));
		}
	}).Method(MakeCarried, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("carried", FValue(One.Get(Units) * RateOf(Self.Env())));
		}
	}).Method(Carry, [](TCall<void()>& Self) { // what each record was given is still there after the ones before it were carried over, with another value in force
		for (const FRecordset&& One : Self)
		{
			const int64_t Given = One.Get(Carried);
			const FContextScope Other = Self.Env().WithContext({{"t_rate", 3}});
			Base::Write(One, Self.Env().Vals({{"units", Given}}));
			CHECK_EQ(One.Get(Carried), Given * 3);
		}
	});
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "t_priced_user,priced,model_t_priced,base.group_user,1,1,1,1\n");
}

namespace
{
	FRecordset Make(const FEnv& Env, int64_t HowMany)
	{
		std::vector<FVals> Many;
		for (int64_t Number = 1; Number <= HowMany; ++Number)
		{
			Many.push_back(Env.Vals({{"units", Number * 10}}));
		}
		return Env["t.priced"].CreateMany(Many);
	}

	st_id Administrator()
	{
		const Host::FEnvPtr Handle = Host::NewEnv();
		return FEnv(Handle.get()).Ref("base.user_admin").Id();
	}

	void KeepingTests()
	{
		Run("context values: those of before are there again, not worked out once more, and the same value forgets nothing", []
		{
			Begin({"tcontext"});
			AsSystem([](FEnv& Env)
			{
				const FRecordset One = Make(Env, 1);
				CHECK_EQ(One.Get(Priced), int64_t{10});
				GWorkedOut = 0;
				{
					const FContextScope Twice = Env.WithContext({{"t_rate", 2}});
					CHECK_EQ(One.Get(Priced), int64_t{20});
					CHECK_EQ(GWorkedOut, int64_t{1});
					{
						const FContextScope Same = Env.WithContext({{"t_rate", 2}, {"t_other", 5}});
						CHECK_EQ(One.Get(Priced), int64_t{20});
						CHECK_EQ(GWorkedOut, int64_t{1});
						const FContextScope Thrice = Env.WithContext({{"t_rate", 3}});
						CHECK_EQ(One.Get(Priced), int64_t{30});
					}
					CHECK_EQ(One.Get(Priced), int64_t{20});
				}
				CHECK_EQ(One.Get(Priced), int64_t{10});
				CHECK_EQ(GWorkedOut, int64_t{2}); // at 2 and at 3, and never again
			});
		});

		Run("values nobody keeps: they are worked out for the records after it too, and one that has none is no other's fault", []
		{
			Begin({"tcontext"});
			AsSystem([](FEnv& Env)
			{
				const FRecordset Many = Make(Env, 4);
				GWorkedOut = 0;
				CHECK_EQ(Many[1].Get(Priced), int64_t{20});
				CHECK_EQ(GWorkedOut, int64_t{3}); // not the one before it
				CHECK_EQ(Many[3].Get(Priced), int64_t{40});
				CHECK_EQ(GWorkedOut, int64_t{3});
				Base::Write(Many[2], Env.Vals({{"units", 666}}));
				Base::Write(Many[1] | Many[3], Env.Vals({{"units", 5}}));
				CHECK_EQ(Many[1].Get(Priced), int64_t{5});
				CHECK_ERROR("this one has no price", Many[2].Get(Priced));
				CHECK_EQ(Many[3].Get(Priced), int64_t{5});
				CHECK_EQ(Many[0].Get(Priced), int64_t{10});
				const FRecordset Gone = Env["t.priced"].Browse({Many[3].Id() + 100}); // a link may lead to one that is there no more
				Base::Write(Many[3], Env.Vals({{"units", 6}}));
				CHECK_EQ(Many[3].Get(Priced), int64_t{6});
				CHECK_ERROR("does not exist", Gone.Get(Priced));
			});
		});

		Run("context values: what is changed while another value is in force is out of date in each", []
		{
			Begin({"tcontext"});
			AsSystem([](FEnv& Env)
			{
				const FRecordset Two = Make(Env, 2);
				CHECK(Two[0].Get(Priced) == 10 && Two[1].Get(Priced) == 20);
				st_id Late = 0;
				{
					const FContextScope Twice = Env.WithContext({{"t_rate", 2}});
					CHECK_EQ(Two[0].Get(Priced), int64_t{20});
					const FContextScope Thrice = Env.WithContext({{"t_rate", 3}});
					Base::Write(Two[0], Env.Vals({{"units", 11}}));
					CHECK_EQ(Two[0].Get(Priced), int64_t{33});
					for (const FRecordset&& New : Make(Env, 40)) // more than the columns had room for
					{
						Late = New.Id();
						CHECK_EQ(New.Get(Priced), New.Get(Units) * 3);
					}
				}
				CHECK(Two[0].Get(Priced) == 11 && Two[1].Get(Priced) == 20);
				CHECK_EQ(Env["t.priced"].Browse({Late}).Get(Priced), int64_t{400});
				{
					const FContextScope Twice = Env.WithContext({{"t_rate", 2}});
					CHECK_EQ(Two[0].Get(Priced), int64_t{22});
					CHECK_ERROR("taken back", Env.Atomic([&]
					{
						Base::Write(Two[1], Env.Vals({{"units", 99}}));
						throw FError("taken back");
					}));
					Env.Commit();
				}
				CHECK(Two[0].Get(Priced) == 11 && Two[1].Get(Priced) == 20);
			});
		});
	}

	void MethodTests()
	{
		Run("context values: a method that sets records while another value is in force sets those it was asked for", []
		{
			Begin({"tcontext"});
			AsSystem([](FEnv& Env)
			{
				const FRecordset Three = Make(Env, 3);
				CHECK_EQ(Three.Sum(Inside), 60003.0);
				for (const FRecordset&& One : Three)
				{
					CHECK_EQ(One.Get(Inside), static_cast<double>((One.Get(Units) * 1000) + 1));
					CHECK_EQ(One.Related("around_ids").Ids(), Three.Ids());
				}
				const FContextScope Seven = Env.WithContext({{"t_rate", 7}});
				CHECK_EQ(Three[2].Get(Inside), 30007.0);
			});
		});

		Run("context values: what was given to several records is carried over for each, whatever is in force meanwhile", []
		{
			Begin({"tcontext"});
			AsSystem([](FEnv& Env)
			{
				const FRecordset Three = Make(Env, 3);
				const FContextScope Five = Env.WithContext({{"t_rate", 5}});
				Base::Write(Three, Env.Vals({{"carried", 8}}));
				for (const FRecordset&& One : Three)
				{
					CHECK(One.Get(Units) == 8 && One.Get(Carried) == 40);
				}
			});
		});

		Run("context values: a user who goes on in the company they are in keeps what was worked out", []
		{
			Begin({"tcontext"});
			const Host::FEnvPtr Handle = Host::NewEnvAs(Administrator());
			const FEnv Env(Handle.get());
			const FRecordset One = Make(Env, 1);
			const st_id Home = Env.Company().Id();
			CHECK_EQ(One.Get(Housed), Home);
			GWorkedOut = 0;
			const FContextScope Same = Env.WithCompany(Env.Company());
			CHECK(One.Get(Housed) == Home && GWorkedOut == 0);
		});
	}

	void ModelsContextValueTestsEach()
	{
		KeepingTests();
		MethodTests();
	}
} // namespace

extern const FArea ModelsContextValueTests;
constinit const FArea ModelsContextValueTests("context values", {&AppTcontext}, ModelsContextValueTestsEach);
