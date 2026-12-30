// A column that is made to hold values of another sort (IStore::ChangeColumn), the sorts of the columns there are, and the
// notes of the fields that outlive them: the same of both storages.
#include "Harness.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace Strata;
using namespace Strata::Core;

namespace
{
	constexpr const char* ChangedTable = "changing row"; // quoted wherever it is written
	constexpr const char* ChangedColumn = "size";

	int GWorlds = 0;

	// A table with one column of whole numbers and three rows: 3, nothing, -7.
	struct FChangeWorld
	{
		std::string Where = OnPostgres() ? Storage("columnchange") : "memory:" + std::to_string(++GWorlds); // each its own, found again by its name
		std::unique_ptr<IStore> Store = MakeStore(Where);
		std::vector<st_id> Ids{};

		FChangeWorld() noexcept(false)
		{
			Store->EnsureTable(ChangedTable, {FColumnSpec{.Name = ChangedColumn, .Type = ST_F_INT, .bRequired = false, .Digits = -1, .Formerly = {}}});
			for (const FVal& Value : {FVal::OfInt(3), FVal{}, FVal::OfInt(-7)})
			{
				Ids.push_back(Store->Insert(ChangedTable, {{ChangedColumn, Value}}));
			}
		}
		FChangeWorld(const FChangeWorld&) = delete;
		FChangeWorld& operator=(const FChangeWorld&) = delete;
		FChangeWorld(FChangeWorld&&) = delete;
		FChangeWorld& operator=(FChangeWorld&&) = delete;
		~FChangeWorld() = default;

		static FColumnChange To(uint32_t Type, bool bEmptied = false)
		{
			return {.Table = ChangedTable, .Column = ChangedColumn, .Type = Type, .Digits = -1, .bEmptied = bEmptied};
		}
		void Change(const FColumnChange& What, const std::function<void()>& Check = []() noexcept {}) const
		{
			Store->Begin();
			Store->ChangeColumn(What, Check);
		}
		[[nodiscard]] FStrings Held() const
		{
			FStrings Out;
			for (const std::vector<FVal>& Row : Store->Read(ChangedTable, Ids, {ChangedColumn}))
			{
				Out.push_back(Row.at(0).IsNull() ? "nothing" : std::to_string(Row.at(0).Type) + ":" + Row.at(0).Text());
			}
			return Out;
		}
		[[nodiscard]] EColumnSort Sort() const
		{
			return Store->ColumnSorts().at(ChangedTable).at(ChangedColumn);
		}
	};
	std::string Typed(uint32_t Type, const char* Text)
	{
		return std::to_string(Type) + ":" + Text;
	}

