// The storage interface: what the host asks of a database, and the conditions, pages and rules it asks with.
// StoreMemory.cpp and StorePostgres.cpp are the two answers to it.
#pragma once

#include "basics/Crypto.h"
#include "basics/Text.h"
#include "basics/Values.h"

#include <Strata/sdk/SdkDates.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Core
{

	// ---- storage interface --------------------------------------------------------

	struct FColumnSpec
	{
		std::string Name;
		uint32_t Type;
		bool bRequired;
		int Digits = -1;                   // a Float with a set number of decimals is stored exactly
		std::vector<std::string> Formerly; // what the column was called in older versions, the latest name first
		bool operator==(const FColumnSpec&) const = default;
	};
	// A column given another name: its values were copied from `From` to `To`. `bOnlyOldLeft`: `To` is the one in use since a
	// change of apps was made lasting (NoteMovesDone), so `From` is only to be taken away, never copied again over what was
	// written to `To` meanwhile.
	struct FMovedColumn
	{
		std::string Table, From, To;
		bool bOnlyOldLeft = false;
		bool operator==(const FMovedColumn&) const = default;
	};
	// What sort of value a column holds, whatever the storage calls its type: columns of one sort hold the same values.
	enum class EColumnSort : uint8_t
	{
		Flag,
		Whole,
		Decimal,
		Text,
		Day,
		Moment,
		Bytes,
		Json,
		Other // of a type Strata makes no column of: what it holds cannot be told
	};
	// The sort of column a field of this type (ST_F_...) has.
	constexpr EColumnSort SortOfField(uint32_t Ftype) noexcept
	{
		switch (Ftype)
		{
			case ST_F_BOOL:
				return EColumnSort::Flag;
			case ST_F_INT:
			case ST_F_MANY2ONE:
				return EColumnSort::Whole;
			case ST_F_FLOAT:
			case ST_F_MONETARY:
				return EColumnSort::Decimal;
			case ST_F_DATE:
				return EColumnSort::Day;
			case ST_F_DATETIME:
				return EColumnSort::Moment;
			case ST_F_BINARY:
				return EColumnSort::Bytes;
			case ST_F_JSON:
				return EColumnSort::Json;
			default:
				return EColumnSort::Text;
		}
	}
	// A column that is to hold values of another sort (IStore::ChangeColumn), as a field of `Type` and `Digits` has them.
	// `bEmptied`: what it holds is not carried over.
	struct FColumnChange
	{
		std::string Table, Column;
		uint32_t Type = 0;
		int Digits = -1;
		bool bEmptied = false;
	};
	// What is known of a place that keeps the values of a field: a column, or the table of the links of a list (`Column` is
	// then ""). It outlives the field: `bGone` says that the version of the app that is set up has it no more.
	struct FFieldNote
	{
		std::string Table, Column;
		std::string App, Model, Field, Label;
		std::string Kind, Detail; // the type the field had, and what narrows it (mounting/FieldNotes.h)
		bool bGone = false;
		// Of a field declared in records that is worked out and stored: what tells the rule its values were worked out by from
		// another. "": nobody knows by which, or whether every record has its value.
		std::string Rule{};
		auto operator<=>(const FFieldNote&) const = default;
	};
	struct FStoreLink;
	// One search condition: either a comparison on a column of the searched table
	// ("id" included), or a condition on the records it is linked to.
	struct FStoreTerm
	{
		std::string Column{};
		uint32_t OperatorCode = 0;
		FVal Value{};
		std::vector<st_id> Ids = {};           // the list for ST_IN / ST_NOT_IN
		std::vector<FVal> Values = {};         // for ST_IN of values that are no whole numbers, in place of `Ids`; none of them null
		std::shared_ptr<FStoreLink> Link = {}; // set: this is a condition on linked records
		// Not `Leaf`: this combines the conditions in `Parts` and compares nothing itself.
		enum class EGroup : uint8_t
		{
			Leaf,
			All, // every part holds (no parts: always true)
			Any, // at least one part holds
			Not  // the parts do not all hold
		};
		using enum EGroup;
		EGroup Group = Leaf;
		std::vector<FStoreTerm> Parts = {};
	};
	// "A linked record exists that meets `Terms`" (or, with `bNegate`, none does).
	struct FStoreLink
	{
		enum class EKind : uint8_t
		{
			Parent,   // the record this table's `Column` points at, in `Table`
			Children, // the records of `Table` whose `Column` points at this record
			Related   // the records of `Table` linked through the relation table `RelationTable`
		};
		using enum EKind;
		EKind Kind = Parent;
		std::string Table{}, Column{};
		std::string RelationTable{}, RelationColumnMine{}, RelationColumnOther{}; // Related: relation table and its two columns
		std::vector<FStoreTerm> Terms{};
		bool bNegate = false;
	};
	// One link followed from a record to another: the column that holds it, and the table it leads to.
	struct FStoreStep
	{
		std::string Column, Table;
		std::vector<FStoreTerm> Terms = {}; // what the record it leads to must meet, or the link leads nowhere
	};
	// The links followed before a column is read, from the record searched on; none: its own column.
	using FStorePath = std::vector<FStoreStep>;

	// The order of a search result and the slice of it wanted. Records without a
	// value come after those with one going up and before them going down, as PostgreSQL has it.
	struct FStoreOrder
	{
		std::string Column;
		bool bDescending = false;
		FStorePath Through = {};
	};
	// A many2many relation table, seen from one side: HolderColumn holds this side's ids.
	struct FRelSpec
	{
		std::string Table, HolderColumn, LinkedColumn;
	};
	// Grouping done by the store.
	struct FStoreGroup
	{
		std::string Column{};
		std::string Granularity = {}; // for dates: "", hour, day, week, month, quarter or year
		uint32_t Ftype = 0;
		std::string Zone = {}; // for moments: the time zone whose clock says what a day is; none: UTC
		// A list of links to group by, in place of a column: a record is in the group of each record
		// it is linked to, and in the one for none when it has no link (of those in `Only`, if set).
		FRelSpec RelationTable = {};
		std::optional<std::vector<st_id>> Only = {};
		FStorePath Through = {};
		// Conditions on the record itself, for a column of its own (no `Through`): where they hold, the record is in the
		// group for none, whatever the column says.
		std::vector<FStoreTerm> NoneWhere = {};
	};
	enum class EAggregate : uint8_t
	{
		Records, // how many records are in the group
		Sum,
		Average,
		Least,
		Most,
		Filled,   // how many have a value
		Different // how many different values
	};
	struct FStoreAggregate
	{
		std::string Column{}; // none for Records
		EAggregate TotalKind = EAggregate::Records;
		uint32_t Ftype = 0;
		FStorePath Through = {};
	};
	// So many records at a time are held in memory where every record of a table is gone through.
	inline constexpr uint32_t RecordsAtOnce = 10000;
	struct FStorePage
	{
		std::vector<FStoreOrder> Order{}; // none: by id
		uint32_t Limit = 0;               // 0: no limit
		uint32_t Offset = 0;
		// Not 0: the page starts at this record, as it stands in the order, and skips none (Offset 0); `bBefore`: it
		// ends just before it. However deep it stands, the rows before it are not counted (243). None when the
		// search does not find that record. `bBefore` with no record: the page ends where the search does, its last rows,
		// read backwards as fast however many come before them.
		st_id From = 0;
		bool bBefore = false;
		// The rows found are kept to the transaction as LockRow keeps them, and those another transaction keeps now are
		// passed over instead of waited for (PostgreSQL's SKIP LOCKED): `Limit` counts only those taken. From the start of
		// the search: no `Offset` or `From`.
		bool bTakeFree = false;
		// Grouping: the columns of the result to order by before the groups themselves, and whether largest first.
		std::vector<std::pair<uint32_t, bool>> ByResult{};
		// Grouping sets, all read in one pass: each the groupings it groups by, as bits (the first grouping the lowest). A
		// line then starts with its set's place among these, and has no value for a grouping outside its set; the lines
		// come set by set. Not with `ByResult` or `Offset`, nor with a grouping by a list of links, whose rows would count
		// the other sets' records more than once.
		std::vector<uint64_t> Sets{};
		// Told what the ids, the rows or the lines of a grouping that were read so far take in memory (BytesOf), again and again
		// while they come and before more is taken. What it throws ends the reading, and the transaction goes on.
		std::function<void(size_t)> Held{};
	};
	// The one record a search only asks about, whether it is there; 0 when it asks for anything else.
	inline st_id OnlyOneAsked(const std::vector<FStoreTerm>& Terms, const FStorePage& Page) noexcept
	{
		st_id One = 0;
		for (const FStoreTerm& Term : Terms)
		{
			if (Term.Group == FStoreTerm::All && Term.Parts.empty())
			{
				continue; // always so
			}
			if (One != 0 || Term.Group != FStoreTerm::Leaf || Term.Link != nullptr || Term.Column != "id" || Term.OperatorCode != ST_IN || Term.Ids.size() != 1)
			{
				return 0;
			}
			One = Term.Ids.front();
		}
		return Page.From != 0 || Page.Offset != 0 || Page.bTakeFree ? 0 : One;
	}
	// What a line of values takes in memory.
	inline size_t BytesOf(const std::vector<FVal>& Line) noexcept
	{
		size_t Bytes = sizeof(std::vector<FVal>);
		for (const FVal& Value : Line)
		{
			Bytes += sizeof(FVal) + Value.StringValue.size();
		}
		return Bytes;
	}
	// Throws when grouping sets cannot be asked as `Page` asks them (see FStorePage::Sets).
	inline void CheckSets(const std::vector<FStoreGroup>& By, const FStorePage& Page)
	{
		if (By.empty() || By.size() > 63 || !Page.ByResult.empty() || (Page.Offset != 0U))
		{
			throw FError("grouping sets group by 1 to 63 things, and are neither ordered nor skipped into");
		}
		for (const FStoreGroup& One : By)
		{
			if (!One.RelationTable.Table.empty())
			{
				throw FError("grouping sets do not group by a list of links");
			}
		}
		std::set<uint64_t> Known;
		for (const uint64_t Set : Page.Sets)
		{
			if (((Set >> By.size()) != 0U) || !Known.insert(Set).second)
			{
				throw FError("a grouping set groups by what is grouped by, and no two are the same");
			}
		}
	}
	// A rule the store keeps for a table: either no two rows share the values of `Columns`, or every row meets `Check`
	// (a condition on a row with no value passes, as in SQL). With `bIndexOnly` it is an index over `Columns` of the rows
	// meeting `Among`, which refuses nothing.
	struct FStoreConstraint
	{
		std::string Name{};
		std::vector<std::string> Columns{};
		std::vector<FStoreTerm> Check = {};
		std::vector<FStoreTerm> Among = {};
		bool bEmptyIsValue = false; // two rows both without a value in one of `Columns` count as alike there
		bool bIndexOnly = false;
		std::vector<std::string> Falling{}; // those of `Columns` an index keeps from the highest down, as "priority desc" sorts them
	};
	using FRow = std::vector<std::pair<std::string, FVal>>;
	// The column every table has without being given it, read like any other: a number that is another one after each change
	// of the row (PostgreSQL's own "xmin", the transaction that wrote this version of it). See IStore::LockUnchanged.
	inline constexpr std::string_view RowStampColumn = "xmin";
	// The words for a refusal of a kind PostgreSQL names by its SQLSTATE (the memory store gives the same codes). Empty for
	// one that no value could cause, which is a fault of the program.
	constexpr std::string_view RefusalWords(std::string_view SqlState) noexcept
	{
		constexpr std::array<std::pair<std::string_view, std::string_view>, 12> Kinds = {{
			{"23505", "That value is taken: it may be used only once"},
			{"23503", "This points to a record that is not there, or a record still points to it"},
			{"23502", "A value that is needed was left empty"},
			{"23514", "A value is not one that is allowed here"},
			{"23", "This would break a rule of the database"},
			{"40001", "Somebody else changed the same records at the same time: try again"},
			{"40P01", "Somebody else changed the same records at the same time: try again"},
			{"57014", "This took too long and was stopped"},
			{"53200", "The database has no room for so much work at once: try again later, or with fewer records at a time"},
			{"54", "A value is too large to be kept: make it shorter"},
			{"55P03", "Somebody else is working on the same records: try again when they are done"},
			{"22", "A value is not of the right kind, or is too large"},
		}};
		const auto Kind = std::ranges::find_if(Kinds, [SqlState](const auto& One) noexcept
		{ return SqlState.starts_with(One.first); });
		return Kind == Kinds.end() ? std::string_view() : Kind->second;
	}
	// Whether these are the words of a clash with somebody else's work. Told by the words, as the exception is another one
	// once it came through a method of a model.
	constexpr bool IsClash(std::string_view Words) noexcept
	{
		return Words == RefusalWords("40001");
	}
	// What work is refused with whose classes are not those the database is worked with any more (IStore::ClassesNumber): this
	// server takes the new ones up, and the work is done again from its start. Words of their own: a clash is done again at once.
	constexpr std::string_view OtherClassesWords() noexcept
	{
		return "Another server changed what the database is worked with: this one takes that up first, try again in a moment";
	}
	// Whether these are those words. Told by the words, as a clash is.
	constexpr bool IsOtherClasses(std::string_view Words) noexcept
	{
		return Words == OtherClassesWords();
	}
	// Whether these are the words of a refusal that another try may not meet: somebody else was at the same records, or
	// it took too long, or the work of all together had no room.
	constexpr bool MayPassNextTime(std::string_view Words) noexcept
	{
		return IsClash(Words) || Words == RefusalWords("55P03") || Words == RefusalWords("57014") || Words == RefusalWords("53200");
	}
	// The name of the link from a column to the table it points at, as PostgreSQL keeps it (63 bytes at the most).
	inline std::string ReferenceName(const std::string& Table, const std::string& Column)
	{
		return Crypto::NameForDatabase(Table + "_" + Column + "_fkey"); // two long ones stay two: cut short, they were one
	}
	// A number with a fraction, as a value.
	inline FVal OfFraction(double Number) noexcept
	{
		FVal Out;
		Out.Type = ST_FLOAT;
		Out.FloatValue = Number;
		return Out;
	}
	// What wrong passwords are counted under (IStore::CountWrongPasswords), and how they are worked off. Moments are seconds.
	struct FWrongKey
	{
		std::string Key{};                                // a SHA-256: it does not say whose login or address it is
		double At = 0;                                    // the moment one of them counts from, or is asked about
		double PerSecond = 0;                             // as many are worked off in a second
		double Most = std::numeric_limits<double>::max(); // and no more are remembered
	};
	// The wrong passwords kept under a key: how many there were at the moment of the last one; the attempts under way there, at all
	// servers, each by the moment it may start; and that moment of the last attempt there was, whatever became of it.
	struct FWrongKept
	{
		double Wrong = 0, At = 0;
		std::vector<double> UnderWay{};
		double Starts = 0;
	};
	// The moments a store keeps as a text, with a comma between them.
	inline std::vector<double> MomentsIn(std::string_view Text)
	{
		std::vector<double> Out;
		for (const std::string& One : Split(Text, ','))
		{
			Out.push_back(DecimalNumber(One));
		}
		return Out;
	}
	// Wrong passwords are forgotten so many seconds after the last one.
	inline constexpr double WrongPasswordsLast = 15.0 * 60;
	// How many of them are left at the key's moment. PostgreSQL works out the same where it counts one more. A little ahead they may be, as
	// two servers save in another order than they read the clock; those far ahead are from before the clock was put back, and over.
	inline double WrongLeft(const FWrongKey& Key, const FWrongKept& Kept) noexcept
	{
		const double Passed = Key.At - Kept.At;
		return std::abs(Passed) > WrongPasswordsLast ? 0 : std::max(0.0, Kept.Wrong - (std::max(0.0, Passed) * Key.PerSecond));
	}
	// What a store refuses to keep, in words for whoever asked. The database's own words name tables, columns and pieces of
	// the statement, so they go to the server's log only; the rule that was broken, if one was, is named apart.
	struct FStoreRefusal : FError
	{
		FStoreRefusal(std::string_view SqlState, std::string BrokenRule)
			: FError(std::string(RefusalWords(SqlState))), Rule(std::move(BrokenRule)), Kind(SqlState)
		{
		}
		[[nodiscard]] const char* what() const noexcept override;
		std::string Rule;
		std::string Kind; // PostgreSQL's SQLSTATE
	};
	// Why a store refuses `RelationTable`: its table is already there with other columns (`Have`, listed
	// with ", "), kept from an app that left or from an earlier version. Its rows would be read
	// as links of other models, so the install stops instead.
	inline std::string RelationMismatch(const FRelSpec& RelationTable, const std::string& Have)
	{
		return "the relation table '" + RelationTable.Table + "' is already there with the columns (" + Have + "), not (" + RelationTable.HolderColumn + ", " + RelationTable.LinkedColumn +
		       "): give the many2many a table of its own with Relation()";
	}
	// Why a store refuses a table for the records of a model: it holds the links of a list (many2many), of an earlier version or
	// of another app, and would no longer be read as either.
	inline std::string TableOfLinks(const std::string& Table)
	{
		return "the table '" + Table + "' holds the links of a many2many: give the model a table of its own with Table()";
	}
	using FIdPairs = std::vector<std::pair<st_id, st_id>>;

	// Tables of a database, and columns of tables that stay (table, column): what goes when an app is uninstalled.
	struct FStoredParts
	{
		std::vector<std::string> Tables{};
		std::vector<std::pair<std::string, std::string>> Columns{};
		std::vector<std::string> Counters = {}; // the starts of the names of the counters of the columns that go (CounterNameStart)
	};

	// The start of the names of the counters kept beside a whole-number column, one per record (number_beside), within
	// PostgreSQL's 63 letters whatever the names' length: the record's id follows. All of this length.
	inline std::string CounterNameStart(const std::string& Table, const std::string& Column)
	{
		return "strata_counter_" + Crypto::Sha256Hex(Table + "." + Column).substr(0, 16) + "_";
	}

	// The counter kept beside a whole-number column of one record.
	struct FCounter
	{
		std::string Table, Column;
		st_id Id;
		[[nodiscard]] std::string Name() const
		{
			return CounterNameStart(Table, Column) + std::to_string(Id);
		}
	};

	// A table whose changes the store notes (IStore::EnsureWatched); an update counts only when it sets one of `Columns`,
	// or any when there are none.
	struct FWatchedTable
	{
		std::string Table;
		std::vector<std::string> Columns;
	};

	// A number for classes that no others of the database had: by chance, not counted, for a database that is brought back
	// from a backup would come to one it had already, with other classes.
	int64_t AnyClassesNumber();

	struct IStore
	{
		IStore() = default;
		virtual ~IStore();
		IStore(const IStore&) = delete;
		IStore& operator=(const IStore&) = delete;
		IStore(IStore&&) = delete;
		IStore& operator=(IStore&&) = delete;
		// Another connection to the same data. Every environment works on one of
		// its own, inside a transaction: begin, then commit or rollback.
		virtual std::unique_ptr<IStore> Connect() = 0;
		virtual void Begin() = 0;
		// Begins one that is told neither ClassesNumber() nor ChangesNoted(), and holds nobody off who would change the classes
		// under it: for whoever has the turn to change them, on a connection beside the one that does.
		virtual void BeginBeside() = 0;
		// Begins one that has the classes to itself: its first lock is the one that every transaction begun with Begin() shares
		// until it ends, so that none of those is open meanwhile, and what this one reads nobody changes. It is waited for in short
		// tries (ClassesAlone.h), as whoever begins while one waits has to wait behind it; those go on in between. False when it did
		// not come within `AtMost`: nothing has changed then, no transaction is open, and the connection can be used.
		// Inside it the time limits stand as they are set here: LimitTime and LimitLockWait only shorten them, and LiftTimeLimits
		// does nothing. Whoever holds a table it has to change, beside all this, is waited for two seconds, and then it is refused.
		virtual bool BeginWithClassesAlone(std::chrono::milliseconds AtMost) = 0;
		virtual void Commit() = 0;
		virtual void Rollback() = 0; // never throws
		virtual void Savepoint(const std::string& Name) = 0;
		virtual void RollbackTo(const std::string& Name) = 0; // the savepoint stays until released
		virtual void Release(const std::string& Name) = 0;
		// Until the transaction that is open ends, a statement that takes longer than this is stopped and refused ("This took too
		// long", 57014). Memory has no statement to stop.
		virtual void LimitTime(int Milliseconds) = 0;
		// From now to the end of the transaction, whoever waits longer than this for what others hold is refused (FStoreRefusal
		// 55P03). Memory, which only tests have, waits for as long as it takes.
		virtual void LimitLockWait(int Milliseconds) = 0;
		// Asks the server for nothing, to learn whether the connection still answers: one that
		// waited long may have been dropped (a restart, a firewall, a timeout) with no word of it.
		virtual bool Alive() = 0;
		// False once a connection is broken or stuck mid-transaction; it is then not used again.
		virtual bool Reusable() = 0;
		// A column whose values are in another is copied from it, and listed in the answer: one still there under a former name
		// (a field was renamed), or, for an earlier build that comes back, one under the later name that took its place. What
		// is written to the other meanwhile, by a server that goes on with it, is carried over too. The other is for the caller
		// to delete once the change of apps is lasting, or the copy when it fails. Throws, and copies nothing, when both hold
		// values and the database does not know which is in use (RenamedColumns.h).
		virtual std::vector<FMovedColumn> EnsureTable(const std::string& Table, const std::vector<FColumnSpec>& ColumnList) = 0;
		// What EnsureTable would copy or find copied, with nothing done. Throws as it does.
		virtual std::vector<FMovedColumn> MovesWaiting(const std::string& Table, const std::vector<FColumnSpec>& ColumnList) = 0;
		// The columns of this table are about to get values of another sort, here or on another connection: what this one knows of
		// them, and how it answered questions about them, is not used again.
		virtual void ForgetKinds(const std::string& Table) = 0;
		// Deletes tables and columns with all they hold, as a part of the transaction that is open.
		virtual void DeleteStored(const FStoredParts& Parts) = 0;
		// In the transaction that makes a change of apps lasting: the columns it copied to are now the ones in use. A start that
		// finds both columns of one (the other was not yet taken away) copies nothing. The note stays when the other is gone,
		// so that a build that knows only that one finds the values. The counters beside the columns copied from go on beside
		// the new ones; asked for again later, it moves those that a server of the other build made meanwhile.
		virtual void NoteMovesDone(const std::vector<FMovedColumn>& Moved) = 0;
		// The sort of each column there is, by table and column. In memory, those of which some row has a value.
		virtual std::map<std::string, std::map<std::string, EColumnSort>> ColumnSorts() = 0;
		// Has a column hold values of another sort, as a part of the transaction that is open. What stands on the column (its
		// indexes, rules and links) goes, for EnsureRules to make anew. `Check` runs once nobody else can write to the table
		// any more, and refuses by throwing.
		// speed: PostgreSQL writes the whole table and its indexes anew, and keeps everybody from reading it until the transaction ends
		virtual void ChangeColumn(const FColumnChange& Change, const std::function<void()>& Check) = 0;
		// What was noted of the places that keep the fields' values, in the order of table and column; and all of it anew, with
		// the transaction that is open.
		virtual std::vector<FFieldNote> LoadFieldNotes() = 0;
		virtual void KeepFieldNotes(const std::vector<FFieldNote>& Notes) = 0;
		// How many links a relation table holds.
		virtual int64_t CountLinks(const std::string& RelationTable) = 0;
		// Every name that the builds of an app have for the column they call `Column`, that one among them: a renamed field's
		// former names, and in an earlier build its later ones. Just `Column` for one that was never renamed.
		virtual std::vector<std::string> NamesOfColumn(const std::string& Table, const std::string& Column) = 0;
		// Tells the database itself that `Column` refers to records of `Target`, so
		// it guards the link even against changes made outside Strata.
		virtual void EnsureReference(const std::string& Table, const std::string& Column, const std::string& Target, uint32_t Ondelete) = 0;
		// The end of one made before: a link that Strata keeps right by itself.
		virtual void DropReference(const std::string& Table, const std::string& Column) = 0;
		// What is known of a row that is added, for a store that sends many together.
		struct FInsertHint
		{
			bool bCertain = false;            // nothing the database checks can refuse it: it may go out later, with others
			std::vector<std::string> Links{}; // the tables it links to: rows of theirs that wait go out before it
			st_id Id = 0;                     // the id it gets, one that NewId gave; 0: the table's next
		};
		// An id of the table's own numbering, for a row that may be added later (FInsertHint::Id). It is given to nobody else.
		virtual st_id NewId(const std::string& Table) = 0;
		virtual st_id Insert(const std::string& Table, const FRow& Row, const FInsertHint& Hint) = 0;
		st_id Insert(const std::string& Table, const FRow& Row)
		{
			return Insert(Table, Row, FInsertHint{});
		}
		// The same with an id the caller chose, which leaves the table's own numbering alone: for a
		// record that only exists while a form is being worked out and is taken back right after.
		virtual void InsertAt(const std::string& Table, st_id Id, const FRow& Row) = 0;
		virtual void Update(const std::string& Table, const std::vector<st_id>& Ids, const FRow& Vals) = 0;
		// Several fields of many records, each record its own values: Rows[i] goes to Ids[i], in the order of Columns.
		// An id appears once.
		virtual void UpdateRows(const std::string& Table, const std::vector<std::string>& Columns, const std::vector<st_id>& Ids, const std::vector<std::vector<FVal>>& Rows)
		{
			for (size_t Index = 0; Index < Ids.size(); ++Index)
			{
				FRow Values;
				for (size_t Column = 0; Column < Columns.size(); ++Column)
				{
					Values.emplace_back(Columns.at(Column), Rows.at(Index).at(Column));
				}
				Update(Table, {Ids.at(Index)}, Values);
			}
		}
		// A search that brings these fields of what it finds along, in one go.
		virtual void SearchRead(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page, const std::vector<std::string>& ColumnList,
		                        std::vector<st_id>& Ids, std::vector<std::vector<FVal>>& Rows);
		virtual void Remove(const std::string& Table, const std::vector<st_id>& Ids) = 0;
		// For a read of many records at once: those whose texts are long are left out, so that what comes has a known size.
		struct FLongTexts
		{
			std::vector<std::pair<std::string, uint32_t>> Columns{}; // that may hold a long text, each with its field's type
			uint64_t Longest = 0;                                    // the bytes these columns of one record may have together
			std::vector<std::pair<size_t, uint64_t>> Left{};         // told: the places in `Ids` of those left out, and the bytes each has
		};
		// One entry per id, in order; an empty entry means the record does not exist, or was left out for its long texts.
		virtual std::vector<std::vector<FVal>> Read(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<std::string>& ColumnList,
		                                            FLongTexts* LongTexts) = 0;
		std::vector<std::vector<FVal>> Read(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<std::string>& ColumnList)
		{
			return Read(Table, Ids, ColumnList, nullptr);
		}
		virtual std::vector<st_id> Search(const std::string& Table, const std::vector<FStoreTerm>& Terms, const FStorePage& Page) = 0;
		// Visit(ids) for all rows that meet the terms, RecordsAtOnce at a time, by id: a table may hold more than fits into memory,
		// its ids alone included. What a visit changes in the rows it was given does not matter for the next ones.
		template <class F>
		void ForEachBatch(const std::string& Table, std::vector<FStoreTerm> Terms, const F& Visit)
		{
			FStoreTerm After;
			After.Column = "id";
			After.OperatorCode = ST_GT;
			After.Value = FVal::OfInt(0);
			Terms.push_back(std::move(After));
			const FStorePage Page{.Limit = RecordsAtOnce};
			for (std::vector<st_id> Ids = Search(Table, Terms, Page); !Ids.empty(); Ids = Search(Table, Terms, Page)) // access: whoever asks says which
			{
				Visit(Ids);
				Terms.back().Value = FVal::OfInt(Ids.back());
			}
		}
		// How many rows meet the terms; with `Most`, counting stops there.
		virtual int64_t Count(const std::string& Table, const std::vector<FStoreTerm>& Terms, uint32_t Most) = 0;
		int64_t Count(const std::string& Table, const std::vector<FStoreTerm>& Terms)
		{
			return Count(Table, Terms, 0);
		}
		// One row per group: the group's values, then the totals. Groups come in the order of their values, none last.
		virtual std::vector<std::vector<FVal>> Group(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<FStoreGroup>& By,
		                                             const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page) = 0;
		// Between the two, rows given to Insert may be held back and sent together.
		// Ending with `bKeep` off drops the ones still held.
		virtual void BeginBatch() = 0;
		virtual void EndBatch(bool bKeep) = 0;
		// Whether no row of `Table` can link to any of these rows of `Linked` in this column, as those are still held back here and
		// so is whatever names them. False when that is not known: storage has to be asked.
		virtual bool IsLinkedByNobody(const std::string& /*Table*/, const std::string& /*Column*/, const std::string& /*Linked*/, const std::vector<st_id>& /*Ids*/) noexcept(false)
		{
			return false;
		}
		// Makes looking records up by `Column` fast, or (the last) by any part of the text in it. Stores that scan anyway ignore it.
		// What the last needs is switched on in no transaction alone, as one that is open would be lost where the database refuses
		// it; without it the index is not made, which the server's log says.
		virtual void EnsureIndex(const std::string& Table, const std::string& Column, bool bAnyPart) = 0;
		// The rules of a table, all of them: a rule that is missing is added. Breaking
		// one makes the change fail with a message that has the rule's name in double quotes.
		// One that is no longer among them, or says something else now, goes. Gives them back
		// with the names they are kept under: Odoo's, or the tagged one a clash with another takes.
		std::vector<FStoreConstraint> EnsureConstraints(const std::string& Table, const std::vector<FStoreConstraint>& Rules)
		{
			return EnsureConstraints(Table, Rules, false);
		}
		// `bNamesOnly`: nothing of the table is changed or made sure of; only the names are read.
		virtual std::vector<FStoreConstraint> EnsureConstraints(const std::string& /*Table*/, const std::vector<FStoreConstraint>& Rules, bool /*bNamesOnly*/)
		{
			// untested: both stores keep constraints themselves; a store without them would only need the names unchanged
			return Rules;
		}
		// Relation tables. Results are (holder's id, linked id), sorted.
		virtual void EnsureRelation(const FRelSpec& RelationTable) = 0;
		virtual FIdPairs RelRead(const FRelSpec& RelationTable, const std::vector<st_id>& FirstIds) = 0;
		// `bCertain`: all of the records are known to be there (as FInsertHint says it of a row).
		virtual void RelAdd(const FRelSpec& RelationTable, st_id FirstId, const std::vector<st_id>& SecondIds, bool bCertain) = 0;
		void RelAdd(const FRelSpec& RelationTable, st_id FirstId, const std::vector<st_id>& SecondIds)
		{
			RelAdd(RelationTable, FirstId, SecondIds, false);
		}
		// ids2 == nullptr removes every link of ids1.
		virtual void RelRemove(const FRelSpec& RelationTable, const std::vector<st_id>& FirstIds, const std::vector<st_id>* SecondIds) = 0;
		// For one2many: (parent id, child id) of the rows of `Table` whose `Column` is one of `Parents`, sorted.
		virtual FIdPairs Children(const std::string& Table, const std::string& Column, const std::vector<st_id>& Parents) = 0;
		// Keeps a row to this transaction until it ends: another that locks it too waits (in PostgreSQL, also one that changes it).
		virtual void LockRow(const std::string& Table, st_id Id) = 0;
		// Keeps those of the rows that are there, in the order of their ids, as LockRow does. `bShared`: others may keep them
		// the same way at the same time, and only who changes one waits (in memory they wait for each other).
		virtual void LockRows(const std::string& Table, const std::vector<st_id>& Ids, bool bShared) = 0;
		// Keeps a name to this transaction until it ends, on every server of the database: another that keeps the same name
		// waits. For what has no row yet to lock, such as "one open transfer for this group".
		virtual void LockKey(const std::string& Key) = 0;
		// LockKey without a wait: false, and nothing kept, when another transaction keeps the name.
		virtual bool TakeKeyIfFree(const std::string& Key) = 0;
		// Who keeps a name of LockKey, as far as the database tells: on PostgreSQL the program, its process and since when it is
		// connected. "" when nobody does, or it cannot tell.
		virtual std::string KeyHolder(const std::string& /*unused*/)
		{
			return "";
		}
		// From now until this transaction ends, no time limit that the database is set to ends it, or a statement of it, or its
		// waits: for work that takes as long as it takes, such as holding the turn to change the apps. Memory has none.
		virtual void LiftTimeLimits() = 0;
		// Keeps rows as LockRow does, each only if it is still the version that was read: `Stamps[i]` is what RowStampColumn
		// held when Ids[i] was read. A row this transaction itself changed since is still that. Gives the ids of the others:
		// changed by somebody else, or gone. The rows are taken in the order of their ids, as LockRow's callers should.
		virtual std::vector<st_id> LockUnchanged(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<int64_t>& Stamps) = 0;
		// Gives those of the rows that still have the stamp that was read, and so were not written in this transaction, a new
		// one. Nothing else of them changes.
		virtual void RenewStamps(const std::string& Table, const std::vector<st_id>& Ids, const std::vector<int64_t>& Stamps) = 0;
		// Keeps a row to the transaction and reads one column of it, for a number to be added to: whoever adds at the same
		// time waits, and reads what this one left. Throws when the row is not there.
		FVal LockAndReadOne(const std::string& Table, const std::string& Column, st_id Id)
		{
			LockRow(Table, Id);
			const std::vector<std::vector<FVal>> Rows = Read(Table, {Id}, {Column});
			if (Rows.empty() || Rows.front().empty())
			{
				throw FError("the record does not exist");
			}
			return Rows.front().front();
		}
		// Adds to a whole-number column of one row in one step; gives the value it had. With `Lowest`, only while the number
		// stays there or above: nothing is given, and nothing changed, when it would not.
		std::optional<int64_t> Increment(const std::string& Table, const std::string& Column, st_id Id, int64_t By)
		{
			return Increment(Table, Column, Id, By, std::nullopt);
		}
		virtual std::optional<int64_t> Increment(const std::string& Table, const std::string& Column, st_id Id, int64_t By, std::optional<int64_t> Lowest)
		{
			const FVal Held = LockAndReadOne(Table, Column, Id);
			const int64_t Was = Held.IsNull() ? 0 : Held.IntValue;
			if (By > 0 ? Was > INT64_MAX - By : Was < INT64_MIN - By)
			{
				throw FStoreRefusal("22003", ""); // past the largest whole number, as PostgreSQL refuses it (418)
			}
			if (Lowest && Was + By < *Lowest)
			{
				return std::nullopt;
			}
			Update(Table, {Id}, FRow{{Column, FVal::OfInt(Was + By)}});
			return Was;
		}
		// Adds to a number column of rows in one step, each its own amount, and gives what each held before. `Ids` are in
		// order and each once; the rows are kept to the transaction in that order, so two that add to the same rows never
		// wait for each other. With `Digits` 0 or more, what is kept is rounded to so many decimals, halves away from zero.
		virtual std::vector<FVal> AddTo(const std::string& Table, const std::string& Column, const std::vector<st_id>& Ids, const std::vector<double>& Amounts, int Digits)
		{
			std::vector<FVal> Before;
			Before.reserve(Ids.size());
			for (const st_id Id : Ids)
			{ // one that is not there throws before anything was added to
				Before.push_back(LockAndReadOne(Table, Column, Id));
			}
			for (size_t Index = 0; Index < Ids.size(); ++Index)
			{
				Update(Table, {Ids.at(Index)}, FRow{{Column, OfFraction(RoundDigits(Before.at(Index).Num() + Amounts.at(Index), Digits))}});
			}
			return Before;
		}
		// The bytes this database takes on its disk, of every schema in it; 0 where nothing is kept on one.
		virtual int64_t BytesOnDisk() = 0;
		// A counter kept apart from every transaction (in PostgreSQL a sequence), made the first time it is named: taking from
		// it waits for nobody, and what a transaction took is not given again when the transaction is taken back. Gives how
		// many were taken before, 0 the first time. Of a renamed column every build of its app takes from one counter.
		virtual int64_t TakeFromCounter(const FCounter& Of) = 0;
		// Keeps the counter to this transaction until it ends, waiting for those that took from it and are not at their end:
		// nobody takes from it meanwhile, so a start worked out from what was taken stays right until it is stored.
		virtual void LockCounter(const FCounter& Of) = 0;
		// How many were taken so far.
		virtual int64_t CounterTaken(const FCounter& Of) = 0;
		// Counts from nothing again, from when this transaction is committed; whoever takes from it meanwhile waits for that.
		virtual void ForgetCounter(const FCounter& Of) = 0;
		// Has the store itself note every change of these tables that is committed, whoever makes it: this server,
		// another one, or somebody by hand.
		virtual void EnsureWatched(const std::vector<FWatchedTable>& Tables) = 0;
		// What it had noted when the transaction began: another text after every change. What was read before the text
		// changed is not to be relied on.
		virtual std::string ChangesNoted() = 0;
		// The same as it is now, asked of the store: work of many parts in one transaction goes on by it (602). The same text as when
		// the transaction began: what was read since then stood together at one moment.
		virtual std::string ChangesNotedNow() = 0;
		// Which classes the database was worked with when the transaction began: another number after every change of its apps,
		// or of what they declare in records, whichever server made it. Any number but 0, and no order in them.
		virtual int64_t ClassesNumber() = 0;
		// The same as it is now, asked of the store; `Digest` gets what stands beside it ("" where nobody noted any).
		virtual int64_t ClassesNumberNow(std::string& Digest) = 0;
		int64_t ClassesNumberNow()
		{
			std::string Digest;
			return ClassesNumberNow(Digest);
		}
		// Gives the classes another number, in the transaction that is open and changes them; the answer is that number. `Digest`
		// stands beside it: of what apps declare in those classes, for a server that follows to compare with its own ("": not known).
		virtual int64_t NewClassesNumber(const std::string& Digest) = 0;
		// What tells this database apart from every other, a copy of it too: PostgreSQL's own number for the server, the
		// database's and the schema's; a store in memory makes one of its own.
		virtual std::string Fingerprint() = 0;
		// Which run of the database's server this is: another text after each start of it, and in a copy of the whole server,
		// which has the same fingerprint. Digits; a store in memory has one for as long as it lives.
		virtual std::string RunningSince() = 0;
		// Whether it tells É from é as Unicode does, asked of the letters themselves: a PostgreSQL database made without a
		// language (C) knows A to Z only, and a search there that ignores capitals misses the rest.
		virtual bool KnowsUnicodeCapitals() = 0;
		// The time by the database's clock, in microseconds since 1970 (UTC): one clock for every server that shares the
		// database, whatever their own say. A store in memory has the process's clock.
		virtual int64_t ClockMicros() = 0;
		// A secret of this database's own, under a name: made the first time it is asked for, then the same for every
		// server that shares the database, and for none other. No model reaches it; whoever asks is host code.
		virtual std::string KeptSecret(std::string_view Name) = 0;
		// The installed apps, for stores that outlive the process.
		virtual std::vector<std::string> LoadApps() = 0;
		virtual void SaveApps(const std::set<std::string>& Apps) = 0;
		// The build each installed app was set up with (mounting/AppBuilds.h), in a table of the host's own that no model reaches:
		// nobody changes it from the screens. Kept with the transaction that is open.
		virtual std::map<std::string, std::string> LoadAppBuilds() = 0;
		virtual void KeepAppBuild(const std::string& App, const std::string& Build) = 0; // "" takes it away
		// The servers that work with this database, in the order they came (src/swarm), each known by its mark. Of each of these
		// the change lasts with the transaction that is open. PostgreSQL ends one that stands still in it for ten seconds and
		// takes its work back, so that no server that freezes keeps the others waiting.
		// The server comes last, as a Sub unless it is alone. A Dom that plans now is waited for.
		virtual void JoinServers(const std::string& Mark) = 0;
		// The server lives. False when it is not among them any more.
		virtual bool BeatAsServer(const std::string& Mark) = 0;
		// Whether the server is the first of them, the Dom; it then stays that until this transaction ends, and nobody else is it
		// meanwhile. To be asked before anything else in the transaction.
		virtual bool HoldFirstPlace(const std::string& Mark) = 0;
		// Takes out those whose last beat, by the database's clock, is longer ago than this, or further ahead. One that a
		// transaction holds stays, and nobody waits for it.
		virtual void RemoveSilentServers(int64_t Milliseconds) = 0;
		// The server stops.
		virtual void LeaveServers(const std::string& Mark) = 0;
		// The wrong passwords of the last quarter of an hour (login/LoginSlowdown.h), for all servers of the database. PostgreSQL ends
		// a transaction that stands still after it changed them, as it does for the list of servers.
		// What is kept under each of the keys, in their order.
		virtual std::vector<FWrongKept> LoadWrongPasswords(const std::vector<FWrongKey>& Keys) = 0;
		// One more under each of the keys, which are all different. It is added to what stands there by then: whoever counts under the
		// same key at the same moment waits for this transaction, and never for ever, as the keys are taken in an order of their own.
		// The attempt under way there that might start at the key's moment is over with it.
		virtual void CountWrongPasswords(const std::vector<FWrongKey>& Keys) = 0;
		// Forgets all whose last one, and whose last attempt under way, was before a moment, but for those another transaction holds now.
		virtual void ForgetWrongPasswords(double Before) = 0;
		// Keeps what stands under a key to this transaction until it ends, also where nothing does yet: whoever holds or counts there waits.
		virtual void HoldWrongPasswords(const std::string& Key) = 0;
		// Of a key that is held: these attempts are under way there now, each by the moment it may start, and the last that came may
		// start at `Starts`.
		virtual void NoteAttempts(const std::string& Key, const std::vector<double>& UnderWay, double Starts) = 0;
		// The attempt at a key that might start at this moment is over and was not wrong; a right one (`bForget`) forgets the wrong ones
		// before it. Of those under way it takes off that one alone, and none where it is not among them any more. A key with neither
		// goes.
		virtual void EndAttempt(const std::string& Key, double Started, bool bForget) = 0;

		// When the classes were last tried to be changed by somebody who works with them (src/mounting/ClassesTries.h), by
		// ClockMicros(): the tries after `Since`, the newest first and a hundred at most. NoteClassesTry notes one more, and
		// forgets those up to `Until`.
		virtual std::vector<int64_t> ClassesTries(int64_t Since) = 0;
		virtual void NoteClassesTry(int64_t At, int64_t Until) = 0;
	};
	// For tests: how long PostgreSQL lets a server stand still in a transaction on the list of servers, in place of ten seconds.
	void EndServersIdleAfter(int Milliseconds) noexcept;
	// Name "": a store of its own. A name: the store kept under it for the life of the process.
	std::unique_ptr<IStore> MakeMemoryStore(const std::string& Name = "");
	// For tests, which wait for one transaction to wait for another, as PostgreSQL's pg_stat_activity tells of its own: how
	// many transactions of the memory stores of this program wait now for a row or a name another keeps.
	int64_t TransactionsWaitingInMemory() noexcept;
	// Connects with libpq. `Schema` may be empty; both throw Strata::FError on failure.
	std::unique_ptr<IStore> MakePostgresStore(const std::string& Conninfo, const std::string& Schema);
	// The same for a database that PostgreSQL keeps the same as the main one and that is only read from, at one of the addresses
	// `Conninfo` has as its host (name=value pairs). Nothing is made there, and its transactions refuse every change.
	std::unique_ptr<IStore> MakePostgresReader(const std::string& Conninfo, const std::string& Schema);
	// For tests: how long an answer of such a one is waited for, in place of thirty seconds. Its connection is done with then.
	void GiveUpReadingAfter(int Milliseconds) noexcept;

	// "memory", "memory:<name>" (kept for the life of the process, for tests of a restart) or "postgres...".
	std::unique_ptr<IStore> MakeStore(const std::string& Storage);
} // namespace Strata::Core
