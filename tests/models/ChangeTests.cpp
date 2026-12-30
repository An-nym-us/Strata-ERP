// What follows from a change: a computed field that can also be typed into, a compute method that reads what
// its field does not depend on, and methods that are told of changes.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "worlds/OfTest.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constexpr TMethod<void()> MakeShare{"_t_make_share"}, MakePrice{"_t_make_price"}, KeepPrice{"_t_keep_price"}, MakePair{"_t_make_pair"}, MakeHint{"_t_make_hint"}, LookAround{"_t_look_around"};
	constexpr TMethod<void()> MakeFee{"_t_make_fee"}, MakeTotal{"_t_make_total"}, MakeDouble{"_t_make_double"}, AddBricks{"_t_add_bricks"}, CountAlike{"_t_count_alike"}, BuildUp{"_t_build_up"}, CountAll{"_t_count_all"}, ToldCount{"_t_told_count"}, MakeTwice{"_t_make_twice"}, Told{"_t_told"}, ToldMore{"_t_told_more"},
		ToldRate{"_t_told_rate"};
	constexpr TField<int64_t> Fee{"fee"}, Base_{"base"}, Other{"other"};
	constexpr TField<double> Weight{"weight"};

	// What t.deal's methods were told: one entry per call, "<id>:<state before>-><state>:<total before>-><total>" per record.
	constinit TOfTest<std::vector<std::string>> GTold;
	bool GNoFee = false;        // the fee cannot be worked out for now
	bool GTellingFails = false; // a method that is told of a change fails
	bool GHitsRefused = false;  // the method told of hits refuses them

	std::string TextOf(const FValue& Value)
	{
		if (Value.IsNull())
		{
			return "none";
		}
		return Value.Raw.type == ST_STR ? std::string(Value.AsStr()) : std::to_string(Value.AsInt());
	}
} // namespace

// Changes what it is told of, each time it is told.
struct FTRestless : TModel<FTRestless>
{
	STRATA_MODEL_CLASS(FTRestless)
	static constexpr auto _name = "t.restless";

	FInteger Turns = Integer("turns");

	STRATA_AFTER_CHANGE("_t_restless", Restless, "turns")
	void Restless_Implementation()
	{
		Turns = Turns + 1;
	}
};

// A wall is as high as the bricks that name it by its colour: no field of the wall leads to them.
STRATA_STATIC_APP(AppTwall, "twall", "1.0", "")
{
	App.Model("t.brick").Field("colour", Char()).Field("height", Integer()).Field("active", Boolean().Default(true));
	App.Model("t.wall")
		.Field("colour", Char())
		.Field("height", Integer().Compute(AddBricks).Depends({"colour"}).DependsOnModels({"t.brick"}))
		.Field("twice", Integer().Compute(MakeTwice).Depends({"height"}))
		.Field("top", Integer().Compute(MakeTwice).Depends({"height"}).Inverse("_t_build_up"))
		.Field("alike", Integer().Compute(CountAlike).Depends({"colour"}).DependsOnModels({"t.wall"}))
		.Method(AddBricks, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Wall : Self)
		{
			int64_t Height = 0;
			for (const FRecordset&& Brick : Base::Search(Self.Env()["t.brick"], FDomain{{.Field = "colour", .OperatorCode = ST_EQ, .Value = Wall.Get("colour")}}))
			{
				Height += Brick.Get("height").AsInt();
			}
			Wall.Set("height", FValue(Height));
		}
	}).Method(CountAlike, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Wall : Self)
		{
			Wall.Set("alike", FValue(NumberAs<int64_t>(Base::Search(Self.Env()["t.wall"], FDomain{{.Field = "colour", .OperatorCode = ST_EQ, .Value = Wall.Get("colour")}}).Num())));
		}
	}).Method(BuildUp, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Wall : Self)
		{
			Base::Create(Self.Env()["t.brick"], Self.Env().Vals({{"colour", Wall.Get("colour")}, {"height", FValue(Wall.Get("top").AsInt() - 2)}}));
		}
	}).Method(MakeTwice, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Wall : Self)
		{
			Wall.Set("twice", FValue(Wall.Get("height").AsInt() * 2));
			Wall.Set("top", FValue(Wall.Get("height").AsInt() + 1));
		}
	});
	App.Model("t.house").Delegate("t.wall", "wall_id").Field("wall_id", Many2one("t.wall").Required().OnDelete(Cascade));
}

// A value whose method searches while it works it out, and a method that is told of it.
STRATA_STATIC_APP(AppTcount, "tcount", "1.0", "")
{
	App.Model("t.count")
		.Field("base", Integer())
		.Field("all", Integer().Compute(CountAll).Depends({"base"}).Stored())
		.Method(CountAll, [](TCall<void()>& Self)
	{
		const int64_t Others = Base::Search(Self.Env()["t.count"], FDomain{}).Num();
		for (const FRecordset&& Count : Self)
		{
			Count.Set("all", Count.Get(Base_) + Others);
		}
	}).Method(ToldCount, [](TCall<void()>& Self)
	{
		GTold->push_back(TextOf(Self[0].Before("base")) + "->" + TextOf(Self[0].Get("base")) + ", " + TextOf(Self[0].Before("all")) + "->" + TextOf(Self[0].Get("all")));
	}).AfterChange("_t_told_count", {"base", "all"});
}

