// Writes the statements that search, count and total a table (PostgresSearch.h).

#include "storage/PostgresSearch.h"
#include "basics/Values.h"
#include "storage/PostgresConnection.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresSql.h"
#include "storage/Store.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <Strata/Sdk.h>

namespace Strata::Core
{

	FWrittenSql ComparisonSign(uint32_t OperatorCode) noexcept
	{
		switch (OperatorCode)
		{
			case ST_LT:
				return {" < "};
			case ST_LE:
				return {" <= "};
			case ST_GT:
				return {" > "};
			default:
				return {" >= "};
		}
	}

	namespace
	{
		// Which part of what was found is wanted.
		FSql PageText(const FStorePage& Page)
		{
			return ((Page.Limit != 0U) ? " LIMIT " + FSql::Number(Page.Limit) : FSql()) + ((Page.Offset != 0U) ? " OFFSET " + FSql::Number(Page.Offset) : FSql());
		}

		// Several parts, with `Between` between each two.
		void Append(FSql& Sql, FSqlView Between, FSqlView Part)
		{
			Sql += (Sql.IsEmpty() ? FSql() : Between) + Part;
		}
	} // namespace

	FSearchText::FSearchText(const FPostgresConnection& InConnection, const std::string& InTable, const std::vector<FStoreTerm>& Terms, FParams& InParams)
		: Connection(InConnection), Params(InParams), Table(Quoted(InTable)), Where(Conditions(Terms, "t0"))
	{
		Where = Where.IsEmpty() ? FSql() : " WHERE " + Where;
	}

	namespace
	{
		// The order of a page to its end, the record's own number last, as it decides between records alike in all the rest. A page
		// that ends before a record is read backwards: every key turned, which turns where records without a value stand too.
		std::vector<FStoreOrder> WholeOrder(const FStorePage& Page)
		{
			std::vector<FStoreOrder> Order = Page.Order;
			if (Order.empty() || Order.back().Column != "id" || !Order.back().Through.empty())
			{
				Order.push_back({.Column = "id", .bDescending = false, .Through = {}});
			}
			for (FStoreOrder& Key : Order)
			{
				Key.bDescending = Key.bDescending != Page.bBefore;
			}
			return Order;
		}
	} // namespace

	FSql FSearchText::Records(const FStorePage& Page, const std::vector<std::string>& ColumnList)
	{
		FSql Select("t0.id");
		FSql Order;
		for (const std::string& Column : ColumnList)
		{
			Select += ", t0." + Quoted(Column);
		}
		// Records alike in every key stand by their number, as in memory: one page goes on where the one before it ended.
		// speed: an index on a sorted column serves this with an incremental sort; one with id last would serve it whole
		for (const FStoreOrder& Key : WholeOrder(Page))
		{
			Append(Order, ", ", ColumnOf(Key.Through, Key.Column) + (Key.bDescending ? FSql(" DESC") : FSql()));
		}
		return "SELECT " + Select + " FROM " + Table + " t0" + Joins + Where + " ORDER BY " + Order + PageText(Page) +
		       (Page.bTakeFree ? FSql(" FOR NO KEY UPDATE OF t0 SKIP LOCKED") : FSql());
	}

	FSql FSearchText::StartKeys(const FStorePage& Page)
	{
		FSql Select;
		for (const FStoreOrder& Key : WholeOrder(Page))
		{
			Append(Select, ", ", ColumnOf(Key.Through, Key.Column));
		}
		FStoreTerm Itself;
		Itself.OperatorCode = ST_IN;
		Itself.Ids = {Page.From};
		const FSql Only = Comparison(Itself, "t0.id");
		return "SELECT " + Select + " FROM " + Table + " t0" + Joins + (Where.IsEmpty() ? " WHERE " + Only : Where + " AND " + Only);
	}

	FSql FSearchText::OneValue(FSqlView ColumnText, uint32_t OperatorCode, const FVal& Value)
	{
		FStoreTerm Term;
		Term.OperatorCode = OperatorCode;
		Term.Value = Value;
		return Comparison(Term, ColumnText);
	}

