// Makes the tables what the installed apps' models say: columns, indexes, rules, link tables and the references
// between them. Only what is missing is made. FDatabase::Rebuild calls it before the models go live.
#include "models/Tables.h"
#include "Strata/Sdk.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/ParentPaths.h"
#include "models/Registry.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// The indexes a model's fields ask for; those of its links are made with the references (EnsureLinks).
		void EnsureIndexes(IStore& Store, const FModelClass& Model)
		{
			for (const FField& Field : Model.Fields)
			{
				if (Field.bInherited || !Field.Stored() || IsMany(Field.Type))
				{
					continue;
				}
				if (Field.bIndex)
				{
					Store.EnsureIndex(Model.Table, Field.Column, false);
				}
				if (Field.bTextIndex)
				{
					Store.EnsureIndex(Model.Table, Field.Column, true);
				}
			}
		}

		// A table for every model that holds records, with its columns, indexes and rules.
		void EnsureRecordTables(IStore& Store, const FRegistry& Next, std::vector<FMovedColumn>& Moved, const std::set<std::string>& Later)
		{
			for (const auto& Model : Next.AllModels())
			{
				if (Model->bAbstract)
				{
					continue;
				}
				std::vector<FColumnSpec> ColumnList;
				for (const FField& Field : Model->Fields)
				{
					if (!Field.bInherited && Field.Stored())
					{
						ColumnList.push_back({.Name = Field.Column, .Type = Field.Type, .bRequired = Field.Required(), .Digits = Field.Digits, .Formerly = Field.Formerly});
					}
				}
				std::vector<FMovedColumn> Renamed = Store.EnsureTable(Model->Table, ColumnList);
				std::ranges::move(Renamed, std::back_inserter(Moved));
				if (Later.contains(Model->Table))
				{
					continue;
				}
				EnsureIndexes(Store, *Model);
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

		// The link tables of lists, and the references between tables: none is made to a record that is not there.
		void EnsureLinks(IStore& Store, const FRegistry& Next, const std::set<std::string>& Later)
		{
			for (const auto& Model : Next.AllModels())
			{
				if (Model->bAbstract)
				{
					continue;
				}
				for (const FField& Field : Model->Fields)
				{
					if (!Field.bInherited && Field.Type == ST_F_MANY2MANY && !Field.Computed())
					{
						Store.EnsureRelation(FRelSpec{.Table = Field.RelationTableName, .HolderColumn = Field.RelationColumn1, .LinkedColumn = Field.RelationColumn2});
						// The links go with the records on either side, and none is made to a record that is not there.
						Store.EnsureReference(Field.RelationTableName, Field.RelationColumn1, Model->Table, ST_OD_CASCADE); // untested: a record's own links are taken away with it by BaseUnlink already; this is the database's second guard
						Store.EnsureReference(Field.RelationTableName, Field.RelationColumn2, Field.LinkedModel->Table, ST_OD_CASCADE);
					}
				}
			}
			for (const auto& Model : Next.AllModels())
			{
				for (const auto& [Owner, Slot] : Model->Referrers)
				{
					if (Later.contains(Owner->Table))
					{
						continue;
					}
					if (Owner->IsKeptByHost(NumberAs<int>(Slot)))
					{ // who made and changed a record: always somebody who is there, and cleared when a user is deleted (BaseUnlink),
						// so that not every row of every table pays PostgreSQL for two checks (the owner's decision, 2026-12-11)
						Store.DropReference(Owner->Table, Owner->Fields.at(Slot).Column); // untested: only a database from before that decision has such a check to drop
						continue;
					}
					Store.EnsureReference(Owner->Table, Owner->Fields.at(Slot).Column, Model->Table, Owner->Fields.at(Slot).Ondelete);
					// Finding the records that point at one (an order's lines, what a delete touches) must not read the whole table.
					// Not for create_uid and write_uid, as in Odoo: every table has them, every insert would pay for two
					// more indexes, and users are archived rather than deleted.
					Store.EnsureIndex(Owner->Table, Owner->Fields.at(Slot).Column, false); // untested: an index only makes the finding faster
				}
			}
		}

		// Has the database note every change of what rights and settings are worked out from: the access tables, their links
		// and the settings' own rows.
		void WatchAccess(IStore& Store, const FRegistry& Next)
		{
			std::map<std::string, std::set<std::string>> Tables;
			for (const auto& Model : Next.AllModels())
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
			std::vector<FWatchedTable> Watched;
			Watched.reserve(Tables.size());
			for (const auto& [Table, Columns] : Tables)
			{
				Watched.push_back({.Table = Table, .Columns = {Columns.begin(), Columns.end()}});
			}
			Store.EnsureWatched(Watched);
		}
	} // namespace

	void EnsureTables(IStore& Store, const FRegistry& Next, std::vector<FMovedColumn>& Moved, const std::set<std::string>& Later)
	{
		EnsureRecordTables(Store, Next, Moved, Later);
		EnsureLinks(Store, Next, Later);
		WatchAccess(Store, Next);
	}

} // namespace Strata::Core
