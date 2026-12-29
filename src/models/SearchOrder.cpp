// The order a search gives its records in: read from its text, and followed through links to the records they lead to.
#include "models/ModelClass.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/Registry.h"
#include "storage/Store.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	const FField& KeptField(const FModelClass* Model, const FField& Field, FStorePath& Through, const FForReader& Reader)
	{
		const FModelClass* Holder = Model;
		const FField* Found = &Field;
		while (Found->bInherited)
		{
			const FModelClass& Below = RequirePointed(Holder);
			FModelClass* const Parent = Below.ModelRegistry->Get(Found->ParentModel);
			const FModelClass& Above = RequirePointed(Parent);
			Through.push_back({.Column = Below.RequireField(Found->ViaLink).Column, .Table = Above.Table, .Terms = Reader.ReadsOf ? Reader.ReadsOf(Parent) : std::vector<FStoreTerm>()});
			Found = &Above.RequireField(Found->Name);
			Holder = Parent;
		}
		return *Found;
	}
	const FField& KeptField(const FModelClass* Model, const FField& Field, FStorePath& Through)
	{
		const FForReader Nobody;
		return KeptField(Model, Field, Through, Nobody);
	}

	void AddOrder(const FModelClass* Model, st_name Field, bool bDescending, std::vector<FStoreOrder>& Order, int Depth, const FForReader& Reader)
	{
		const std::string Name = NameToText(Field);
		if (Name == "id")
		{
			Order.push_back({.Column = Name, .bDescending = bDescending, .Through = {}});
			return;
		}
		const FModelClass& Ordered = RequirePointed(Model);
		const FField* const Named = Ordered.FieldNamed(Field);
		if (Named == nullptr)
		{
			throw FError(NoSuchField(Model, Name) + " to order by");
		}
		FStorePath Through;
		const FField& Kept = KeptField(Model, *Named, Through, Reader);
		const std::string Where = "'" + Ordered.NameText + "." + Name + "'";
		if (IsMany(Kept.Type))
		{
			throw FError("records cannot be ordered by " + Where + ": it lists records");
		}
		if (!Kept.Stored())
		{
			throw FError("records cannot be ordered by " + Where + ": it is not stored with the record");
		}
		// The order of a tree may name the link to the parent, and so on up: a few steps tell enough.
		if (Kept.Type == ST_F_MANY2ONE && (Kept.LinkedModel != nullptr) && Depth < 3 && (!Reader.MayOrderThrough || Reader.MayOrderThrough(Kept.LinkedModel)))
		{
			for (FStoreOrder& Key : ParseOrder(Kept.LinkedModel, Kept.LinkedModel->OrderSpec, Depth + 1, Reader))
			{
				FStorePath Path = Through;
				Path.push_back({.Column = Kept.Column, .Table = Kept.LinkedModel->Table, .Terms = {}}); // all its records are read: MayOrderThrough
				Path.insert(Path.end(), Key.Through.begin(), Key.Through.end());
				Order.push_back({.Column = std::move(Key.Column), .bDescending = Key.bDescending != bDescending, .Through = std::move(Path)});
			}
		}
		Order.push_back({.Column = Kept.Column, .bDescending = bDescending, .Through = std::move(Through)}); // of a link: two records alike in all that stay apart
	}

	std::vector<FStoreOrder> ParseOrder(const FModelClass* Model, std::string_view Spec, int Depth, const FForReader& Reader)
	{
		std::vector<FStoreOrder> Order;
		while (!Spec.empty())
		{
			const size_t Comma = Spec.find(',');
			std::string const Part(Spec.substr(0, Comma));
			Spec = Comma == std::string_view::npos ? std::string_view() : Spec.substr(Comma + 1);
			std::vector<std::string> Words;
			std::string Word;
			for (const char Character : Part + " ")
			{
				if (Character != ' ')
				{
					Word += Character;
				}
				else if (!Word.empty())
				{
					Words.push_back(std::move(Word));
					Word.clear();
				}
			}
			const std::string Direction = Words.size() == 2 ? Lower(Words.at(1)) : "";
			if (Words.empty() || Words.size() > 2 || (Words.size() == 2 && Direction != "asc" && Direction != "desc"))
			{
				throw FError("the order of model '" + Model->NameText + "' is written like \"name desc, id\"; '" + Part + "' is not understood");
			}
			AddOrder(Model, MakePermanentName(Words.at(0)), Direction == "desc", Order, Depth, Reader);
		}
		return Order;
	}

} // namespace Strata::Core
