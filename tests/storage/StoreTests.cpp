// The storage by itself, below models and rights: rows that wait to be sent together, and links, rules
// and ids around them. Each test asks the same of both storages.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "basics/Asker.h"
#include "basics/HeldMemory.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include "storage/ClassesAlone.h"
#include "storage/DatabaseNames.h"
#include "storage/MemoryTransaction.h"
#include "storage/PostgresSql.h"
#include "storage/Store.h"
#include "worlds/HeardLog.h"
#include "worlds/ServersWorld.h"
#include "worlds/SmallMemory.h"

#include <algorithm>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <functional>
#include <libpq-fe.h>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <postgres_ext.h>
#include <set>
#include <stdlib.h>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "storage/PostgresColumnTypes.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresValues.h"
#include "storage/PostgresWire.h"

using namespace Strata;
using namespace Strata::Core;

namespace
{
	// An answer of PostgreSQL with one value of that type and those bytes, in binary form or written out (`Format` 0).
	Core::FQueryResult AnswerOf(Oid Type, std::string Bytes, int Format = 1)
	{
		PGresAttDesc Column{};
		std::string Name = "value";
		Column.name = Name.data();
		Column.typid = Type;
		Column.format = Format;
		Column.typlen = -1;
		Column.atttypmod = -1;
		Core::FQueryResult Answer(PQmakeEmptyPGresult(nullptr, PGRES_TUPLES_OK));
		PQsetResultAttrs(Answer.get(), 1, &Column);
		PQsetvalue(Answer.get(), 0, 0, Bytes.data(), NumberAs<int>(Bytes.size()));
		return Answer;
	}

	// A storage of its own with two tables alike, "left_row" and "right_row": a name, and a link to the other.
	struct FStoreWorld
	{
		std::string Where = Storage("My Store"); // a schema may be called anything: capitals and spaces are kept
		std::unique_ptr<IStore> Store = MakeStore(Where);
		static constexpr const char* Left = "left_row";
		static constexpr const char* Right = "right_row";
		IStore::FInsertHint Sure{}; // nothing can refuse the row: it may wait

