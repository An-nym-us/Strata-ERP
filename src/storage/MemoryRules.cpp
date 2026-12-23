// The rules of tables in memory (MemoryRules.h): checks on a row, and no two rows alike.
#include "storage/DatabaseNames.h"
#include "storage/MemoryRules.h"

namespace Strata::Core
{

	namespace
	{

		// Does a condition of a rule hold, where one on a missing value neither holds
		// nor fails, as in SQL: 1 holds, 0 fails, -1 cannot be told.
		int DoesRuleHold(FMemoryTables& Tables, st_id Id, const FMemoryRow& Row, const FStoreTerm& Term)
		{
			if (Term.Group == FStoreTerm::All || Term.Group == FStoreTerm::Not)
			{
				int All = 1;
				for (const FStoreTerm& Part : Term.Parts)
				{
					const int One = DoesRuleHold(Tables, Id, Row, Part);
					All = One == 0 ? 0 : (All == 0 ? 0 : (One < 0 ? -1 : All));
				}
				return Term.Group == FStoreTerm::Not && All >= 0 ? 1 - All : All;
			}
			if (Term.Group == FStoreTerm::Any)
			{
				int Any = 0;
				for (const FStoreTerm& Part : Term.Parts)
				{
					const int One = DoesRuleHold(Tables, Id, Row, Part);
					Any = One == 1 ? 1 : (Any == 1 ? 1 : (One < 0 ? -1 : Any));
				}
				return Any;
			}
			auto Found = Row.find(Term.Column);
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
			std::vector<const FVal*> Mine;
			for (const std::string& Column : Columns)
			{
				auto Found = Row.find(Column);
				const bool bMissing = Found == Row.end() || Found->second.IsNull();
				if (bMissing && !Rule.bEmptyIsValue)
				{
					return false; // a row with a missing value clashes with none, as in SQL
				}
				Mine.push_back(bMissing ? &None : &Found->second);
			}
			for (const auto& [OtherId, Other] : TableData.Rows)
			{
				if (OtherId == Id)
				{
					continue;
				}
				bool bSame = true;
				for (size_t Index = 0; bSame && Index < Columns.size(); ++Index)
				{
					auto Found = Other.find(Columns[Index]);
					const bool bMissing = Found == Other.end() || Found->second.IsNull();
					bSame = bMissing ? Mine[Index]->IsNull() : !Mine[Index]->IsNull() && Compare(Found->second, *Mine[Index]) == 0;
				}
				if (bSame)
				{
					return true;
				}
			}
			return false;
		}

	} // namespace

	std::vector<FStoreConstraint> FMemoryRules::Set(const std::string& Table, const std::vector<FStoreConstraint>& Rules)
	{
		std::set<std::string> Taken; // the names other tables keep
		for (const auto& [Other, List] : ByTable)
		{
			if (Other == Table)
			{
				continue;
			}
			for (const FStoreConstraint& Rule : List)
			{
				Taken.insert(Rule.Name);
			}
		}
		const auto Earlier = NamesByBase.find(Table);
		std::unordered_map<std::string, std::string> Kept;
		std::vector<FStoreConstraint> Named;
		for (const FStoreConstraint& Rule : Rules)
		{
			const std::string Base = Rule.Name;
			std::string Name;
			if (Earlier != NamesByBase.end())
			{
				const auto Was = Earlier->second.find(Base);
				if (Was != Earlier->second.end())
				{
					Name = Was->second;
				}
			}
			for (int Try = 0; Name.empty(); ++Try)
			{
				const std::string Candidate = ClashingName(Base, RuleClashKey(Table, Base), Try);
				if (!Taken.count(Candidate))
				{
					Name = Candidate;
				}
			}
			Taken.insert(Name);
			Kept[Base] = Name;
			FStoreConstraint One = Rule;
			One.Name = Name;
			Named.push_back(std::move(One));
		}
		if (Named.empty())
		{
			ByTable.erase(Table);
			NamesByBase.erase(Table);
		}
		else
		{
			ByTable[Table] = Named;
			NamesByBase[Table] = std::move(Kept);
		}
		return Named;
	}

	void FMemoryRules::Require(FMemoryTables& Tables, const std::string& Table, st_id Id, const FMemoryRow& Row) const
	{
		const auto Rules = ByTable.find(Table);
		if (Rules == ByTable.end())
		{
			return;
		}
		for (const FStoreConstraint& Rule : Rules->second)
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
