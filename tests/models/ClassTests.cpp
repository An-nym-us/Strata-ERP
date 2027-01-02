// How an app's models are put together: resolution order, super, overrides, relations, delete rules and
// computed fields, with small apps compiled into the tests.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"
#include "basics/AppHandles.h"
#include "records/Cache.h"
#include "records/Environment.h"
#include "worlds/OtherHost.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifndef _WIN32
#	include <exception>
#	include <pthread.h>
#endif

using namespace Strata;

namespace TestKeys
{
	inline constexpr TMethod<std::string_view()> Who{"t_who"};
	inline constexpr TMethod<int64_t(int64_t)> Add{"t_add"};
	inline constexpr TField<std::string_view> Name{"name"};
} // namespace TestKeys

STRATA_STATIC_APP(AppTa1, "ta1", "1.0", "")
{
	App.Model("t.a")
		.Field("name", Char())
		.Field("ref", Char().Label("Reference").Help("kept").Default("R1"))
		.Field("size", Selection({{"s", "Small"}, {"l", "Large"}}).Default("s"))
		.Method(TestKeys::Who, [](TCall<std::string_view()>&)
	{ return std::string_view("A1"); })
		.Method(TestKeys::Add, [](TCall<int64_t(int64_t)>&, int64_t Value)
	{ return Value + 1; });
}
STRATA_STATIC_APP(AppTa2, "ta2", "1.0", "ta1")
{
	App.Extend("t.a")
		.Field("ref", Override().Required())
		.Field("size", Override().SelectionAdd({{"xl", "Extra large"}}))
		.Method(TestKeys::Who, [](TCall<std::string_view()>& Self)
	{ return Self.Env().Hold("A2>" + std::string(Self.Super())); })
		.Method(TestKeys::Add, [](TCall<int64_t(int64_t)>& Self, int64_t Value)
	{ return Self.Super(Value) * 10; });
}
STRATA_STATIC_APP(AppTa3, "ta3", "1.0", "ta2")
{
	App.Extend("t.a").Field("ref", Integer()); // a different type: earlier attributes no longer apply
}
STRATA_STATIC_APP(AppTb1, "tb1", "1.0", "")
{
	App.Model("t.b").Field("name", Char()).Field("b_only", Integer().Default(7));
}
STRATA_STATIC_APP(AppTb2, "tb2", "1.0", "ta1,tb1")
{
	App.Extend("t.b").Inherit("t.a").Method(TestKeys::Who, [](TCall<std::string_view()>& Self)
	{
		return Self.Env().Hold("B2>" + std::string(Self.Super()));
	});
}
STRATA_STATIC_APP(AppTbad, "tbad", "1.0", "")
{
	App.Extend("t.nowhere").Field("x", Char());
}
STRATA_STATIC_APP(AppTbadpart, "tbadpart", "1.0", "ta1")
{
	App.Extend("t.a").Field("amount", Integer().TextIndex());
}
STRATA_STATIC_APP(AppTdup, "tdup", "1.0", "ta1")
{
	App.Model("t.a").Field("x", Char());
}
STRATA_STATIC_APP(AppTkeep, "tkeep", "1.0", "ta1")
{
	App.Extend("t.a").Field("ghost", Override().Required());
}
STRATA_STATIC_APP(AppTmany1, "tmany1", "1.0", "ta1")
{
	App.Extend("t.a").Field("child_ids", One2many("t.missing", "a_id"));
}
STRATA_STATIC_APP(AppTmany2, "tmany2", "1.0", "ta1,tb1")
{
	App.Extend("t.a").Field("child_ids", One2many("t.b", "name"));
}
STRATA_STATIC_APP(AppTmany3, "tmany3", "1.0", "ta1,tb1")
{
	App.Extend("t.a").Field("left_ids", Many2many("t.b")).Field("right_ids", Many2many("t.b"));
}
// A tree: each node lists its children, and two many2many fields to the same model get a table each.
// Computed fields. tcomp2 adds them to a model that already has records; tcomp3 changes how one is worked out.
namespace ComputeKeys
{
	inline constexpr TField<int64_t> Qty{"qty"};
	inline constexpr TField<double> Price{"price"};
	inline constexpr TField<double> Amount{"amount"};
	inline constexpr TMethod<void()> AmountM{"t_compute_amount"}, SummaryM{"t_compute_summary"}, BothM{"t_compute_both"}, ForgetM{"t_compute_forget"},
		NeverM{"t_compute_never"}, NothingM{"t_compute_nothing"};
} // namespace ComputeKeys
STRATA_STATIC_APP(AppTcomp1, "tcomp1", "1.0", "")
{
	App.Model("t.item").Field("name", Char()).Field("qty", Integer().Default(1)).Field("price", Float());
}
STRATA_STATIC_APP(AppTcomp2, "tcomp2", "1.0", "tcomp1")
{
	App.Extend("t.item")
		.Field("amount", Float().Compute(ComputeKeys::AmountM).Depends({"qty", "price"}).Stored())
		.Field("summary", Char().Compute(ComputeKeys::SummaryM).Depends({"name", "amount"})) // from a computed field; not stored
		.Field("twice", Integer().Compute(ComputeKeys::BothM).Depends({"qty"}))              // one method works out two fields
		.Field("thrice", Integer().Compute(ComputeKeys::BothM).Depends({"qty"}))
		.Field("broken", Float().Compute(ComputeKeys::ForgetM).Depends({"qty"}))
		.Method(ComputeKeys::AmountM, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Record : Self)
		{
			Record.Set(ComputeKeys::Amount, static_cast<double>(Record.Get(ComputeKeys::Qty)) * Record.Get(ComputeKeys::Price));
		}
	}).Method(ComputeKeys::SummaryM, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Record : Self)
		{
			Record.Set("summary", std::string(Record.Get(TestKeys::Name)) + ": " + std::to_string(static_cast<int>(Record.Get(ComputeKeys::Amount))));
		}
	}).Method(ComputeKeys::BothM, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Record : Self)
		{
			Record.Set("twice", Record.Get(ComputeKeys::Qty) * 2);
			Record.Set("thrice", Record.Get(ComputeKeys::Qty) * 3);
		}
	}).Method(ComputeKeys::ForgetM, [](TCall<void()>&) {});
}
STRATA_STATIC_APP(AppTcomp3, "tcomp3", "1.0", "tcomp2")
{
	App.Extend("t.item").Method(ComputeKeys::AmountM, [](TCall<void()>& Self)
	{
		Self.Super();
		for (const FRecordset&& Record : Self)
		{
			Record.Set(ComputeKeys::Amount, Record.Get(ComputeKeys::Amount) + 1.0); // a handling charge on top
		}
	});
}
STRATA_STATIC_APP(AppTcyc, "tcyc", "1.0", "")
{
	App.Model("t.cyc")
		.Field("a", Float().Compute(ComputeKeys::NothingM).Depends({"b"}))
		.Field("b", Float().Compute(ComputeKeys::NothingM).Depends({"a"}))
		.Method(ComputeKeys::NothingM, [](TCall<void()>&) {});
}
STRATA_STATIC_APP(AppTnometh, "tnometh", "1.0", "")
{
	App.Model("t.nm").Field("x", Float().Compute(ComputeKeys::NeverM));
}
STRATA_STATIC_APP(AppTnocode, "tnocode", "1.0", "") // keeps a method to code that it does not have
{
	App.Model("t.nc").CodeMethods("t_compute_nothing, t_compute_never").Method(ComputeKeys::NothingM, [](TCall<void()>&) {});
}
STRATA_STATIC_APP(AppTbaddep, "tbaddep", "1.0", "")
{
	App.Model("t.bd").Field("x", Float().Compute(ComputeKeys::NothingM).Depends({"ghost"})).Method(ComputeKeys::NothingM, [](TCall<void()>&) {});
}
STRATA_STATIC_APP(AppTbadrel, "tbadrel", "1.0", "")
{
	App.Model("t.br").Field("name", Char()).Field("x", Related("name.length"));
}
// A computed value nobody can set cannot be required; one written through to its link can (res.company.name).
STRATA_STATIC_APP(AppTbadreq, "tbadreq", "1.0", "")
{
	App.Model("t.rq").Field("name", Char()).Field("x", Float().Compute(ComputeKeys::NothingM).Required()).Method(ComputeKeys::NothingM, [](TCall<void()>&) {});
}
// Folders form a tree that is deleted as a whole; a file must have a folder and may have an owner.
STRATA_STATIC_APP(AppTdel, "tdel", "1.0", "")
{
	App.Model("t.file") // declared first, so deleting a folder clears a file's owner before it walks down the tree
		.Field("name", Char())
		.Field("folder_id", Many2one("t.folder").Required())
		.Field("owner_id", Many2one("t.folder"));
	App.Model("t.folder")
		.Field("name", Char())
		.Field("parent_id", Many2one("t.folder").OnDelete(Cascade))
		.Field("child_ids", One2many("t.folder", "parent_id"));
}
namespace
{
	// A chain of nodes whose unlink, once the base's has run, writes down how many nodes are left below the parent of those
	// that went: an app that counts what remains (520). One named "refuse" will not go; one with a twin deletes the twin
	// first, and notes whether it was gone at once; one named "keep" stays, moved to the top, and passes on only the others.
	// Counted too: the levels whose records were still there once the base's unlink had run (below what the stack bears).
	int GTwinsGoneAtOnce = 0, GStillThere = 0;
} // namespace
STRATA_STATIC_APP(AppTdeep, "tdeep", "1.0", "")
{
	App.Model("t.d_tally").Field("name", Char()).Field("left", Integer());
	App.Model("t.d_node")
		.Field("name", Char())
		.Field("parent_id", Many2one("t.d_node").OnDelete(Cascade))
		.Field("twin_id", Many2one("t.d_node"))
		.Method(Base::Unlink, [](TCall<bool()>& Self)
	{
		const FEnv Env = Self.Env();
		const FRecordset Nodes = Env["t.d_node"];
		const auto Named = [&](st_op Compare, const char* Name)
		{ return Base::Search(Nodes, FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Self.Ids())}, {.Field = "name", .OperatorCode = Compare, .Value = Name}}); };
		if (!Named(ST_EQ, "refuse").IsEmpty())
		{
			throw FError("this node will not go");
		}
		const FRecordset Twins = Self.Mapped("twin_id");
		if (!Twins.IsEmpty())
		{
			Base::Unlink(Twins);
			GTwinsGoneAtOnce += Twins.Exists().IsEmpty() ? 1 : 0;
		}
		if (const FRecordset Keep = Named(ST_EQ, "keep"); !Keep.IsEmpty())
		{
			Base::Write(Keep, Env.Vals({{"parent_id", FValue()}}));
			return Base::Unlink(Named(ST_NE, "keep"));
		}
		const std::vector<st_id> Mine = Self.Ids();
		std::vector<st_id> Above = Self.Mapped("parent_id").Ids(); // those that stay, of them
		std::erase_if(Above, [&](st_id Id)
		{ return std::ranges::find(Mine, Id) != Mine.end(); });
		const FRecordset Parents = Nodes.Browse(Above);
		const bool bDone = Self.Super();
		GStillThere += Nodes.Browse(Mine).Exists().IsEmpty() ? 0 : 1;
		for (const FRecordset&& Parent : Parents)
		{
			const int64_t Left = Base::SearchCount(Nodes, FDomain{{.Field = "parent_id", .OperatorCode = ST_EQ, .Value = Parent.Id()}});
			Base::Create(Env["t.d_tally"], Env.Vals({{"name", Parent.Get("name").AsStr()}, {"left", Left}}));
		}
		return bDone;
	});
	App.Model("t.d_block").Field("node_id", Many2one("t.d_node").OnDelete(Restrict));
	// Two parts of a node, the first of which forbids that the second goes before it.
	App.Model("t.d_first").Field("node_id", Many2one("t.d_node").OnDelete(Cascade)).Field("second_id", Many2one("t.d_second").OnDelete(Restrict));
	App.Model("t.d_second").Field("node_id", Many2one("t.d_node").OnDelete(Cascade));
}
STRATA_STATIC_APP(AppTdelbad, "tdelbad", "1.0", "")
{
	App.Model("t.x").Field("x_id", Many2one("t.x").Required().OnDelete(SetNull));
}
STRATA_STATIC_APP(AppTtree, "ttree", "1.0", "")
{
	App.Model("t.node")
		.Field("name", Char())
		.Field("parent_id", Many2one("t.node"))
		.Field("child_ids", One2many("t.node", "parent_id"))
		.Field("friend_ids", Many2many("t.node"))
		.Field("rival_ids", Many2many("t.node").Relation("t_node_rival_rel"));
}