	FSql FSearchText::AfterStart(const std::vector<FStoreOrder>& Order, const std::vector<FVal>& Start, bool bAndItself)
	{
		// One way for each key: the keys before it as at the start, and it past the start's. Going up, no value is past every
		// value; going down, every value is past no value.
		FSql Any;
		FSql Same;
		for (size_t Index = 0; Index < Order.size(); ++Index)
		{
			const FSql Column = ColumnOf(Order.at(Index).Through, Order.at(Index).Column);
			const FVal& Was = Start.at(Index);
			FSql Past;
			if (!Order.at(Index).bDescending && !Was.IsNull())
			{
				Past = "(" + OneValue(Column, ST_GT, Was) + " OR " + Column + " IS NULL)";
			}
			else if (Order.at(Index).bDescending)
			{
				Past = Was.IsNull() ? Column + " IS NOT NULL" : OneValue(Column, ST_LT, Was);
			}
			if (!Past.IsEmpty())
			{
				Append(Any, " OR ", "(" + (Same.IsEmpty() ? FSql() : Same + " AND ") + Past + ")");
			}
			if (bAndItself || Index + 1 < Order.size()) // a value is only sent where the text asks for it
			{
				Append(Same, " AND ", Was.IsNull() ? Column + " IS NULL" : OneValue(Column, ST_EQ, Was));
			}
		}
		if (bAndItself)
		{
			Append(Any, " OR ", "(" + Same + ")");
		}
		return "(" + (Any.IsEmpty() ? FSql("FALSE") : Any) + ")";
	}

	bool FSearchText::HasOtherSide(const FStorePage& Page, const std::vector<FVal>& Start)
	{
		return WholeOrder(Page).at(0).bDescending == Start.at(0).IsNull();
	}

	FSql FSearchText::RecordsFrom(const FStorePage& Page, const std::vector<FVal>& Start, bool bOtherSide)
	{
		const std::vector<FStoreOrder> Order = WholeOrder(Page);
		const FSql First = ColumnOf(Order.at(0).Through, Order.at(0).Column);
		FSql Condition;
		if (bOtherSide)
		{ // all of them stand past the start
			Condition = First + (Order.at(0).bDescending ? FSql(" IS NOT NULL") : FSql(" IS NULL"));
		}
		else
		{ // the side of no value where the start is: the first key alone narrows it, as an index can
			const FSql Lead = Start.at(0).IsNull() ? First + " IS NULL" : OneValue(First, Order.at(0).bDescending ? ST_LE : ST_GE, Start.at(0));
			Condition = Lead + " AND " + AfterStart(Order, Start, !Page.bBefore);
		}
		FSql OrderText;
		for (const FStoreOrder& Key : Order)
		{
			Append(OrderText, ", ", ColumnOf(Key.Through, Key.Column) + (Key.bDescending ? FSql(" DESC") : FSql()));
		}
		return "SELECT t0.id FROM " + Table + " t0" + Joins + (Where.IsEmpty() ? " WHERE " + Condition : Where + " AND " + Condition) + " ORDER BY " + OrderText + PageText(Page);
	}

	FSql FSearchText::Count(uint32_t Most)
	{
		const FSql Rows = " FROM " + Table + " t0" + Where;
		return (Most != 0U) ? "SELECT count(*) FROM (SELECT 1" + Rows + " LIMIT " + FSql::Number(Most) + ") counted" : "SELECT count(*)" + Rows;
	}

	FSql FSearchText::ColumnOf(const FStorePath& Through, const std::string& Column)
	{
		FSql Alias("t0");
		std::string Way;
		for (const FStoreStep& Step : Through)
		{
			Way += Step.Column + "/";
			const FSql From = Alias + "." + Quoted(Step.Column);
			const auto [Known, bNew] = Joined.try_emplace(Way, "o" + FSql::Number(NumberAs<int64_t>(Joined.size())));
			Alias = Known->second;
			if (bNew)
			{
				const FSql Meets = Conditions(Step.Terms, Alias);
				Joins += " LEFT JOIN " + Quoted(Step.Table) + " " + Alias + " ON " + Alias + ".id = " + From + (Meets.IsEmpty() ? FSql() : " AND " + Meets);
			}
		}
		return Alias + "." + Quoted(Column);
	}

