// The tables and relation tables of a store kept in memory, and whether a record in them meets the conditions of a search.
// Nothing here locks: whoever calls holds the store's lock (StoreMemory.cpp).
#pragma once

#include "storage/RenamedColumns.h"
#include "storage/Store.h"

#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Strata::Core
{

	using FMemoryRow = std::unordered_map<std::string, FVal>;
	using FMemoryPair = std::pair<st_id, st_id>;

	// What was there before a transaction not yet saved first wrote a row or a pair, as everybody else still sees it (338):
	// none when it made it.
	template <class TValue>
	struct TLastSaved
	{
		const IStore* Writer = nullptr;
		std::optional<TValue> Before;
	};

	struct FMemoryTable
	{
		st_id Next = 1;
		std::map<st_id, FMemoryRow> Rows{};                  // as last written, saved or not
		std::map<st_id, TLastSaved<FMemoryRow>> LastSaved{}; // of those written by work not yet saved
	};
	// A relation table keeps its pairs in the column order it was first created with.
	struct FMemoryRelation
	{
		std::string HolderColumn{}, LinkedColumn{};
		std::set<FMemoryPair> Pairs{};
		std::map<FMemoryPair, TLastSaved<FMemoryPair>> LastSaved{};
	};

	namespace MemoryParts
	{
		template <class TKey, class TValue>
		const TKey& KeyOf(const std::pair<const TKey, TValue>& Entry) noexcept
		{
			return Entry.first;
		}
		template <class TKey, class TValue>
		const TValue& ValueOf(const std::pair<const TKey, TValue>& Entry) noexcept
		{
			return Entry.second;
		}
		inline const FMemoryPair& KeyOf(const FMemoryPair& Pair) noexcept
		{
			return Pair;
		}
		inline const FMemoryPair& ValueOf(const FMemoryPair& Pair) noexcept
		{
			return Pair;
		}
		const FMemoryPair& KeyOf(FMemoryPair&&) = delete; // of one that is gone at once, what is given back would be nothing
		const FMemoryPair& ValueOf(FMemoryPair&&) = delete;

		// What `Reader` sees under a key: its own writing, or what another's was written over; null when that is nothing.
		template <class TKept, class TSaved, class TKey>
		auto SeenAt(const TKept& Kept, const TSaved& Saved, const TKey& Key, const IStore* Reader) -> decltype(&ValueOf(*Kept.begin()))
		{
			const auto Was = Saved.find(Key);
			if (Was != Saved.end() && Was->second.Writer != Reader)
			{
				return Was->second.Before ? &*Was->second.Before : nullptr;
			}
			const auto Have = Kept.find(Key);
			return Have == Kept.end() ? nullptr : &ValueOf(*Have);
		}

		// Visit(key, value) for each that `Reader` sees, in the order of the keys, also those another took out and has not
		// saved yet, until it says false.
		// review: what others see of work not saved (338); a row let go of at a savepoint and written by another keeps that one's
		template <class TKept, class TSaved, class F>
		void ForEachSeen(const TKept& Kept, const TSaved& Saved, const IStore* Reader, const F& Visit)
		{
			auto Have = Kept.begin();
			for (auto Was = Saved.begin(); Was != Saved.end(); ++Was)
			{
				for (; Have != Kept.end() && KeyOf(*Have) < Was->first; ++Have)
				{
					if (!Visit(KeyOf(*Have), ValueOf(*Have)))
					{
						return;
					}
				}
				const bool bKept = Have != Kept.end() && !(Was->first < KeyOf(*Have));
				const auto* Seen = bKept ? &ValueOf(*Have) : nullptr;
				if (Was->second.Writer != Reader)
				{
					Seen = Was->second.Before ? &*Was->second.Before : nullptr;
				}
				if (Seen && !Visit(Was->first, *Seen))
				{
					return;
				}
				Have = bKept ? std::next(Have) : Have;
			}
			for (; Have != Kept.end(); ++Have)
			{
				if (!Visit(KeyOf(*Have), ValueOf(*Have)))
				{
					return;
				}
			}
		}

		// Before `Writer` first writes under a key: what was there, for the others (338).
		template <class TKept, class TSaved, class TKey>
		void KeepLastSaved(const TKept& Kept, TSaved& Saved, const TKey& Key, const IStore* Writer)
		{
			const auto Was = Saved.find(Key);
			const bool bWritten = Was != Saved.end();
			// untested (without "bWritten"): the end of the map would be read past, which only the sanitizers see
			if (bWritten && Was->second.Writer == Writer)
			{
				return;
			}
			const auto Have = Kept.find(Key);
			using FKeptValue = std::decay_t<decltype(ValueOf(*Have))>;
			std::optional<FKeptValue> Before = Have == Kept.end() ? std::nullopt : std::optional<FKeptValue>(ValueOf(*Have));
			if (bWritten)
			{
				Was->second.Writer = Writer;
				Was->second.Before = std::move(Before);
			}
			else
			{
				Saved.try_emplace(Key, Writer, std::move(Before));
			}
		}
	} // namespace MemoryParts

	class FMemoryTables
	{
	public:
		// The table of that name, made when missing.
		FMemoryTable& Table(const std::string& Name)
		{
			return Tables[Name];
		}
		[[nodiscard]] bool IsTable(const std::string& Name) const
		{
			return Tables.contains(Name);
		}
		// Visit(name, table) for each table there is.
		template <class F>
		void ForEachTable(const F& Visit) const
		{
			for (const auto& [Name, One] : Tables)
			{
				Visit(Name, One);
			}
		}
		// By a name a column of the table had, the column that holds its values.
		FColumnNotes& NotesOf(const std::string& Table)
		{
			return Notes[Table];
		}
		// The relation table as it is kept, to give back what was taken from it.
		[[nodiscard]] bool IsRelation(const std::string& Name) const
		{
			return Relations.contains(Name);
		}
		FMemoryRelation& KeptRelation(const std::string& Name)
		{
			return Relations[Name];
		}
		// The relation table `RelationTable` names, made when missing. A table kept under other
		// column names (from an app that left) is refused, never read as the other side.
		// `bSwapped`: its pairs have this side's ids second.
		FMemoryRelation& Relation(const FRelSpec& RelationTable, bool& bSwapped);
		// Takes one out with all it holds; none when it is not there.
		std::shared_ptr<const FMemoryTable> TakeTable(const std::string& Name);
		std::shared_ptr<const FMemoryRelation> TakeRelation(const std::string& Name);

		// From now on rows and pairs are read as this transaction sees them: what it wrote, and of the rest what was last saved.
		// The store's lock is taken again after every wait, and this with it.
		void ReadFor(const IStore* Store) noexcept
		{
			Reader = Store;
		}
		[[nodiscard]] const FMemoryRow* Seen(const FMemoryTable& Kept, st_id Id) const
		{
			return MemoryParts::SeenAt(Kept.Rows, Kept.LastSaved, Id, Reader);
		}
		[[nodiscard]] bool IsSeen(const FMemoryRelation& Kept, const FMemoryPair& Pair) const
		{
			return MemoryParts::SeenAt(Kept.Pairs, Kept.LastSaved, Pair, Reader) != nullptr;
		}
		// Visit(id, row) for each row seen, in the order of the ids, until it says false.
		template <class F>
		void ForEachSeen(const FMemoryTable& Kept, const F& Visit) const
		{
			MemoryParts::ForEachSeen(Kept.Rows, Kept.LastSaved, Reader, Visit);
		}
		template <class F>
		void ForEachSeen(const FMemoryRelation& Kept, const F& Visit) const
		{
			MemoryParts::ForEachSeen(Kept.Pairs, Kept.LastSaved, Reader, [&](const FMemoryPair& Pair, const FMemoryPair&)
			{
				Visit(Pair);
				return true;
			});
		}
		// Before the transaction read for writes a row or a pair the first time: what the others go on seeing until it ends.
		void KeepLastSaved(FMemoryTable& Kept, st_id Id)
		{
			MemoryParts::KeepLastSaved(Kept.Rows, Kept.LastSaved, Id, Reader);
		}
		void KeepLastSaved(FMemoryRelation& Kept, const FMemoryPair& Pair)
		{
			MemoryParts::KeepLastSaved(Kept.Pairs, Kept.LastSaved, Pair, Reader);
		}
		// The transaction read for has ended, saved or taken back: what it wrote in these tables is what everybody sees.
		void ForgetLastSaved(const std::set<std::string>& Written);

		// What the record at the end of some links holds in a column; nothing where a link is empty.
		FVal CellAt(st_id Id, const FMemoryRow& Row, const FStorePath& Through, const std::string& Column);

		bool MeetsConditions(st_id Id, const FMemoryRow& Row, const std::vector<FStoreTerm>& Terms);
		bool MeetsOne(st_id Id, const FMemoryRow& Row, const FStoreTerm& Term);

	private:
		friend class FRememberLinks;

		bool IsLinkedRecordMatching(st_id Id, const FMemoryRow& Row, const FStoreLink& Link);
		bool IsParentMatching(const FMemoryRow& Row, const FStoreLink& Link);
		// Whether a child, or a record related through a relation table, of the record `Id` meets Link.Terms.
		bool IsLinkMatching(st_id Id, const FStoreLink& Link);
		// The records that have such a child or related record: the other table read once.
		std::unordered_set<st_id> FindLinkedMatches(const FStoreLink& Link);

		const IStore* Reader = nullptr;
		std::unordered_map<std::string, FMemoryTable> Tables{};
		std::unordered_map<std::string, FMemoryRelation> Relations{};
		std::unordered_map<std::string, FColumnNotes> Notes{};
		// While a question is answered (FRememberLinks), what FindLinkedMatches found for each of its links.
		bool bRemembering = false;
		std::unordered_map<const FStoreLink*, std::unordered_set<st_id>> Remembered{};
	};

	// Kept while one question about a table is answered, under the store's lock: each link through children or a relation
	// table is then read once, not once for each row the question looks at. Nothing is kept past it, as rows may change
	// between two questions.
	class FRememberLinks
	{
	public:
		explicit FRememberLinks(FMemoryTables& Kept) noexcept
			: Tables(Kept)
		{
			Tables.bRemembering = true; // untested: left out, each row reads the other table again, as before (problem 335)
		}
		~FRememberLinks()
		{
			Tables.bRemembering = false; // untested: no check of a table's rules looks through a link yet, outside of a question
			Tables.Remembered.clear();
		}
		FRememberLinks(const FRememberLinks&) = delete;
		FRememberLinks& operator=(const FRememberLinks&) = delete;
		FRememberLinks(FRememberLinks&&) = delete;
		FRememberLinks& operator=(FRememberLinks&&) = delete;

	private:
		FMemoryTables& Tables;
	};

} // namespace Strata::Core
