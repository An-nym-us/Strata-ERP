// The rarer uses of the models' own methods: trees that are none, conditions with False, counting
// up, groups by parts of a date, what another user may do, and what a batch is told.
#include "worlds/LoginWorld.h"

#include <cmath>
#include <limits>

using namespace Strata;

static TMethod<void()> MakeNothing{"_t_make_nothing"};
static TMethod<void()> MakeDecidedRank{"_t_make_decided_rank"}, MakeRank{"_t_make_rank"}, TagIt{"_t_tag_it"};

STRATA_STATIC_APP(AppTedge, "tedge", "1.0", "sale")
{
	App.Model("t.edge")
		.Field("size", Integer())
		.Field("name", Char())
		.Field("weight", Float())
		.Field("currency_id", Many2one("res.currency"))
		.Field("worth", Monetary())
		.Field("yes", Boolean())
		.Field("day", Date())
		.Field("at", Datetime())
		.Field("made", Integer().Compute(MakeNothing))
		.Field("kept", Integer().Compute(MakeRank).Stored().Depends({"size"}))
		.Field("tag_ids", Many2many("t.edge_tag"))
		.Field("made_ids", Many2many("t.edge_tag").Compute(MakeNothing))
		.Field("line_ids", One2many("t.edge_line", "edge_id"))
		.Field("seen", Integer().Aside())
		.Field("loud", Integer())
		.Rule("ranked", NSLOCTEXT("tedge", "Ranked", "Only those of a rank"), FDomain{{"kept", ST_GT, 0}}, EPerm::Write, true)
		.Method(MakeNothing, [](TCall<void()>&) {})
		.Method(MakeRank, [](TCall<void()>& Self)
	{
		for (uint32_t At = 0; At < Self.Num(); ++At)
		{
			Self[At].Set("kept", Self[At].Get("size").AsInt() * 10);
		}
	});
	App.Model("t.edge_tag").Field("name", Char());
	App.Model("t.decides").Field("name", Char()).Field("tag_ids", Many2many("t.edge_tag")).Method(Base::DefaultGet, [](TCall<FVals()>& Self)
	{
		FVals Vals = Self.Super();
		Vals.Set("name", "decided");
		Vals.Set("tag_ids", FValue::Ids({1}));
		Vals.Set("rank", 77);
		return Vals;
	});
	// Worked out, and a person may overwrite it.
	App.Extend("t.decides").Field("rank", Integer().Compute(MakeDecidedRank).Depends({"name"}).Stored().Readonly(false)).Method(MakeDecidedRank, [](TCall<void()>& Self)
	{
		for (const FRecordset One : FRecordset(Self))
		{
			One.Set("rank", 5);
		}
	});
	// In the order of what they link to, which is not the order they were made in; and one that follows its own kind.
	App.Model("t.shelf").Order("name desc").Field("name", Char());
	App.Model("t.book").Field("name", Char()).Field("shelf_id", Many2one("t.shelf"));
	App.Model("t.branching").Order("parent_id, name").Field("parent_id", Many2one("t.branching")).Field("name", Char());
	App.Extend("t.decides").Method(TagIt, [](TCall<void()>& Self)
	{
		Self.Set("tag_ids", FValue::Ids({Self.Related("tag_ids").Id(), Base::Create(Self.Env()["t.edge_tag"], Self.Env().Vals({{"name", "made"}})).Id()}));
	}).Onchange("_t_tag_it", {"name"});
	App.Model("t.edge_line").Field("edge_id", Many2one("t.edge").Required().OnDelete(Restrict)).Field("name", Char());
	App.Model("t.edge_heir").Delegate("t.edge", "base_id").Field("base_id", Many2one("t.edge").Required().OnDelete(Cascade)).Field("own", Integer());
	// Its default_get speaks of lists that are not its own to start: one the other record keeps, and one that is worked out.
	App.Model("t.edge_decided").Delegate("t.edge", "base_id").Field("base_id", Many2one("t.edge").Required().OnDelete(Cascade)).Field("own_made_ids", Many2many("t.edge_tag").Compute(MakeNothing)).Method(MakeNothing, [](TCall<void()>&) {}).Method(Base::DefaultGet, [](TCall<FVals()>& Self)
	{
		FVals Vals = Self.Super();
		Vals.Set("tag_ids", FValue::Ids({1}));
		Vals.Set("own_made_ids", FValue::Ids({1}));
		return Vals;
	});
	// Trees, and what is called parent_id and makes none: a text, a link elsewhere, one worked out, one kept on another record.
	App.Model("t.tree").Field("parent_id", Many2one("t.tree")).Field("name", Char()).Field("code", Char().Index());
	App.Model("t.tree_text").Field("parent_id", Char());
	App.Model("t.tree_far").Field("parent_id", Many2one("t.tree"));
	App.Model("t.tree_made").Field("parent_id", Many2one("t.tree_made").Compute(MakeNothing)).Method(MakeNothing, [](TCall<void()>&) {});
	App.Model("t.tree_root").Field("parent_id", Many2one("t.tree_heir")).Field("name", Char());
	App.Model("t.tree_heir").Delegate("t.tree_root", "root_id").Field("root_id", Many2one("t.tree_root").Required().OnDelete(Cascade));
	App.Model("t.bare").LogAccess(false).Field("name", Char());
	App.Model("t.jotted").Field("name", Char()).Field("jot", Char().Stored(false));
	// Kept on two others at once.
	App.Model("t.engine").Field("power", Integer());
	App.Model("t.body").Field("colour", Char());
	App.Model("t.car").Delegate("t.engine", "engine_id").Delegate("t.body", "body_id").Field("engine_id", Many2one("t.engine").Required().OnDelete(Cascade)).Field("body_id", Many2one("t.body").Required().OnDelete(Cascade));
	// A link read through another link, declared before the one it reads is known.
	App.Extend("t.tree").Field("far_parent_id", Related("parent_id.near_parent_id")).Field("near_parent_id", Related("parent_id.parent_id"));
}