	// The conditions on the table known as `Alias`. Conditions on linked records become EXISTS
	// sub-selects, so the whole search stays one statement.
	FSql FSearchText::Conditions(const std::vector<FStoreTerm>& Terms, FSqlView Alias)
	{
		FSql Sql;
		for (const FStoreTerm& Term : Terms)
		{
			if (Term.Group != FStoreTerm::Leaf)
			{
				Append(Sql, " AND ", Combined(Term, Alias));
			}
			else
			{
				Append(Sql, " AND ", Term.Link ? OfLinked(*Term.Link, Alias) : Comparison(Term, Alias + "." + Quoted(Term.Column)));
			}
		}
		return Sql;
	}

	// All, any or not all of the conditions a term holds.
	FSql FSearchText::Combined(const FStoreTerm& Term, FSqlView Alias)
	{
		FSql Inner;
		if (Term.Group == FStoreTerm::Any)
		{
			for (const FStoreTerm& Part : Term.Parts)
			{
				Append(Inner, " OR ", "(" + Conditions({Part}, Alias) + ")");
			}
			return "(" + (Inner.IsEmpty() ? FSql("FALSE") : Inner) + ")";
		}
		Inner = Conditions(Term.Parts, Alias);
		Inner = "(" + (Inner.IsEmpty() ? FSql("TRUE") : Inner) + ")";
		// A comparison with a missing value is neither true nor false to PostgreSQL:
		// "not" counts it as not holding, the same as the comparison itself does.
		return Term.Group == FStoreTerm::Not ? "(" + Inner + " IS NOT TRUE)" : Inner;
	}

	// "A linked record exists that meets these conditions", or none does.
	FSql FSearchText::OfLinked(const FStoreLink& Link, FSqlView Alias)
	{
		const FSql Number = FSql::Number(++Aliases);
		const FSql LinkAlias = "t" + Number;
		FSql From = Quoted(Link.Table) + " " + LinkAlias;
		FSql Join;
		if (Link.Kind == FStoreLink::Parent)
		{
			Join = LinkAlias + ".id = " + Alias + "." + Quoted(Link.Column);
		}
		else if (Link.Kind == FStoreLink::Children)
		{
			Join = LinkAlias + "." + Quoted(Link.Column) + " = " + Alias + ".id";
		}
		else
		{
			From = Quoted(Link.RelationTable) + " r" + Number + " JOIN " + From + " ON " + LinkAlias + ".id = r" + Number + "." + Quoted(Link.RelationColumnOther);
			Join = "r" + Number + "." + Quoted(Link.RelationColumnMine) + " = " + Alias + ".id";
		}
		const FSql Inner = Conditions(Link.Terms, LinkAlias);
		return (Link.bNegate ? FSql("NOT ") : FSql()) + "EXISTS (SELECT 1 FROM " + From + " WHERE " + Join + (Inner.IsEmpty() ? FSql() : " AND " + Inner) + ")";
	}