	void ColumnChangeTests()
	{
		Run("storage: whole numbers in a column become texts or numbers with decimals, nothing stays nothing, and a rollback takes it back", []
		{
			const FChangeWorld World;
			const FStrings Before = {Typed(ST_INT, "3"), "nothing", Typed(ST_INT, "-7")};
			CHECK_EQ(World.Held(), Before);
			CHECK(World.Sort() == EColumnSort::Whole);
			World.Store->Insert(ChangedTable, {}); // memory keeps no such column in it at all
			World.Change(FChangeWorld::To(ST_F_CHAR));
			const FStrings Texts = {Typed(ST_STR, "3"), "nothing", Typed(ST_STR, "-7")};
			CHECK_EQ(World.Held(), Texts); // read by a statement the connection had prepared for whole numbers
			CHECK(World.Sort() == EColumnSort::Text);
			World.Store->Rollback();
			CHECK_EQ(MakeStore(World.Where)->Read(ChangedTable, {World.Ids.front()}, {ChangedColumn}).at(0).at(0).IntValue, 3);
			CHECK(MakeStore(World.Where)->ColumnSorts().at(ChangedTable).at(ChangedColumn) == EColumnSort::Whole);
		});

		Run("storage: a changed column keeps its new sort once it is lasting, takes values of it, and is emptied when that is asked", []
		{
			const FChangeWorld World;
			World.Store->UpdateRows(ChangedTable, {ChangedColumn}, World.Ids, {{FVal::OfInt(3)}, {FVal{}}, {FVal::OfInt(-7)}}); // the connection knows the types of the columns from here on
			World.Change(FChangeWorld::To(ST_F_FLOAT));
			World.Store->Commit();
			CHECK(World.Sort() == EColumnSort::Decimal);
			CHECK_EQ(World.Store->Read(ChangedTable, {World.Ids.back()}, {ChangedColumn}).at(0).at(0).Num(), -7.0);
			FVal Half;
			Half.Type = ST_FLOAT;
			Half.FloatValue = 2.5;
			World.Store->UpdateRows(ChangedTable, {ChangedColumn}, {World.Ids.front()}, {{Half}});
			CHECK_EQ(World.Store->Read(ChangedTable, {World.Ids.front()}, {ChangedColumn}).at(0).at(0).Num(), 2.5);
			CHECK(Compare(FVal::OfInt(3), Half) > 0 && Compare(FVal::OfInt(2), Half) < 0 && Compare(Half, FVal::OfInt(3)) < 0); // a whole number beside one with decimals
			World.Change(FChangeWorld::To(ST_F_CHAR, true));
			World.Store->Commit();
			const FStrings Nothing = {"nothing", "nothing", "nothing"};
			CHECK_EQ(World.Held(), Nothing);
		});

		Run("storage: a column is changed only when the check made in its transaction says nothing against it", []
		{
			const FChangeWorld World;
			CHECK_ERROR("not this one", World.Change(FChangeWorld::To(ST_F_CHAR), []
			{ throw FError("not this one"); }));
			World.Store->Rollback();
			CHECK(World.Sort() == EColumnSort::Whole);
			// Without a transaction around it, it has one of its own, which is over with it.
			CHECK_ERROR("nor this one", World.Store->ChangeColumn(FChangeWorld::To(ST_F_CHAR), []
			{ throw FError("nor this one"); }));
			CHECK(LocksHeld(World.Where, ChangedTable).empty());
			World.Store->ChangeColumn(FChangeWorld::To(ST_F_CHAR), []() noexcept {});
			CHECK(MakeStore(World.Where)->ColumnSorts().at(ChangedTable).at(ChangedColumn) == EColumnSort::Text);
		});

		Run("storage: nobody writes into a column between the look at its values and the change", []
		{
			if (!OnPostgres())
			{
				Skip("in memory one does all of it at a time");
				return;
			}
			const FChangeWorld World;
			FStrings Locks;
			World.Change(FChangeWorld::To(ST_F_FLOAT), [&]
			{ Locks = LocksHeld(World.Where, ChangedTable); });
			World.Store->Rollback();
			CHECK(std::ranges::find(Locks, "AccessExclusiveLock") != Locks.end());
		});

		Run("storage: the indexes, links and triggers of a changed column go with its old sort, those of other columns stay", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no indexes and keeps no links");
				return;
			}
			const FChangeWorld World;
			World.Store->EnsureTable(ChangedTable, {FColumnSpec{.Name = "other", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
			World.Store->EnsureIndex(ChangedTable, ChangedColumn, false);
			World.Store->EnsureIndex(ChangedTable, "other", false);
			World.Store->Update(ChangedTable, World.Ids, {{ChangedColumn, FVal::OfInt(World.Ids.front())}});
			World.Store->EnsureReference(ChangedTable, ChangedColumn, ChangedTable, ST_OD_CASCADE);
			World.Store->EnsureWatched({{.Table = ChangedTable, .Columns = {ChangedColumn}}});
			CHECK_EQ(StoredIndexNames(World.Where, ChangedTable, ChangedColumn).size(), 1U);
			CHECK_EQ(StoredTriggers(World.Where, ChangedTable).size(), 1U);
			World.Change(FChangeWorld::To(ST_F_CHAR));
			World.Store->Commit();
			CHECK(StoredTriggers(World.Where, ChangedTable).empty());
			CHECK(StoredIndexNames(World.Where, ChangedTable, ChangedColumn).empty());
			CHECK_EQ(StoredIndexNames(World.Where, ChangedTable, "other").size(), 1U);
			World.Store->Remove(ChangedTable, {World.Ids.front()}); // no link takes the others along any more
			CHECK_EQ(World.Store->Count(ChangedTable, {}), 2);
		});
	}

	void NoteTests()
	{
		Run("storage: what is noted of the fields is all kept anew, in order, and goes back with its transaction", []
		{
			const FChangeWorld World;
			CHECK(World.Store->LoadFieldNotes().empty());
			const FFieldNote First = {.Table = "a", .Column = "x", .App = "one", .Model = "a", .Field = "x", .Label = "It's \"X\"", .Kind = "selection", .Detail = "red\ngreen\n", .bGone = false};
			const FFieldNote Second = {.Table = "a", .Column = "y", .App = "one", .Model = "a", .Field = "y", .Label = "", .Kind = "char", .Detail = "", .bGone = true};
			World.Store->Begin();
			World.Store->KeepFieldNotes({Second, First});
			World.Store->Commit();
			const std::vector<FFieldNote> Both = {First, Second};
			CHECK(MakeStore(World.Where)->LoadFieldNotes() == Both);
			World.Store->Begin();
			World.Store->KeepFieldNotes({});
			CHECK(World.Store->LoadFieldNotes().empty());
			World.Store->Rollback();
			CHECK(World.Store->LoadFieldNotes() == Both);
		});

		Run("storage: the links of a relation table are counted", []
		{
			const FChangeWorld World;
			const FRelSpec Links{.Table = "change_links", .HolderColumn = "one_id", .LinkedColumn = "two_id"};
			World.Store->EnsureRelation(Links);
			CHECK_EQ(World.Store->CountLinks("change_links"), 0);
			World.Store->RelAdd(Links, World.Ids.at(0), {World.Ids.at(1), World.Ids.at(2)});
			CHECK_EQ(World.Store->CountLinks("change_links"), 2);
		});
	}

	void StorageColumnChangeTestsEach()
	{
		ColumnChangeTests();
		NoteTests();
	}
} // namespace

extern const FArea StorageColumnChangeTests;
constinit const FArea StorageColumnChangeTests("column changes", {}, StorageColumnChangeTestsEach);