// What cannot be: a rule that looks up a tree, and two fields that are each read from the other.
STRATA_STATIC_APP(AppTtreerule, "ttreerule", "1.0", "")
{
	App.Model("t.tree_ruled").Field("parent_id", Many2one("t.tree_ruled")).Rule("below", NSLOCTEXT("ttreerule", "Below", "Those below the first"), FDomain{{"id", ST_CHILD_OF, 1}}, EPerm::Read, true);
}
STRATA_STATIC_APP(AppTcircle, "tcircle", "1.0", "")
{
	App.Model("t.circle").Field("next_id", Many2one("t.circle")).Field("here", Related("next_id.there")).Field("there", Related("next_id.here"));
}

// A link to a model no app installed.
STRATA_STATIC_APP(AppTorphan, "torphan", "1.0", "")
{
	App.Model("t.orphan").Field("name", Char()).Field("thing_id", Many2one("t.nobody")).Field("size", Integer());
}

// Boxes whose room is worked out when it is read, and searched through a method that asks for their sides instead.
static TMethod<void()> MeasureBox{"_t_measure_box"};
static TMethod<FValue(int64_t, FValue)> SearchIsWide{"_t_search_is_wide"}, SearchLabel{"_t_search_label"}, SearchForever{"_t_search_forever"}, SearchNothing{"_t_search_nothing"}, SearchLid{"_t_search_lid"};

STRATA_STATIC_APP(AppTbox, "tbox", "1.0", "")
{
	App.Model("t.box")
		.Field("width", Integer().Groups("base.group_system"))
		.Field("code", Char())
		.Field("active", Boolean().Default(true))
		.Field("lid_id", Many2one("t.box"))
		.Field("is_wide", Boolean().Compute(MeasureBox).Depends({"width"}).Search("_t_search_is_wide"))
		.Field("label", Char().Compute(MeasureBox).Depends({"code"}).Search("_t_search_label"))
		.Field("lid_wide", Boolean().Compute(MeasureBox).Search("_t_search_lid"))
		.Field("forever", Boolean().Compute(MeasureBox).Search("_t_search_forever"))
		.Field("nothing", Boolean().Compute(MeasureBox).Search("_t_search_nothing"))
		.Field("unsearched", Boolean().Compute(MeasureBox))
		.Method(MeasureBox, [](TCall<void()>& Self)
	{
		for (uint32_t At = 0; At < Self.Num(); ++At)
		{
			const FRecordset Box = Self[At];
			Box.Set("is_wide", Box.Sudo().Get("width").AsInt() > 100);
			Box.Set("label", FValue(Self.Env().Hold("Box " + std::string(Box.Get("code").AsStr()))));
			for (const char* Other : {"lid_wide", "forever", "nothing", "unsearched"})
			{
				Box.Set(Other, false);
			}
		}
	}).Method(SearchIsWide, [](TCall<FValue(int64_t, FValue)>& Self, int64_t Comparison, FValue Wanted)
	{
		const FDomain Wide{{"width", ST_GT, 100}};
		return Self.Env().Hold((Comparison == ST_EQ) == Wanted.AsBool() ? Wide : !Wide);
	}).Method(SearchLabel, [](TCall<FValue(int64_t, FValue)>& Self, int64_t, FValue Wanted)
	{
		const std::string Code = std::string(Wanted.AsStr()).substr(4); // gone when this returns: what is given has to be a copy
		const FDomain Same{{"code", ST_EQ, std::string_view(Code)}};
		return Self.Env().Hold(Same);
	}).Method(SearchLid, [](TCall<FValue(int64_t, FValue)>& Self, int64_t, FValue)
	{
		const std::vector<st_id> Wide = Base::Search(Self.Env()["t.box"], FDomain{{"is_wide", ST_EQ, true}}).Ids(); // a search inside the search
		return Self.Env().Hold(FDomain{{"lid_id", ST_IN, FValue::Ids(Wide)}, {"lid_id.is_wide", ST_EQ, true}});
	}).Method(SearchForever, [](TCall<FValue(int64_t, FValue)>& Self, int64_t, FValue)
	{ return Self.Env().Hold(FDomain{{"forever", ST_EQ, true}}); })
		.Method(SearchNothing, [](TCall<FValue(int64_t, FValue)>&, int64_t, FValue)
	{ return FValue(); });
}

// A record rule that asks such a method.
struct FTBoxRuled : TModel<FTBoxRuled>
{
	static constexpr auto _name = "t.box_ruled";

	FInteger Width = Integer("width");
	FBoolean IsWide = Boolean("is_wide").Compute("_t_measure_box").Search("_t_search_is_wide");
	FRecordRule WideRule = Rule("t_box_ruled_wide", FLocText("TBox", "RuleWide", "The wide ones"), FDomain{{"is_wide", ST_EQ, true}}).Global();
};
STRATA_STATIC_APP(AppTboxruled, "tboxruled", "1.0", "")
{
	App.Register<FTBoxRuled>();
	App.Extend("t.box_ruled").Method(MeasureBox, [](TCall<void()>&) {}).Method(SearchIsWide, [](TCall<FValue(int64_t, FValue)>&, int64_t, FValue)
	{ return FValue(); });
}