STRATA_STATIC_APP(AppTorder, "torder", "1.0", "")
{
	// Best score first; equal scores by name.
	App.Model("t.rank").Order("score desc, name").Field("name", Char().Required()).Field("score", Integer());
}
STRATA_STATIC_APP(AppTbadorder, "tbadorder", "1.0", "")
{
	App.Model("t.unordered").Order("height").Field("name", Char());
}

// Models declared as classes, the way Odoo declares them.
struct FTPet : TModel<FTPet>
{
	STRATA_MODEL_CLASS(FTPet)
	static constexpr auto _name = "t.pet";
	static constexpr auto _description = "Pet";
	static constexpr auto _order = "name";

	FChar Name = Char("name").Required();
	FInteger Age = Integer("age").Default(1);
	FBoolean Tame = Boolean("tame");
	FFloat Weight = Float("weight");
	FSelection Mood = Selection("mood", {{"calm", "Calm"}, {"wild", "Wild"}}).Default("calm");
	TMany2one<FTPet> OwnerId = Many2one("owner_id", "t.pet");
	TOne2many<FTPet> PetIds = One2many("pet_ids", "t.pet", "owner_id");

	STRATA_METHOD("describe", Describe)
	std::string Describe_Implementation()
	{
		return Name + " is " + std::to_string(Age);
	}

	STRATA_METHOD("grow", Grow)
	int64_t Grow_Implementation(int64_t Years)
	{
		int64_t Total = 0;
		for (const FTPet& Pet : *this)
		{
			Pet.Age = Pet.Age + Years;
			Total += Pet.Age;
		}
		return Total;
	}
};