STRATA_STATIC_APP(AppTdeal, "tdeal", "1.0", "")
{
	App.Model("t.deal")
		.Field("base", Integer())
		.Field("fee", Integer().Compute(MakeFee).Depends({"base"}).Stored().Readonly(false).Required())
		.Field("total", Integer().Compute(MakeTotal).Depends({"base", "fee"}).Stored())
		.Field("state", Char().Default("draft"))
		.Field("note", Char())
		.Field("hits", Integer())
		.Field("rate", Float().Digits(2))
		.Field("parent_id", Many2one("t.deal"))
		.Method(MakeFee, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Deal : Self)
		{
			if (GNoFee && Deal.Get(Base_) == 13)
			{
				throw FError("no fee today");
			}
			Deal.Set(Fee, Deal.Get(Base_) * 10);
		}
	}).Method(MakeTotal, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Deal : Self)
		{
			Deal.Set("total", Deal.Get(Base_) + Deal.Get(Fee));
		}
	}).Method(Told, [](TCall<void()>& Self)
	{
		std::string Said;
		if (GTellingFails)
		{
			throw FError("not to be told");
		}
		for (const FRecordset&& Deal : Self)
		{
			Said += (Said.empty() ? "" : " ") + std::to_string(Deal.Id()) + ":" + TextOf(Deal.Before("state")) + "->" + TextOf(Deal.Get("state")) + ":" + TextOf(Deal.Before("total")) + "->" + TextOf(Deal.Get("total"));
			if (Deal.Get("state").AsStr() == "done")
			{
				Deal.Set("hits", int64_t{100}); // followed by the other one
			}
		}
		GTold->push_back(Said);
	}).AfterChange("_t_told", {"state", "total"})
		.Method(ToldMore, [](TCall<void()>& Self)
	{
		if (GHitsRefused)
		{
			throw FError("hits refused");
		}
		GTold->push_back("hits of " + std::to_string(Self.Num()) + ", was " + TextOf(Self[0].Before("hits")) + ", note " + TextOf(Self[0].Before("note")));
	}).AfterChange("_t_told_more", {"hits", "parent_id"})
		.Method(ToldRate, [](TCall<void()>& Self)
	{
		const FValue Was = Self[0].Before("rate");
		GTold->push_back("rate of " + std::to_string(Self.Num()) + ", was " + (Was.IsNull() ? std::string("none") : std::format("{}", Was.AsFloat())));
	}).AfterChange("_t_told_rate", {"rate"});
	// Worked out from another record; with an inverse method; two at once by one method; and one that is required, but not kept.
	App.Extend("t.deal")
		.Field("share", Integer().Compute(MakeShare).Depends({"parent_id.base"}).Stored().Readonly(false))
		.Field("price", Integer().Compute(MakePrice).Depends({"base"}).Stored().Inverse("_t_keep_price"))
		.Field("low", Integer().Compute(MakePair).Depends({"base"}).Stored())
		.Field("high", Integer().Compute(MakePair).Depends({"base"}).Stored())
		.Field("hint", Integer().Compute(MakeHint).Depends({"base"}).Inverse("_t_keep_price").Required())
		.Field("parent_state", Related("parent_id.state").Stored())
		.Method(MakeShare, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Deal : Self)
		{
			Deal.Set("share", Deal.Related("parent_id").IsEmpty() ? FValue(0) : Deal.Related("parent_id").Get("base"));
		}
	}).Method(MakePrice, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Deal : Self)
		{
			Deal.Set("price", Deal.Get(Base_) * 2);
		}
	}).Method(KeepPrice, [](TCall<void()>& Self)
	{
		if (Self[0].Get("price").AsInt() < 0)
		{
			throw FError("a price is not below nothing");
		}
	}).Method(MakePair, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Deal : Self)
		{
			Deal.Set("low", Deal.Get(Base_) - 1);
			Deal.Set("high", Deal.Get(Base_) + 1);
		}
	}).Method(MakeHint, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Deal : Self)
		{
			Deal.Set("hint", FValue());
		}
	}).Method(LookAround, [](TCall<void()>& Self) { // a search settles what waits, in a form too
		Self[0].Set("state", "looked");
		Base::SearchCount(Self.Env()["t.deal"], FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "looked"}});
	})
		.Onchange("_t_look_around", {"note"});
	App.Register<FTRestless>();
}

// Another app has the same method told of a field of its own, and one told of fields that are worked out.
static constexpr TMethod<void()> ToldPair{"_t_told_pair"};
STRATA_STATIC_APP(AppTdealmore, "tdealmore", "1.0", "tdeal")
{
	App.Extend("t.deal").AfterChange("_t_told", {"note"}).Method(ToldPair, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Deal : Self)
		{
			GTold->push_back("pair " + TextOf(Deal.Before("low")) + " " + TextOf(Deal.Before("high")) + ", parent " + TextOf(Deal.Before("parent_state")) + (Deal.IsMadeNow() ? ", new" : ""));
		}
	}).AfterChange("_t_told_pair", {"low", "high", "parent_state"});
}

// The total is worked out by another method, from the same fields.
STRATA_STATIC_APP(AppTdealdouble, "tdealdouble", "1.0", "tdeal")
{
	App.Extend("t.deal").Field("total", Override().Compute(MakeDouble)).Method(MakeDouble, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Deal : Self)
		{
			Deal.Set("total", (Deal.Get(Base_) + Deal.Get(Fee)) * 2);
		}
	});
}

