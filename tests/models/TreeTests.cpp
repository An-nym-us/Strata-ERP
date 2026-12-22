// Trees kept with _parent_store: each record's parent_path as it is made, moved and left without a parent, child_of and
// parent_of read from it, the paths given to records from before, and what a declaration that cannot keep them is told.
#include "Harness.h"

using namespace Strata;

// Declared as a class, as an app writes it; a rule hides what is tagged secret, even from an administrator.
struct FTPlaceHidden : TModel<FTPlaceHidden>
{
	static constexpr auto _name = "t.place_hidden";
	static constexpr auto _description = "Hidden place";
	static constexpr bool _parent_store = true;

	FChar Name = Char("name");
	FChar Tag = Char("tag");
	FMany2one ParentId = Many2one("parent_id", "t.place_hidden");

	FRecordRule NotSecret = Rule("t_place_not_secret", NSLOCTEXT("TPlace", "NotSecret", "Places not tagged secret"), FDomain{{"tag", ST_NE, "secret"}}).Global();
};

STRATA_STATIC_APP(AppTplace, "tplace", "1.0", "")
{
	App.Model("t.place").ParentStore().Field("name", Char()).Field("parent_id", Many2one("t.place"));
	App.Model("t.place_owned").ParentStore().Field("name", Char()).Field("parent_id", Many2one("t.place_owned").OnDelete(Cascade));
	App.Register<FTPlaceHidden>();
}
// A tree by a parent field of another name (_parent_name), as stock.location's location_id: kept with paths, and walked.
struct FTShelf : TModel<FTShelf>
{
	static constexpr auto _name = "t.shelf";
	static constexpr auto _description = "Shelf";
	static constexpr auto _parent_name = "location_id";
	static constexpr bool _parent_store = true;

	FChar Name = Char("name");
	FMany2one LocationId = Many2one("location_id", "t.shelf");
	FMany2one ParentId = Many2one("parent_id", "res.partner"); // a field of that name that is not the tree
};
STRATA_STATIC_APP(AppTshelf, "tshelf", "1.0", "")
{
	App.Register<FTShelf>();
	App.Model("t.box").ParentName("inside_id").Field("name", Char()).Field("inside_id", Many2one("t.box"));
}
STRATA_STATIC_APP(AppTshelfnone, "tshelfnone", "1.0", "")
{
	App.Model("t.shelf_none").ParentName("location_id").ParentStore().Field("name", Char()).Field("parent_id", Many2one("t.shelf_none"));
}
// Another app, to make the tables again.
STRATA_STATIC_APP(AppTplacemore, "tplacemore", "1.0", "")
{
	App.Model("t.place_more").Field("name", Char());
}
STRATA_STATIC_APP(AppTplacefar, "tplacefar", "1.0", "")
{
	App.Model("t.place_far").ParentStore().Field("parent_id", Many2one("res.partner"));
}
STRATA_STATIC_APP(AppTplacenone, "tplacenone", "1.0", "")
{
	App.Model("t.place_none").ParentStore().Field("name", Char());
}
STRATA_STATIC_APP(AppTplacenumber, "tplacenumber", "1.0", "")
{
	App.Model("t.place_number").ParentStore().Field("parent_id", Many2one("t.place_number")).Field("parent_path", Integer());
}
// A parent_id that makes no tree of its own records: several at once, not kept, or worked out from another field.
STRATA_STATIC_APP(AppTplacemany, "tplacemany", "1.0", "")
{
	App.Model("t.place_many").ParentStore().Field("parent_id", Many2many("t.place_many"));
}
STRATA_STATIC_APP(AppTplaceloose, "tplaceloose", "1.0", "")
{
	App.Model("t.place_loose").ParentStore().Field("parent_id", Many2one("t.place_loose").Stored(false));
}
STRATA_STATIC_APP(AppTplaceworked, "tplaceworked", "1.0", "")
{
	TMethod<void()> Work{"t_work_parent"};
	Work.Bind();
	App.Model("t.place_worked").ParentStore().Field("parent_id", Many2one("t.place_worked").Compute(Work).Stored()).Method(Work, [](TCall<void()>&) {});
}
// A parent_path of its own that the host cannot keep: not stored, or worked out from another field.
STRATA_STATIC_APP(AppTplacepathloose, "tplacepathloose", "1.0", "")
{
	App.Model("t.place_path_loose").ParentStore().Field("parent_id", Many2one("t.place_path_loose")).Field("parent_path", Char().Stored(false));
}
STRATA_STATIC_APP(AppTplacepathworked, "tplacepathworked", "1.0", "")
{
	TMethod<void()> Work{"t_work_path"};
	Work.Bind();
	App.Model("t.place_path_worked").ParentStore().Field("parent_id", Many2one("t.place_path_worked")).Field("parent_path", Char().Compute(Work).Stored()).Method(Work, [](TCall<void()>&) {});
}

