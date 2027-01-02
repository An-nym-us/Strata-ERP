// Makes the tables what the installed apps' models say: columns, indexes, rules, link tables and the references
// between them. Only what is missing is made. FDatabase::Rebuild calls it before the models go live.
#include "models/Tables.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/ParentPaths.h"
#include "models/Registry.h"
#include "storage/Store.h"

#include <algorithm>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// Whether the records a link of this model leads to are to find those that point at them: not who made and changed a record.
		bool IsLinkFollowedBack(const FModelClass& Owner, uint32_t Slot) noexcept
		{
			return !Owner.IsKeptByHost(NumberAs<int>(Slot));
		}

		// The class `There` has for the records of this table; none where it keeps them elsewhere, or has no such model.
		const FModelClass* SameTable(const FRegistry* There, const FModelClass& Model)
		{
			const FModelClass* const Before = (There == nullptr) ? nullptr : There->Get(Model.Name);
			return Before != nullptr && !Before->bAbstract && Before->Table == Model.Table ? Before : nullptr;
		}

		// The indexes a model's fields ask for, each by its column and whether it is of any part of a text; those of its links
		// are made with the references (EnsureLinks).
		std::vector<std::pair<std::string, bool>> IndexesOf(const FModelClass& Model)
		{
			std::vector<std::pair<std::string, bool>> Out;
			for (const FField& Field : Model.Fields)
			{
				if (Field.bInherited || !Field.Stored() || IsMany(Field.Type))
				{
					continue;
				}
				if (Field.bIndex)
				{
					Out.emplace_back(Field.Column, false);
				}
				if (Field.bTextIndex)
				{
					Out.emplace_back(Field.Column, true);
				}
			}
			return Out;
		}

		// Whether two conditions of rules are the same. One on linked records counts as another: no rule has one.
		bool AreSameTerms(const std::vector<FStoreTerm>& Left, const std::vector<FStoreTerm>& Right)
		{
			const auto IsSameValue = [](const FVal& One, const FVal& Other) noexcept
			{ return One.Type == Other.Type && (One.IsNull() || Compare(One, Other) == 0); };
			return std::ranges::equal(Left, Right, [&](const FStoreTerm& One, const FStoreTerm& Other)
			{
				return One.Column == Other.Column && One.OperatorCode == Other.OperatorCode && IsSameValue(One.Value, Other.Value) && One.Ids == Other.Ids &&
				       std::ranges::equal(One.Values, Other.Values, IsSameValue) && One.Link == Other.Link && One.Group == Other.Group && AreSameTerms(One.Parts, Other.Parts);
			});
		}

		// Whether two rules of one table are the same, whatever name the store keeps each under. What a rule says to people is not
		// the store's.
		bool IsSameRule(const FModelClass::FRule& Left, const FModelClass::FRule& Right)
		{
			const FStoreConstraint& One = Left.Store;
			const FStoreConstraint& Other = Right.Store;
			return Left.TextKey == Right.TextKey && One.Columns == Other.Columns && AreSameTerms(One.Check, Other.Check) && AreSameTerms(One.Among, Other.Among) &&
			       One.bEmptyIsValue == Other.bEmptyIsValue && One.bIndexOnly == Other.bIndexOnly && One.Falling == Other.Falling;
		}

		// Whether all that EnsureRecordRules makes for a table is there; its rules then get the names they are kept under.
		bool TakeRulesThere(const FModelClass* Before, FModelClass& Model)
		{
			if (Before == nullptr || IndexesOf(*Before) != IndexesOf(Model) || Before->bParentStore != Model.bParentStore || !std::ranges::equal(Before->Rules, Model.Rules, IsSameRule))
			{
				return false;
			}
			for (size_t At = 0; At < Model.Rules.size(); ++At)
			{
				Model.Rules.at(At).Store.Name = Before->Rules.at(At).Store.Name;
			}
			return true;
		}

		std::vector<FColumnSpec> ColumnsOf(const FModelClass& Model)
		{
			std::vector<FColumnSpec> Out;
			for (const FField& Field : Model.Fields)
			{
				if (!Field.bInherited && Field.Stored())
				{
					Out.push_back({.Name = Field.Column, .Type = Field.Type, .bRequired = Field.Required(), .Digits = Field.Digits, .Formerly = Field.Formerly});
				}
			}
			return Out;
		}

		// The indexes and rules of every table of records.
		void EnsureRecordRules(IStore& Store, const FRegistry& Next, const std::set<std::string>& Later, const FRegistry* There)
		{
			for (const auto& Model : Next.AllModels())
			{
				if (Model->bAbstract || Later.contains(Model->Table) || TakeRulesThere(SameTable(There, *Model), *Model))
				{
					continue;
				}
				for (const auto& [Column, bAnyPart] : IndexesOf(*Model))
				{
					Store.EnsureIndex(Model->Table, Column, bAnyPart);
				}
				std::vector<FStoreConstraint> Rules;
				for (const FModelClass::FRule& Rule : Model->Rules)
				{
					Rules.push_back(Rule.Store);
				}
				Rules = Store.EnsureConstraints(Model->Table, Rules);
				for (size_t At = 0; At < Rules.size(); ++At)
				{
					Model->Rules.at(At).Store.Name = Rules.at(At).Name;
				}
				if (Model->bParentStore)
				{
					FillParentPaths(Store, *Model);
				}
			}
		}

		// A column whose values are the ids of records of the table `Target`.
		struct FTableLink
		{
			enum class EKind : uint8_t
			{
				Pair,         // the first column of a list's table of links, which is made with both
				PairOther,    // the second one
				FollowedBack, // of a record, which the one it leads to is to find
				OneWay        // who made and changed a record: nobody asks from the other side
			};
			EKind Kind = EKind::Pair;
			std::string Table{}, Column{}, Target{};
			uint32_t Ondelete = 0;
			std::string Beside{}; // the other column of a pair
			auto operator<=>(const FTableLink&) const = default;
		};

		// Every link between the tables of these classes: those of lists first, then those of records.
		std::vector<FTableLink> LinksOf(const FRegistry& Registry)
		{
			std::vector<FTableLink> Out;
			for (const auto& Model : Registry.AllModels())
			{
				for (const FField& Field : Model->Fields)
				{
					if (!Model->bAbstract && !Field.bInherited && Field.Type == ST_F_MANY2MANY && !Field.Computed())
					{ // the links go with the records on either side, and none is made to a record that is not there
						Out.push_back({.Kind = FTableLink::EKind::Pair, .Table = Field.RelationTableName, .Column = Field.RelationColumn1, .Target = Model->Table, .Ondelete = ST_OD_CASCADE, .Beside = Field.RelationColumn2});
						Out.push_back({.Kind = FTableLink::EKind::PairOther, .Table = Field.RelationTableName, .Column = Field.RelationColumn2, .Target = Field.LinkedModel->Table, .Ondelete = ST_OD_CASCADE, .Beside = Field.RelationColumn1});
					}
				}
			}
			for (const auto& Model : Registry.AllModels())
			{
				for (const auto& [Owner, Slot] : Model->Referrers)
				{
					const FField& Field = Owner->Fields.at(Slot);
					Out.push_back({.Kind = IsLinkFollowedBack(*Owner, Slot) ? FTableLink::EKind::FollowedBack : FTableLink::EKind::OneWay, .Table = Owner->Table, .Column = Field.Column, .Target = Model->Table, .Ondelete = Field.Ondelete});
				}
			}
			return Out;
		}

		void EnsureLink(IStore& Store, const FTableLink& Link)
		{
			if (Link.Kind == FTableLink::EKind::OneWay)
			{ // who made and changed a record: always somebody who is there, and cleared when a user is deleted (BaseUnlink),
				// so that not every row of every table pays PostgreSQL for two checks (the owner's decision, 2026-12-11)
				Store.DropReference(Link.Table, Link.Column); // untested: only a database from before that decision has such a check to drop
				return;
			}
			if (Link.Kind == FTableLink::EKind::Pair)
			{
				Store.EnsureRelation(FRelSpec{.Table = Link.Table, .HolderColumn = Link.Column, .LinkedColumn = Link.Beside});
			}
			Store.EnsureReference(Link.Table, Link.Column, Link.Target, Link.Ondelete); // untested: a record's own links are taken away with it by BaseUnlink already; for a pair's first column this is the database's second guard
			if (Link.Kind == FTableLink::EKind::FollowedBack)
			{
				// Finding the records that point at one (an order's lines, what a delete touches) must not read the whole table.
				// Not for create_uid and write_uid, as in Odoo: every table has them, every insert would pay for two
				// more indexes, and users are archived rather than deleted.
				Store.EnsureIndex(Link.Table, Link.Column, false); // untested: an index only makes the finding faster
			}
		}

		// The link tables of lists, and the references between tables: none is made to a record that is not there.
		void EnsureLinks(IStore& Store, const FRegistry& Next, const std::set<std::string>& Later, const FRegistry* There)
		{
			const std::vector<FTableLink> Made = There == nullptr ? std::vector<FTableLink>() : LinksOf(*There);
			const std::set<FTableLink> Known(Made.begin(), Made.end());
			for (const FTableLink& Link : LinksOf(Next))
			{
				if (!Later.contains(Link.Table) && !Known.contains(Link)) // untested (without the second): what is there is only asked about once more
				{
					EnsureLink(Store, Link);
				}
			}
		}

		// The tables whose changes are noted, each with the columns that count; none: every column.
		std::map<std::string, std::set<std::string>> WatchedTables(const FRegistry& Registry)
		{
			std::map<std::string, std::set<std::string>> Tables;
			for (const auto& Model : Registry.AllModels())
			{
				if (!Model->bAccessTable && Model->NameText != "ir.setting")
				{
					continue;
				}
				std::set<std::string>& Columns = Tables[Model->Table];
				for (uint32_t Slot = 0; Slot < Model->Fields.size(); ++Slot)
				{
					const FField& Field = Model->Fields.at(Slot);
					const bool bCounts = Model->AccessSlots.empty() || (std::ranges::count(Model->AccessSlots, Slot) != 0);
					if (bCounts && Field.Type == ST_F_MANY2MANY)
					{
						Tables[Field.RelationTableName];
					}
					else if (bCounts && !Model->AccessSlots.empty() && Field.Stored())
					{
						Columns.insert(Field.Column);
					}
				}
			}
			return Tables;
		}

		// Has the database note every change of what rights and settings are worked out from: the access tables, their links
		// and the settings' own rows.
		void WatchAccess(IStore& Store, const FRegistry& Next, const FRegistry* There)
		{
			const std::map<std::string, std::set<std::string>> Tables = WatchedTables(Next);
			if (There != nullptr && WatchedTables(*There) == Tables) // untested (never so): what is there is only asked about once more
			{
				return;
			}
			std::vector<FWatchedTable> Watched;
			Watched.reserve(Tables.size());
			for (const auto& [Table, Columns] : Tables)
			{
				Watched.push_back({.Table = Table, .Columns = {Columns.begin(), Columns.end()}});
			}
			Store.EnsureWatched(Watched);
		}
	} // namespace

	bool HasIndex(const FModelClass& Model, const FField& Field)
	{
		if (Field.bInherited)
		{
			const FModelClass& Above = RequirePointed(Model.ModelRegistry->Get(Field.ParentModel));
			return HasIndex(Above, Above.RequireField(Field.Name));
		}
		if (Model.bAbstract || !Field.Stored() || IsMany(Field.Type))
		{
			return false;
		}
		const bool bLink = Field.Type == ST_F_MANY2ONE && (Field.LinkedModel != nullptr) && !Field.LinkedModel->bAbstract && IsLinkFollowedBack(Model, Field.Slot);
		return Field.bIndex || bLink || std::ranges::any_of(Model.Rules, [&](const FModelClass::FRule& Rule)
		{ return !Rule.Store.Columns.empty() && Rule.Store.Columns.front() == Field.Column && Rule.Store.Check.empty() && Rule.Store.Among.empty(); });
	}

	std::vector<FMovedColumn> ColumnsToMove(IStore& Store, const FRegistry& Next)
	{
		std::vector<FMovedColumn> Out;
		for (const auto& Model : Next.AllModels())
		{
			if (!Model->bAbstract)
			{
				std::ranges::copy_if(Store.MovesWaiting(Model->Table, ColumnsOf(*Model)), std::back_inserter(Out), [](const FMovedColumn& One) noexcept
				{ return !One.bOnlyOldLeft; });
			}
		}
		return Out;
	}

	void EnsureColumns(IStore& Store, const FRegistry& Next, const FRegistry* There, std::vector<FMovedColumn>& Moved)
	{
		for (const auto& Model : Next.AllModels())
		{
			if (Model->bAbstract)
			{
				continue;
			}
			const std::vector<FColumnSpec> Columns = ColumnsOf(*Model);
			const FModelClass* const Before = SameTable(There, *Model);
			if (Before != nullptr && ColumnsOf(*Before) == Columns) // untested: what is there is only gone over once more
			{
				continue;
			}
			for (FMovedColumn& One : Store.EnsureTable(Model->Table, Columns))
			{
				if (std::ranges::find(Moved, One) == Moved.end()) // untested (always so): a column that is moved twice goes only once
				{
					Moved.push_back(std::move(One));
				}
			}
		}
	}

	void EnsureRules(IStore& Store, const FRegistry& Next, const std::set<std::string>& Later, const FRegistry* There)
	{
		EnsureRecordRules(Store, Next, Later, There);
		EnsureLinks(Store, Next, Later, There);
		WatchAccess(Store, Next, There);
	}

} // namespace Strata::Core