// A kept field that comes to nothing, with how often it was worked out; and an app that has no part in it.
static constexpr TMethod<void()> MakeSpare{"_t_make_spare"};
namespace
{
	int GSpareWorkedOut = 0;
} // namespace
STRATA_STATIC_APP(AppTspare, "tspare", "1.0", "")
{
	App.Model("t.spare").Field("base", Integer()).Field("spare", Integer().Compute(MakeSpare).Stored().Depends({"base"})).Method(MakeSpare, [](TCall<void()>& Self)
	{
		++GSpareWorkedOut;
		for (const FRecordset&& One : Self)
		{
			One.Set("spare", FValue());
		}
	});
}
STRATA_STATIC_APP(AppTapart, "tapart", "1.0", "")
{
	App.Model("t.apart").Field("name", Char());
}

// Methods that read more than their fields say they depend on.
static constexpr TMethod<void()> ReadOther{"_t_read_other"}, ReadTyped{"_t_read_typed"}, AddTyped{"_t_add_typed"}, ReadLine{"_t_read_line"}, ReadList{"_t_read_list"}, ReadAllowed{"_t_read_allowed"}, ReadAfter{"_t_read_after"};
static constexpr TMethod<void()> FollowFromNone{"_t_follow_from_none"};
static constexpr TMethod<void()> ReadRoot{"_t_read_root"}, CountTags{"_t_count_tags"}, MakeSeven{"_t_make_seven"}, MakeEight{"_t_make_eight"};

STRATA_STATIC_APP(AppTforget, "tforget", "1.0", "")
{
	FModelBuilder Model = App.Model("t.forget");
	Model.Field("base", Integer()).Field("other", Integer()).Field("weight", Float()).Field("line_ids", One2many("t.forget_line", "forget_id")).Field("far_id", Many2one("t.forget_far"));
	constexpr auto Wrong = std::to_array<std::pair<const char*, const TMethod<void()>*>>({{"by_name", &ReadOther}, {"by_type", &ReadTyped}, {"by_sum", &AddTyped}, {"by_list", &ReadList}, {"after_another", &ReadAfter}, {"by_none", &FollowFromNone}});
	for (const auto& [Name, Method] : Wrong)
	{
		Model.Field(Name, Integer().Compute(*Method).Depends({"base"}));
	}
	Model.Field("by_line", Integer().Compute(ReadLine).Depends({"line_ids.size"})).Field("allowed", Integer().Compute(ReadAllowed).Depends({"base", "line_ids.size", "far_id"}));
	Model.Field("after_another", Integer().Compute(ReadAfter).Depends({"allowed"}));
	Model.Method(ReadOther, [](TCall<void()>& Self)
	{ Self[0].Set("by_name", Self[0].Get("other").AsInt()); });
	Model.Method(ReadTyped, [](TCall<void()>& Self)
	{ Self[0].Set("by_type", Self[0].Get(Other)); });
	Model.Method(AddTyped, [](TCall<void()>& Self)
	{ Self[0].Set("by_sum", static_cast<int64_t>(Self.Sum(Weight))); });
	Model.Method(FollowFromNone, [](TCall<void()>& Self) // none of them read, but where the link leads is still asked of it
	{ Self[0].Set("by_none", static_cast<int64_t>(Self.Filtered([](const FRecordset&) noexcept
	  { return false; }).Mapped("far_id")
		                                              .Num())); });
	Model.Method(ReadList, [](TCall<void()>& Self)
	{ Self[0].Set("by_list", static_cast<int64_t>(Self[0].Related("line_ids").Num())); });
	Model.Method(ReadLine, [](TCall<void()>& Self)
	{ Self[0].Set("by_line", NumberAs<int64_t>(Self[0].Related("line_ids")[0].Get("name").AsStr().size())); });
	Model.Method(ReadAllowed, [](TCall<void()>& Self) { // the line's way back, the moment the record was made, and a record of a model nothing here depends on
		const FRecordset Line = Self[0].Related("line_ids")[0];
		const int64_t Back = Line.Get("forget_id").AsInt() == Self[0].Id() && !Self[0].Get("create_date").IsNull();
		Self[0].Set("allowed", Back + NumberAs<int64_t>(Self[0].Related("far_id").Get("name").AsStr().size()));
	});
	Model.Method(ReadAfter, [](TCall<void()>& Self) { // another field is worked out in between: what this one may read is the same afterwards
		Self[0].Set("after_another", Self[0].Get("allowed").AsInt() + Self[0].Get("other").AsInt());
	});
	// What is kept on another record and read there, what hangs on links that the other side can change, and
	// a field worked out from one that is worked out from nothing.
	App.Model("t.forget_heir").Delegate("t.forget", "root_id").Field("root_id", Many2one("t.forget").Required().OnDelete(Cascade)).Field("twice", Integer().Compute(ReadRoot).Depends({"base", "root_id.other"})).Method(ReadRoot, [](TCall<void()>& Self)
	{ Self[0].Set("twice", Self[0].Related("root_id").Get("base").AsInt() * 2); });
	App.Model("t.forget_tag").Field("worth", Integer()).Field("forget_ids", Many2many("t.forget").Relation("t_forget_tag_rel", "tag_id", "forget_id"));
	Model.Field("tag_ids", Many2many("t.forget_tag").Relation("t_forget_tag_rel", "forget_id", "tag_id")).Field("tag_count", Integer().Compute(CountTags).Depends({"tag_ids"}).Stored());
	Model.Field("seven", Integer().Compute(MakeSeven)).Field("eight", Integer().Compute(MakeEight).Depends({"seven"}));
	// Kept on the record over a many2many: of the tags themselves, never through them (a stored value through them is refused).
	Model.Method(CountTags, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			One.Set("tag_count", NumberAs<int64_t>(One.Related("tag_ids").Num()));
		}
	});
	Model.Method(MakeSeven, [](TCall<void()>& Self)
	{ Self[0].Set("seven", 7); });
	Model.Method(MakeEight, [](TCall<void()>& Self)
	{ Self[0].Set("eight", Self[0].Get("seven").AsInt() + 1); });
	App.Model("t.forget_line").Field("forget_id", Many2one("t.forget").Required().OnDelete(Cascade)).Field("size", Integer()).Field("name", Char());
	App.Model("t.forget_far").Field("name", Char());
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n"
	                                         "a_forget,forget,model_t_forget,base.group_user,1,1,1,1\n"
	                                         "a_forget_line,line,model_t_forget_line,base.group_user,1,1,1,1\n"
	                                         "a_forget_far,far,model_t_forget_far,base.group_user,1,1,1,1\n");
}

