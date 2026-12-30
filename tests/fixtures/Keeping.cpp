// An app whose fields change what they hold, or go, for tests/mounting/KeptColumnsTests.cpp:
//   1  a thing with fields of many kinds, and a model of its own beside it
//   2  whole numbers become numbers with decimals and a text, a text holds five letters at the most, and so does the mark,
//      which is called sign, a colour is gone, a number
//      worked out is worked out as a text; the spare text, the links, the files and what it adds to partners are gone, and so is
//      the other model
//   3  as 2, and the spare text and the first link are back, the text with another default; its step makes every thing
//      of a colour that is gone red, as green is too
//   4  as 2, and the count is a day
//   5  as 2, and loading its data files says so in the server's log and waits until the server is ended
//   6  as 2, and the text is shown as HTML
//   7  as 2, and a model wants the table of the links to partners for its records
//   8  as 2, and links to partners are wanted in the table of the model that is gone
#include "Strata/Base.h"

#include <Strata/BaseModels.h>

#if FIXTURE_STEP == 5
#	include <chrono>
#	include <iostream>
#	include <thread>
#endif

using namespace Strata;

static constexpr TMethod<void()> ComputeDouble{"_compute_doubled"};
static constexpr TMethod<void()> ComputeWhole{"_compute_whole"};
#if FIXTURE_STEP == 1
static constexpr TMethod<void()> ComputeReckoned{"_compute_reckoned"};
#else
static constexpr TMethod<void()> ComputeReckoned{"_compute_reckoned_anew"};
#endif
#if FIXTURE_STEP == 1 || FIXTURE_STEP == 3
static constexpr TMethod<void()> ComputeCounted{"_compute_counted"};
#endif
#if FIXTURE_STEP == 5
static constexpr TMethod<void()> PauseUpgrade{"pause_upgrade"};
#endif

namespace
{
#if FIXTURE_STEP == 1
	constexpr int Reckoned = 1;
#else
	constexpr int Reckoned = 3;
#endif

	FFieldSpec Count() noexcept(false)
	{
#if FIXTURE_STEP == 1
		return Integer();
#elif FIXTURE_STEP == 4
		return Date();
#else
		return Float();
#endif
	}
	FFieldSpec Note() noexcept(false)
	{
#if FIXTURE_STEP == 6
		return Html();
#else
		return Text();
#endif
	}
	FFieldSpec Colour()
	{
#if FIXTURE_STEP == 1
		return Selection({{"red", "Red"}, {"green", "Green"}, {"blue", "Blue"}});
#elif FIXTURE_STEP == 3
		return Selection({{"red", "Red"}});
#else
		return Selection({{"red", "Red"}, {"green", "Green"}});
#endif
	}

	// Records of which nothing is made but by the tests of one kind of field each. In every version, and in the first and the
	// third with what the others lack.
	void AddSums(FApp& App)
	{
		auto Sum = App.Model("keeping.sum");
		Sum.Description("Kept sum").Field("name", Char());
#if FIXTURE_STEP == 1
		Sum.Field("weight", Float().Digits(3)).Field("about", Reference({{"res.partner", "Partner"}, {"res.users", "User"}})).Field("photo", Binary());
		Sum.Field("given", Integer().Compute(ComputeWhole).Depends({"name"}).Stored().Readonly(false));
#else
		Sum.Field("weight", Float().Digits(2)).Field("about", Reference({{"res.partner", "Partner"}}));
		Sum.Field("given", Float().Compute(ComputeWhole).Depends({"name"}).Stored().Readonly(false));
#endif
#if FIXTURE_STEP == 1 || FIXTURE_STEP == 3
		Sum.Field("guessed", Integer().Compute(ComputeWhole).Depends({"name"}).Stored().Readonly(false)).Field("counted", Integer().Compute(ComputeCounted).Depends({"name"}).Stored());
		Sum.Method(ComputeCounted, [](TCall<void()>& Self)
		{
			for (const FRecordset&& One : Self)
			{
				One.Set("counted", FIXTURE_STEP);
			}
		});
#endif
		// In every version, but worked out another way in the first; text for whom it is in the first, a link from then on; and
		// links that are worked out.
		Sum.Field("reckoned", Integer().Compute(ComputeReckoned).Depends({"name"}).Stored().Readonly(false)).Field("others", Many2many("res.partner").Compute(ComputeWhole).Depends({"name"}));
		Sum.Method(ComputeReckoned, [](TCall<void()>& Self)
		{
			for (const FRecordset&& One : Self)
			{
				One.Set("reckoned", Reckoned);
			}
		});
#if FIXTURE_STEP == 1
		Sum.Field("whose", Char());
#else
		Sum.Field("whose", Many2one("res.partner"));
#endif
#if FIXTURE_STEP == 1 || FIXTURE_STEP == 3
		Sum.Field("mood", Char().Default("calm"));
#endif
		Sum.Method(ComputeWhole, [](TCall<void()>& Self)
		{
			for (const FRecordset&& One : Self)
			{
				One.Set("given", 2);
#if FIXTURE_STEP == 1 || FIXTURE_STEP == 3
				One.Set("guessed", 2);
#endif
			}
		});
	}
} // namespace