	// One column beside one value.
	FSql FSearchText::Comparison(const FStoreTerm& Term, FSqlView ColumnText)
	{
		if (Term.OperatorCode == ST_EQ && Term.Value.IsNull())
		{
			return ColumnText + " IS NULL"; // an index answers this and "=", but not IS NOT DISTINCT FROM, which is both
		}
		if (!Term.Values.empty())
		{ // an array of what the column holds, which PostgreSQL tells from the column
			Params.AddList(Term.Values.size(), [&](size_t Index) -> const FVal&
			{ return Term.Values.at(Index); });
			return ColumnText + " = ANY(" + Params.LastPlace() + ")";
		}
		const bool bList = Term.OperatorCode == ST_IN || Term.OperatorCode == ST_NOT_IN;
		const bool bNotPart = Term.OperatorCode == ST_NOT_LIKE || Term.OperatorCode == ST_NOT_ILIKE;
		if (bList)
		{
			Params.AddIds(Term.Ids);
		}
		else if (bNotPart || Term.OperatorCode == ST_LIKE || Term.OperatorCode == ST_ILIKE)
		{
			Params.AddAnyPart(Term.Value);
		}
		else
		{
			Params.Add(Term.Value);
		}
		const FSql Value = Params.LastPlace();
		const FSql UnlessEmpty = "(" + ColumnText + " IS NULL OR " + ColumnText; // a missing value is not any of those asked about
		switch (Term.OperatorCode)
		{
			case ST_IN:
				return ColumnText + " = ANY(" + Value + "::bigint[])";
			case ST_NOT_IN:
				return UnlessEmpty + " <> ALL(" + Value + "::bigint[]))";
			case ST_LIKE:
			case ST_EQ_LIKE:
				return ColumnText + " LIKE " + Value + "::text";
			case ST_ILIKE:
			case ST_EQ_ILIKE:
				return ColumnText + " ILIKE " + Value + "::text";
			case ST_NOT_LIKE:
				return UnlessEmpty + " NOT LIKE " + Value + "::text)";
			case ST_NOT_ILIKE:
				return UnlessEmpty + " NOT ILIKE " + Value + "::text)";
			case ST_EQ:
				return ColumnText + " = " + Value;
			case ST_NE:
				return ColumnText + " IS DISTINCT FROM " + Value;
			case ST_LT:
			case ST_LE:
			case ST_GT:
			case ST_GE:
				return ColumnText + ComparisonSign(Term.OperatorCode) + Value;
			default:
				throw FError("unknown search operator");
		}
	}

	// What one grouping reads, the tables it needs going to `Joins`.
	FSql FSearchText::GroupColumn(const FStoreGroup& Group, size_t Place)
	{
		FSql Column;
		if (Group.RelationTable.Table.empty())
		{
			Column = ColumnOf(Group.Through, Group.Column);
			if (!Group.NoneWhere.empty())
			{
				Column = "CASE WHEN " + Conditions(Group.NoneWhere, "t0") + " THEN NULL ELSE " + Column + " END";
			}
		}
		else
		{
			const FSql Link = "links" + FSql::Number(NumberAs<int64_t>(Place));
			const FSql Holder = ColumnOf(Group.Through, "id");
			Column = Link + "." + Quoted(Group.RelationTable.LinkedColumn);
			Joins += " LEFT JOIN " + Quoted(Group.RelationTable.Table) + " " + Link + " ON " + Link + "." + Quoted(Group.RelationTable.HolderColumn) + " = " + Holder;
			if (Group.Only)
			{
				Params.AddIds(*Group.Only);
				Joins += " AND " + Column + " = ANY(" + Params.LastPlace() + "::bigint[])";
			}
		}
		if (!Group.Zone.empty())
		{ // kept in UTC, read on that clock
			Params.Push(Group.Zone);
			Column = "(" + Column + " AT TIME ZONE 'UTC' AT TIME ZONE " + Params.LastPlace() + "::text)";
		}
		if (Group.Ftype == ST_F_BOOL)
		{
			Column = "COALESCE(" + Column + ", false)"; // never set is not true: one group, as a search has it
		}
		if (!Group.Granularity.empty())
		{ // a parameter, as every value: the caller's check of the word is not what keeps the statement whole
			Params.Push(Group.Granularity);
			// untested (never so): it only takes longer
			const bool bDay = Group.Ftype == ST_F_DATE; // a date alone would go through the server's time zone, which takes half as long again
			Column = "date_trunc(" + Params.LastPlace() + "::text, " + Column + (bDay ? FSql("::timestamp)::date") : FSql(")"));
		}
		return Column;
	}

