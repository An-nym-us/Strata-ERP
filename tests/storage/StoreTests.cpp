// The storage by itself, below models and rights: rows that wait to be sent together, and links, rules
// and ids around them. Each test asks the same of both storages.
#include "Harness.h"
#include "storage/DatabaseNames.h"
#include "storage/MemoryTransaction.h"

#include <atomic>
#include <set>
#include <thread>

#include "storage/PostgresColumnTypes.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresValues.h"

using namespace Strata;
using namespace Strata::Core;

namespace
{
	// A storage of its own with two tables alike, "left_row" and "right_row": a name, and a link to the other.
	struct FStoreWorld
	{
		std::string Where = Storage("My Store"); // a schema may be called anything: capitals and spaces are kept
		std::unique_ptr<IStore> Store = MakeStore(Where);
		static constexpr const char* Left = "left_row";
		static constexpr const char* Right = "right_row";
		IStore::FInsertHint Sure; // nothing can refuse the row: it may wait

		FStoreWorld()
		{
			for (const char* Table : {Left, Right})
			{
				Store->EnsureTable(Table, {{"name", ST_F_CHAR, false, -1, {}}, {"other_id", ST_F_MANY2ONE, false, -1, {}}, {"size", ST_F_INT, false, -1, {}}});
			}
			Store->EnsureReference(Left, "other_id", Right, ST_OD_RESTRICT);
			Store->EnsureReference(Right, "other_id", Left, ST_OD_RESTRICT);
			Sure.bCertain = true;
		}
		static FRow Row(const std::string& Name, st_id Other = 0)
		{
			return {{"name", FVal::OfStr(Name)}, {"other_id", Link(Other)}};
		}
		static FVal Link(st_id Id)
		{
			FVal Out;
			if (Id)
			{
				Out = FVal::OfInt(Id);
				Out.Type = ST_REF;
			}
			return Out;
		}
		st_id Add(const char* Table, const std::string& Name, st_id Other = 0)
		{
			IStore::FInsertHint Hint = Sure;
			if (Other)
			{
				Hint.Links = {Table == std::string(Left) ? Right : Left};
			}
			return Store->Insert(Table, Row(Name, Other), Hint);
		}
		// The rows of a table in the order of their ids, each as "name" or "name>the other's id".
		static FStrings Rows(IStore& From, const char* Table)
		{
			FStrings Out;
			const std::vector<st_id> Ids = From.Search(Table, {}, {});
			for (const std::vector<FVal>& Line : From.Read(Table, Ids, {"name", "other_id"}))
			{
				Out.push_back(Line[0].StringValue + (Line[1].IsNull() ? "" : ">" + std::to_string(Line[1].IntValue)));
			}
			return Out;
		}
		FStrings Rows(const char* Table) const
		{
			return Rows(*Store, Table);
		}
	};
} // namespace

