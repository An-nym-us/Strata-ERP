// Finding what goes with an app that is uninstalled (PartsThatGo.h).
#include "mounting/PartsThatGo.h"
#include "basics/Values.h"
#include "storage/Store.h"

#include <algorithm>
#include <ranges>

namespace Strata::Core
{

	std::string OwnerOf(const FModelClass& Model, const FField& Field)
	{
		return Field.Apps.empty() || Field.Apps.front() == "base" ? Model.OriginApp : Field.Apps.front();
	}

	FWhatGoes::FWhatGoes(const FRegistry& InWith, const FRegistry& InWithout, std::string InApp) noexcept
		: With(InWith), Without(InWithout), App(std::move(InApp))
	{
	}

	bool FWhatGoes::Goes(const FModelClass& Model) const
	{
		std::set<const FModelClass*> Asked;
		return Goes(Model, Asked);
	}

	bool FWhatGoes::Goes(const FModelClass& Model, std::set<const FModelClass*>& Asked) const
	{
		if (!Asked.insert(&Model).second || Without.get().Get(Model.Name) != nullptr)
		{
			return false;
		}
		if (!Model.bFromRecords || Model.OriginApp == App || Model.ListedBy == App)
		{
			return true;
		}
		if (Model.ShapedLike == 0)
		{
			return std::ranges::any_of(Model.Fields, [&](const FField& Field)
			{
				const bool bLivesByIt = Field.Name == Model.Through || (Field.Type == ST_F_MANY2ONE && Field.Required() && Field.Ondelete == ST_OD_CASCADE);
				return bLivesByIt && Goes(RequirePointed(With.get().Get(Field.Comodel)), Asked);
			});
		}
		// The table of a list goes with what its records look like, or with those whose they are.
		const FModelClass* const Holder = With.get().Get(Model.RequireField(FindPermanentName("res_id")).Comodel);
		const FModelClass* const Shape = With.get().Get(Model.ShapedLike);
		return Goes(RequirePointed(Shape), Asked) || Goes(RequirePointed(Holder), Asked);
	}

	bool FWhatGoes::Goes(const FModelClass& Model, const FField& Field) const
	{
		const FModelClass* const Now = Without.get().Get(Model.Name);
		if (Now != nullptr && Now->FieldNamed(Field.Name) != nullptr)
		{
			return false;
		}
		if (Goes(Model) || OwnerOf(Model, Field) == App || (!Field.bFromRecords && Now != nullptr))
		{
			return true;
		}
		// The database holds no link into a table that is not there.
		const FModelClass* const To = Field.Type == ST_F_MANY2ONE || Field.Type == ST_F_MANY2MANY ? With.get().Get(Field.Comodel) : nullptr;
		return To != nullptr && Goes(*To);
	}

	bool FWhatGoes::Waits(const FModelClass& Model, const FField& Field) const
	{
		const FModelClass* const Now = Without.get().Get(Model.Name);
		return (Now == nullptr || Now->FieldNamed(Field.Name) == nullptr) && !Goes(Model, Field);
	}

	std::vector<const FModelClass*> FWhatGoes::Models() const
	{
		std::vector<const FModelClass*> Found;
		for (const auto& Model : With.get().AllModels())
		{
			if (!Model->bAbstract && Goes(*Model))
			{
				Found.push_back(Model.get());
			}
		}
		return Found;
	}

	std::vector<std::string> FWhatGoes::ModelNames() const
	{
		std::vector<std::string> Names;
		for (const FModelClass* const Model : Models())
		{
			Names.push_back(Model->NameText);
		}
		return Names;
	}

	std::vector<std::pair<const FModelClass*, const FField*>> FWhatGoes::FileFields() const
	{
		std::vector<std::pair<const FModelClass*, const FField*>> Found;
		for (const auto& Model : With.get().AllModels())
		{
			if (Model->bAbstract || Goes(*Model))
			{
				continue;
			}
			const FModelClass* const Now = Without.get().Get(Model->Name);
			for (const uint32_t Slot : Model->FileSlots)
			{
				const FField& Field = Model->Fields.at(Slot);
				// One that is there still, and holds no files any more, goes as well.
				const bool bOther = Now != nullptr && Now->FieldNamed(Field.Name) != nullptr && std::ranges::none_of(Now->FileSlots, [&](uint32_t Other)
				{ return Now->Fields.at(Other).Name == Field.Name; });
				if (bOther || Goes(*Model, Field))
				{
					Found.emplace_back(Model.get(), &Field);
				}
			}
		}
		return Found;
	}

	FWhatGoes::FColumnsByTable FWhatGoes::ColumnsByTable(const FRegistry& Registry, bool bWaiting) const
	{
		FColumnsByTable Found;
		for (const auto& Model : Registry.AllModels())
		{
			if (Model->bAbstract)
			{
				continue;
			}
			if (!bWaiting || (Without.get().Get(Model->Name) == nullptr && !Goes(*Model)))
			{
				Found[Model->Table]; // also of a model that has no field left
			}
			for (const FField& Field : Model->Fields)
			{
				if (bWaiting && !Waits(*Model, Field))
				{
					continue;
				}
				Found[Model->Table].insert(Field.Column); // one that is not stored has no column there, and nothing is deleted for it
				if (!Field.RelationTableName.empty())     // untested (always so): the name of no table would be in both sets of classes
				{
					Found[Field.RelationTableName];
				}
			}
		}
		return Found;
	}

	FStoredParts FWhatGoes::Parts() const
	{
		FColumnsByTable Staying = ColumnsByTable(Without, false);
		for (auto& [Table, Columns] : ColumnsByTable(With, true))
		{
			Staying[Table].merge(Columns);
		}
		FStoredParts Parts;
		for (const auto& [Table, Columns] : ColumnsByTable(With, false))
		{
			const auto Stays = Staying.find(Table);
			if (Stays == Staying.end())
			{
				Parts.Tables.push_back(Table);
			}
			for (const std::string& Column : Columns)
			{
				if (Stays != Staying.end() && Stays->second.contains(Column))
				{
					continue;
				}
				Parts.Counters.push_back(CounterNameStart(Table, Column)); // an app installed again counts from the start
				if (Stays != Staying.end())
				{
					Parts.Columns.emplace_back(Table, Column);
				}
			}
		}
		return Parts;
	}
} // namespace Strata::Core
