// The values the records that are there get for the fields an app brings: a field's default, or what is worked out for it.
#include "mounting/NewFields.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "mounting/FieldNotes.h"
#include "records/EnvParts.h"
#include "records/FilledFields.h"
#include "storage/Store.h"

#include <Strata/Base.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// Whether the app declares the model or extends it, in its code. One whose model it only takes fields from does neither: base has a part
		// in every model that way, and is set up before the others have given their new fields their defaults and run their steps.
		bool Declares(const std::string& App, const FModelClass& Model)
		{
			return std::ranges::any_of(Model.Defs, [&](const FModelDef* Definition)
			{ return RequirePointed(Definition).Name == Model.Name && !Definition->bFromRecords && Definition->App && Definition->App->Name == App; });
		}

		// Whether a field is filled as this app is set up.
		// review: a rule another app put in the place of this one's is worked out here, before that app's own new fields have their defaults
		bool IsFilledWith(const std::string& App, bool bDeclares, const FField& Field)
		{
			return !Field.bFromRecords && (bDeclares || std::ranges::find(Field.Apps, App) != Field.Apps.end());
		}

		// The records with a value in this column (ST_NE), or with none (ST_EQ).
		FStoreTerm WithValue(const FField& Field, uint32_t OperatorCode)
		{
			FStoreTerm Term;
			Term.Column = Field.Column;
			Term.OperatorCode = OperatorCode;
			return Term;
		}

		// Whether no record of a model has a value in this column.
		bool IsEmptyInAll(FEnv& Env, const FModelClass& Model, const FField& Field)
		{
			return Env.Store().Count(Model.Table, {WithValue(Field, ST_NE)}, 1) == 0; // access: none, whether any record has a value
		}

		FRow DefaultsOf(FEnv& Env, const FModelClass& Model, const std::vector<const FField*>& Fields)
		{
			const FVals Defaults = Base::DefaultGet(Strata::FEnv(Env.Raw())[Model.NameText]);
			FRow Values;
			for (const FField* const Each : Fields)
			{
				const FField& Field = RequirePointed(Each);
				Values.emplace_back(Field.Column, Checked(&Model, Field, Defaults.Get(NameToText(Field.Name)).Raw));
			}
			return Values;
		}

		// Gives these fields their defaults in the records that meet the conditions. They are only worked out once there is such a
		// record: of a new model there is none, and what works them out may look for records its app has not brought yet.
		void SetDefaults(FEnv& Env, const FModelClass& Model, const std::vector<const FField*>& Fields, const std::vector<FStoreTerm>& Among)
		{
			if (Fields.empty()) // untested (never so): no values are written to every record
			{
				return;
			}
			FRow Values;
			// access: none, a new column is filled for every record
			Env.Store().ForEachBatch(Model.Table, Among, [&](const std::vector<st_id>& Ids)
			{
				if (Values.empty()) // untested (always so): the same defaults, worked out again for every batch
				{
					Values = DefaultsOf(Env, Model, Fields);
				}
				Env.Store().Update(Model.Table, Ids, Values);
			});
		}
	} // namespace

	bool FFilling::IsBack(const FModelClass& Model, const FField& Field) const
	{
		return Kept.contains({Model.Table, Field.Column});
	}

	bool FFilling::WasThere(const FModelClass& Model, const FField& Field) const
	{
		return Known.contains({Model.Table, Field.Column}) || std::ranges::any_of(Field.Formerly, [&](const std::string& Former)
		{ return Known.contains({Model.Table, Former}); });
	}

	void FillDefaults(FEnv& Env, const std::string& App, FFilling& Filling)
	{
		for (const auto& Model : Env.ModelRegistry->AllModels())
		{
			if (Model->bAbstract)
			{
				continue;
			}
			const bool bDeclares = Declares(App, *Model);
			std::vector<const FField*> New;
			for (const FField& Field : Model->Fields)
			{
				if (!IsFilledWith(App, bDeclares, Field))
				{
					continue;
				}
				const bool bHasDefault = (Field.DefaultMethodId != 0U) || !Model->Defaults.at(Field.Slot).IsNull();
				if (!bHasDefault || Field.bInherited) // a list of records never has one
				{
					continue;
				}
				if (Filling.IsBack(*Model, Field))
				{
					if (Field.Required())
					{ // records saved while it was gone have no value, and could not be saved again without one
						SetDefaults(Env, *Model, {&Field}, {WithValue(Field, ST_EQ)});
					}
				}
				else if ((Field.Required() || !Filling.WasThere(*Model, Field)) && IsEmptyInAll(Env, *Model, Field) && Filling.Filled.insert(&Field).second)
				{
					New.push_back(&Field);
				}
			}
			SetDefaults(Env, *Model, New, {});
		}
	}

	namespace
	{
		// Has these computed fields worked out for every record: when they are read or the transaction ends, or, of a table with
		// more records than are held in memory at once, by whoever goes through `Large`.
		void WorkOut(FEnv& Env, const FModelClass& Model, const std::vector<uint32_t>& Slots, FFilledFields::FByModel& Large)
		{
			// access: none, an upgrade settles a changed stored field for every record
			FStorePage Few;
			Few.Limit = RecordsAtOnce + 1;
			const std::vector<st_id> Ids = Slots.empty() ? std::vector<st_id>() : Env.Store().Search(Model.Table, {}, Few);
			if (Ids.size() > RecordsAtOnce)
			{
				Large[Model.Abi.index].insert(Slots.begin(), Slots.end());
				return;
			}
			for (const uint32_t Slot : Slots)
			{
				Env.Outdated.Add(Model.Abi.index, Slot, Ids);
				Env.FilledAnew.insert({Model.Abi.index, Slot});
			}
		}

		// Has the declared fields of a model worked out that are new or have another rule than their values: those of one that
		// is back, or whose app was not there meanwhile, only where nobody can have given them.
		std::vector<uint32_t> DeclaredToWorkOut(const FModelClass& Model, const std::map<std::pair<std::string, std::string>, FFieldNote>& Notes)
		{
			std::vector<uint32_t> Out;
			std::ranges::copy_if(Model.ComputedSlots, std::back_inserter(Out), [&](uint32_t Slot)
			{
				const FField& Field = Model.Fields.at(Slot);
				if (!Field.bFromRecords || !Field.Stored())
				{
					return false;
				}
				const auto Note = Notes.find({Model.Table, Field.Column});
				if (Note == Notes.end())
				{
					return true;
				}
				return Note->second.Rule.empty() ? !Field.bOverwritable : !IsWorkedOutBy(Note->second, Field);
			});
			return Out;
		}

		// What is noted of the fields, by table and column.
		std::map<std::pair<std::string, std::string>, FFieldNote> NotesByColumn(IStore& Store)
		{
			std::map<std::pair<std::string, std::string>, FFieldNote> Noted;
			for (const FFieldNote& Note : Store.LoadFieldNotes()) // access: none, what fields the apps had; no model reaches it
			{
				Noted.emplace(std::pair(Note.Table, Note.Column), Note);
			}
			return Noted;
		}

		// The declared fields of a model whose fixed value the records without one get: the new ones, and those that have to have one now.
		std::vector<const FField*> DeclaredToFill(const FModelClass& Model, const FRegistry* Before, const std::map<std::pair<std::string, std::string>, FFieldNote>& Noted)
		{
			std::vector<const FField*> Out;
			const FModelClass* const Old = (Before != nullptr) ? Before->Get(Model.Name) : nullptr;
			for (const FField& Field : Model.Fields)
			{
				if (!Field.bFromRecords || Field.bInherited || Model.bAbstract || Model.Defaults.at(Field.Slot).IsNull())
				{
					continue;
				}
				const FField* const Was = (Old != nullptr) ? Old->FieldNamed(Field.Name) : nullptr;
				const bool bNeededNow = Field.Required() && (Was == nullptr || !Was->Required());
				if (bNeededNow || !Noted.contains({Model.Table, Field.Column}))
				{
					Out.push_back(&Field);
				}
			}
			return Out;
		}
	} // namespace

	int64_t ValuesToFill(IStore& Store, const FRegistry& Next, const FRegistry& Before, int64_t Most)
	{
		const auto Noted = NotesByColumn(Store);
		const auto There = Store.ColumnSorts();
		int64_t Count = 0;
		for (const auto& Model : Next.AllModels())
		{
			const auto Table = There.find(Model->Table);
			if (Model->bAbstract || Table == There.end()) // a model that is new has no records
			{
				continue;
			}
			std::vector<const FField*> Fields = DeclaredToFill(*Model, &Before, Noted);
			for (const uint32_t Slot : DeclaredToWorkOut(*Model, Noted))
			{
				Fields.push_back(&Model->Fields.at(Slot));
			}
			for (const FField* const Field : Fields)
			{
				const bool bFixed = !RequirePointed(Field).Computed() && Table->second.contains(Field->Column);
				const std::vector<FStoreTerm> Among = bFixed ? std::vector<FStoreTerm>{WithValue(*Field, ST_EQ)} : std::vector<FStoreTerm>{};
				Count += Store.Count(Model->Table, Among, NumberAs<uint32_t>(Most - Count + 1)); // access: none, how many values are to be written for everybody
				if (Count > Most)
				{
					return Count;
				}
			}
		}
		return Count;
	}

	// review: at a start nobody knows whether a field that was there had to have a value before: the records without one are looked for each time
	void FillDeclared(FEnv& Env, const FRegistry* Before)
	{
		const auto Noted = NotesByColumn(Env.Store());
		FFilledFields::FByModel Large;
		for (const auto& Model : Env.ModelRegistry->AllModels())
		{
			for (const FField* const Each : DeclaredToFill(*Model, Before, Noted))
			{
				const FField& Field = RequirePointed(Each);
				const FVal& Default = Model->Defaults.at(Field.Slot);
				// access: none, a new column is filled for every record
				Env.Store().ForEachBatch(Model->Table, {WithValue(Field, ST_EQ)}, [&](const std::vector<st_id>& Ids)
				{ Env.Store().Update(Model->Table, Ids, {{Field.Column, Checked(Model.get(), Field, Default.View())}}); });
			}
			if (!Model->bAbstract)
			{
				WorkOut(Env, *Model, DeclaredToWorkOut(*Model, Noted), Large);
			}
		}
		if (!Large.empty())
		{
			WorkOutInBatches(Env, std::move(Large));
		}
	}

	void FillComputed(FEnv& Env, const std::string& App, const FRegistry* Before, FFilling& Filling)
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
				const bool bRenamed = Old != nullptr && Was == nullptr && Filling.WasThere(*Model, Field);
				const bool bGiven = Field.bOverwritable && (bRenamed || Filling.IsBack(*Model, Field)); // people may have given the values it kept themselves
				const bool bFill = (Before != nullptr) && !bGiven && ((Was == nullptr) || Was->ComputeName != Field.ComputeName || Was->Depends != Field.Depends);
				const bool bLeftEmpty = Field.bOverwritable && Filling.WasThere(*Model, Field); // by people, who may
				if ((bFill || (!bLeftEmpty && IsEmptyInAll(Env, *Model, Field))) && Filling.Filled.insert(&Field).second)
				{
					New.push_back(Slot);
				}
			}
			WorkOut(Env, *Model, New, Large);
		}
		if (!Large.empty())
		{
			WorkOutInBatches(Env, std::move(Large));
		}
	}

} // namespace Strata::Core
