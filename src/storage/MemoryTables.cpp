// The tables of a store kept in memory (MemoryTables.h): how records are followed along their links and compared.
#include "storage/MemoryTables.h"
#include "Strata/Sdk.h"
#include "basics/UnicodeLibrary.h"
#include "basics/Values.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// A text in lower case for a caseless comparison, as PostgreSQL reads UTF-8 text for ILIKE: by ICU, for every letter.
		std::string FoldCase(std::string_view Text)
		{
			std::string Out;
			if (Text.size() > size_t{INT32_MAX}) // untested: a text of 2 GB
			{
				Out = Lower(Text);
				return Out;
			}
			const TListView<const char> Bytes = Detail::ListOf(Text.data(), Text.size());
			const auto Length = NumberAs<int32_t>(Bytes.size());
			UErrorCode Trouble = U_ZERO_ERROR;
			int32_t Units = 0;
			u_strFromUTF8WithSub(nullptr, 0, &Units, Bytes.data(), Length, 0xFFFD, nullptr, &Trouble);
			std::vector<UChar> Wide(NumberAs<size_t>(std::max(Units, 1)));
			Trouble = U_ZERO_ERROR;
			u_strFromUTF8WithSub(Wide.data(), Units, nullptr, Bytes.data(), Length, 0xFFFD, nullptr, &Trouble);
			const int32_t Folded = u_strToLower(nullptr, 0, Wide.data(), Units, "und", &Trouble);
			std::vector<UChar> FoldedWide(NumberAs<size_t>(std::max(Folded, 1)));
			Trouble = U_ZERO_ERROR;
			u_strToLower(FoldedWide.data(), Folded, Wide.data(), Units, "und", &Trouble);
			int32_t OutLength = 0;
			u_strToUTF8(nullptr, 0, &OutLength, FoldedWide.data(), Folded, &Trouble);
			Out.assign(NumberAs<size_t>(std::max(OutLength, 1)), '\0');
			Trouble = U_ZERO_ERROR;
			u_strToUTF8(Out.data(), OutLength, nullptr, FoldedWide.data(), Folded, &Trouble);
			Out.resize(NumberAs<size_t>(OutLength));
			return Out;
		}

		// How many bytes a UTF-8 character has that begins with this one.
		size_t LengthByLead(unsigned char Lead) noexcept
		{
			if (Lead >= 0xF0)
			{
				return 4;
			}
			if (Lead >= 0xE0)
			{
				return 3;
			}
			return Lead >= 0xC0 ? 2 : 1;
		}

		// The bytes of the UTF-8 character that begins at `At`: one character is what PostgreSQL's _ stands for (305).
		size_t CharacterLength(std::string_view Text, size_t At)
		{
			return std::min(LengthByLead(NumberCutTo<unsigned char>(Text.at(At))), Text.size() - At);
		}

		// Does the text match a pattern where % is any text, _ any one character and \ makes the next one stand for itself,
		// as PostgreSQL's LIKE reads it? A pattern ending in \ is refused before it comes here.
		bool LikePattern(std::string_view Text, std::string_view Pattern)
		{
			size_t At = 0;
			size_t In = 0;
			size_t Star = std::string_view::npos;
			size_t Mark = 0;
			while (At < Text.size())
			{
				const bool bEscaped = In + 1 < Pattern.size() && Pattern.at(In) == '\\';
				if (!bEscaped && In < Pattern.size() && Pattern.at(In) == '%')
				{
					Star = In++;
					Mark = At;
				}
				else if (!bEscaped && In < Pattern.size() && Pattern.at(In) == '_')
				{
					++In;
					At += CharacterLength(Text, At);
				}
				else if (In < Pattern.size() && Pattern.at(In + (bEscaped ? 1 : 0)) == Text.at(At))
				{
					In += bEscaped ? 2 : 1;
					++At;
				}
				else if (Star != std::string_view::npos)
				{
					In = Star + 1;
					Mark += CharacterLength(Text, Mark);
					At = Mark;
				}
				else
				{
					return false;
				}
			}
			while (In < Pattern.size() && Pattern.at(In) == '%')
			{
				++In;
			}
			return In == Pattern.size();
		}

		bool DoesValueMatch(const FVal& Have, uint32_t OperatorCode, const FVal& Want)
		{
			switch (OperatorCode)
			{
				case ST_EQ:
					return Compare(Have, Want) == 0;
				case ST_NE:
					return Compare(Have, Want) != 0;
				case ST_LT:
					return !Have.IsNull() && Compare(Have, Want) < 0;
				case ST_LE:
					return !Have.IsNull() && Compare(Have, Want) <= 0;
				case ST_GT:
					return !Have.IsNull() && Compare(Have, Want) > 0;
				case ST_GE:
					return !Have.IsNull() && Compare(Have, Want) >= 0;
				case ST_LIKE:
					return Have.IsText() && Have.StringValue.find(Want.StringValue) != std::string::npos;
				case ST_ILIKE:
					return Have.IsText() && FoldCase(Have.StringValue).find(FoldCase(Want.StringValue)) != std::string::npos;
				case ST_NOT_LIKE:
					return !Have.IsText() || Have.StringValue.find(Want.StringValue) == std::string::npos;
				case ST_NOT_ILIKE:
					return !Have.IsText() || FoldCase(Have.StringValue).find(FoldCase(Want.StringValue)) == std::string::npos;
				case ST_EQ_LIKE:
					return Have.IsText() && LikePattern(Have.StringValue, Want.StringValue);
				case ST_EQ_ILIKE:
					return Have.IsText() && LikePattern(FoldCase(Have.StringValue), FoldCase(Want.StringValue));
				default:
					return false;
			}
		}

		// What a record holds in a column; its number is a column too.
		FVal CellOf(st_id Id, const FMemoryRow& Row, const std::string& Column)
		{
			if (Column == "id")
			{
				return FVal::OfInt(Id);
			}
			const auto Found = Row.find(Column);
			return Found == Row.end() ? FVal{} : Found->second;
		}

	} // namespace

	FMemoryRelation& FMemoryTables::Relation(const FRelSpec& RelationTable, bool& bSwapped)
	{
		auto FoundEntry = Relations.find(RelationTable.Table);
		if (FoundEntry == Relations.end())
		{
			if (Tables.contains(RelationTable.Table))
			{
				throw FError(RelationMismatch(RelationTable, "id, and those of a model"));
			}
			FoundEntry = Relations.try_emplace(RelationTable.Table, RelationTable.HolderColumn, RelationTable.LinkedColumn).first;
		}
		const FMemoryRelation& Have = FoundEntry->second;
		bSwapped = Have.HolderColumn != RelationTable.HolderColumn;
		if (bSwapped ? Have.HolderColumn != RelationTable.LinkedColumn || Have.LinkedColumn != RelationTable.HolderColumn : Have.LinkedColumn != RelationTable.LinkedColumn)
		{
			throw FError(RelationMismatch(RelationTable, Have.HolderColumn + ", " + Have.LinkedColumn));
		}
		return FoundEntry->second;
	}

	namespace
	{
		// Takes one out of a map, which stays where it is in memory; null when it is not there.
		template <class TKept>
		std::shared_ptr<const typename TKept::mapped_type> TakeOut(TKept& Kept, const std::string& Name)
		{
			const auto Taken = std::make_shared<typename TKept::node_type>(Kept.extract(Name));
			return Taken->empty() ? nullptr : std::shared_ptr<const typename TKept::mapped_type>(Taken, &Taken->mapped());
		}
	} // namespace

	std::shared_ptr<const FMemoryTable> FMemoryTables::TakeTable(const std::string& Name)
	{
		return TakeOut(Tables, Name);
	}

	std::shared_ptr<const FMemoryRelation> FMemoryTables::TakeRelation(const std::string& Name)
	{
		return TakeOut(Relations, Name);
	}

	void FMemoryTables::ForgetLastSaved(const std::set<std::string>& Written)
	{
		const auto Forget = [&](auto& Saved)
		{ std::erase_if(Saved, [&](const auto& Entry)
		  { return Entry.second.Writer == Reader; }); };
		for (const std::string& Name : Written)
		{ // a table or a relation table, or neither any more
			if (const auto Table = Tables.find(Name); Table != Tables.end())
			{
				Forget(Table->second.LastSaved);
			}
			if (const auto Relation = Relations.find(Name); Relation != Relations.end())
			{
				Forget(Relation->second.LastSaved);
			}
		}
	}

	FVal FMemoryTables::CellAt(st_id Id, const FMemoryRow& Row, const FStorePath& Through, const std::string& Column)
	{
		std::reference_wrapper<const FMemoryRow> At = Row;
		for (const FStoreStep& Step : Through)
		{
			const FVal Link = CellOf(Id, At, Step.Column);
			const FMemoryRow* const Next = Link.IsNull() ? nullptr : Seen(Table(Step.Table), Link.IntValue);
			if ((Next == nullptr) || !MeetsConditions(Link.IntValue, *Next, Step.Terms))
			{
				return FVal{};
			}
			At = *Next;
			Id = Link.IntValue;
		}
		return CellOf(Id, At, Column);
	}

	bool FMemoryTables::MeetsConditions(st_id Id, const FMemoryRow& Row, const std::vector<FStoreTerm>& Terms)
	{
		return std::ranges::all_of(Terms, [&](const FStoreTerm& Term)
		{ return MeetsOne(Id, Row, Term); });
	}

	bool FMemoryTables::MeetsOne(st_id Id, const FMemoryRow& Row, const FStoreTerm& Term)
	{
		if (Term.Group == FStoreTerm::All)
		{
			return MeetsConditions(Id, Row, Term.Parts);
		}
		if (Term.Group == FStoreTerm::Not)
		{
			return !MeetsConditions(Id, Row, Term.Parts);
		}
		if (Term.Group == FStoreTerm::Any)
		{
			return std::ranges::any_of(Term.Parts, [&](const FStoreTerm& Part)
			{ return MeetsOne(Id, Row, Part); });
		}
		if (Term.Link)
		{
			return IsLinkedRecordMatching(Id, Row, *Term.Link) != Term.Link->bNegate;
		}
		FVal Have;
		if (Term.Column == "id")
		{
			Have = FVal::OfInt(Id);
		}
		else
		{
			const auto Found = Row.find(Term.Column);
			if (Found != Row.end())
			{
				Have = Found->second;
			}
		}
		if (!Term.Values.empty())
		{
			return std::ranges::any_of(Term.Values, [&](const FVal& Value)
			{ return DoesValueMatch(Have, ST_EQ, Value); });
		}
		if (Term.OperatorCode == ST_IN || Term.OperatorCode == ST_NOT_IN)
		{
			const bool bIn = !Have.IsNull() && std::ranges::find(Term.Ids, Have.IntValue) != Term.Ids.end();
			return bIn == (Term.OperatorCode == ST_IN);
		}
		return DoesValueMatch(Have, Term.OperatorCode, Term.Value);
	}

	// Does a record linked to this one, in the way `Link` describes, meet Link.Terms?
	bool FMemoryTables::IsLinkedRecordMatching(st_id Id, const FMemoryRow& Row, const FStoreLink& Link)
	{
		return Link.Kind == FStoreLink::Parent ? IsParentMatching(Row, Link) : IsLinkMatching(Id, Link);
	}

	bool FMemoryTables::IsParentMatching(const FMemoryRow& Row, const FStoreLink& Link)
	{
		const auto Found = Row.find(Link.Column);
		if (Found == Row.end() || Found->second.IsNull())
		{
			return false;
		}
		const FMemoryRow* Parent = Seen(Table(Link.Table), Found->second.IntValue);
		// untested (without): a link leads to a row its reader sees, as the engine deletes or clears what points at a row before the row goes (the memory store checks no links itself)
		return (Parent != nullptr) && MeetsConditions(Found->second.IntValue, *Parent, Link.Terms);
	}

	bool FMemoryTables::IsLinkMatching(st_id Id, const FStoreLink& Link)
	{
		// untested: no check of a table's rules looks through a link yet; outside a question nothing may be kept, as rows change
		if (!bRemembering)
		{
			return FindLinkedMatches(Link).contains(Id);
		}
		auto Kept = Remembered.find(&Link);
		// untested: reading the other table again for each row gives the same answer, only later
		if (Kept == Remembered.end())
		{
			// speed: read once for the whole question; before, the other table was read again for every row (problem 335)
			std::unordered_set<st_id> Found = FindLinkedMatches(Link);
			Kept = Remembered.emplace(&Link, std::move(Found)).first;
		}
		return Kept->second.contains(Id);
	}

	std::unordered_set<st_id> FMemoryTables::FindLinkedMatches(const FStoreLink& Link)
	{
		std::unordered_set<st_id> Found;
		if (Link.Kind == FStoreLink::Children)
		{
			ForEachSeen(Table(Link.Table), [&](st_id ChildId, const FMemoryRow& ChildRow)
			{
				const auto Parent = ChildRow.find(Link.Column);
				// A row has a cell for each column of its table; a link cleared is id 0, nobody's; a parent found is looked at once.
				// untested: as said above, each of the first three only spares work
				if (Parent != ChildRow.end() && !Parent->second.IsNull() && !Found.contains(Parent->second.IntValue) && MeetsConditions(ChildId, ChildRow, Link.Terms))
				{
					Found.insert(Parent->second.IntValue);
				}
				return true;
			});
			return Found;
		}
		FMemoryTable& Other = Table(Link.Table);
		const auto Rit = Relations.find(Link.RelationTable);
		if (Rit == Relations.end())
		{
			return Found;
		}
		const bool bSwapped = Rit->second.HolderColumn != Link.RelationColumnMine;
		ForEachSeen(Rit->second, [&](const FMemoryPair& Pair)
		{
			const st_id Holder = bSwapped ? Pair.second : Pair.first;
			const st_id Linked = bSwapped ? Pair.first : Pair.second;
			// untested: a holder found already is only looked at again
			if (Found.contains(Holder))
			{
				return;
			}
			const FMemoryRow* Row = Seen(Other, Linked);
			if (Row && MeetsConditions(Linked, *Row, Link.Terms)) // untested (without): a pair's rows are there, as above
			{
				Found.insert(Holder);
			}
		});
		return Found;
	}

} // namespace Strata::Core
