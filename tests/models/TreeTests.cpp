// Trees kept with _parent_store: each record's parent_path as it is made, moved and left without a parent, child_of and
// parent_of read from it, the paths given to records from before, and what a declaration that cannot keep them is told.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"
#include "basics/MemoryLimits.h"
#include "basics/Values.h"
#include "models/ModelClass.h"
#include "models/ParentPaths.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "records/OutdatedValues.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <initializer_list>
#include <string>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace Strata;

// Declared as a class, as an app writes it; a rule hides what is tagged secret, even from an administrator.
struct FTPlaceHidden : TModel<FTPlaceHidden>
{
	STRATA_MODEL_CLASS(FTPlaceHidden)
	static constexpr auto _name = "t.place_hidden";
	static constexpr auto _description = "Hidden place";
	static constexpr bool _parent_store = true;

	FChar Name = Char("name");
	FChar Tag = Char("tag");
	FMany2one ParentId = Many2one("parent_id", "t.place_hidden");

	FRecordRule NotSecret = Rule("t_place_not_secret", NSLOCTEXT("TPlace", "NotSecret", "Places not tagged secret"), FDomain{{.Field = "tag", .OperatorCode = ST_NE, .Value = "secret"}}).Global();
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
	STRATA_MODEL_CLASS(FTShelf)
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
	static constexpr TMethod<void()> Work{"t_work_parent"};
	App.Model("t.place_worked").ParentStore().Field("parent_id", Many2one("t.place_worked").Compute(Work).Stored()).Method(Work, [](TCall<void()>&) {});
}
// A parent_path of its own that the host cannot keep: not stored, or worked out from another field.
STRATA_STATIC_APP(AppTplacepathloose, "tplacepathloose", "1.0", "")
{
	App.Model("t.place_path_loose").ParentStore().Field("parent_id", Many2one("t.place_path_loose")).Field("parent_path", Char().Stored(false));
}
STRATA_STATIC_APP(AppTplacepathworked, "tplacepathworked", "1.0", "")
{
	static constexpr TMethod<void()> Work{"t_work_path"};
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
		return Sorted(Base::Search(Model, FDomain{{.Field = "id", .OperatorCode = Operator, .Value = Value}}).Ids());
	}
	// No limit any more, once this goes.
	struct FNoMemoryLimit
	{
		FNoMemoryLimit() = default;
		~FNoMemoryLimit()
		{
			Core::GMemoryLimit = 0;
		}
		FNoMemoryLimit(const FNoMemoryLimit&) = delete;
		FNoMemoryLimit(FNoMemoryLimit&&) = delete;
		FNoMemoryLimit& operator=(const FNoMemoryLimit&) = delete;
		FNoMemoryLimit& operator=(FNoMemoryLimit&&) = delete;
	};
	// The environment may hold this much more than it does now.
	void Allow(const FEnv& Env, size_t More) noexcept
	{
		Core::GMemoryLimit = Core::Owner(Env.Raw())->MemoryUsed() + More;
	}
	// So many records, each below the one before it; from the top down.
	std::vector<st_id> Chain(const FRecordset& Model, size_t Count)
	{
		std::vector<st_id> Ids;
		Ids.reserve(Count);
		for (size_t Index = 0; Index < Count; ++Index)
		{
			Ids.push_back(Base::Create(Model, Model.Env().Vals({{"name", "link"}, {"parent_id", Ids.empty() ? FValue() : FValue::Ref(Ids.back())}})).Id());
		}
		return Ids;
	}

	void MemoryTests()
	{
		Run("trees: what child_of finds counts for the search that asks it, each time it is asked", []
		{
			Begin({"tplace", "tshelf"});
			const FNoMemoryLimit Restored;
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			for (const auto& [Name, Link] : {std::pair{"t.place", "parent_id"}, std::pair{"t.box", "inside_id"}}) // read from its paths, and walked
			{
				const FRecordset Model = Env[Name];
				const FRecordset Top = Base::Create(Model, Env.Vals({{"name", "top"}}));
				std::ignore = Model.CreateMany(std::vector<FVals>(1000, Env.Vals({{"name", "below"}, {Link, FValue::Ref(Top.Id())}})));
				FDomain Often;
				for (int Time = 0; Time < 30; ++Time)
				{
					Often = Often && FDomain{{.Field = "id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Top.Id())}};
				}
				CHECK_EQ(Base::SearchCount(Model, Often), int64_t{1001});
				Allow(Env, size_t{400} << 10U);
				CHECK_EQ(Base::SearchCount(Model, FDomain{{"id", ST_CHILD_OF, FValue::Ref(Top.Id())}}), int64_t{1001});
				CHECK_ERROR("a batch at a time", Base::SearchCount(Model, Often));
				// What a search found is let go of with it: the next one counts from the beginning.
				for (int Time = 0; Time < 30; ++Time)
				{
					CHECK_EQ(Base::SearchCount(Model, FDomain{{"id", ST_CHILD_OF, FValue::Ref(Top.Id())}}), int64_t{1001});
				}
				Core::GMemoryLimit = 0;
			}
		});

		Run("trees: a record asked about with those above it is one question, and finds the same", []
		{
			Begin({"tplace"});
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const std::vector<st_id> Links = Chain(Env["t.place"], 20);
			Core::FEnv& Mine = RequirePointed(Core::Owner(Env.Raw()));
			const Core::FModelClass& Model = *Mine.ModelRegistry->Get(Core::FindPermanentName("t.place"));
			std::vector<size_t> Told;
			const auto Hear = [&](size_t Bytes)
			{ Told.push_back(Bytes); };
			CHECK_EQ(Sorted(Core::TreeByPath(Mine.Store(), Model, {Links.at(0)}, true, Hear)), Links);
			const size_t Once = Told.back();
			CHECK_EQ(Sorted(Core::TreeByPath(Mine.Store(), Model, Links, true, Hear)), Links);
			CHECK_EQ(Told.back(), Once); // of all twenty paths the first alone is a condition
			CHECK_ERROR("enough", Core::TreeByPath(Mine.Store(), Model, Links, true, Throwing(FError("enough"))));
		});

		Run("trees: a move keeps one path for each record, however many of them move together, and what the paths take is counted", []
		{
			Begin({"tplace"});
			const FNoMemoryLimit Restored;
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Places = Env["t.place"];
			const std::vector<st_id> Links = Chain(Places, 300);
			const st_id Side = Base::Create(Places, Env.Vals({{"name", "side"}})).Id();
			Env.Commit();
			// The paths below the second are far longer than what may be held; nothing of the move stays.
			Allow(Env, size_t{200} << 10U);
			CHECK_ERROR("a batch at a time", Env.Atomic([&]
			{ Base::Write(Places.Browse({Links.at(1)}), Env.Vals({{"parent_id", FValue::Ref(Side)}})); }));
			Core::GMemoryLimit = 0;
			CHECK_EQ(Found(Places, ST_CHILD_OF, FValue::Ref(Side)), (std::vector<st_id>{Side}));
			// The last forty, each with all below it, one after another to the same place.
			Core::FEnv& Mine = RequirePointed(Core::Owner(Env.Raw()));
			const Core::FModelClass& Model = *Mine.ModelRegistry->Get(Core::FindPermanentName("t.place"));
			const std::vector<st_id> Last(Links.end() - 40, Links.end());
			std::vector<size_t> Told;
			const std::unordered_map<st_id, std::string> Moved = Core::MoveParentPaths(Mine.Store(), Model, Last, Side, [&](size_t Bytes)
			{ Told.push_back(Bytes); });
			CHECK_EQ(Moved.size(), size_t{40});
			CHECK(std::ranges::all_of(Last, [&](st_id Id)
			{ return Moved.at(Id) == Path({Side, Id}); }));
			CHECK(*std::ranges::max_element(Told) > size_t{40} * 1000 && Told.back() < (size_t{40} * 100) + 4000); // the long ones are let go of
			// Before that, the paths they have and then those of their parents beside them, which say whether each stands where it says.
			const auto Own = std::ranges::find_if(Told, [](size_t Bytes) noexcept
			{ return Bytes > size_t{40} * 900; });
			CHECK(Own != Told.end() && *Own < size_t{40} * 2000 && std::any_of(Own, Told.end(), [&](size_t Bytes)
			{ return Bytes > *Own + (size_t{40} * 900); }));
			Env.Rollback();
			// One whose path does not say what is below it: a whole level's new paths are told of before one of them is made.
			const st_id Fan = Base::Create(Places, Env.Vals({{"name", "fan"}})).Id();
			std::ignore = Places.CreateMany(std::vector<FVals>(50, Env.Vals({{"name", "below"}, {"parent_id", FValue::Ref(Fan)}})));
			Mine.Store().Update(Model.Table, {Fan}, {{"parent_path", Core::FVal::OfStr("7/")}});
			CHECK_ERROR("enough", Core::MoveParentPaths(Mine.Store(), Model, {Fan}, Links.back(), [](size_t Bytes)
			{
				if (Bytes > size_t{50} * 3000) // they are of about 1100 letters each
				{
					throw FError("enough");
				}
			}));
			Env.Rollback();
		});

		Run("trees: the values that wait to be worked out are counted while they wait", []
		{
			Core::FOutdatedValues Waiting;
			constexpr size_t One = Core::FOutdatedValues::BytesOfOne;
			CHECK_EQ(Waiting.Add(1, 2, std::vector<st_id>{5, 6, 5}).size(), size_t{2});
			Waiting.Add(1, 2, st_id{6});
			Waiting.Add(1, 3, st_id{6});
			CHECK_EQ(Waiting.Bytes(), 3 * One);
			Waiting.Remove(1, 2, st_id{5});
			Waiting.Remove(1, 2, st_id{5});
			CHECK_EQ(Waiting.Bytes(), 2 * One);
			Waiting.Remove(1, 2, std::vector<st_id>{6, 7});
			CHECK_EQ(Waiting.Bytes(), One);
			CHECK_EQ(Waiting.Take(1, 3).size(), size_t{1});
			CHECK(Waiting.Take(1, 3).empty() && Waiting.Bytes() == 0);
			Waiting.Add(1, 3, st_id{6});
			Waiting.Forget();
			CHECK_EQ(Waiting.Bytes(), size_t{0});
		});
	}

	void ModelsTreeTestsEach()
	{
		MemoryTests();
		Run("trees: _parent_store keeps each record's path as it is made and moved, and child_of and parent_of read it", []
		{
			Begin({"tplace"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Places = Env["t.place"];
			const auto Make = [&](const char* Name, st_id Parent)
			{ return Base::Create(Places, Env.Vals({{"name", Name}, {"parent_id", Parent ? FValue::Ref(Parent) : FValue()}, {"parent_path", "9/9/"}})); };
			const FRecordset A = Make("a", 0);
			const FRecordset B = Make("b", A.Id());
			const FRecordset C = Make("c", B.Id());
			const FRecordset D = Make("d", 0);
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
			const FRecordset Shelves = Env["t.shelf"];
			const FRecordset Boxes = Env["t.box"];
			const auto Make = [&](const FRecordset& Model, const char* Field, const char* Name, st_id Parent)
			{ return Base::Create(Model, Env.Vals({{"name", Name}, {Field, Parent ? FValue::Ref(Parent) : FValue()}})); };
			const FRecordset A = Make(Shelves, "location_id", "a", 0);
			const FRecordset B = Make(Shelves, "location_id", "b", A.Id());
			const FRecordset C = Make(Shelves, "location_id", "c", B.Id());
			CHECK_EQ(PathOf(C), Path({A.Id(), B.Id(), C.Id()}));
			CHECK_EQ(Found(Shelves, ST_CHILD_OF, FValue::Ref(B.Id())), Sorted({B.Id(), C.Id()}));
			CHECK_EQ(Found(Shelves, ST_PARENT_OF, FValue::Ref(C.Id())), Sorted({A.Id(), B.Id(), C.Id()}));
			CHECK_ERROR("cannot be put below itself", Base::Write(A, Env.Vals({{"location_id", FValue::Ref(C.Id())}})));
			const FRecordset Outer = Make(Boxes, "inside_id", "outer", 0);
			const FRecordset Inner = Make(Boxes, "inside_id", "inner", Outer.Id());
			CHECK_EQ(Found(Boxes, ST_CHILD_OF, FValue::Ref(Outer.Id())), Sorted({Outer.Id(), Inner.Id()}));
			CHECK_EQ(Found(Boxes, ST_PARENT_OF, FValue::Ref(Inner.Id())), Sorted({Outer.Id(), Inner.Id()}));
			std::string Why;
			CHECK(!Install({"tshelfnone"}, &Why) && Has(Why, "so it needs a stored 'location_id' that leads to its own records"));
		});
		Run("trees: records from before a model kept paths get theirs when the tables are made again; a circle is opened at one record", []
		{
			Begin({"tplace"});
			st_id A = 0;
			st_id B = 0;
			st_id C = 0;
			st_id X = 0;
			st_id Y = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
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
			const FEnv Env(Handle.get());
			const FRecordset Places = Env["t.place"];
			CHECK_EQ(PathOf(Places.Browse({C})), Path({A, B, C}));
			CHECK(PathOf(Places.Browse({X})) == Path({X}) && PathOf(Places.Browse({Y})) == Path({X, Y}));
			CHECK_EQ(Found(Places, ST_CHILD_OF, FValue::Ref(A)), Sorted({A, B, C}));
			{ // moved where nothing below it was read yet: those below get their new paths all the same
				auto Moving = Host::NewEnv();
				const FEnv Other(Moving.get());
				Base::Write(Other["t.place"].Browse({B}), Other.Vals({{"parent_id", FValue::Ref(Y)}}));
				CHECK_EQ(PathOf(Other["t.place"].Browse({C})), Path({X, Y, B, C}));
			}
		});

		Run("trees: moves and records made below at the same time wait for each other: no circle, and every path as the tree is (408)", []
		{
			Begin({"tplace"});
			st_id A = 0;
			st_id B = 0;
			st_id C = 0;
			st_id D = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Places = Env["t.place"];
				A = Base::Create(Places, Env.Vals({{"name", "a"}})).Id();
				B = Base::Create(Places, Env.Vals({{"name", "b"}})).Id();
				C = Base::Create(Places, Env.Vals({{"name", "c"}, {"parent_id", FValue::Ref(A)}})).Id();
				D = Base::Create(Places, Env.Vals({{"name", "d"}})).Id();
				Env.Commit();
			}
			const auto First = Host::NewEnv();
			const auto Second = Host::NewEnv();
			FEnv One(First.get());
			FEnv Two(Second.get());
			// While A goes below B: B below A (a circle), and a record made below C, which goes along with A.
			const auto Meanwhile = [&](const std::function<void()>& Work)
			{
				Base::Write(One["t.place"].Browse({A}), One.Vals({{"parent_id", FValue::Ref(B)}})); // not saved yet
				std::string Said = "not done";
				std::thread Later([&]
				{
					try
					{
						Work();
						Two.Commit();
						Said.clear();
					}
					catch (const std::exception& Problem)
					{
						Said = Problem.what();
						Two.Rollback();
					}
				});
				CHECK(Becomes([]
				{ return SomeoneWaitsForALock(); })); // the second waits for the first, at the tree
				One.Commit();
				Later.join();
				return Said;
			};
			CHECK(Has(Meanwhile([&]
			{ Base::Write(Two["t.place"].Browse({B}), Two.Vals({{"parent_id", FValue::Ref(A)}})); }),
			          "cannot be put below itself"));
			Base::Write(One["t.place"].Browse({A}), One.Vals({{"parent_id", FValue()}}));
			One.Commit();
			st_id E = 0;
			CHECK_EQ(Meanwhile([&]
			{ E = Base::Create(Two["t.place"], Two.Vals({{"name", "e"}, {"parent_id", FValue::Ref(C)}})).Id(); }),
			         std::string());
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK(PathOf(Env["t.place"].Browse({B})) == Path({B}) && PathOf(Env["t.place"].Browse({E})) == Path({B, A, C, E}));
			CHECK_EQ(Found(Env["t.place"], ST_CHILD_OF, FValue::Ref(B)), Sorted({A, B, C, E}));
			CHECK_EQ(Found(Env["t.place"], ST_CHILD_OF, FValue::Ref(D)), std::vector<st_id>{D});
		});

		Run("trees: who moves records holds the tree before their rows, so that two moves at once never wait for each other in turn (408)", []
		{
			Begin({"tplace"});
			st_id A = 0;
			st_id B = 0;
			st_id C = 0;
			st_id D = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset Places = Env["t.place"];
				A = Base::Create(Places, Env.Vals({{"name", "a"}})).Id();
				B = Base::Create(Places, Env.Vals({{"name", "b"}})).Id();
				C = Base::Create(Places, Env.Vals({{"name", "c"}, {"parent_id", FValue::Ref(A)}})).Id();
				D = Base::Create(Places, Env.Vals({{"name", "d"}})).Id();
				Env.Commit();
			}
			const auto First = Host::NewEnv();
			const auto Second = Host::NewEnv();
			const FEnv One(First.get());
			const FEnv Two(Second.get());
			Base::Create(One["t.place"], One.Vals({{"name", "e"}, {"parent_id", FValue::Ref(D)}})); // holds the tree, not saved yet
			std::atomic<bool> bFirstDone = false;
			std::string SecondSaid = "not refused";
			std::thread Later([&]
			{
				try
				{
					const FRecordset Moving = Two["t.place"].Browse({C});
					CHECK_EQ(std::string(Moving.Get("name").AsStr()), std::string("c")); // read: its row is held when it is changed
					Base::Write(Moving, Two.Vals({{"parent_id", FValue::Ref(B)}}));
					Two.Commit();
				}
				catch (const std::exception& Problem)
				{
					SecondSaid = bFirstDone ? Problem.what() : "refused while the first still worked";
					Two.Rollback();
				}
			});
			CHECK(Becomes([]
			{ return SomeoneWaitsForALock(); })); // the second waits for the tree
			std::string FirstSaid;
			try
			{
				Base::Write(One["t.place"].Browse({A}), One.Vals({{"parent_id", FValue::Ref(D)}})); // C goes along with A
				bFirstDone = true;
				One.Commit();
			}
			catch (const std::exception& Problem)
			{
				FirstSaid = Problem.what();
				One.Rollback();
			}
			Later.join();
			CHECK_EQ(FirstSaid, std::string());
			CHECK(Has(SecondSaid, "try again")); // C was moved meanwhile: done again from what is stored now
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK(PathOf(Env["t.place"].Browse({C})) == Path({D, A, C}));
		});

		Run("trees: a deletion, a move and a record made below, two at a time in either order, leave every path as the tree is (408, 451)", []
		{
			Begin({"tplace"});
			using FWork = std::function<void(const FEnv&)>;
			// The first does its work and has not saved it when the second starts, which waits for it: what the second says.
			const auto Race = [](const FWork& First, const FWork& Second)
			{
				const auto FirstHandle = Host::NewEnv();
				const auto SecondHandle = Host::NewEnv();
				const FEnv One(FirstHandle.get());
				const FEnv Two(SecondHandle.get());
				First(One);
				std::string Said = "not done";
				std::thread Later([&]
				{
					try
					{
						Second(Two);
						Two.Commit();
						Said.clear();
					}
					catch (const std::exception& Problem)
					{
						Said = Problem.what();
						Two.Rollback();
					}
				});
				CHECK(Becomes([]
				{ return SomeoneWaitsForALock(); }));
				One.Commit();
				Later.join();
				return Said;
			};
			st_id P = 0;
			st_id Q = 0;
			st_id C = 0;
			st_id X = 0;
			const auto Afresh = [&] { // P and Q at the top, C below P
				AsSystem([&](FEnv& Env)
				{
					P = Base::Create(Env["t.place"], Env.Vals({{"name", "p"}})).Id();
					Q = Base::Create(Env["t.place"], Env.Vals({{"name", "q"}})).Id();
					C = Base::Create(Env["t.place"], Env.Vals({{"name", "c"}, {"parent_id", FValue::Ref(P)}})).Id();
					Env.Commit();
				});
				X = 0;
			};
			const FWork DeleteP = [&](const FEnv& Env)
			{ Base::Unlink(Env["t.place"].Browse({P})); };
			const FWork MoveC = [&](const FEnv& Env)
			{ Base::Write(Env["t.place"].Browse({C}), Env.Vals({{"parent_id", FValue::Ref(Q)}})); };
			const auto MakeBelow = [&](const st_id& Parent) -> FWork
			{ return [&](const FEnv& Env)
			  { X = Base::Create(Env["t.place"], Env.Vals({{"name", "x"}, {"parent_id", FValue::Ref(Parent)}})).Id(); }; };
			const auto PathIs = [](st_id Id, std::initializer_list<st_id> Expected)
			{
				std::string Now;
				AsSystem([&](FEnv& Env)
				{ Now = PathOf(Env["t.place"].Browse({Id})); });
				return Now == Path(Expected);
			};
			Afresh();
			CHECK_EQ(Race(MakeBelow(P), DeleteP), std::string()); // the deletion sees X below P, and puts it at the top
			CHECK(PathIs(X, {X}));
			Afresh();
			CHECK_EQ(Race(DeleteP, MakeBelow(P)), std::string("'Parent' links to a record that does not exist")); // P is gone: the same words on both storages
			Afresh();
			CHECK_EQ(Race(MoveC, DeleteP), std::string()); // C is not below P any more
			CHECK(PathIs(C, {Q, C}));
			Afresh();
			CHECK_EQ(Race(DeleteP, MoveC), std::string()); // C is moved from the top, where the deletion put it
			CHECK(PathIs(C, {Q, C}));
			Afresh();
			CHECK_EQ(Race(MoveC, MakeBelow(C)), std::string());
			CHECK(PathIs(X, {Q, C, X}));
			Afresh();
			CHECK_EQ(Race(MakeBelow(C), MoveC), std::string()); // X goes along with C
			CHECK(PathIs(X, {Q, C, X}));
		});

		Run("trees: records whose paths a circle left wrong get them right when one is moved, and the circle is refused from then on", []
		{
			Begin({"tplace"});
			auto Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			const FRecordset Places = Env["t.place"];
			const auto Make = [&](st_id Parent)
			{ return Base::Create(Places, Env.Vals({{"name", "one"}, {"parent_id", Parent ? FValue::Ref(Parent) : FValue()}})).Id(); };
			const st_id X = Make(0);
			const st_id Y = Make(X);
			const st_id Below = Make(Y);
			const st_id Else = Make(0);
			Core::IStore& Store = Core::Owner(Env.Raw())->StoreToChange();
			Store.Update("t_place", {X}, {{"parent_id", Core::FVal::From(FValue::Ref(Y).Raw)}}); // the circle, with the paths an older Strata gave
			const auto Alone = [&](st_id Id)
			{ Store.Update("t_place", {Id}, {{"parent_path", Core::FVal::OfStr(Path({Id}))}}); };
			Alone(X);
			Alone(Y);
			Alone(Below);
			Core::Owner(Env.Raw())->Forget();
			CHECK_ERROR("cannot be put below itself", Base::Write(Places.Browse({Y}), Env.Vals({{"parent_id", FValue::Ref(Below)}}))); // their paths say nothing of it
			Base::Write(Places.Browse({X}), Env.Vals({{"parent_id", FValue()}}));                                                      // its path stays as it was, but not that of those below
			CHECK(PathOf(Places.Browse({X})) == Path({X}) && PathOf(Places.Browse({Y})) == Path({X, Y}) && PathOf(Places.Browse({Below})) == Path({X, Y, Below}));
			CHECK_EQ(Found(Places, ST_CHILD_OF, FValue::Ref(X)), Sorted({X, Y, Below}));
			CHECK_ERROR("cannot be put below itself", Base::Write(Places.Browse({X}), Env.Vals({{"parent_id", FValue::Ref(Y)}})));
			CHECK_EQ(PathOf(Places.Browse({Else})), Path({Else}));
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
			st_id Top = 0;
			st_id Secret = 0;
			st_id Below = 0;
			st_id Open = 0;
			st_id Last = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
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
			CHECK(Read.Status != 200 || !Strata::HasPart(Read.Body.dump(), "parent_path"));
		});
	}
} // namespace

extern const FArea ModelsTreeTests;
constinit const FArea ModelsTreeTests("trees", {&AppTshelf, &AppTshelfnone, &AppTplace, &AppTplacemore, &AppTplacefar, &AppTplacenone, &AppTplacenumber, &AppTplacemany, &AppTplaceloose, &AppTplaceworked, &AppTplacepathloose, &AppTplacepathworked}, ModelsTreeTestsEach);