STRATA_APP()
{
	AddSums(App);
	auto Thing = App.Model("keeping.thing");
	Thing.Description("Kept thing");
	Thing.Field("name", Char()).Field("count", Count()).Field("note", Note()).Field("colour", Colour());
#if FIXTURE_STEP == 1
	Thing.Field("code", Integer().Index()).Field("size", Char()).Field("mark", Char()).Field("doubled", Integer().Compute(ComputeDouble).Depends({"name"}).Stored());
	Thing.Field("partner_ids", Many2many("res.partner").Relation("keeping_links")).Field("paper_id", Many2one("ir.attachment")).Field("extra_id", Many2one("keeping.extra"));
	App.Model("keeping.extra").Description("Kept extra").Field("name", Char()).Field("friend_ids", Many2many("res.partner").Relation("keeping_friends"));
#else
	Thing.Field("code", Char().Index().TextIndex()).Field("size", Char().Size(5)).Field("sign", Char().Size(5).RenamedFrom({"mark"})).Field("doubled", Char().Size(5).Compute(ComputeDouble).Depends({"name"}).Stored());
#endif
#if FIXTURE_STEP == 1
	Thing.Field("spare", Char().Required()).Field("partner_id", Many2one("res.partner").OnDelete(ST_OD_RESTRICT));
#elif FIXTURE_STEP == 3
	Thing.Field("spare", Char().Required().Default("spared")).Field("partner_id", Many2one("res.partner").OnDelete(ST_OD_RESTRICT));
	App.Migrate("1.2", [](FEnv Env)
	{ Base::Write(Base::Search(Env["keeping.thing"], FDomain{{.Field = "colour", .OperatorCode = ST_NE, .Value = "red"}, {.Field = "colour", .OperatorCode = ST_NE, .Value = FValue()}}), Env.Vals({{"colour", "red"}})); });
#endif
#if FIXTURE_STEP == 7
	App.Model("keeping.pair").Description("Kept pair").Table("keeping_links").Field("name", Char());
#elif FIXTURE_STEP == 8
	Thing.Field("beside_ids", Many2many("res.partner").Relation("keeping_extra"));
#endif
#if FIXTURE_STEP == 1
	App.Extend("res.partner").Field("keeping_rank", Integer());
#endif
	Thing.Method(ComputeDouble, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
#if FIXTURE_STEP == 1
			One.Set("doubled", 2);
#else
			One.Set("doubled", "twice");
#endif
		}
	});
#if FIXTURE_STEP == 5
	Thing.Method(PauseUpgrade, [](TCall<void()>&)
	{
		std::cerr << "keeping: the upgrade waits here\n"
				  << std::flush;
		std::this_thread::sleep_for(std::chrono::hours(1));
	});
	App.Data("data/pause.xml", R"(<odoo><function model="keeping.thing" name="pause_upgrade"/></odoo>)");
#endif
}

void StrataAppFiles(Strata::FApp& /*unused*/) noexcept(false)
{
}
