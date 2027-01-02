// Rows and links held back (PostgresHeldRows.h): how they are put together, changed while they wait, and sent.

#include "storage/PostgresHeldRows.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "storage/PostgresQuery.h"
#include "storage/PostgresSql.h"
#include "storage/PostgresWire.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	void FHeldRows::EndBatch(bool bKeep)
	{
		if (BatchDepth == 0)
		{
			return; // a rollback ended it
		}
		--BatchDepth;
		if (BatchDepth == 0)
		{
			if (bKeep)
			{
				Send();
			}
			else
			{
				Forget();
			}
		}
	}

	void FHeldRows::AddRow(const std::string& Table, st_id Id, const FRow& Row, const std::vector<std::string>& Links)
	{
		const size_t At = GroupFor(Table, Row, Links);
		std::vector<FVal> Line;
		Line.reserve(Row.size() + 1);
		Line.push_back(FVal::OfInt(Id));
		for (const auto& [Key, Value] : Row)
		{
			Line.push_back(Value);
		}
		std::vector<std::vector<FVal>>& Rows = Groups.at(At).Rows;
		Places[Table][Id] = {.Group = At, .Row = Rows.size()};
		Rows.push_back(std::move(Line));
		if (Rows.size() >= MostHeld) // untested: how much memory is used meanwhile, and nothing else
		{
			Send();
		}
	}

	// A row joins those of its table, unless something it links to is held after those:
	// orders and their lines made in turn go out as two groups, not as thousands.
	size_t FHeldRows::GroupFor(const std::string& Table, const FRow& Row, const std::vector<std::string>& Links)
	{
		std::string Shape;
		for (const auto& [Key, Value] : Row)
		{
			Shape += Key;
			Shape += ',';
		}
		for (size_t Back = Groups.size(); Back-- > 0;) // untested: only more groups, so slower
		{
			const FRowGroup& Earlier = Groups.at(Back);
			if (Earlier.Table == Table && Earlier.Shape == Shape) // untested (never so): only more groups, so slower
			{
				return Back; // untested: only more groups, so slower
			}
			if (std::ranges::find(Links, Earlier.Table) != Links.end()) // untested (always so): only more groups, so slower
			{
				break;
			}
		}
		FRowGroup Group;
		Group.Table = Table;
		Group.Shape = std::move(Shape);
		for (const auto& [Key, Value] : Row)
		{
			Group.Columns.push_back(Key);
		}
		Groups.push_back(std::move(Group));
		return Groups.size() - 1;
	}

	bool FHeldRows::ChangeRow(const std::string& Table, st_id Id, const std::vector<std::string>& Columns, const std::vector<FVal>& Values)
	{
		const std::unordered_map<st_id, FPlace>& Rows = Places[Table];
		const auto At = Rows.find(Id);
		if (At == Rows.end()) // untested (always so): the rows are then sent and changed in the database, which is only slower
		{
			return false;
		}
		FRowGroup& Group = Groups.at(At->second.Group);
		std::vector<size_t> Positions; // beside Columns; the id is the row's first value
		for (const std::string& Column : Columns)
		{
			const auto Found = std::ranges::find(Group.Columns, Column);
			if (Found == Group.Columns.end()) // untested: a held row carries every stored column of its model
			{
				return false; // untested: a held row carries every stored column of its model
			}
			Positions.push_back(NumberAs<size_t>(Found - Group.Columns.begin()) + 1);
		}
		for (const FVal& Value : Values)
		{
			if (IsLinkedLater(Value, At->second.Group)) // untested (always so): the rows are then sent and changed in the database, which is only slower
			{
				return false;
			}
		}
		std::vector<FVal>& Row = Group.Rows.at(At->second.Row);
		for (size_t Index = 0; Index < Positions.size(); ++Index)
		{
			Row.at(Positions.at(Index)) = Values.at(Index);
		}
		return true;
	}

	bool FHeldRows::Has(const std::string& Table, st_id Id) const
	{
		const auto Waiting = Places.find(Table);
		return Waiting != Places.end() && Waiting->second.contains(Id);
	}

	std::optional<std::vector<FVal>> FHeldRows::ValuesOf(const std::string& Table, st_id Id, const std::vector<std::string>& Columns) const
	{
		const FPlace At = Places.at(Table).at(Id);
		const FRowGroup& Group = Groups.at(At.Group);
		std::vector<FVal> Values;
		Values.reserve(Columns.size());
		for (const std::string& Column : Columns)
		{
			const auto Found = std::ranges::find(Group.Columns, Column);
			if (Found == Group.Columns.end())
			{
				return std::nullopt;
			}
			Values.push_back(Group.Rows.at(At.Row).at(NumberAs<size_t>(Found - Group.Columns.begin()) + 1)); // the id is the row's first value
		}
		return Values;
	}

	namespace
	{
		bool IsWhole(const FVal& Value) noexcept
		{
			return Value.Type == ST_INT || Value.Type == ST_REF;
		}
		// One column beside one value (FSearchText::Comparison). A comparison with a missing value, which is neither true nor
		// false to the database, is false here: every condition put together of such ones holds for the same rows then, as
		// "not" counts it as not holding there too (FSearchText::OfGroup).
		std::optional<bool> Compares(const FVal& Has, const FStoreTerm& Term)
		{
			const bool bEqual = Term.OperatorCode == ST_EQ;
			if (bEqual || Term.OperatorCode == ST_NE)
			{
				const bool bSameKind = (IsWhole(Has) && IsWhole(Term.Value)) || (Has.Type == ST_BOOL && Term.Value.Type == ST_BOOL);
				if (!Term.Values.empty() || (!bSameKind && !Has.IsNull() && !Term.Value.IsNull()))
				{
					return std::nullopt;
				}
				const bool bSame = Has.IsNull() || Term.Value.IsNull() ? Has.IsNull() && Term.Value.IsNull() : Has.IntValue == Term.Value.IntValue;
				return bSame == bEqual;
			}
			if ((Term.OperatorCode != ST_IN && Term.OperatorCode != ST_NOT_IN) || !Term.Values.empty() || (!IsWhole(Has) && !Has.IsNull()))
			{
				return std::nullopt;
			}
			const bool bAmong = !Has.IsNull() && std::ranges::find(Term.Ids, Has.IntValue) != Term.Ids.end();
			return bAmong == (Term.OperatorCode == ST_IN);
		}
	} // namespace

	std::optional<bool> FHeldRows::Meets(const FRowGroup& Group, const std::vector<FVal>& Row, const FStoreTerm& Term)
	{
		if (Term.Group == FStoreTerm::Leaf)
		{
			const auto Found = std::ranges::find(Group.Columns, Term.Column);
			if (Term.Link != nullptr || (Found == Group.Columns.end() && Term.Column != "id"))
			{
				return std::nullopt;
			}
			return Compares(Found == Group.Columns.end() ? Row.front() : Row.at(NumberAs<size_t>(Found - Group.Columns.begin()) + 1), Term); // the id is the row's first value
		}
		const bool bAny = Term.Group == FStoreTerm::Any;
		bool bHolds = !bAny;
		for (const FStoreTerm& Part : Term.Parts)
		{
			const std::optional<bool> One = Meets(Group, Row, Part);
			if (!One)
			{
				return std::nullopt;
			}
			bHolds = bAny ? bHolds || *One : bHolds && *One;
		}
		return bHolds != (Term.Group == FStoreTerm::Not);
	}

	std::optional<FHeldRows::FJudged> FHeldRows::Judge(const std::string& Table, const std::vector<FStoreTerm>& Terms, const std::vector<st_id>& Asked) const
	{
		FJudged Out;
		FStoreTerm All;
		All.Group = FStoreTerm::All;
		All.Parts = Terms;
		const auto Waiting = Places.find(Table);
		for (const st_id Id : std::set<st_id>(Asked.begin(), Asked.end()))
		{
			if (Waiting == Places.end() || !Waiting->second.contains(Id))
			{
				Out.NotHeld.push_back(Id);
				continue;
			}
			const FPlace At = Waiting->second.at(Id);
			const std::optional<bool> Holds = Meets(Groups.at(At.Group), Groups.at(At.Group).Rows.at(At.Row), All);
			if (!Holds)
			{
				return std::nullopt;
			}
			if (*Holds)
			{
				Out.Met.push_back(Id);
			}
		}
		return Out;
	}

	bool FHeldRows::IsRuledOut(const FRowGroup& Group, const std::vector<FVal>& Row, const std::vector<FStoreTerm>& Terms)
	{
		return std::ranges::any_of(Terms, [&](const FStoreTerm& Term)
		{
			const auto Found = std::ranges::find(Group.Columns, Term.Column);
			if (Term.Group != FStoreTerm::Leaf || Term.Link != nullptr || Term.OperatorCode != ST_EQ || Found == Group.Columns.end())
			{
				return false;
			}
			const FVal& Has = Row.at(NumberAs<size_t>(Found - Group.Columns.begin()) + 1); // the id is the row's first value
			// Only of two kinds is it known here what the database calls equal: whole numbers, and texts of the same bytes.
			return (IsWhole(Has) && IsWhole(Term.Value) && Has.IntValue != Term.Value.IntValue) || (Has.Type == ST_STR && Term.Value.Type == ST_STR && Has.StringValue != Term.Value.StringValue);
		});
	}

	bool FHeldRows::MayMeet(const std::string& Table, const std::vector<FStoreTerm>& Terms) const
	{
		const auto Waiting = Places.find(Table);
		if (Waiting == Places.end())
		{
			return false;
		}
		const auto Asked = std::ranges::find_if(Terms, [](const FStoreTerm& Term) noexcept
		{ return Term.Group == FStoreTerm::Leaf && Term.Link == nullptr && Term.Column == "id" && Term.OperatorCode == ST_IN; });
		if (Asked != Terms.end())
		{
			return std::ranges::any_of(Asked->Ids, [&](st_id Id)
			{
				const auto At = Waiting->second.find(Id);
				return At != Waiting->second.end() && !IsRuledOut(Groups.at(At->second.Group), Groups.at(At->second.Group).Rows.at(At->second.Row), Terms);
			});
		}
		return Waiting->second.size() > MostCompared || std::ranges::any_of(Groups, [&](const FRowGroup& Group)
		{
			return Group.Table == Table && !std::ranges::all_of(Group.Rows, [&](const std::vector<FVal>& Row)
			{ return IsRuledOut(Group, Row, Terms); });
		});
	}

	// Is the value a link to a row that goes out after those of this group? Both have to be there first.
	bool FHeldRows::IsLinkedLater(const FVal& Value, size_t Group) const
	{
		return Value.Type == ST_REF && std::ranges::any_of(Places, [&](const auto& Table)
		{
			const auto Linked = Table.second.find(Value.IntValue);
			const size_t LinkedGroup = Linked == Table.second.end() ? 0 : Linked->second.Group;
			return LinkedGroup > Group; // untested (always so; > as >=): the rows are then sent and changed in the database, which is only slower
		});
	}

	bool FHeldRows::IsLinkedByNobody(const std::string& Table, const std::string& Column, const std::string& Linked, const std::vector<st_id>& Ids) const
	{
		const auto Waiting = Places.find(Linked);
		if (Waiting == Places.end() || !std::ranges::all_of(Ids, [&](st_id Id)
		{ return Waiting->second.contains(Id); }))
		{
			return false;
		}
		size_t Looked = 0;
		for (const FRowGroup& Group : Groups)
		{
			const auto Found = std::ranges::find(Group.Columns, Column);
			if (Group.Table != Table || Found == Group.Columns.end())
			{
				continue;
			}
			const size_t At = NumberAs<size_t>(Found - Group.Columns.begin()) + 1; // the id is the row's first value
			Looked += Group.Rows.size();
			if (Looked > MostLookedThrough || std::ranges::any_of(Group.Rows, [&](const std::vector<FVal>& Row)
			{ return !Row.at(At).IsNull() && std::ranges::find(Ids, Row.at(At).IntValue) != Ids.end(); }))
			{
				return false;
			}
		}
		return true;
	}

	void FHeldRows::AddLinks(const FRelSpec& RelationTable, st_id FirstId, const std::vector<st_id>& SecondIds)
	{
		auto Group = std::ranges::find_if(LinkGroups, [&](const FLinkGroup& One) noexcept
		{ return One.RelationTable.Table == RelationTable.Table && One.RelationTable.HolderColumn == RelationTable.HolderColumn; }); // untested (never so): only more groups, so slower
		if (Group == LinkGroups.end())                                                                                               // untested (always so): only more groups, so slower
		{
			Group = LinkGroups.insert(Group, FLinkGroup{.RelationTable = RelationTable, .FirstIds = {}, .SecondIds = {}});
		}
		Group->FirstIds.insert(Group->FirstIds.end(), SecondIds.size(), FirstId);
		Group->SecondIds.insert(Group->SecondIds.end(), SecondIds.begin(), SecondIds.end());
	}

	void FHeldRows::SendAll()
	{
		const std::vector<FRowGroup> Work = std::move(Groups);
		const std::vector<FLinkGroup> Links = std::move(LinkGroups);
		Forget();
		for (const FRowGroup& Group : Work)
		{
			if (Group.Rows.size() < CopyFrom || !CopyRows(Group)) // untested: the two ways put in the same rows, at different speeds
			{
				InsertRows(Group);
			}
		}
		for (const FLinkGroup& Group : Links)
		{
			InsertLinks(Group);
		}
	}

	// The columns of a held group, the id first, as a statement names them.
	FSql FHeldRows::NamesOf(const FRowGroup& Group) const
	{
		FSql Names("id");
		for (const std::string& Column : Group.Columns)
		{
			Names += "," + Connection.QuotedName(Column);
		}
		return Names;
	}

	// A few rows: one statement that stays prepared. Each column travels as one array, so the
	// statement is the same whatever the number of rows.
	void FHeldRows::InsertRows(const FRowGroup& Group)
	{
		const size_t Width = Group.Columns.size() + 1;
		FSql Select("v.c0::bigint");
		FSql Aliases("c0");
		FSql Arrays("$1::text[]");
		for (size_t Column = 1; Column < Width; ++Column)
		{
			const FSql Alias = "c" + FSql::Number(NumberAs<int64_t>(Column));
			Select += ", v." + Alias + Types.CastTo(Group.Table, Group.Columns.at(Column - 1));
			Aliases += ", " + Alias;
			Arrays += ", " + FSql::Parameter(Column + 1) + "::text[]";
		}
		FParams Params;
		for (size_t Column = 0; Column < Width; ++Column)
		{
			Params.AddColumn(Group.Rows, 0, Group.Rows.size(), Column);
		}
		Connection.RunPrepared("INSERT INTO " + Connection.QuotedName(Group.Table) + " (" + NamesOf(Group) + ") SELECT " + Select + " FROM unnest(" + Arrays + ") AS v(" + Aliases + ")", Params, "inserting records");
	}

	// Many rows: PostgreSQL's fast road for loading a table, COPY in binary form. Measured with
	// 300,000 tasks, ten indexes on the table: 12 s, against 16.5 s for COPY in text form.
	// False: a column or a value has no binary form here, and nothing was sent.
	bool FHeldRows::CopyRows(const FRowGroup& Group)
	{
		std::vector<Wire::EForm> Forms{Wire::EForm::Int8};
		for (const std::string& Column : Group.Columns)
		{
			Forms.push_back(Wire::FormOf(Types.TypeOf(Group.Table, Column)));
		}
		// What COPY expects around the rows: a signature, two empty words; at the end a row of -1 columns.
		std::string Data("PGCOPY\n\377\r\n\0\0\0\0\0\0\0\0\0", 19);
		for (const std::vector<FVal>& Row : Group.Rows)
		{
			Wire::Put(Data, NumberAs<int16_t>(Row.size()));
			for (size_t Column = 0; Column < Row.size(); ++Column)
			{
				if (!Wire::PutValue(Data, Forms.at(Column), Row.at(Column))) // untested (always so): the other way is taken, with the same rows
				{
					return false;
				}
			}
		}
		Wire::Put(Data, int16_t{-1}); // untested: PostgreSQL takes the end of the data for the end as well
		Connection.CopyIn("COPY " + Connection.QuotedName(Group.Table) + " (" + NamesOf(Group) + ") FROM STDIN (FORMAT binary)", Data, "inserting records");
		return true;
	}

	void FHeldRows::InsertLinks(const FLinkGroup& Group)
	{
		const FRelSpec& RelationTable = Group.RelationTable;
		FParams Params;
		Params.AddIds(Group.FirstIds);
		Params.AddIds(Group.SecondIds);
		Connection.RunPrepared("INSERT INTO " + Connection.QuotedName(RelationTable.Table) + " (" + Connection.QuotedName(RelationTable.HolderColumn) + ", " + Connection.QuotedName(RelationTable.LinkedColumn) +
		                           ") SELECT * FROM unnest($1::bigint[], $2::bigint[]) ON CONFLICT DO NOTHING",
		                       Params, "adding links");
	}

} // namespace Strata::Core
