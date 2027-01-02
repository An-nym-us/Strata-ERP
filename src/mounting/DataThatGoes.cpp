// Deleting what is about a model or in a field that goes (DataThatGoes.h).
#include "mounting/DataThatGoes.h"
#include "Strata/Base.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include <cstddef>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	void UnlinkAll(const FRecordset& Model, const FDomain& Conditions)
	{
		Model.ForEachBatch(Conditions, 1000, [](const FRecordset& Some)
		{ Base::Unlink(Some); });
	}

	void DeleteWhatIsAbout(const Strata::FEnv& AppEnv, const FRegistry& Staying, const std::vector<std::string>& Gone)
	{
		for (const auto& Model : Staying.AllModels())
		{
			if (Model->NameText == "res.users.agent.deed") // what an AI agent did there stays written down
			{
				continue;
			}
			if (Model->bAbstract) // untested (never so): no model that only others build on names another one
			{
				continue; // untested: as above
			}
			for (const char* NamesModel : {"model", "res_model", "model_name"}) // the last: jobs, which would be done to other records once the app is back (612)
			{
				const FField* const Field = Model->FieldNamed(FindPermanentName(NamesModel));
				// untested (without "Field->Type != ST_F_CHAR"): no model here has another kind of field under these names
				if ((Field == nullptr) || Field->Type != ST_F_CHAR)
				{
					continue;
				}
				for (const std::string& Left : Gone)
				{
					UnlinkAll(AppEnv[Model->NameText], FDomain{{.Field = NamesModel, .OperatorCode = ST_EQ, .Value = Left}}.WithArchived());
				}
			}
		}
	}

	FDomain FilesIn(IStore& Store, const std::string& Model, const std::string& Table, const std::string& Column)
	{
		FDomain Found{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Model}};
		const std::vector<std::string> Names = Store.NamesOfColumn(Table, Column);
		for (size_t More = 1; More < Names.size(); ++More)
		{
			Found.Operator(ST_OR);
		}
		for (const std::string& Name : Names)
		{
			Found.Where("res_field", ST_EQ, FValue(Name));
		}
		return Found.WithArchived();
	}

	namespace
	{
		// A table and a column of it.
		using FPlace = std::pair<std::string, std::string>;

		// Every column that holds the names and numbers of records of any model.
		std::set<FPlace> PlacesOfReferences(IStore& Store, const FRegistry& Staying)
		{
			std::set<FPlace> Found;
			std::set<FPlace> Known;
			for (const auto& Model : Staying.AllModels())
			{
				for (const FField& Field : Model->Fields)
				{
					if (Model->bAbstract || !Field.Stored() || Field.bInherited)
					{
						continue;
					}
					Known.emplace(Model->Table, Field.Column);
					if (Field.Type == ST_F_REFERENCE)
					{
						Found.emplace(Model->Table, Field.Column);
					}
				}
			}
			for (const FFieldNote& Note : Store.LoadFieldNotes()) // access: none, what fields the apps have
			{
				if (Note.Kind == TypeName(ST_F_REFERENCE) && !Known.contains({Note.Table, Note.Column})) // a field of today may have taken the column for something else
				{
					Found.emplace(Note.Table, Note.Column);
				}
			}
			return Found;
		}

		// A batch of records at a time.
		void EmptyReferencesTo(FEnv& Env, const FPlace& Place, const std::string& Left)
		{
			const auto& [Table, Column] = Place;
			FStoreTerm Names;
			Names.Column = Column;
			Names.OperatorCode = ST_LIKE;
			// untested: "sale.order,5": without it more are read, and left alone below
			Names.Value = FVal::OfStr(Left + ",");
			// access: none, the app is uninstalled by the system, for everybody
			Env.Store().ForEachBatch(Table, {Names}, [&](std::vector<st_id> Ids)
			{
				const std::vector<std::vector<FVal>> Held = Env.Store().Read(Table, Ids, {Column}); // access: as above
				size_t At = 0;
				std::erase_if(Ids, [&](st_id)
				{
					FReferred To;
					return !FReferred::Parse(Held.at(At++).at(0).StringValue, To) || To.Model != Left; // "other.sale.order,5"
				});
				Env.StoreToChange().Update(Table, Ids, {{Column, FVal{}}});
			});
		}
	} // namespace

	void EmptyReferences(FEnv& Env, const FRegistry& Staying, const std::vector<std::string>& Gone)
	{
		for (const FPlace& Place : PlacesOfReferences(Env.Store(), Staying))
		{
			for (const std::string& Left : Gone)
			{
				EmptyReferencesTo(Env, Place, Left);
			}
		}
	}

} // namespace Strata::Core
