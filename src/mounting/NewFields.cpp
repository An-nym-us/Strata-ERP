// The values the records that are there get for the fields an app brings: a field's default, or what is worked out for it.
#include "mounting/NewFields.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/EnvParts.h"
#include "records/FilledFields.h"
#include "storage/Store.h"

#include <Strata/Base.h>

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// Whether the app declares the model or extends it. One whose model it only takes fields from does neither: base has a part
		// in every model that way, and is set up before the others have given their new fields their defaults and run their steps.
		bool Declares(const std::string& App, const FModelClass& Model)
		{
			return std::ranges::any_of(Model.Defs, [&](const FModelDef* Definition)
			{ return RequirePointed(Definition).Name == Model.Name && Definition->App && Definition->App->Name == App; });
		}

		// Whether a field is filled as this app is set up.
		// review: a rule another app put in the place of this one's is worked out here, before that app's own new fields have their defaults
		bool IsFilledWith(const std::string& App, bool bDeclares, const FField& Field)
		{
			return bDeclares || std::ranges::find(Field.Apps, App) != Field.Apps.end();
		}

		// Whether no record of a model has a value in this column.
		bool IsEmptyInAll(FEnv& Env, const FModelClass& Model, const FField& Field)
		{
			FStoreTerm Valued;
			Valued.Column = Field.Column;
			Valued.OperatorCode = ST_NE;
			return Env.Store().Count(Model.Table, {Valued}, 1) == 0; // access: none, whether any record has a value
		}
	} // namespace

	void FillDefaults(FEnv& Env, const std::string& App, const FRegistry* Before, std::set<const FField*>& Filled)
	{
		for (const auto& Model : Env.ModelRegistry->AllModels())
		{
			const FModelClass* Old = (Before != nullptr) ? Before->Get(Model->Name) : nullptr;
			if (Model->bAbstract || ((Before != nullptr) && (Old == nullptr))) // untested (without "(Before && !Old)"): a new model has no records yet
			{
				continue;
			}
			const auto WasThere = [Old](const FField& Field)
			{ return std::ranges::any_of(Field.Formerly, [Old](const std::string& Former)
			  { return Old->Find(MakePermanentName(Former)) >= 0; }); };
			const bool bDeclares = Declares(App, *Model);
			std::vector<const FField*> New;
			for (const FField& Field : Model->Fields)
			{
				if (!IsFilledWith(App, bDeclares, Field))
				{
					continue;
				}
				const bool bHasDefault = (Field.DefaultMethodId != 0U) || !Model->Defaults.at(Field.Slot).IsNull();
				if (bHasDefault && !Field.bInherited && !IsMany(Field.Type) && ((Old != nullptr) ? Old->Find(Field.Name) < 0 && !WasThere(Field) : IsEmptyInAll(Env, *Model, Field)) && Filled.insert(&Field).second)
				{
					New.push_back(&Field);
				}
			}
			if (New.empty()) // untested (never so): no values are written to every record
			{
				continue;
			}
			const FVals Defaults = Base::DefaultGet(Strata::FEnv(Env.Raw())[Model->NameText]);
			FRow Values;
			for (const FField* const Each : New)
			{
				const FField& Field = RequirePointed(Each);
				Values.emplace_back(Field.Column, Checked(Model.get(), Field, Defaults.Get(NameToText(Field.Name)).Raw));
			}
			// access: none, a new column is filled for every record
			Env.Store().ForEachBatch(Model->Table, {}, [&](const std::vector<st_id>& Ids)
			{ Env.Store().Update(Model->Table, Ids, Values); });
		}
	}

	void FillComputed(FEnv& Env, const std::string& App, const FRegistry* Before, std::set<const FField*>& Filled)
	{
		FFilledFields::FByModel Large; // of tables of more records than are held in memory at once
		for (const auto& Model : Env.ModelRegistry->AllModels())
		{
			const bool bDeclares = Declares(App, *Model);
			const FModelClass* Old = (Before != nullptr) ? Before->Get(Model->Name) : nullptr;
			std::vector<uint32_t> New;
			for (const uint32_t Slot : Model->ComputedSlots)
			{
				const FField& Field = Model->Fields.at(Slot);
				if (!Field.Stored() || !IsFilledWith(App, bDeclares, Field))
				{
					continue;
				}
				const FField* const Was = (Old != nullptr) ? Old->FieldNamed(Field.Name) : nullptr;
				const bool bFill = (Before != nullptr) && ((Was == nullptr) || Was->ComputeName != Field.ComputeName || Was->Depends != Field.Depends);
				if ((bFill || (!IsMany(Field.Type) && IsEmptyInAll(Env, *Model, Field))) && Filled.insert(&Field).second)
				{
					New.push_back(Slot);
				}
			}
			// access: none, an upgrade settles a changed stored field for every record
			FStorePage Few;
			Few.Limit = RecordsAtOnce + 1;
			const std::vector<st_id> Ids = New.empty() ? std::vector<st_id>() : Env.Store().Search(Model->Table, {}, Few);
			if (Ids.size() > RecordsAtOnce)
			{
				Large[Model->Abi.index].insert(New.begin(), New.end());
				continue;
			}
			for (const uint32_t Slot : New)
			{
				Env.Outdated.Add(Model->Abi.index, Slot, Ids);
				Env.FilledAnew.insert({Model->Abi.index, Slot});
			}
		}
		if (!Large.empty())
		{
			WorkOutInBatches(Env, std::move(Large));
		}
	}

} // namespace Strata::Core
