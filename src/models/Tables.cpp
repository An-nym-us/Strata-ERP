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
		void EnsureRecordRules(IStore& Store, const FRegistry& Next, const std::set<std::string>& Later)
		{
			for (const auto& Model : Next.AllModels())
			{
				if (Model->bAbstract || Later.contains(Model->Table))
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
					if (!IsLinkFollowedBack(*Owner, Slot))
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

	void EnsureColumns(IStore& Store, const FRegistry& Next, const FRegistry* Had, std::vector<FMovedColumn>& Moved)
	{
		for (const auto& Model : Next.AllModels())
		{
			if (Model->bAbstract)
			{
				continue;
			}
			const std::vector<FColumnSpec> Columns = ColumnsOf(*Model);
			const FModelClass* const Before = (Had == nullptr) ? nullptr : Had->Get(Model->Name);
			if (Before != nullptr && ColumnsOf(*Before).size() == Columns.size()) // untested: what is there is only gone over once more
			{                                                                     // classes that are more than `Had` only add fields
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

	void EnsureRules(IStore& Store, const FRegistry& Next, const std::set<std::string>& Later)
	{
		EnsureRecordRules(Store, Next, Later);
		EnsureLinks(Store, Next, Later);
		WatchAccess(Store, Next);
	}

} // namespace Strata::Core
