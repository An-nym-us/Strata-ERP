// The rules of tables in memory (MemoryRules.h): checks on a row, and no two rows alike.
#include "storage/DatabaseNames.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "storage/MemoryRules.h"
#include "storage/MemoryTables.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// Does a condition of a rule hold, where one on a missing value neither holds
		// nor fails, as in SQL: 1 holds, 0 fails, -1 cannot be told.
		int DoesRuleHold(FMemoryTables& Tables, st_id Id, const FMemoryRow& Row, const FStoreTerm& Term);

		// The same for conditions that must all hold.
		int HoldAll(FMemoryTables& Tables, st_id Id, const FMemoryRow& Row, const std::vector<FStoreTerm>& Parts)
		{
			int All = 1;
			for (const FStoreTerm& Part : Parts)
			{
				const int One = DoesRuleHold(Tables, Id, Row, Part);
				if (One == 0)
				{
					All = 0;
				}
				else if (One < 0 && All != 0)
				{
					All = -1;
				}
			}
			return All;
		}
		// The same for conditions of which one must hold.
		int HoldsAny(FMemoryTables& Tables, st_id Id, const FMemoryRow& Row, const std::vector<FStoreTerm>& Parts)
		{
			int Any = 0;
			for (const FStoreTerm& Part : Parts)
			{
				const int One = DoesRuleHold(Tables, Id, Row, Part);
				if (One == 1)
				{
					Any = 1;
				}
				else if (One < 0 && Any != 1)
				{
					Any = -1;
				}
			}
			return Any;
		}

		int DoesRuleHold(FMemoryTables& Tables, st_id Id, const FMemoryRow& Row, const FStoreTerm& Term)
		{
			if (Term.Group == FStoreTerm::All || Term.Group == FStoreTerm::Not)
			{
				const int All = HoldAll(Tables, Id, Row, Term.Parts);
				return Term.Group == FStoreTerm::Not && All >= 0 ? 1 - All : All;
			}
			if (Term.Group == FStoreTerm::Any)
			{
				return HoldsAny(Tables, Id, Row, Term.Parts);
			}
			const auto Found = Row.find(Term.Column);
			const bool bMissing = Term.Column != "id" && (Found == Row.end() || Found->second.IsNull());
			const bool bAsksForNone = Term.Value.IsNull() && (Term.OperatorCode == ST_EQ || Term.OperatorCode == ST_NE);
			if (bMissing && !bAsksForNone)
			{
				return -1;
			}
			return Tables.MeetsOne(Id, Row, Term) ? 1 : 0;
		}

		// Is there another row with the same values in all of the rule's columns? A missing value is like none, unless the rule
		// counts it as a value.
		bool HasTwin(const FMemoryTable& TableData, st_id Id, const FMemoryRow& Row, const FStoreConstraint& Rule)
		{
			const std::vector<std::string>& Columns = Rule.Columns;
			static const FVal None;
			std::vector<std::reference_wrapper<const FVal>> Mine;
			for (const std::string& Column : Columns)
			{
				const auto Found = Row.find(Column);
				const bool bMissing = Found == Row.end() || Found->second.IsNull();
				if (bMissing && !Rule.bEmptyIsValue)
				{
					return false; // a row with a missing value clashes with none, as in SQL
				}
				Mine.emplace_back(bMissing ? None : Found->second);
			}
			for (const auto& [OtherId, Other] : TableData.Rows)
			{
				if (OtherId == Id)
				{
					continue;
				}
				const auto IsSame = [&Other](const std::string& Column, const FVal& Own)
				{
					const auto Found = Other.find(Column);
					const bool bMissing = Found == Other.end() || Found->second.IsNull();
					return bMissing ? Own.IsNull() : !Own.IsNull() && Compare(Found->second, Own) == 0;
				};
				if (std::ranges::equal(Columns, Mine, IsSame))
				{
					return true;
				}
			}
			return false;
		}

	} // namespace

	std::vector<FStoreConstraint> FMemoryRules::NamedAsKept(const std::string& Table, const std::vector<FStoreConstraint>& Rules) const
	{
		std::set<std::string> Taken; // the names other tables keep
		for (const auto& [Other, Kept] : ByTable)
		{
			if (Other == Table)
			{
				continue;
			}
			for (const FStoreConstraint& Rule : Kept.List)
			{
				Taken.insert(Rule.Name);
			}
		}
		const std::unordered_map<std::string, std::string> Earlier = KeptFor(Table).NamesByBase;
		std::vector<FStoreConstraint> Named;
		for (const FStoreConstraint& Rule : Rules)
		{
			const std::string Base = Rule.Name;
			const auto Was = Earlier.find(Base);
			std::string Name = Was == Earlier.end() ? "" : Was->second;
			for (int Try = 0; Name.empty(); ++Try)
			{
				const std::string Candidate = ClashingName(Base, RuleClashKey(Table, Base), Try);
				if (!Taken.contains(Candidate))
				{
					Name = Candidate;
				}
			}
			Taken.insert(Name);
			FStoreConstraint One = Rule;
			One.Name = Name;
			Named.push_back(std::move(One));
		}
		return Named;
	}

	std::vector<FStoreConstraint> FMemoryRules::Set(const std::string& Table, const std::vector<FStoreConstraint>& Rules)
	{
		std::vector<FStoreConstraint> Named = NamedAsKept(Table, Rules);
		FMemoryTableRules Kept{.List = Named};
		for (size_t Index = 0; Index < Rules.size(); ++Index)
		{
			Kept.NamesByBase[Rules.at(Index).Name] = Named.at(Index).Name;
		}
		Put(Table, std::move(Kept));
		return Named;
	}

	FMemoryTableRules FMemoryRules::KeptFor(const std::string& Table) const
	{
		const auto Kept = ByTable.find(Table);
		return Kept == ByTable.end() ? FMemoryTableRules{} : Kept->second;
	}

	void FMemoryRules::Put(const std::string& Table, FMemoryTableRules Kept)
	{
		if (Kept.List.empty())
		{
			ByTable.erase(Table);
		}
		else
		{
			ByTable[Table] = std::move(Kept);
		}
	}

	void FMemoryRules::Require(FMemoryTables& Tables, const std::string& Table, st_id Id, const FMemoryRow& Row) const
	{
		const auto Rules = ByTable.find(Table);
		if (Rules == ByTable.end())
		{
			return;
		}
		for (const FStoreConstraint& Rule : Rules->second.List)
		{
			if (Rule.bIndexOnly) // an index refuses nothing
			{
				continue;
			}
			for (const FStoreTerm& Term : Rule.Check)
			{
				if (DoesRuleHold(Tables, Id, Row, Term) == 0)
				{
					throw FStoreRefusal("23514", Rule.Name);
				}
			}
			if (!Rule.Columns.empty() && HasTwin(Tables.Table(Table), Id, Row, Rule))
			{
				throw FStoreRefusal("23505", Rule.Name);
			}
		}
	}

} // namespace Strata::Core