// Methods that cannot be told: of a field that is not there, one that is not kept, a list; and one of another shape.
static constexpr TMethod<int64_t()> GivesNumber{"_t_gives_number"};
STRATA_STATIC_APP(AppTtolda, "ttolda", "1.0", "")
{
	App.Model("t.told").Field("name", Char()).Method(Told, [](TCall<void()>&) {}).AfterChange("_t_told", {"nothing"});
}
STRATA_STATIC_APP(AppTtoldb, "ttoldb", "1.0", "")
{
	App.Model("t.told").Field("fee", Integer().Compute(MakeFee)).Method(MakeFee, [](TCall<void()>&) {}).Method(Told, [](TCall<void()>&) {}).AfterChange("_t_told", {"fee"});
}
STRATA_STATIC_APP(AppTtoldc, "ttoldc", "1.0", "")
{
	App.Model("t.told").Field("friend_ids", Many2many("t.told")).Method(Told, [](TCall<void()>&) {}).AfterChange("_t_told", {"friend_ids"});
}
STRATA_STATIC_APP(AppTtoldd, "ttoldd", "1.0", "")
{
	App.Model("t.told").Field("name", Char()).Method(GivesNumber, [](TCall<int64_t()>&)
	{ return int64_t{1}; })
		.AfterChange("_t_gives_number", {"name"});
}