namespace
{
	std::string PathOf(const FRecordset& Record)
	{
		return std::string(Record.Get("parent_path").AsStr());
	}
	std::string Path(std::initializer_list<st_id> Ids)
	{
		std::string Text;
		for (const st_id Id : Ids)
		{
			Text += std::to_string(Id) + "/";
		}
		return Text;
	}
	std::vector<st_id> Found(const FRecordset& Model, st_op Operator, const FValue& Value)
	{
		return Sorted(Base::Search(Model, FDomain{{"id", Operator, Value}}).Ids());
	}
} // namespace

static const FArea GArea("trees", {&AppTshelf, &AppTshelfnone, &AppTplace, &AppTplacemore, &AppTplacefar, &AppTplacenone, &AppTplacenumber, &AppTplacemany, &AppTplaceloose, &AppTplaceworked, &AppTplacepathloose, &AppTplacepathworked}, []
{
	Run("trees: _parent_store keeps each record's path as it is made and moved, and child_of and parent_of read it", []
	{
		Begin({"tplace"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Places = Env["t.place"];
		const auto Make = [&](const char* Name, st_id Parent)
		{ return Base::Create(Places, Env.Vals({{"name", Name}, {"parent_id", Parent ? FValue::Ref(Parent) : FValue()}, {"parent_path", "9/9/"}})); };
		const FRecordset A = Make("a", 0), B = Make("b", A.Id()), C = Make("c", B.Id()), D = Make("d", 0);
		CHECK_EQ(PathOf(A), Path({A.Id()})); // what a caller gives for it is ignored
		CHECK_EQ(PathOf(C), Path({A.Id(), B.Id(), C.Id()}));
		CHECK_EQ(Found(Places, ST_CHILD_OF, FValue::Ref(A.Id())), Sorted({A.Id(), B.Id(), C.Id()}));
		CHECK_EQ(Found(Places, ST_CHILD_OF, FValue::Ids({B.Id(), D.Id()})), Sorted({B.Id(), C.Id(), D.Id()}));
		CHECK_EQ(Found(Places, ST_PARENT_OF, FValue::Ref(C.Id())), Sorted({A.Id(), B.Id(), C.Id()}));
		CHECK_EQ(Found(Places, ST_PARENT_OF, FValue::Ids({B.Id(), D.Id()})), Sorted({A.Id(), B.Id(), D.Id()}));
		CHECK(Found(Places, ST_CHILD_OF, FValue::Ref(987654)).empty());

		// Moved, with all below it; then to the top.
		Base::Write(B, Env.Vals({{"parent_id", FValue::Ref(D.Id())}}));
		CHECK_EQ(PathOf(C), Path({D.Id(), B.Id(), C.Id()}));
		CHECK_EQ(Found(Places, ST_CHILD_OF, FValue::Ref(A.Id())), (std::vector<st_id>{A.Id()}));
		CHECK_EQ(Found(Places, ST_CHILD_OF, FValue::Ref(D.Id())), Sorted({B.Id(), C.Id(), D.Id()}));
		Base::Write(B, Env.Vals({{"parent_id", FValue()}}));
		CHECK(PathOf(B) == Path({B.Id()}) && PathOf(C) == Path({B.Id(), C.Id()}));
		Base::Write(B, Env.Vals({{"name", "b again"}})); // the rest of a record leaves its place alone
		CHECK_EQ(PathOf(C), Path({B.Id(), C.Id()}));

		// Never below itself: not under itself, nor under one below it; of several, none moves when one cannot.
		CHECK_ERROR("cannot be put below itself", Base::Write(B, Env.Vals({{"parent_id", FValue::Ref(B.Id())}})));
		CHECK_ERROR("cannot be put below itself", Base::Write(B, Env.Vals({{"parent_id", FValue::Ref(C.Id())}})));
		CHECK_ERROR("cannot be put below itself", Base::Write(Places.Browse({A.Id(), B.Id()}), Env.Vals({{"parent_id", FValue::Ref(C.Id())}})));
		CHECK(PathOf(A) == Path({A.Id()}) && PathOf(C) == Path({B.Id(), C.Id()}));
		// Two moved at once, one below the other: each keeps the place the write gives it.
		Base::Write(Places.Browse({C.Id(), B.Id()}), Env.Vals({{"parent_id", FValue::Ref(A.Id())}}));
		CHECK(PathOf(B) == Path({A.Id(), B.Id()}) && PathOf(C) == Path({A.Id(), C.Id()}));

		// A parent that goes leaves those below it at the top of their own tree; one that takes them along leaves nothing.
		Base::Write(C, Env.Vals({{"parent_id", FValue::Ref(B.Id())}}));
		Base::Unlink(A);
		CHECK(PathOf(B) == Path({B.Id()}) && PathOf(C) == Path({B.Id(), C.Id()}));
		CHECK_EQ(Found(Places, ST_PARENT_OF, FValue::Ref(C.Id())), Sorted({B.Id(), C.Id()}));
		const FRecordset Owned = Env["t.place_owned"];
		const FRecordset Top = Base::Create(Owned, Env.Vals({{"name", "top"}}));
		const FRecordset Under = Base::Create(Owned, Env.Vals({{"name", "under"}, {"parent_id", FValue::Ref(Top.Id())}}));
		Base::Unlink(Top);
		CHECK(Base::Search(Owned, FDomain()).IsEmpty() && Under.Exists().IsEmpty());
		Env.Commit();
	});

	Run("trees: a model may name the field its tree is made of (_parent_name), kept with paths or walked a level at a time", []
	{
		Begin({"tshelf"});
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Shelves = Env["t.shelf"], Boxes = Env["t.box"];
		const auto Make = [&](const FRecordset& Model, const char* Field, const char* Name, st_id Parent)
		{ return Base::Create(Model, Env.Vals({{"name", Name}, {Field, Parent ? FValue::Ref(Parent) : FValue()}})); };
		const FRecordset A = Make(Shelves, "location_id", "a", 0), B = Make(Shelves, "location_id", "b", A.Id()), C = Make(Shelves, "location_id", "c", B.Id());
		CHECK_EQ(PathOf(C), Path({A.Id(), B.Id(), C.Id()}));
		CHECK_EQ(Found(Shelves, ST_CHILD_OF, FValue::Ref(B.Id())), Sorted({B.Id(), C.Id()}));
		CHECK_EQ(Found(Shelves, ST_PARENT_OF, FValue::Ref(C.Id())), Sorted({A.Id(), B.Id(), C.Id()}));
		CHECK_ERROR("cannot be put below itself", Base::Write(A, Env.Vals({{"location_id", FValue::Ref(C.Id())}})));
		const FRecordset Outer = Make(Boxes, "inside_id", "outer", 0), Inner = Make(Boxes, "inside_id", "inner", Outer.Id());
		CHECK_EQ(Found(Boxes, ST_CHILD_OF, FValue::Ref(Outer.Id())), Sorted({Outer.Id(), Inner.Id()}));
		CHECK_EQ(Found(Boxes, ST_PARENT_OF, FValue::Ref(Inner.Id())), Sorted({Outer.Id(), Inner.Id()}));
		std::string Why;
		CHECK(!Install({"tshelfnone"}, &Why) && Has(Why, "so it needs a stored 'location_id' that leads to its own records"));
	});
	Run("trees: records from before a model kept paths get theirs when the tables are made again; a circle stands alone", []
	{
		Begin({"tplace"});
		st_id A = 0, B = 0, C = 0, X = 0, Y = 0;
		{
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Places = Env["t.place"];
			A = Base::Create(Places, Env.Vals({{"name", "a"}})).Id();
			B = Base::Create(Places, Env.Vals({{"name", "b"}, {"parent_id", FValue::Ref(A)}})).Id();
			C = Base::Create(Places, Env.Vals({{"name", "c"}, {"parent_id", FValue::Ref(B)}})).Id();
			X = Base::Create(Places, Env.Vals({{"name", "x"}})).Id();
			Y = Base::Create(Places, Env.Vals({{"name", "y"}, {"parent_id", FValue::Ref(X)}})).Id();
			Core::IStore& Store = Core::Owner(Env.Raw())->Store();
			Store.Update("t_place", {A, B, C, X, Y}, {{"parent_path", Core::FVal{}}}); // as a database from before has them
			Store.Update("t_place", {X}, {{"parent_id", Core::FVal::From(FValue::Ref(Y).Raw)}});
			Env.Commit();
		}
		CHECK(Install({"tplacemore"}));
		auto Handle = Host::NewEnv();
		FEnv Env(Handle.get());
		const FRecordset Places = Env["t.place"];
		CHECK_EQ(PathOf(Places.Browse({C})), Path({A, B, C}));
		CHECK(PathOf(Places.Browse({X})) == Path({X}) && PathOf(Places.Browse({Y})) == Path({Y}));
		CHECK_EQ(Found(Places, ST_CHILD_OF, FValue::Ref(A)), Sorted({A, B, C}));
		{ // moved where nothing below it was read yet: those below get their new paths all the same
			auto Moving = Host::NewEnv();
			FEnv Other(Moving.get());
			Base::Write(Other["t.place"].Browse({B}), Other.Vals({{"parent_id", FValue::Ref(Y)}}));
			CHECK_EQ(PathOf(Other["t.place"].Browse({C})), Path({Y, B, C}));
		}
	});

	Run("trees: a model with _parent_store needs a parent_id to its own records, and a parent_path it can keep", []
	{
		Begin({});
		std::string Why;
		CHECK(!Install({"tplacefar"}, &Why) && Has(Why, "keeps _parent_store, so it needs a stored 'parent_id' that leads to its own records"));
		CHECK(!Install({"tplacenone"}, &Why) && Has(Why, "keeps _parent_store, so it needs a stored 'parent_id'"));
		CHECK(!Install({"tplacenumber"}, &Why) && Has(Why, "its own 'parent_path' is not a stored text field"));
		for (const char* App : {"tplacemany", "tplaceloose", "tplaceworked"})
		{
			CHECK(!Install({App}, &Why) && Has(Why, "keeps _parent_store, so it needs a stored 'parent_id'"));
		}
		for (const char* App : {"tplacepathloose", "tplacepathworked"})
		{
			CHECK(!Install({App}, &Why) && Has(Why, "its own 'parent_path' is not a stored text field"));
		}
	});

	Run("trees: a user never reads nor searches parent_path, and rules that hide a record end the tree there", []
	{
		Begin({"tplace"});
		st_id Top = 0, Secret = 0, Below = 0, Open = 0, Last = 0;
		{
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Hidden = Env["t.place_hidden"];
			Top = Base::Create(Hidden, Env.Vals({{"name", "top"}})).Id();
			Secret = Base::Create(Hidden, Env.Vals({{"name", "secret"}, {"tag", "secret"}, {"parent_id", FValue::Ref(Top)}})).Id();
			Below = Base::Create(Hidden, Env.Vals({{"name", "below"}, {"parent_id", FValue::Ref(Secret)}})).Id();
			Open = Base::Create(Hidden, Env.Vals({{"name", "open"}, {"parent_id", FValue::Ref(Top)}})).Id();
			Last = Base::Create(Hidden, Env.Vals({{"name", "last"}, {"parent_id", FValue::Ref(Top)}})).Id();
			CHECK_EQ(Found(Hidden, ST_CHILD_OF, FValue::Ref(Top)), Sorted({Top, Secret, Below, Open, Last}));
			Base::Create(Env["t.place"], Env.Vals({{"name", "open"}}));
			Env.Commit();
		}
		auto Handle = Host::NewEnvAs(2);
		FEnv Env(Handle.get());
		CHECK_EQ(Found(Env["t.place_hidden"], ST_CHILD_OF, FValue::Ref(Top)), Sorted({Top, Open, Last}));
		CHECK_EQ(Found(Env["t.place_hidden"], ST_PARENT_OF, FValue::Ref(Below)), (std::vector<st_id>{Below}));
		CHECK_ERROR("parent_path", Base::Search(Env["t.place"], FDomain{{"parent_path", ST_EQ_LIKE, "%"}}));
		// A page from a record on (243) starts there, though the tree under the rules is found by searches of its own first.
		const FRemote Page = Post("/api/models/t.place_hidden/search", {{"domain", {{"id", "child_of", Top}}}, {"from", Open}});
		CHECK(Page.Status == 200 && Page.Body["ids"] == FJsonDoc::array({Open, Last}));
		const FRemote Read = Post("/api/models/t.place/search_read", {{"fields", {"name", "parent_path"}}});
		CHECK(Read.Status != 200 || Read.Body.dump().find("parent_path") == std::string::npos);
	});
});