	namespace
	{
		// A total of one column, or how many records there are.
		FSql TotalOf(const FStoreAggregate& Total, FSqlView Column)
		{
			if (Total.TotalKind == EAggregate::Sum)
			{
				const FSql Sum = "sum(" + Column + ")";
				if (Total.Ftype != ST_F_INT)
				{
					return Sum + "::float8";
				}
				// Past the largest whole number, or the smallest, it is that one, as in memory (AddedWithin).
				return "CASE WHEN " + Sum + " > 9223372036854775807 THEN 9223372036854775807 WHEN " + Sum + " < -9223372036854775808 THEN (-9223372036854775808)::bigint ELSE " + Sum + "::bigint END";
			}
			if (Total.TotalKind == EAggregate::Average)
			{
				return "avg(" + Column + ")::float8";
			}
			if (Total.TotalKind == EAggregate::Least)
			{
				return "min(" + Column + ")";
			}
			if (Total.TotalKind == EAggregate::Most)
			{
				return "max(" + Column + ")";
			}
			if (Total.TotalKind == EAggregate::Filled)
			{
				return "count(" + Column + ")";
			}
			return Total.TotalKind == EAggregate::Different ? "count(DISTINCT " + Column + ")" : FSql("count(*)");
		}
	} // namespace

	FSql FSearchText::Totals(const std::vector<FStoreGroup>& By, const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page)
	{
		if (!Page.Sets.empty())
		{
			return TotalsBySets(By, Aggregates, Page);
		}
		FSql Select;
		FSql Keys;
		FSql Order;
		for (size_t Index = 0; Index < By.size(); ++Index)
		{
			Append(Select, ", ", GroupColumn(By.at(Index), Index));
			Append(Keys, ", ", FSql::Number(NumberAs<int64_t>(Index + 1)));
		}
		for (const FStoreAggregate& Total : Aggregates)
		{
			Append(Select, ", ", TotalOf(Total, Total.Column.empty() ? FSql() : ColumnOf(Total.Through, Total.Column)));
		}
		for (const auto& [Column, bDescending] : Page.ByResult)
		{
			Order += FSql::Number(NumberAs<int64_t>(Column) + 1) + (bDescending ? FSql(" DESC NULLS LAST, ") : FSql(", "));
		}
		return "SELECT " + (Select.IsEmpty() ? FSql("1") : Select) + " FROM " + Table + " t0" + Joins + Where + (Keys.IsEmpty() ? FSql() : " GROUP BY " + Keys + " ORDER BY " + Order + Keys) + PageText(Page);
	}

	FSql FSearchText::TotalsBySets(const std::vector<FStoreGroup>& By, const std::vector<FStoreAggregate>& Aggregates, const FStorePage& Page)
	{
		CheckSets(By, Page);
		uint64_t Used = 0; // a grouping no set groups by cannot be named in GROUPING(): it is read as no value
		for (const uint64_t Set : Page.Sets)
		{
			Used |= Set;
		}
		// The records are read once, their groupings and the columns to add up named, and every set is grouped from them.
		FSql Inner;
		FSql Shown;
		FSql Keys;
		FSql Totals;
		for (size_t Index = 0; Index < By.size(); ++Index)
		{
			const FSql Name = "g" + FSql::Number(NumberAs<int64_t>(Index));
			Append(Inner, ", ", GroupColumn(By.at(Index), Index) + " AS " + Name);
			Append(Shown, ", ", ((Used >> Index & 1U) != 0U) ? Name : FSql("NULL"));
			if ((Used >> Index & 1U) != 0U)
			{
				Append(Keys, ", ", Name);
			}
		}
		for (size_t Index = 0; Index < Aggregates.size(); ++Index)
		{
			const FStoreAggregate& Total = Aggregates.at(Index);
			const FSql Name = "v" + FSql::Number(NumberAs<int64_t>(Index));
			if (!Total.Column.empty())
			{
				Append(Inner, ", ", ColumnOf(Total.Through, Total.Column) + " AS " + Name);
			}
			Append(Totals, ", ", TotalOf(Total, Total.Column.empty() ? FSql() : Name));
		}
		return "SELECT " + SetPlace(Page.Sets, Used, By.size()) + ", " + Shown + ", " + Totals + " FROM (SELECT " + Inner + " FROM " + Table + " t0" + Joins + Where +
		       ") grouped GROUP BY GROUPING SETS (" + SetsText(Page.Sets, By.size()) + ") ORDER BY 1" + (Keys.IsEmpty() ? FSql() : ", " + Keys) + PageText(Page);
	}