namespace
{
	void ModelsChangeTestsEach()
	{
		Run("editable: a computed field that can be typed into keeps what it was given until what it is worked out from changes", []
		{
			Begin({"tdeal"});
			st_id Id = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const auto Says = [&](const FRecordset& Deal, int64_t WantedFee, int64_t WantedTotal)
				{
					return Deal.Get("fee").AsInt() == WantedFee && Deal.Get("total").AsInt() == WantedTotal;
				};
				const FRecordset Plain = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}}));
				CHECK(Says(Plain, 20, 22));
				const FRecordset Given = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}, {"fee", 7}}));
				CHECK(Says(Given, 7, 9));
				{
					const auto Scope = Env.WithContext({{"default_fee", 5}});
					CHECK(Says(Base::Create(Env["t.deal"], Env.Vals({{"base", 2}})), 5, 7));
				}
				Plain.Set("fee", 1);
				CHECK(Says(Plain, 1, 3));
				Plain.Set("note", "nothing it is worked out from");
				CHECK(Says(Plain, 1, 3));
				Plain.Set("base", 3);
				CHECK(Says(Plain, 30, 33));
				Base::Write(Plain, Env.Vals({{"fee", 4}, {"base", 5}})); // both at once: the one given counts
				CHECK(Says(Plain, 4, 9));
				CHECK_ERROR("required", Plain.Set("fee", FValue()));
				CHECK_EQ(Base::SearchCount(Env["t.deal"], FDomain{{"fee", ST_EQ, 4}}), 1);
				Id = Plain.Id();
				Env.Commit();
			}
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK(Env["t.deal"].Browse({Id}).Get("fee").AsInt() == 4 && Env["t.deal"].Browse({Id}).Get("total").AsInt() == 9);
		});

		Run("computed: what is worked out from a number is worked out again when the number is counted up (F8)", []
		{
			Begin({"tdeal"});
			st_id Id = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Deal = Base::Create(Env["t.deal"], Env.Vals({{"base", 3}}));
				CHECK_EQ(Deal.Get("total").AsInt(), int64_t(33));
				CHECK_EQ(Deal.Increment("base", 2), int64_t(3));
				CHECK(Deal.Get("fee").AsInt() == 50 && Deal.Get("total").AsInt() == 55);
				CHECK_EQ(Base::SearchCount(Env["t.deal"], FDomain{{"total", ST_EQ, 55}}), 1); // stored, not only in memory
				Id = Deal.Id();
				Env.Commit();
			}
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(Env["t.deal"].Browse({Id}).Get("total").AsInt(), int64_t(55));
		});

		Run("editable: a form works such a field out again when what it depends on is changed, not when it is typed into", []
		{
			Begin({"tdeal"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Deal = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}}));
			const auto Form = [&](const FRecordset& On, std::initializer_list<std::pair<std::string_view, FValue>> Values, std::string_view Changed)
			{ return Base::Onchange(On, Env.Vals(Values), Changed); };
			for (const FRecordset& On : {Deal, Env["t.deal"].Browse(nullptr, 0)}) // one that is saved, and one that is not
			{
				const FVals Moved = Form(On, {{"fee", 7}, {"base", 4}}, "base");
				CHECK(Moved.Get("fee").AsInt() == 40 && Moved.Get("total").AsInt() == 44);
				const FVals Typed = Form(On, {{"fee", 7}, {"base", 4}}, "fee");
				CHECK(!Typed.Has("fee") && Typed.Get("total").AsInt() == 11);
				const FVals Opened = Form(On, {{"base", 4}}, "");
				CHECK(Opened.Get("fee").AsInt() == 40 && !Opened.Has("create_date") && !Opened.Has("write_uid"));
			}
			CHECK_EQ(Deal.Get("fee").AsInt(), 20);
		});

		Run("editable: a value that is given stands, whatever else is still to be worked out, and only for its own record", []
		{
			Begin({"tdeal"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset One = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}}));
			const FRecordset Two = Base::Create(Env["t.deal"], Env.Vals({{"base", 1}, {"parent_id", FValue::Ref(One.Id())}}));
			CHECK_EQ(Two.Get("share").AsInt(), 2);
			Base::Write(One, Env.Vals({{"base", 5}, {"share", 4}}));
			CHECK(One.Get("share").AsInt() == 4 && Two.Get("share").AsInt() == 5);
			One.Set("base", 6); // nobody has asked for the fee or the price since
			One.Set("fee", 7);
			One.Set("price", 9);
			Env.Commit();
			CHECK(One.Get("fee").AsInt() == 7 && One.Get("price").AsInt() == 9 && Env["t.deal"].Browse({One.Id()}).Get("price").AsInt() == 9);
			CHECK_ERROR("not below nothing", One.Set("price", -1));
			CHECK(One.Get("hint").IsNull()); // what is not kept is not held to what a kept value has to be
		});

		Run("computed: a method that fails leaves its records to be worked out again, and they are", []
		{
			Begin({"tdeal"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset One = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}}));
			const FRecordset Two = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}}));
			Env.Commit();
			const FRecordset Both = Env["t.deal"].Browse({One.Id(), Two.Id()});
			One.Set("base", 3);
			Two.Set("base", 13);
			GNoFee = true;
			CHECK_ERROR("no fee today", Both.Values("fee"));
			CHECK_ERROR("no fee today", Two.Get("fee"));
			CHECK_ERROR("no fee today", Two.Get("fee")); // asked again, it is tried again
			GNoFee = false;
			CHECK(One.Get("fee").AsInt() == 30 && Two.Get("fee").AsInt() == 130);
			Env.Commit();
			CHECK_EQ(Base::SearchCount(Env["t.deal"], FDomain{{"fee", ST_IN, FValue::Ids({30, 130})}}), 2);
		});

		Run("depends: a compute method that reads what its field does not depend on is refused, and says which", []
		{
			Begin({"tforget"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Far = Base::Create(Env["t.forget_far"], Env.Vals({{"name", "four"}}));
			const FRecordset Record = Base::Create(Env["t.forget"], Env.Vals({{"base", 1}, {"other", 2}, {"weight", 1.5}, {"far_id", FValue::Ref(Far.Id())}}));
			Base::Create(Env["t.forget_line"], Env.Vals({{"forget_id", FValue::Ref(Record.Id())}, {"size", 1}, {"name", "line"}}));
			CHECK_EQ(Record.Get("other").AsInt(), 2); // in memory already: the quick way to a value is watched as well
			CHECK_EQ(Record.Get("allowed").AsInt(), 5);
			constexpr auto Wrong = std::to_array<std::pair<const char*, const char*>>({{"by_name", "t.forget.other"}, {"by_type", "t.forget.other"}, {"by_sum", "t.forget.weight"}, {"by_list", "t.forget.line_ids"}, {"by_line", "t.forget_line.name"}, {"after_another", "t.forget.other"}, {"by_none", "t.forget.far_id"}});
			for (const auto& [Field, Read] : Wrong)
			{
				CHECK_ERROR(std::string("reads '") + Read + "', which '" + Field + "' does not say it depends on", Record.Get(Field));
				CHECK_EQ(Record.Get("other").AsInt(), 2); // outside the method everything can be read
			}
		});

		Run("depends: the system and code under sudo are refused in the same words as a person, for every way of reading (744)", []
		{
			const FLoginWorld World(true, {"sale", "tforget"});
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				const st_id Far = Base::Create(Env["t.forget_far"], Env.Vals({{"name", "four"}})).Id();
				Id = Base::Create(Env["t.forget"], Env.Vals({{"base", 1}, {"other", 2}, {"weight", 1.5}, {"far_id", FValue::Ref(Far)}})).Id();
				Base::Create(Env["t.forget_line"], Env.Vals({{"forget_id", FValue::Ref(Id)}, {"size", 1}, {"name", "line"}}));
				Env.Commit();
			});
			const std::vector<const char*> Fields = {"by_name", "by_type", "by_sum", "by_list", "by_line", "after_another", "by_none"};
			// What each field is answered with, asked first and alone in an environment: nothing of it is in memory.
			const auto Answers = [&](st_id Who, bool bSudo)
			{
				FStrings Out;
				for (const char* Field : Fields)
				{
					const Host::FEnvPtr Handle = Who ? Host::NewEnvAs(Who) : Host::NewEnv();
					const FEnv Env(Handle.get());
					const FRecordset Record = Env["t.forget"].Browse({Id});
					try
					{
						std::ignore = (bSudo ? Record.Sudo() : Record).Get(Field);
						Out.push_back(std::string(Field) + " is given");
					}
					catch (const FError& Refusal)
					{
						Out.emplace_back(Refusal.what());
					}
				}
				return Out;
			};
			const FStrings Person = Answers(World.Sal, false);
			for (const std::string& Said : Person)
			{
				CHECK(Has(Said, "does not say it depends on"));
			}
			CHECK_EQ(Answers(0, false), Person);
			CHECK_EQ(Answers(World.Sal, true), Person);
		});

		Run("depends: a field kept on another record may be read there, and links changed from the other side are followed", []
		{
			Begin({"tforget"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Heir = Base::Create(Env["t.forget_heir"], Env.Vals({{"base", 4}}));
			CHECK_EQ(Heir.Get("twice").AsInt(), 8);
			const FRecordset Root = Heir.Related("root_id");
			CHECK_EQ(Root.Get("eight").AsInt(), 8);
			const FRecordset Tag = Base::Create(Env["t.forget_tag"], Env.Vals({{"worth", 3}}));
			const FRecordset Second = Base::Create(Env["t.forget_tag"], Env.Vals({{"worth", 4}}));
			Root.Set("tag_ids", FValue::Ids({Second.Id()}));
			CHECK_EQ(Root.Get("tag_count").AsInt(), 1);
			Tag.Set("forget_ids", FValue::Ids({Root.Id()}));
			CHECK_EQ(Root.Get("tag_count").AsInt(), 2);
			Base::Unlink(Second);
			CHECK_EQ(Root.Get("tag_count").AsInt(), 1);
			Tag.Set("forget_ids", FValue::Ids({}));
			CHECK_EQ(Root.Get("tag_count").AsInt(), 0);
		});

		Run("computed: an app that works a kept field out by another method has that done for the records there are", []
		{
			Begin({"tdeal"});
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				Id = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}})).Id();
				Env.Commit();
			});
			CHECK(Install({"tdealdouble"}));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["t.deal"].Browse({Id}).Get("total").AsInt(), 44); });
		});

		Run("computed: installing an app works nothing out again for the records of the others", []
		{
			Begin({"tspare"});
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["t.spare"], Env.Vals({{"base", 1}}));
				Env.Commit();
			});
			const int Before = GSpareWorkedOut;
			CHECK(Before > 0);
			CHECK(Install({"tapart"}));
			CHECK_EQ(GSpareWorkedOut, Before);
		});

		Run("editable: an app set up again when the server starts leaves what was typed over a worked-out value", []
		{
			const std::string Where = Program().Postgres.empty() ? std::string("memory:typed-over") : FreshSchema("typedover");
			std::string Why;
			CHECK(Start(Where) && Install({"tdeal"}));
			st_id Id = 0;
			AsSystem([&](FEnv& Env)
			{
				Id = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}, {"fee", 7}})).Id();
				Base::Write(Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "tdeal"}}), Env.Vals({{"latest_version", "0.9"}}));
				Env.Commit();
			});
			CHECK(Host::Close(Why) && Host::Open(Where, Why));
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::Search(Env["ir.module.module"], FDomain{{"name", ST_EQ, "tdeal"}}).Get("latest_version").AsStr(), std::string_view("1.0"));
				CHECK_EQ(Env["t.deal"].Browse({Id}).Get("fee").AsInt(), 7);
			});
		});

		Run("changes: a method is told once of all the records on which a field it follows has changed", []
		{
			Begin({"tdeal"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const auto Heard = [&]
			{
				GTold->clear();
				Env.Commit();
				return *GTold;
			};
			const FRecordset One = Base::Create(Env["t.deal"], Env.Vals({{"base", 1}}));
			const FRecordset Two = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}}));
			const std::string First = std::to_string(One.Id());
			const std::string Second = std::to_string(Two.Id());
			CHECK(Heard() == std::vector<std::string>{First + ":none->draft:none->11 " + Second + ":none->draft:none->22"});
			One.Set("state", "sent");
			Two.Set("base", 3);
			CHECK(Heard() == std::vector<std::string>{First + ":draft->sent:11->11 " + Second + ":draft->draft:22->33"});
			One.Set("note", "nobody follows this");
			One.Set("state", "sent"); // as it was
			Two.Set("state", "done");
			Two.Set("state", "draft"); // and back
			CHECK(Heard().empty());
			// What a method changes when it is told is told of in turn.
			One.Set("state", "done");
			CHECK(Heard() == std::vector<std::string>({First + ":sent->done:11->11", "hits of 1, was none, note nobody follows this"}));
			CHECK_EQ(One.Increment("hits", 5), 100);
			CHECK(Heard() == std::vector<std::string>{"hits of 1, was 100, note nobody follows this"});
			// Amounts added in the database's own step are told of too, with what each held, and read again from it (F6).
			CHECK_EQ(One.Get("rate").AsFloat(), 0.0);
			Env["t.deal"].Browse({One.Id(), Two.Id()}).AddTo("rate", {1.5, 2});
			CHECK_EQ(One.Get("rate").AsFloat(), 1.5);
			CHECK_EQ(Two.Get("rate").AsFloat(), 2.0);
			CHECK(Heard() == std::vector<std::string>{"rate of 2, was none"});
			One.AddTo("rate", {0.25});
			CHECK(Heard() == std::vector<std::string>{"rate of 1, was 1.5"});
			Two.Set("fee", 1); // typed into, and what is worked out from it
			CHECK(Heard() == std::vector<std::string>{Second + ":draft->draft:33->4"});
			// A link that is cleared because what it named is deleted.
			One.Set("parent_id", FValue::Ref(Two.Id()));
			CHECK_EQ(Heard().size(), size_t(1));
			GTold->clear();
			Base::Unlink(Two); // a step of its own, since it reaches another record: what it changed is told of when it ends
			Env.Commit();
			CHECK(*GTold == std::vector<std::string>{"hits of 1, was 105, note nobody follows this"});
		});

		Run("changes: a method told by two apps hears of the fields of both, and worked-out values tell what they were", []
		{
			Begin({"tdeal", "tdealmore"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset One = Base::Create(Env["t.deal"], Env.Vals({{"base", 5}}));
			const FRecordset Two = Base::Create(Env["t.deal"], Env.Vals({{"base", 1}, {"parent_id", FValue::Ref(One.Id())}}));
			Env.Commit();
			const auto Heard = [&]
			{
				GTold->clear();
				Env.Commit();
				return *GTold;
			};
			One.Set("note", "followed now");
			CHECK(Heard() == std::vector<std::string>{std::to_string(One.Id()) + ":draft->draft:55->55"});
			Two.Set("base", 2);
			CHECK_EQ(Two.Get("low").AsInt(), 1); // asked for in between: what it was is known all the same
			Two.Set("base", 3);
			const std::vector<std::string> Pair = Heard();
			CHECK(std::ranges::find(Pair, "pair 0 2, parent draft") != Pair.end());
			One.Set("state", "sent");
			const std::vector<std::string> Link = Heard();
			CHECK(std::ranges::find(Link, "pair 2 4, parent draft") != Link.end());
			Base::Create(Env["t.deal"], Env.Vals({{"base", 7}}));
			const std::vector<std::string> New = Heard();
			CHECK(std::ranges::find(New, "pair none none, parent none, new") != New.end());
			CHECK_ERROR("one record", Env["t.deal"].Browse({One.Id(), Two.Id()}).IsMadeNow());
		});

		Run("changes: what was told of ends with the telling, also when it fails, and any number may follow in one environment", []
		{
			Begin({"tdeal"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset One = Base::Create(Env["t.deal"], Env.Vals({{"base", 1}}));
			for (int64_t Turn = 0; Turn < 60; ++Turn)
			{
				One.Set("hits", Turn);
				Env.Commit();
			}
			CHECK_ERROR("Before() is for a method that is told of changes", One.Before("hits"));
			CHECK_ERROR("expected one record of 't.deal', got 2", Env["t.deal"].Browse({One.Id(), Base::Create(Env["t.deal"], Env.Vals({{"base", 2}})).Id()}).Before("hits"));
			GTellingFails = true;
			One.Set("state", "sent");
			CHECK_ERROR("not to be told", Env.Commit());
			GTellingFails = false;
			CHECK_ERROR("Before() is for a method that is told of changes", One.Before("state"));
		});

		Run("changes: after a method refuses with no step around it, those told before it are not told again, unless the record changes once more (317)", []
		{
			Begin({"tdeal"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset One = Base::Create(Env["t.deal"], Env.Vals({{"base", 1}}));
			Env.Commit();
			const std::string First = std::to_string(One.Id());
			const auto Heard = [&](bool bRefused)
			{
				GTold->clear();
				GHitsRefused = bRefused;
				if (bRefused)
				{
					CHECK_ERROR("hits refused", Env.Commit());
				}
				else
				{
					Env.Commit();
				}
				GHitsRefused = false;
				return *GTold;
			};
			One.Set("state", "sent");
			One.Set("hits", 5);
			CHECK(Heard(true) == std::vector<std::string>{First + ":draft->sent:11->11"}); // told first, then the other refused
			CHECK(Heard(true).empty());                                                    // only the one that refused is asked again
			CHECK(Heard(false) == std::vector<std::string>{"hits of 1, was none, note none"});
			CHECK(Heard(false).empty());
			// Changed once more after the refusal: whoever follows it hears of all of it.
			One.Set("state", "x");
			One.Set("hits", 6);
			CHECK_EQ(Heard(true).size(), size_t(1));
			One.Set("state", "y");
			CHECK(Heard(false) == std::vector<std::string>({First + ":sent->y:11->11", "hits of 1, was 5, note none"}));
		});

		Run("changes: what is taken back, deleted or only shown in a form is no change", []
		{
			Begin({"tdeal"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset One = Base::Create(Env["t.deal"], Env.Vals({{"base", 1}}));
			const FRecordset Two = Base::Create(Env["t.deal"], Env.Vals({{"base", 2}}));
			Env.Commit();
			GTold->clear();
			Base::Onchange(One, Env.Vals({{"state", "sent"}, {"base", 5}}), "base");
			CHECK_EQ(std::string(Base::Onchange(One, Env.Vals({{"note", "x"}}), "note").Get("state").AsStr()), std::string("looked"));
			GNoFee = true;
			CHECK_ERROR("no fee today", Base::Onchange(One, Env.Vals({{"base", 13}}), "base"));
			GNoFee = false;
			CHECK_ERROR("required", One.Set("fee", FValue())); // nor after one that failed
			Base::Onchange(One, Env.Vals({{"note", "x"}}), "note");
			CHECK_ERROR("required", One.Set("fee", FValue())); // what a form may leave open, a record may not, also right after one
			Two.Set("state", "sent");
			Base::Unlink(Two);
			Env.Commit();
			CHECK(GTold->empty());
			One.Set("state", "sent");
			Env.Rollback();
			Env.Commit();
			CHECK(GTold->empty());
			One.Set("state", "sent"); // what it was before a change that was taken back is forgotten with it
			Env.Rollback();
			AsSystem([&](FEnv& Elsewhere)
			{
				Elsewhere["t.deal"].Browse({One.Id()}).Set("state", "held");
				Elsewhere.Commit();
			});
			GTold->clear();
			One.Set("state", "draft");
			Env.Commit();
			CHECK_EQ(*GTold, FStrings{std::to_string(One.Id()) + ":held->draft:11->11"});
			GTold->clear();
			CHECK_ERROR("no", Env.Atomic([&]
			{
				One.Set("state", "sent");
				Base::Create(Env["t.deal"], Env.Vals({{"base", 3}}));
				throw FError("no");
			}));
			Env.Commit();
			CHECK(GTold->empty());
			CHECK_ERROR("Before() is for a method that is told of changes", One.Before("state"));
			Base::Create(Env["t.restless"], Env.Vals({{"turns", 1}}));
			CHECK_ERROR("'_t_restless' of 't.restless' keeps changing what it is told of", Env.Commit());
		});

		Run("changes: what adds up records of another model is worked out again once one of them is made, changed, put away or deleted", []
		{
			Begin({"twall"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Wall = Base::Create(Env["t.wall"], Env.Vals({{"colour", "red"}}));
			const auto Stands = [&](int64_t Height)
			{ return Wall.Get("height").AsInt() == Height && Wall.Get("twice").AsInt() == Height * 2; };
			CHECK(Stands(0));
			const FRecordset Red = Base::Create(Env["t.brick"], Env.Vals({{"colour", "red"}, {"height", 3}}));
			CHECK(Stands(3));
			const FRecordset Blue = Base::Create(Env["t.brick"], Env.Vals({{"colour", "blue"}, {"height", 4}}));
			CHECK(Stands(3));
			Base::Write(Blue, Env.Vals({{"colour", "red"}}));
			CHECK(Stands(7));
			Red.Set("height", FValue(int64_t{5}));
			CHECK(Stands(9));
			Base::Write(Blue, Env.Vals({{"active", false}}));
			CHECK(Stands(5));
			CHECK_ERROR("no", Env.Atomic([&]
			{
				Base::Unlink(Red);
				CHECK(Stands(0));
				throw FError("no");
			}));
			CHECK(Stands(5));
			Base::Unlink(Red);
			CHECK(Stands(0));
		});

		// The value itself is of the model it adds up: working it out would put it out of date at once
		Run("changes: what adds up records of its own model is there once it is worked out, and anew once another one is made", []
		{
			Begin({"twall"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Wall = Base::Create(Env["t.wall"], Env.Vals({{"colour", "red"}}));
			CHECK_EQ(Wall.Get("alike").AsInt(), 1);
			const FRecordset Second = Base::Create(Env["t.wall"], Env.Vals({{"colour", "red"}}));
			CHECK_EQ(Wall.Get("alike").AsInt(), 2);
			CHECK_EQ(Second.Get("alike").AsInt(), 2);
			Base::Write(Second, Env.Vals({{"colour", "blue"}}));
			CHECK_EQ(Wall.Get("alike").AsInt(), 1);
		});

		Run("changes: a value written to several records is there for each, whatever its method changes for the first, and read anew after it", []
		{
			Begin({"twall"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Red = Base::Create(Env["t.wall"], Env.Vals({{"colour", "red"}}));
			const FRecordset Blue = Base::Create(Env["t.wall"], Env.Vals({{"colour", "blue"}}));
			Base::Write(Env["t.wall"].Browse({Red.Id(), Blue.Id()}), Env.Vals({{"top", 9}}));
			CHECK_EQ(Red.Get("height").AsInt(), 7);
			CHECK_EQ(Blue.Get("height").AsInt(), 7);
			CHECK_EQ(Blue.Get("top").AsInt(), 8);
		});
		Run("changes: what adds up records of another model is followed through a record that delegates to it too", []
		{
			Begin({"twall"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset House = Base::Create(Env["t.house"], Env.Vals({{"colour", "red"}}));
			CHECK_EQ(House.Get("height").AsInt(), 0);
			const FRecordset Brick = Base::Create(Env["t.brick"], Env.Vals({{"colour", "red"}, {"height", 3}}));
			CHECK_EQ(House.Get("height").AsInt(), 3);
			CHECK_EQ(House.Get("twice").AsInt(), 6);
			Base::Write(Brick, Env.Vals({{"height", 5}}));
			CHECK_EQ(House.Get("height").AsInt(), 5);
			CHECK_EQ(House.Get("twice").AsInt(), 10);
		});
		Run("changes: a value whose method searches is told of once it is worked out, not while it is", []
		{
			Begin({"tcount"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Count = Base::Create(Env["t.count"], Env.Vals({{"base", 10}}));
			Env.Commit();
			GTold->clear();
			Base::Write(Count, Env.Vals({{"base", 20}}));
			Env.Commit();
			CHECK_EQ(GTold->size(), size_t{1});
			CHECK_EQ(GTold->at(0), "10->20, 11->21");
		});

		Run("changes: only a value that is kept with the record can be followed, by a method that takes and returns nothing", []
		{
			Begin({});
			constexpr auto Wrong = std::to_array<std::pair<const char*, const char*>>({{"ttolda", "follows the field 'nothing', which model 't.told' does not have"}, {"ttoldb", "follows field 't.told.fee', which is not one value stored with the record"}, {"ttoldc", "follows field 't.told.friend_ids', which is not one value"}, {"ttoldd", "which has to take and return nothing"}});
			for (const auto& [App, Reason] : Wrong)
			{
				std::string Why;
				CHECK(!Install({App}, &Why) && Has(Why, Reason));
			}
		});
	}
} // namespace

extern const FArea ModelsChangeTests;
constinit const FArea ModelsChangeTests("changes", {&AppTwall, &AppTcount, &AppTdeal, &AppTdealmore, &AppTdealdouble, &AppTspare, &AppTapart, &AppTforget, &AppTtolda, &AppTtoldb, &AppTtoldc, &AppTtoldd}, ModelsChangeTestsEach);