		FStoreWorld() noexcept(false)
		{
			for (const char* Table : {Left, Right})
			{
				Store->EnsureTable(Table, {{.Name = "name", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "other_id", .Type = ST_F_MANY2ONE, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "size", .Type = ST_F_INT, .bRequired = false, .Digits = -1, .Formerly = {}}});
			}
			Store->EnsureReference(Left, "other_id", Right, ST_OD_RESTRICT);
			Store->EnsureReference(Right, "other_id", Left, ST_OD_RESTRICT);
			Sure.bCertain = true;
		}
		FStoreWorld(const FStoreWorld&) = delete;
		FStoreWorld& operator=(const FStoreWorld&) = delete;
		FStoreWorld(FStoreWorld&&) = delete;
		FStoreWorld& operator=(FStoreWorld&&) = delete;
		~FStoreWorld() = default;
		static FRow Row(const std::string& Name, st_id Other = 0)
		{
			return {{"name", FVal::OfStr(Name)}, {"other_id", Link(Other)}};
		}
		static FVal Link(st_id Id) noexcept
		{
			FVal Out;
			if (Id != 0)
			{
				Out = FVal::OfInt(Id);
				Out.Type = ST_REF;
			}
			return Out;
		}
		st_id Add(const char* Table, const std::string& Name, st_id Other = 0) const
		{
			IStore::FInsertHint Hint = Sure;
			if (Other != 0)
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
				Out.push_back(Line.at(0).StringValue + (Line.at(1).IsNull() ? "" : ">" + std::to_string(Line.at(1).IntValue)));
			}
			return Out;
		}
		FStrings Rows(const char* Table) const
		{
			return Rows(*Store, Table);
		}
	};
	// The fields of a build of an app that hold text, each with the names it had before.
	using FBuildColumns = std::vector<std::pair<const char*, std::vector<std::string>>>;
	// A table of one row on which builds of an app follow each other, as FDatabase and SyncApps take the steps.
	struct FRenames
	{
		static constexpr const char* Table = "renamed";
		std::string Where;
		std::unique_ptr<IStore> Store;
		st_id Row = 0;

		explicit FRenames(std::string InWhere = Storage("renames")) noexcept(false)
			: Where(std::move(InWhere)), Store(MakeStore(Where))
		{
			Store->EnsureTable(Table, {Named("size", ST_F_INT)});
			Row = Add({{"size", FVal::OfInt(1)}});
		}
		FRenames(const FRenames&) = delete;
		FRenames& operator=(const FRenames&) = delete;
		FRenames(FRenames&&) = delete;
		FRenames& operator=(FRenames&&) = delete;
		~FRenames() = default;
		static FColumnSpec Named(const char* Name, uint32_t Type, std::vector<std::string> Formerly = {})
		{
			return FColumnSpec{.Name = Name, .Type = Type, .bRequired = false, .Digits = -1, .Formerly = std::move(Formerly)};
		}
		[[nodiscard]] st_id Add(const FRow& Values) const
		{
			return Store->Insert(Table, Values, {});
		}
		void Write(const char* Column, const FVal& Value) const
		{
			Store->Update(Table, {Row}, {{Column, Value}});
		}
		void Write(const char* Column, const char* Text) const
		{
			Write(Column, FVal::OfStr(Text));
		}
		std::string Read(const char* Column) const
		{
			return Store->Read(Table, {Row}, {Column}).at(0).at(0).Text();
		}
		bool HoldsNothing(const char* Column) const
		{
			return Store->Read(Table, {Row}, {Column}).at(0).at(0).IsNull();
		}
		// The steps of a change to a build: the columns are made and copied, ...
		std::vector<FMovedColumn> Copy(const FBuildColumns& Build) const
		{
			std::vector<FColumnSpec> Columns = {Named("size", ST_F_INT)};
			for (const auto& [Name, Formerly] : Build)
			{
				Columns.push_back(Named(Name, ST_F_CHAR, Formerly));
			}
			return Store->EnsureTable(Table, Columns);
		}
		// ... the change is made lasting, ...
		void Note(const std::vector<FMovedColumn>& Moves) const
		{
			Store->Begin();
			Store->NoteMovesDone(Moves);
			Store->Commit();
		}
		// ... and what is out of use is taken away: what was copied from, or, of a change that failed, what was copied to.
		void TakeAway(const std::vector<FMovedColumn>& Moves, bool bFailed = false) const
		{
			FStoredParts Parts;
			for (const FMovedColumn& One : Moves)
			{
				Parts.Columns.emplace_back(One.Table, bFailed ? One.To : One.From);
			}
			Store->Begin();
			Store->DeleteStored(Parts);
			Store->Commit();
		}
		void Lasting(const FBuildColumns& Build) const
		{
			const std::vector<FMovedColumn> Moves = Copy(Build);
			Note(Moves);
			TakeAway(Moves);
		}
	};

	void WaitingRowAndColumnTests()
	{
		Run("storage: the database's clock says the time in microseconds since 1970, and goes on", [&]
		{
			FStoreWorld const World;
			const int64_t Mine = FDatetimeValue::Now().Micros;
			const int64_t Its = World.Store->ClockMicros();
			CHECK(std::abs(static_cast<double>(Its) - static_cast<double>(Mine)) < 5e6); // the same machine: the same time, give or take
			CHECK(World.Store->ClockMicros() >= Its);
		});
		Run("storage: the run of the database is the same however often it is asked, and as other connections see it", [&]
		{
			FStoreWorld const World;
			const std::string Run = World.Store->RunningSince();
			CHECK(!Run.empty() && !Strata::HasPart(Run, ' ') && World.Store->RunningSince() == Run); // it is kept in a line of words
			CHECK_EQ(MakeStore(Storage("Another"))->RunningSince(), Run);
		});
		Run("storage: rows that wait go out in an order that keeps every link, each to its own table", [&]
		{
			FStoreWorld const World;
			World.Store->Begin();
			World.Store->BeginBatch();
			const st_id A = World.Add(FStoreWorld::Left, "a");
			const st_id B = World.Add(FStoreWorld::Right, "b");
			const st_id C = World.Add(FStoreWorld::Left, "c", B); // links to what came after the first of its table
			const st_id D = World.Add(FStoreWorld::Right, "d", C);
			// Of the same table and other columns; and one that says nothing at all.
			const st_id E = World.Store->Insert(FStoreWorld::Left, {{"size", FVal::OfInt(7)}}, World.Sure);
			const st_id F = World.Store->Insert(FStoreWorld::Left, {}, World.Sure);
			World.Store->EndBatch(true);
			World.Store->Commit();
			World.Store->Begin();
			CHECK_EQ(World.Rows(World.Left), (FStrings{"a", "c>" + std::to_string(B), "", ""}));
			CHECK_EQ(World.Rows(World.Right), (FStrings{"b", "d>" + std::to_string(C)}));
			CHECK(A < C && C < E && E < F && B < D);
			CHECK_EQ(World.Store->Read(World.Left, {E}, {"size"}).at(0).at(0).IntValue, 7);
			World.Store->Commit();
		});

		Run("storage: a read leaves out the records whose long texts are over a size, and says which and how long they are", [&]
		{
			const FStoreWorld World;
			const char* Table = "long_row";
			World.Store->EnsureTable(Table, {{.Name = "name", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "note", .Type = ST_F_TEXT, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "more", .Type = ST_F_JSON, .bRequired = false, .Digits = -1, .Formerly = {}}});
			std::vector<st_id> Ids;
			const auto Add = [&](const std::string& Name, const FVal& Note, const FVal& More)
			{ Ids.push_back(World.Store->Insert(Table, {{"name", FVal::OfStr(Name)}, {"note", Note}, {"more", More}}, World.Sure)); };
			Add("ten", FVal::OfStr(std::string(10, 'x')), FVal());
			Add("eleven", FVal::OfStr(std::string(11, 'x')), FVal());
			Add("none", FVal(), FVal());
			Add("letters of two bytes", FVal::OfStr("\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"), FVal());
			Add("together", FVal::OfStr(std::string(6, 'x')), FVal::OfStr("[1,2,3,4]"));
			Add("a long name", FVal::OfStr("x"), FVal());
			const std::vector<st_id> Asked = {Ids.at(3), Ids.at(0), Ids.at(5) + 1000, Ids.at(1), Ids.at(2), Ids.at(5), Ids.at(4)};
			IStore::FLongTexts Long;
			Long.Columns = {{"note", ST_F_TEXT}, {"more", ST_F_JSON}};
			Long.Longest = 10;
			const std::vector<std::vector<FVal>> Got = World.Store->Read(Table, Asked, {"note", "name"}, &Long);
			CHECK_EQ(Got.size(), Asked.size());
			FStrings Names;
			for (const std::vector<FVal>& Row : Got)
			{
				Names.push_back(Row.empty() ? "-" : Row.at(1).StringValue);
			}
			CHECK_EQ(Names, FStrings({"-", "ten", "-", "-", "none", "a long name", "-"}));
			CHECK(Got.at(1).size() == 2 && Got.at(1).at(0).StringValue == std::string(10, 'x') && Got.at(4).at(0).IsNull());
			CHECK_EQ(Long.Left.size(), size_t{3});
			CHECK(Long.Left.at(0) == std::pair(size_t{0}, uint64_t{12}) && Long.Left.at(1) == std::pair(size_t{3}, uint64_t{11}));
			CHECK(Long.Left.at(2).first == 6 && Long.Left.at(2).second >= 15); // PostgreSQL writes JSON with spaces
		});

		Run("storage: an answer larger than the work may hold is refused while it comes, and the transaction goes on", [&]
		{
			if (!IsMemoryCounted())
			{
				return;
			}
			const FStoreWorld World;
			constexpr size_t Rows = 40;
			std::vector<st_id> Made;
			Made.reserve(Rows);
			for (size_t Row = 0; Row < Rows; ++Row)
			{
				Made.push_back(World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row(std::string(Megabyte, 'x')), World.Sure));
			}
			const auto ReadAll = [&]
			{
				std::vector<st_id> Ids;
				std::vector<std::vector<FVal>> Lines;
				World.Store->SearchRead(FStoreWorld::Left, {}, {}, {"name", "size"}, Ids, Lines);
				CHECK_EQ(Ids, Made);
				return Lines.size();
			};
			CHECK_EQ(ReadAll(), Rows);
			CHECK_EQ(World.Store->Read(World.Left, Made, {"name"}, nullptr).at(Rows - 1).at(0).StringValue.size(), Megabyte);
			const FSmallMemory Small(Megabyte);
			const FHeldMemory Work;
			CHECK_ERROR(TooMuchHeld, SayingRefusals(ReadAll));
			CHECK_ERROR(TooMuchHeld, SayingRefusals([&]
			{ return World.Store->Read(World.Left, Made, {"name"}, nullptr).size(); }));
			CHECK_EQ(World.Store->Count(World.Left, {}, 0), static_cast<int64_t>(Rows));
			CHECK(FHeldMemory::OfWork() < static_cast<int64_t>(Megabyte)); // what had come is let go of
		});

		Run("storage: a statement the database does not take is not kept as one it knows, and the next goes under its name", [&]
		{
			if (!OnPostgres())
			{
				Skip("only PostgreSQL keeps statements");
				return;
			}
			FPostgresConnection Connection(Program().Postgres);
			const auto Ask = [&](FSqlView Text)
			{
				return std::string(PQgetvalue(Connection.RunPrepared(Text, FParams(), "asking").get(), 0, 0));
			};
			for (int Again = 0; Again < 2; ++Again)
			{
				CHECK_ERROR("could not carry out asking", Ask("SELECT nothing_so_called"));
				CHECK_EQ(Ask("SELECT 'one'"), "one");
				CHECK_EQ(Ask("SELECT 'two'"), "two");
			}
			FPreparedStatements Kept;
			const std::string Long(FPreparedStatements::MostText, 'x');
			const std::string Name = Kept.Add(Long);
			CHECK(Kept.IsFull() && Kept.Find(Long));
			Kept.Forget(Long);
			CHECK(!Kept.IsFull() && !Kept.Find(Long)); // nor does its length count any longer
			CHECK_EQ(Kept.Add("SELECT 1"), Name);
		});

		Run("storage: a row that waits is changed where it waits, with those that are stored already beside it", [&]
		{
			FStoreWorld World;
			World.Store->Begin();
			const st_id Stored = World.Add(FStoreWorld::Left, "stored");
			World.Store->Commit();
			World.Store->Begin();
			const auto Set = [&](const char* Table, const std::vector<std::string>& Columns, const std::vector<st_id>& Ids, const std::vector<std::vector<FVal>>& Rows)
			{ World.Store->UpdateRows(Table, Columns, Ids, Rows); };
			const st_id Waits = World.Add(FStoreWorld::Left, "waits");
			const st_id Later = World.Add(FStoreWorld::Right, "later");
			Set(FStoreWorld::Left, {"name"}, {Stored, Waits}, {{FVal::OfStr("stored, changed")}, {FVal::OfStr("waits, changed")}});
			Set(FStoreWorld::Left, {"name"}, {Stored}, {{FVal::OfStr("stored, twice")}});                        // others of its table still wait
			Set(FStoreWorld::Left, {"other_id", "size"}, {Waits}, {{FStoreWorld::Link(Later), FVal::OfInt(3)}}); // linked to a row that goes out after it
			Set(FStoreWorld::Right, {"other_id"}, {Later}, {{FStoreWorld::Link(Waits)}});
			CHECK_EQ(World.Rows(World.Left), (FStrings{"stored, twice", "waits, changed>" + std::to_string(Later)}));
			CHECK_EQ(World.Rows(World.Right), (FStrings{"later>" + std::to_string(Waits)}));

			// What was sent is changed in the database, while rows of another table wait in the same place.
			World.Add(FStoreWorld::Right, "waits now");
			Set(FStoreWorld::Left, {"name"}, {Waits}, {{FVal::OfStr("sent")}});
			World.Store->Commit();
			World.Store->Begin();
			CHECK_EQ(World.Rows(World.Left), (FStrings{"stored, twice", "sent>" + std::to_string(Later)}));
			CHECK_EQ(World.Rows(World.Right), (FStrings{"later>" + std::to_string(Waits), "waits now"}));
			World.Store->Commit();
		});

		Run("storage: a row that waits is linked to one that goes out after it, to one before it and to one that is stored already", [&]
		{
			FStoreWorld const World;
			World.Store->Begin();
			const st_id First = World.Add(FStoreWorld::Left, "first");
			const st_id Second = World.Add(FStoreWorld::Right, "second");
			World.Store->UpdateRows(FStoreWorld::Left, {"other_id"}, {First}, {{FStoreWorld::Link(Second)}});
			const st_id Third = World.Add(FStoreWorld::Left, "third");
			const st_id Fourth = World.Add(FStoreWorld::Right, "fourth");
			const st_id Fifth = World.Add(FStoreWorld::Left, "fifth");
			World.Store->UpdateRows(FStoreWorld::Right, {"other_id"}, {Fourth}, {{FStoreWorld::Link(Third)}});
			World.Store->UpdateRows(FStoreWorld::Left, {"other_id"}, {Fifth}, {{FStoreWorld::Link(Second)}});
			World.Store->Commit();
			World.Store->Begin();
			CHECK_EQ(World.Rows(World.Left), (FStrings{"first>" + std::to_string(Second), "third", "fifth>" + std::to_string(Second)}));
			CHECK_EQ(World.Rows(World.Right), (FStrings{"second", "fourth>" + std::to_string(Third)}));
			World.Store->Commit();
		});

		Run("storage: the counters of a column that goes go with it, no others, and stay when that is taken back", [&]
		{
			FStoreWorld World;
			const std::string Going = CounterNameStart(FStoreWorld::Left, "size");
			const FCounter One{.Table = FStoreWorld::Left, .Column = "size", .Id = 1};
			const FCounter Two{.Table = FStoreWorld::Left, .Column = "size", .Id = 2};
			const FCounter Other{.Table = FStoreWorld::Left, .Column = "name", .Id = 1};
			const auto Taken = [&]
			{
				World.Store->Begin();
				const std::vector<int64_t> Out{World.Store->CounterTaken(One), World.Store->CounterTaken(Two), World.Store->CounterTaken(Other)};
				World.Store->Commit();
				return Out;
			};
			World.Store->Begin();
			for (const FCounter& Of : {One, One, Two, Other})
			{
				World.Store->TakeFromCounter(Of);
			}
			World.Store->Commit();
			CHECK(Taken() == (std::vector<int64_t>{2, 1, 1}));
			World.Store->Begin();
			World.Store->DeleteStored(FStoredParts{.Tables = {}, .Columns = {}, .Counters = {Going}});
			World.Store->Rollback();
			CHECK(Taken() == (std::vector<int64_t>{2, 1, 1}));
			World.Store->Begin();
			World.Store->DeleteStored(FStoredParts{.Tables = {}, .Columns = {}, .Counters = {Going}});
			World.Store->Commit();
			CHECK(Taken() == (std::vector<int64_t>{0, 0, 1}));
		});

		Run("storage: a column takes the values of the one it was called before, the latest name first", [&]
		{
			FStoreWorld World;
			World.Store->Begin();
			const st_id A = World.Store->Insert(FStoreWorld::Left, {{"name", FVal::OfStr("late")}, {"size", FVal::OfInt(4)}}, {});
			World.Store->Commit();
			const auto Named = [](const char* Name, uint32_t Type, std::vector<std::string> Formerly)
			{ return FColumnSpec{.Name = Name, .Type = Type, .bRequired = false, .Digits = -1, .Formerly = std::move(Formerly)}; };
			World.Store->EnsureTable(FStoreWorld::Left, {Named("older", ST_F_CHAR, {})});
			World.Store->Begin();
			World.Store->Update(FStoreWorld::Left, {A}, {{"older", FVal::OfStr("early")}});
			World.Store->Commit();
			const std::vector<FMovedColumn> Moved = World.Store->EnsureTable(FStoreWorld::Left, {Named("title", ST_F_CHAR, {"name", "older"}), Named("other", ST_F_CHAR, {"never"})});
			CHECK(Moved.size() == 1 && Moved.at(0).From == "name" && Moved.at(0).To == "title" && Moved.at(0).Table == World.Left);
			World.Store->Begin();
			CHECK_EQ(World.Store->Read(World.Left, {A}, {"title"}).at(0).at(0).StringValue, std::string("late"));
			World.Store->Commit();
			// Both columns still there: the old one is copied again while the change that copied it was not made lasting, and
			// left alone once it was (F4), whatever was written to the new one since.
			const auto TitleAfterStart = [&](const char* Written, bool bNoted, bool bKept)
			{
				World.Store->Begin();
				World.Store->Update(FStoreWorld::Left, {A}, {{"title", FVal::OfStr(Written)}});
				World.Store->NoteMovesDone(Moved);
				bKept ? World.Store->Commit() : World.Store->Rollback();
				if (!bKept)
				{ // what was written goes with the note
					World.Store->Begin();
					World.Store->Update(FStoreWorld::Left, {A}, {{"title", FVal::OfStr(Written)}});
					World.Store->Commit();
				}
				const std::vector<FMovedColumn> Again = World.Store->EnsureTable(FStoreWorld::Left, {Named("title", ST_F_CHAR, {"name", "older"})});
				CHECK(Again.size() == 1 && Again.at(0).From == "name" && Again.at(0).bOnlyOldLeft == bNoted);
				World.Store->Begin();
				const std::string Title = World.Store->Read(FStoreWorld::Left, {A}, {"title"}).at(0).at(0).StringValue;
				World.Store->Commit();
				return Title;
			};
			CHECK_EQ(TitleAfterStart("newer", false, false), std::string("late"));
			CHECK_EQ(TitleAfterStart("newest", true, true), std::string("newest"));
			World.Store->Begin();
			World.Store->DeleteStored(FStoredParts{.Tables = {}, .Columns = {{FStoreWorld::Left, "name"}}});
			World.Store->Commit();
			World.Store->Begin();
			// What an even older name held is out of date once a later one was taken over: it is neither copied nor taken away.
			CHECK(World.Store->EnsureTable(World.Left, {Named("title", ST_F_CHAR, {"name", "older"})}).empty());
			CHECK_EQ(World.Store->Read(World.Left, {A}, {"title"}).at(0).at(0).StringValue, std::string("newest"));
			CHECK_EQ(World.Store->Read(World.Left, {A}, {"older"}).at(0).at(0).StringValue, std::string("early"));
			// A note goes with a column of its own table, old or new, and with no other.
			const st_id B = World.Add(FStoreWorld::Right, "b");
			World.Store->EnsureTable(FStoreWorld::Right, {Named("older", ST_F_CHAR, {}), Named("title", ST_F_CHAR, {})});
			World.Store->Begin();
			World.Store->Update(FStoreWorld::Right, {B}, {{"older", FVal::OfStr("kept")}, {"title", FVal::OfStr("newer")}});
			World.Store->NoteMovesDone({{.Table = FStoreWorld::Right, .From = "older", .To = "title"}});
			World.Store->DeleteStored(FStoredParts{.Tables = {}, .Columns = {{FStoreWorld::Left, "older"}}});
			World.Store->Commit();
			const auto RightTitle = [&](bool bNoted)
			{
				const std::vector<FMovedColumn> Moves = World.Store->EnsureTable(FStoreWorld::Right, {Named("title", ST_F_CHAR, {"older"})});
				CHECK(Moves.size() == 1 && Moves.at(0).bOnlyOldLeft == bNoted);
				World.Store->Begin();
				const std::string Title = World.Store->Read(FStoreWorld::Right, {B}, {"title"}).at(0).at(0).StringValue;
				World.Store->Commit();
				return Title;
			};
			CHECK_EQ(RightTitle(true), std::string("newer"));
			World.Store->Begin();
			World.Store->DeleteStored(FStoredParts{.Tables = {}, .Columns = {{FStoreWorld::Right, "title"}}}); // the new one goes: the old one is copied once more
			World.Store->Commit();
			CHECK_EQ(RightTitle(false), std::string("kept"));
			if (OnPostgres())
			{
				CHECK_ERROR("a renamed field keeps its type", World.Store->EnsureTable(World.Left, {Named("length", ST_F_CHAR, {"size"})}));
			}
		});

		Run("storage: a table goes together with the column of one that stays that refers to it, or both stay", [&]
		{
			FStoreWorld const World;
			const st_id Goes = World.Add(FStoreWorld::Right, "goes");
			const st_id Stays = World.Add(FStoreWorld::Left, "stays", Goes);
			CHECK_EQ(World.Rows(FStoreWorld::Right), (FStrings{"goes"})); // reading sends what waited, before the transaction that is taken back
			const FStoredParts OfTheApp{.Tables = {FStoreWorld::Right}, .Columns = {{FStoreWorld::Left, "other_id"}}};
			World.Store->Begin();
			World.Store->DeleteStored(OfTheApp);
			World.Store->Rollback();
			CHECK_EQ(World.Rows(FStoreWorld::Left), (FStrings{"stays>" + std::to_string(Goes)}));
			CHECK_EQ(World.Rows(FStoreWorld::Right), (FStrings{"goes"}));
			World.Store->Begin();
			World.Store->DeleteStored(OfTheApp);
			World.Store->Commit();
			CHECK_EQ(World.Store->Read(FStoreWorld::Left, {Stays}, {"name"}).at(0).at(0).StringValue, std::string("stays"));
			World.Store->EnsureTable(FStoreWorld::Right, {FRenames::Named("name", ST_F_CHAR), FRenames::Named("other_id", ST_F_MANY2ONE)});
			CHECK(World.Rows(FStoreWorld::Right).empty()); // an app that comes back begins anew
		});

		Run("storage: a build taken back and forward again finds in its columns what the other wrote to the renamed ones", [&]
		{
			FRenames const World;
			const FBuildColumns First = {{"word", {}}};
			const FBuildColumns Second = {{"saying", {"word"}}};
			World.Lasting(First);
			World.Write("word", "one");
			World.Lasting(Second);
			CHECK_EQ(World.Read("saying"), "one");
			World.Write("saying", "two");
			World.Lasting(First);
			CHECK_EQ(World.Read("word"), "two");
			World.Write("word", "three");
			// A start of the later build that fails, and one that is cut off: the earlier goes on writing, and the next start
			// takes what is newest.
			World.TakeAway(World.Copy(Second), true);
			World.Write("word", "between");
			CHECK_EQ(World.Copy(Second).size(), size_t{1});
			CHECK_EQ(World.Read("saying"), "between");
			World.Write("word", "four");
			World.Copy(Second);
			CHECK_EQ(World.Read("saying"), "four");
			World.Lasting(Second);
			CHECK_EQ(World.Read("saying"), "four");
			CHECK(World.Copy(Second).empty()); // nothing is left to do
			// The same the other way round, and cut off just before the column that is out of use is taken away.
			World.Copy(First);
			World.Write("saying", "five");
			World.Note(World.Copy(First));
			World.Write("word", "six");
			const std::vector<FMovedColumn> Left = World.Copy(First);
			CHECK(Left.size() == 1 && Left.at(0).From == "saying" && Left.at(0).bOnlyOldLeft);
			CHECK_EQ(World.Read("word"), "six");
			World.TakeAway(Left);
			World.Lasting(Second);
			CHECK_EQ(World.Read("saying"), "six");
			World.Note(World.Copy(First)); // and taken forward at once: "saying" is out of date there
			World.Write("word", "seven");
			World.Lasting(Second);
			CHECK_EQ(World.Read("saying"), "seven");
		});

		Run("storage: a build of several names ago finds its values, and a field that takes a name anew does not", [&]
		{
			FRenames const World;
			const FBuildColumns First = {{"term", {}}};
			const FBuildColumns Second = {{"word", {}}};
			const FBuildColumns Third = {{"saying", {"word", "term"}}};
			World.Lasting(First);
			World.Write("term", "one");
			World.Lasting(Third);
			World.Write("saying", "two");
			World.Lasting(Second); // which does not say what it was called before: the third did
			CHECK_EQ(World.Read("word"), "two");
			World.Write("word", "three");
			World.Lasting(First); // the values moved twice since
			CHECK_EQ(World.Read("term"), "three");
			World.Lasting({{"word", {"term"}}});
			World.Lasting(Third);
			CHECK_EQ(World.Read("saying"), "three");
			World.Lasting({{"saying", {}}, {"word", {}}}); // two fields, one with a name the other had once
			CHECK_EQ(World.Read("saying"), "three");
			CHECK(World.HoldsNothing("word"));
			// A build between two that names neither: both say what the field was called at first.
			const FRenames Between(Storage("between"));
			Between.Lasting(First);
			Between.Write("term", "one");
			Between.Lasting({{"saying", {"term"}}});
			Between.Write("saying", "two");
			Between.Lasting({{"word", {"term"}}});
			CHECK_EQ(Between.Read("word"), "two");
		});

		Run("storage: a build taken back finds the values of a field made under its later name, and none of a table that went", [&]
		{
			FRenames World;
			World.Lasting({{"saying", {"word"}}}); // a new database
			World.Write("saying", "one");
			World.Lasting({{"word", {}}});
			CHECK_EQ(World.Read("word"), "one");
			World.Lasting({{"saying", {"word"}}});
			World.Store->Begin();
			World.Store->DeleteStored(FStoredParts{.Tables = {FRenames::Table}, .Columns = {}, .Counters = {}}); // the app is uninstalled
			World.Store->Rollback();
			CHECK_EQ(World.Copy({{"word", {}}}).size(), size_t{1});
			World.Store->Begin();
			World.Store->DeleteStored(FStoredParts{.Tables = {FRenames::Table}, .Columns = {}, .Counters = {}});
			World.Store->Commit();
			World.Store->EnsureTable(FRenames::Table, {FRenames::Named("size", ST_F_INT), FRenames::Named("saying", ST_F_CHAR)});
			World.Row = World.Add({{"saying", FVal::OfStr("another's")}});
			CHECK(World.Copy({{"word", {}}}).empty());
		});

		Run("storage: the counters of a renamed column go on under its new name, for a server of the build before too, and back", [&]
		{
			FRenames World;
			const auto Take = [&](const char* Column, st_id Id = 1)
			{ return World.Store->TakeFromCounter({.Table = FRenames::Table, .Column = Column, .Id = Id}); };
			const auto Taken = [&](const char* Column, st_id Id = 1)
			{ return World.Store->CounterTaken({.Table = FRenames::Table, .Column = Column, .Id = Id}); };
			const auto Names = [&](const char* Column)
			{
				const std::vector<std::string> Out = World.Store->NamesOfColumn(FRenames::Table, Column);
				return std::set<std::string>(Out.begin(), Out.end());
			};
			const std::set<std::string> Both{"word", "saying"};
			World.Lasting({{"word", {}}});
			World.Write("word", "one"); // the memory of tests has a column once a row holds a value in it
			CHECK_EQ(Take("word"), 0);
			CHECK_EQ(Take("word"), 1);
			CHECK_EQ(Take("word", 2), 0);
			CHECK_EQ(Taken("saying"), 0); // nothing says yet that the two are one
			CHECK(Names("word") == std::set<std::string>{"word"} && Names("saying") == std::set<std::string>{"saying"});
			const std::vector<FMovedColumn> Moves = World.Copy({{"saying", {"word"}}});
			CHECK(Names("word") == Both && Names("saying") == Both);
			CHECK_EQ(Take("saying"), 2); // by a step of the upgrade, before the change is lasting
			World.Store->Begin();
			World.Store->NoteMovesDone(Moves);
			CHECK_EQ(Taken("saying"), 3);
			World.Store->Rollback();
			CHECK_EQ(Taken("word"), 3);
			CHECK_EQ(Take("word"), 3);
			World.Note(Moves);
			CHECK(Names("word") == Both && Names("saying") == Both && Names("size") == std::set<std::string>{"size"});
			CHECK_EQ(Take("saying"), 4);
			CHECK_EQ(Take("word"), 5); // a server of the build before
			CHECK_EQ(Take("word", 3), 0);
			CHECK_EQ(Take("saying", 3), 1);
			CHECK_EQ(Taken("word", 3), 2);
			CHECK_EQ(Taken("saying", 2), 1);
			World.Store->Begin();
			World.Store->ForgetCounter({.Table = FRenames::Table, .Column = "word", .Id = 2});
			World.Store->Commit();
			CHECK_EQ(Taken("saying", 2), 0);
			CHECK_EQ(Taken("saying", 3), 2);
			World.TakeAway(Moves);
			CHECK_EQ(Take("saying"), 6);
			World.Lasting({{"word", {}}}); // the build before is back
			CHECK_EQ(Take("word"), 7);
			CHECK_EQ(Taken("saying"), 8);
		});

		Run("storage: of two counters for one record of a renamed column the one that gave out more goes on", [&]
		{
			FRenames World;
			const auto TakeSome = [&](const char* Column, st_id Id, int HowMany)
			{
				for (int Times = 0; Times < HowMany; ++Times)
				{
					World.Store->TakeFromCounter({.Table = FRenames::Table, .Column = Column, .Id = Id});
				}
			};
			const auto Taken = [&](const char* Column)
			{
				std::vector<int64_t> Out;
				for (const st_id Id : {1, 2, 3, 12})
				{
					Out.push_back(World.Store->CounterTaken({.Table = FRenames::Table, .Column = Column, .Id = Id}));
				}
				return Out;
			};
			const std::vector<int64_t> Older{3, 1, 2, 1};
			const std::vector<int64_t> Newer{1, 3, 2, 0};
			const std::vector<int64_t> Most{3, 3, 2, 1};
			World.Lasting({{"word", {}}, {"saying", {}}});
			TakeSome("word", 1, 3);
			TakeSome("saying", 1, 1);
			TakeSome("word", 2, 1);
			TakeSome("saying", 2, 3);
			TakeSome("word", 3, 2);
			TakeSome("saying", 3, 2);
			TakeSome("word", 12, 1); // no other record's, though its number begins alike
			CHECK(Taken("word") == Older && Taken("saying") == Newer);
			const std::vector<FMovedColumn> Moves{{.Table = FRenames::Table, .From = "word", .To = "saying"}};
			World.Store->Begin();
			World.Store->NoteMovesDone(Moves);
			CHECK(Taken("saying") == Most);
			World.Store->Rollback();
			CHECK(Taken("word") == Older && Taken("saying") == Newer);
			World.Note(Moves);
			CHECK(Taken("word") == Most && Taken("saying") == Most);
			World.Note(Moves); // asked again as the old column goes
			CHECK(Taken("saying") == Most);
		});

		Run("storage: who keeps a name is told as far as the database lets this user know, and never as nobody", [&]
		{
			if (!OnPostgres())
			{
				Skip("only PostgreSQL has users who may not know of each other");
				return;
			}
			const std::string Where = Storage("holders");
			const std::string Schema = Where.substr(9, Where.find(']') - 9);
			const auto Mine = MakeStore(Where);
			const auto Beside = Mine->Connect();
			Mine->Begin();
			CHECK_EQ(Beside->KeyHolder("one name"), "");
			CHECK(Mine->TakeKeyIfFree("one name"));
			CHECK(Has(Beside->KeyHolder("one name"), "strata:" + Schema + " (process ") && Has(Beside->KeyHolder("one name"), ", connected since "));
			Mine->Rollback();
			FPostgresConnection Super(Program().Postgres);
			const std::string Plain = Schema.substr(0, 50) + "_other";
			const std::string Theirs = Schema.substr(0, 50) + "_plain";
			const FSql User = Super.QuotedName(Plain);
			const FSql Database = Super.QuotedName(PQgetvalue(Super.RunPrepared("SELECT current_database()", {}, "asking for the database").get(), 0, 0));
			Super.RunStatement("CREATE ROLE " + User + "; GRANT CREATE ON DATABASE " + Database + " TO " + User + "; CREATE SCHEMA " + Super.QuotedName(Theirs) + " AUTHORIZATION " + User, "making a user");
			{
				const auto Asks = MakeStore("postgres[" + Theirs + "]:" + Program().Postgres + " options='-c role=" + Plain + "'");
				Super.RunStatement("BEGIN", "beginning");
				FParams Key;
				Key.Add(FVal::OfStr(Theirs));
				Key.Add(FVal::OfStr("one name"));
				Super.RunPrepared("SELECT pg_advisory_xact_lock(hashtextextended(concat_ws(chr(31), $1::text, $2::text), 0))", Key, "keeping a name");
				const std::string Said = Asks->KeyHolder("one name");
				CHECK(Has(Said, " (process ") && Said.back() == ')' && !Has(Said, "since"));
				Super.RunStatement("ROLLBACK", "ending");
				CHECK_EQ(Asks->KeyHolder("one name"), "");
			}
			Super.RunStatement("DROP OWNED BY " + User + " CASCADE; DROP ROLE " + User, "removing a user");
		});

		Run("storage: where nothing says which of two columns is in use, no value is copied over", [&]
		{
			FRenames World;
			const FBuildColumns Both = {{"word", {}}, {"saying", {}}};
			const FBuildColumns Second = {{"saying", {"word"}}};
			World.Lasting(Both);
			World.Write("word", "one");
			World.Lasting(Second); // the new one is empty: the copy loses nothing
			CHECK_EQ(World.Read("saying"), "one");
			World.Lasting(Both); // as an earlier build made the old one again, from before the notes
			CHECK(World.HoldsNothing("word"));
			World.Write("word", FVal{}); // memory knows a column by the rows that have it
			const std::vector<FMovedColumn> Moves = World.Copy(Second);
			CHECK(Moves.size() == 1 && Moves.at(0).bOnlyOldLeft);
			CHECK_EQ(World.Read("saying"), "one");
			World.Note(Moves);
			World.TakeAway(Moves);
			World.Lasting(Both);
			World.Write("word", "two");
			CHECK_ERROR("the columns 'word' and 'saying' of the table 'renamed' both hold values the other does not", World.Copy(Second));
			CHECK_EQ(World.Read("word") + " " + World.Read("saying"), "two one");
			World.Write("saying", FVal{}); // as it says
			World.Lasting(Second);
			CHECK_EQ(World.Read("saying"), "two");
		});

		Run("storage: what another server writes to a renamed column until it goes is written to the new one as well", [&]
		{
			if (!OnPostgres())
			{
				Skip("several servers share a database only on PostgreSQL");
				return;
			}
			FRenames World;
			World.Lasting({{"word", {}}});
			World.Write("word", "one");
			const std::unique_ptr<IStore> Other = World.Store->Connect(); // a server that still runs the earlier build
			const std::vector<FMovedColumn> Moves = World.Copy({{"saying", {"word"}}});
			Other->Update(FRenames::Table, {World.Row}, {{"word", FVal::OfStr("two")}});
			CHECK_EQ(World.Read("saying"), "two");
			World.Write("saying", "worked out"); // by a step of the upgrade
			Other->Update(FRenames::Table, {World.Row}, {{"word", FVal::OfStr("two")}, {"size", FVal::OfInt(3)}});
			CHECK_EQ(World.Read("saying"), "worked out"); // the other changed nothing of it
			const st_id New = Other->Insert(FRenames::Table, {{"word", FVal::OfStr("new")}}, {});
			const st_id Whole = World.Add({{"word", FVal::OfStr("a")}, {"saying", FVal::OfStr("b")}});
			const st_id Bare = World.Add({{"saying", FVal::OfStr("c")}});
			const auto SayingOf = [&](st_id Id)
			{ return World.Store->Read(FRenames::Table, {Id}, {"saying"}).at(0).at(0).Text(); };
			CHECK_EQ(SayingOf(New) + " " + SayingOf(Whole) + " " + SayingOf(Bare), "new b c");
			World.Note(Moves);
			Other->Update(FRenames::Table, {World.Row}, {{"word", FVal::OfStr("late")}});
			CHECK_EQ(World.Read("saying"), "late");
			CHECK_EQ(StoredTriggers(World.Where, World.Table).size(), size_t{1});
			// Brought back from a backup it has the old column and no trigger: opened again, it has both, and the new column its values (774).
			const std::string Folder = World.Where.substr(World.Where.find('[') + 1, World.Where.find(']') - World.Where.find('[') - 1);
			FPostgresConnection(Program().Postgres, Folder, false).RunStatement("DROP TRIGGER strata_carry_word ON renamed", "bringing it back");
			CHECK_EQ(World.Copy({{"saying", {"word"}}}).size(), size_t{1});
			CHECK_EQ(World.Read("saying"), "late");
			Other->Update(FRenames::Table, {World.Row}, {{"word", FVal::OfStr("later")}});
			CHECK_EQ(World.Read("saying"), "later");
			World.TakeAway(Moves);
			CHECK(StoredTriggers(World.Where, World.Table).empty());
			CHECK_ERROR("updating records", Other->Update(World.Table, {World.Row}, {{"word", FVal::OfStr("lost")}})); // said, not lost without a word
			// Of a change that failed nothing is left: the column goes on by itself.
			World.TakeAway(World.Copy({{"word", {}}}), true);
			CHECK(StoredTriggers(World.Where, World.Table).empty());
			World.Write("saying", "on");
			CHECK_EQ(World.Read("saying"), "on");
		});

		Run("storage: no time limit of the database ends the change of a table, however long it takes", [&]
		{
			if (!OnPostgres())
			{
				Skip("the limits are PostgreSQL's");
				return;
			}
			const std::string Where = Storage("slowly");
			FRenames const World(Where + " options='-c statement_timeout=1000'");
			World.Lasting({{"word", {}}});
			World.Write("word", "one");
			FPostgresConnection Direct(Program().Postgres, Where.substr(Where.find('[') + 1, Where.find(']') - Where.find('[') - 1), false);
			Direct.RunStatement("CREATE FUNCTION take_time() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN PERFORM pg_sleep(2); RETURN NEW; END $$", "making it slow");
			Direct.RunStatement("CREATE TRIGGER slow BEFORE UPDATE ON renamed FOR EACH STATEMENT EXECUTE FUNCTION take_time()", "making it slow");
			World.Copy({{"saying", {"word"}}});
			CHECK_EQ(World.Read("saying"), "one");
		});
	}

	void AskerTests()
	{
		Run("storage: a statement nobody waits for any more is stopped, and nothing else is asked on its connection (1049)", []
		{
			if (!OnPostgres())
			{
				Skip("only PostgreSQL has a statement to stop");
				return;
			}
			constexpr const char* Doing = "taking long";
			int Looks = 0;
			FPostgresConnection Waited(Program().Postgres);
			{
				const FAskedFor Stays([&]() noexcept
				{
					++Looks;
					return false;
				});
				CHECK(FAskedFor::IsWatched());
				const FQueryResult Slow = Waited.RunPrepared("SELECT 7 FROM (SELECT pg_sleep(0.7)) AS slept", FParams{}, Doing);
				CHECK_EQ(std::string(PQgetvalue(Slow.get(), 0, 0)), "7");
				CHECK(Looks >= 1);
				CHECK_ERROR("A value is not of the right kind", Waited.RunPrepared("SELECT 1/0", FParams{}, Doing));
				int Rows = 0;
				Waited.RunInPieces("SELECT generate_series(1, 5000)", FParams{}, Doing, [&](const PGresult* Piece) noexcept
				{ Rows += PQntuples(Piece); });
				CHECK_EQ(Rows, 5000);
				const FAskedFor Nobody(nullptr); // a part of the work that is not to be broken off
				CHECK(!FAskedFor::IsWatched() && !FAskedFor::HasLeft());
			}
			CHECK(!FAskedFor::IsWatched() && Waited.IsIdle());

			const FAskedFor Leaves([]() noexcept
			{ return true; });
			CHECK_EQ(std::string(PQgetvalue(Waited.RunPrepared("SELECT 8", FParams{}, Doing).get(), 0, 0)), "8"); // over before anybody looks
			CHECK(Waited.IsIdle());
			CHECK_ERROR("This took too long and was stopped", Waited.RunPrepared("SELECT pg_sleep(3600)", FParams{}, Doing));
			CHECK(!Waited.IsIdle());
			FPostgresConnection Long(Program().Postgres);
			CHECK_ERROR("This took too long and was stopped", Long.RunInPieces("SELECT pg_sleep(3600)", FParams{}, Doing, [](const PGresult* /*unused*/) {}));
			CHECK(!Long.IsIdle());
		});
	}

	void TransactionAndSearchTests()
	{
		Run("storage: what waits goes with the transaction, the savepoint or the batch it was made in", [&]
		{
			FStoreWorld World;
			const FRelSpec Pairs{.Table = "left_right_rel", .HolderColumn = "left_id", .LinkedColumn = "right_id"};
			World.Store->EnsureRelation(Pairs);
			World.Store->Begin();
			World.Add(FStoreWorld::Left, "undone");
			World.Store->Rollback();
			World.Store->Begin();
			const st_id Kept = World.Add(FStoreWorld::Left, "kept");
			const st_id Other = World.Add(FStoreWorld::Right, "other");
			World.Store->Savepoint("here");
			World.Add(FStoreWorld::Left, "taken back");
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
				const st_id Dropped = World.Add(FStoreWorld::Left, "dropped");
				World.Store->RelAdd(Pairs, Kept, {Other});
				World.Store->EndBatch(false);
				World.Add(FStoreWorld::Right, "after");
				World.Store->UpdateRows(FStoreWorld::Left, {"name"}, {Dropped}, {{FVal::OfStr("not there")}});
				CHECK_EQ(World.Rows(World.Left), FStrings{"kept"});
				CHECK(World.Store->RelRead(Pairs, {Kept}).empty());
				World.Store->Release("nowhere"); // the database is told with the next statement
				CHECK_ERROR("setting a savepoint", World.Rows(World.Left));
				World.Store->Rollback();
				World.Store->Begin();
			}
			World.Store->Commit();
		});

		Run("storage: rows that wait are read and found where they wait, beside those that are stored, and are stored after all", [&]
		{
			const FStoreWorld World;
			const FStorePage ById;
			const auto IsOne = [](st_id Id)
			{ return std::vector<FStoreTerm>{{.Column = "id", .OperatorCode = ST_IN, .Ids = {Id}}}; };
			World.Store->Begin();
			const st_id Stored = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("stored"), {});
			World.Store->Commit();
			World.Store->Begin();
			World.Store->BeginBatch();
			const st_id Other = World.Add(FStoreWorld::Right, "other");
			const st_id Waits = World.Add(FStoreWorld::Left, "waits", Other);
			const st_id Nobody = Waits + 1000;
			std::vector<std::vector<FVal>> Read = World.Store->Read(FStoreWorld::Left, {Waits, Nobody, Stored, Waits}, {"other_id", "name"});
			CHECK_EQ(Read.size(), 4U);
			CHECK(Read.at(1).empty()); // not there
			CHECK_EQ(Read.at(0).at(0).IntValue, Other);
			CHECK_EQ(Read.at(0).at(1).StringValue, "waits");
			CHECK_EQ(Read.at(2).at(1).StringValue, "stored");
			CHECK_EQ(Read.at(3).at(1).StringValue, "waits");
			CHECK(World.Store->Read(FStoreWorld::Right, {Waits + Stored + Other}, {"name"}).at(0).empty());
			World.Store->UpdateRows(FStoreWorld::Left, {"name"}, {Waits}, {{FVal::OfStr("changed")}});
			CHECK_EQ(World.Store->Read(FStoreWorld::Left, {Waits}, {"name"}).at(0).at(0).StringValue, "changed");
			CHECK(!World.Store->Read(FStoreWorld::Left, {Waits}, {}).at(0).empty());
			CHECK_EQ(World.Store->Search(FStoreWorld::Left, IsOne(Waits), ById), std::vector<st_id>{Waits});
			CHECK_EQ(World.Store->Search(FStoreWorld::Left, IsOne(Stored), ById), std::vector<st_id>{Stored});
			CHECK(World.Store->Search(FStoreWorld::Left, IsOne(Nobody), ById).empty());
			// Conditions on more than the id are asked of the rows as they are.
			std::vector<FStoreTerm> Named = IsOne(Waits);
			Named.push_back({.Column = "name", .OperatorCode = ST_EQ, .Value = FVal::OfStr("waits")});
			CHECK(World.Store->Search(FStoreWorld::Left, Named, ById).empty());
			Named.back().Value = FVal::OfStr("changed");
			CHECK_EQ(World.Store->Search(FStoreWorld::Left, Named, ById), std::vector<st_id>{Waits});
			World.Store->EndBatch(true);
			World.Store->Commit();
			World.Store->Begin();
			CHECK_EQ(World.Rows(World.Left), (FStrings{"stored", "changed>" + std::to_string(Other)}));
			// A text longer than asked for is only told of, one that waits too.
			World.Store->BeginBatch();
			const st_id Long = World.Add(FStoreWorld::Left, "a long name");
			IStore::FLongTexts Longest{.Columns = {{"name", ST_F_CHAR}}, .Longest = 7};
			Read = World.Store->Read(FStoreWorld::Left, {Stored, Long}, {"name"}, &Longest);
			CHECK_EQ(Read.at(0).at(0).StringValue, "stored");
			CHECK(Read.at(1).empty());
			CHECK_EQ(Longest.Left.size(), 1U);
			CHECK_EQ(Longest.Left.at(0).first, 1U);
			CHECK_EQ(Longest.Left.at(0).second, 11U);
			World.Store->EndBatch(false);
			World.Store->Rollback();
		});

		Run("storage: only a search for one id and nothing else is a question whether that record is there", []
		{
			FStoreTerm Seven;
			Seven.Column = "id";
			Seven.OperatorCode = ST_IN;
			Seven.Ids = {7};
			FStoreTerm Always; // of all of no parts
			Always.Group = FStoreTerm::All;
			CHECK_EQ(OnlyOneAsked({Seven}, {}), 7);
			CHECK_EQ(OnlyOneAsked({Always, Seven, Always}, {}), 7);
			CHECK_EQ(OnlyOneAsked({}, {}), 0);
			CHECK_EQ(OnlyOneAsked({Always}, {}), 0);
			CHECK_EQ(OnlyOneAsked({Seven, FStoreTerm{}}, {}), 0);
			CHECK_EQ(OnlyOneAsked({Seven, Seven}, {}), 0);
			FStoreTerm Other = Seven;
			Other.Ids = {7, 8};
			CHECK_EQ(OnlyOneAsked({Other}, {}), 0);
			Other = Seven;
			Other.OperatorCode = ST_NOT_IN;
			CHECK_EQ(OnlyOneAsked({Other}, {}), 0);
			Other = Seven;
			Other.Column = "other_id";
			CHECK_EQ(OnlyOneAsked({Other}, {}), 0);
			FStorePage Page;
			Page.Offset = 1;
			CHECK_EQ(OnlyOneAsked({Seven}, Page), 0);
			Page.Offset = 0;
			Page.bTakeFree = true;
			CHECK_EQ(OnlyOneAsked({Seven}, Page), 0);
			Page.bTakeFree = false;
			Page.From = 3;
			CHECK_EQ(OnlyOneAsked({Seven}, Page), 0);
		});

		Run("storage: which of some records meet a condition is answered alike while they wait and once they are stored", [&]
		{
			const FStoreWorld World;
			World.Store->Begin();
			const st_id First = World.Store->Insert(FStoreWorld::Right, FStoreWorld::Row("first"), {});
			const st_id Second = World.Store->Insert(FStoreWorld::Right, FStoreWorld::Row("second"), {});
			World.Store->Commit();
			const auto Is = [](const char* Column, uint32_t Operator, const FVal& Value)
			{ return FStoreTerm{.Column = Column, .OperatorCode = Operator, .Value = Value}; };
			const auto Among = [](const char* Column, uint32_t Operator, std::vector<st_id> Ids)
			{ return FStoreTerm{.Column = Column, .OperatorCode = Operator, .Ids = std::move(Ids)}; };
			const auto Together = [](FStoreTerm::EGroup How, std::vector<FStoreTerm> Parts) noexcept
			{
				FStoreTerm Out;
				Out.Group = How;
				Out.Parts = std::move(Parts);
				return Out;
			};
			const auto Make = [&](const char* Name, st_id Other, const FVal& Size)
			{ return World.Store->Insert(FStoreWorld::Left, {{"name", FVal::OfStr(Name)}, {"other_id", FStoreWorld::Link(Other)}, {"size", Size}}, World.Sure); };
			const std::vector<FStoreTerm> Leaves{Is("other_id", ST_EQ, FVal()), Is("other_id", ST_NE, FVal()), Is("other_id", ST_EQ, FStoreWorld::Link(First)), Is("other_id", ST_NE, FStoreWorld::Link(First)), Among("other_id", ST_IN, {Second, First}), Among("other_id", ST_IN, {}), Among("other_id", ST_NOT_IN, {First}), Among("other_id", ST_NOT_IN, {}), Is("size", ST_EQ, FVal::OfInt(3)), Is("size", ST_NE, FVal::OfInt(3)), Is("size", ST_GT, FVal::OfInt(1)), Is("name", ST_EQ, FVal::OfStr("b")), Is("name", ST_NE, FVal::OfStr("b")), Together(FStoreTerm::All, {}), Together(FStoreTerm::Any, {})};
			std::vector<std::vector<FStoreTerm>> Asked;
			for (const FStoreTerm& Leaf : Leaves)
			{
				Asked.push_back({Leaf});
				Asked.push_back({Together(FStoreTerm::Not, {Leaf})});
				for (const FStoreTerm& Other : Leaves)
				{
					Asked.push_back({Leaf, Together(FStoreTerm::Any, {Other, Leaves.front()})});
					Asked.push_back({Together(FStoreTerm::Not, {Leaf, Other})});
					Asked.push_back({Together(FStoreTerm::Not, {Together(FStoreTerm::Any, {Leaf, Other})})});
				}
			}
			for (const std::vector<FStoreTerm>& Terms : Asked)
			{ // the rows wait anew for each question, as those the database has to judge send them
				World.Store->Begin();
				const st_id Stored = Make("stored", First, FVal::OfInt(3));
				CHECK_EQ(World.Rows(FStoreWorld::Left).size(), size_t{1});
				World.Store->BeginBatch();
				const std::vector<st_id> Waiting{Make("a", First, FVal::OfInt(1)), Make("b", First, FVal()), Make("c", 0, FVal::OfInt(3)), Make("d", 0, FVal())};
				World.Store->Update(FStoreWorld::Left, {Waiting.at(1)}, {{"other_id", FStoreWorld::Link(Second)}});
				std::vector<FStoreTerm> OfThese = Terms;
				OfThese.push_back(Among("id", ST_IN, {Waiting.at(2), Stored, Waiting.at(0), Waiting.at(3), Waiting.at(1), Waiting.back() + 1000}));
				OfThese.push_back(Among("id", ST_NOT_IN, {Waiting.front()}));
				const std::vector<st_id> Before = World.Store->Search(FStoreWorld::Left, OfThese, {});
				World.Store->EndBatch(true);
				CHECK_EQ(World.Rows(FStoreWorld::Left).size(), size_t{5}); // all of them are stored by now
				CHECK_EQ(Before, World.Store->Search(FStoreWorld::Left, OfThese, {}));
				if (&Terms == &Asked.front())
				{
					CHECK_EQ(Before, (std::vector<st_id>{Waiting.at(2), Waiting.at(3)}));
				}
				World.Store->Rollback();
			}
		});

		Run("storage: a search finds the rows and links that wait whenever they are what it asks for", [&]
		{
			FStoreWorld World;
			const FRelSpec Pairs{.Table = "left_right_rel", .HolderColumn = "left_id", .LinkedColumn = "right_id"};
			World.Store->EnsureRelation(Pairs);
			const auto Is = [](const char* Column, const FVal& Value)
			{ return FStoreTerm{.Column = Column, .OperatorCode = ST_EQ, .Value = Value}; };
			const auto Found = [&](const std::vector<FStoreTerm>& Terms)
			{ return World.Store->Search(FStoreWorld::Left, Terms, {}); };
			World.Store->Begin();
			const st_id Old = World.Store->Insert(FStoreWorld::Right, FStoreWorld::Row("old"), {});
			const st_id Holder = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("holder"), {});
			World.Store->Commit();
			// Each time one row waits anew, as a search that has to find it sends what waits.
			for (const int Which : {0, 1, 2, 3, 4, 5, 6})
			{
				World.Store->Begin();
				World.Store->BeginBatch();
				const st_id Waits = World.Add(FStoreWorld::Left, "waits", Old);
				const std::vector<st_id> One{Waits};
				const std::vector<st_id> Nothing{};
				if (Which == 0)
				{
					CHECK_EQ(Found({Is("name", FVal::OfStr("holder"))}), std::vector<st_id>{Holder});
					CHECK_EQ(Found({Is("name", FVal::OfStr("waits")), Is("other_id", FStoreWorld::Link(Old))}), One);
				}
				else if (Which == 1)
				{
					CHECK_EQ(Found({Is("name", FVal::OfStr("waits")), Is("other_id", FVal::OfInt(Old + 1))}), Nothing);
					CHECK_EQ(Found({Is("other_id", FVal::OfInt(Old))}), One);
				}
				else if (Which == 2)
				{
					CHECK_EQ(Found({Is("size", FVal())}), (std::vector<st_id>{Holder, Waits})); // one without a value
				}
				else if (Which == 3)
				{
					CHECK_EQ(Found({{.Column = "name", .OperatorCode = ST_NE, .Value = FVal::OfStr("holder")}}), One);
				}
				else if (Which == 4)
				{
					FStoreTerm Either;
					Either.Group = FStoreTerm::Any;
					Either.Parts = {Is("name", FVal::OfStr("nobody")), Is("name", FVal::OfStr("waits"))};
					CHECK_EQ(Found({Either}), One);
				}
				else if (Which == 5)
				{
					FStoreTerm Linked;
					Linked.Link = std::make_shared<FStoreLink>();
					Linked.Link->Column = "other_id";
					Linked.Link->Table = FStoreWorld::Right;
					Linked.Link->Terms = {Is("name", FVal::OfStr("old"))};
					CHECK_EQ(Found({Linked}), One);
				}
				else
				{
					World.Store->Rollback();
					World.Store->Begin();
					World.Store->BeginBatch();
					World.Store->RelAdd(Pairs, Holder, {Old}); // a link waits, and no row
					FStoreTerm Linked;
					Linked.Link = std::make_shared<FStoreLink>();
					Linked.Link->Kind = FStoreLink::Related;
					Linked.Link->Table = FStoreWorld::Right;
					Linked.Link->RelationTable = Pairs.Table;
					Linked.Link->RelationColumnMine = Pairs.HolderColumn;
					Linked.Link->RelationColumnOther = Pairs.LinkedColumn;
					CHECK_EQ(Found({Linked}), std::vector<st_id>{Holder});
				}
				World.Store->Rollback();
			}
		});

		Run("storage: a savepoint holds what it should whether or not anything was asked of storage before it, in it or after it", [&]
		{
			const FStoreWorld World;
			World.Store->Begin();
			World.Add(FStoreWorld::Left, "before");
			World.Store->Savepoint("outer");
			World.Store->Savepoint("inner");
			World.Store->RollbackTo("inner"); // nothing happened in either
			World.Add(FStoreWorld::Left, "in the inner one");
			World.Store->RollbackTo("inner");
			World.Store->Release("inner");
			World.Add(FStoreWorld::Left, "in the outer one");
			World.Store->Savepoint("second");
			World.Store->Release("second");
			World.Store->Savepoint("third");
			World.Add(FStoreWorld::Left, "in the third");
			World.Store->Release("third");
			World.Store->Savepoint("fourth");
			World.Store->RollbackTo("fourth");
			World.Store->Release("fourth");
			CHECK_EQ(World.Rows(World.Left), (FStrings{"before", "in the outer one", "in the third"}));
			World.Store->Savepoint("fifth");
			World.Add(FStoreWorld::Left, "in the fifth");
			World.Store->Release("fifth");
			World.Store->RollbackTo("outer"); // what ended in it goes with it
			CHECK_EQ(World.Rows(World.Left), FStrings{"before"});
			World.Add(FStoreWorld::Left, "after all");
			World.Store->Release("outer");
			World.Store->Savepoint("last"); // still set when the transaction ends
			World.Store->Commit();
			World.Store->Begin();
			CHECK_EQ(World.Rows(World.Left), (FStrings{"before", "after all"}));
			World.Store->Savepoint("one more"); // the end of a transaction forgets it
			World.Store->Rollback();
			World.Store->Begin();
			CHECK_EQ(World.Rows(World.Left), (FStrings{"before", "after all"}));
			World.Store->Commit();
		});

		Run("transactions: an environment lent another's works inside it, on what waited there, and what it did is read afterwards", [&]
		{
			Begin({});
			auto Handle = Host::NewEnv();
			const Strata::FEnv Env(Handle.get());
			Core::FEnv& Mine = RequirePointed(Core::Owner(Env.Raw()));
			// A role's full name is worked out from its name and stored: until then it waits where the name was written.
			const FRecordset One = Base::Create(Env["res.groups"], Env.Vals({{"name", "first"}}));
			Base::Write(One, Env.Vals({{"name", "second"}})); // waits in this environment
			{
				Core::FEnv Other(Mine.OwningDatabase);
				const Strata::FEnv Theirs(&Other.Abi);
				Core::WorkInTransactionOf(Mine, Other, [&]
				{
					const FRecordset Found = Base::Search(Theirs["res.groups"], FDomain{{.Field = "full_name", .OperatorCode = ST_EQ, .Value = "second"}});
					CHECK(Found.Num() == 1 && Found.Id() == One.Id());
					Base::Write(Found, Theirs.Vals({{"name", "third"}})); // waits in the other one
				});
			}
			CHECK_EQ(std::string(One.Get("name").AsStr()), std::string("third"));
			CHECK_EQ(Base::Search(Env["res.groups"], FDomain{{"full_name", ST_EQ, "third"}}).Num(), 1U);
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
			const FDomain Same{{.Field = "id", .OperatorCode = ST_EQ, .Value = NumberAs<int64_t>(One.Id())}};
			Base::Write(One, Env.Vals({{"name", "two"}}));
			Core::FEnv& Mine = RequirePointed(Core::Owner(Env.Raw()));
			const uint32_t Mark = Mine.Savepoint();
			Env["res.groups"].ForEachBatch(Same, 10, [&](const FRecordset& Batch)
			{
				Base::Write(Batch, Batch.Env().Vals({{"name", "three"}}));
				CHECK_ERROR("as a whole", Batch.Env().Commit());
				CHECK_ERROR("as a whole", Batch.Env().Rollback());
				CHECK_ERROR("as a whole", Env.Commit());
				CHECK_ERROR("as a whole", Env.Rollback());
				CHECK_ERROR("as a whole", Mine.SavepointEnd(Mark, false));
				CHECK_EQ(std::string(Batch.Get("name").AsStr()), std::string("three"));
				Batch.Env().Atomic([] {}); // its own savepoints are its own to end
			});
			CHECK_EQ(std::string(One.Get("name").AsStr()), std::string("three"));
			Mine.SavepointEnd(Mark, false); // nothing of it was lost: it is taken back step by step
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
					CHECK(Detail::ListOf(Raw->caches, Raw->ncaches).at(Some.Raw().cache->model->index) == Some.Raw().cache);
				}
			}
			CHECK(Host::Close(Why));
		});

		Run("transactions: the first company is looked up again after a rollback, also when nothing else was read", [&]
		{
			Begin({});
			auto Handle = Host::NewEnv();
			auto Others = Host::NewEnv();
			const Strata::FEnv Env(Handle.get());
			const Strata::FEnv Other(Others.get());
			const int64_t First = Env.Context("company_id").AsInt();
			CHECK(First > 0);
			const FRecordset Earlier = Base::Create(Other["res.company"], Other.Vals({{"name", "Earlier"}, {"sequence", -5}, {"currency_id", FValue::Ref(Other.Ref("base.USD").Id())}}));
			Other.Commit();
			Env.Rollback();
			CHECK_EQ(Env.Context("company_id").AsInt(), Earlier.Id());
		});

		Run("transactions: a company that could not be looked up is an error, not no company", [&]
		{
			Begin({});
			auto Handle = Host::NewEnv();
			const Strata::FEnv Env(Handle.get());
			CHECK_ERROR("inside it, use the batch itself", Env["res.company"].ForEachBatch(FDomain(), 10, [&](const FRecordset&)
			{ std::ignore = Env.Context("company_id"); }));
			CHECK(Env.Context("company_id").AsInt() > 0 && Env.Context("lang").IsNull());
		});

		Run("storage: links that wait go into their own tables, each way round", [&]
		{
			FStoreWorld const World;
			const FRelSpec Pairs{.Table = "left_right_rel", .HolderColumn = "left_id", .LinkedColumn = "right_id"};
			const FRelSpec Others{.Table = "left_friend_rel", .HolderColumn = "left_id", .LinkedColumn = "right_id"};
			const FRelSpec Back{.Table = "left_right_rel", .HolderColumn = "right_id", .LinkedColumn = "left_id"};
			World.Store->EnsureRelation(Pairs);
			World.Store->EnsureRelation(Others);
			World.Store->Begin();
			World.Store->BeginBatch();
			const st_id A = World.Add(FStoreWorld::Left, "a");
			const st_id B = World.Add(FStoreWorld::Right, "b");
			const st_id C = World.Add(FStoreWorld::Right, "c");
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

		Run("storage: what a search finds and reads is told before it is taken, and the reading can be ended midway", [&]
		{
			FStoreWorld World;
			World.Store->Begin();
			constexpr size_t Many = 2500;
			for (size_t Index = 0; Index < Many; ++Index)
			{
				World.Add(FStoreWorld::Right, "x");
			}
			std::vector<size_t> Told;
			FStorePage Page;
			FStorePage Ending;
			Page.Held = [&](size_t Bytes)
			{ Told.push_back(Bytes); };
			Ending.Held = Throwing(FError("enough of them"));
			std::vector<st_id> Ids;
			std::vector<std::vector<FVal>> Rows;
			CHECK_EQ(World.Store->Search(World.Right, {}, Page).size(), Many);
			CHECK(!Told.empty() && std::ranges::is_sorted(Told) && Told.back() >= Many * sizeof(st_id));
			CHECK(!OnPostgres() || Told.front() < Many * sizeof(st_id)); // a piece of them, not all
			Told.clear();
			World.Store->SearchRead(FStoreWorld::Right, {}, Page, {"name"}, Ids, Rows);
			CHECK(Ids.size() == Many && Rows.size() == Many && Rows.back().at(0).StringValue == "x");
			CHECK(!Told.empty() && Told.back() >= Many * sizeof(FVal));
			CHECK(!OnPostgres() || Told.front() < Many * sizeof(FVal));
			// Ended midway: what was not wanted is let go of, and the transaction goes on.
			CHECK_ERROR("enough of them", World.Store->Search(World.Right, {}, Ending));
			CHECK_ERROR("enough of them", World.Store->SearchRead(World.Right, {}, Ending, {"name"}, Ids, Rows));
			CHECK_EQ(World.Store->Search(World.Right, {}, FStorePage{}).size(), Many);
			// Nothing found is nothing to ask about.
			Told.clear();
			CHECK(World.Store->Search(World.Left, {}, Page).empty());
			World.Store->SearchRead(FStoreWorld::Left, {}, Page, {"name"}, Ids, Rows);
			CHECK(Ids.empty() && Told.empty());
			// Long texts come one at a time, whether they are read or grouped by.
			for (const char Letter : std::string("abcd"))
			{
				World.Add(FStoreWorld::Left, std::string(Megabyte, Letter));
			}
			World.Store->SearchRead(FStoreWorld::Left, {}, Page, {"name"}, Ids, Rows);
			CHECK(Rows.size() == 4 && Told.back() >= 4 * Megabyte && (!OnPostgres() || Told.front() < 3 * Megabyte));
			FStoreGroup ByName;
			ByName.Column = "name";
			ByName.Ftype = ST_F_CHAR;
			Told.clear();
			CHECK_EQ(World.Store->Group(World.Left, {}, {ByName}, {FStoreAggregate{}}, Page).size(), size_t{4});
			CHECK(Told.back() >= 4 * Megabyte && (!OnPostgres() || Told.front() < 3 * Megabyte));
			FStoreAggregate Last;
			Last.Column = "name";
			Last.TotalKind = EAggregate::Most;
			Last.Ftype = ST_F_CHAR;
			FStoreGroup ById;
			ById.Column = "id";
			ById.Ftype = ST_F_INT;
			Told.clear();
			CHECK_EQ(World.Store->Group(World.Left, {}, {ById}, {Last}, Page).size(), size_t{4});
			CHECK(Told.back() >= 4 * Megabyte && (!OnPostgres() || Told.front() < 3 * Megabyte));
			World.Store->Commit();
		});

		Run("storage: a page that starts at a record, ends before it, or ends where the records do, is the same slice as counting to it, in every order (243)", [&]
		{
			FStoreWorld World;
			World.Store->Begin();
			const st_id X = World.Add(FStoreWorld::Right, "x");
			const st_id Y = World.Add(FStoreWorld::Right, "y");
			const st_id NoName = World.Store->Insert(FStoreWorld::Right, {{"name", FVal{}}}, World.Sure);
			const auto Number = [](int64_t Value)
			{ return Value ? FVal::OfInt(Value) : FVal{}; };
			const std::vector<std::tuple<const char*, int64_t, st_id>> Made{{"b", 2, X}, {nullptr, 0, 0}, {"a", 2, Y}, {"b", 1, NoName}, {nullptr, 3, X}, {"c", 0, 0}, {"b", 2, Y}};
			for (const auto& [Name, Size, Other] : Made)
			{
				IStore::FInsertHint Hint = World.Sure;
				Hint.Links = {FStoreWorld::Right};
				World.Store->Insert(FStoreWorld::Left, {{"name", Name ? FVal::OfStr(Name) : FVal{}}, {"size", Number(Size)}, {"other_id", FStoreWorld::Link(Other)}}, Hint);
			}
			const FStorePath ToOther{{.Column = "other_id", .Table = FStoreWorld::Right}};
			const std::vector<std::vector<FStoreOrder>> Orders{
				{},
				{{.Column = "name", .bDescending = false, .Through = {}}},
				{{.Column = "name", .bDescending = true, .Through = {}}},
				{{.Column = "size", .bDescending = false, .Through = {}}, {.Column = "name", .bDescending = true, .Through = {}}},
				{{.Column = "size", .bDescending = true, .Through = {}}, {.Column = "name", .bDescending = false, .Through = {}}},
				{{.Column = "name", .bDescending = false, .Through = ToOther}, {.Column = "size", .bDescending = true, .Through = {}}},
				{{.Column = "name", .bDescending = true, .Through = ToOther}, {.Column = "id", .bDescending = true, .Through = {}}},
			};
			int Wrong = 0;
			for (const std::vector<FStoreOrder>& Order : Orders)
			{
				FStorePage Whole;
				Whole.Order = Order;
				const std::vector<st_id> All = World.Store->Search(FStoreWorld::Left, {}, Whole);
				for (size_t At = 0; At < All.size(); ++At)
				{
					for (const uint32_t Limit : {1U, 2U, 0U})
					{
						FStorePage Page = Whole;
						Page.From = All.at(At);
						Page.Limit = Limit;
						const size_t End = Limit ? std::min(All.size(), At + Limit) : All.size();
						const auto Slice = [&](size_t From, size_t To)
						{ return std::vector<st_id>(All.begin() + NumberAs<std::ptrdiff_t>(From), All.begin() + NumberAs<std::ptrdiff_t>(To)); };
						Wrong += World.Store->Search(FStoreWorld::Left, {}, Page) != Slice(At, End);
						Page.bBefore = true;
						const size_t Begin = Limit && At > Limit ? At - Limit : 0;
						Wrong += World.Store->Search(FStoreWorld::Left, {}, Page) != Slice(Begin, At);
					}
				}
				for (const uint32_t Limit : {1U, 2U, 7U, 8U, 0U})
				{ // the last page: read from the end, the same slice
					FStorePage Last = Whole;
					Last.bBefore = true;
					Last.Limit = Limit;
					const size_t Begin = Limit && All.size() > Limit ? All.size() - Limit : 0;
					Wrong += World.Store->Search(FStoreWorld::Left, {}, Last) != std::vector<st_id>(All.begin() + NumberAs<std::ptrdiff_t>(Begin), All.end());
				}
			}
			CHECK_EQ(Wrong, 0);
			FStorePage Ending;
			Ending.bBefore = true;
			Ending.Offset = 1;
			CHECK_ERROR("a search that ends where the records do skips none", World.Store->Search(World.Left, {}, Ending));
			// A record the search does not find starts nothing, nor says where it would stand; a page starts at one or skips some.
			FStorePage Page;
			const std::vector<st_id> Every = World.Store->Search(FStoreWorld::Left, {}, FStorePage{});
			Page.From = *std::ranges::max_element(Every) + 1000; // no record of it
			CHECK(World.Store->Search(World.Left, {}, Page).empty());
			FStoreTerm OnlyA;
			OnlyA.Column = "name";
			OnlyA.OperatorCode = ST_EQ;
			OnlyA.Value = FVal::OfStr("a");
			Page.From = World.Store->Search(FStoreWorld::Left, {}, FStorePage{}).at(0); // "b"
			CHECK(World.Store->Search(World.Left, {OnlyA}, Page).empty());
			Page.Offset = 1;
			CHECK_ERROR("a search that starts at a record skips none", World.Store->Search(World.Left, {}, Page));
			World.Store->Commit();
		});

		Run("storage: grouping sets read in one pass are each the groups of their own grouping, and what they cannot be asked is refused", [&]
		{
			FStoreWorld World;
			World.Store->Begin();
			const st_id X = World.Add(FStoreWorld::Right, "x");
			const st_id Y = World.Add(FStoreWorld::Right, "y");
			const std::vector<std::tuple<const char*, int64_t, st_id>> Made{{"b", 2, X}, {nullptr, 0, 0}, {"a", 2, Y}, {"b", 1, 0}, {nullptr, 3, X}, {"b", 2, Y}, {"a", 0, X}};
			for (const auto& [Name, Size, Other] : Made)
			{
				IStore::FInsertHint Hint = World.Sure;
				Hint.Links = {FStoreWorld::Right};
				World.Store->Insert(FStoreWorld::Left, {{"name", Name ? FVal::OfStr(Name) : FVal{}}, {"size", Size ? FVal::OfInt(Size) : FVal{}}, {"other_id", FStoreWorld::Link(Other)}}, Hint);
			}
			const std::vector<FStoreGroup> By{{.Column = "name", .Granularity = "", .Ftype = ST_F_CHAR}, {.Column = "other_id", .Granularity = "", .Ftype = ST_F_MANY2ONE}, {.Column = "size", .Granularity = "", .Ftype = ST_F_INT}};
			// Totals that can be added up from smaller groups, which PostgreSQL works out from the finest, and one that cannot.
			const std::vector<FStoreAggregate> AddedUp{{.Column = "", .TotalKind = EAggregate::Records}, {.Column = "size", .TotalKind = EAggregate::Sum, .Ftype = ST_F_INT}, {.Column = "size", .TotalKind = EAggregate::Average, .Ftype = ST_F_INT}, {.Column = "size", .TotalKind = EAggregate::Least, .Ftype = ST_F_INT}, {.Column = "name", .TotalKind = EAggregate::Most, .Ftype = ST_F_CHAR}, {.Column = "size", .TotalKind = EAggregate::Filled, .Ftype = ST_F_INT}};
			const std::vector<FStoreAggregate> Apart{{.Column = "", .TotalKind = EAggregate::Records}, {.Column = "size", .TotalKind = EAggregate::Sum, .Ftype = ST_F_INT}, {.Column = "name", .TotalKind = EAggregate::Different, .Ftype = ST_F_CHAR}};
			std::vector<FStoreAggregate> Totals = Apart;
			const auto Text = [](const std::vector<FVal>& Line, size_t From)
			{
				std::string Out;
				for (size_t Index = From; Index < Line.size(); ++Index)
				{
					Out += (Line.at(Index).IsNull() ? std::string("none") : Line.at(Index).Text()) + " ";
				}
				return Out;
			};
			FStorePage Page;
			for (const std::vector<uint64_t>& Sets :
			     std::vector<std::vector<uint64_t>>{{3, 1, 0, 4, 7}, {1, 0}, {0}, {4}, {1, 2}, {6, 5, 0}})
			{ // some leave a grouping out of every set, some have no set of all they use
				Page.Sets = Sets;
				Totals = (Sets.size() % 2 != 0) ? AddedUp : Apart;
				const std::vector<std::vector<FVal>> Found = World.Store->Group(FStoreWorld::Left, {}, By, Totals, Page);
				for (size_t Place = 0; Place < Page.Sets.size(); ++Place)
				{
					std::vector<FStoreGroup> Own;
					for (size_t Index = 0; Index < By.size(); ++Index)
					{
						if (Page.Sets.at(Place) >> Index & 1U)
						{
							Own.push_back(By.at(Index));
						}
					}
					std::vector<std::string> Wanted;
					std::vector<std::string> Got; // in the same order too
					for (const std::vector<FVal>& Line : World.Store->Group(FStoreWorld::Left, {}, Own, Totals, FStorePage{}))
					{
						Wanted.push_back(Text(Line, 0));
					}
					for (const std::vector<FVal>& Line : Found)
					{
						if (Line.at(0).IntValue == NumberAs<int64_t>(Place))
						{
							std::vector<FVal> Kept;
							for (size_t Index = 0; Index < By.size(); ++Index)
							{
								CHECK(Page.Sets.at(Place) >> Index & 1U || Line.at(1 + Index).IsNull()); // outside its set: no value
								if (Page.Sets.at(Place) >> Index & 1U)
								{
									Kept.push_back(Line.at(1 + Index));
								}
							}
							Kept.insert(Kept.end(), Line.begin() + 1 + NumberAs<std::ptrdiff_t>(By.size()), Line.end());
							Got.push_back(Text(Kept, 0));
						}
					}
					CHECK(Got == Wanted);
				}
				for (size_t Index = 1; Index < Found.size(); ++Index)
				{
					CHECK(Found.at(Index - 1).at(0).IntValue <= Found.at(Index).at(0).IntValue); // set by set
				}
			}
			Page.Sets = {3, 1, 0, 4, 7};
			FStoreTerm Nothing; // over no records: the whole is still a line, and the other sets have none
			Nothing.Column = "name";
			Nothing.OperatorCode = ST_EQ;
			Nothing.Value = FVal::OfStr("none of them");
			FStorePage Empty;
			Empty.Sets = {1, 0};
			const std::vector<std::vector<FVal>> Over = World.Store->Group(FStoreWorld::Left, {Nothing}, By, AddedUp, Empty);
			const std::vector<std::vector<FVal>> Plain = World.Store->Group(FStoreWorld::Left, {Nothing}, {}, AddedUp, FStorePage{});
			CHECK(Over.size() == 1 && Plain.size() == 1 && Text(Over.at(0), 0) == "1 none none none " + Text(Plain.at(0), 0));
			Page.Limit = 3;
			CHECK_EQ(World.Store->Group(World.Left, {}, By, Totals, Page).size(), size_t{3});
			Page.Limit = 0;
			const auto Refused = [&](const std::vector<FStoreGroup>& With, const FStorePage& Asked)
			{
				try
				{
					World.Store->Group(FStoreWorld::Left, {}, With, Totals, Asked);
				}
				catch (const FError&)
				{
					return true;
				}
				return false;
			};
			FStorePage Wrong = Page;
			Wrong.Sets = {8};
			CHECK(Refused(By, Wrong)); // a grouping that is not asked for
			Wrong.Sets = {1, 1};
			CHECK(Refused(By, Wrong)); // the same set twice
			Wrong = Page;
			Wrong.Offset = 1;
			CHECK(Refused(By, Wrong));
			Wrong = Page;
			Wrong.ByResult = {{0U, false}};
			CHECK(Refused(By, Wrong));
			CHECK(Refused({}, Page));
			FStorePage Whole = Page;
			Whole.Sets = {0};
			CHECK(Refused({}, Whole)); // a whole with nothing grouped by is no grouping set
			CHECK(Refused(std::vector<FStoreGroup>(64, By.at(0)), Whole));
			CHECK(!Refused(std::vector<FStoreGroup>(63, By.at(0)), Whole));
			std::vector<FStoreGroup> Linked = By;
			Linked.at(1).RelationTable.Table = "left_right_rel";
			CHECK(Refused(Linked, Page)); // its rows would count the other sets' records twice
			CHECK(!Refused(By, Page));
			World.Store->Commit();
		});

		Run("storage: a search is answered the same after hundreds of different ones", [&]
		{
			FStoreWorld const World;
			World.Store->Begin();
			const st_id A = World.Add(FStoreWorld::Left, "a");
			const st_id B = World.Add(FStoreWorld::Left, "b");
			int Wrong = 0;
			for (uint32_t Limit = 1; Limit <= 1100; ++Limit)
			{
				FStorePage Page;
				Page.Limit = Limit;
				Wrong += World.Store->Search(FStoreWorld::Left, {}, Page) != (Limit == 1 ? std::vector<st_id>{A} : std::vector<st_id>{A, B});
			}
			CHECK_EQ(Wrong, 0);
			World.Store->Commit();
		});

		Run("storage: ids rise in the order rows are made, waiting or not, and over two connections", [&]
		{
			FStoreWorld World;
			const std::unique_ptr<IStore> Second = World.Store->Connect();
			const auto Make = [&](IStore& By, bool bSure)
			{ return By.Insert(FStoreWorld::Left, FStoreWorld::Row("row"), bSure ? World.Sure : IStore::FInsertHint{}); };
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
			CHECK(std::ranges::adjacent_find(Made, std::greater_equal<>()) == Made.end());
		});
	}

	void SideBySideTests()
	{
		Run("storage: a transaction that makes one row uses up a few ids, however many such there were before it", [&]
		{
			FStoreWorld const World;
			std::vector<st_id> Made;
			for (int Count = 0; Count < 12; ++Count)
			{
				World.Store->Begin();
				Made.push_back(World.Add(FStoreWorld::Left, "row"));
				World.Store->Commit();
			}
			CHECK(Made.back() > Made.front() && Made.back() - Made.front() < 200);
		});

		Run("storage: a row that a transaction changes is its own until it ends: taking its change back undoes nobody else's (337)", [&]
		{
			for (const bool bRemoves : {false, true})
			{
				FStoreWorld const World;
				World.Store->Begin();
				const st_id Row = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("as it was"), {});
				World.Store->Commit();
				const std::unique_ptr<IStore> Saver = World.Store->Connect();
				World.Store->Begin();
				if (bRemoves)
				{
					World.Store->Remove(FStoreWorld::Left, {Row});
				}
				else
				{
					World.Store->Update(FStoreWorld::Left, {Row}, {{"size", FVal::OfInt(1)}});
				}
				std::atomic<bool> bSaved = false;
				std::thread Saving([&]
				{
					Saver->Begin();
					Saver->Update(FStoreWorld::Left, {Row}, {{"name", FVal::OfStr("saved")}});
					Saver->Commit();
					bSaved = true;
				});
				for (int Waits = 0; !bSaved && Waits < 30; ++Waits)
				{ // it waits for the row: a storage that lets it by is found out by what follows
					std::this_thread::sleep_for(std::chrono::milliseconds(10));
				}
				World.Store->Rollback();
				Saving.join();
				const std::vector<std::vector<FVal>> Now = World.Store->Read(FStoreWorld::Left, {Row}, {"name", "size"});
				CHECK(Now.size() == 1 && Now.at(0).size() == 2 && Now.at(0).at(0).StringValue == "saved" && Now.at(0).at(1).IsNull());
			}
		});
		Run("storage: a test is told that a transaction waits for another's row while it does, on either storage, and of nobody before or after", [&]
		{
			FStoreWorld World;
			World.Store->Begin();
			const st_id Row = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("held"), {});
			World.Store->Commit();
			const std::unique_ptr<IStore> Other = World.Store->Connect();
			CHECK(!SomeoneWaitsForALock(World.Where));
			World.Store->Begin();
			World.Store->Update(FStoreWorld::Left, {Row}, {{"size", FVal::OfInt(1)}}); // keeps the row
			CHECK(!SomeoneWaitsForALock(World.Where));
			std::thread Second([&]
			{
				Other->Begin();
				Other->Update(FStoreWorld::Left, {Row}, {{"size", FVal::OfInt(2)}});
				Other->Commit();
			});
			CHECK(Becomes([&]
			{ return SomeoneWaitsForALock(World.Where); }));
			CHECK_EQ(TransactionsWaitingInMemory(), OnPostgres() ? int64_t{0} : int64_t{1}); // one, not each time it was asked
			World.Store->Commit();
			Second.join();
			CHECK(!SomeoneWaitsForALock(World.Where));
			CHECK_EQ(TransactionsWaitingInMemory(), int64_t{0});
			const std::vector<std::vector<FVal>> Now = World.Store->Read(FStoreWorld::Left, {Row}, {"size"});
			CHECK(Now.size() == 1 && Now.at(0).size() == 1 && Now.at(0).at(0).IntValue == 2); // the one who waited went on after the first
		});
		Run("storage: what a transaction wrote and has not saved, others do not see, and do not wait for, until it is saved (338)", [&]
		{
			for (const bool bSaves : {true, false})
			{
				FStoreWorld const World;
				const FRelSpec Pairs{.Table = "left_right_rel", .HolderColumn = "left_id", .LinkedColumn = "right_id"};
				World.Store->EnsureRelation(Pairs);
				World.Store->Begin();
				const st_id R = World.Add(FStoreWorld::Right, "r");
				const st_id S = World.Add(FStoreWorld::Right, "s");
				const st_id A = World.Add(FStoreWorld::Left, "a");
				const st_id B = World.Add(FStoreWorld::Left, "b", R);
				World.Store->RelAdd(Pairs, A, {R});
				World.Store->Commit();
				const auto Named = [](const char* Name)
				{
					FStoreTerm Term;
					Term.Column = "name";
					Term.OperatorCode = ST_EQ;
					Term.Value = FVal::OfStr(Name);
					return Term;
				};
				const auto Through = [&](FStoreLink::EKind Kind, const char* Table, const char* Name)
				{
					FStoreTerm Term;
					Term.Link = std::make_shared<FStoreLink>();
					Term.Link->Kind = Kind;
					Term.Link->Table = Table;
					Term.Link->Column = "other_id";
					Term.Link->RelationTable = Pairs.Table;
					Term.Link->RelationColumnMine = "left_id";
					Term.Link->RelationColumnOther = "right_id";
					Term.Link->Terms = {Named(Name)};
					return std::vector<FStoreTerm>{Term};
				};
				const auto Seen = [&](IStore& By)
				{
					const auto Names = [&](const char* Table, const std::vector<FStoreTerm>& Terms)
					{
						std::string Out;
						for (const std::vector<FVal>& Line : By.Read(Table, By.Search(Table, Terms, {}), {"name"}))
						{
							Out += Line.at(0).StringValue + " ";
						}
						return Out + "| ";
					};
					std::string Out = Names(FStoreWorld::Left, {}) + Names(FStoreWorld::Right, {}) + std::to_string(By.Count(FStoreWorld::Left, {}, 0)) + " |";
					for (const auto& [Mine, Other] : By.RelRead(Pairs, {A}))
					{
						const char NotR = Other == S ? 's' : '?';
						Out += " a-";
						Out += Other == R ? 'r' : NotR;
					}
					for (const auto& [Parent, Child] : By.Children(FStoreWorld::Left, "other_id", {R}))
					{
						Out += Child == B ? " r<b" : " r<?";
					}
					return Out + " | " + Names(FStoreWorld::Left, Through(FStoreLink::Parent, FStoreWorld::Right, "r")) + Names(FStoreWorld::Left, Through(FStoreLink::Related, FStoreWorld::Right, "r")) +
					       Names(FStoreWorld::Right, Through(FStoreLink::Children, FStoreWorld::Left, "b"));
				};
				const std::string AsSaved = "a b | r s | 2 | a-r r<b | b | a | r | ";
				World.Store->Begin();
				World.Store->Update(FStoreWorld::Left, {A}, {{"name", FVal::OfStr("a again")}});
				World.Store->Update(FStoreWorld::Right, {R}, {{"name", FVal::OfStr("r again")}});
				const st_id C = World.Add(FStoreWorld::Left, "c");
				World.Store->Remove(FStoreWorld::Left, {B});
				World.Store->RelAdd(Pairs, A, {S});
				const std::vector<st_id> OnlyR{R};
				World.Store->RelRemove(Pairs, {A}, &OnlyR);
				const std::string Written = "a again c | r again s | 2 | a-s | | | | ";
				CHECK_EQ(Seen(*World.Store), Written);
				const std::unique_ptr<IStore> Other = World.Store->Connect();
				Other->Begin();
				CHECK_EQ(Seen(*Other), AsSaved);
				Other->Update(FStoreWorld::Left, {C}, {{"name", FVal::OfStr("not there for it")}}); // not waited for: it is not there
				Other->LockRow(FStoreWorld::Left, C);
				CHECK(Other->LockUnchanged(World.Left, {C}, {1}) == std::vector<st_id>{C});
				bSaves ? World.Store->Commit() : World.Store->Rollback();
				CHECK_EQ(Seen(*Other), bSaves ? Written : AsSaved);
				Other->Commit();
				World.Store->Begin();
				CHECK_EQ(Seen(*World.Store), bSaves ? Written : AsSaved);
				World.Store->Commit();
			}
		});
		Run("storage: a name one work keeps is kept from another of the same database, not from one of another beside it in the same PostgreSQL database", [&]
		{
			FStoreWorld const One;
			FStoreWorld const Two; // on PostgreSQL two schemas of one database
			const std::unique_ptr<IStore> Beside = One.Store->Connect();
			for (IStore* Store : {One.Store.get(), Two.Store.get(), Beside.get()})
			{
				RequirePointed(Store).Begin();
			}
			One.Store->LockKey("one name");
			CHECK(!Beside->TakeKeyIfFree("one name"));
			CHECK(Two.Store->TakeKeyIfFree("one name"));
			CHECK(One.Store->TakeKeyIfFree("one name")); // kept already
			One.Store->Commit();
			CHECK(Beside->TakeKeyIfFree("one name"));
			Beside->Rollback();
			Two.Store->Rollback();
		});
		Run("storage: a second change of a row, and the end of another's work, leave others reading what was saved; a row made and not saved stays its maker's (338)", [&]
		{
			FStoreWorld const World;
			World.Store->Begin();
			const st_id A = World.Add(FStoreWorld::Left, "a");
			const st_id B = World.Add(FStoreWorld::Left, "b");
			World.Store->Commit();
			const std::unique_ptr<IStore> Second = World.Store->Connect();
			const std::unique_ptr<IStore> Third = World.Store->Connect();
			const auto Name = [&](IStore& By, const char* Table, st_id Id)
			{
				const std::vector<std::vector<FVal>> Rows = By.Read(Table, {Id}, {"name"});
				return Rows.empty() ? std::string("none") : Rows.at(0).at(0).StringValue;
			};
			World.Store->Begin();
			Second->Begin();
			Third->Begin();
			World.Store->Update(FStoreWorld::Left, {A}, {{"name", FVal::OfStr("a first")}});
			World.Store->Update(FStoreWorld::Left, {A}, {{"name", FVal::OfStr("a again")}});
			Second->Update(FStoreWorld::Left, {B}, {{"name", FVal::OfStr("b by the second")}});
			CHECK_EQ(Name(*Third, World.Left, A), std::string("a"));
			World.Store->Commit();
			CHECK_EQ(Name(*Third, World.Left, A), std::string("a again"));
			CHECK_EQ(Name(*Third, World.Left, B), std::string("b")); // the second, in the same table, has not saved
			Second->Rollback();
			Third->Commit();
			World.Store->Begin();
			Second->Begin();
			const st_id C = World.Add(FStoreWorld::Left, "c");
			Second->LockRow(FStoreWorld::Left, C);                                           // not there for it: nothing is kept
			World.Store->Update(FStoreWorld::Left, {C}, {{"name", FVal::OfStr("c again")}}); // waits for nobody
			World.Store->Commit();
			Second->Commit();
			CHECK_EQ(Name(*Third, World.Left, C), std::string("c again"));
			// A row let go of at a savepoint and changed by another then is that one's: what it saves is read.
			World.Store->Begin();
			World.Store->Savepoint("step");
			World.Store->Update(FStoreWorld::Left, {A}, {{"name", FVal::OfStr("a in a step")}});
			World.Store->RollbackTo("step");
			Second->Begin();
			Second->Update(FStoreWorld::Left, {A}, {{"name", FVal::OfStr("a by the second")}});
			Second->Commit();
			CHECK_EQ(Name(*Third, World.Left, A), std::string("a by the second"));
			World.Store->Commit();
		});
		Run("storage: records are put in the order of a record they link to, by its id", [&]
		{
			FStoreWorld const World;
			World.Store->Begin();
			const st_id R1 = World.Add(FStoreWorld::Right, "r1");
			const st_id R2 = World.Add(FStoreWorld::Right, "r2");
			const st_id L1 = World.Add(FStoreWorld::Left, "l1", R2);
			const st_id L2 = World.Add(FStoreWorld::Left, "l2", R1);
			FStorePage Page;
			Page.Order = {FStoreOrder{.Column = "id", .bDescending = false, .Through = {FStoreStep{.Column = "other_id", .Table = FStoreWorld::Right}}}};
			CHECK(World.Store->Search(World.Left, {}, Page) == std::vector<st_id>({L2, L1}));
			World.Store->Commit();
		});
		Run("storage: who changes a row or a pair another is changing waits for it, and what each takes back is only its own (338)", [&]
		{
			FStoreWorld World;
			const FRelSpec Pairs{.Table = "left_right_rel", .HolderColumn = "left_id", .LinkedColumn = "right_id"};
			World.Store->EnsureRelation(Pairs);
			World.Store->Begin();
			const st_id R = World.Add(FStoreWorld::Right, "r");
			const st_id S = World.Add(FStoreWorld::Right, "s");
			const st_id A = World.Add(FStoreWorld::Left, "a");
			const st_id X = World.Add(FStoreWorld::Left, "x");
			World.Store->RelAdd(Pairs, A, {R});
			World.Store->Commit();
			const auto PairsOfA = [&]
			{
				std::vector<st_id> Out;
				World.Store->Begin();
				for (const auto& [Mine, Other] : World.Store->RelRead(Pairs, {A}))
				{
					Out.push_back(Other);
				}
				World.Store->Commit();
				std::ranges::stable_sort(Out);
				return Out;
			};
			World.Store->Begin();
			World.Store->RelAdd(Pairs, A, {R}); // there already: taking it back takes nothing out
			World.Store->Rollback();
			CHECK(PairsOfA() == std::vector<st_id>{R});
			const std::unique_ptr<IStore> Other = World.Store->Connect();
			using FWork = std::function<void(IStore&)>;
			// The first does its work and has not saved it when the second does its own, and waits for it.
			const auto Meanwhile = [&](const FWork& First, const FWork& Second, bool bSecondSaves)
			{
				World.Store->Begin();
				First(*World.Store);
				std::thread Later([&]
				{
					Other->Begin();
					Second(*Other);
					bSecondSaves ? Other->Commit() : Other->Rollback();
				});
				CHECK(Becomes([&]
				{ return SomeoneWaitsForALock(World.Where); }));
				World.Store->Commit();
				Later.join();
			};
			const std::vector<st_id> OnlyR{R};
			const FWork TakeOutR = [&](IStore& By)
			{ By.RelRemove(Pairs, {A}, &OnlyR); };
			const FWork AddS = [&](IStore& By)
			{ By.RelAdd(Pairs, A, {S}); };
			Meanwhile(TakeOutR, TakeOutR, false);
			CHECK(PairsOfA().empty()); // the second took back nothing it did not take out
			Meanwhile(AddS, AddS, true);
			CHECK(PairsOfA() == std::vector<st_id>{S});
			Meanwhile([&](IStore& By)
			{ By.Remove(FStoreWorld::Left, {X}); }, [&](IStore& By)
			{ By.Update(FStoreWorld::Left, {X}, {{"name", FVal::OfStr("x again")}}); }, true);
			World.Store->Begin();
			CHECK(World.Store->Search(World.Left, {}, {}) == std::vector<st_id>{A}); // the row taken out was not changed after
			World.Store->Commit();
		});
		Run("storage: one that would close a circle of three who wait for each other is refused at once; one at the end of a line waits", [&]
		{
			if (OnPostgres())
			{
				Skip("PostgreSQL finds circles of waits itself", WantsMemory);
				return;
			}
			FStoreWorld World;
			World.Store->Begin();
			const st_id R1 = World.Add(FStoreWorld::Left, "1");
			const st_id R2 = World.Add(FStoreWorld::Left, "2");
			const st_id R3 = World.Add(FStoreWorld::Left, "3");
			World.Store->Commit();
			const std::unique_ptr<IStore> Y = World.Store->Connect();
			const std::unique_ptr<IStore> Z = World.Store->Connect();
			IStore& X = *World.Store;
			for (const auto& [By, Row] : {std::pair<IStore*, st_id>{&X, R1}, {Y.get(), R2}, {Z.get(), R3}})
			{
				By->Begin();
				By->LockRow(FStoreWorld::Left, Row);
			}
			std::string Said;
			const auto Waits = [&](IStore& By, st_id Row)
			{
				return std::thread([&, Row]
				{
					try
					{
						By.LockRow(FStoreWorld::Left, Row);
						By.Commit();
					}
					catch (const std::exception& Problem)
					{
						Said += Problem.what();
						By.Rollback();
					}
				});
			};
			std::thread YWaits = Waits(*Y, R3);
			CHECK(Becomes([]() noexcept
			{ return TransactionsWaitingInMemory() == 1; }));
			std::thread XWaits = Waits(X, R2); // for Y, who waits for Z: a line
			CHECK(Becomes([]() noexcept
			{ return TransactionsWaitingInMemory() == 2; }));
			CHECK_ERROR("try again", Z->LockRow(World.Left, R1)); // for X: a circle
			Z->Rollback();
			YWaits.join();
			XWaits.join();
			CHECK_EQ(Said, std::string());
		});
		Run("storage: of two transactions that wait for a row of each other's one is refused, and the other goes on", [&]
		{
			FStoreWorld const World;
			World.Store->Begin();
			const st_id One = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("one"), {});
			const st_id Two = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("two"), {});
			World.Store->Commit();
			const std::unique_ptr<IStore> Other = World.Store->Connect();
			World.Store->Begin();
			Other->Begin();
			World.Store->Update(FStoreWorld::Left, {One}, {{"size", FVal::OfInt(1)}});
			Other->Update(FStoreWorld::Left, {Two}, {{"size", FVal::OfInt(2)}});
			std::atomic<int> Refused = 0;
			const auto Finish = [&](IStore& Store, st_id Row, int Size)
			{
				try
				{
					Store.Update(FStoreWorld::Left, {Row}, {{"size", FVal::OfInt(Size)}});
					Store.Commit();
				}
				catch (const FError& Problem)
				{
					Refused += Strata::HasPart(std::string(Problem.what()), "at the same time: try again") ? 1 : 10;
					Store.Rollback();
				}
			};
			std::thread Waiting([&]
			{ Finish(*Other, One, 2); });
			Finish(*World.Store, Two, 1);
			Waiting.join();
			CHECK_EQ(Refused.load(), 1);
			const std::vector<std::vector<FVal>> Now = World.Store->Read(FStoreWorld::Left, {One, Two}, {"size"});
			CHECK(Now.at(0).at(0).IntValue == Now.at(1).at(0).IntValue && Now.at(0).at(0).IntValue > 0); // both are of the one that went on
		});
		Run("storage: a row is kept as the version that was read: changed by another or gone it is named, changed by this transaction not", [&]
		{
			FStoreWorld World;
			World.Store->Begin();
			const st_id One = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("one"), {});
			const st_id Two = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("two"), {});
			const st_id Gone = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("gone"), {});
			World.Store->Commit();
			const auto StampsOf = [&](const std::vector<st_id>& Ids)
			{
				std::vector<int64_t> Stamps;
				for (const std::vector<FVal>& Row : World.Store->Read(FStoreWorld::Left, Ids, {std::data(RowStampColumn)}))
				{
					Stamps.push_back(Row.at(0).IntValue);
				}
				return Stamps;
			};
			const std::unique_ptr<IStore> Other = World.Store->Connect();
			World.Store->Begin();
			const std::vector<st_id> All{Gone, One, Two};
			const std::vector<int64_t> Read = StampsOf(All);
			CHECK(Read.at(0) > 0 && Read.at(1) > 0 && Read.at(2) > 0);
			CHECK(World.Store->LockUnchanged(World.Left, All, Read).empty());
			World.Store->Rollback();

			World.Store->Begin();
			CHECK(StampsOf(All) == Read); // reading changes nothing, nor does keeping
			Other->Begin();
			Other->Update(FStoreWorld::Left, {Two}, {{"size", FVal::OfInt(2)}});
			Other->Remove(FStoreWorld::Left, {Gone});
			Other->Commit();
			CHECK(World.Store->LockUnchanged(World.Left, All, Read) == (std::vector<st_id>{Gone, Two}));
			CHECK(World.Store->LockUnchanged(World.Left, {One}, {Read.at(1) + 1}) == std::vector<st_id>{One}); // another stamp than the row's
			// Its own changes, one of them inside a step, leave the row the version it read.
			World.Store->Update(FStoreWorld::Left, {One}, {{"size", FVal::OfInt(1)}});
			World.Store->Savepoint("step");
			World.Store->Update(FStoreWorld::Left, {One}, {{"size", FVal::OfInt(2)}});
			CHECK(World.Store->LockUnchanged(World.Left, {One}, {Read.at(1)}).empty());
			World.Store->Release("step");
			CHECK(World.Store->LockUnchanged(World.Left, {One}, {Read.at(1)}).empty());
			World.Store->Commit();
			World.Store->Begin(); // saved, it is another version to whoever read the one before, this store included
			CHECK(World.Store->LockUnchanged(World.Left, {One}, {Read.at(1)}) == std::vector<st_id>{One});
			World.Store->Rollback();
		});
		Run("storage: keeping a row another is changing waits, and then looks at the row as that one left it", [&]
		{
			for (const bool bSaves : {true, false})
			{
				FStoreWorld World;
				World.Store->Begin();
				const st_id Row = World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("as it was"), {});
				World.Store->Commit();
				const std::unique_ptr<IStore> Other = World.Store->Connect();
				World.Store->Begin();
				const int64_t Read = World.Store->Read(FStoreWorld::Left, {Row}, {std::data(RowStampColumn)}).at(0).at(0).IntValue;
				Other->Begin();
				Other->Update(FStoreWorld::Left, {Row}, {{"size", FVal::OfInt(1)}});
				std::vector<st_id> Changed;
				std::thread Keeping([&]
				{ Changed = World.Store->LockUnchanged(FStoreWorld::Left, {Row}, {Read}); });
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
			const st_id Stock = World.Store->Insert(FStoreWorld::Left, {{"name", FVal::OfStr("stock")}, {"size", FVal::OfInt(5)}}, {});
			World.Store->Commit();
			std::atomic<int> Taken = 0;
			std::atomic<int> Refused = 0;
			std::vector<std::thread> Takers;
			Takers.reserve(12);
			for (int Index = 0; Index < 12; ++Index)
			{
				Takers.emplace_back([&]
				{
					const std::unique_ptr<IStore> Mine = World.Store->Connect();
					Mine->Begin();
					Mine->Increment(FStoreWorld::Left, "size", Stock, -1, 0) ? ++Taken : ++Refused;
					Mine->Commit();
				});
			}
			for (std::thread& Taker : Takers)
			{
				Taker.join();
			}
			CHECK(Taken == 5 && Refused == 7);
			CHECK_EQ(World.Store->Read(World.Left, {Stock}, {"size"}).at(0).at(0).IntValue, 0);
			CHECK_ERROR("the record does not exist", World.Store->Increment(World.Left, "size", Stock + 100, -1, 0));
		});
		Run("storage: servers that record their apps at once take turns, and the list is one of theirs whole", [&]
		{
			FStoreWorld World;
			const std::vector<std::set<std::string>> Lists = {{"base", "contacts"}, {"base", "mail", "sale"}, {"base"}, {"base", "contacts", "stock"}};
			std::atomic<int> Failed = 0;
			std::vector<std::thread> Servers;
			Servers.reserve(8);
			for (size_t Index = 0; Index < 8; ++Index)
			{
				Servers.emplace_back([&, Index]
				{
					const std::unique_ptr<IStore> Mine = World.Store->Connect();
					for (int Round = 0; Round < 25; ++Round)
					{
						try
						{
							Mine->SaveApps(Lists.at((Index + static_cast<size_t>(Round)) % Lists.size()));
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
			Servers.reserve(Seen.size());
			for (std::string& Secret : Seen)
			{
				Servers.emplace_back([&World, &Secret]
				{ Secret = World.Store->Connect()->KeptSecret("one"); });
			}
			for (std::thread& Server : Servers)
			{
				Server.join();
			}
			CHECK_EQ(Seen.front().size(), size_t{64}); // 32 bytes, as hex
			CHECK(std::ranges::count(Seen, Seen.front()) == 8);
			CHECK(World.Store->KeptSecret("one") == Seen.front());
			CHECK(World.Store->KeptSecret("another") != Seen.front());
		});
	}

	void RuleAndRefusalTests()
	{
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
					World.Store->Insert(FStoreWorld::Left, {{"size", FVal::OfInt(Size)}, {"name", FVal::OfStr("n" + std::to_string(Size))}});
					World.Store->Commit();
				}
				catch (const FStoreRefusal& Refusal)
				{
					Said = '"' + Refusal.Rule + "\" " + Refusal.what();
					World.Store->Rollback();
				}
				return Said;
			};
			World.Store->EnsureConstraints(FStoreWorld::Left, {{.Name = "t_size", .Columns = {}, .Check = {Big}}, {.Name = "t_name", .Columns = {"name"}, .Check = {}}});
			CHECK_EQ(Put(20), std::string());
			CHECK(Has(Put(5), "\"t_size\""));
			CHECK(Has(Put(20), "\"t_name\""));
			World.Store->EnsureConstraints(FStoreWorld::Left, {{.Name = "t_name", .Columns = {"name"}, .Check = {}}});
			World.Store->Begin();
			World.Store->Remove(FStoreWorld::Left, World.Store->Search(FStoreWorld::Left, {}, {}));
			World.Store->Commit();
			CHECK_EQ(Put(5), std::string());
			World.Store->EnsureConstraints(FStoreWorld::Left, {{.Name = "t_size", .Columns = {}, .Check = {Small}}, {.Name = "t_name", .Columns = {"name"}, .Check = {}}});
			CHECK(Has(Put(20), "\"t_size\""));
			World.Store->EnsureConstraints(FStoreWorld::Left, {{.Name = "t_size", .Columns = {}, .Check = {Small}}, {.Name = "t_name", .Columns = {"size"}, .Check = {}}}); // the same names, the second says something else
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
						World.Store->Insert(FStoreWorld::Left, {{"size", FVal::OfInt(8)}}, World.Sure);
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
			FStoreTerm Listed;
			FStoreTerm Spared;
			Listed.Column = Spared.Column = "size";
			Listed.OperatorCode = ST_IN;
			Listed.Ids = {5, 6, 7, 8};
			Spared.OperatorCode = ST_NOT_IN;
			Spared.Ids = {8};
			World.Store->EnsureConstraints(FStoreWorld::Left, {{.Name = "t_listed", .Columns = {}, .Check = {Listed, Spared}}});
			CHECK_EQ(Put(7), std::string());
			CHECK(Has(Put(8), "\"t_listed\""));
			CHECK(Has(Put(9), "\"t_listed\""));

			if (OnPostgres())
			{ // a rule somebody else made stays, though nobody here asks for it, until one of ours has its name
				RunByHand(World.Where, "ALTER TABLE left_row ADD CONSTRAINT by_hand CHECK (size <> 4)");
				World.Store->EnsureConstraints(FStoreWorld::Left, {});
				CHECK_EQ(Put(8), std::string());
				CHECK(Has(Put(4), "\"by_hand\""));
				World.Store->EnsureConstraints(FStoreWorld::Left, {{.Name = "by_hand", .Columns = {}, .Check = {Small}}});
				CHECK_EQ(Put(4), std::string());
				CHECK(Has(Put(20), "\"by_hand\""));
				// One that says the same already is left alone: making it again would wait for whoever works on the table, for good.
				const std::unique_ptr<IStore> Other = World.Store->Connect();
				Other->Begin();
				Other->Insert(FStoreWorld::Left, FStoreWorld::Row("being made"));
				World.Store->EnsureConstraints(FStoreWorld::Left, {{.Name = "by_hand", .Columns = {}, .Check = {Small}}});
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
			CHECK_EQ(Core::RefusalWords("53200"), "The database has no room for so much work at once: try again later, or with fewer records at a time");
			CHECK_EQ(Core::RefusalWords("53100"), ""); // a full disk is the operator's
			CHECK_EQ(Core::RefusalWords("42601"), "");
			CHECK_EQ(Core::RefusalWords("40002"), "");
			CHECK_EQ(Core::RefusalWords(""), "");
		});

		Run("storage: an answer of PostgreSQL is read within its bytes, whoever sent it, and its infinities are the furthest moments (419)", [] { // no server is asked: the answer is made here
			const auto ValueOf = [](Oid Type, const std::string& Bytes)
			{
				return Core::ValueAt(AnswerOf(Type, Bytes).get(), 0, 0);
			};
			CHECK_EQ(static_cast<int64_t>(ValueOf(Core::OidInt4, std::string("\0\0\0\x2a", 4)).IntValue), int64_t{42});
			CHECK_ERROR("4 bytes where its type has another size", ValueOf(Core::OidInt8, std::string("\0\0\0\x2a", 4)));
			CHECK_ERROR("0 bytes where its type has another size", ValueOf(Core::OidBool, ""));
			CHECK_ERROR("0 bytes where its type has another size", ValueOf(Core::OidJsonb, ""));
			CHECK_ERROR("2 bytes where its type has another size", ValueOf(Core::OidDate, "ab"));
			CHECK_ERROR("7 bytes where its type has another size", ValueOf(Core::OidTimestamp, "1234567"));
			CHECK_ERROR("a number Strata cannot read", ValueOf(Core::OidNumeric, std::string("\0\x02\0\x5f\x31\xa0", 6)));
			// 1 and 400 noughts is more than a double holds, which 0 or no end would hide; 1 behind as many is 0 (610).
			CHECK_ERROR("larger than Strata can read", ValueOf(Core::OidNumeric, std::string("\0\x01\0\x64\0\0\0\0\0\x01", 10)));
			CHECK_EQ(ValueOf(Core::OidNumeric, std::string("\0\x01\xff\x9c\0\0\0\0\0\x01", 10)).FloatValue, 0.0);
			CHECK_ERROR("3 bytes where its type has another size", ValueOf(Core::OidXid, "abc"));
			CHECK_EQ(static_cast<int64_t>(ValueOf(Core::OidXid, "\xff\xff\xff\xfe").IntValue), int64_t{4294967294});
			const auto Moment = [&](const std::string& Bytes)
			{
				return ValueOf(Core::OidTimestampTz, Bytes).IntValue;
			};
			CHECK_EQ(Moment(std::string(8, '\0')), Core::Wire::EpochMicros);                                   // 2000-01-01
			CHECK_EQ(Moment(std::string("\x7f\xff\xff\xff\xff\xff\xff\xff", 8)), INT64_MAX);                   // infinity
			CHECK_EQ(Moment(std::string("\x7f\xff\xff\xff\xff\xff\xff\x00", 8)), INT64_MAX);                   // past what Strata counts to
			CHECK_EQ(Moment(std::string("\x80\0\0\0\0\0\0\0", 8)), INT64_MIN);                                 // minus infinity
			CHECK_EQ(Moment(std::string("\x80\0\0\0\0\0\0\x01", 8)), INT64_MIN + 1 + Core::Wire::EpochMicros); // a moment, however far
			const auto Day = [&](const std::string& Bytes)
			{
				return ValueOf(Core::OidDate, Bytes).IntValue;
			};
			CHECK_EQ(Day(std::string(4, '\0')), Core::Wire::EpochDays);
			CHECK_EQ(Day("\x7f\xff\xff\xff"), Core::Wire::MostDays);           // infinity: the day of the furthest moment
			CHECK_EQ(Day(std::string("\x7f\0\0\0", 4)), Core::Wire::MostDays); // past it
			CHECK_EQ(Day(std::string("\x80\0\0\0", 4)), Core::Wire::LeastDays);
			CHECK_EQ(Day(std::string("\x90\0\0\0", 4)), Core::Wire::LeastDays);                       // before it
			CHECK_EQ(Day(std::string("\x06\0\0\0", 4)) - Core::Wire::EpochDays, int64_t(0x06000000)); // a day, however far
			// Written out, as the database answers totals, they are the same
			const auto Written = [](Oid Type, const std::string& Text)
			{
				return Core::ValueAt(AnswerOf(Type, Text, 0).get(), 0, 0).IntValue;
			};
			CHECK_EQ(Written(Core::OidTimestampTz, "infinity"), INT64_MAX);
			CHECK_EQ(Written(Core::OidTimestamp, "-infinity"), INT64_MIN);
			CHECK_EQ(Written(Core::OidTimestampTz, "2000-01-01 00:00:00+00"), Core::Wire::EpochMicros);
			CHECK_EQ(Written(Core::OidDate, "infinity"), Core::Wire::MostDays);
			CHECK_EQ(Written(Core::OidDate, "-infinity"), Core::Wire::LeastDays);
			CHECK_EQ(Written(Core::OidDate, "2000-01-01"), Core::Wire::EpochDays);
			CHECK_ERROR("Strata cannot read", Written(Core::OidDate, "0044-03-15 BC")); // never the first day of 1970
			CHECK_ERROR("Strata cannot read", Written(Core::OidTimestamp, "12000-01-01 00:00:00"));
			CHECK_EQ(Core::Wire::AsText(FVal::From(FValue(FDateValue{Core::Wire::MostDays}).Raw)), std::string("infinity"));
			CHECK_EQ(Core::Wire::AsText(FVal::From(FValue(FDateValue{Core::Wire::LeastDays}).Raw)), std::string("-infinity"));
			CHECK_EQ(Core::Wire::AsText(FVal::From(FValue(FDateValue{Core::Wire::EpochDays}).Raw)), std::string("2000-01-01"));
		});

		Run("storage: PostgreSQL is spoken to in UTF-8 whatever the computer says, and its own words go to the log only", []
		{
			if (!OnPostgres())
			{
				Skip("only PostgreSQL has a text encoding to choose and words of its own");
				return;
			}
#ifdef _WIN32
			_putenv_s("PGCLIENTENCODING", "LATIN1");
#else
			setenv("PGCLIENTENCODING", "LATIN1", 1);
#endif
			const std::string Storage = FreshSchema("words");
			Core::FPostgresConnection Connection(Program().Postgres, Storage.substr(9, Storage.find(']') - 9), true);
			const Core::FQueryResult Encoding = Connection.TryStatement("SHOW client_encoding");
			CHECK_EQ(std::string(PQgetvalue(Encoding.get(), 0, 0)), "UTF8");
			const auto FaultOf = [&](Core::FSqlView Sql)
			{
				try
				{
					Connection.RunStatement(Sql, "asking this");
					return std::string("nothing went wrong");
				}
				catch (const FFault& Fault)
				{
					return std::string(Fault.what());
				}
				catch (const FError&)
				{
					return std::string("a refusal");
				}
			};
			{ // what PostgreSQL says stands in one line of the log (463), without what was asked: a password may be in it (476)
				const FHeardLog Log;
				CHECK_EQ(FaultOf("SELEC 1"), "the database could not carry out asking this");
				const std::string Held = Log.Text();
				CHECK_EQ(Has(Held, "strata database: while asking this: ") && Has(Held, "at or near \"SELEC\"") && !Has(Held, "SELEC 1") && std::ranges::count(Held, '\n') == 1 ? "" : Held, "");
			}
			CHECK_EQ(FaultOf("SELECT 1/0"), "a refusal");
			CHECK_ERROR("A value is not of the right kind", Connection.RunStatement("SELECT 1/0", "dividing"));
			Connection.RunStatement("CREATE TABLE twice (code text CONSTRAINT one_code UNIQUE)", "making a table");
			Connection.RunStatement("INSERT INTO twice VALUES ('a')", "adding");
			std::string Rule = "none";
			const FHeardLog Log; // it tells the rule that was broken, and nothing of what was to be kept (476)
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
			CHECK(Has(Log.Text(), "one_code") && !Has(Log.Text(), "already exists")); // "Key (code)=(a) already exists"
			CHECK_ERROR("A value is not one that is allowed here", Connection.RunStatement("ALTER TABLE twice ADD CONSTRAINT short CHECK (length(code) > 3)", "adding a rule"));
			// A type's name goes into statements after "::": one that is not as PostgreSQL writes its own is refused.
			Connection.RunStatement("CREATE TABLE plain (amount numeric(16,2), at timestamp, codes text[])", "making a table");
			Core::FColumnTypes Types{Connection};
			CHECK_EQ(Types.TypeOf("plain", "amount"), "numeric(16,2)");
			CHECK_EQ(Types.TypeOf("plain", "at"), "timestamp without time zone");
			CHECK_EQ(Types.TypeOf("plain", "codes"), "text[]");
			Connection.RunStatement(R"(CREATE TYPE "odd'type" AS ENUM ('a'); CREATE TABLE odd (name "odd'type"))", "making a type");
			CHECK_ERROR("a column of a type Strata does not make", Types.TypeOf("odd", "name"));
			// SQL holds nothing from outside (PostgresSql.h): a name stays one name and a text one text, whatever they say, and a
			// type or a number that SQL could not hold as one is refused.
			static_assert(!std::is_constructible_v<Core::FSqlView, std::string> && !std::is_constructible_v<Core::FSqlView, std::string_view>);
			static_assert(!std::is_constructible_v<Core::FWrittenSql, std::string> && !std::is_constructible_v<Core::FWrittenSql, std::string_view> && !std::is_constructible_v<Core::FWrittenSql, Core::FSql>);
			static_assert(!std::is_constructible_v<Core::FSql, std::string> && !std::is_constructible_v<Core::FSql, std::string_view>);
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
			// A schema anybody may create functions in is refused (CVE-2018-1058); the same schema is taken once that right is gone.
			const std::string SharedStorage = FreshSchema("shared");
			const std::string Shared = SharedStorage.substr(9, SharedStorage.find(']') - 9);
			Core::FPostgresConnection(Program().Postgres, Shared, true).RunStatement("GRANT CREATE ON SCHEMA " + Connection.QuotedName(Shared) + " TO PUBLIC", "opening the schema to all");
			CHECK_ERROR("anybody may create tables and functions in the schema", std::ignore = Core::FPostgresConnection(Program().Postgres, Shared, false));
			Connection.RunStatement("REVOKE CREATE ON SCHEMA " + Connection.QuotedName(Shared) + " FROM PUBLIC", "closing the schema");
			CHECK_EQ(Core::FPostgresConnection(Program().Postgres, Shared, false).IsIdle(), true);
		});

		Run("storage: rows that wait in a transaction something went wrong in are refused with the database's reason, few and many", [&]
		{
			if (!OnPostgres())
			{
				Skip("in memory no row waits, and nothing that goes wrong ends a transaction");
				return;
			}
			FStoreWorld World;
			World.Store->Begin();
			World.Add(FStoreWorld::Left, "stored");
			World.Store->Commit();
			for (const int Count : {2, 300})
			{ // the many go another way (COPY), whose own complaint that it never began would hide the reason
				World.Store->Begin();
				World.Store->BeginBatch();
				for (int At = 0; At < Count; ++At)
				{
					World.Add(FStoreWorld::Left, "waits");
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
			World.Store->EnsureWatched({{.Table = FStoreWorld::Left, .Columns = {"name"}}, {.Table = FStoreWorld::Right, .Columns = {}}});
			if (!OnPostgres())
			{ // in memory there is nobody else to hear of
				CHECK(World.Store->ChangesNoted().empty());
				Skip("in memory there is nobody else to hear of");
				return;
			}
			const std::unique_ptr<IStore> Other = World.Store->Connect();
			const std::unique_ptr<IStore> Third = World.Store->Connect();
			// What a transaction that begins now is told.
			const auto Told = [&]
			{
				Third->Begin();
				const std::string Text = Third->ChangesNoted();
				CHECK_EQ(Third->ChangesNotedNow(), Text);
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
			st_id A = 0;
			st_id B = 0;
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
			World.Store->Update(FStoreWorld::Left, {A}, {{"name", FVal::OfStr("d")}});
			CHECK(Noted([&]
			{ Other->Update(World.Right, {B}, {{"name", FVal::OfStr("e")}}); }));
			World.Store->Commit();
			CHECK(Told() != Last);
			Last = Told();
			CHECK(Noted([&]
			{ Other->Remove(World.Left, {A}); }));
			// What is watched may change: the same again leaves it, other columns take the place of the ones before.
			Other->Begin();
			Other->Insert(FStoreWorld::Right, FStoreWorld::Row("being made"));
			Other->Insert(FStoreWorld::Left, FStoreWorld::Row("being made")); // having either noted anew would wait for this to end, for good
			World.Store->EnsureWatched({{.Table = FStoreWorld::Left, .Columns = {"name"}}, {.Table = FStoreWorld::Right, .Columns = {}}});
			Other->Commit();
			Last = Told();
			World.Store->EnsureWatched({{.Table = FStoreWorld::Left, .Columns = {"size"}}});
			CHECK(Noted([&]
			{ A = Other->Insert(World.Left, FStoreWorld::Row("f")); }));
			CHECK(!Noted([&]
			{ Other->Update(World.Left, {A}, {{"name", FVal::OfStr("g")}}); }));
			CHECK(Noted([&]
			{ Other->Update(World.Left, {A}, {{"size", FVal::OfInt(4)}}); }));
		});

		Run("storage: which classes the database is worked with has a number, another one once a change of them is saved", [&]
		{
			const FStoreWorld World;
			const std::unique_ptr<IStore> Other = World.Store->Connect();
			// What a transaction that begins now is told.
			const auto Told = [&]
			{
				Other->Begin();
				const int64_t Number = Other->ClassesNumber();
				CHECK_EQ(Number, Other->ClassesNumberNow());
				Other->Commit();
				return Number;
			};
			const int64_t First = Told();
			CHECK(First > 0);
			CHECK_EQ(Told(), First);

			World.Store->Begin();
			const int64_t Second = World.Store->NewClassesNumber("");
			CHECK(Second > 0 && Second != First);
			CHECK_EQ(World.Store->ClassesNumber(), First); // as it was when it began
			CHECK_EQ(Told(), First);                       // not before it is saved
			World.Store->Commit();
			CHECK_EQ(Told(), Second);

			World.Store->Begin();
			CHECK(World.Store->NewClassesNumber("") != Second);
			World.Store->Rollback();
			CHECK_EQ(Told(), Second);
			World.Store->Begin(); // and what was taken back is not saved with the next
			World.Store->Commit();
			CHECK_EQ(Told(), Second);

			World.Store->BeginBeside(); // it is told nothing
			CHECK_EQ(World.Store->ClassesNumber(), 0);
			CHECK(World.Store->ChangesNoted().empty());
			CHECK_EQ(World.Store->ClassesNumberNow(), Second);
			World.Store->Rollback();
		});

		Run("storage: a transaction that begins while another changes the classes waits for it and is told of the new ones; one that may not wait so long is refused, and its connection goes on", [&]
		{
			if (!OnPostgres())
			{
				Skip("in memory nobody can keep the classes to themselves");
				return;
			}
			const FStoreWorld World;
			const std::string Schema = World.Where.substr(9, World.Where.find(']') - 9);
			FPostgresConnection Alone(Program().Postgres);
			const FSql Table = Alone.QuotedName(Schema) + ".strata_classes";
			const auto Take = [&]
			{ Alone.RunStatement("BEGIN; LOCK TABLE " + Table + " IN ACCESS EXCLUSIVE MODE", "keeping the classes alone"); };
			// Also where a transaction goes on seeing what was there when it first looked: the wait is not to be such a look.
			for (const char* Also : {"", R"( options='-c default_transaction_isolation=repeatable\\ read')"})
			{
				const std::unique_ptr<IStore> Waits = MakeStore(World.Where + Also);
				Take();
				std::atomic<int64_t> Told = 0;
				std::thread Beside([&]
				{
					Waits->Begin();
					Told = Waits->ClassesNumber();
					Waits->Commit();
				});
				CHECK(Becomes([&]
				{ return SomeoneWaitsForALock(World.Where); }));
				CHECK_EQ(Told.load(), 0);
				const int64_t Now = AnyClassesNumber();
				Alone.RunStatement("UPDATE " + Table + " SET number = " + FSql::Number(Now) + "; COMMIT", "changing the classes");
				Beside.join();
				CHECK_EQ(Told.load(), Now);
			}

			const std::unique_ptr<IStore> Hurries = MakeStore(World.Where + " options='-c lock_timeout=100'");
			Take();
			CHECK_ERROR("", Hurries->Begin());
			CHECK(Hurries->Alive() && Hurries->Reusable()); // else every connection that waits would be let go, one after the other
			Hurries->BeginBeside();                         // it asks for no share
			Hurries->Rollback();
			Alone.RunStatement("ROLLBACK", "letting the classes go");
			Hurries->Begin();
			CHECK(Hurries->ClassesNumber() > 0);
			Hurries->Rollback();
		});

		Run("storage: one row that is not sure is refused where it is made, and a link between tables can be let go of", [&]
		{
			FStoreWorld World;
			if (!OnPostgres())
			{ // in memory the framework alone looks after links
				World.Store->DropReference(FStoreWorld::Left, "other_id");
				CHECK_EQ(World.Store->Count(World.Left, {}), 0);
				Skip("in memory the framework alone looks after links");
				return;
			}
			World.Store->Begin();
			CHECK_ERROR("This points to a record that is not there", World.Store->Insert(World.Left, FStoreWorld::Row("lost", 987654)));
			World.Store->Rollback();
			World.Store->Begin();
			World.Store->BeginBatch(); // every row may wait from here, until the transaction is over
			World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("kept"));
			World.Store->Commit();
			World.Store->Begin();
			CHECK_ERROR("This points to a record that is not there", World.Store->Insert(World.Left, FStoreWorld::Row("lost", 987654)));
			World.Store->Rollback();
			World.Store->DropReference(FStoreWorld::Left, "other_id");
			World.Store->DropReference(FStoreWorld::Left, "other_id"); // there is none any more
			World.Store->Begin();
			World.Store->Insert(FStoreWorld::Left, FStoreWorld::Row("lost", 987654));
			World.Store->Commit();
			World.Store->Begin();
			CHECK_EQ(World.Rows(World.Left), (FStrings{"kept", "lost>987654"}));
			World.Store->Commit();
		});

		Run("storage: a column that was deleted, alone or with its table, and comes back as another kind takes values of the new kind", [&]
		{
			FStoreWorld const World;
			const auto Dated = [](uint32_t Type, int64_t Value)
			{
				FVal Out;
				Out.Type = Type;
				Out.IntValue = Value;
				return Out;
			};
			constexpr int64_t Noon = ((int64_t{20000} * 24) + 12) * 3600 * 1000000;
			for (const std::string Table : {"dated_alone", "dated_whole"})
			{
				World.Store->EnsureTable(Table, {{.Name = "at", .Type = ST_F_DATE, .bRequired = false, .Digits = -1, .Formerly = {}}});
				World.Store->Begin();
				World.Store->Insert(Table, {{"at", Dated(ST_DATE, 20000)}}, World.Sure);
				World.Store->DeleteStored(Table == "dated_whole" ? FStoredParts{.Tables = {Table}, .Columns = {}} : FStoredParts{.Tables = {}, .Columns = {{Table, "at"}}});
				World.Store->Commit();
				World.Store->Connect()->EnsureTable(Table, {{.Name = "at", .Type = ST_F_DATETIME, .bRequired = false, .Digits = -1, .Formerly = {}}}); // another connection brings it back
				World.Store->Begin();
				const st_id Id = World.Store->Insert(Table, {{"at", Dated(ST_DATETIME, Noon)}}, World.Sure);
				CHECK_EQ(World.Store->Read(Table, {Id}, {"at"}).at(0).at(0).IntValue, Noon);
				World.Store->Commit();
			}
		});

		Run("storage: a name another table holds takes a tag from its table and column, and stays within 63 bytes", [&]
		{
			CHECK_EQ(OdooIndexName("sale_order", "line_partner_id", false), "sale_order_line_partner_id_idx");
			CHECK_EQ(OdooIndexName("t", "name", true), "t_name_part_idx");
			CHECK_EQ(OdooRuleName("sale_order", "line_partner_id"), "sale_order_line_partner_id");
			const std::string Base = "sale_order_line_partner_id_idx";
			const std::string FirstKey = IndexClashKey("sale_order", "line_partner_id");
			const std::string SecondKey = IndexClashKey("sale_order_line", "partner_id");
			CHECK(FirstKey != SecondKey); // the names cut to one still tell the two tables apart
			CHECK_EQ(RuleClashKey("sale_order", "sale_order_line_partner_id"), "sale_order.rule.sale_order_line_partner_id");
			CHECK_EQ(ClashingName(Base, FirstKey, 0), Base);
			const std::string First = ClashingName(Base, FirstKey, 1);
			const std::string Second = ClashingName(Base, SecondKey, 1);
			CHECK(First.starts_with(Base + "_") && Second.starts_with(Base + "_"));
			CHECK(First != Second);
			CHECK_EQ(First.size(), Base.size() + 9);          // "_" and the eight hex digits
			CHECK_EQ(ClashingName(Base, FirstKey, 1), First); // the same table and column always get the same name
			CHECK(ClashingName(Base, FirstKey, 2) != First);  // another where that one is taken too
			const std::string Long(63, 'x');
			const std::string Cut = ClashingName(Long, FirstKey, 1);
			CHECK_EQ(Cut.size(), size_t{63}); // the readable start and a tag, never over 63 bytes
			CHECK(Cut != Long && Cut.starts_with(std::string(54, 'x')));
		});

		Run("storage: an index over some rows refuses nothing, is made again when it says something else and goes when no longer asked for; a key counts no value as a value", [&]
		{
			const std::string Where = Storage("ruleindex");
			const std::unique_ptr<IStore> Store = MakeStore(Where);
			Store->EnsureTable("idx_move", {{.Name = "product", .Type = ST_F_INT, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "lot", .Type = ST_F_INT, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "state", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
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
				FStoreConstraint Made{.Name = "idx_move_open", .Columns = {"product", "lot"}, .Check = {}, .Among = std::move(Among)};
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
			CHECK(Store->EnsureConstraints("idx_move", {Index({StateIsNot("done")})}).at(0).Name == "idx_move_open");
			const FStrings Made = OnPostgres() ? StoredIndexes(Where, "idx_move") : FStrings();
			CHECK(Store->EnsureConstraints("idx_move", {Index({StateIsNot("done")})}).at(0).Name == "idx_move_open"); // asked again, as at each start:
			CHECK(Made == (OnPostgres() ? StoredIndexes(Where, "idx_move") : FStrings()));                            // the same index, under its name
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
			// Kept from the highest down in one of its columns: made anew, for it says something else.
			FStoreConstraint Falling = Index({StateIsNot("cancel")});
			Falling.Falling = {"product"};
			Store->EnsureConstraints("idx_move", {Falling});
			if (OnPostgres())
			{
				CHECK_EQ(Says(), (FStrings{" USING btree (lot)", " USING btree (product DESC, lot) WHERE (state <> 'cancel'::text)", " USING btree (id)"}));
			}
			Store->EnsureConstraints("idx_move", {});
			if (OnPostgres())
			{
				CHECK_EQ(Says(), (FStrings{" USING btree (lot)", " USING btree (id)"}));
			}
			// A key: two rows without a lot are alike; a plain unique rule of the same name before it is swapped for it.
			Store->EnsureTable("idx_quant", {{.Name = "product", .Type = ST_F_INT, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "lot", .Type = ST_F_INT, .bRequired = false, .Digits = -1, .Formerly = {}}});
			Store->EnsureConstraints("idx_quant", {{.Name = "idx_quant_key", .Columns = {"product", "lot"}, .Check = {}}});
			Store->Begin();
			Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}});
			Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}}); // a plain rule: no value clashes with none
			Store->Rollback();
			FStoreConstraint Key{.Name = "idx_quant_key", .Columns = {"product", "lot"}, .Check = {}};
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
			FStoreConstraint IndexInstead{.Name = "idx_quant_key", .Columns = {"product", "lot"}, .Check = {}};
			IndexInstead.bIndexOnly = true;
			Store->EnsureConstraints("idx_quant", {IndexInstead});
			Store->Begin();
			Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}});
			Store->Insert("idx_quant", {{"product", FVal::OfInt(1)}});
			Store->Rollback();
			if (OnPostgres())
			{
				CHECK(StoredRules(Where, "idx_quant").empty());
				CHECK_EQ(StoredIndexes(Where, "idx_quant").size(), size_t{2});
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
				Store->EnsureTable(Table, {{.Name = "code", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
			}
			const std::string Base = "rule_order_line_code";
			const std::vector<FStoreConstraint> First = Store->EnsureConstraints("rule_order", {{.Name = Base, .Columns = {"code"}, .Check = {}}});
			const std::vector<FStoreConstraint> Second = Store->EnsureConstraints("rule_order_line", {{.Name = Base, .Columns = {"code"}, .Check = {}}});
			CHECK_EQ(First.at(0).Name, Base);
			CHECK(Second.at(0).Name != Base && Second.at(0).Name.starts_with(Base + "_"));
			// A later look asks for the Odoo names again and keeps the ones the rules were given.
			CHECK_EQ(Store->EnsureConstraints("rule_order", {{Base, {"code"}, {}}}).at(0).Name, Base);
			CHECK_EQ(Store->EnsureConstraints("rule_order_line", {{Base, {"code"}, {}}}).at(0).Name, Second.at(0).Name);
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
				CHECK_EQ(StoredRules(Where, "rule_order_line"), (FStrings{Second.at(0).Name}));
			}
			// Two check rules, which PostgreSQL keeps apart from an index, take two names as well and both hold.
			FStoreTerm NotBad;
			NotBad.Column = "code";
			NotBad.OperatorCode = ST_NE;
			NotBad.Value = FVal::OfStr("bad");
			const std::string CheckBase = "rule_order_line_check";
			const std::vector<FStoreConstraint> CheckFirst = Store->EnsureConstraints("rule_order", {{.Name = CheckBase, .Columns = {}, .Check = {NotBad}}});
			const std::vector<FStoreConstraint> CheckSecond = Store->EnsureConstraints("rule_order_line", {{.Name = CheckBase, .Columns = {}, .Check = {NotBad}}});
			CHECK_EQ(CheckFirst.at(0).Name, CheckBase);
			CHECK(CheckSecond.at(0).Name != CheckBase && CheckSecond.at(0).Name.starts_with(CheckBase + "_"));
			for (const char* Table : {"rule_order", "rule_order_line"})
			{
				Store->Begin();
				CHECK_ERROR("A value is not one that is allowed here", Store->Insert(Table, {{"code", FVal::OfStr("bad")}}));
				Store->Rollback();
			}
			if (OnPostgres())
			{
				CHECK_EQ(StoredRules(Where, "rule_order"), (FStrings{CheckBase}));
				CHECK_EQ(StoredRules(Where, "rule_order_line"), (FStrings{CheckSecond.at(0).Name}));
			}
			// The tagged name stays once the other table's rule (and with it the clash) is gone.
			Store->EnsureConstraints("rule_order", {});
			CHECK_EQ(Store->EnsureConstraints("rule_order_line", {{CheckBase, {}, {NotBad}}}).at(0).Name, CheckSecond.at(0).Name);
			if (OnPostgres())
			{
				CHECK_EQ(StoredRules(Where, "rule_order_line"), (FStrings{CheckSecond.at(0).Name}));
			}
		});

		Run("storage: a rule and an index of another table get apart names when their Odoo names meet", [&]
		{
			if (!OnPostgres())
			{
				Skip("only PostgreSQL keeps the names of indexes");
				return;
			}
			const std::string Base = "mix_order_line_code_idx";
			{ // A check rule holds the name a later index on another table would take.
				const std::string Where = Storage("mixrule");
				const std::unique_ptr<IStore> Store = MakeStore(Where);
				for (const char* Table : {"mix_order", "mix_order_line"})
				{
					Store->EnsureTable(Table, {{.Name = "code", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "line_code", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
				}
				FStoreTerm NotBad;
				NotBad.Column = "code";
				NotBad.OperatorCode = ST_NE;
				NotBad.Value = FVal::OfStr("bad");
				Store->EnsureConstraints("mix_order", {{.Name = Base, .Columns = {}, .Check = {NotBad}}});
				Store->EnsureIndex("mix_order_line", "code", false);
				const FStrings Indexes = StoredIndexNames(Where, "mix_order_line", "code");
				CHECK(Indexes.size() == 1 && Indexes.at(0) != Base && Indexes.at(0).starts_with(Base + "_"));
				CHECK_EQ(StoredRules(Where, "mix_order"), (FStrings{Base}));
			}
			{ // An index holds the name a later rule on another table would take.
				const std::string Where = Storage("mixindex");
				const std::unique_ptr<IStore> Store = MakeStore(Where);
				for (const char* Table : {"mix_order", "mix_order_line"})
				{
					Store->EnsureTable(Table, {{.Name = "code", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "line_code", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
				}
				Store->EnsureIndex("mix_order", "line_code", false);
				const std::vector<FStoreConstraint> Rule = Store->EnsureConstraints("mix_order_line", {{.Name = Base, .Columns = {"code"}, .Check = {}}});
				CHECK(Rule.at(0).Name != Base && Rule.at(0).Name.starts_with(Base + "_"));
				CHECK_EQ(StoredRules(Where, "mix_order_line"), (FStrings{Rule.at(0).Name}));
				CHECK_EQ(StoredIndexNames(Where, "mix_order", "line_code"), (FStrings{Base}));
			}
			{ // An index keeps the tagged name once the table that held the Odoo name is gone.
				const std::string Where = Storage("mixagain");
				const std::unique_ptr<IStore> Store = MakeStore(Where);
				for (const char* Table : {"mix_order", "mix_order_line"})
				{
					Store->EnsureTable(Table, {{.Name = "code", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}, {.Name = "line_code", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
				}
				Store->EnsureIndex("mix_order", "line_code", false);
				Store->EnsureIndex("mix_order_line", "code", false);
				const FStrings Before = StoredIndexNames(Where, "mix_order_line", "code");
				CHECK(Before.size() == 1 && Before.at(0) != Base && Before.at(0).starts_with(Base + "_"));
				Store->DeleteStored(FStoredParts{.Tables = {"mix_order"}, .Columns = {}});
				Store->EnsureIndex("mix_order_line", "code", false);
				CHECK_EQ(StoredIndexNames(Where, "mix_order_line", "code"), Before);
			}
		});

		Run("storage: a name kept in one storage is free in another, also in another schema of the same database", []
		{
			const std::unique_ptr<IStore> Ours = MakeStore(Storage("keepours"));
			const std::unique_ptr<IStore> Theirs = MakeStore(Storage("keeptheirs"));
			Ours->LockKey("the same name");
			std::atomic<bool> bKept = false;
			std::thread Keeping([&]
			{
				Theirs->LockKey("the same name");
				bKept = true;
			});
			for (int Waited = 0; !bKept && Waited < 600; ++Waited) // a minute at the most: were they one lock, it would wait for ours
			{
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			}
			CHECK(bKept);
			Ours->Rollback();
			Keeping.join();
			Theirs->Rollback();
		});

		Run("storage: in memory, who has let go of a row, of all theirs or of one, and is back for one of those who waited for it waits in turn, and is not refused (418)", []
		{
			const std::unique_ptr<IStore> First = MakeMemoryStore();
			const std::unique_ptr<IStore> Second = MakeMemoryStore(); // only who is meant: no row of theirs is touched
			const auto BackFor = [&](const std::function<void(FMemoryRowLocks&)>& LetGoOfIt)
			{
				FMemoryRowLocks Locks;
				std::mutex StoreMutex;
				bool bSecondHasOne = false;
				std::unique_lock<std::mutex> Lock(StoreMutex);
				Locks.Take(Lock, "row", 1, First.get(), std::nullopt);
				Locks.Take(Lock, "row", 3, First.get(), std::nullopt); // kept to the end
				std::thread Other([&]
				{
					std::unique_lock<std::mutex> Own(StoreMutex);
					Locks.Take(Own, "row", 2, Second.get(), std::nullopt);
					bSecondHasOne = true;
					Locks.Take(Own, "row", 1, Second.get(), std::nullopt); // the lock is let go of only once it waits here
					Locks.LetGo(Second.get());
				});
				while (!bSecondHasOne)
				{
					Lock.unlock();
					std::this_thread::yield();
					Lock.lock();
				}
				std::string Refused;
				LetGoOfIt(Locks);
				try
				{ // the other thread has had no moment to wake
					Locks.Take(Lock, "row", 2, First.get(), std::nullopt);
				}
				catch (const FError& Problem)
				{
					Refused = Problem.what();
				}
				Locks.LetGo(First.get());
				Lock.unlock();
				Other.join();
				return Refused;
			};
			CHECK_EQ(BackFor([&](FMemoryRowLocks& Locks)
			{ Locks.LetGo(First.get()); }),
			         std::string());
			CHECK_EQ(BackFor([](FMemoryRowLocks& Locks)
			{ Locks.LetGoOfOne("row", 1); }),
			         std::string()); // taken back to a step
		});
	}

	// The storage of several servers of one database, and what each asks of their list (src/swarm).
	struct FServersStored
	{
		const std::string Where;
		const std::unique_ptr<IStore> One = MakeStore(Where);
		const std::unique_ptr<IStore> Two = One->Connect();

		explicit FServersStored(std::string InWhere = Storage("servers"))
			: Where(std::move(InWhere))
		{
			EndServersIdleAfter(0); // however busy the computer is, none is ended for it
		}
		FServersStored(const FServersStored&) = delete;
		FServersStored& operator=(const FServersStored&) = delete;
		FServersStored(FServersStored&&) = delete;
		FServersStored& operator=(FServersStored&&) = delete;
		~FServersStored() = default;
		[[nodiscard]] FStrings Listed() const
		{
			return ServersListed(Where, *One);
		}
		static void Join(IStore& Store, const std::string& Mark)
		{
			InTransactionOf(Store, [&](IStore& Own)
			{ Own.JoinServers(Mark); });
		}
		static void Leave(IStore& Store, const std::string& Mark)
		{
			InTransactionOf(Store, [&](IStore& Own)
			{ Own.LeaveServers(Mark); });
		}
		static bool Beat(IStore& Store, const std::string& Mark)
		{
			bool bThere = false;
			InTransactionOf(Store, [&](IStore& Own)
			{ bThere = Own.BeatAsServer(Mark); });
			return bThere;
		}
		static bool Hold(IStore& Store, const std::string& Mark)
		{
			bool bFirst = false;
			InTransactionOf(Store, [&](IStore& Own)
			{ bFirst = Own.HoldFirstPlace(Mark); });
			return bFirst;
		}
		// Takes out whoever is silent for an hour.
		static void RemoveSilent(IStore& Store)
		{
			InTransactionOf(Store, [](IStore& Own)
			{ Own.RemoveSilentServers(AnHour.count()); });
		}
	};

	void ServerListTests()
	{
		using FServers = FServersStored;
		Run("storage: of the servers of a database the first that came is the Dom, and the next once it left", []
		{
			const FServers World;
			IStore& One = *World.One;
			IStore& Two = *World.Two;
			CHECK(!FServers::Hold(One, "one") && !FServers::Beat(One, "one")); // nobody is there
			FServers::Join(One, "one");
			FServers::Join(Two, "two");
			CHECK(!FServers::Hold(Two, "two") && FServers::Hold(One, "one") && FServers::Beat(Two, "two") && !FServers::Hold(Two, "two"));
			One.Begin();
			One.JoinServers("three");
			CHECK(One.BeatAsServer("three"));
			One.LeaveServers("one");
			One.Rollback();
			CHECK_EQ(World.Listed(), (FStrings{"one", "two"}));
			FServers::Leave(One, "one");
			CHECK(!FServers::Hold(One, "one") && !FServers::Beat(One, "one") && FServers::Hold(Two, "two"));
			FServers::Join(One, "one");
			CHECK_EQ(World.Listed(), (FStrings{"two", "one"}));
			FServers::Leave(One, "one");
			FServers::Leave(Two, "two");
			CHECK(World.Listed().empty());
			FServers::Join(Two, "two");
			CHECK(FServers::Hold(Two, "two"));
		});
		Run("storage: a server that is silent, or whose last beat is far ahead, is taken out, the next is the Dom then, and it comes back as the last Sub", []
		{
			const FServers World;
			IStore& One = *World.One;
			for (const char* const Mark : {"silent", "ahead", "late", "soon", "beats", "holds"})
			{
				FServers::Join(One, Mark);
			}
			const auto Set = [&](const char* Mark, int SecondsAgo)
			{ SetLastBeat(World.Where, One, Mark, SecondsAgo); };
			Set("silent", TwoHours);
			Set("ahead", -TwoHours);
			Set("late", 600);
			Set("soon", -600);
			Set("beats", TwoHours);
			CHECK(FServers::Beat(One, "beats"));
			FServers::RemoveSilent(*World.Two);
			CHECK_EQ(World.Listed(), (FStrings{"late", "soon", "beats", "holds"}));
			CHECK(!FServers::Hold(One, "silent") && !FServers::Beat(One, "silent") && FServers::Hold(One, "late"));
			FServers::Join(One, "silent anew");
			CHECK_EQ(World.Listed(), (FStrings{"late", "soon", "beats", "holds", "silent anew"}));
			// Who was told that it is the Dom lives, too.
			Set("late", TwoHours);
			CHECK(FServers::Hold(One, "late"));
			FServers::RemoveSilent(*World.Two);
			CHECK_EQ(World.Listed().size(), size_t{5});
		});
		Run("storage: a Dom held by an open transaction is not taken out though it is silent, nobody else is it, and it goes on afterwards", []
		{
			for (const bool bSaves : {true, false})
			{
				const FServers World;
				IStore& One = *World.One;
				IStore& Two = *World.Two;
				FServers::Join(One, "one");
				FServers::Join(Two, "two");
				SetLastBeat(World.Where, One, "one", TwoHours);
				One.Begin();
				CHECK(One.HoldFirstPlace("one"));
				FServers::RemoveSilent(Two);
				CHECK(!FServers::Hold(Two, "two"));
				if (bSaves)
				{
					One.Commit();
					FServers::RemoveSilent(Two); // its beat was saved with it
				}
				else
				{
					One.Rollback();
				}
				CHECK_EQ(World.Listed(), (FStrings{"one", "two"}));
				CHECK(!FServers::Hold(Two, "two") && FServers::Hold(One, "one"));
				if (!bSaves)
				{
					SetLastBeat(World.Where, One, "one", TwoHours);
					FServers::RemoveSilent(Two); // free again, and silent
					CHECK(FServers::Hold(Two, "two"));
				}
			}
		});
	}

	// What only PostgreSQL does: in memory whoever joins waits for nobody, no transaction is ended for standing still, and none
	// goes by what stood when it began.
	void ServerListOnPostgresTests()
	{
		using FServers = FServersStored;
		Run("storage: whoever joins the servers waits for the Dom that plans", []
		{
			if (!OnPostgres())
			{
				Skip("only there it waits");
				return;
			}
			const FServers World;
			FServers::Join(*World.One, "one");
			World.One->Begin();
			CHECK(World.One->HoldFirstPlace("one"));
			std::jthread Joining([&]
			{ FServers::Join(*World.Two, "two"); });
			CHECK(Becomes([&]
			{ return SomeoneWaitsForALock(World.Where); }));
			CHECK_EQ(World.Listed(), FStrings{"one"});
			World.One->Commit();
			Joining.join();
			CHECK_EQ(World.Listed(), (FStrings{"one", "two"}));
		});
		Run("storage: there are never two Doms among the servers, also in a database whose transactions go by what stood when they began", []
		{
			if (!OnPostgres())
			{
				Skip("only there a transaction can");
				return;
			}
			const FServers World(Storage("servers") + " options='-c default_transaction_isolation=repeatable\\\\ read'");
			const std::unique_ptr<IStore> Third = World.One->Connect();
			const std::unique_ptr<IStore> Last = World.One->Connect();
			FServers::Join(*World.One, "one");
			Last->Begin(); // when there is only the first
			FServers::Join(*World.Two, "two");
			FServers::Join(*Third, "three");
			FServers::Leave(*World.One, "one");
			FServers::Leave(*World.Two, "two");
			Third->Begin(); // when there is only the third
			Last->JoinServers("last");
			Last->Commit();
			CHECK_EQ(World.Listed(), (FStrings{"three", "last"}));
			CHECK(Third->HoldFirstPlace("three"));
			CHECK(!FServers::Hold(*Last, "last"));
			Third->Commit();
		});
		Run("storage: when a server beat, and who is silent, goes by the moment it is said, not by when the transaction began", []
		{
			if (!OnPostgres())
			{
				Skip("only there a transaction has a time of its own");
				return;
			}
			const FServers World;
			IStore& One = *World.One;
			FAskedBeside Beside(World.Where);
			const auto CheckBeatsAfterBeginning = [&](const std::function<void(IStore&)>& Work)
			{
				One.Begin();
				const int64_t Then = One.ClockMicros(); // later than the transaction's own time
				Work(One);
				One.Commit();
				CHECK(Beside.LastBeat("one") >= Then);
			};
			CheckBeatsAfterBeginning([](IStore& Own)
			{ Own.JoinServers("one"); });
			CheckBeatsAfterBeginning([](IStore& Own)
			{ CHECK(Own.BeatAsServer("one")); });
			CheckBeatsAfterBeginning([](IStore& Own)
			{ CHECK(Own.HoldFirstPlace("one")); });
			World.Two->Begin();
			SetLastBeat(World.Where, One, "one", 0);
			std::this_thread::sleep_for(std::chrono::milliseconds(300));
			World.Two->RemoveSilentServers(200);
			World.Two->Commit();
			CHECK(World.Listed().empty());
		});
		Run("storage: PostgreSQL ends a transaction on the list of servers, or on the wrong passwords, that stands still, whichever it is, and takes back what it did", []
		{
			if (!OnPostgres())
			{
				Skip("only there it is ended");
				return;
			}
			const FServers World;
			FServers::Join(*World.One, "one");
			FServers::Join(*World.One, "two");
			SetLastBeat(World.Where, *World.One, "two", TwoHours);
			InTransactionOf(*World.One, [](IStore& Own)
			{ Own.CountWrongPasswords({{.Key = "wrong", .At = 1000}}); });
			EndServersIdleAfter(500);
			std::vector<std::function<void(IStore&)>> Each;
			Each.emplace_back([](IStore& Own)
			{ Own.JoinServers("three"); });
			Each.emplace_back([](IStore& Own)
			{ (void)Own.BeatAsServer("two"); });
			Each.emplace_back([](IStore& Own)
			{ (void)Own.HoldFirstPlace("one"); });
			Each.emplace_back([](IStore& Own)
			{ Own.RemoveSilentServers(AnHour.count()); });
			Each.emplace_back([](IStore& Own)
			{ Own.LeaveServers("one"); });
			Each.emplace_back([](IStore& Own)
			{ Own.CountWrongPasswords({{.Key = "wrong", .At = 1000}}); });
			Each.emplace_back([](IStore& Own)
			{ Own.EndAttempt("wrong", 1000, true); });
			Each.emplace_back([](IStore& Own)
			{ Own.HoldWrongPasswords("wrong"); });
			Each.emplace_back([](IStore& Own)
			{ Own.ForgetWrongPasswords(2000); });
			for (const std::function<void(IStore&)>& Work : Each)
			{
				std::unique_ptr<IStore> Frozen;
				// A computer may be so busy that it is ended before it has done anything: then once more.
				CHECK(Becomes([&]
				{
					try
					{
						Frozen = World.One->Connect();
						Frozen->Begin();
						Work(*Frozen);
						return true;
					}
					catch (const FError&)
					{
						return false;
					}
				}));
				CHECK(Becomes([&]
				{ return HowManyStandStill(World.Where) == 0; }));
				CHECK_ERROR("", Frozen->Commit());
				CHECK_EQ(World.Listed(), (FStrings{"one", "two"}));
				InTransactionOf(*World.One, [](IStore& Own)
				{ CHECK_EQ(Own.LoadWrongPasswords({{.Key = "wrong"}}).at(0).Wrong, 1.0); });
			}
			EndServersIdleAfter(0);
			FServers::RemoveSilent(*World.One);
			CHECK_EQ(World.Listed(), FStrings{"one"}); // no beat of the second was saved either
		});
	}

	// Wrong passwords as several servers count them in one storage (src/login/LoginSlowdown.h).
	struct FWrongStored
	{
		FWrongStored() = default;
		FWrongStored(const FWrongStored&) = delete;
		FWrongStored& operator=(const FWrongStored&) = delete;
		FWrongStored(FWrongStored&&) = delete;
		FWrongStored& operator=(FWrongStored&&) = delete;
		~FWrongStored() = default;

		FServersStored Servers{};

		static void Count(IStore& Store, const std::vector<FWrongKey>& Keys)
		{
			InTransactionOf(Store, [&](IStore& Own)
			{ Own.CountWrongPasswords(Keys); });
		}
		// What is kept for these keys, as "<wrong> at <moment>", in the order they are asked for; "0 at 0" for none.
		[[nodiscard]] FStrings Kept(const FStrings& Keys) const
		{
			std::vector<FWrongKey> Asked;
			for (const std::string& One : Keys)
			{
				Asked.push_back({.Key = One});
			}
			FStrings Out;
			InTransactionOf(*Servers.One, [&](IStore& Own)
			{
				for (const FWrongKept& One : Own.LoadWrongPasswords(Asked))
				{
					Out.push_back(FJsonDoc(One.Wrong).dump() + " at " + FJsonDoc(One.At).dump());
				}
			});
			return Out;
		}
	};

	// Who waits for whom at the wrong passwords.
	void WrongPasswordLockTests()
	{
		Run("storage: two attempts at one key that end at the same moment are both taken off", []
		{
			const FWrongStored World;
			IStore& One = *World.Servers.One;
			const std::unique_ptr<IStore> Third = One.Connect();
			InTransactionOf(One, [](IStore& Own)
			{
				Own.HoldWrongPasswords("key");
				Own.NoteAttempts("key", {1000, 1001}, 1001);
			});
			One.Begin();
			One.HoldWrongPasswords("key");
			{
				std::vector<std::jthread> Ending;
				for (const auto& [Each, Started] : {std::pair(World.Servers.Two.get(), 1000.0), std::pair(Third.get(), 1001.0)})
				{
					Ending.emplace_back([Own = Each, Moment = Started]
					{
						InTransactionOf(*Own, [Moment](IStore& Store)
						{ Store.EndAttempt("key", Moment, false); });
					});
				}
				CHECK(Becomes([&]
				{ return HowManyWaitForALock(World.Servers.Where) == 2; }));
				One.Commit();
			}
			InTransactionOf(One, [](IStore& Own)
			{ CHECK_EQ(Own.Count("strata_wrong_password", {}), int64_t{0}); });
		});
		Run("storage: a server that starts does not wait for whoever reads the wrong passwords, as a copy being made does", []
		{
			const FWrongStored World;
			IStore& Reads = *World.Servers.One;
			Reads.Begin();
			(void)Reads.LoadWrongPasswords({{.Key = "key"}});
			std::atomic<bool> bStarted = false;
			{
				const std::jthread Starting([&]
				{
					const std::unique_ptr<IStore> Started = MakeStore(World.Servers.Where);
					bStarted = Started != nullptr;
				});
				CHECK(Becomes([&]
				{ return bStarted || SomeoneWaitsForALock(World.Servers.Where); }));
				CHECK(bStarted.load());
				Reads.Rollback();
			}
		});
	}

	void WrongPasswordTests()
	{
		Run("storage: wrong passwords are added to what is left of those before them, up to the most of each key, and the latest moment stands", []
		{
			const FWrongStored World;
			IStore& One = *World.Servers.One;
			const auto Count = [&](double At)
			{ FWrongStored::Count(One, {{.Key = "place", .At = At, .PerSecond = 0.25, .Most = 3}, {.Key = "login", .At = At}}); };
			CHECK_EQ(World.Kept({"login", "place"}), (FStrings{"0.0 at 0.0", "0.0 at 0.0"}));
			Count(1000);
			Count(1002);
			CHECK_EQ(World.Kept({"place", "nobody", "login"}), (FStrings{"1.5 at 1002.0", "0.0 at 0.0", "2.0 at 1002.0"}));
			Count(1001); // from before the last: nothing is worked off, and the moment does not go back
			CHECK_EQ(World.Kept({"place", "login"}), (FStrings{"2.5 at 1002.0", "3.0 at 1002.0"}));
			Count(1002);
			CHECK_EQ(World.Kept({"place", "login"}), (FStrings{"3.0 at 1002.0", "4.0 at 1002.0"}));
			Count(1102); // all of the place's are worked off, and not more than all
			CHECK_EQ(World.Kept({"place", "login"}), (FStrings{"1.0 at 1102.0", "5.0 at 1102.0"}));
			Count(2002); // a quarter of an hour later, and not more
			CHECK_EQ(World.Kept({"login"}), FStrings{"6.0 at 2002.0"});
			Count(2902.5); // more
			CHECK_EQ(World.Kept({"login"}), FStrings{"1.0 at 2902.5"});
			Count(2002.5); // the clock was put back, and not by more than a quarter of an hour
			CHECK_EQ(World.Kept({"login"}), FStrings{"2.0 at 2902.5"});
			Count(2002); // by more: what was counted before is over, and the moment is the one it is now
			CHECK_EQ(World.Kept({"place", "login"}), (FStrings{"1.0 at 2002.0", "1.0 at 2002.0"}));
		});
		Run("storage: wrong passwords are forgotten for one key, or all from before a moment, and none that is taken back is counted", []
		{
			const FWrongStored World;
			IStore& One = *World.Servers.One;
			FWrongStored::Count(One, {{.Key = "one", .At = 1000}, {.Key = "two", .At = 1001}, {.Key = "three", .At = 1002}});
			One.Begin();
			One.CountWrongPasswords({{.Key = "one", .At = 1000}, {.Key = "four", .At = 1000}});
			One.Rollback();
			InTransactionOf(*World.Servers.Two, [](IStore& Own)
			{ Own.ForgetWrongPasswords(1001); });
			CHECK_EQ(World.Kept({"one", "two", "three", "four"}), (FStrings{"0.0 at 0.0", "1.0 at 1001.0", "1.0 at 1002.0", "0.0 at 0.0"}));
			InTransactionOf(One, [](IStore& Own)
			{
				Own.EndAttempt("two", 1001, true);
				Own.EndAttempt("nobody", 1001, true);
			});
			CHECK_EQ(World.Kept({"two", "three"}), (FStrings{"0.0 at 0.0", "1.0 at 1002.0"}));
		});
		Run("storage: attempts under way are kept by their moments beside the wrong passwords of their key, each end takes off its own alone, and a key with neither goes", []
		{
			const FWrongStored World;
			IStore& One = *World.Servers.One;
			const auto Does = [&](const std::function<void(IStore&)>& Work)
			{ InTransactionOf(One, Work); };
			const auto Arrives = [&](const std::vector<double>& UnderWay, double Starts)
			{
				Does([&](IStore& Own)
				{
					Own.HoldWrongPasswords("key");
					Own.NoteAttempts("key", UnderWay, Starts);
				});
			};
			const auto Ends = [&](double Started, bool bForget)
			{
				Does([&](IStore& Own)
				{ Own.EndAttempt("key", Started, bForget); });
			};
			// "<wrong>, [<under way>] until <moment>" of the key, or "no row".
			const auto Stands = [&]
			{
				std::string Out;
				Does([&](IStore& Own)
				{
					const FWrongKept Kept = Own.LoadWrongPasswords({{.Key = "key"}}).front();
					Out = Own.Count("strata_wrong_password", {}) == 0 ? "no row" : FJsonDoc(Kept.Wrong).dump() + ", " + FJsonDoc(Kept.UnderWay).dump() + " until " + FJsonDoc(Kept.Starts).dump();
				});
				return Out;
			};
			const double Uneven = 1767243599.0000012; // a moment as the clock gives it: it is found again only if all its digits are kept
			Arrives({1000}, 1000);
			Arrives({1000, Uneven, 1001}, 1001);
			CHECK_EQ(Stands(), "0.0, [1000.0,1767243599.0000012,1001.0] until 1001.0");
			Ends(1002, false); // not among them
			CHECK_EQ(Stands(), "0.0, [1000.0,1767243599.0000012,1001.0] until 1001.0");
			Ends(Uneven, false); // from the middle
			CHECK_EQ(Stands(), "0.0, [1000.0,1001.0] until 1001.0");
			FWrongStored::Count(One, {{.Key = "key", .At = 1000}}); // the first
			CHECK_EQ(Stands(), "1.0, [1001.0] until 1001.0");
			FWrongStored::Count(One, {{.Key = "key", .At = 1000}}); // it is over already
			CHECK_EQ(Stands(), "2.0, [1001.0] until 1001.0");
			Ends(1001, false);
			CHECK_EQ(Stands(), "2.0, [] until 1001.0");
			Ends(1001, false); // none is under way any more
			CHECK_EQ(Stands(), "2.0, [] until 1001.0");
			Arrives({1002, 1003, 1003}, 1003); // two at one moment are two
			Ends(1003, true);
			CHECK_EQ(Stands(), "0.0, [1002.0,1003.0] until 1003.0");
			Ends(1003, false); // the last
			CHECK_EQ(Stands(), "0.0, [1002.0] until 1003.0");
			Ends(1002, false);
			CHECK_EQ(Stands(), "no row");
			Ends(1002, false);
			CHECK_EQ(Stands(), "no row");
			Arrives({1003}, 1003);
			Does([](IStore& Own)
			{ Own.ForgetWrongPasswords(1003); });
			CHECK_EQ(Stands(), "0.0, [1003.0] until 1003.0"); // no wrong one, and its moment is not before that
			Does([](IStore& Own)
			{ Own.ForgetWrongPasswords(1004); });
			CHECK_EQ(Stands(), "no row");
			FWrongStored::Count(One, {{.Key = "key", .At = 1005}}); // the other way about: the wrong one is the later
			Arrives({1002}, 1002);
			Does([](IStore& Own)
			{ Own.ForgetWrongPasswords(1004); });
			CHECK_EQ(Stands(), "1.0, [1002.0] until 1002.0");
			One.Begin();
			One.HoldWrongPasswords("another");
			One.Rollback();
			Ends(1002, true);
			CHECK_EQ(Stands(), "no row");
		});
		Run("storage: wrong passwords counted at the same moment through many connections are all there, whatever order their keys are named in", []
		{
			const FWrongStored World;
			constexpr int Many = 20;
			std::vector<std::unique_ptr<IStore>> Connections;
			for (int Index = 0; Index < Many; ++Index)
			{
				Connections.push_back(World.Servers.One->Connect());
			}
			std::barrier<> Together(Many);
			std::atomic<int> Failed = 0;
			{
				std::vector<std::jthread> Threads;
				for (int Index = 0; Index < Many; ++Index)
				{
					Threads.emplace_back([&, Index]
					{
						std::vector<FWrongKey> Keys{{.Key = "a", .At = 1000}, {.Key = "b", .At = 1000}, {.Key = "c", .At = 1000}};
						if (Index % 2 != 0)
						{
							std::ranges::reverse(Keys);
						}
						try
						{
							IStore& Own = *Connections.at(static_cast<size_t>(Index));
							Together.arrive_and_wait();
							FWrongStored::Count(Own, {{.Key = "same", .At = 1000}});
							FWrongStored::Count(Own, Keys);
						}
						catch (const FError&)
						{
							++Failed;
						}
					});
				}
			}
			CHECK_EQ(Failed.load(), 0);
			CHECK_EQ(World.Kept({"same", "a", "b", "c"}), (FStrings{"20.0 at 1000.0", "20.0 at 1000.0", "20.0 at 1000.0", "20.0 at 1000.0"}));
		});
		WrongPasswordLockTests();
	}

	void ClassesAloneTests()
	{
		Run("storage: while somebody works with the classes nobody gets them alone: nothing is changed, and whoever begins meanwhile is answered", []
		{
			ClassesAloneLimits().OneTry = 40;
			ClassesAloneLimits().Pause = 10;
			const FStoreWorld World;
			const std::unique_ptr<IStore> Works = World.Store->Connect();
			const std::unique_ptr<IStore> Begins = World.Store->Connect();
			Works->Begin();
			const int64_t Number = Works->ClassesNumber();
			CHECK(!World.Store->BeginWithClassesAlone(std::chrono::milliseconds(100)));
			World.Store->Begin(); // its connection goes on
			CHECK_EQ(World.Store->ClassesNumber(), Number);
			World.Add(FStoreWorld::Left, "after it gave up");
			World.Store->Commit();

			// It tries for a moment at a time, and others begin in between; once nobody works with them it has them.
			std::atomic<bool> bGot{false};
			std::thread Tries([&]
			{ bGot = World.Store->BeginWithClassesAlone(std::chrono::minutes(5)); });
			for (int Round = 0; Round < 20; ++Round)
			{
				Begins->Begin();
				CHECK_EQ(Begins->ClassesNumber(), Number);
				Begins->Commit();
			}
			CHECK(!bGot);
			Works->Commit();
			Tries.join();
			CHECK(bGot);
			CHECK_EQ(World.Store->ClassesNumber(), Number);

			// Whoever begins then waits, and is told the number that was saved.
			const int64_t Next = World.Store->NewClassesNumber("");
			std::atomic<int64_t> Told{0};
			std::thread Later([&]
			{
				Begins->Begin();
				Told = Begins->ClassesNumber();
				Begins->Commit();
			});
			CHECK(!OnPostgres() || Becomes([&]
			{ return SomeoneWaitsForALock(World.Where); }));
			CHECK_EQ(Told.load(), int64_t{0});
			World.Store->Commit();
			Later.join();
			CHECK_EQ(Told.load(), Next);
		});

		Run("storage: a table, columns, values copied to a new name, rules, links and the list of apps are as they were once the transaction that made others is taken back", []
		{
			const FStoreWorld World;
			IStore& Store = *World.Store;
			const auto Named = [](const char* Name, std::vector<std::string> Formerly)
			{ return FColumnSpec{.Name = Name, .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = std::move(Formerly)}; };
			// The rule that refuses a row like this; "" when it is taken, and then taken back.
			const auto RefusedBy = [&](const char* Name, int64_t Size)
			{
				std::string Rule;
				Store.Begin();
				try
				{
					Store.Insert(FStoreWorld::Left, {{"name", FVal::OfStr(Name)}, {"size", FVal::OfInt(Size)}}, {});
				}
				catch (const FStoreRefusal& Refusal)
				{
					Rule = Refusal.Rule;
				}
				Store.Rollback();
				return Rule;
			};
			Store.EnsureConstraints(FStoreWorld::Left, {{.Name = "t_name", .Columns = {"name"}, .Check = {}}});
			Store.SaveApps({"base"});
			Store.Begin();
			const st_id Row = Store.Insert(FStoreWorld::Left, {{"name", FVal::OfStr("kept")}, {"size", FVal::OfInt(5)}}, {});
			Store.Commit();
			const auto Before = Store.ColumnSorts();

			Store.Begin();
			Store.EnsureTable("fresh_row", {Named("name", {})});
			CHECK_EQ(Store.EnsureTable(FStoreWorld::Left, {Named("title", {"name"}), Named("more", {})}).size(), size_t{1});
			CHECK_EQ(Store.Read(FStoreWorld::Left, {Row}, {"title"}).at(0).at(0).StringValue, std::string("kept"));
			Store.EnsureRelation({.Table = "left_right_rel", .HolderColumn = "left_id", .LinkedColumn = "right_id"});
			Store.EnsureConstraints(FStoreWorld::Left, {{.Name = "t_size", .Columns = {"size"}, .Check = {}}});
			Store.SaveApps({"base", "another"});
			CHECK(Store.ColumnSorts() != Before);
			Store.Rollback();

			CHECK(Store.ColumnSorts() == Before);
			CHECK_EQ(Store.LoadApps(), FStrings{"base"});
			CHECK_EQ(RefusedBy("kept", 6), std::string("t_name"));
			CHECK_EQ(RefusedBy("other", 5), std::string());
			CHECK_EQ(World.Rows(Store, FStoreWorld::Left), FStrings{"kept"});
			const std::vector<FMovedColumn> Again = Store.EnsureTable(FStoreWorld::Left, {Named("title", {"name"})}); // and is made once more as if never before
			CHECK(Again.size() == 1 && !Again.at(0).bOnlyOldLeft);
		});
	}

	void StorageStoreTestsEach()
	{
		ClassesAloneTests();
		WaitingRowAndColumnTests();
		AskerTests();
		TransactionAndSearchTests();
		SideBySideTests();
		RuleAndRefusalTests();
		ServerListTests();
		ServerListOnPostgresTests();
		WrongPasswordTests();
	}
} // namespace

extern const FArea StorageStoreTests;
constinit const FArea StorageStoreTests("storage", {}, StorageStoreTestsEach);