// A second app adds to the same model, building on the first app's class: its fields are members here too.
struct FTPetLoud : TExtend<FTPetLoud, FTPet>
{
	STRATA_MODEL_CLASS(FTPetLoud)
	FBoolean Loud = Boolean("loud");

	STRATA_METHOD("describe", Describe)
	std::string Describe_Implementation(FSuper Super)
	{
		return Super() + (Loud ? "!" : ".");
	}

	STRATA_METHOD("grow", Grow)
	int64_t Grow_Implementation(FSuper Super, int64_t Years)
	{
		return Super(Years * 2);
	}

	// Takes text and gives text: plain std::string on both sides.
	STRATA_METHOD("t_pet_rename", Rename)
	std::string Rename_Implementation(FSuper Super, std::string NewName)
	{
		const std::string Old = Name; // a field the other class declares
		Name = NewName;
		Super(NewName); // nothing to run before this one; the result is not used
		return Old;
	}

	STRATA_METHOD("t_bad_super", BadSuper)
	bool BadSuper_Implementation(FSuper Super)
	{
		const double Wrong = Super(); // the method gives a yes or no, not a number
		return !IsSame(Wrong, 0);
	}
};

STRATA_STATIC_APP(AppTclass1, "tclass1", "1.0", "")
{
	App.Register<FTPet>();
}

// Adding to a model by its name alone also works, without the other app's class.
struct FTPetNote : TModel<FTPetNote>
{
	STRATA_MODEL_CLASS(FTPetNote)
	static constexpr auto _inherit = "t.pet";

	FChar Note = Char("note");
};

STRATA_STATIC_APP(AppTclass2, "tclass2", "1.0", "tclass1")
{
	App.Register<FTPetLoud, FTPetNote>();
}

// Counts what is written to it: an app adds to write the same way.
struct FTCounted : TModel<FTCounted>
{
	STRATA_MODEL_CLASS(FTCounted)
	static constexpr auto _name = "t.counted";
	static constexpr auto _description = "Counted";
	inline static int64_t Writes = 0;

	FChar Name = Char("name");
	TMany2one<FTCounted> ParentId = Many2one("parent_id", "t.counted");
	FReference AboutId = Reference("about_id", {{"t.counted", "Counted"}});
	TMany2many<FTCounted> FriendIds = Many2many("friend_ids", "t.counted");

	STRATA_METHOD("write", OnWrite)
	bool OnWrite_Implementation(FSuper Super, FVals Vals)
	{
		++Writes;
		return Super(Vals);
	}
};

STRATA_STATIC_APP(AppTcounted, "tcounted", "1.0", "")
{
	App.Register<FTCounted>();
}