	FSql FSearchText::FinestTotals(const std::vector<FStoreGroup>& By, const std::vector<FStoreAggregate>& Aggregates, uint32_t Limit)
	{
		FSql Inner;
		FSql Keys;
		FSql Ranks;
		for (size_t Index = 0; Index < By.size(); ++Index)
		{
			const FSql Name = "g" + FSql::Number(NumberAs<int64_t>(Index));
			Append(Inner, ", ", GroupColumn(By.at(Index), Index) + " AS " + Name);
			Append(Keys, ", ", FSql::Number(NumberAs<int64_t>(Index + 1)));
			Append(Ranks, ", ", "dense_rank() OVER (ORDER BY " + Name + ")"); // as ORDER BY has them: by the database's collation, none last
		}
		for (size_t Index = 0; Index < Aggregates.size(); ++Index)
		{
			const FStoreAggregate& Total = Aggregates.at(Index);
			Append(Inner, ", ", TotalOf(Total, Total.Column.empty() ? FSql() : ColumnOf(Total.Through, Total.Column)) + " AS t" + FSql::Number(NumberAs<int64_t>(Index)));
		}
		FStorePage Page;
		Page.Limit = Limit;
		return "SELECT *, " + Ranks + " FROM (SELECT " + Inner + " FROM " + Table + " t0" + Joins + Where + " GROUP BY " + Keys + ") grouped" + PageText(Page);
	}

	// Which of `Sets` a line belongs to. GROUPING() has a bit for each grouping it names that the line is not grouped by,
	// the first the highest; it names those some set uses.
	FSql FSearchText::SetPlace(const std::vector<uint64_t>& Sets, uint64_t Used, size_t Count)
	{
		if (Used == 0U)
		{
			return FSql("0"); // the whole alone: one set
		}
		FSql Keys;
		FSql Place;
		size_t Named = 0;
		for (size_t Index = 0; Index < Count; ++Index)
		{
			if ((Used >> Index & 1U) != 0U)
			{
				Append(Keys, ", ", "g" + FSql::Number(NumberAs<int64_t>(Index)));
				++Named;
			}
		}
		for (size_t Index = 0; Index < Sets.size(); ++Index)
		{
			uint64_t Left = 0;
			size_t Bit = 0;
			for (size_t Key = 0; Key < Count; ++Key)
			{
				if ((Used >> Key & 1U) != 0U)
				{
					Left |= ((Sets.at(Index) >> Key & 1U) != 0U) ? 0 : uint64_t{1} << (Named - 1 - Bit);
					++Bit;
				}
			}
			Place += " WHEN " + FSql::Number(NumberAs<int64_t>(Left)) + " THEN " + FSql::Number(NumberAs<int64_t>(Index));
		}
		return "CASE GROUPING(" + Keys + ")" + Place + " END";
	}

	FSql FSearchText::SetsText(const std::vector<uint64_t>& Sets, size_t Count)
	{
		FSql Out;
		for (const uint64_t Set : Sets)
		{
			FSql Own;
			for (size_t Key = 0; Key < Count; ++Key)
			{
				if ((Set >> Key & 1U) != 0U)
				{
					Append(Own, ", ", "g" + FSql::Number(NumberAs<int64_t>(Key)));
				}
			}
			Append(Out, ", ", "(" + Own + ")");
		}
		return Out;
	}

} // namespace Strata::Core