static const FArea GArea("storage", {}, []
{
	Run("storage: the database's clock says the time in microseconds since 1970, and goes on", [&]
	{
		FStoreWorld World;
		const int64_t Mine = FDatetimeValue::Now().Micros, Its = World.Store->ClockMicros();
		CHECK(Its > Mine - 5000000 && Its < Mine + 5000000); // the same machine: the same time, give or take
		CHECK(World.Store->ClockMicros() >= Its);
	});
	Run("storage: rows that wait go out in an order that keeps every link, each to its own table", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		World.Store->BeginBatch();
		const st_id A = World.Add(World.Left, "a");
		const st_id B = World.Add(World.Right, "b");
		const st_id C = World.Add(World.Left, "c", B); // links to what came after the first of its table
		const st_id D = World.Add(World.Right, "d", C);
		// Of the same table and other columns; and one that says nothing at all.
		const st_id E = World.Store->Insert(World.Left, {{"size", FVal::OfInt(7)}}, World.Sure);
		const st_id F = World.Store->Insert(World.Left, {}, World.Sure);
		World.Store->EndBatch(true);
		World.Store->Commit();
		World.Store->Begin();
		CHECK_EQ(World.Rows(World.Left), (FStrings{"a", "c>" + std::to_string(B), "", ""}));
		CHECK_EQ(World.Rows(World.Right), (FStrings{"b", "d>" + std::to_string(C)}));
		CHECK(A < C && C < E && E < F && B < D);
		CHECK_EQ(World.Store->Read(World.Left, {E}, {"size"})[0][0].IntValue, 7);
		World.Store->Commit();
	});

	Run("storage: a row that waits is changed where it waits, with those that are stored already beside it", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		const st_id Stored = World.Add(World.Left, "stored");
		World.Store->Commit();
		World.Store->Begin();
		const auto Set = [&](const char* Table, const std::vector<std::string>& Columns, const std::vector<st_id>& Ids, const std::vector<std::vector<FVal>>& Rows)
		{ World.Store->UpdateRows(Table, Columns, Ids, Rows); };
		const st_id Waits = World.Add(World.Left, "waits"), Later = World.Add(World.Right, "later");
		Set(World.Left, {"name"}, {Stored, Waits}, {{FVal::OfStr("stored, changed")}, {FVal::OfStr("waits, changed")}});
		Set(World.Left, {"name"}, {Stored}, {{FVal::OfStr("stored, twice")}});                        // others of its table still wait
		Set(World.Left, {"other_id", "size"}, {Waits}, {{FStoreWorld::Link(Later), FVal::OfInt(3)}}); // linked to a row that goes out after it
		Set(World.Right, {"other_id"}, {Later}, {{FStoreWorld::Link(Waits)}});
		CHECK_EQ(World.Rows(World.Left), (FStrings{"stored, twice", "waits, changed>" + std::to_string(Later)}));
		CHECK_EQ(World.Rows(World.Right), (FStrings{"later>" + std::to_string(Waits)}));

		// What was sent is changed in the database, while rows of another table wait in the same place.
		World.Add(World.Right, "waits now");
		Set(World.Left, {"name"}, {Waits}, {{FVal::OfStr("sent")}});
		World.Store->Commit();
		World.Store->Begin();
		CHECK_EQ(World.Rows(World.Left), (FStrings{"stored, twice", "sent>" + std::to_string(Later)}));
		CHECK_EQ(World.Rows(World.Right), (FStrings{"later>" + std::to_string(Waits), "waits now"}));
		World.Store->Commit();
	});

	Run("storage: a row that waits is linked to one that goes out after it, to one before it and to one that is stored already", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		const st_id First = World.Add(World.Left, "first"), Second = World.Add(World.Right, "second");
		World.Store->UpdateRows(World.Left, {"other_id"}, {First}, {{FStoreWorld::Link(Second)}});
		const st_id Third = World.Add(World.Left, "third"), Fourth = World.Add(World.Right, "fourth"), Fifth = World.Add(World.Left, "fifth");
		World.Store->UpdateRows(World.Right, {"other_id"}, {Fourth}, {{FStoreWorld::Link(Third)}});
		World.Store->UpdateRows(World.Left, {"other_id"}, {Fifth}, {{FStoreWorld::Link(Second)}});
		World.Store->Commit();
		World.Store->Begin();
		CHECK_EQ(World.Rows(World.Left), (FStrings{"first>" + std::to_string(Second), "third", "fifth>" + std::to_string(Second)}));
		CHECK_EQ(World.Rows(World.Right), (FStrings{"second", "fourth>" + std::to_string(Third)}));
		World.Store->Commit();
	});

	Run("storage: the counters of a column that goes go with it, no others, and stay when that is taken back", [&]
	{
		FStoreWorld World;
		const std::string Going = CounterNameStart(World.Left, "size"), One = Going + "1", Two = Going + "2", Other = CounterNameStart(World.Left, "name") + "1";
		const auto Taken = [&]
		{
			World.Store->Begin();
			const std::vector<int64_t> Out{World.Store->CounterTaken(One), World.Store->CounterTaken(Two), World.Store->CounterTaken(Other)};
			World.Store->Commit();
			return Out;
		};
		World.Store->Begin();
		for (const std::string& Name : {One, One, Two, Other})
		{
			World.Store->TakeFromCounter(Name);
		}
		World.Store->Commit();
		CHECK(Taken() == (std::vector<int64_t>{2, 1, 1}));
		World.Store->Begin();
		World.Store->DeleteStored(FStoredParts{{}, {}, {Going}});
		World.Store->Rollback();
		CHECK(Taken() == (std::vector<int64_t>{2, 1, 1}));
		World.Store->Begin();
		World.Store->DeleteStored(FStoredParts{{}, {}, {Going}});
		World.Store->Commit();
		CHECK(Taken() == (std::vector<int64_t>{0, 0, 1}));
	});

	Run("storage: a column takes the values of the one it was called before, the latest name first", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		const st_id A = World.Store->Insert(World.Left, {{"name", FVal::OfStr("late")}, {"size", FVal::OfInt(4)}}, {});
		World.Store->Commit();
		const auto Named = [](const char* Name, uint32_t Type, std::vector<std::string> Formerly)
		{ return FColumnSpec{Name, Type, false, -1, std::move(Formerly)}; };
		World.Store->EnsureTable(World.Left, {Named("older", ST_F_CHAR, {})});
		World.Store->Begin();
		World.Store->Update(World.Left, {A}, {{"older", FVal::OfStr("early")}});
		World.Store->Commit();
		const std::vector<FMovedColumn> Moved = World.Store->EnsureTable(World.Left, {Named("title", ST_F_CHAR, {"name", "older"}), Named("other", ST_F_CHAR, {"never"})});
		CHECK(Moved.size() == 1 && Moved[0].From == "name" && Moved[0].To == "title" && Moved[0].Table == World.Left);
		World.Store->Begin();
		CHECK_EQ(World.Store->Read(World.Left, {A}, {"title"})[0][0].StringValue, std::string("late"));
		World.Store->Commit();
		// Both columns still there: the old one is copied again while the change that copied it was not made lasting, and
		// left alone once it was (F4), whatever was written to the new one since.
		const auto TitleAfterStart = [&](const char* Written, bool bNoted, bool bKept)
		{
			World.Store->Begin();
			World.Store->Update(World.Left, {A}, {{"title", FVal::OfStr(Written)}});
			World.Store->NoteMovesDone(Moved);
			bKept ? World.Store->Commit() : World.Store->Rollback();
			if (!bKept)
			{ // what was written goes with the note
				World.Store->Begin();
				World.Store->Update(World.Left, {A}, {{"title", FVal::OfStr(Written)}});
				World.Store->Commit();
			}
			const std::vector<FMovedColumn> Again = World.Store->EnsureTable(World.Left, {Named("title", ST_F_CHAR, {"name", "older"})});
			CHECK(Again.size() == 1 && Again[0].From == "name" && Again[0].bOnlyOldLeft == bNoted);
			World.Store->Begin();
			const std::string Title = World.Store->Read(World.Left, {A}, {"title"})[0][0].StringValue;
			World.Store->Commit();
			return Title;
		};
		CHECK_EQ(TitleAfterStart("newer", false, false), std::string("late"));
		CHECK_EQ(TitleAfterStart("newest", true, true), std::string("newest"));
		World.Store->Begin();
		World.Store->DeleteStored(FStoredParts{{}, {{World.Left, "name"}}});
		World.Store->Commit();
		World.Store->Begin();
		World.Store->NoteMovesDone({{World.Left, "older", "other"}}); // a note of another move stays
		World.Store->Commit();
		const std::vector<FMovedColumn> Left = World.Store->EnsureTable(World.Left, {Named("title", ST_F_CHAR, {"name", "older"})});
		CHECK(Left.size() == 1 && Left[0].From == "older" && !Left[0].bOnlyOldLeft); // the note of "name" went with it
		// A note goes with a column of its own table, old or new, and with no other.
		const st_id B = World.Add(World.Right, "b");
		World.Store->EnsureTable(World.Right, {Named("older", ST_F_CHAR, {}), Named("title", ST_F_CHAR, {})});
		World.Store->Begin();
		World.Store->Update(World.Right, {B}, {{"older", FVal::OfStr("kept")}, {"title", FVal::OfStr("newer")}});
		World.Store->NoteMovesDone({{World.Right, "older", "title"}});
		World.Store->DeleteStored(FStoredParts{{}, {{World.Left, "older"}}});
		World.Store->Commit();
		const auto RightTitle = [&](bool bNoted)
		{
			const std::vector<FMovedColumn> Moves = World.Store->EnsureTable(World.Right, {Named("title", ST_F_CHAR, {"older"})});
			CHECK(Moves.size() == 1 && Moves[0].bOnlyOldLeft == bNoted);
			World.Store->Begin();
			const std::string Title = World.Store->Read(World.Right, {B}, {"title"})[0][0].StringValue;
			World.Store->Commit();
			return Title;
		};
		CHECK_EQ(RightTitle(true), std::string("newer"));
		World.Store->Begin();
		World.Store->DeleteStored(FStoredParts{{}, {{World.Right, "title"}}}); // the new one goes: the old one is copied once more
		World.Store->Commit();
		CHECK_EQ(RightTitle(false), std::string("kept"));
		if (OnPostgres())
		{
			CHECK_ERROR("a renamed field keeps its type", World.Store->EnsureTable(World.Left, {Named("length", ST_F_CHAR, {"size"})}));
		}
	});

	Run("storage: what waits goes with the transaction, the savepoint or the batch it was made in", [&]
	{
		FStoreWorld World;
		const FRelSpec Pairs{"left_right_rel", "left_id", "right_id"};
		World.Store->EnsureRelation(Pairs);
		World.Store->Begin();
		World.Add(World.Left, "undone");
		World.Store->Rollback();
		World.Store->Begin();
		const st_id Kept = World.Add(World.Left, "kept"), Other = World.Add(World.Right, "other");
		World.Store->Savepoint("here");
		World.Add(World.Left, "taken back");
		World.Store->RelAdd(Pairs, Kept, {Other}, true);
		World.Store->RollbackTo("here");
		World.Store->Release("here");
		World.Store->Commit();
		World.Store->Begin();
		CHECK_EQ(World.Rows(World.Left), FStrings{"kept"});
		CHECK(World.Store->RelRead(Pairs, {Kept}).empty());
		if (OnPostgres())
		{ // a batch that is given up drops what still waits; in memory nothing waits, and the savepoint around it does that
			World.Store->BeginBatch();
			const st_id Dropped = World.Add(World.Left, "dropped");
			World.Store->RelAdd(Pairs, Kept, {Other});
			World.Store->EndBatch(false);
			World.Add(World.Right, "after");
			World.Store->UpdateRows(World.Left, {"name"}, {Dropped}, {{FVal::OfStr("not there")}});
			CHECK_EQ(World.Rows(World.Left), FStrings{"kept"});
			CHECK(World.Store->RelRead(Pairs, {Kept}).empty());
			CHECK_ERROR("ending a savepoint", World.Store->Release("nowhere"));
			World.Store->Rollback();
			World.Store->Begin();
		}
		World.Store->Commit();
	});

	Run("transactions: an environment lent another's works inside it, on what waited there, and what it did is read afterwards", [&]
	{
		Begin({});
		auto Handle = Host::NewEnv();
		Strata::FEnv Env(Handle.get());
		Core::FEnv* Mine = Core::Owner(Env.Raw());
		// A role's full name is worked out from its name and stored: until then it waits where the name was written.
		const FRecordset One = Base::Create(Env["res.groups"], Env.Vals({{"name", "first"}}));
		Base::Write(One, Env.Vals({{"name", "second"}})); // waits in this environment
		{
			Core::FEnv Other(Mine->OwningDatabase);
			const Strata::FEnv Theirs(&Other.Abi);
			Core::WorkInTransactionOf(*Mine, Other, [&]
			{
				const FRecordset Found = Base::Search(Theirs["res.groups"], FDomain{{"full_name", ST_EQ, "second"}});
				CHECK(Found.Num() == 1 && Found.Id() == One.Id());
				Base::Write(Found, Theirs.Vals({{"name", "third"}})); // waits in the other one
			});
		}
		CHECK_EQ(std::string(One.Get("name").AsStr()), std::string("third"));
		CHECK_EQ(Base::Search(Env["res.groups"], FDomain{{"full_name", ST_EQ, "third"}}).Num(), 1u);
		Env.Rollback();
		CHECK(One.Exists().IsEmpty()); // one transaction: the lender's
	});

	Run("transactions: while a batch works in one, neither the batch nor the work around it ends it", [&]
	{
		Begin({});
		auto Handle = Host::NewEnv();
		Strata::FEnv Env(Handle.get());
		const FRecordset One = Base::Create(Env["res.groups"], Env.Vals({{"name", "one"}}));
		Env.Commit();
		const FDomain Same{{"id", ST_EQ, static_cast<int64_t>(One.Id())}};
		Base::Write(One, Env.Vals({{"name", "two"}}));
		Core::FEnv* Mine = Core::Owner(Env.Raw());
		const uint32_t Mark = Mine->Savepoint();
		Env["res.groups"].ForEachBatch(Same, 10, [&](const FRecordset& Batch)
		{
			Base::Write(Batch, Batch.Env().Vals({{"name", "three"}}));
			CHECK_ERROR("as a whole", Batch.Env().Commit());
			CHECK_ERROR("as a whole", Batch.Env().Rollback());
			CHECK_ERROR("as a whole", Env.Commit());
			CHECK_ERROR("as a whole", Env.Rollback());
			CHECK_ERROR("as a whole", Mine->SavepointEnd(Mark, false));
			CHECK_EQ(std::string(Batch.Get("name").AsStr()), std::string("three"));
			Batch.Env().Atomic([] {}); // its own savepoints are its own to end
		});
		CHECK_EQ(std::string(One.Get("name").AsStr()), std::string("three"));
		Mine->SavepointEnd(Mark, false); // nothing of it was lost: it is taken back step by step
		CHECK_EQ(std::string(One.Get("name").AsStr()), std::string("two"));
		Env.Rollback();
		CHECK_EQ(std::string(One.Get("name").AsStr()), std::string("one"));
	});

	Run("transactions: a database is not closed under an open environment, whose caches an app finds where its records point", [&]
	{
		Begin({});
		std::string Why;
		{
			auto Handle = Host::NewEnv();
			const Strata::FEnv Env(Handle.get());
			CHECK(!Host::Close(Why) && Has(Why, "still has open environments"));
			const FRecordset Some = Base::Search(Env["res.groups"], FDomain{});
			for (const st_env* Raw : {Env.Raw(), Env.Sudo().Raw()})
			{
				CHECK_EQ(size_t(Raw->ncaches), Core::Owner(Env.Raw())->ModelRegistry->AllModels().size());
				CHECK(Raw->caches[Some.Raw().cache->model->index] == Some.Raw().cache);
			}
		}
		CHECK(Host::Close(Why));
	});

	Run("transactions: the first company is looked up again after a rollback, also when nothing else was read", [&]
	{
		Begin({});
		auto Handle = Host::NewEnv(), Others = Host::NewEnv();
		const Strata::FEnv Env(Handle.get()), Other(Others.get());
		const int64_t First = Env.Context("company_id").AsInt();
		CHECK(First > 0);
		const FRecordset Earlier = Base::Create(Other["res.company"], Other.Vals({{"name", "Earlier"}, {"sequence", -5}, {"currency_id", FValue::Ref(Other.Ref("base.USD").Id())}}));
		Other.Commit();
		Env.Rollback();
		CHECK_EQ(Env.Context("company_id").AsInt(), static_cast<int64_t>(Earlier.Id()));
	});

	Run("storage: links that wait go into their own tables, each way round", [&]
	{
		FStoreWorld World;
		const FRelSpec Pairs{"left_right_rel", "left_id", "right_id"}, Others{"left_friend_rel", "left_id", "right_id"}, Back{"left_right_rel", "right_id", "left_id"};
		World.Store->EnsureRelation(Pairs);
		World.Store->EnsureRelation(Others);
		World.Store->Begin();
		World.Store->BeginBatch();
		const st_id A = World.Add(World.Left, "a"), B = World.Add(World.Right, "b"), C = World.Add(World.Right, "c");
		World.Store->RelAdd(Pairs, A, {B}, true);
		World.Store->RelAdd(Others, A, {C}, true);
		World.Store->RelAdd(Back, C, {A}, true); // the same table, from the other side
		World.Store->RelAdd(Pairs, A, {B});      // a link there is already
		World.Store->EndBatch(true);
		CHECK(World.Store->RelRead(Pairs, {A}) == (FIdPairs{{A, B}, {A, C}}));
		CHECK(World.Store->RelRead(Others, {A}) == (FIdPairs{{A, C}}));
		CHECK(World.Store->RelRead(Back, {C}) == (FIdPairs{{C, A}}));
		World.Store->Commit();
	});

	Run("storage: the statements a connection keeps prepared come to an end, however many different ones are asked", [&]
	{
		FPreparedStatements Kept;
		CHECK(!Kept.Find("SELECT 1") && !Kept.IsFull());
		for (size_t Index = 0; Index < FPreparedStatements::Most; ++Index)
		{
			CHECK(!Kept.IsFull());
			const std::string Name = Kept.NextName();
			CHECK_EQ(Kept.Add("SELECT " + std::to_string(Index)), Name);
		}
		CHECK(Kept.IsFull() && *Kept.Find("SELECT 0") != *Kept.Find("SELECT 1"));
		Kept.Clear();
		CHECK(!Kept.IsFull() && !Kept.Find("SELECT 0"));
		Kept.Add(std::string(FPreparedStatements::MostText - 1, 'x')); // a few very long ones are as many
		CHECK(!Kept.IsFull());
		Kept.Add("y");
		CHECK(Kept.IsFull());
		Kept.Clear();
		CHECK(!Kept.IsFull());
	});

	Run("storage: a page that starts at a record, ends before it, or ends where the records do, is the same slice as counting to it, in every order (243)", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		const st_id X = World.Add(World.Right, "x"), Y = World.Add(World.Right, "y"), NoName = World.Store->Insert(World.Right, {{"name", FVal{}}}, World.Sure);
		const auto Number = [](int64_t Value)
		{ return Value ? FVal::OfInt(Value) : FVal{}; };
		const std::vector<std::tuple<const char*, int64_t, st_id>> Made{{"b", 2, X}, {nullptr, 0, 0}, {"a", 2, Y}, {"b", 1, NoName}, {nullptr, 3, X}, {"c", 0, 0}, {"b", 2, Y}};
		for (const auto& [Name, Size, Other] : Made)
		{
			IStore::FInsertHint Hint = World.Sure;
			Hint.Links = {World.Right};
			World.Store->Insert(World.Left, {{"name", Name ? FVal::OfStr(Name) : FVal{}}, {"size", Number(Size)}, {"other_id", FStoreWorld::Link(Other)}}, Hint);
		}
		const FStorePath ToOther{{"other_id", World.Right}};
		const std::vector<std::vector<FStoreOrder>> Orders{
			{},
			{{"name", false, {}}},
			{{"name", true, {}}},
			{{"size", false, {}}, {"name", true, {}}},
			{{"size", true, {}}, {"name", false, {}}},
			{{"name", false, ToOther}, {"size", true, {}}},
			{{"name", true, ToOther}, {"id", true, {}}},
		};
		int Wrong = 0;
		for (const std::vector<FStoreOrder>& Order : Orders)
		{
			FStorePage Whole;
			Whole.Order = Order;
			const std::vector<st_id> All = World.Store->Search(World.Left, {}, Whole);
			for (size_t At = 0; At < All.size(); ++At)
			{
				for (const uint32_t Limit : {1u, 2u, 0u})
				{
					FStorePage Page = Whole;
					Page.From = All[At];
					Page.Limit = Limit;
					const size_t End = Limit ? std::min(All.size(), At + Limit) : All.size();
					const auto Slice = [&](size_t From, size_t To)
					{ return std::vector<st_id>(All.begin() + static_cast<std::ptrdiff_t>(From), All.begin() + static_cast<std::ptrdiff_t>(To)); };
					Wrong += World.Store->Search(World.Left, {}, Page) != Slice(At, End);
					Page.bBefore = true;
					const size_t Begin = Limit && At > Limit ? At - Limit : 0;
					Wrong += World.Store->Search(World.Left, {}, Page) != Slice(Begin, At);
				}
			}
			for (const uint32_t Limit : {1u, 2u, 7u, 8u, 0u})
			{ // the last page: read from the end, the same slice
				FStorePage Last = Whole;
				Last.bBefore = true;
				Last.Limit = Limit;
				const size_t Begin = Limit && All.size() > Limit ? All.size() - Limit : 0;
				Wrong += World.Store->Search(World.Left, {}, Last) != std::vector<st_id>(All.begin() + static_cast<std::ptrdiff_t>(Begin), All.end());
			}
		}
		CHECK_EQ(Wrong, 0);
		FStorePage Ending;
		Ending.bBefore = true;
		Ending.Offset = 1;
		CHECK_ERROR("a search that ends where the records do skips none", World.Store->Search(World.Left, {}, Ending));
		// A record the search does not find starts nothing, nor says where it would stand; a page starts at one or skips some.
		FStorePage Page;
		const std::vector<st_id> Every = World.Store->Search(World.Left, {}, FStorePage{});
		Page.From = *std::max_element(Every.begin(), Every.end()) + 1000; // no record of it
		CHECK(World.Store->Search(World.Left, {}, Page).empty());
		FStoreTerm OnlyA;
		OnlyA.Column = "name";
		OnlyA.OperatorCode = ST_EQ;
		OnlyA.Value = FVal::OfStr("a");
		Page.From = World.Store->Search(World.Left, {}, FStorePage{})[0]; // "b"
		CHECK(World.Store->Search(World.Left, {OnlyA}, Page).empty());
		Page.Offset = 1;
		CHECK_ERROR("a search that starts at a record skips none", World.Store->Search(World.Left, {}, Page));
		World.Store->Commit();
	});

	Run("storage: grouping sets read in one pass are each the groups of their own grouping, and what they cannot be asked is refused", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		const st_id X = World.Add(World.Right, "x"), Y = World.Add(World.Right, "y");
		const std::vector<std::tuple<const char*, int64_t, st_id>> Made{{"b", 2, X}, {nullptr, 0, 0}, {"a", 2, Y}, {"b", 1, 0}, {nullptr, 3, X}, {"b", 2, Y}, {"a", 0, X}};
		for (const auto& [Name, Size, Other] : Made)
		{
			IStore::FInsertHint Hint = World.Sure;
			Hint.Links = {World.Right};
			World.Store->Insert(World.Left, {{"name", Name ? FVal::OfStr(Name) : FVal{}}, {"size", Size ? FVal::OfInt(Size) : FVal{}}, {"other_id", FStoreWorld::Link(Other)}}, Hint);
		}
		const std::vector<FStoreGroup> By{{"name", "", ST_F_CHAR}, {"other_id", "", ST_F_MANY2ONE}, {"size", "", ST_F_INT}};
		// Totals that can be added up from smaller groups, which PostgreSQL works out from the finest, and one that cannot.
		const std::vector<FStoreAggregate> AddedUp{{"", EAggregate::Records}, {"size", EAggregate::Sum, ST_F_INT}, {"size", EAggregate::Average, ST_F_INT}, {"size", EAggregate::Least, ST_F_INT}, {"name", EAggregate::Most, ST_F_CHAR}, {"size", EAggregate::Filled, ST_F_INT}};
		std::vector<FStoreAggregate> Totals{{"", EAggregate::Records}, {"size", EAggregate::Sum, ST_F_INT}, {"name", EAggregate::Different, ST_F_CHAR}};
		const auto Text = [](const std::vector<FVal>& Line, size_t From)
		{
			std::string Out;
			for (size_t Index = From; Index < Line.size(); ++Index)
			{
				Out += (Line[Index].IsNull() ? std::string("none") : Line[Index].Text()) + " ";
			}
			return Out;
		};
		FStorePage Page;
		for (const std::vector<uint64_t>& Sets :
		     std::vector<std::vector<uint64_t>>{{0b011, 0b001, 0, 0b100, 0b111}, {0b001, 0}, {0}, {0b100}, {0b001, 0b010}, {0b110, 0b101, 0}})
		{ // some leave a grouping out of every set, some have no set of all they use
			Page.Sets = Sets;
			Totals = (Sets.size() % 2 != 0) ? AddedUp : std::vector<FStoreAggregate>{{"", EAggregate::Records}, {"size", EAggregate::Sum, ST_F_INT}, {"name", EAggregate::Different, ST_F_CHAR}};
			const std::vector<std::vector<FVal>> Found = World.Store->Group(World.Left, {}, By, Totals, Page);
			for (size_t Place = 0; Place < Page.Sets.size(); ++Place)
			{
				std::vector<FStoreGroup> Own;
				for (size_t Index = 0; Index < By.size(); ++Index)
				{
					if (Page.Sets[Place] >> Index & 1)
					{
						Own.push_back(By[Index]);
					}
				}
				std::vector<std::string> Wanted, Got; // in the same order too
				for (const std::vector<FVal>& Line : World.Store->Group(World.Left, {}, Own, Totals, FStorePage{}))
				{
					Wanted.push_back(Text(Line, 0));
				}
				for (const std::vector<FVal>& Line : Found)
				{
					if (Line[0].IntValue == static_cast<int64_t>(Place))
					{
						std::vector<FVal> Kept;
						for (size_t Index = 0; Index < By.size(); ++Index)
						{
							CHECK(Page.Sets[Place] >> Index & 1 || Line[1 + Index].IsNull()); // outside its set: no value
							if (Page.Sets[Place] >> Index & 1)
							{
								Kept.push_back(Line[1 + Index]);
							}
						}
						Kept.insert(Kept.end(), Line.begin() + 1 + static_cast<std::ptrdiff_t>(By.size()), Line.end());
						Got.push_back(Text(Kept, 0));
					}
				}
				CHECK(Got == Wanted);
			}
			for (size_t Index = 1; Index < Found.size(); ++Index)
			{
				CHECK(Found[Index - 1][0].IntValue <= Found[Index][0].IntValue); // set by set
			}
		}
		Page.Sets = {0b011, 0b001, 0, 0b100, 0b111};
		FStoreTerm Nothing; // over no records: the whole is still a line, and the other sets have none
		Nothing.Column = "name";
		Nothing.OperatorCode = ST_EQ;
		Nothing.Value = FVal::OfStr("none of them");
		FStorePage Empty;
		Empty.Sets = {0b001, 0};
		const std::vector<std::vector<FVal>> Over = World.Store->Group(World.Left, {Nothing}, By, AddedUp, Empty);
		const std::vector<std::vector<FVal>> Plain = World.Store->Group(World.Left, {Nothing}, {}, AddedUp, FStorePage{});
		CHECK(Over.size() == 1 && Plain.size() == 1 && Text(Over[0], 0) == "1 none none none " + Text(Plain[0], 0));
		Page.Limit = 3;
		CHECK_EQ(World.Store->Group(World.Left, {}, By, Totals, Page).size(), size_t{3});
		Page.Limit = 0;
		const auto Refused = [&](const std::vector<FStoreGroup>& With, const FStorePage& Asked)
		{
			try
			{
				World.Store->Group(World.Left, {}, With, Totals, Asked);
			}
			catch (const FError&)
			{
				return true;
			}
			return false;
		};
		FStorePage Wrong = Page;
		Wrong.Sets = {0b1000};
		CHECK(Refused(By, Wrong)); // a grouping that is not asked for
		Wrong.Sets = {0b01, 0b01};
		CHECK(Refused(By, Wrong)); // the same set twice
		Wrong = Page;
		Wrong.Offset = 1;
		CHECK(Refused(By, Wrong));
		Wrong = Page;
		Wrong.ByResult = {{0, false}};
		CHECK(Refused(By, Wrong));
		CHECK(Refused({}, Page));
		FStorePage Whole = Page;
		Whole.Sets = {0};
		CHECK(Refused({}, Whole)); // a whole with nothing grouped by is no grouping set
		CHECK(Refused(std::vector<FStoreGroup>(64, By[0]), Whole));
		CHECK(!Refused(std::vector<FStoreGroup>(63, By[0]), Whole));
		std::vector<FStoreGroup> Linked = By;
		Linked[1].RelationTable.Table = "left_right_rel";
		CHECK(Refused(Linked, Page)); // its rows would count the other sets' records twice
		CHECK(!Refused(By, Page));
		World.Store->Commit();
	});

	Run("storage: a search is answered the same after hundreds of different ones", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		const st_id A = World.Add(World.Left, "a"), B = World.Add(World.Left, "b");
		int Wrong = 0;
		for (uint32_t Limit = 1; Limit <= 1100; ++Limit)
		{
			FStorePage Page;
			Page.Limit = Limit;
			Wrong += World.Store->Search(World.Left, {}, Page) != (Limit == 1 ? std::vector<st_id>{A} : std::vector<st_id>{A, B});
		}
		CHECK_EQ(Wrong, 0);
		World.Store->Commit();
	});

	Run("storage: ids rise in the order rows are made, waiting or not, and over two connections", [&]
	{
		FStoreWorld World;
		const std::unique_ptr<IStore> Second = World.Store->Connect();
		const auto Make = [&](IStore& By, bool bSure)
		{ return By.Insert(World.Left, FStoreWorld::Row("row"), bSure ? World.Sure : IStore::FInsertHint{}); };
		std::vector<st_id> Made;
		for (const bool bKeep : {true, false})
		{ // ids taken ahead are not kept for the next transaction, however this one ends
			World.Store->Begin();
			Made.push_back(Make(*World.Store, false)); // nothing was taken ahead yet
			Made.push_back(Make(*World.Store, true));
			Made.push_back(Make(*World.Store, false));
			Made.push_back(Make(*World.Store, true));
			bKeep ? World.Store->Commit() : World.Store->Rollback();
			Second->Begin();
			Made.push_back(Make(*Second, true));
			Second->Commit();
		}
		World.Store->Begin();
		Made.push_back(Make(*World.Store, true));
		World.Store->Commit();
		CHECK(std::adjacent_find(Made.begin(), Made.end(), std::greater_equal<>()) == Made.end());
	});

	Run("storage: a transaction that makes one row uses up a few ids, however many such there were before it", [&]
	{
		FStoreWorld World;
		std::vector<st_id> Made;
		for (int Count = 0; Count < 12; ++Count)
		{
			World.Store->Begin();
			Made.push_back(World.Add(World.Left, "row"));
			World.Store->Commit();
		}
		CHECK(Made.back() > Made.front() && Made.back() - Made.front() < 200);
	});

	Run("storage: a row that a transaction changes is its own until it ends: taking its change back undoes nobody else's (337)", [&]
	{
		for (const bool bRemoves : {false, true})
		{
			FStoreWorld World;
			World.Store->Begin();
			const st_id Row = World.Store->Insert(World.Left, World.Row("as it was"), {});
			World.Store->Commit();
			const std::unique_ptr<IStore> Saver = World.Store->Connect();
			World.Store->Begin();
			if (bRemoves)
			{
				World.Store->Remove(World.Left, {Row});
			}
			else
			{
				World.Store->Update(World.Left, {Row}, {{"size", FVal::OfInt(1)}});
			}
			std::atomic<bool> bSaved = false;
			std::thread Saving([&]
			{
				Saver->Begin();
				Saver->Update(World.Left, {Row}, {{"name", FVal::OfStr("saved")}});
				Saver->Commit();
				bSaved = true;
			});
			for (int Waits = 0; !bSaved && Waits < 30; ++Waits)
			{ // it waits for the row: a storage that lets it by is found out by what follows
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}
			World.Store->Rollback();
			Saving.join();
			const std::vector<std::vector<FVal>> Now = World.Store->Read(World.Left, {Row}, {"name", "size"});
			CHECK(Now.size() == 1 && Now[0].size() == 2 && Now[0][0].StringValue == "saved" && Now[0][1].IsNull());
		}
	});
	Run("storage: of two transactions that wait for a row of each other's one is refused, and the other goes on", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		const st_id One = World.Store->Insert(World.Left, World.Row("one"), {}), Two = World.Store->Insert(World.Left, World.Row("two"), {});
		World.Store->Commit();
		const std::unique_ptr<IStore> Other = World.Store->Connect();
		World.Store->Begin();
		Other->Begin();
		World.Store->Update(World.Left, {One}, {{"size", FVal::OfInt(1)}});
		Other->Update(World.Left, {Two}, {{"size", FVal::OfInt(2)}});
		std::atomic<int> Refused = 0;
		const auto Finish = [&](IStore& Store, st_id Row, int Size)
		{
			try
			{
				Store.Update(World.Left, {Row}, {{"size", FVal::OfInt(Size)}});
				Store.Commit();
			}
			catch (const FError& Problem)
			{
				Refused += std::string(Problem.what()).find("at the same time: try again") != std::string::npos ? 1 : 10;
				Store.Rollback();
			}
		};
		std::thread Waiting([&]
		{ Finish(*Other, One, 2); });
		Finish(*World.Store, Two, 1);
		Waiting.join();
		CHECK_EQ(Refused.load(), 1);
		const std::vector<std::vector<FVal>> Now = World.Store->Read(World.Left, {One, Two}, {"size"});
		CHECK(Now[0][0].IntValue == Now[1][0].IntValue && Now[0][0].IntValue > 0); // both are of the one that went on
	});
	Run("storage: a row is kept as the version that was read: changed by another or gone it is named, changed by this transaction not", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		const st_id One = World.Store->Insert(World.Left, World.Row("one"), {}), Two = World.Store->Insert(World.Left, World.Row("two"), {}),
					Gone = World.Store->Insert(World.Left, World.Row("gone"), {});
		World.Store->Commit();
		const auto StampsOf = [&](const std::vector<st_id>& Ids)
		{
			std::vector<int64_t> Stamps;
			for (const std::vector<FVal>& Row : World.Store->Read(World.Left, Ids, {RowStampColumn}))
			{
				Stamps.push_back(Row.at(0).IntValue);
			}
			return Stamps;
		};
		const std::unique_ptr<IStore> Other = World.Store->Connect();
		World.Store->Begin();
		const std::vector<st_id> All{Gone, One, Two};
		const std::vector<int64_t> Read = StampsOf(All);
		CHECK(Read[0] > 0 && Read[1] > 0 && Read[2] > 0);
		CHECK(World.Store->LockUnchanged(World.Left, All, Read).empty());
		World.Store->Rollback();

		World.Store->Begin();
		CHECK(StampsOf(All) == Read); // reading changes nothing, nor does keeping
		Other->Begin();
		Other->Update(World.Left, {Two}, {{"size", FVal::OfInt(2)}});
		Other->Remove(World.Left, {Gone});
		Other->Commit();
		CHECK(World.Store->LockUnchanged(World.Left, All, Read) == (std::vector<st_id>{Gone, Two}));
		CHECK(World.Store->LockUnchanged(World.Left, {One}, {Read[1] + 1}) == std::vector<st_id>{One}); // another stamp than the row's
		// Its own changes, one of them inside a step, leave the row the version it read.
		World.Store->Update(World.Left, {One}, {{"size", FVal::OfInt(1)}});
		World.Store->Savepoint("step");
		World.Store->Update(World.Left, {One}, {{"size", FVal::OfInt(2)}});
		CHECK(World.Store->LockUnchanged(World.Left, {One}, {Read[1]}).empty());
		World.Store->Release("step");
		CHECK(World.Store->LockUnchanged(World.Left, {One}, {Read[1]}).empty());
		World.Store->Commit();
		World.Store->Begin(); // saved, it is another version to whoever read the one before, this store included
		CHECK(World.Store->LockUnchanged(World.Left, {One}, {Read[1]}) == std::vector<st_id>{One});
		World.Store->Rollback();
	});
	Run("storage: keeping a row another is changing waits, and then looks at the row as that one left it", [&]
	{
		for (const bool bSaves : {true, false})
		{
			FStoreWorld World;
			World.Store->Begin();
			const st_id Row = World.Store->Insert(World.Left, World.Row("as it was"), {});
			World.Store->Commit();
			const std::unique_ptr<IStore> Other = World.Store->Connect();
			World.Store->Begin();
			const int64_t Read = World.Store->Read(World.Left, {Row}, {RowStampColumn})[0][0].IntValue;
			Other->Begin();
			Other->Update(World.Left, {Row}, {{"size", FVal::OfInt(1)}});
			std::vector<st_id> Changed;
			std::thread Keeping([&]
			{ Changed = World.Store->LockUnchanged(World.Left, {Row}, {Read}); });
			std::this_thread::sleep_for(std::chrono::milliseconds(200)); // whether it waits by now or comes later, the answer is the same
			bSaves ? Other->Commit() : Other->Rollback();
			Keeping.join();
			CHECK(Changed == (bSaves ? std::vector<st_id>{Row} : std::vector<st_id>{}));
			World.Store->Rollback();
		}
	});
	Run("storage: of many who take from the same number at once, down to a limit, nobody takes what is not there", [&]
	{
		FStoreWorld World;
		World.Store->Begin();
		const st_id Stock = World.Store->Insert(World.Left, {{"name", FVal::OfStr("stock")}, {"size", FVal::OfInt(5)}}, {});
		World.Store->Commit();
		std::atomic<int> Taken = 0, Refused = 0;
		std::vector<std::thread> Takers;
		for (int Index = 0; Index < 12; ++Index)
		{
			Takers.emplace_back([&]
			{
				const std::unique_ptr<IStore> Mine = World.Store->Connect();
				Mine->Begin();
				Mine->Increment(World.Left, "size", Stock, -1, 0) ? ++Taken : ++Refused;
				Mine->Commit();
			});
		}
		for (std::thread& Taker : Takers)
		{
			Taker.join();
		}
		CHECK(Taken == 5 && Refused == 7);
		CHECK_EQ(World.Store->Read(World.Left, {Stock}, {"size"})[0][0].IntValue, 0);
		CHECK_ERROR("the record does not exist", World.Store->Increment(World.Left, "size", Stock + 100, -1, 0));
	});
	Run("storage: servers that record their apps at once take turns, and the list is one of theirs whole", [&]
	{
		FStoreWorld World;
		const std::vector<std::set<std::string>> Lists = {{"base", "contacts"}, {"base", "mail", "sale"}, {"base"}, {"base", "contacts", "stock"}};
		std::atomic<int> Failed = 0;
		std::vector<std::thread> Servers;
		for (size_t Index = 0; Index < 8; ++Index)
		{
			Servers.emplace_back([&, Index]
			{
				const std::unique_ptr<IStore> Mine = World.Store->Connect();
				for (int Round = 0; Round < 25; ++Round)
				{
					try
					{
						Mine->SaveApps(Lists[(Index + static_cast<size_t>(Round)) % Lists.size()]);
					}
					catch (const std::exception&)
					{
						++Failed;
					}
				}
			});
		}
		for (std::thread& Server : Servers)
		{
			Server.join();
		}
		CHECK_EQ(Failed.load(), 0);
		const std::vector<std::string> Kept = World.Store->LoadApps();
		CHECK(std::ranges::count(Lists, std::set<std::string>(Kept.begin(), Kept.end())) == 1);
	});
	Run("storage: a secret of the database is made once, by whichever server asks first, and is the same for all of them", [&]
	{
		FStoreWorld World;
		std::vector<std::string> Seen(8);
		std::vector<std::thread> Servers;
		for (size_t Index = 0; Index < Seen.size(); ++Index)
		{
			Servers.emplace_back([&, Index]
			{ Seen[Index] = World.Store->Connect()->KeptSecret("one"); });
		}
		for (std::thread& Server : Servers)
		{
			Server.join();
		}
		CHECK_EQ(Seen.front().size(), size_t(64)); // 32 bytes, as hex
		CHECK(std::ranges::count(Seen, Seen.front()) == 8);
		CHECK(World.Store->KeptSecret("one") == Seen.front());
		CHECK(World.Store->KeptSecret("another") != Seen.front());
	});
	Run("storage: a rule is kept whichever way a row comes, says what it says now, and goes when it is no longer asked for", [&]
	{
		FStoreWorld World;
		FStoreTerm Big;
		Big.Column = "size";
		Big.OperatorCode = ST_GT;
		Big.Value = FVal::OfInt(10);
		FStoreTerm Small = Big;
		Small.OperatorCode = ST_LT;
		const auto Put = [&](int64_t Size)
		{
			World.Store->Begin();
			std::string Said;
			try
			{
				World.Store->Insert(World.Left, {{"size", FVal::OfInt(Size)}, {"name", FVal::OfStr("n" + std::to_string(Size))}});
				World.Store->Commit();
			}
			catch (const FStoreRefusal& Refusal)
			{
				Said = '"' + Refusal.Rule + "\" " + Refusal.what();
				World.Store->Rollback();
			}
			return Said;
		};
		World.Store->EnsureConstraints(World.Left, {{"t_size", {}, {Big}}, {"t_name", {"name"}, {}}});
		CHECK_EQ(Put(20), std::string());
		CHECK(Has(Put(5), "\"t_size\""));
		CHECK(Has(Put(20), "\"t_name\""));
		World.Store->EnsureConstraints(World.Left, {{"t_name", {"name"}, {}}});
		World.Store->Begin();
		World.Store->Remove(World.Left, World.Store->Search(World.Left, {}, {}));
		World.Store->Commit();
		CHECK_EQ(Put(5), std::string());
		World.Store->EnsureConstraints(World.Left, {{"t_size", {}, {Small}}, {"t_name", {"name"}, {}}});
		CHECK(Has(Put(20), "\"t_size\""));
		World.Store->EnsureConstraints(World.Left, {{"t_size", {}, {Small}}, {"t_name", {"size"}, {}}}); // the same names, the second says something else
		CHECK_EQ(Put(6), std::string());
		CHECK(Has(Put(6), "\"t_name\""));

		// Many rows at once are refused as one is, few and many.
		for (const int Count : {2, 300})
		{
			World.Store->Begin();
			std::string Broken;
			try
			{
				World.Store->BeginBatch();
				for (int At = 0; At < Count; ++At)
				{
					World.Store->Insert(World.Left, {{"size", FVal::OfInt(8)}}, World.Sure);
				}
				World.Store->EndBatch(true);
			}
			catch (const FStoreRefusal& Refusal)
			{
				Broken = Refusal.Rule;
			}
			CHECK_EQ(Broken, "t_name");
			World.Store->Rollback();
		}

		// A rule may list the values there can be, and those there cannot.
		FStoreTerm Listed, Spared;
		Listed.Column = Spared.Column = "size";
		Listed.OperatorCode = ST_IN;
		Listed.Ids = {5, 6, 7, 8};
		Spared.OperatorCode = ST_NOT_IN;
		Spared.Ids = {8};
		World.Store->EnsureConstraints(World.Left, {{"t_listed", {}, {Listed, Spared}}});
		CHECK_EQ(Put(7), std::string());
		CHECK(Has(Put(8), "\"t_listed\""));
		CHECK(Has(Put(9), "\"t_listed\""));

		if (OnPostgres())
		{ // a rule somebody else made stays, though nobody here asks for it, until one of ours has its name
			RunByHand(World.Where, "ALTER TABLE left_row ADD CONSTRAINT by_hand CHECK (size <> 4)");
			World.Store->EnsureConstraints(World.Left, {});
			CHECK_EQ(Put(8), std::string());
			CHECK(Has(Put(4), "\"by_hand\""));
			World.Store->EnsureConstraints(World.Left, {{"by_hand", {}, {Small}}});
			CHECK_EQ(Put(4), std::string());
			CHECK(Has(Put(20), "\"by_hand\""));
			// One that says the same already is left alone: making it again would wait for whoever works on the table, for good.
			const std::unique_ptr<IStore> Other = World.Store->Connect();
			Other->Begin();
			Other->Insert(World.Left, FStoreWorld::Row("being made"));
			World.Store->EnsureConstraints(World.Left, {{"by_hand", {}, {Small}}});
			Other->Commit();
		}
	});

	Run("storage: what a database refuses is said in plain words by its kind, and what no value causes is a fault", []
	{
		CHECK_EQ(Core::RefusalWords("23505"), "That value is taken: it may be used only once");
		CHECK_EQ(Core::RefusalWords("23503"), "This points to a record that is not there, or a record still points to it");
		CHECK_EQ(Core::RefusalWords("23502"), "A value that is needed was left empty");
		CHECK_EQ(Core::RefusalWords("23514"), "A value is not one that is allowed here");
		CHECK_EQ(Core::RefusalWords("23P01"), "This would break a rule of the database");
		CHECK_EQ(Core::RefusalWords("40001"), "Somebody else changed the same records at the same time: try again");
		CHECK_EQ(Core::RefusalWords("40P01"), Core::RefusalWords("40001"));
		CHECK_EQ(Core::RefusalWords("57014"), "This took too long and was stopped");
		CHECK_EQ(Core::RefusalWords("55P03"), "Somebody else is working on the same records: try again when they are done");
		CHECK_EQ(Core::RefusalWords("22003"), "A value is not of the right kind, or is too large");
		CHECK_EQ(Core::RefusalWords("54000"), "A value is too large to be kept: make it shorter");
		CHECK_EQ(Core::RefusalWords("42601"), "");
		CHECK_EQ(Core::RefusalWords("40002"), "");
		CHECK_EQ(Core::RefusalWords(""), "");
	});

	Run("storage: PostgreSQL is spoken to in UTF-8 whatever the computer says, and its own words go to the log only", []
	{
		if (!OnPostgres())
		{
			return Skip("only PostgreSQL has a text encoding to choose and words of its own");
		}
#ifdef _WIN32
		_putenv_s("PGCLIENTENCODING", "LATIN1");
#else
		setenv("PGCLIENTENCODING", "LATIN1", 1);
#endif
		const std::string Storage = FreshSchema("words");
		Core::FPostgresConnection Connection(GPostgres, Storage.substr(9, Storage.find(']') - 9), true);
		const Core::FQueryResult Encoding = Connection.TryStatement("SHOW client_encoding");
		CHECK_EQ(std::string(PQgetvalue(Encoding.get(), 0, 0)), "UTF8");
		const auto FaultOf = [&](const Core::FSql& Sql)
		{
			try
			{
				Connection.RunStatement(Sql, "asking this");
			}
			catch (const FFault& Fault)
			{
				return std::string(Fault.what());
			}
			catch (const FError&)
			{
			}
			return std::string();
		};
		CHECK_EQ(FaultOf("SELEC 1"), "the database could not carry out asking this");
		CHECK_EQ(FaultOf("SELECT 1/0"), "");
		CHECK_ERROR("A value is not of the right kind", Connection.RunStatement("SELECT 1/0", "dividing"));
		Connection.RunStatement("CREATE TABLE twice (code text CONSTRAINT one_code UNIQUE)", "making a table");
		Connection.RunStatement("INSERT INTO twice VALUES ('a')", "adding");
		std::string Rule = "none";
		try
		{
			Connection.RunStatement("INSERT INTO twice VALUES ('a')", "adding again");
		}
		catch (const Core::FStoreRefusal& Refusal)
		{
			Rule = Refusal.Rule;
			CHECK_EQ(std::string(Refusal.what()), Core::RefusalWords("23505"));
			CHECK_EQ(Refusal.Kind, "23505");
		}
		CHECK_EQ(Rule, "one_code");
		CHECK_ERROR("A value is not one that is allowed here", Connection.RunStatement("ALTER TABLE twice ADD CONSTRAINT short CHECK (length(code) > 3)", "adding a rule"));
		// A type's name goes into statements after "::": one that is not as PostgreSQL writes its own is refused.
		Connection.RunStatement("CREATE TABLE plain (amount numeric(16,2), at timestamp, codes text[])", "making a table");
		Core::FColumnTypes Types{Connection};
		CHECK_EQ(Types.TypeOf("plain", "amount"), "numeric(16,2)");
		CHECK_EQ(Types.TypeOf("plain", "at"), "timestamp without time zone");
		CHECK_EQ(Types.TypeOf("plain", "codes"), "text[]");
		Connection.RunStatement("CREATE TYPE \"odd'type\" AS ENUM ('a'); CREATE TABLE odd (name \"odd'type\")", "making a type");
		CHECK_ERROR("a column of a type Strata does not make", Types.TypeOf("odd", "name"));
		// SQL holds nothing from outside (PostgresSql.h): a name stays one name and a text one text, whatever they say, and a
		// type or a number that SQL could not hold as one is refused.
		const Core::FSql Odd = Connection.QuotedName("a\"; DROP TABLE plain; --");
		CHECK_EQ(std::string(Odd.Text()), "\"a\"\"; DROP TABLE plain; --\"");
		Connection.RunStatement("CREATE TABLE " + Odd + " (said text)", "making a table of an odd name");
		Connection.RunStatement("INSERT INTO " + Odd + " VALUES (" + Connection.QuotedText("it's'); DROP TABLE plain; --") + ")", "keeping an odd text");
		const Core::FQueryResult Kept = Connection.TryStatement("SELECT said FROM " + Odd + ", plain");
		CHECK(PQresultStatus(Kept.get()) == PGRES_TUPLES_OK); // both tables are there
		CHECK_EQ(std::string(Connection.QuotedText("it's").Text()), "'it''s'");
		CHECK_EQ(std::string(Core::FSql::TypeName("numeric(16,2)").Text()), "numeric(16,2)");
		CHECK_ERROR("a type Strata does not make", Core::FSql::TypeName("int; DROP TABLE plain"));
		CHECK_ERROR("a type Strata does not make", Core::FSql::TypeName(""));
		CHECK_ERROR("a type Strata does not make", Core::FSql::TypeName(std::string(64, 'a')));
		CHECK_EQ(std::string(Core::FSql::TypeName(std::string(63, 'a')).Text()), std::string(63, 'a'));
		CHECK_EQ(std::string((Core::FSql::Number(-12) + "," + Core::FSql::Parameter(3) + "," + Core::FSql::Fraction(0.5)).Text()), "-12,$3,0.5");
		CHECK_ERROR("not finite", Core::FSql::Fraction(std::numeric_limits<double>::infinity()));
		CHECK_ERROR("not finite", Core::FSql::Fraction(std::numeric_limits<double>::quiet_NaN()));
		// An answer is read within its bytes, whoever sent it: a value of the wrong size for its type is refused.
		const auto AnswerOf = [](Oid Type, std::string Bytes)
		{
			PGresAttDesc Column{};
			Column.name = const_cast<char*>("value");
			Column.typid = Type;
			Column.format = 1;
			Column.typlen = -1;
			Column.atttypmod = -1;
			Core::FQueryResult Answer(PQmakeEmptyPGresult(nullptr, PGRES_TUPLES_OK));
			PQsetResultAttrs(Answer.get(), 1, &Column);
			PQsetvalue(Answer.get(), 0, 0, Bytes.data(), static_cast<int>(Bytes.size()));
			return Answer;
		};
		CHECK_EQ(static_cast<int64_t>(Core::ValueAt(AnswerOf(Core::OidInt4, std::string("\0\0\0\x2a", 4)).get(), 0, 0).IntValue), int64_t(42));
		CHECK_ERROR("4 bytes where its type has another size", Core::ValueAt(AnswerOf(Core::OidInt8, std::string("\0\0\0\x2a", 4)).get(), 0, 0));
		CHECK_ERROR("0 bytes where its type has another size", Core::ValueAt(AnswerOf(Core::OidBool, "").get(), 0, 0));
		CHECK_ERROR("0 bytes where its type has another size", Core::ValueAt(AnswerOf(Core::OidJsonb, "").get(), 0, 0));
		CHECK_ERROR("2 bytes where its type has another size", Core::ValueAt(AnswerOf(Core::OidDate, "ab").get(), 0, 0));
		CHECK_ERROR("2 bytes where its type has another size", Core::ValueAt(AnswerOf(Core::OidXid, "ab").get(), 0, 0)); // a row's stamp (xmin)
		CHECK_ERROR("7 bytes where its type has another size", Core::ValueAt(AnswerOf(Core::OidTimestamp, "1234567").get(), 0, 0));
		CHECK_ERROR("a number Strata cannot read", Core::ValueAt(AnswerOf(Core::OidNumeric, std::string("\0\x02\0\x5f\x31\xa0", 6)).get(), 0, 0));
		// A schema anybody may create functions in is refused (CVE-2018-1058); the same schema is taken once that right is gone.
		const std::string SharedStorage = FreshSchema("shared");
		const std::string Shared = SharedStorage.substr(9, SharedStorage.find(']') - 9);
		Core::FPostgresConnection(GPostgres, Shared, true).RunStatement("GRANT CREATE ON SCHEMA " + Connection.QuotedName(Shared) + " TO PUBLIC", "opening the schema to all");
		CHECK_ERROR("anybody may create tables and functions in the schema", Core::FPostgresConnection(GPostgres, Shared, false));
		Connection.RunStatement("REVOKE CREATE ON SCHEMA " + Connection.QuotedName(Shared) + " FROM PUBLIC", "closing the schema");
		CHECK_EQ(Core::FPostgresConnection(GPostgres, Shared, false).IsIdle(), true);
	});

	Run("storage: rows that wait in a transaction something went wrong in are refused with the database's reason, few and many", [&]
	{
		if (!OnPostgres())
		{
			return Skip("in memory no row waits, and nothing that goes wrong ends a transaction");
		}
		FStoreWorld World;
		World.Store->Begin();
		World.Add(World.Left, "stored");
		World.Store->Commit();
		for (const int Count : {2, 300})
		{ // the many go another way (COPY), whose own complaint that it never began would hide the reason
			World.Store->Begin();
			World.Store->BeginBatch();
			for (int At = 0; At < Count; ++At)
			{
				World.Add(World.Left, "waits");
			}
			CHECK_ERROR("taking record ids", World.Store->Insert("nowhere", FStoreWorld::Row("lost"))); // goes wrong, and sends nothing that waits
			std::string Said;
			try
			{
				World.Store->EndBatch(true);
			}
			catch (const Strata::FError& Wrong)
			{
				Said = Wrong.what();
			}
			CHECK(Has(Said, "inserting records") && !Has(Said, "COPY"));
			World.Store->Rollback();
		}
		World.Store->Begin();
		CHECK_EQ(World.Rows(World.Left), FStrings{"stored"});
		World.Store->Commit();
	});

	Run("storage: every committed change of a watched table is noted, whoever makes it; of another column, or taken back, it is not", [&]
	{
		FStoreWorld World;
		World.Store->EnsureWatched({{World.Left, {"name"}}, {World.Right, {}}});
		if (!OnPostgres())
		{ // in memory there is nobody else to hear of
			CHECK(World.Store->ChangesNoted().empty());
			return;
		}
		const std::unique_ptr<IStore> Other = World.Store->Connect();
		const std::unique_ptr<IStore> Third = World.Store->Connect();
		// What a transaction that begins now is told.
		const auto Told = [&]
		{
			Third->Begin();
			const std::string Text = Third->ChangesNoted();
			Third->Commit();
			return Text;
		};
		std::string Last = Told();
		// Whether what the other connection does is heard of on a third.
		const auto Noted = [&](const std::function<void()>& Change)
		{
			Other->Begin();
			Change();
			CHECK_EQ(Told(), Last); // not before it is committed
			Other->Commit();
			const std::string Now = Told();
			const bool bHeard = Now != Last;
			Last = Now;
			return bHeard;
		};
		st_id A = 0, B = 0;
		CHECK(Noted([&]
		{ A = Other->Insert(World.Left, FStoreWorld::Row("a")); }));
		CHECK(Noted([&]
		{ B = Other->Insert(World.Right, FStoreWorld::Row("b")); }));
		CHECK(Noted([&]
		{ Other->Update(World.Left, {A}, {{"name", FVal::OfStr("c")}}); }));
		CHECK(!Noted([&]
		{ Other->Update(World.Left, {A}, {{"size", FVal::OfInt(3)}}); }));
		CHECK(Noted([&]
		{ Other->Update(World.Right, {B}, {{"size", FVal::OfInt(3)}}); }));
		// Two at once: both are heard of, each as it is committed, and neither waits for the other.
		World.Store->Begin();
		World.Store->Update(World.Left, {A}, {{"name", FVal::OfStr("d")}});
		CHECK(Noted([&]
		{ Other->Update(World.Right, {B}, {{"name", FVal::OfStr("e")}}); }));
		World.Store->Commit();
		CHECK(Told() != Last);
		Last = Told();
		CHECK(Noted([&]
		{ Other->Remove(World.Left, {A}); }));
		// What is watched may change: the same again leaves it, other columns take the place of the ones before.
		Other->Begin();
		Other->Insert(World.Right, FStoreWorld::Row("being made"));
		Other->Insert(World.Left, FStoreWorld::Row("being made")); // having either noted anew would wait for this to end, for good
		World.Store->EnsureWatched({{World.Left, {"name"}}, {World.Right, {}}});
		Other->Commit();
		Last = Told();
		World.Store->EnsureWatched({{World.Left, {"size"}}});
		CHECK(Noted([&]
		{ A = Other->Insert(World.Left, FStoreWorld::Row("f")); }));
		CHECK(!Noted([&]
		{ Other->Update(World.Left, {A}, {{"name", FVal::OfStr("g")}}); }));
		CHECK(Noted([&]
		{ Other->Update(World.Left, {A}, {{"size", FVal::OfInt(4)}}); }));
	});

	Run("storage: one row that is not sure is refused where it is made, and a link between tables can be let go of", [&]
	{
		FStoreWorld World;
		if (!OnPostgres())
		{ // in memory the framework alone looks after links
			World.Store->DropReference(World.Left, "other_id");
			CHECK_EQ(World.Store->Count(World.Left, {}), 0);
			return;
		}
		World.Store->Begin();
		CHECK_ERROR("This points to a record that is not there", World.Store->Insert(World.Left, FStoreWorld::Row("lost", 987654)));
		World.Store->Rollback();
		World.Store->Begin();
		World.Store->BeginBatch(); // every row may wait from here, until the transaction is over
		World.Store->Insert(World.Left, FStoreWorld::Row("kept"));
		World.Store->Commit();
		World.Store->Begin();
		CHECK_ERROR("This points to a record that is not there", World.Store->Insert(World.Left, FStoreWorld::Row("lost", 987654)));
		World.Store->Rollback();
		World.Store->DropReference(World.Left, "other_id");
		World.Store->DropReference(World.Left, "other_id"); // there is none any more
		World.Store->Begin();
		World.Store->Insert(World.Left, FStoreWorld::Row("lost", 987654));
		World.Store->Commit();
		World.Store->Begin();
		CHECK_EQ(World.Rows(World.Left), (FStrings{"kept", "lost>987654"}));
		World.Store->Commit();
	});

	Run("storage: a column that was deleted, alone or with its table, and comes back as another kind takes values of the new kind", [&]
	{
		FStoreWorld World;
		const auto Dated = [](uint32_t Type, int64_t Value)
		{
			FVal Out;
			Out.Type = Type;
			Out.IntValue = Value;
			return Out;
		};
		const int64_t Noon = (int64_t(20000) * 24 + 12) * 3600 * 1000000;
		for (const std::string Table : {"dated_alone", "dated_whole"})
		{
			World.Store->EnsureTable(Table, {{"at", ST_F_DATE, false, -1, {}}});
			World.Store->Begin();
			World.Store->Insert(Table, {{"at", Dated(ST_DATE, 20000)}}, World.Sure);
			World.Store->DeleteStored(Table == "dated_whole" ? FStoredParts{{Table}, {}} : FStoredParts{{}, {{Table, "at"}}});
			World.Store->Commit();
			World.Store->Connect()->EnsureTable(Table, {{"at", ST_F_DATETIME, false, -1, {}}}); // another connection brings it back
			World.Store->Begin();
			const st_id Id = World.Store->Insert(Table, {{"at", Dated(ST_DATETIME, Noon)}}, World.Sure);
			CHECK_EQ(World.Store->Read(Table, {Id}, {"at"})[0][0].IntValue, Noon);
			World.Store->Commit();
		}
	});

	Run("storage: a name another table holds takes a tag from its table and column, and stays within 63 bytes", [&]
	{
		CHECK_EQ(OdooIndexName("sale_order", "line_partner_id", false), "sale_order_line_partner_id_idx");
		CHECK_EQ(OdooIndexName("t", "name", true), "t_name_part_idx");
		CHECK_EQ(OdooRuleName("sale_order", "line_partner_id"), "sale_order_line_partner_id");
		const std::string Base = "sale_order_line_partner_id_idx";
		const std::string FirstKey = IndexClashKey("sale_order", "line_partner_id"), SecondKey = IndexClashKey("sale_order_line", "partner_id");
		CHECK(FirstKey != SecondKey); // the names cut to one still tell the two tables apart
		CHECK_EQ(RuleClashKey("sale_order", "sale_order_line_partner_id"), "sale_order.rule.sale_order_line_partner_id");
		CHECK_EQ(ClashingName(Base, FirstKey, 0), Base);
		const std::string First = ClashingName(Base, FirstKey, 1), Second = ClashingName(Base, SecondKey, 1);
		CHECK(First.starts_with(Base + "_") && Second.starts_with(Base + "_"));
		CHECK(First != Second);
		CHECK_EQ(First.size(), Base.size() + 9);          // "_" and the eight hex digits
		CHECK_EQ(ClashingName(Base, FirstKey, 1), First); // the same table and column always get the same name
		CHECK(ClashingName(Base, FirstKey, 2) != First);  // another where that one is taken too
		const std::string Long(63, 'x'), Cut = ClashingName(Long, FirstKey, 1);
		CHECK_EQ(Cut.size(), size_t(63)); // the readable start and a tag, never over 63 bytes
		CHECK(Cut != Long && Cut.starts_with(std::string(54, 'x')));
	});

	Run("storage: an index over some rows refuses nothing, is made again when it says something else and goes when no longer asked for; a key counts no value as a value", [&]
	{
		const std::string Where = Storage("ruleindex");
		const std::unique_ptr<IStore> Store = MakeStore(Where);
		Store->EnsureTable("idx_move", {{"product", ST_F_INT, false, -1, {}}, {"lot", ST_F_INT, false, -1, {}}, {"state", ST_F_CHAR, false, -1, {}}});
		Store->EnsureIndex("idx_move", "lot", false); // somebody else's: never taken away
		const auto StateIsNot = [](const char* State)
		{
			FStoreTerm Term;
			Term.Column = "state";
			Term.OperatorCode = ST_NE;
			Term.Value = FVal::OfStr(State);
			return Term;
		};
		const auto Index = [](std::vector<FStoreTerm> Among)
		{
			FStoreConstraint Made{"idx_move_open", {"product", "lot"}, {}, std::move(Among)};
			Made.bIndexOnly = true;
			return Made;
		};
		const auto Says = [&]
		{
			FStrings Out;
			for (const std::string& One : OnPostgres() ? StoredIndexes(Where, "idx_move") : FStrings())
			{
				Out.push_back(One.substr(One.find(" USING ")));
			}
			return Out;
		};
		CHECK(Store->EnsureConstraints("idx_move", {Index({StateIsNot("done")})})[0].Name == "idx_move_open");
		const FStrings Made = OnPostgres() ? StoredIndexes(Where, "idx_move") : FStrings();
		CHECK(Store->EnsureConstraints("idx_move", {Index({StateIsNot("done")})})[0].Name == "idx_move_open"); // asked again, as at each start:
		CHECK(Made == (OnPostgres() ? StoredIndexes(Where, "idx_move") : FStrings()));                         // the same index, under its name
		Store->Begin();
		for (int Twice = 0; Twice < 2; ++Twice)
		{
			Store->Insert("idx_move", {{"product", FVal::OfInt(1)}, {"lot", FVal::OfInt(2)}, {"state", FVal::OfStr("open")}});
		}
		Store->Commit(); // two rows alike: an index refuses neither
		if (OnPostgres())
		{
			CHECK_EQ(Says(), (FStrings{" USING btree (lot)", " USING btree (product, lot) WHERE (state <> 'done'::text)", " USING btree (id)"}));
			CHECK(StoredRules(Where, "idx_move").empty()); // an index is no rule
		}
		Store->EnsureConstraints("idx_move", {Index({StateIsNot("cancel")})});
		if (OnPostgres())
		{
			CHECK_EQ(Says(), (FStrings{" USING btree (lot)", " USING btree (product, lot) WHERE (state <> 'cancel'::text)", " USING btree (id)"}));
		}
		Store->EnsureConstraints("idx_move", {});
		if (OnPostgres())
		{
			CHECK_EQ(Says(), (FStrings{" USING btree (lot)", " USING btree (id)"}));
		}
		// A key: two rows without a lot are alike; a plain unique rule of the same name before it is swapped for it.
		Store->EnsureTable("idx_quant", {{"product", ST_F_INT, false, -1, {}}, {"lot", ST_F_INT, false, -1, {}}});
		Store->EnsureConstraints("idx_quant", {{"idx_quant_key", {"product", "lot"}, {}}});
		Store->Begin();
		Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}});
		Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}}); // a plain rule: no value clashes with none
		Store->Rollback();
		FStoreConstraint Key{"idx_quant_key", {"product", "lot"}, {}};
		Key.bEmptyIsValue = true;
		Store->EnsureConstraints("idx_quant", {Key});
		Store->Begin();
		Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}});
		Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}, {"lot", FVal::OfInt(7)}});
		Store->Insert("idx_quant", {{"lot", FVal::OfInt(7)}});
		CHECK_ERROR("That value is taken", Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}}));
		Store->Rollback();
		if (OnPostgres())
		{
			CHECK_EQ(StoredRules(Where, "idx_quant"), (FStrings{"idx_quant_key"}));
		}
		// The rule becomes an index of the same name: the rule goes, the index refuses nothing.
		FStoreConstraint IndexInstead{"idx_quant_key", {"product", "lot"}, {}};
		IndexInstead.bIndexOnly = true;
		Store->EnsureConstraints("idx_quant", {IndexInstead});
		Store->Begin();
		Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}});
		Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}});
		Store->Rollback();
		if (OnPostgres())
		{
			CHECK(StoredRules(Where, "idx_quant").empty());
			CHECK_EQ(StoredIndexes(Where, "idx_quant").size(), size_t(2));
		}
		// And back: the index goes, the rule is made again.
		Store->EnsureConstraints("idx_quant", {Key});
		Store->Begin();
		Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}});
		CHECK_ERROR("That value is taken", Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}}));
		Store->Rollback();
	});

	Run("storage: rules whose names would be one on two tables take two and keep them, for unique and check alike", [&]
	{
		const std::string Where = Storage("rulenames");
		const std::unique_ptr<IStore> Store = MakeStore(Where);
		for (const char* Table : {"rule_order", "rule_order_line"})
		{
			Store->EnsureTable(Table, {{"code", ST_F_CHAR, false, -1, {}}});
		}
		const std::string Base = "rule_order_line_code";
		const std::vector<FStoreConstraint> First = Store->EnsureConstraints("rule_order", {{Base, {"code"}, {}}});
		const std::vector<FStoreConstraint> Second = Store->EnsureConstraints("rule_order_line", {{Base, {"code"}, {}}});
		CHECK_EQ(First[0].Name, Base);
		CHECK(Second[0].Name != Base && Second[0].Name.starts_with(Base + "_"));
		// A later look asks for the Odoo names again and keeps the ones the rules were given.
		CHECK_EQ(Store->EnsureConstraints("rule_order", {{Base, {"code"}, {}}})[0].Name, Base);
		CHECK_EQ(Store->EnsureConstraints("rule_order_line", {{Base, {"code"}, {}}})[0].Name, Second[0].Name);
		// Both rules hold: a duplicate is refused on each table.
		for (const char* Table : {"rule_order", "rule_order_line"})
		{
			Store->Begin();
			Store->Insert(Table, {{"code", FVal::OfStr("same")}});
			Store->Commit();
			Store->Begin();
			CHECK_ERROR("That value is taken", Store->Insert(Table, {{"code", FVal::OfStr("same")}}));
			Store->Rollback();
		}
		if (OnPostgres())
		{
			CHECK_EQ(StoredRules(Where, "rule_order"), (FStrings{Base}));
			CHECK_EQ(StoredRules(Where, "rule_order_line"), (FStrings{Second[0].Name}));
		}
		// Two check rules, which PostgreSQL keeps apart from an index, take two names as well and both hold.
		FStoreTerm NotBad;
		NotBad.Column = "code";
		NotBad.OperatorCode = ST_NE;
		NotBad.Value = FVal::OfStr("bad");
		const std::string CheckBase = "rule_order_line_check";
		const std::vector<FStoreConstraint> CheckFirst = Store->EnsureConstraints("rule_order", {{CheckBase, {}, {NotBad}}});
		const std::vector<FStoreConstraint> CheckSecond = Store->EnsureConstraints("rule_order_line", {{CheckBase, {}, {NotBad}}});
		CHECK_EQ(CheckFirst[0].Name, CheckBase);
		CHECK(CheckSecond[0].Name != CheckBase && CheckSecond[0].Name.starts_with(CheckBase + "_"));
		for (const char* Table : {"rule_order", "rule_order_line"})
		{
			Store->Begin();
			CHECK_ERROR("A value is not one that is allowed here", Store->Insert(Table, {{"code", FVal::OfStr("bad")}}));
			Store->Rollback();
		}
		if (OnPostgres())
		{
			CHECK_EQ(StoredRules(Where, "rule_order"), (FStrings{CheckBase}));
			CHECK_EQ(StoredRules(Where, "rule_order_line"), (FStrings{CheckSecond[0].Name}));
		}
		// The tagged name stays once the other table's rule (and with it the clash) is gone.
		Store->EnsureConstraints("rule_order", {});
		CHECK_EQ(Store->EnsureConstraints("rule_order_line", {{CheckBase, {}, {NotBad}}})[0].Name, CheckSecond[0].Name);
		if (OnPostgres())
		{
			CHECK_EQ(StoredRules(Where, "rule_order_line"), (FStrings{CheckSecond[0].Name}));
		}
	});

	Run("storage: a rule and an index of another table get apart names when their Odoo names meet", [&]
	{
		if (!OnPostgres())
		{
			return Skip("only PostgreSQL keeps the names of indexes");
		}
		const std::string Base = "mix_order_line_code_idx";
		{ // A check rule holds the name a later index on another table would take.
			const std::string Where = Storage("mixrule");
			const std::unique_ptr<IStore> Store = MakeStore(Where);
			for (const char* Table : {"mix_order", "mix_order_line"})
			{
				Store->EnsureTable(Table, {{"code", ST_F_CHAR, false, -1, {}}, {"line_code", ST_F_CHAR, false, -1, {}}});
			}
			FStoreTerm NotBad;
			NotBad.Column = "code";
			NotBad.OperatorCode = ST_NE;
			NotBad.Value = FVal::OfStr("bad");
			Store->EnsureConstraints("mix_order", {{Base, {}, {NotBad}}});
			Store->EnsureIndex("mix_order_line", "code", false);
			const FStrings Indexes = StoredIndexNames(Where, "mix_order_line", "code");
			CHECK(Indexes.size() == 1 && Indexes[0] != Base && Indexes[0].starts_with(Base + "_"));
			CHECK_EQ(StoredRules(Where, "mix_order"), (FStrings{Base}));
		}
		{ // An index holds the name a later rule on another table would take.
			const std::string Where = Storage("mixindex");
			const std::unique_ptr<IStore> Store = MakeStore(Where);
			for (const char* Table : {"mix_order", "mix_order_line"})
			{
				Store->EnsureTable(Table, {{"code", ST_F_CHAR, false, -1, {}}, {"line_code", ST_F_CHAR, false, -1, {}}});
			}
			Store->EnsureIndex("mix_order", "line_code", false);
			const std::vector<FStoreConstraint> Rule = Store->EnsureConstraints("mix_order_line", {{Base, {"code"}, {}}});
			CHECK(Rule[0].Name != Base && Rule[0].Name.starts_with(Base + "_"));
			CHECK_EQ(StoredRules(Where, "mix_order_line"), (FStrings{Rule[0].Name}));
			CHECK_EQ(StoredIndexNames(Where, "mix_order", "line_code"), (FStrings{Base}));
		}
		{ // An index keeps the tagged name once the table that held the Odoo name is gone.
			const std::string Where = Storage("mixagain");
			const std::unique_ptr<IStore> Store = MakeStore(Where);
			for (const char* Table : {"mix_order", "mix_order_line"})
			{
				Store->EnsureTable(Table, {{"code", ST_F_CHAR, false, -1, {}}, {"line_code", ST_F_CHAR, false, -1, {}}});
			}
			Store->EnsureIndex("mix_order", "line_code", false);
			Store->EnsureIndex("mix_order_line", "code", false);
			const FStrings Before = StoredIndexNames(Where, "mix_order_line", "code");
			CHECK(Before.size() == 1 && Before[0] != Base && Before[0].starts_with(Base + "_"));
			Store->DeleteStored(FStoredParts{{"mix_order"}, {}});
			Store->EnsureIndex("mix_order_line", "code", false);
			CHECK_EQ(StoredIndexNames(Where, "mix_order_line", "code"), Before);
		}
	});

	Run("storage: in memory, who has let go of a row and is back for one of those who waited for it waits in turn, and is not refused", []
	{
		const std::unique_ptr<IStore> First = MakeMemoryStore(), Second = MakeMemoryStore(); // only who is meant: no row of theirs is touched
		FMemoryRowLocks Locks;
		std::mutex StoreMutex;
		bool bSecondHasOne = false;
		std::unique_lock<std::mutex> Lock(StoreMutex);
		Locks.Take(Lock, "row", 1, First.get());
		std::thread Other([&]
		{
			std::unique_lock<std::mutex> Own(StoreMutex);
			Locks.Take(Own, "row", 2, Second.get());
			bSecondHasOne = true;
			Locks.Take(Own, "row", 1, Second.get()); // the lock is let go of only once it waits here
			Locks.LetGo(Second.get());
		});
		while (!bSecondHasOne)
		{
			Lock.unlock();
			std::this_thread::yield();
			Lock.lock();
		}
		std::string Refused;
		Locks.LetGo(First.get());
		try
		{ // the other thread has had no moment to wake
			Locks.Take(Lock, "row", 2, First.get());
		}
		catch (const FError& Problem)
		{
			Refused = Problem.what();
		}
		Lock.unlock();
		Other.join();
		CHECK_EQ(Refused, std::string());
	});
});