namespace
{
	void StaticTests()
	{
		Run("resolution order of an extended model is [model, newest, oldest]", []
		{
			CHECK(Fresh({"ta2"}));
			CHECK_EQ(Host::InheritanceOrder("t.a"), (FStrings{"t.a", "ta2:t.a", "ta1:t.a", "base", "base:base"}));
			CHECK_EQ(Host::Chain("t.a", "t_who"), (FStrings{"ta2", "ta1"}));
		});

		Run("super walks the chain newest first", []
		{
			Begin({"ta2"});
			auto Env = Host::NewEnv();
			const FRecordset First = Base::Create(FEnv(Env.get())["t.a"], FEnv(Env.get()).Vals({{"name", "x"}}));
			CHECK_EQ(std::string(TestKeys::Who(First)), std::string("A2>A1"));
			CHECK_EQ(TestKeys::Add(First, 4), int64_t(50)); // (4 + 1) * 10
		});

		Run("a field override changes only the attributes it names", []
		{
			Begin({"ta2"});
			Host::FFieldInfo const Info = Host::Field("t.a", "ref");
			CHECK(Info.bRequired);
			CHECK_EQ(Info.Label, std::string("Reference"));
			CHECK_EQ(Info.DefaultValue, std::string("R1"));
			CHECK_EQ(Info.Type, std::string("char"));
			CHECK_EQ(Info.Apps, std::string("ta1,ta2"));
		});

		Run("selection_add extends the choices", []
		{
			Begin({"ta2"});
			CHECK_EQ(Host::Field("t.a", "size").Selection, std::string("s,l,xl"));
			auto Handle = Host::NewEnv();
			const FRecordset First = Base::Create(FEnv(Handle.get())["t.a"], FEnv(Handle.get()).Vals({{"size", "xl"}}));
			CHECK_EQ(First.Get("size").AsStr(), std::string_view("xl"));
			// A search for text takes a piece of a choice's word, which is no choice itself.
			const auto Found = [&](st_op Operator, std::string_view Text)
			{ return Base::SearchCount(First.Env()["t.a"], FDomain{{.Field = "size", .OperatorCode = Operator, .Value = Text}}); };
			CHECK(Found(ST_LIKE, "x") == 1 && Found(ST_ILIKE, "L") == 1 && Found(ST_EQ_LIKE, "x%") == 1 && Found(ST_NOT_ILIKE, "X") == 0 && Found(ST_LIKE, "s") == 0);
			CHECK_ERROR("does not have the choice 'x'", Found(ST_EQ, "x"));
			CHECK_ERROR("without zero bytes", Found(ST_LIKE, std::string_view("x\0", 2)));
		});

		Run("resolution order through another model matches Odoo's documented example", []
		{
			CHECK(Fresh({"ta2", "tb2"}));
			CHECK_EQ(Host::InheritanceOrder("t.b"), (FStrings{"t.b", "tb2:t.b", "t.a", "ta2:t.a", "ta1:t.a", "tb1:t.b", "base", "base:base"}));
		});

		Run("the classes are built from the apps that are installed, not from all that are mounted", []
		{
			CHECK(Fresh({"ta1"})); // ta2 is mounted too, but not installed
			auto Env = Host::NewEnv();
			const FRecordset First = Base::Create(FEnv(Env.get())["t.a"], FEnv(Env.get()).Vals({{"name", "x"}}));
			CHECK_EQ(std::string(TestKeys::Who(First)), std::string("A1"));
			CHECK_EQ(TestKeys::Add(First, 4), int64_t(5));
			CHECK_EQ(Host::Chain("t.a", "t_who"), (FStrings{"ta1"}));
			CHECK(!Host::Field("t.a", "ref").bRequired);
			CHECK_EQ(Host::Field("t.a", "size").Selection, std::string("s,l"));
			CHECK_ERROR("does not have the choice 'xl'", Base::Create(FEnv(Env.get())["t.a"], FEnv(Env.get()).Vals({{"size", "xl"}})));
		});

		Run("mistakes in an app are refused with a clear message and change nothing", []
		{
			Begin({"ta1"});
			std::string Why;
			CHECK(!Install({"tbad"}, &Why));
			CHECK(Strata::HasPart(Why, "extends model 't.nowhere', which no installed app defines"));
			CHECK(!Install({"tdup"}, &Why));
			CHECK(Strata::HasPart(Why, "is defined by both 'ta1' and 'tdup'"));
			CHECK(!Install({"tkeep"}, &Why));
			CHECK(Strata::HasPart(Why, "overrides field 't.a.ghost', but no installed app defines it"));
			CHECK(!Install({"tmany1"}, &Why));
			CHECK(Strata::HasPart(Why, "refers to model 't.missing', which no installed app defines"));
			CHECK(!Install({"tmany2"}, &Why));
			CHECK(Strata::HasPart(Why, "'t.b.name', which is not a stored many2one field"));
			CHECK(!Install({"tmany3"}, &Why));
			CHECK(Strata::HasPart(Why, "would share the relation table 't_a_t_b_rel'"));
			CHECK(!Install({"tdelbad"}, &Why));
			CHECK(Strata::HasPart(Why, "cannot be cleared when the record it points at is deleted"));
			CHECK(!Install({"missing_app"}, &Why));
			CHECK(Strata::HasPart(Why, "is not mounted"));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "ta1"}));
			auto Env = Host::NewEnv();
			CHECK_ERROR("no model 't.b'", FEnv(Env.get())["t.b"]);
			CHECK_ERROR("has no field 'nope'", Base::Create(FEnv(Env.get())["t.a"], FEnv(Env.get()).Vals({{"nope", 1}})));
		});

		Run("a model that inherits another sees extensions added to it later", []
		{
			CHECK(Fresh({"tb2"})); // t.b inherits t.a; ta2 is not installed yet
			CHECK_EQ(Host::Chain("t.b", "t_who"), (FStrings{"tb2", "ta1"}));
			auto Before = Host::NewEnv();
			const FRecordset OldB = Base::Create(FEnv(Before.get())["t.b"], FEnv(Before.get()).Vals({{"name", "x"}}));
			CHECK(Install({"ta2"})); // extend the parent afterwards
			CHECK_EQ(Host::Chain("t.b", "t_who"), (FStrings{"tb2", "ta2", "ta1"}));
			const auto Env = Host::NewEnv();
			const FRecordset Second = FEnv(Env.get())["t.b"].Browse({OldB.Id()});
			CHECK_EQ(std::string(TestKeys::Who(Second)), std::string("B2>A2>A1"));
			// An environment opened before the install keeps the classes it started with.
			CHECK_EQ(std::string(TestKeys::Who(OldB)), std::string("B2>A1"));
			std::string InBatches; // and so does what it opens beside itself
			OldB.Env()["t.b"].ForEachBatch(FDomain(), 10, [&](const FRecordset& Batch)
			{ InBatches += std::string(TestKeys::Who(Batch[0])); });
			CHECK_EQ(InBatches, std::string("B2>A1"));
			// Fields come along with the inherited model.
			CHECK(Host::Field("t.b", "ref").bFound);
			CHECK(Host::Field("t.b", "b_only").bFound);
		});

		Run("redefining a field with another type starts it afresh", []
		{
			CHECK(Fresh({"ta3"}));
			Host::FFieldInfo const Info = Host::Field("t.a", "ref");
			CHECK_EQ(Info.Type, std::string("integer"));
			CHECK_EQ(Info.Label, std::string("Ref"));
			CHECK(!Info.bRequired);
		});
	}

	void RelationTests()
	{
		Run("a model can relate to itself: a tree, and two separate many-to-many tables", []
		{
			CHECK(Fresh({"ttree"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Nodes = Env["t.node"];
			const FRecordset Root = Base::Create(Nodes, Env.Vals({{"name", "root"}}));
			FRecordset First = Base::Create(Nodes, Env.Vals({{"name", "a"}, {"parent_id", FValue::Ref(Root.Id())}}));
			const FRecordset Second = Base::Create(Nodes, Env.Vals({{"name", "b"}, {"parent_id", FValue::Ref(Root.Id())}}));
			const FRecordset Leaf = Base::Create(Nodes, Env.Vals({{"name", "leaf"}, {"parent_id", FValue::Ref(First.Id())}}));
			CHECK_EQ(NamesOf(Root.Related("child_ids")), (FStrings{"a", "b"}));
			CHECK_EQ(NamesOf(First.Related("child_ids")), (FStrings{"leaf"}));
			CHECK_EQ(Leaf.Related("child_ids").Num(), 0U);
			CHECK_EQ(NamesOf(Leaf.Related("parent_id")), (FStrings{"a"})); // a many2one read as a record
			CHECK_EQ(Root.Related("parent_id").Num(), 0U);

			Base::Write(Leaf, Env.Vals({{"parent_id", FValue::Ref(Second.Id())}})); // moving a child updates both lists
			CHECK_EQ(First.Related("child_ids").Num(), 0U);
			CHECK_EQ(NamesOf(Second.Related("child_ids")), (FStrings{"leaf"}));
			Base::Write(Root, Env.Vals({{"child_ids", FValue::Unlink(First)}})); // the link is optional here, so it is cleared
			CHECK_EQ(NamesOf(Root.Related("child_ids")), (FStrings{"b"}));
			CHECK_EQ(First.Related("parent_id").Num(), 0U);
			Base::Write(Root, Env.Vals({{"child_ids", FValue::Ids({First.Id(), Leaf.Id()})}})); // replace the whole list
			CHECK_EQ(NamesOf(Root.Related("child_ids")), (FStrings{"a", "leaf"}));
			CHECK_EQ(Second.Related("child_ids").Num(), 0U);
			CHECK_EQ(Second.Related("parent_id").Num(), 0U);

			Base::Write(First, Env.Vals({{"friend_ids", FValue::Ids({Second.Id(), Leaf.Id()})}, {"rival_ids", FValue::Ids({Root.Id()})}}));
			CHECK_EQ(NamesOf(First.Related("friend_ids")), (FStrings{"b", "leaf"}));
			CHECK_EQ(NamesOf(First.Related("rival_ids")), (FStrings{"root"}));
			CHECK_EQ(Host::Field("t.node", "friend_ids").Relation, std::string("t_node_t_node_rel"));
			CHECK_EQ(Host::Field("t.node", "rival_ids").Relation, std::string("t_node_rival_rel"));
			CHECK(Host::Field("t.node", "friend_ids").Column1 == "t_node_id" && Host::Field("t.node", "friend_ids").Column2 == "t_node_rel_id"); // Odoo's names when none are given
			CHECK_ERROR("does not refer to other records", First.Related("name"));

			// Searching through the same links.
			CHECK_EQ(NamesOf(Base::Search(Nodes, FDomain{{"parent_id.name", ST_EQ, "root"}})), (FStrings{"a", "leaf"}));
			CHECK_EQ(NamesOf(Base::Search(Nodes, FDomain{{"child_ids.name", ST_EQ, "leaf"}})), (FStrings{"root"}));
			CHECK_EQ(NamesOf(Base::Search(Nodes, FDomain{{"child_ids", ST_NE, FValue()}})), (FStrings{"root"}));
			CHECK_EQ(NamesOf(Base::Search(Nodes, FDomain{{"child_ids", ST_EQ, FValue()}})), (FStrings{"a", "b", "leaf"}));
			CHECK_EQ(NamesOf(Base::Search(Nodes, FDomain{{"friend_ids", ST_IN, FValue::Ids({Second.Id()})}})), (FStrings{"a"}));
			CHECK_EQ(NamesOf(Base::Search(Nodes, FDomain{{"rival_ids.name", ST_EQ, "root"}})), (FStrings{"a"}));
			CHECK_EQ(NamesOf(Base::Search(Nodes, FDomain{{"id", ST_IN, FValue::Ids({Second.Id(), Leaf.Id()})}})), (FStrings{"b", "leaf"}));
			CHECK_EQ(NamesOf(Base::Search(Nodes, FDomain{{"id", ST_NOT_IN, FValue::Ids({Second.Id(), Leaf.Id()})}})), (FStrings{"root", "a"}));

			// Deleting a record clears the optional links that pointed at it.
			CHECK(Base::Unlink(Root));
			CHECK_EQ(First.Related("parent_id").Num(), 0U);
			CHECK_EQ(First.Related("rival_ids").Num(), 0U);
			CHECK_EQ(NamesOf(Base::Search(Nodes, FDomain{{"parent_id", ST_EQ, FValue()}})), (FStrings{"a", "b", "leaf"}));
		});
	}

	void DeleteTests()
	{
		Run("delete rules: a cascade walks down a tree, a required link blocks, an optional link is cleared", []
		{
			CHECK(Fresh({"tdel"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Folders = Env["t.folder"];
			const FRecordset Files = Env["t.file"];
			FRecordset Root = Base::Create(Folders, Env.Vals({{"name", "root"}}));
			const FRecordset Sub = Base::Create(Folders, Env.Vals({{"name", "sub"}, {"parent_id", FValue::Ref(Root.Id())}}));
			const FRecordset Deep = Base::Create(Folders, Env.Vals({{"name", "deep"}, {"parent_id", FValue::Ref(Sub.Id())}}));
			const FRecordset Other = Base::Create(Folders, Env.Vals({{"name", "other"}}));
			const FRecordset File = Base::Create(Files, Env.Vals({{"name", "f"}, {"folder_id", FValue::Ref(Deep.Id())}, {"owner_id", FValue::Ref(Sub.Id())}}));

			// The file sits two levels down and must have a folder, so nothing may go.
			CHECK_ERROR("1 t.file record still refers to it through 'Folder'", Base::Unlink(Root));
			CHECK_EQ(Base::Search(Folders, FDomain{}).Num(), 4U);
			// By then the file's owner had already been cleared; a refused delete puts that back.
			CHECK_EQ(NamesOf(File.Related("owner_id")), (FStrings{"sub"}));
			CHECK_EQ(Base::Search(Files, FDomain{{"owner_id", ST_EQ, FValue()}}).Num(), 0U);

			Base::Write(File, Env.Vals({{"folder_id", FValue::Ref(Other.Id())}}));
			CHECK(Base::Unlink(Root)); // root, sub and deep
			CHECK_EQ(NamesOf(Base::Search(Folders, FDomain{})), (FStrings{"other"}));
			CHECK_EQ(File.Related("owner_id").Num(), 0U); // its optional link to 'sub' was cleared
			CHECK_EQ(NamesOf(File.Related("folder_id")), (FStrings{"other"}));
			CHECK_EQ(Base::Search(Files, FDomain{{"owner_id", ST_EQ, FValue()}}).Num(), 1U);

			// Two folders that are each other's parent: the cascade ends instead of looping.
			const FRecordset FolderX = Base::Create(Folders, Env.Vals({{"name", "x"}}));
			const FRecordset FolderY = Base::Create(Folders, Env.Vals({{"name", "y"}, {"parent_id", FValue::Ref(FolderX.Id())}}));
			Base::Write(FolderX, Env.Vals({{"parent_id", FValue::Ref(FolderY.Id())}}));
			CHECK(Base::Unlink(FolderX));
			CHECK_EQ(NamesOf(Base::Search(Folders, FDomain{})), (FStrings{"other"}));
		});
	}

	// A chain of so many folders below `Top`, saved.
	void MakeFolderChain(const FEnv& Env, st_id Top, int Levels)
	{
		st_id Above = Top;
		for (int Level = 0; Level < Levels; ++Level)
		{
			Above = Base::Create(Env["t.folder"], Env.Vals({{"name", "below"}, {"parent_id", FValue::Ref(Above)}})).Id();
		}
		Env.Commit();
	}

	// A chain of tdeep's nodes, one below the other, the first at the top: their ids, saved.
	std::vector<st_id> MakeNodeChain(const FEnv& Env, const FStrings& Names)
	{
		std::vector<st_id> Ids;
		for (const std::string& Name : Names)
		{
			FVals Vals = Env.Vals({{"name", Name}});
			if (!Ids.empty())
			{
				Vals = Env.Vals({{"name", Name}, {"parent_id", FValue::Ref(Ids.back())}});
			}
			Ids.push_back(Base::Create(Env["t.d_node"], Vals).Id());
		}
		Env.Commit();
		return Ids;
	}

	// What tdeep's nodes wrote down, in order: the name of a parent, and how many were left below it then.
	FStrings Tallies(const FEnv& Env)
	{
		FStrings Out;
		for (const FRecordset&& Tally : Base::Search(Env["t.d_tally"], FDomain().OrderBy("id")))
		{
			Out.push_back(std::string(Tally.Get("name").AsStr()) + " " + std::to_string(Tally.Get("left").AsInt()));
		}
		return Out;
	}

	// Nothing of a delete is left in the environment: no record marked as being deleted, no cascade.
	bool NothingOfADeleteLeft(const FEnv& Env) noexcept
	{
		const Core::FEnv* Host = Core::Owner(Env.Raw());
		return Host->Deleting.empty() && (Host->DeepCascade == nullptr);
	}
} // namespace

// More levels than a stack of 1 MB bears one inside the other (OnSmallStack).
static constexpr size_t ManyLevels = 4000;

namespace
{
	// The same test on a stack of 1 MB, which is what a program begins with on Windows. Linux gives as much as whoever starts the
	// program allows, often 8 MB, on GitHub more and somewhere without end: there it runs on a thread of its own with that much.
	std::function<void()> OnSmallStack(const std::function<void()>& InBody)
	{
#ifdef _WIN32
		return InBody;
#else
		return [Body = InBody]
		{
			struct FWork
			{
				const std::function<void()>* Test;
				std::exception_ptr Problem;
			};
			FWork Work{.Test = &Body, .Problem = nullptr};
			pthread_attr_t Small;
			pthread_t Thread{};
			CHECK_EQ(pthread_attr_init(&Small), 0);
			CHECK_EQ(pthread_attr_setstacksize(&Small, size_t{1024} * 1024), 0);
			const int Refused = pthread_create(&Thread, &Small, [](void* Given) -> void*
			{
				auto& Own = *static_cast<FWork*>(Given);
				try
				{
					(*Own.Test)();
				}
				catch (...)
				{
					Own.Problem = std::current_exception();
				}
				return nullptr;
			}, &Work);
			pthread_attr_destroy(&Small);
			CHECK_EQ(Refused, 0);
			if (Refused == 0)
			{
				pthread_join(Thread, nullptr);
			}
			if (Work.Problem)
			{
				std::rethrow_exception(Work.Problem);
			}
		};
#endif
	}

	void DeepDeleteTests()
	{
		Run("delete rules: of two parts of a record the one that holds the other goes first, in a short chain and below what the stack bears; only there an app still finds its records after the base's unlink (520)", OnSmallStack([]
		{
			CHECK(Fresh({"tdeep"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			for (const size_t Levels : {size_t{3}, size_t{60}, ManyLevels})
			{
				const std::vector<st_id> Chain = MakeNodeChain(Env, FStrings(Levels, "node"));
				const FValue Last = FValue::Ref(Chain.back());
				const st_id Second = Base::Create(Env["t.d_second"], Env.Vals({{"node_id", Last}})).Id();
				Base::Create(Env["t.d_first"], Env.Vals({{"node_id", Last}, {"second_id", FValue::Ref(Second)}}));
				Env.Commit();
				GStillThere = 0;
				CHECK(Base::Unlink(Env["t.d_node"].Browse({Chain.at(0)})));
				Env.Commit();
				CHECK_EQ(GStillThere > 0, Levels == ManyLevels);
				CHECK_EQ(Base::SearchCount(Env["t.d_node"], FDomain{}) + Base::SearchCount(Env["t.d_first"], FDomain{}) + Base::SearchCount(Env["t.d_second"], FDomain{}), int64_t(0));
				CHECK(NothingOfADeleteLeft(Env));
			}
		}));
		Run("delete rules: the top of a chain far longer than a thread's stack could follow goes with all of it, also on a thread of its own as the jobs have (520)", OnSmallStack([]
		{
			CHECK(Fresh({"tdel"}));
			const auto DeleteChain = []
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Top = Base::Create(Env["t.folder"], Env.Vals({{"name", "top"}}));
				MakeFolderChain(Env, Top.Id(), NumberAs<int>(ManyLevels)); // the store in memory reads the whole table at each level: 20,000 took minutes (1061)
				const bool bDone = Base::Unlink(Top);
				const int64_t Left = Base::SearchCount(Env["t.folder"], FDomain{});
				Env.Commit();
				return bDone && Left == 0 && NothingOfADeleteLeft(Env);
			};
			CHECK(DeleteChain());
			bool bOnThread = false;
			std::thread([&]
			{ bOnThread = DeleteChain(); })
				.join(); // a job runs on a thread like this one (ServerJobs.cpp)
			CHECK(bOnThread);
		}));
		Run("delete rules: an app's unlink that counts what is left below a parent once the base's has run counts without what went, in a cascade of two levels and of three (520)", []
		{
			CHECK(Fresh({"tdeep"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const std::vector<st_id> Two = MakeNodeChain(Env, {"two", "a"});
			Base::Create(Env["t.d_node"], Env.Vals({{"name", "b"}, {"parent_id", FValue::Ref(Two.at(0))}}));
			const std::vector<st_id> Three = MakeNodeChain(Env, {"three", "mid", "leaf"});
			Base::Create(Env["t.d_node"], Env.Vals({{"name", "leaf"}, {"parent_id", FValue::Ref(Three.at(1))}}));
			CHECK(Base::Unlink(Env["t.d_node"].Browse({Two.at(1)}))); // one of two: one is left
			CHECK(Base::Unlink(Env["t.d_node"].Browse({Two.at(0), Three.at(0)})));
			Env.Commit();
			CHECK_EQ(Tallies(Env), (FStrings{"two 1", "mid 0", "two 0", "three 0"}));
			CHECK_EQ(Base::SearchCount(Env["t.d_node"], FDomain{}), int64_t(0));
		});
		Run("delete rules: a refusal at the bottom of a chain, short or deeper than the stack bears, takes all of it back and leaves nothing of the delete behind (520)", OnSmallStack([]
		{
			CHECK(Fresh({"tdeep"}));
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			for (const size_t Levels : {size_t{3}, ManyLevels})
			{
				FStrings Names(Levels, "node");
				Names.back() = "refuse";
				const std::vector<st_id> Refusing = MakeNodeChain(Env, Names);
				CHECK_ERROR("this node will not go", Base::Unlink(Env["t.d_node"].Browse({Refusing.at(0)})));
				CHECK(NothingOfADeleteLeft(Env));
				Env.Rollback();
				Base::Write(Env["t.d_node"].Browse({Refusing.back()}), Env.Vals({{"name", "held"}}));
				Base::Create(Env["t.d_block"], Env.Vals({{"node_id", FValue::Ref(Refusing.back())}}));
				Env.Commit();
				CHECK_ERROR("still refers to it", Base::Unlink(Env["t.d_node"].Browse({Refusing.at(0)})));
				CHECK(NothingOfADeleteLeft(Env));
				Env.Rollback();
				CHECK_EQ(Base::SearchCount(Env["t.d_node"], FDomain{{"id", ST_IN, FValue::Ids(Refusing)}}), static_cast<int64_t>(Levels));
			}
		}));
		Run("delete rules: an app's unlink that deletes another record of its model first, or passes on only some of its records, does so in a short chain and below what the stack bears (520)", OnSmallStack([]
		{
			CHECK(Fresh({"tdeep"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			for (const size_t Levels : {size_t{5}, ManyLevels})
			{
				FStrings Names(Levels, "node");
				Names.at(Levels - 3) = "keep"; // with the two below it
				const std::vector<st_id> Chain = MakeNodeChain(Env, Names);
				const st_id Twin = Base::Create(Env["t.d_node"], Env.Vals({{"name", "twin"}})).Id();
				Base::Write(Env["t.d_node"].Browse({Chain.at(Levels - 4)}), Env.Vals({{"twin_id", FValue::Ref(Twin)}}));
				Env.Commit();
				GTwinsGoneAtOnce = 0;
				CHECK(Base::Unlink(Env["t.d_node"].Browse({Chain.at(0)})));
				Env.Commit();
				CHECK_EQ(GTwinsGoneAtOnce, 1);
				CHECK(NothingOfADeleteLeft(Env));
				const std::vector<st_id> Kept(Chain.end() - 3, Chain.end());
				CHECK_EQ(Base::Search(Env["t.d_node"], FDomain().OrderBy("id")).Ids(), Kept);
				CHECK(Env["t.d_node"].Browse({Kept.at(0)}).Get("parent_id").IsNull());
				Base::Write(Env["t.d_node"].Browse({Kept.at(0)}), Env.Vals({{"name", "kept"}}));
				Base::Unlink(Env["t.d_node"].Browse(Kept));
				Env.Commit();
			}
		}));
	}

	void ComputedTests()
	{
		Run("a model can say in which order its records are found", []
		{
			CHECK(Fresh({"torder"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Ranks = Env["t.rank"];
			for (const auto& [Name, Score] : std::vector<std::pair<const char*, int>>{{"mid", 5}, {"zed", 9}, {"abe", 9}, {"low", 1}})
			{
				Base::Create(Ranks, Env.Vals({{"name", Name}, {"score", Score}}));
			}
			Base::Create(Ranks, Env.Vals({{"name", "none"}})); // no score: after every record that has one
			CHECK_EQ(NamesOf(Base::Search(Ranks, FDomain{})), (FStrings{"none", "abe", "zed", "mid", "low"}));
			CHECK_EQ(NamesOf(Base::Search(Ranks, FDomain().Limit(2).Offset(1))), (FStrings{"abe", "zed"}));
			// A search that names an order gets that one instead.
			CHECK_EQ(NamesOf(Base::Search(Ranks, FDomain().OrderBy("score, name"))), (FStrings{"low", "mid", "abe", "zed", "none"}));
			CHECK_EQ(NamesOf(Base::Search(Ranks, FDomain().OrderBy("id"))), (FStrings{"mid", "zed", "abe", "low", "none"}));

			std::string Why;
			CHECK(!Install({"tbadorder"}, &Why));
			CHECK(Strata::HasPart(Why, "has no field 'height' to order by"));
		});

		Run("models declared as classes: fields are members, methods are member functions", []
		{
			CHECK(Fresh({"tclass1"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const auto Pets = Cast<FTPet>(Env["t.pet"]);
			FTPet Rex = Pets.Create({{"name", "Rex"}, {"age", 3}});
			const FTPet Tom = Pets.Create({{"name", "Tom"}, {"owner_id", FValue::Ref(Rex.Id())}, {"weight", 2.5}});

			// Fields read and assign like plain values.
			CHECK_EQ(std::string(Rex.Name), std::string("Rex"));
			CHECK_EQ(int64_t(Rex.Age), 3);
			CHECK_EQ(int64_t(Tom.Age), 1); // the default
			CHECK(Rex.Mood == "calm" && !Rex.Tame);
			Rex.Mood = "wild";
			Rex.Weight = 7.25;
			Rex.Tame = true;
			CHECK(Rex.Mood == "wild" && Rex.Weight == 7.25 && Rex.Tame);
			CHECK_ERROR("mood", Rex.Mood = "sleepy"); // not one of the choices

			// Links read as records.
			CHECK_EQ(Tom.OwnerId.Id(), Rex.Id());
			CHECK_EQ(std::string(Tom.OwnerId->Name), std::string("Rex")); // the arrow gives the linked record's fields
			CHECK_EQ(Tom.OwnerId->Describe(), std::string("Rex is 3"));   // and its methods
			{
				FStrings Owned;
				for (const FTPet& Pet : Rex.PetIds)
				{
					Owned.push_back(Pet.Name);
				}
				CHECK_EQ(Owned, (FStrings{"Tom"}));
			}
			CHECK(!Rex.OwnerId);
			CHECK_EQ(Rex.PetIds.Num(), 1U);
			CHECK_EQ(Rex.PetIds.Sum(&FTPet::Weight), 2.5);
			CHECK_EQ(Rex.PetIds.Sum("weight"), 2.5);
			Tom.OwnerId = FRecordset();
			CHECK(!Tom.OwnerId && Rex.PetIds.IsEmpty());
			Tom.OwnerId = Rex;
			CHECK_EQ(Tom.OwnerId.Id(), Rex.Id());

			// Searching gives objects of the class, in the order the class names.
			FStrings Names;
			for (const FTPet& Pet : Pets.Search(FDomain{}))
			{
				Names.emplace_back(Pet.Name);
			}
			CHECK_EQ(Names, (FStrings{"Rex", "Tom"}));
			CHECK_EQ(Pets.SearchCount(FDomain{{"age", ST_GT, 2}}), 1);

			// Methods are called like member functions, and are the same methods everyone else calls by name.
			CHECK_EQ(Rex.Describe(), std::string("Rex is 3"));
			CHECK_EQ(Pets.Search(FDomain{}).Grow(1), 6); // Rex 4, Tom 2
			CHECK_EQ(std::string(Rex.CallDynamic("describe").AsStr()), std::string("Rex is 4"));
			Env.Commit();

			// A class with _inherit adds a field and overrides both methods; Super() runs what it replaced.
			CHECK(Install({"tclass2"}));
			auto Later = Host::NewEnv();
			const FEnv After(Later.get());
			auto Loud = Cast<FTPetLoud>(Base::Search(After["t.pet"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Rex"}}));
			CHECK_EQ(Cast<FTPet>(Loud).Describe(), std::string("Rex is 4."));
			Loud.Loud = true;
			CHECK_EQ(Loud.Describe(), std::string("Rex is 4!"));
			CHECK_EQ(Loud.Rename("Max"), std::string("Rex"));
			CHECK_EQ(Loud.Describe(), std::string("Max is 4!"));
			CHECK_EQ(std::string(Loud.CallDynamic("t_pet_rename", {FValue("Rex")}).AsStr()), std::string("Max")); // by name, as a remote caller would
			// The extending class has the first class's fields and methods, and walks records as itself.
			CHECK(Loud.Name == "Rex" && Loud.Age == 4 && Loud.Loud);
			for (const FTPetLoud& Each : Loud.Search(FDomain{{.Field = "owner_id", .OperatorCode = ST_NE, .Value = FValue()}}))
			{
				CHECK(Each.Name == "Tom" && !Each.Loud && Each.OwnerId->Name == "Rex");
			}
			const auto Noted = Cast<FTPetNote>(Loud);
			Noted.Note = "barks";
			CHECK(Noted.Note == "barks");
			CHECK_EQ(Cast<FTPet>(Loud).Grow(1), 6); // the override doubles the years: 4 + 2
			CHECK_ERROR("Super() is used as another type", Loud.BadSuper());
		});

		Run("a field given its own value is written, of every kind and also through a const record, and one takes another's", []
		{
			CHECK(Fresh({"tcounted"}));
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const auto All = Cast<FTCounted>(Env["t.counted"]);
			FTCounted Ada = All.Create({{"name", "Ada"}});
			const FTCounted Bob = All.Create({{"name", "Bob"}, {"parent_id", FValue::Ref(Ada.Id())}, {"about_id", "t.counted," + std::to_string(Ada.Id())}, {"friend_ids", FValue::Ids(Ada)}});
			int64_t Before = FTCounted::Writes;
			const auto Written = [&] // since it was asked last
			{ return FTCounted::Writes - std::exchange(Before, FTCounted::Writes); };
			const auto IsLikeBob = [&](const FTCounted& One)
			{ return One.Name == "Bob" && One.ParentId.Id() == Ada.Id() && One.AboutId.Get().Id() == Ada.Id() && One.FriendIds.Get().Ids() == std::vector<st_id>{Ada.Id()}; };

			Ada.Name = Bob.Name;
			Ada.ParentId = Bob.ParentId;
			Ada.AboutId = Bob.AboutId;
			Ada.FriendIds = Bob.FriendIds;
			CHECK(Written() == 4 && IsLikeBob(Ada));
			const FTCounted& Same = Ada;
			Ada.Name = Same.Name;
			CHECK_EQ(Written(), int64_t(1));
			Ada.ParentId = Same.ParentId;
			CHECK_EQ(Written(), int64_t(1));
			Ada.AboutId = Same.AboutId;
			CHECK_EQ(Written(), int64_t(1));
			Ada.FriendIds = Same.FriendIds;
			CHECK(Written() == 1 && IsLikeBob(Ada));

			const FTCounted& Again = Bob;
			Bob.Name = Again.Name;
			CHECK_EQ(Written(), int64_t(1));
			Bob.ParentId = Again.ParentId;
			CHECK_EQ(Written(), int64_t(1));
			Bob.AboutId = Again.AboutId;
			CHECK_EQ(Written(), int64_t(1));
			Bob.FriendIds = Again.FriendIds;
			CHECK(Written() == 1 && IsLikeBob(Bob));
			Bob.Name = "Bea";
			Bob.Name = Ada.Name;
			CHECK(Written() == 2 && IsLikeBob(Bob));

			const auto Passing = [&Bob] // the same record by an object that is gone right after
			{ return Cast<FTCounted>(Bob); };
			Ada.Name = "Eve";
			Ada.ParentId = FRecordset();
			Ada.AboutId = FRecordset();
			Ada.FriendIds = FRecordset();
			CHECK(Written() == 4 && !IsLikeBob(Ada));
			Ada.Name = Passing().Name;
			Ada.ParentId = Passing().ParentId;
			Ada.AboutId = Passing().AboutId;
			Ada.FriendIds = Passing().FriendIds;
			CHECK(Written() == 4 && IsLikeBob(Ada));
			Ada.ParentId = FRecordset();
			Ada.FriendIds = FRecordset();
			static_cast<FMany2one&>(Ada.ParentId) = static_cast<FMany2one&&>(Passing().ParentId); // as fields that do not know the class they lead to
			static_cast<FMany2many&>(Ada.FriendIds) = static_cast<FMany2many&&>(Passing().FriendIds);
			CHECK(Written() == 4 && IsLikeBob(Ada));
		});

		Run("computed fields: mistakes are refused when the app is installed", []
		{
			CHECK(Fresh({"tcomp1"}));
			std::string Why;
			CHECK(!Install({"tcyc"}, &Why));
			CHECK(Strata::HasPart(Why, "depends on itself, directly or through other computed fields"));
			CHECK(!Install({"tnometh"}, &Why));
			CHECK(Strata::HasPart(Why, "is computed by method 't_compute_never', which model 't.nm' does not have"));
			CHECK(!Install({"tnocode"}, &Why) && Has(Why, "model 't.nc' keeps method 't_compute_never' to code, but has no such method"));
			CHECK(!Install({"tbadpart"}, &Why) && Has(Why, "TextIndex() is for a Char or a Text"));
			CHECK(!Install({"tbaddep"}, &Why));
			CHECK(Strata::HasPart(Why, "depends on 'ghost', but model 't.bd' has no field 'ghost'"));
			CHECK(!Install({"tbadrel"}, &Why));
			CHECK(Strata::HasPart(Why, "goes through 't.br.name', which is not a many2one link"));
			CHECK(!Install({"tbadreq"}, &Why));
			CHECK(Strata::HasPart(Why, "field 't.rq.x' is computed and cannot be set, so it cannot be required"));
			CHECK_EQ(Host::Installed(), (FStrings{"base", "tcomp1"}));
		});

		Run("sums: the column is looked at anew once a value was worked out, as that may bring more records and move it", []
		{
			CHECK(Fresh({"tcomp1"}));
			const auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Two = Env["res.company"].Browse({1, 2});
			st_host_api Bringing = *GApi;
			Bringing.ensure_loaded = [](st_env*, st_cache*, uint32_t) -> int
			{ return 1; };
			Bringing.cell_get = [](st_env*, st_cache* Cache, uint32_t Row, uint32_t Slot, st_value* Out) -> int
			{
				Core::FCache& Held = *Core::HostSide(Cache);
				for (int Index = 0; Index < 1000; ++Index)
				{
					Held.AddRow(1'000'000 + NumberAs<st_id>(Held.Ids.size()));
				}
				Held.States.at(Slot).at(Row) = 1;
				Held.Cells.at(Slot).at(Row) = Detail::FractionCell(1.5);
				*Out = Detail::FractionValue(1.5);
				return 1;
			};
			double Sum = 0;
			{
				const FOtherHost Other(&Bringing);
				Sum = Two.Sum(TField<double>{"paper_width"});
			}
			CHECK_EQ(Sum, 3.0);
		});

		Run("computed fields: added to records that exist, shared methods, values built on values, overrides", []
		{
			CHECK(Fresh({"tcomp1"}));
			st_id NutId = 0;
			st_id BoltId = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				NutId = Base::Create(Env["t.item"], Env.Vals({{"name", "nut"}, {"qty", 3}, {"price", 2.5}})).Id();
				Env.Commit();
			}
			CHECK(Install({"tcomp2"})); // the record that is already there gets its values now
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Items = Env["t.item"];
				CHECK_EQ(Items.Browse({NutId}).Get(ComputeKeys::Amount), 7.5);
				CHECK_EQ(Base::Search(Items, FDomain{{"amount", ST_GT, 7.0}}).Num(), 1U);

				const FRecordset Bolt = Base::Create(Items, Env.Vals({{"name", "bolt"}, {"qty", 2}, {"price", 10.0}}));
				BoltId = Bolt.Id();
				CHECK_EQ(Bolt.Get(ComputeKeys::Amount), 20.0);
				CHECK_EQ(Bolt.Get("summary").AsStr(), std::string_view("bolt: 20"));
				Base::Write(Bolt, Env.Vals({{"qty", 5}}));
				CHECK_EQ(Bolt.Get("summary").AsStr(), std::string_view("bolt: 50")); // through the amount, which changed first
				CHECK_EQ(Bolt.Get("twice").AsInt(), int64_t(10));
				CHECK_EQ(Bolt.Get("thrice").AsInt(), int64_t(15));
				Base::Write(Bolt, Env.Vals({{"name", "big bolt"}}));
				CHECK_EQ(Bolt.Get("summary").AsStr(), std::string_view("big bolt: 50"));
				CHECK_EQ(Base::Search(Items, FDomain{{"amount", ST_EQ, 50.0}}).Ids(), (std::vector<st_id>{BoltId}));
				CHECK_EQ(Items.Browse({NutId, BoltId}).Sum(ComputeKeys::Amount), 57.5);
				CHECK_ERROR("method 't_compute_forget' did not set 'broken'", Bolt.Get("broken"));
				CHECK(Host::Field("t.item", "summary").bComputed && !Host::Field("t.item", "summary").bStored);
				Env.Commit();
			}
			CHECK(Install({"tcomp3"})); // another app changes how the amount is worked out
			CHECK_EQ(Host::Chain("t.item", "t_compute_amount"), (FStrings{"tcomp3", "tcomp2"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Bolt = Env["t.item"].Browse({BoltId});
			CHECK_EQ(Bolt.Get(ComputeKeys::Amount), 50.0); // stored values stay until something they depend on changes
			Base::Write(Bolt, Env.Vals({{"price", 20.0}}));
			CHECK_EQ(Bolt.Get(ComputeKeys::Amount), 101.0);
			CHECK_EQ(Bolt.Get("summary").AsStr(), std::string_view("big bolt: 101"));
		});
	}

	void ModelsClassTestsEach()
	{
		StaticTests();
		RelationTests();
		DeleteTests();
		DeepDeleteTests();
		ComputedTests();
	}
} // namespace

extern const FArea ModelsClassTests;
constinit const FArea ModelsClassTests("classes", {&AppTa1, &AppTa2, &AppTa3, &AppTb1, &AppTb2, &AppTbad, &AppTdup, &AppTkeep, &AppTmany1, &AppTmany2, &AppTmany3, &AppTcomp1, &AppTcomp2, &AppTcomp3, &AppTcyc, &AppTnometh, &AppTnocode, &AppTbaddep, &AppTbadpart, &AppTbadrel, &AppTbadreq, &AppTdel, &AppTdeep, &AppTdelbad, &AppTtree, &AppTorder, &AppTbadorder, &AppTclass1, &AppTclass2, &AppTcounted}, ModelsClassTestsEach);