static const FArea GArea("edges", {&AppTedge, &AppTbox, &AppTboxruled, &AppTtreerule, &AppTcircle, &AppTorphan}, []
{
	Run("values: a number with a fraction becomes a whole one cut towards zero; one past what a whole number holds is refused", []
	{
		Begin({});
		AsSystem([](FEnv& Env)
		{
			const FRecordset Company = Base::Search(Env["res.company"], FDomain());
			for (const auto& [Given, Kept] : {std::pair(2.9, int64_t{2}), std::pair(-2.9, int64_t{-2}), std::pair(-0x1p63, INT64_MIN), std::pair(0x1p63 - 1024, int64_t{0x7ffffffffffffc00})})
			{
				Base::Write(Company, Env.Vals({{"sequence", Given}}));
				CHECK_EQ(Company.Get("sequence").AsInt(), Kept);
			}
			for (const double Wrong : {0x1p63, -0x1p64, 1e300, std::numeric_limits<double>::infinity(), std::nan("")})
			{
				CHECK_ERROR("expects a whole number", Env.Atomic([&]
				{ Base::Write(Company, Env.Vals({{"sequence", Wrong}})); }));
			}
		});
		CHECK_EQ(FValue(1e300).AsInt(), INT64_MAX);
		CHECK_EQ(FValue(-1e300).AsInt(), INT64_MIN);
		CHECK_EQ(FValue(std::nan("")).AsInt(), int64_t{0});
		CHECK_EQ(FValue(-0x1p63).AsInt(), INT64_MIN);
		CHECK_EQ(FValue(-7.5).AsInt(), int64_t{-7});
	});
	Run("apps: a single link to a model no app installed is refused, as a list of links is", []
	{
		Begin({});
		std::string Why;
		CHECK(!Install({"torphan"}, &Why));
		CHECK(Has(Why, "field 't.orphan.thing_id' refers to model 't.nobody', which no installed app defines"));
	});
	Run("searching: a computed field is searched through the method its app gives", []
	{
		Begin({"tbox"});
		st_id Narrow = 0, Wide = 0, Lidded = 0, Uma = 0;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Boxes = Env["t.box"];
			Base::Create(Env["ir.model.access"], Env.Vals({{"name", "boxes"}, {"model_id", FValue::Ref(Env.Ref("tbox.model_t_box").Id())}, {"perm_read", true}}));
			Narrow = Base::Create(Boxes, Env.Vals({{"width", 100}, {"code", "n"}})).Id();
			Wide = Base::Create(Boxes, Env.Vals({{"width", 101}, {"code", "w"}})).Id();
			Lidded = Base::Create(Boxes, Env.Vals({{"width", 5}, {"code", "l"}, {"lid_id", FValue::Ref(Wide)}})).Id();
			Base::Create(Boxes, Env.Vals({{"width", 500}, {"code", "w"}, {"active", false}}));
			Uma = Base::Create(Env["res.users"], Env.Vals({{"name", "Uma"}, {"login", "uma"}, {"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}})).Id();
			Env.Commit();
		});
		for (const st_id Who : {st_id{0}, Uma}) // the system, and someone from whom the width is kept: the app asks for it, not they
		{
			const auto Handle = Who ? Host::NewEnvAs(Who) : Host::NewEnv();
			FEnv Env(Handle.get());
			const auto Found = [&](const FDomain& Conditions)
			{ return Base::Search(Env["t.box"], Conditions).Ids(); };
			CHECK_EQ(Found({{"is_wide", ST_EQ, true}}), (std::vector<st_id>{Wide}));
			CHECK_EQ(Found({{"is_wide", ST_NE, true}}), (std::vector<st_id>{Narrow, Lidded}));
			CHECK_EQ(Found(!FDomain{{"is_wide", ST_EQ, true}}), (std::vector<st_id>{Narrow, Lidded}));
			CHECK_EQ(Found({{"label", ST_EQ, "Box w"}}), (std::vector<st_id>{Wide}));
			CHECK_EQ(Found({{"lid_id.is_wide", ST_EQ, true}}), (std::vector<st_id>{Lidded}));
			CHECK_EQ(Found({{"lid_wide", ST_EQ, true}}), (std::vector<st_id>{Lidded}));
			FDomain Many{{"is_wide", ST_EQ, true}};
			for (int Turn = 0; Turn < 12; ++Turn) // side by side, not one inside another
			{
				Many = Many && FDomain{{"is_wide", ST_EQ, true}};
			}
			CHECK_EQ(Found(Many), (std::vector<st_id>{Wide}));
			CHECK_ERROR("gives a condition on the field itself", Found({{"forever", ST_EQ, true}}));
			CHECK_ERROR("'_t_search_nothing' gave no conditions", Found({{"nothing", ST_EQ, true}}));
			CHECK_ERROR("it is not stored", Found({{"unsearched", ST_EQ, true}}));
			CHECK_ERROR("it is not stored", Found(FDomain().OrderBy("is_wide")));
		}
		const auto Handle = Host::NewEnvAs(Uma);
		FEnv Env(Handle.get());
		CHECK_ERROR("has no field 'width'", Base::Search(Env["t.box"], FDomain{{"is_wide", ST_EQ, true}, {"width", ST_GT, 100}})); // what they ask themselves is still refused
		// Kept past the method: the words and ids are copies.
		const std::vector<st_id> Ids{Narrow, Wide};
		const FDomain Plain{{"code", ST_EQ, "w"}, {"id", ST_IN, FValue::Ids(Ids)}};
		const st_domain* const Copy = static_cast<const st_domain*>(Env.Hold(Plain).Raw.u.p);
		CHECK(Copy->n == 2 && Copy->terms[0].value.u.s != Plain.Raw().terms[0].value.u.s && Copy->terms[1].value.u.ids != Plain.Raw().terms[1].value.u.ids);
		CHECK(std::string_view(Copy->terms[0].value.u.s, Copy->terms[0].value.len) == "w" && Copy->terms[1].value.u.ids[1] == Wide);
	});

	Run("searching: a record rule is about what the records hold, and asks no method", []
	{
		Begin({});
		std::string Why;
		CHECK(!Install({"tboxruled"}, &Why) && Has(Why, "searching on 't.box_ruled.is_wide' asks a method, which a rule cannot"));
		CHECK(!Install({"ttreerule"}, &Why) && Has(Why, "child_of and parent_of cannot be used in a rule"));
	});

	Run("related: two fields that are each read from the other are refused", []
	{
		Begin({});
		std::string Why;
		CHECK(!Install({"tcircle"}, &Why) && Has(Why, "is a related field that, through other related fields, reads itself"));
	});

	Run("searching: only a model whose parent_id leads to its own records has a tree", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Top = Base::Create(Env["t.tree"], Env.Vals({{"name", "top"}})), Below = Base::Create(Env["t.tree"], Env.Vals({{"name", "below"}, {"parent_id", FValue::Ref(Top.Id())}}));
		CHECK_EQ(Sorted(Base::Search(Env["t.tree"], FDomain{{"id", ST_CHILD_OF, FValue::Ref(Top.Id())}}).Ids()), Sorted({Top.Id(), Below.Id()}));
		for (const char* Model : {"t.tree_text", "t.tree_far", "t.tree_made", "t.tree_heir"})
		{
			CHECK_ERROR("has no 'parent_id' that makes a tree", Base::Search(Env[Model], FDomain{{"id", ST_CHILD_OF, FValue::Ref(1)}}));
		}
	});

	Run("money: one amount written to records in several currencies rounds alike in each, or is refused (F11)", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Edges = Env["t.edge"];
		const FValue Usd = FValue::Ref(Env.Ref("base.USD").Id()), Eur = FValue::Ref(Env.Ref("base.EUR").Id()), Jpy = FValue::Ref(Env.Ref("base.JPY").Id());
		const FRecordset Dollars = Base::Create(Edges, Env.Vals({{"currency_id", Usd}}));
		const FRecordset Euros = Base::Create(Edges, Env.Vals({{"currency_id", Eur}}));
		const FRecordset Yen = Base::Create(Edges, Env.Vals({{"currency_id", Jpy}}));
		const auto Worth = [](const FRecordset& Each)
		{ return Each.Get("worth").AsFloat(); };
		Base::Write(Edges.Browse({Dollars.Id(), Euros.Id()}), Env.Vals({{"worth", 2.675}})); // two decimals both
		CHECK(Worth(Dollars) == 2.68 && Worth(Euros) == 2.68);
		Base::Write(Edges.Browse({Dollars.Id(), Yen.Id()}), Env.Vals({{"worth", 12.0}})); // whole in yen too
		CHECK(Worth(Dollars) == 12.0 && Worth(Yen) == 12.0);
		CHECK_ERROR("different currencies that round it differently", Base::Write(Edges.Browse({Dollars.Id(), Yen.Id()}), Env.Vals({{"worth", 2.5}})));
		CHECK_ERROR("different currencies that round it differently", Base::Write(Edges.Browse({Yen.Id(), Dollars.Id()}), Env.Vals({{"worth", 2.5}})));
		CHECK(Worth(Dollars) == 12.0 && Worth(Yen) == 12.0);                                                   // nothing was written
		Base::Write(Edges.Browse({Dollars.Id(), Yen.Id()}), Env.Vals({{"worth", 2.5}, {"currency_id", Usd}})); // the currency written counts
		CHECK(Worth(Dollars) == 2.5 && Worth(Yen) == 2.5);
	});

	Run("delegating: a record kept on two others passes each what is its own", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		Base::Create(Env["t.body"], Env.Vals({{"colour", "none"}}));                                            // so that the two are not the same number
		CHECK_ERROR("does not exist", Base::Write(Env["t.edge"].Browse({987654}), Env.Vals({{"worth", 1.0}}))); // an amount asks the record for its currency
		const FRecordset Car = Base::Create(Env["t.car"], Env.Vals({{"power", 70}, {"colour", "red"}}));
		Base::Write(Car, Env.Vals({{"colour", "blue"}, {"power", 90}}));
		CHECK(Car.Related("engine_id").Get("power").AsInt() == 90 && Car.Related("body_id").Get("colour").AsStr() == "blue");
	});

	Run("related: a link that is read through other links gives records, whatever the order they are declared in", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		std::vector<FRecordset> Line;
		for (int Depth = 0; Depth < 4; ++Depth)
		{
			Line.push_back(Base::Create(Env["t.tree"], Env.Vals({{"name", "n"}, {"parent_id", Line.empty() ? FValue() : FValue::Ref(Line.back().Id())}})));
		}
		CHECK(Line[3].Related("near_parent_id").Id() == Line[1].Id() && Line[3].Related("far_parent_id").Id() == Line[0].Id());
	});

	Run("searching: False means 'has none', and a field never set counts as false, 0 or an empty text, as in Odoo", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Edges = Env["t.edge"];
		const FRecordset Tag = Base::Create(Env["t.edge_tag"], Env.Vals({{"name", "tag"}}));
		const st_id Full = Base::Create(Edges, Env.Vals({{"name", "full"}, {"size", 2}, {"weight", 1.5}, {"worth", 3.0}, {"yes", true}, {"day", "2026-03-04"}, {"tag_ids", FValue::Ids({Tag.Id()})}})).Id();
		const st_id Zero = Base::Create(Edges, Env.Vals({{"name", "zero"}, {"size", 0}, {"weight", 0.0}, {"worth", 0.0}, {"yes", false}})).Id();
		const st_id Bare = Base::Create(Edges, Env.Vals({{"size", FValue()}})).Id();
		const auto Found = [&](const char* Field, uint32_t OperatorCode, const FValue& Value)
		{ return Sorted(Base::Search(Edges, FDomain{{Field, static_cast<st_op>(OperatorCode), Value}}).Ids()); };
		CHECK_EQ(Found("name", ST_EQ, false), Sorted({Bare}));
		CHECK_EQ(Found("name", ST_NE, false), Sorted({Full, Zero}));
		CHECK_EQ(Found("day", ST_EQ, false), Sorted({Zero, Bare}));
		CHECK_EQ(Found("tag_ids", ST_EQ, false), Sorted({Zero, Bare}));
		CHECK_EQ(Found("tag_ids", ST_NE, false), Sorted({Full}));
		CHECK_EQ(Found("tag_ids", ST_EQ, FValue()), Sorted({Zero, Bare}));
		CHECK_EQ(Found("tag_ids", ST_EQ, FValue::Ref(Tag.Id())), Sorted({Full}));
		CHECK_EQ(Found("yes", ST_EQ, true), Sorted({Full}));
		for (const FValue& No : {FValue(false), FValue()})
		{
			CHECK_EQ(Found("yes", ST_EQ, No), Sorted({Zero, Bare}));
			CHECK_EQ(Found("yes", ST_NE, No), Sorted({Full}));
			CHECK_EQ(Found("size", ST_EQ, No), Sorted({Zero, Bare}));
		}
		CHECK_EQ(Found("yes", ST_NE, true), Sorted({Zero, Bare}));
		CHECK_EQ(Found("day", ST_LT, "2030-01-01"), Sorted({Full})); // there is no empty day to count as
		for (const char* Number : {"size", "weight", "worth"})
		{ // beside 0, and beside a number on each side of it
			const std::vector<st_id> Nothing = Sorted({Zero, Bare}), All = Sorted({Full, Zero, Bare}), One = {Full}, None;
			CHECK_EQ(Found(Number, ST_EQ, 0), Nothing);
			CHECK_EQ(Found(Number, ST_NE, 0), One);
			CHECK_EQ(Found(Number, ST_LT, 0), None);
			CHECK_EQ(Found(Number, ST_LE, 0), Nothing);
			CHECK_EQ(Found(Number, ST_GT, 0), One);
			CHECK_EQ(Found(Number, ST_GE, 0), All);
			CHECK_EQ(Found(Number, ST_EQ, 1), None);
			CHECK_EQ(Found(Number, ST_NE, 1), All);
			CHECK_EQ(Found(Number, ST_LT, 1), Nothing);
			CHECK_EQ(Found(Number, ST_LE, 1), Nothing);
			CHECK_EQ(Found(Number, ST_GT, 1), One);
			CHECK_EQ(Found(Number, ST_GT, -1), All);
			CHECK_EQ(Found(Number, ST_GE, -1), All);
			CHECK_EQ(Found(Number, ST_LT, -1), None);
		}
		// One group for those, not one for false and one for nothing; a number has a group for none.
		const auto Groups = [&](const char* By)
		{ return Edges.ReadGroup(FDomain(), {By}, {"__count"}).size(); };
		CHECK_EQ(Groups("yes"), size_t(2));
		CHECK_EQ(Groups("size"), size_t(3));
		CHECK_EQ(Found("name", ST_EQ, ""), Sorted({Bare}));
		CHECK_EQ(Found("name", ST_GE, ""), Sorted({Full, Zero, Bare}));
		CHECK_ERROR("expects text", Found("name", ST_EQ, true));
		CHECK_ERROR("takes a record id or a list of them", Found("tag_ids", ST_EQ, true));
		CHECK_EQ(Found("tag_ids", ST_IN, false), Sorted({Zero, Bare}));
	});

	Run("records: what storage would refuse is refused on the line that does it, not later", []
	{
		Begin({"tedge"});
		if (GPostgres.empty())
		{
			return Skip("in memory links are the framework's to look after");
		}
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Trees = Env["t.tree"];
		const auto Below = [&](st_id Parent)
		{
			st_id Made = 0;
			Env.Atomic([&]
			{ Made = Base::Create(Trees, Env.Vals({{"name", "below"}, {"parent_id", FValue::Ref(Parent)}})).Id(); });
			return Made;
		};
		const st_id Top = Base::Create(Trees, Env.Vals({{"name", "top"}})).Id();
		CHECK(Below(Top) > Top);
		// Known to be there a moment ago: taken back with its savepoint, deleted, or undone with everything.
		st_id Gone = 0;
		CHECK_ERROR("on purpose", Env.Atomic([&]
		{
			Gone = Base::Create(Trees, Env.Vals({{"name", "gone"}})).Id();
			throw FError("on purpose");
		}));
		CHECK_ERROR("links to a record that does not exist", Below(Gone));
		const FRecordset Deleted = Base::Create(Trees, Env.Vals({{"name", "deleted"}}));
		const st_id DeletedId = Deleted.Id();
		Base::Unlink(Deleted);
		CHECK_ERROR("links to a record that does not exist", Below(DeletedId));
		CHECK_ERROR("links to a record that does not exist", Env.Atomic([&]
		{ Base::Write(Trees.Browse({Top}), Env.Vals({{"parent_id", FValue::Ref(DeletedId)}})); }));
		// A text too long for its index, which cannot be packed small.
		std::string Long;
		for (uint64_t At = 1; Long.size() < 20000; At = At * 6364136223846793005u + 1442695040888963407u)
		{
			Long += std::to_string(At);
		}
		CHECK_ERROR("A value is too large to be kept", Env.Atomic([&]
		{ Base::Create(Trees, Env.Vals({{"code", Long}})); }));
		CHECK_ERROR("A value is too large to be kept", Env.Atomic([&]
		{ Base::Write(Trees.Browse({Top}), Env.Vals({{"code", Long}})); }));
		Env.Rollback();
		CHECK_ERROR("links to a record that does not exist", Below(Top));
	});

	Run("records: a person whose contact is said to be none gets one, and a batch of no size holds a thousand", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Person = Base::Create(Env["res.users"], Env.Vals({{"name", "Pat"}, {"login", "pat"}, {"partner_id", FValue()}}));
		CHECK_EQ(Person.Related("partner_id").Get("name").AsStr(), std::string_view("Pat"));
		for (int At = 0; At < 1001; ++At)
		{
			Base::Create(Env["t.edge_tag"], Env.Vals({{"name", "tag"}}));
		}
		std::vector<uint32_t> Sizes;
		Env["t.edge_tag"].ForEachBatch(FDomain(), 0, [&](const FRecordset& Batch)
		{ Sizes.push_back(Batch.Num()); });
		CHECK(Sizes == (std::vector<uint32_t>{1000, 1}));
	});

	Run("dates: a moment is read whole or not at all, and one too far away is the furthest there is", []
	{
		FDatetimeValue At;
		CHECK(FDatetimeValue::Parse("2026-12-13 23:59:59", At) && At.ToString() == "2026-12-13 23:59:59");
		for (const char* Not : {"2026-12-13 24:00", "2026-12-13 10:60", "2026-12-13 10:75:00", "2026-12-13 10:00:60", "2026-12-13x10:00", "2026-12-13 10:00:00 "})
		{
			CHECK(!FDatetimeValue::Parse(Not, At));
		}
		CHECK_EQ(FDatetimeValue{0}.AddSeconds(1.5).Micros, int64_t(1500000));
		CHECK_EQ(FDatetimeValue{0}.AddSeconds(9.2e12).Micros, INT64_MAX);
		CHECK_EQ(FDatetimeValue{0}.AddSeconds(-9.2e12).Micros, INT64_MIN);
		CHECK_EQ(FDatetimeValue{INT64_MAX - 5}.AddSeconds(60).Micros, INT64_MAX);
		CHECK_EQ(FDatetimeValue{0}.AddSeconds(1e300).Micros, INT64_MAX);
	});

	Run("records: a stored value that waits to be worked out is not read along as it was", [&]
	{
		Begin({"tedge"});
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Edge = Base::Create(Env["t.edge"], Env.Vals({{"name", "one"}, {"size", 1}}));
			Id = Edge.Id();
			Env.Commit();
		});
		AsSystem([&](FEnv& Env)
		{ CHECK_EQ(Env["t.edge"].Browse({Id}).Get("kept").AsInt(), int64_t(10)); }); // from now on it is read with the others
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Edge = Env["t.edge"].Browse({Id});
			Edge.Set("size", 2);
			CHECK_EQ(Edge.Get("name").AsStr(), std::string_view("one"));
			CHECK_EQ(Edge.Get("kept").AsInt(), int64_t(20));
		});
	});

	Run("records: a list of links starts as the model's own default_get says", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const st_id Tag = Base::Create(Env["t.edge_tag"], Env.Vals({{"name", "one"}})).Id(), Other = Base::Create(Env["t.edge_tag"], Env.Vals({{"name", "two"}})).Id();
		const auto TagsOf = [&](const char* Model, const FVals& Vals)
		{ return Base::Create(Env[Model], Vals).Related("tag_ids").Ids(); };
		CHECK_EQ(TagsOf("t.edge", Env.Vals()), std::vector<st_id>{});
		CHECK_EQ(Base::Create(Env["t.edge"], Env.Vals()).Get("tag_ids").Raw.type, ST_IDS); // an empty list, not nothing
		CHECK_EQ(Base::Create(Env["t.decides"], Env.Vals()).Get("rank").AsInt(), 77);      // it decides for a worked-out field one may overwrite as well
		CHECK_EQ(Base::Create(Env["t.decides"], Env.Vals({{"rank", 3}})).Get("rank").AsInt(), 3);
		CHECK_EQ(TagsOf("t.decides", Env.Vals()), std::vector<st_id>{Tag});
		CHECK_EQ(TagsOf("t.decides", Env.Vals({{"tag_ids", FValue::Ids({Other})}})), std::vector<st_id>{Other}); // what is given wins
		CHECK_EQ(TagsOf("t.decides", Env.Vals({{"tag_ids", FValue()}})), std::vector<st_id>{});                  // also when it is nothing

		// A list the other record keeps, or one that is worked out, is not for it to start.
		const FRecordset Made = Base::Create(Env["t.edge_decided"], Env.Vals());
		Env.Commit();
		CHECK(Made.Related("tag_ids").IsEmpty());
	});

	Run("records: counting up takes one record and a whole number of its own that is kept", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Edges = Env["t.edge"];
		const FRecordset One = Base::Create(Edges, Env.Vals({{"size", 5}})), Other = Base::Create(Edges, Env.Vals({{"size", 7}}));
		CHECK_EQ(One.Increment("size"), int64_t(5)); // the first field there is
		CHECK_EQ(One.Get("size").AsInt(), int64_t(6));
		for (const char* Field : {"name", "nowhere", "made", "kept", "weight"})
		{
			CHECK_ERROR("increment takes one record and a stored whole-number field", One.Increment(Field));
		}
		CHECK_ERROR("increment takes one record and a stored whole-number field", Edges.Browse({One.Id(), Other.Id()}).Increment("size"));
		CHECK_ERROR("increment takes one record and a stored whole-number field", Base::Create(Env["t.edge_heir"], Env.Vals({{"own", 1}})).Increment("size"));
	});

	Run("records: counting down stops at the lowest number allowed, and the record is as it was", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset One = Base::Create(Env["t.edge"], Env.Vals({{"size", 3}})), Empty = Base::Create(Env["t.edge"], Env.Vals({{"name", "no size"}}));
		CHECK(One.IncrementDownTo("size", -2, 0) == std::optional<int64_t>(3));
		CHECK(!One.IncrementDownTo("size", -2, 0)); // one is left: two are not taken
		CHECK_EQ(One.Get("size").AsInt(), int64_t(1));
		CHECK(One.IncrementDownTo("size", -1, 0) == std::optional<int64_t>(1)); // down to the limit itself
		CHECK(!One.IncrementDownTo("size", -1, 0));
		CHECK(One.IncrementDownTo("size", -1, -1) == std::optional<int64_t>(0));                                          // the limit is the caller's
		CHECK(!Empty.IncrementDownTo("size", -1, 0) && Empty.IncrementDownTo("size", 2, 2) == std::optional<int64_t>(0)); // none is 0
		Env.Commit();
		CHECK(One.Get("size").AsInt() == -1 && Empty.Get("size").AsInt() == 2);
		CHECK_ERROR("increment takes one record and a stored whole-number field", One.IncrementDownTo("name", -1, 0));
	});

	Run("records: a field that is not kept holds what it is given for the work at hand, and no table is asked for it", []
	{
		Begin({"tedge"});
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Jotted = Base::Create(Env["t.jotted"], Env.Vals({{"name", "kept"}, {"jot", "not kept"}}));
			CHECK_EQ(Jotted.Get("jot").AsStr(), std::string_view("not kept"));
			Env.Commit();
			Base::Write(Jotted, Env.Vals({{"name", "kept too"}, {"jot", "nor this"}}));
			CHECK_EQ(Jotted.Get("jot").AsStr(), std::string_view("nor this"));
			Env.Commit();
		});
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Found = Base::Search(Env["t.jotted"], FDomain{{"name", ST_EQ, "kept too"}});
			CHECK_EQ(Found.Num(), 1u);
			CHECK(Found.Get("jot").IsNull());
			CHECK_ERROR("it is not stored", Base::Search(Env["t.jotted"], FDomain{{"jot", ST_EQ, "x"}}));
		});
	});

	Run("records: groups by parts of a date, of a moment, and by links", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Edges = Env["t.edge"];
		Base::Create(Edges, Env.Vals({{"day", "2026-03-04"}, {"at", "2026-03-04 10:20:30"}}));
		const auto Groups = [&](std::string_view By)
		{ return Edges.ReadGroup(FDomain(), {By}, {"__count"}).size(); };
		for (const char* Good : {"day:day", "day:month", "day:year", "at:hour", "at:week", "tag_ids", "size"})
		{
			CHECK_EQ(Groups(Good), size_t(1));
		}
		for (const char* Bad : {"day:hour", "day:age", "at:minute", "at:", "size:month"})
		{
			CHECK_ERROR("a date can be grouped by day, week, month, quarter or year, a moment by hour as well", Groups(Bad));
		}
		CHECK_ERROR("totals and groups work on fields stored with the record itself", Groups("made_ids"));
	});

	Run("records: totals leave out what holds nothing, and tell the least and the most in whatever order they come", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Edges = Env["t.edge"];
		for (const FValue& Size : {FValue(5), FValue(), FValue(2), FValue(9), FValue(2)})
		{
			Base::Create(Edges, Env.Vals({{"size", Size}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}}));
		}
		const auto Totals = Edges.ReadGroup(FDomain(), {}, {"size:min", "size:max", "size:count", "size:count_distinct", "size:sum", "size:avg", "currency_id:count"});
		std::vector<double> Numbers;
		for (const FValue& One : Totals[0])
		{
			Numbers.push_back(One.AsFloat());
		}
		CHECK(Numbers == (std::vector<double>{2, 9, 4, 3, 18, 4.5, 5}));
		const auto Kind = [&](std::string_view By)
		{ return Edges.ReadGroup(FDomain(), {By}, {"__count"})[0][0].Raw.type; };
		CHECK(Kind("size") == ST_INT + 0u && Kind("currency_id") == ST_REF + 0u);
		for (const char* Bad : {"made:sum", "tag_ids:count"})
		{
			CHECK_ERROR("totals and groups work on fields stored with the record itself", Edges.ReadGroup(FDomain(), {}, {Bad}));
		}
		CHECK_ERROR("only numbers can be added up or averaged", Edges.ReadGroup(FDomain(), {}, {"name:avg"}));
	});

	Run("searching: an order by a link is the order of the records it leads to, and a tree is followed three steps up", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		for (const char* Name : {"a", "c", "b"})
		{
			const FRecordset Shelf = Base::Create(Env["t.shelf"], Env.Vals({{"name", Name}}));
			Base::Create(Env["t.book"], Env.Vals({{"name", std::string_view(Name)}, {"shelf_id", FValue::Ref(Shelf.Id())}}));
		}
		const auto Books = [&](const char* Order)
		{
			std::string Out;
			for (const FRecordset Book : Base::Search(Env["t.book"], FDomain().OrderBy(Order)))
			{
				Out += Book.Get("name").AsStr();
			}
			return Out;
		};
		CHECK_EQ(Books("shelf_id"), std::string("cba")); // the shelves' own order is backwards
		CHECK_EQ(Books("shelf_id desc"), std::string("abc"));
		// The link itself ends each step: name and link for the record, and for each of the three above it.
		CHECK_EQ(Core::TheRuntime().OwningDatabase().ModelRegistry->Get(Core::MakePermanentName("t.branching"))->Order.size(), size_t(8));
	});

	Run("searching: records that stand side by side in an order come in the order of their numbers", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Tags = Env["t.edge_tag"];
		std::vector<st_id> Made;
		for (int Count = 0; Count < 5; ++Count)
		{
			Made.push_back(Base::Create(Tags, Env.Vals({{"name", "other"}})).Id());
		}
		Env.Commit();
		for (const st_id Id : {Made[2], Made[0]}) // changed later, they lie behind the others in the table
		{
			Base::Write(Tags.Browse({Id}), Env.Vals({{"name", "same"}}));
			Env.Commit();
		}
		Base::Write(Tags.Browse({Made[1], Made[3], Made[4]}), Env.Vals({{"name", "same"}}));
		Env.Commit();
		CHECK_EQ(Base::Search(Tags, FDomain{{"name", ST_EQ, "same"}}.OrderBy("name")).Ids(), Made);
	});

	Run("forms: a record made only to answer a form is in no list of the answer", []
	{
		Begin({"tedge"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const st_id Tag = Base::Create(Env["t.edge_tag"], Env.Vals({{"name", "there"}})).Id();
		const FVals Answer = Base::Onchange(Env["t.decides"], Env.Vals({{"name", "x"}, {"tag_ids", FValue::Ids({Tag})}}), "name");
		const FValue Tags = Answer.Get("tag_ids");
		CHECK(Tags.IsIds() && Tags.Raw.len == 1 && Tags.Raw.u.ids[0] == Tag);
	});

	Run("access: what another user may do is asked of their own rights and rules, with what waits written first", []
	{
		FLoginWorld World(true, {"tedge"});
		AsSystem([&](FEnv& Env)
		{
			const st_id Admin = Env.Ref("base.user_admin").Id();
			CHECK_EQ(Env["sale.order"].Browse({World.Own, World.Other}).AllowedFor(World.Sal).Ids(), std::vector<st_id>{World.Own});
			CHECK(Env["sale.order"].Browse({World.Own, World.Other}).AllowedFor(World.Nia).IsEmpty()); // no right to orders at all
			CHECK(Env["sale.order"].Browse({World.Own}).AllowedFor(0).IsEmpty());                      // nobody
			CHECK(Env["sale.order"].AllowedFor(World.Sal).IsEmpty());
			// The rule asks for a rank, which is worked out later than the record is made.
			const FRecordset Low = Base::Create(Env["t.edge"], Env.Vals({{"size", 0}})), High = Base::Create(Env["t.edge"], Env.Vals({{"size", 1}}));
			Env.Commit();
			Base::Write(Low, Env.Vals({{"size", 3}}));
			Base::Write(High, Env.Vals({{"size", 0}}));
			CHECK_EQ(Env["t.edge"].Browse({Low.Id(), High.Id()}).AllowedFor(Admin, EPerm::Write).Ids(), std::vector<st_id>{Low.Id()});
		});
	});

	Run("access: whom a record may be given to can be the first thing asked", []
	{
		const FLoginWorld World;
		const auto Handle = Host::NewEnv();
		CHECK_EQ(FEnv(Handle.get())["sale.order"].Browse({World.Own}).AllowedFor(World.Sal).Num(), 1u);
	});

	Run("access: deleting no records at all is refused to nobody", []
	{
		const FLoginWorld World;
		const auto Handle = Host::NewEnvAs(World.Nia);
		const FRecordset Lines = FEnv(Handle.get())["sale.order.line"];
		CHECK(Base::Unlink(Lines));
		CHECK_ACCESS("you may not unlink", Base::Unlink(Lines.Browse({World.OwnLine})));
	});

	Run("records: a number kept aside does not say who changed the record, and a model may keep nobody's name", []
	{
		FLoginWorld World(true, {"tedge"});
		st_id Edge = 0;
		AsSystem([&](FEnv& Env)
		{
			Base::Create(Env["ir.model.access"], Env.Vals({{"name", "edges"}, {"model_id", FValue::Ref(Env.Ref("tedge.model_t_edge").Id())}, {"group_id", FValue::Ref(Env.Ref("base.group_user").Id())}, {"perm_read", true}, {"perm_write", true}, {"perm_create", true}, {"perm_unlink", true}}));
			Edge = Base::Create(Env["t.edge"], Env.Vals({{"size", 1}})).Id();
			const FRecordset Bare = Base::Create(Env["t.bare"], Env.Vals({{"name", "a"}}));
			Base::Write(Bare, Env.Vals({{"name", "b"}}));
			Env.Commit();
			CHECK_EQ(std::string(Bare.Get("name").AsStr()), std::string("b"));
			Env.Commit();
			Base::Write(Bare, Env.Vals({{"name", "c"}})); // the first thing of the next piece of work, which is taken back
			Env.Rollback();
			CHECK_EQ(std::string(Bare.Get("name").AsStr()), std::string("b"));
		});
		const auto Handle = Host::NewEnvAs(World.Sal);
		FEnv Env(Handle.get());
		const FRecordset Mine = Env["t.edge"].Browse({Edge});
		const int64_t Before = Mine.Get("write_uid").AsInt();
		Base::Write(Mine, Env.Vals({{"seen", 1}}));
		CHECK_EQ(Mine.Get("write_uid").AsInt(), Before);
		Base::Write(Mine, Env.Vals({{"seen", 2}, {"loud", 1}}));
		CHECK_EQ(Mine.Get("write_uid").AsInt(), World.Sal);
		// What holds a record is not named to someone without the right to it.
		AsSystem([&](FEnv& SystemEnv)
		{
			Env.Commit();
			Base::Create(SystemEnv["t.edge_line"], SystemEnv.Vals({{"name", "line"}, {"edge_id", FValue::Ref(Edge)}}));
			SystemEnv.Commit();
		});
		CHECK_ERROR("it is still in use", Base::Unlink(Env["t.edge"].Browse({Edge})));
		AsSystem([&](FEnv& SystemEnv)
		{ CHECK_ERROR("1 t.edge_line record still refers to it through", Base::Unlink(SystemEnv["t.edge"].Browse({Edge}))); });
	});

	Run("access: a batch knows of the rights changed before it, and its owner of those changed in it", []
	{
		FLoginWorld World(true, {"tedge"});
		const auto Handle = Host::NewEnvAs(2);
		FEnv Env(Handle.get());
		Base::Create(Env.Sudo()["t.edge"], Env.Vals({{"size", 1}}));
		const auto MayRead = [](const FEnv& In)
		{
			try
			{
				return Base::SearchCount(In["t.edge_tag"], FDomain()) == 0;
			}
			catch (const FAccessError&)
			{
				return false;
			}
		};
		const bool bBefore = MayRead(Env);
		Env.Commit();
		const FRecordset Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "No tags"}}));
		Base::Create(Env["ir.model.access"], Env.Vals({{"name", "tags"}, {"model_id", FValue::Ref(Env.Ref("tedge.model_t_edge_tag").Id())}, {"group_id", FValue::Ref(Role.Id())}, {"mode", "forbid"}, {"perm_read", true}}));
		Base::Write(Env["res.users"].Browse({2}), Env.Vals({{"group_ids", FValue::Ids({Env.Ref("base.group_system").Id(), Role.Id()})}}));
		Env["t.edge"].ForEachBatch(FDomain(), 10, [&](const FRecordset& Batch)
		{ CHECK(bBefore && !MayRead(Batch.Env())); });
	});
});
