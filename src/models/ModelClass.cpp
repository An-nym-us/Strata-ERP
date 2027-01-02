// What a model class does with its own data: its method chains, the places of its fields, and what it tells people.
#include "models/ModelClass.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"

#include "basics/Texts.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	void FMethodChains::Link(const std::vector<const FModelDef*>& Definitions, uint32_t Count)
	{
		Versions.assign(Count, {});
		for (const FModelDef* ModelDef : Definitions)
		{
			for (const FMethodImpl& Impl : ModelDef->Methods)
			{
				if (Impl.Method >= Count)
				{
					continue;
				}
				FVersions& Known = Versions.at(Impl.Method);
				Known.Functions.insert(Impl.bFirst ? Known.Functions.begin() : Known.Functions.end(), Impl.FunctionPointer);
				Known.Thunks.insert(Impl.bFirst ? Known.Thunks.begin() : Known.Thunks.end(), Impl.Thunk);
				if (!Impl.bFirst)
				{
					Known.Apps.push_back((ModelDef->App != nullptr) ? ModelDef->App->Name : "?");
				}
			}
		}
		Chains.clear();
		for (const FVersions& Known : Versions)
		{
			Chains.push_back(st_chain{.fns = Known.Functions.data(), .len = NumberAs<uint32_t>(Known.Functions.size()), .reserved = 0});
		}
	}

	void FFieldPlaces::MakeTable(const std::vector<FField>& Fields)
	{
		size_t Size = 8;
		while (Size < Fields.size() * 2)
		{
			Size *= 2;
		}
		const auto Mask = NumberAs<uint32_t>(Size - 1);
		Table.assign(Size, st_field_slot{});
		for (const FField& Field : Fields)
		{
			uint32_t Index = st_slot_hash(Field.Name) & Mask;
			while (Table.at(Index).name != 0U)
			{
				Index = (Index + 1) & Mask;
			}
			// A value that is its reader's alone is asked for each time: a direct read would find the one another reader had (596).
			// (Whether it has an inverse method goes by its name here: the methods are bound later.)
			const bool bAsk = Field.WorkedOutAsReader() && Field.InverseName.empty();
			Table.at(Index) = st_field_slot{.name = Field.Name, .slot = Field.Slot, .type = Field.Type, .flags = Field.Flags | (bAsk ? uint32_t{ST_FF_INDIRECT} : 0U)};
		}
	}

	std::string DeclaredText(const FModelClass* Model, const std::string& Key, const std::string& Source)
	{
		const std::string* Text = GLang.IsEmpty() || Source.empty() ? nullptr : TextFor(GLang, Model->NameText, Key, Source);
		return (Text != nullptr) ? *Text : Source;
	}

	std::string NoSuchField(const FModelClass* Model, std::string_view Field)
	{
		return "model '" + Model->NameText + "' has no field '" + std::string(Field) + "'";
	}

	const FField& FModelClass::RequireField(st_name FieldName) const
	{
		const FField* const Field = FieldNamed(FieldName);
		if (Field == nullptr)
		{
			throw FError(NoSuchField(this, NameToText(FieldName)));
		}
		return *Field;
	}

	const FField& InverseOf(const FField& List)
	{
		const FField* const Inverse = (List.LinkedModel != nullptr) ? List.LinkedModel->FieldNamed(List.Inverse) : nullptr;
		if (Inverse == nullptr)
		{
			throw FError("the list '" + NameToText(List.Name) + "' names no field that links its records back to the record it is on");
		}
		return *Inverse;
	}

	bool IsMarked(const FField& Field, st_name Mark)
	{
		const std::string Text = NameToText(Mark);
		if (Text.starts_with("->") || Text.starts_with("=>"))
		{
			const uint32_t Links = Text.starts_with("->") ? ST_F_MANY2ONE : ST_F_MANY2MANY;
			return Field.Type == Links && (Field.LinkedModel != nullptr) && Field.LinkedModel->NameText == std::string_view(Text).substr(2);
		}
		const bool bWorkedOut = Text.starts_with('@');
		const st_name Attribute = bWorkedOut ? FindPermanentName(std::string_view(Text).substr(1)) : Mark;
		return std::ranges::find(Field.Marks, Attribute) != Field.Marks.end() && (!bWorkedOut || (Field.Computed() && Field.Stored()));
	}

} // namespace Strata::Core
